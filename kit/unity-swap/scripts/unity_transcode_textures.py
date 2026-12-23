#!/usr/bin/env python3
"""
Transcode Unity Texture2D assets from PC-only formats (DXT1, DXT5, BC7, Crunch) and oversized
uncompressed formats (RGBA32/RGB24) into Android GLES 3.0 universal ETC2_RGB (45) / ETC2_RGBA8 (47),
repacking .resS with deduplication and optional max-dimension capping.

The .resS is rebuilt from scratch, and it is not only a texture file: mesh vertex data, cubemaps, 3D textures
and texture arrays stream from it too. Everything else that points into it is copied over unchanged.
Input and output must be different directories (UnityPy reads lazily from the input while the output is written).
After --max-dim run unity_scale_sprites.py, or every sprite shows the wrong part of its texture.
"""
import argparse
import hashlib
import os
import sys
import etcpak
import texture2ddecoder
from PIL import Image
import UnityPy


# Unity TextureFormat enum values
STREAMED = ("Mesh", "Cubemap", "CubemapArray", "Texture3D", "Texture2DArray")

FMT_ALPHA8 = 1
FMT_RGB24 = 3
FMT_RGBA32 = 4
FMT_DXT1 = 10
FMT_DXT5 = 12
FMT_BC7 = 25
FMT_DXT1_CRUNCH = 28
FMT_DXT5_CRUNCH = 29
FMT_ETC2_RGB = 45
FMT_ETC2_RGBA8 = 47


def bgra_to_rgba(buf, w, h):
    img = Image.frombytes("RGBA", (w, h), buf, "raw", "BGRA")
    return img.tobytes("raw", "RGBA")


def decode_to_rgba(raw, fmt, w, h):
    """Decode top mip of supported PC/uncompressed formats to tight RGBA bytes."""
    if fmt == FMT_DXT1:
        b = texture2ddecoder.decode_bc1(raw, w, h)
        return bgra_to_rgba(b, w, h), False
    if fmt == FMT_DXT5:
        b = texture2ddecoder.decode_bc3(raw, w, h)
        return bgra_to_rgba(b, w, h), True
    if fmt == FMT_BC7:
        b = texture2ddecoder.decode_bc7(raw, w, h)
        return bgra_to_rgba(b, w, h), True
    if fmt in (FMT_DXT1_CRUNCH, FMT_DXT5_CRUNCH):
        unpacked = texture2ddecoder.unpack_unity_crunch(raw)
        if fmt == FMT_DXT1_CRUNCH:
            b = texture2ddecoder.decode_bc1(unpacked, w, h)
            return bgra_to_rgba(b, w, h), False
        else:
            b = texture2ddecoder.decode_bc3(unpacked, w, h)
            return bgra_to_rgba(b, w, h), True
    if fmt == FMT_RGB24:
        need = w * h * 3
        img = Image.frombytes("RGB", (w, h), raw[:need])
        return img.convert("RGBA").tobytes("raw", "RGBA"), False
    if fmt == FMT_RGBA32:
        need = w * h * 4
        return raw[:need], True
    return None, False


def round_dim4(n):
    return max(4, (n + 3) & ~3)


def transcode_assets_file(assets_path, out_assets_path, max_dim=1024, compress_uncompressed_min=64):
    print(f"Transcoding textures in {assets_path} (max_dim={max_dim}) ...", flush=True)
    data_dir = os.path.dirname(assets_path)
    out_dir = os.path.dirname(out_assets_path)
    base_name = os.path.basename(assets_path)
    out_ress_name = base_name + ".resS"
    out_ress_path = os.path.join(out_dir, out_ress_name)

    if os.path.realpath(data_dir) == os.path.realpath(out_dir):
        raise SystemExit("refusing to run in place: write to another directory")

    env = UnityPy.load(assets_path)
    ress_cache = {}  # source resS path -> open file handle
    dedup_cache = {}  # (src_path, off, sz, fmt, w, h, readable) -> (new_off, new_sz, new_fmt, new_w, new_h)

    new_ress = open(out_ress_path, "wb")
    new_ress_offset = 0

    stats = {
        "total": 0,
        "transcoded_etc2_rgb": 0,
        "transcoded_etc2_rgba": 0,
        "converted_rgba32": 0,
        "kept_as_is": 0,
        "dedup_hits": 0,
        "other_streams_kept": 0,
        "errors": 0,
        "old_bytes": 0,
        "new_bytes": 0,
    }

    def read_source_bytes(tree):
        sd = tree.get("m_StreamData", {})
        if sd and sd.get("size", 0) > 0 and sd.get("path"):
            rel = sd["path"]
            # Unity paths often look like "archive:/CAB-.../resources.assets.resS" or "resources.assets.resS"
            fn = os.path.basename(rel)
            full = os.path.join(data_dir, fn)
            if not os.path.exists(full):
                return None, None, 0, 0
            fh = ress_cache.get(full)
            if fh is None:
                fh = open(full, "rb")
                ress_cache[full] = fh
            fh.seek(sd["offset"])
            raw = fh.read(sd["size"])
            return raw, fn, sd["offset"], sd["size"]
        img_data = bytes(tree.get("image data", b""))
        return img_data, None, 0, len(img_data)

    for obj in env.objects:
        if obj.type.name != "Texture2D":
            continue
        stats["total"] += 1
        try:
            tree = obj.read_typetree()
            w = tree["m_Width"]
            h = tree["m_Height"]
            fmt = tree["m_TextureFormat"]
            readable = bool(tree.get("m_IsReadable", False))
            img_count = tree.get("m_ImageCount", 1)

            raw, src_fn, src_off, src_sz = read_source_bytes(tree)
            if not raw or w <= 0 or h <= 0:
                stats["kept_as_is"] += 1
                continue
            stats["old_bytes"] += len(raw)

            is_pc_compressed = fmt in (FMT_DXT1, FMT_DXT5, FMT_BC7, FMT_DXT1_CRUNCH, FMT_DXT5_CRUNCH)
            is_big_uncompressed = (
                fmt in (FMT_RGB24, FMT_RGBA32)
                and not readable
                and img_count == 1
                and max(w, h) >= compress_uncompressed_min
                and (w % 4 == 0 and h % 4 == 0 or max(w, h) > max_dim)
            )
            need_transcode = is_pc_compressed or is_big_uncompressed

            if not need_transcode or img_count != 1:
                # Still copy to new .resS if it was streamed so we don't depend on old huge .resS
                if src_fn is not None:
                    key = ("raw", src_fn, src_off, src_sz)
                    if key in dedup_cache:
                        noff, nsz = dedup_cache[key]
                        stats["dedup_hits"] += 1
                    else:
                        noff = new_ress_offset
                        new_ress.write(raw)
                        nsz = len(raw)
                        new_ress_offset += nsz
                        dedup_cache[key] = (noff, nsz)
                        stats["new_bytes"] += nsz
                    tree["m_StreamData"]["offset"] = noff
                    tree["m_StreamData"]["size"] = nsz
                    tree["m_StreamData"]["path"] = out_ress_name
                    obj.save_typetree(tree)
                else:
                    stats["new_bytes"] += len(raw)
                stats["kept_as_is"] += 1
                continue

            cache_key = (src_fn, src_off, src_sz, fmt, w, h, readable)
            if src_fn is not None and cache_key in dedup_cache:
                noff, nsz, nfmt, nw, nh = dedup_cache[cache_key]
                stats["dedup_hits"] += 1
            else:
                rgba, has_alpha = decode_to_rgba(raw, fmt, w, h)
                if rgba is None:
                    stats["kept_as_is"] += 1
                    continue

                nw, nh = w, h
                img = Image.frombytes("RGBA", (w, h), rgba)
                if max(w, h) > max_dim:
                    scale = max_dim / float(max(w, h))
                    nw = max(4, int(round(w * scale)))
                    nh = max(4, int(round(h * scale)))
                    if not readable:
                        nw = round_dim4(nw)
                        nh = round_dim4(nh)
                    img = img.resize((nw, nh), Image.BILINEAR)
                    rgba = img.tobytes("raw", "RGBA")

                if readable or (nw % 4 != 0) or (nh % 4 != 0):
                    # Keep RGBA32 for readable or non-multiple-of-4 textures
                    out_bytes = rgba
                    nfmt = FMT_RGBA32
                    stats["converted_rgba32"] += 1
                else:
                    # Fast C-level opaque alpha check: if all pixels have alpha >= 250, use ETC2_RGB (2x smaller!)
                    if has_alpha and img.getextrema()[3][0] >= 250:
                        has_alpha = False
                    if has_alpha:
                        out_bytes = etcpak.compress_etc2_rgba(rgba, nw, nh)
                        nfmt = FMT_ETC2_RGBA8
                        stats["transcoded_etc2_rgba"] += 1
                    else:
                        out_bytes = etcpak.compress_etc2_rgb(rgba, nw, nh)
                        nfmt = FMT_ETC2_RGB
                        stats["transcoded_etc2_rgb"] += 1

                noff = new_ress_offset
                nsz = len(out_bytes)
                new_ress.write(out_bytes)
                new_ress_offset += nsz
                stats["new_bytes"] += nsz
                if src_fn is not None:
                    dedup_cache[cache_key] = (noff, nsz, nfmt, nw, nh)

            tree["m_Width"] = nw
            tree["m_Height"] = nh
            tree["m_TextureFormat"] = nfmt
            tree["m_MipCount"] = 1
            tree["m_CompleteImageSize"] = nsz
            tree["image data"] = b""
            tree["m_StreamData"]["offset"] = noff
            tree["m_StreamData"]["size"] = nsz
            tree["m_StreamData"]["path"] = out_ress_name
            obj.save_typetree(tree)
        except Exception as e:
            stats["errors"] += 1
            if stats["errors"] <= 10:
                print(f"  [WARN] Texture2D error: {e}", flush=True)

        if stats["total"] % 2000 == 0:
            print(f"  ... {stats['total']} textures processed (new .resS = {new_ress_offset/1e6:.1f} MB)", flush=True)

    # Everything that is not a Texture2D but streams from the .resS being rebuilt (meshes above all)
    for obj in env.objects:
        if obj.type.name not in STREAMED:
            continue
        tree = obj.read_typetree()
        sd = tree.get("m_StreamData") or {}
        if not sd.get("size") or os.path.basename(sd["path"]) != out_ress_name:
            continue
        raw, src_fn, src_off, src_sz = read_source_bytes(tree)
        if raw is None or len(raw) != src_sz:
            raise SystemExit(f"{obj.type.name} {obj.path_id}: stream data missing in the input")
        key = ("other", hashlib.sha256(raw).digest())
        if key not in dedup_cache:
            pad = -new_ress_offset % 16
            new_ress.write(b"\0" * pad + raw)
            dedup_cache[key] = new_ress_offset + pad
            new_ress_offset += pad + src_sz
        sd["offset"] = dedup_cache[key]
        obj.save_typetree(tree)
        stats["other_streams_kept"] += 1

    new_ress.close()
    for fh in ress_cache.values():
        fh.close()
    if new_ress_offset == 0 and os.path.exists(out_ress_path):
        os.remove(out_ress_path)

    sf = list(env.files.values())[0]
    with open(out_assets_path, "wb") as f:
        f.write(sf.save())

    print(f"=== GATE G_TEX SUMMARY ({base_name}) ===")
    for k, v in stats.items():
        if k.endswith("_bytes"):
            print(f"  {k}: {v/1e6:.1f} MB")
        else:
            print(f"  {k}: {v}")
    print(f"  new .resS size: {new_ress_offset/1e6:.1f} MB")
    for obj in UnityPy.load(out_assets_path).objects:
        if obj.type.name in STREAMED or obj.type.name == "Texture2D":
            sd = obj.read_typetree().get("m_StreamData") or {}
            if sd.get("size") and os.path.basename(sd["path"]) == out_ress_name and sd["offset"] + sd["size"] > new_ress_offset:
                raise SystemExit(f"{obj.type.name} {obj.path_id}: points past the end of {out_ress_name}")
    if stats["errors"]:
        raise SystemExit(f"{stats['errors']} textures failed")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("assets_in")
    ap.add_argument("assets_out")
    ap.add_argument("--max-dim", type=int, default=1024)
    args = ap.parse_args()
    transcode_assets_file(args.assets_in, args.assets_out, max_dim=args.max_dim)


if __name__ == "__main__":
    main()
