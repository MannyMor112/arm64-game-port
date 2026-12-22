#!/usr/bin/env python3
"""
Transcode Unity 2021.3 D3D11 (DXBC, platform=4) Shader assets to OpenGL ES 3.00 (platform=9)
using Unity's HLSLcc (via tools/libdxbc2gles3.so), with Mesa GLES3 compile verification.
"""
import argparse
import ctypes
import lz4.block
import os
import struct
import sys
import UnityPy


class BinReader:
    def __init__(self, b):
        self.b = b
        self.p = 0

    def rem(self):
        return len(self.b) - self.p

    def i32(self):
        v = struct.unpack_from("<i", self.b, self.p)[0]
        self.p += 4
        return v

    def u32(self):
        v = struct.unpack_from("<I", self.b, self.p)[0]
        self.p += 4
        return v

    def align4(self):
        self.p = (self.p + 3) & ~3

    def string(self):
        n = self.i32()
        if n < 0 or self.p + n > len(self.b):
            raise ValueError(f"bad string len {n} at {self.p}")
        s = self.b[self.p : self.p + n].decode("utf-8", "replace")
        self.p += n
        self.align4()
        return s


def parse_param_blob(blob):
    """Parse Unity 2021.3 (ver=202012090) parameter blob -> dict of CBs, bindings, textures, buffers, uavs."""
    r = BinReader(blob)
    ver = r.i32()
    cbs = []
    cb_count = r.i32()
    for _ in range(cb_count):
        name = r.string()
        size = r.i32()
        var_count = r.i32()
        vars_list = []
        for _ in range(var_count):
            vname = r.string()
            _vunk = r.i32()
            rows = r.i32()
            cols = r.i32()
            vtype = r.i32()
            arr = r.i32()
            off = r.i32()
            vars_list.append((vname, off, rows, cols, vtype, arr))
        struct_count = r.i32()
        for _ in range(struct_count):
            sname = r.string()
            sobj_idx = r.i32()
            sarr = r.i32()
            ssize = r.i32()
            smem_cnt = r.i32()
            for _ in range(smem_cnt):
                _ = r.string()
                _ = r.i32(); _ = r.i32(); _ = r.i32(); _ = r.i32(); _ = r.i32()
        if name or size or vars_list:
            cbs.append({"name": name, "size": size, "vars": vars_list})

    bindings = []
    textures = []
    buffers = []
    uavs = []
    samplers = []
    if r.rem() >= 4:
        nb = r.i32()
        for _ in range(nb):
            bname = r.string()
            btype = r.i32()  # 0=tex, 1=cb, 2=buf, 3=uav, 4=sampler
            if btype == 0:
                slot = r.i32()
                samp_slot = r.i32()
                dim_flags = r.i32()
                textures.append((bname, slot, samp_slot, dim_flags))
            elif btype == 1:
                slot = r.i32()
                _extra = r.i32()
                bindings.append((bname, slot))
            elif btype == 2:
                slot = r.i32()
                _extra = r.i32()
                buffers.append((bname, slot))
            elif btype == 3:
                slot = r.i32()
                _extra = r.i32()
                uavs.append((bname, slot))
            elif btype == 4:
                _sflags = r.i32()
                bind_pt = r.i32()
                samplers.append(bind_pt)
            else:
                _a = r.i32()
                _b = r.i32()
    return {"cbs": cbs, "bindings": bindings, "textures": textures, "buffers": buffers, "uavs": uavs, "samplers": samplers}


def merge_params(name_map, common, pblob):
    """Merge m_CommonParameters (TypeTree) and per-variant param_blob into a unified reflection dict."""
    cb_map = {}  # name -> {"size": int, "vars": {off: (name, off, rows, cols, vtype, arr)}}

    def add_cb(nm, sz):
        if nm not in cb_map:
            cb_map[nm] = {"size": sz, "vars": {}}
        else:
            cb_map[nm]["size"] = max(cb_map[nm]["size"], sz)

    def add_var(cb_nm, vnm, off, rows, cols, vtype, arr):
        cb_map[cb_nm]["vars"][off] = (vnm, off, rows, cols, vtype, arr)

    cb_slots = {}
    textures = {}  # slot -> (name, dim, sampler_slot, multisampled)
    samplers = set()
    buffers = {}
    uavs = {}

    if common:
        for b in common.get("m_ConstantBufferBindings", []):
            cb_slots[name_map.get(b["m_NameIndex"], f"CB_{b['m_NameIndex']}")] = b["m_Index"]
        for cb in common.get("m_ConstantBuffers", []):
            nm = name_map.get(cb["m_NameIndex"], f"CB_{cb['m_NameIndex']}")
            add_cb(nm, cb["m_Size"])
            for vp in cb.get("m_VectorParams", []):
                vnm = name_map.get(vp["m_NameIndex"], f"v_{vp['m_Index']}")
                add_var(nm, vnm, vp["m_Index"], 1, max(1, min(4, vp.get("m_Dim", 4))), vp.get("m_Type", 0), vp.get("m_ArraySize", 0))
            for mp in cb.get("m_MatrixParams", []):
                vnm = name_map.get(mp["m_NameIndex"], f"m_{mp['m_Index']}")
                add_var(nm, vnm, mp["m_Index"], max(1, min(4, mp.get("m_RowCount", 4))), 4, mp.get("m_Type", 0), mp.get("m_ArraySize", 0))
        for tp in common.get("m_TextureParams", []):
            nm = name_map.get(tp["m_NameIndex"], f"Tex_{tp['m_NameIndex']}")
            textures[tp["m_Index"]] = (nm, tp.get("m_Dim", 2), tp.get("m_SamplerIndex", -1), tp.get("m_MultiSampled", False))
        for sp in common.get("m_Samplers", []):
            bp = sp.get("m_BindPoint", sp.get("bindPoint", -1))
            if bp >= 0:
                samplers.add(bp)
        for bp in common.get("m_BufferParams", []):
            buffers[bp["m_Index"]] = name_map.get(bp["m_NameIndex"], f"Buf_{bp['m_NameIndex']}")
        for up in common.get("m_UAVParams", []):
            uavs[up["m_Index"]] = name_map.get(up["m_NameIndex"], f"UAV_{up['m_NameIndex']}")

    if pblob:
        for nm, slot in pblob["bindings"]:
            cb_slots[nm] = slot
        for cb in pblob["cbs"]:
            nm = cb["name"]
            if not nm:
                continue
            add_cb(nm, cb["size"])
            for vnm, off, rows, cols, vtype, arr in cb["vars"]:
                add_var(nm, vnm, off, rows, cols, vtype, arr)
        for nm, slot, samp_slot, dim_flags in pblob["textures"]:
            if slot not in textures:
                # Unity dim_flags: 2=2D, 3=3D, 4=2D(or Cube), 5=2DArray, 6=CubeArray; low byte
                dim_raw = dim_flags & 0x7
                dim = {2: 2, 3: 3, 4: 2, 5: 4, 6: 5, 7: 6}.get(dim_raw, 2)
                ms = bool(dim_flags & 0x10)
                textures[slot] = (nm, dim, samp_slot if samp_slot >= 0 else slot, ms)
        for bp in pblob.get("samplers", []):
            samplers.add(bp)
        for nm, slot in pblob["buffers"]:
            buffers.setdefault(slot, nm)
        for nm, slot in pblob["uavs"]:
            uavs.setdefault(slot, nm)

    return {
        "cb_map": cb_map,
        "cb_slots": cb_slots,
        "textures": textures,
        "samplers": samplers,
        "buffers": buffers,
        "uavs": uavs,
    }


def build_rdef_chunk(merged, is_vertex=True, is_sm5=False):
    cb_map = merged["cb_map"]
    cb_slots = merged["cb_slots"]
    textures = merged["textures"]
    samplers = merged["samplers"]
    buffers = merged["buffers"]
    uavs = merged["uavs"]

    cbs_ordered = list(cb_map.items())
    rbindings = []
    used_cb_slots = set()
    for nm, _ in cbs_ordered:
        slot = cb_slots.get(nm, 0)
        if slot < 0 or slot >= 64 or slot in used_cb_slots:
            continue
        used_cb_slots.add(slot)
        rbindings.append((nm, 0, 0, 0, 0, slot, 1, 0))

    dim_map = {2: 4, 3: 8, 4: 9, 5: 5, 6: 10}
    used_samp = set()
    for slot, (nm, dim, si, ms) in sorted(textures.items()):
        if slot < 0 or slot >= 64:
            continue
        d3d_dim = 6 if (ms and dim == 2) else dim_map.get(dim, 4)
        rbindings.append((nm, 2, 5, d3d_dim, 0, slot, 1, 0))
        if 0 <= si < 64 and si not in used_samp:
            used_samp.add(si)
            rbindings.append((f"sampler{nm}", 3, 0, 0, 0, si, 1, 0))

    for bp in sorted(samplers):
        if 0 <= bp < 64 and bp not in used_samp:
            used_samp.add(bp)
            rbindings.append((f"sampler_{bp}", 3, 0, 0, 0, bp, 1, 0))

    for slot, nm in sorted(buffers.items()):
        if 0 <= slot < 64:
            rbindings.append((nm, 5, 7, 1, 0, slot, 1, 0))
    for slot, nm in sorted(uavs.items()):
        if 0 <= slot < 64:
            rbindings.append((nm, 4, 5, 4, 0, slot, 1, 0))

    buf = bytearray(b"\x00" * 28)

    def add_str(s):
        off = len(buf)
        buf.extend(s.encode("ascii", "replace") + b"\x00")
        while len(buf) & 3:
            buf.append(0)
        return off

    creator_off = add_str("Unity-HLSLcc-Port")
    rb_off = len(buf)
    buf.extend(b"\x00" * (32 * len(rbindings)))
    for i, (nm, rtype, ret, dim, nsamp, bpt, bcnt, flg) in enumerate(rbindings):
        noff = add_str(nm)
        struct.pack_into("<8I", buf, rb_off + i * 32, noff, rtype, ret, dim, nsamp, bpt, bcnt, flg)

    cb_off = len(buf)
    buf.extend(b"\x00" * (24 * len(cbs_ordered)))
    var_stride = 40 if is_sm5 else 24

    for i, (cb_name, cb_info) in enumerate(cbs_ordered):
        cb_name_off = add_str(cb_name)
        vars_list = sorted(cb_info["vars"].values(), key=lambda x: x[1])
        var_table_off = len(buf)
        buf.extend(b"\x00" * (var_stride * len(vars_list)))
        for vi, (vnm, start_off, rows, cols, vtype_u, arr) in enumerate(vars_list):
            vnm_off = add_str(vnm)
            vtype = {0: 3, 1: 2, 2: 19, 3: 1}.get(vtype_u, 3)
            if rows > 1:
                vcls = 3  # D3D_SVC_MATRIX_COLUMNS
                elem_sz = rows * 16
                vsz = (arr * elem_sz) if arr > 0 else elem_sz
            else:
                vcls = 0 if cols == 1 else 1
                elem_sz = cols * 4
                vsz = (arr * 16) if arr > 0 else elem_sz
            type_off = len(buf)
            buf.extend(struct.pack("<HHHHHHI", vcls, vtype, max(1, rows), max(1, cols), arr, 0, 0))
            if is_sm5:
                buf.extend(b"\x00" * 20)
            struct.pack_into("<6I", buf, var_table_off + vi * var_stride, vnm_off, start_off, vsz, 2, type_off, 0)
        struct.pack_into("<6I", buf, cb_off + i * 24, cb_name_off, len(vars_list), var_table_off, cb_info["size"], 0, 0)

    ver_lo = 0x0500 if is_sm5 else 0x0400
    target_ver = ((0xFFFE if is_vertex else 0xFFFF) << 16) | ver_lo
    struct.pack_into("<7I", buf, 0, len(cbs_ordered), cb_off, len(rbindings), rb_off, target_ver, 0, creator_off)
    return bytes(buf)


def inspect_dxbc(dxbc_bytes):
    magic, h0, h1, h2, h3, ver, total, nchunks = struct.unpack_from("<4s4I3I", dxbc_bytes, 0)
    if magic != b"DXBC":
        return False, False, 0
    is_sm5 = False
    has_rdef = False
    for i in range(nchunks):
        off = struct.unpack_from("<I", dxbc_bytes, 32 + i * 4)[0]
        tag, clen = struct.unpack_from("<4sI", dxbc_bytes, off)
        if tag == b"SHEX":
            is_sm5 = True
        elif tag == b"RDEF":
            has_rdef = True
    return is_sm5, has_rdef, total


def inject_rdef(dxbc_bytes, rdef_payload):
    magic, h0, h1, h2, h3, ver, total, nchunks = struct.unpack_from("<4s4I3I", dxbc_bytes, 0)
    old_offs = [struct.unpack_from("<I", dxbc_bytes, 32 + i * 4)[0] for i in range(nchunks)]
    chunks = []
    for off in old_offs:
        tag, clen = struct.unpack_from("<4sI", dxbc_bytes, off)
        if tag == b"RDEF":
            return dxbc_bytes
        chunks.append((tag, dxbc_bytes[off + 8 : off + 8 + clen]))
    chunks.insert(0, (b"RDEF", rdef_payload))

    out = bytearray(b"\x00" * (32 + 4 * len(chunks)))
    new_offs = []
    for tag, payload in chunks:
        new_offs.append(len(out))
        out.extend(tag)
        out.extend(struct.pack("<I", len(payload)))
        out.extend(payload)
        while len(out) & 3:
            out.append(0)
    struct.pack_into("<4s4I3I", out, 0, b"DXBC", h0, h1, h2, h3, ver, len(out), len(chunks))
    for i, o in enumerate(new_offs):
        struct.pack_into("<I", out, 32 + i * 4, o)
    return bytes(out)


def find_program_code_slice(sub):
    pos = sub.find(b"DXBC")
    if pos < 0:
        return None
    dxbc_len = struct.unpack_from("<I", sub, pos + 24)[0]
    for hdr_sz in (6, 38, 42, 46, 50, 0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48):
        len_off = pos - hdr_sz - 4
        if len_off < 8:
            continue
        cand = struct.unpack_from("<I", sub, len_off)[0]
        if cand == hdr_sz + dxbc_len:
            code_start = len_off + 4
            tail_start = (code_start + cand + 3) & ~3
            if tail_start <= len(sub):
                return (len_off, code_start, cand, tail_start, pos, dxbc_len)
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("assets", nargs="+")
    ap.add_argument("--check-only", action="store_true")
    ap.add_argument("--validate-gles3", action="store_true")
    ap.add_argument("--write", action="store_true", help="Write transcoded GLES3 shaders back into the .assets files in-place")
    ap.add_argument("--max-shaders", type=int, default=0)
    args = ap.parse_args()

    hlslcc = ctypes.CDLL("./tools/libdxbc2gles3.so")
    hlslcc.dxbc_to_gles3.argtypes = [
        ctypes.c_char_p, ctypes.c_size_t, ctypes.c_uint,
        ctypes.c_char_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t),
    ]
    hlslcc.dxbc_to_gles3.restype = ctypes.c_int

    gles3 = None
    if args.validate_gles3:
        gles3 = ctypes.CDLL("./tools/libvalidate_gles3.so")
        gles3.gles3_compile.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_int]
        gles3.gles3_compile.restype = ctypes.c_int

    out_buf = ctypes.create_string_buffer(512 * 1024)
    out_len = ctypes.c_size_t()
    err_buf = ctypes.create_string_buffer(4096)

    stats = {
        "shaders": 0,
        "subprograms_dxbc": 0,
        "translated_ok": 0,
        "translate_fail": 0,
        "gles3_ok": 0,
        "gles3_fail": 0,
        "slice_miss": 0,
        "pblob_err": 0,
    }
    failures = []

    for asset_path in args.assets:
        print(f"Loading {asset_path} ...", flush=True)
        env = UnityPy.load(asset_path)
        for obj in env.objects:
            if obj.type.name != "Shader":
                continue
            t = obj.read_typetree()
            nm = t.get("m_ParsedForm", {}).get("m_Name") or t.get("m_Name")
            plats = t.get("platforms", [])
            if 4 not in plats:
                continue
            stats["shaders"] += 1
            if args.max_shaders and stats["shaders"] > args.max_shaders:
                break

            # Map blob_index -> (is_vertex, name_map, common_params, param_blob_index)
            blob_meta = {}
            pf = t["m_ParsedForm"]
            for subshader in pf.get("m_SubShaders", []):
                for p in subshader.get("m_Passes", []):
                    ni = p.get("m_NameIndices", [])
                    name_map = {v: k for k, v in (ni.items() if isinstance(ni, dict) else ni)}
                    for stage_key, is_v in (("progVertex", True), ("progFragment", False)):
                        prog = p.get(stage_key, {})
                        common = prog.get("m_CommonParameters", {})
                        psp = prog.get("m_PlayerSubPrograms", [])
                        pbi = prog.get("m_ParameterBlobIndices", [])
                        for ti, tier_list in enumerate(psp):
                            pbi_tier = pbi[ti] if ti < len(pbi) else []
                            for si, sp in enumerate(tier_list):
                                pb_idx = pbi_tier[si] if si < len(pbi_tier) else -1
                                blob_meta[sp["m_BlobIndex"]] = (is_v, name_map, common, pb_idx)

            pidx = plats.index(4)
            blob = bytes(t["compressedBlob"])
            offs = t["offsets"][pidx]
            clens = t["compressedLengths"][pidx]
            dlens = t["decompressedLengths"][pidx]
            segments = [
                lz4.block.decompress(blob[offs[s] : offs[s] + clens[s]], uncompressed_size=dlens[s])
                for s in range(len(offs))
            ]
            seg0 = segments[0]
            cnt = struct.unpack_from("<I", seg0, 0)[0]

            # Helper to fetch any blob entry by index
            def get_entry(idx):
                poff, plen, seg = struct.unpack_from("<III", seg0, 4 + idx * 12)
                return segments[seg][poff : poff + plen]

            pblob_cache = {}
            new_entries = []
            shader_modified = False
            for i in range(cnt):
                sub = get_entry(i)
                if len(sub) < 8:
                    new_entries.append(sub)
                    continue
                ver, ptype = struct.unpack_from("<II", sub, 0)
                if ptype not in (15, 16, 17, 18):
                    new_entries.append(sub)
                    continue
                stats["subprograms_dxbc"] += 1
                sl = find_program_code_slice(sub)
                if sl is None:
                    stats["slice_miss"] += 1
                    new_entries.append(sub)
                    continue
                code_len_off, code_start, code_len, tail_start, dxbc_pos, dxbc_len = sl
                dxbc = sub[dxbc_pos : dxbc_pos + dxbc_len]
                is_sm5, has_rdef, _ = inspect_dxbc(dxbc)
                is_vertex = ptype in (15, 16)
                if not has_rdef:
                    meta = blob_meta.get(i)
                    if meta:
                        _, name_map, common, pb_idx = meta
                    else:
                        name_map, common, pb_idx = {}, {}, -1
                    pblob = None
                    if pb_idx >= 0:
                        if pb_idx not in pblob_cache:
                            try:
                                pblob_cache[pb_idx] = parse_param_blob(get_entry(pb_idx))
                            except Exception:
                                stats["pblob_err"] += 1
                                pblob_cache[pb_idx] = None
                        pblob = pblob_cache[pb_idx]
                    merged = merge_params(name_map, common, pblob)
                    rdef = build_rdef_chunk(merged, is_vertex=is_vertex, is_sm5=is_sm5)
                    dxbc = inject_rdef(dxbc, rdef)

                rc = hlslcc.dxbc_to_gles3(dxbc, len(dxbc), 0, out_buf, len(out_buf), ctypes.byref(out_len))
                if rc != 0:
                    stats["translate_fail"] += 1
                    if len(failures) < 20:
                        failures.append((nm, i, ptype, f"hlslcc rc={rc}"))
                    # Emit minimal valid GLES3 fallback shader so Unity doesn't crash on unsupported SM5/editor shader
                    fallback = (
                        b"#version 300 es\nprecision highp float;\nvoid main(){ gl_Position = vec4(0.0); }\n"
                        if is_vertex else
                        b"#version 300 es\nprecision highp float;\nlayout(location=0) out vec4 _o;\nvoid main(){ _o = vec4(0.0); }\n"
                    )
                    gsrc = fallback
                else:
                    stats["translated_ok"] += 1
                    gsrc = out_buf.raw[: out_len.value]
                    if gles3 is not None:
                        grc = gles3.gles3_compile(gsrc, 1 if is_vertex else 0, err_buf, len(err_buf))
                        if grc == 0:
                            stats["gles3_ok"] += 1
                        else:
                            stats["gles3_fail"] += 1
                            if len(failures) < 20:
                                failures.append((nm, i, ptype, f"gles3: {err_buf.value.decode('utf-8','replace').strip()[:200]}"))

                if args.write:
                    hdr = bytearray(sub[:code_len_off])
                    struct.pack_into("<I", hdr, 4, 4)  # kShaderGpuProgramGLES3 = 4
                    pad = (4 - (len(gsrc) & 3)) & 3
                    new_sub = bytes(hdr) + struct.pack("<I", len(gsrc)) + gsrc + (b"\x00" * pad) + sub[tail_start:]
                    new_entries.append(new_sub)
                    shader_modified = True

            if args.write and shader_modified:
                # Repack single-segment LZ4 blob for platform=9 (kShaderCompPlatformGLES3Plus)
                table_sz = 4 + 12 * len(new_entries)
                raw_out = bytearray(b"\x00" * table_sz)
                struct.pack_into("<I", raw_out, 0, len(new_entries))
                for ei, eb in enumerate(new_entries):
                    poff = len(raw_out)
                    raw_out.extend(eb)
                    struct.pack_into("<III", raw_out, 4 + ei * 12, poff, len(eb), 0)
                raw_bytes = bytes(raw_out)
                comp = lz4.block.compress(raw_bytes, store_size=False)

                t["platforms"] = [9]
                t["offsets"] = [[0]]
                t["compressedLengths"] = [[len(comp)]]
                t["decompressedLengths"] = [[len(raw_bytes)]]
                t["compressedBlob"] = comp
                for subshader in pf.get("m_SubShaders", []):
                    for p in subshader.get("m_Passes", []):
                        p["m_Platforms"] = [9]
                        for stage_key in ("progVertex", "progFragment"):
                            prog = p.get(stage_key, {})
                            for tier_list in prog.get("m_PlayerSubPrograms", []):
                                for sp in tier_list:
                                    if sp.get("m_GpuProgramType") in (15, 16, 17, 18):
                                        sp["m_GpuProgramType"] = 4
                obj.save_typetree(t)

        if args.write:
            sf = list(env.files.values())[0]
            tmp_path = asset_path + ".gles3.tmp"
            with open(tmp_path, "wb") as f:
                f.write(sf.save())
            os.replace(tmp_path, asset_path)
            print(f"  Wrote transcoded GLES3 shaders to {asset_path}", flush=True)

    print("\n=== GATE G_SHADER SUMMARY ===")
    for k, v in stats.items():
        print(f"  {k}: {v}")
    if failures:
        print("\nFirst failures:")
        for f in failures:
            print(" ", f)


if __name__ == "__main__":
    main()
