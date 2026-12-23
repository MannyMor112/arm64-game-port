#!/usr/bin/env python3
"""Re-encode selected textures from the original at a higher size cap (undoes --max-dim for UI art).

usage: unity_restore_textures.py ORIGINAL.assets TARGET.assets LIST.json      LIST = {"path_id": max_dim}
Image data is stored inline and the objects are appended, so a delta update stays small.
Run unity_scale_sprites.py afterwards.
"""
import collections, json, multiprocessing, os, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import UnityPy, etcpak
from PIL import Image
import unity_transcode_textures as T
from unity_shaders_gles3 import append_objects

orig, target, lst = sys.argv[1:4]


def encode(job):
    pid, off, size, inline, fmt, w, h, readable, cap = job
    raw = inline
    if raw is None:
        with open(os.path.join(os.path.dirname(orig), "resources.assets.resS"), "rb") as f: f.seek(off); raw = f.read(size)
    rgba, alpha = T.decode_to_rgba(raw, fmt, w, h); assert rgba is not None, (pid, fmt)
    img = Image.frombytes("RGBA", (w, h), rgba); s = min(1, cap / max(w, h)); nw, nh = round(w * s), round(h * s)
    if not readable: nw, nh = T.round_dim4(nw), T.round_dim4(nh)
    if (nw, nh) != (w, h): img = img.resize((nw, nh), Image.LANCZOS)
    rgba = img.tobytes("raw", "RGBA")
    if readable: return pid, nw, nh, T.FMT_RGBA32, rgba
    if alpha and img.getextrema()[3][0] < 250: return pid, nw, nh, T.FMT_ETC2_RGBA8, etcpak.compress_etc2_rgba(rgba, nw, nh)
    return pid, nw, nh, T.FMT_ETC2_RGB, etcpak.compress_etc2_rgb(rgba, nw, nh)


def main():
    want = {int(k): v for k, v in json.load(open(lst)).items()}; jobs = []
    for o in UnityPy.load(orig).objects:
        if o.path_id not in want: continue
        t = o.read_typetree(); sd = t["m_StreamData"]; assert t["m_ImageCount"] == 1
        jobs.append((o.path_id, sd["offset"], sd["size"], None if sd["size"] else bytes(t["image data"]), t["m_TextureFormat"], t["m_Width"], t["m_Height"], bool(t["m_IsReadable"]), want[o.path_id]))
    with multiprocessing.get_context("fork").Pool() as p: res = {r[0]: r for r in p.imap_unordered(encode, jobs, chunksize=4)}
    assert len(res) == len(want); items = []; raw = packed = 0; c = collections.Counter()
    for o in UnityPy.load(target).objects:
        if o.path_id not in res: continue
        _, w, h, fmt, data = res[o.path_id]; t = o.read_typetree(); c[fmt] += 1
        t.update({"m_Width": w, "m_Height": h, "m_TextureFormat": fmt, "m_MipCount": 1, "m_CompleteImageSize": len(data), "image data": data})
        t["m_StreamData"] = {**t["m_StreamData"], "offset": 0, "size": 0, "path": ""}
        raw += len(data); packed += len(zlib.compress(data, 1)); items.append((o, t))
    append_objects(target, items); print("textures", len(items), dict(c), "raw MB %.0f, deflated %.0f" % (raw / 1e6, packed / 1e6))


if __name__ == "__main__": main()
