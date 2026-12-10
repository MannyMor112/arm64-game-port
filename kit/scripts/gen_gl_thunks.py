#!/usr/bin/env python3
"""Generate Khronos GL/EGL thunk registry (src/gen/gl_registry_gen.{h,c}) from gl.xml + egl.xml."""
import argparse
import json
import os
import sys
import xml.etree.ElementTree as ET

THUNK_GL_BASE = 0x2401000000
FP32_TYPES = {"GLfloat", "GLclampf", "float"}
FP64_TYPES = {"GLdouble", "GLclampd", "double"}
FP_TYPES = FP32_TYPES | FP64_TYPES

CALLBACK_CMDS = {
    "glDebugMessageCallback",
    "glDebugMessageCallbackARB",
    "glDebugMessageCallbackKHR",
    "glDebugMessageCallbackAMD",
    "eglDebugMessageControlKHR",
    "eglSetBlobCacheFuncsANDROID",
    "eglGetProcAddress",
}

KEEPLOCK_CMDS = {"glGetError"}


def parse_xml(xml_path: str) -> list[dict]:
    root = ET.parse(xml_path).getroot()
    cmds = []
    for c in root.findall("./commands/command"):
        proto = c.find("proto")
        if proto is None:
            continue
        name_el = proto.find("name")
        if name_el is None or not name_el.text:
            continue
        name = name_el.text.strip()
        rtext = "".join(proto.itertext()).strip()
        rtype = rtext[:-len(name)].strip() if rtext.endswith(name) else rtext
        r_is_ptr = "*" in rtype
        r_fp = 0
        if not r_is_ptr:
            if rtype in FP32_TYPES:
                r_fp = 1
            elif rtype in FP64_TYPES:
                r_fp = 2

        params = []
        n_gp = 0
        n_fp = 0
        for pa in c.findall("param"):
            pt = "".join(pa.itertext()).strip()
            pn = pa.find("name").text.strip() if pa.find("name") is not None else ""
            pty_el = pa.find("ptype")
            pty = pty_el.text.strip() if pty_el is not None and pty_el.text else ""
            tpart = pt[:-len(pn)].strip() if pn and pt.endswith(pn) else pt
            if "*" in tpart or "[" in pt:
                kind = "ptr"
                n_gp += 1
            elif pty in FP32_TYPES or any(w in FP32_TYPES for w in tpart.split()):
                kind = "f32"
                n_fp += 1
            elif pty in FP64_TYPES or any(w in FP64_TYPES for w in tpart.split()):
                kind = "f64"
                n_fp += 1
            else:
                kind = "int"
                n_gp += 1
            params.append({"t": tpart, "pty": pty, "kind": kind})

        if name in CALLBACK_CMDS:
            abi = "WZ_GL_ABI_CALLBACK"
        elif (n_gp > 6 and n_fp >= 1) or n_fp > 8 or n_gp > 24:
            abi = "WZ_GL_ABI_STACK_MIX"
        else:
            abi = "WZ_GL_ABI_GENERIC"

        cmds.append({
            "name": name,
            "r_fp": r_fp,
            "params": params,
            "n_gp": n_gp,
            "n_fp": n_fp,
            "abi": abi,
            "keeplock": 1 if (name in KEEPLOCK_CMDS and abi == "WZ_GL_ABI_GENERIC") else 0,
        })
    return cmds


def gen_stack_mix_wrapper(cmd: dict) -> str:
    """Emit a C adapter called from native/x86_thunk_raw with snapshot of x86 SysV args."""
    name = cmd["name"]
    c_params = []
    call_args = []
    gp_idx = 0
    fp_idx = 0
    stk_idx = 0

    for i, p in enumerate(cmd["params"]):
        k = p["kind"]
        if k == "ptr" or k == "int":
            c_type = "uint64_t"
            if gp_idx < 6:
                call_args.append(f"r->gp[{gp_idx}]")
            else:
                call_args.append(f"stk[{stk_idx}]")
                stk_idx += 1
            gp_idx += 1
        elif k == "f32":
            c_type = "float"
            if fp_idx < 8:
                call_args.append(f"f32_from_u64(r->fp[{fp_idx}])")
            else:
                call_args.append(f"f32_from_u64(stk[{stk_idx}])")
                stk_idx += 1
            fp_idx += 1
        elif k == "f64":
            c_type = "double"
            if fp_idx < 8:
                call_args.append(f"f64_from_u64(r->fp[{fp_idx}])")
            else:
                call_args.append(f"f64_from_u64(stk[{stk_idx}])")
                stk_idx += 1
            fp_idx += 1
        else:
            raise ValueError(k)
        c_params.append(f"{c_type} a{i}")

    ret_t = "float" if cmd["r_fp"] == 1 else ("double" if cmd["r_fp"] == 2 else "uint64_t")
    sig = f"{ret_t} (*fn)({', '.join(c_params)}) = ({ret_t} (*)({', '.join(c_params)}))real_fn;"
    call = f"fn({', '.join(call_args)})"
    if cmd["r_fp"] == 1:
        ret_stmt = f"float res = {call}; uint32_t b; memcpy(&b, &res, 4); *out_d0 = (uint64_t)b; return 0;"
    elif cmd["r_fp"] == 2:
        ret_stmt = f"double res = {call}; uint64_t b; memcpy(&b, &res, 8); *out_d0 = b; return 0;"
    else:
        ret_stmt = f"return {call};"

    return (
        f"static uint64_t mix_{name}(void *real_fn, const struct wz_gl_raw_args *r, uint64_t *out_d0) {{\n"
        f"    (void)out_d0;\n"
        f"    const uint64_t *stk = (const uint64_t *)(uintptr_t)(r->x86_rsp + 8);\n"
        f"    {sig}\n"
        f"    {ret_stmt}\n"
        f"}}\n"
    )


def emit(cmds: list[dict], out_dir: str) -> None:
    os.makedirs(out_dir, exist_ok=True)
    # Deduplicate keeping first occurrence and sort alphabetically for bsearch!
    uniq = {}
    for c in cmds:
        uniq.setdefault(c["name"], c)
    ordered = [uniq[k] for k in sorted(uniq)]

    h_path = os.path.join(out_dir, "gl_registry_gen.h")
    c_path = os.path.join(out_dir, "gl_registry_gen.c")

    with open(h_path, "w") as f:
        f.write(
            "/* Generated by scripts/gen_gl_thunks.py - DO NOT EDIT. */\n"
            "#pragma once\n"
            "#include <stdint.h>\n\n"
            f"#define WZ_GL_STATIC_COUNT {len(ordered)}\n"
            f"#define WZ_THUNK_GL_BASE 0x{THUNK_GL_BASE:x}ULL\n\n"
            "enum wz_gl_abi {\n"
            "    WZ_GL_ABI_GENERIC   = 0,\n"
            "    WZ_GL_ABI_CALLBACK  = 1,\n"
            "    WZ_GL_ABI_STACK_MIX = 2,\n"
            "};\n\n"
            "struct wz_gl_raw_args {\n"
            "    uint64_t gp[6];     /* rdi, rsi, rdx, rcx, r8, r9 */\n"
            "    uint64_t fp[8];     /* xmm0..xmm7 low 64 */\n"
            "    uint64_t x86_rsp;   /* x86 rsp before popping caller return slot */\n"
            "};\n\n"
            "typedef uint64_t (*wz_gl_mix_fn)(void *real_fn, const struct wz_gl_raw_args *r, uint64_t *out_d0);\n\n"
            "struct wz_gl_meta_ent {\n"
            "    const char *name;\n"
            "    uint8_t abi;\n"
            "    uint8_t keeplock;\n"
            "    uint8_t n_gp;\n"
            "    uint8_t n_fp;\n"
            "    wz_gl_mix_fn mix_fn;\n"
            "};\n\n"
            "extern const struct wz_gl_meta_ent wz_gl_meta[WZ_GL_STATIC_COUNT];\n"
            "int wz_gl_find_meta(const char *name);\n"
        )

    mix_funcs = "\n".join(gen_stack_mix_wrapper(c) for c in ordered if c["abi"] == "WZ_GL_ABI_STACK_MIX")
    rows = []
    for i, c in enumerate(ordered):
        mix_ref = f"mix_{c['name']}" if c["abi"] == "WZ_GL_ABI_STACK_MIX" else "0"
        rows.append(
            f'    {{ "{c["name"]}", {c["abi"]}, {c["keeplock"]}, {c["n_gp"]}, {c["n_fp"]}, {mix_ref} }}, /* {i} */'
        )

    with open(c_path, "w") as f:
        f.write(
            "/* Generated by scripts/gen_gl_thunks.py - DO NOT EDIT. */\n"
            '#include "gl_registry_gen.h"\n'
            "#include <string.h>\n\n"
            "static inline float f32_from_u64(uint64_t v) { uint32_t u = (uint32_t)v; float d; memcpy(&d, &u, 4); return d; }\n"
            "static inline double f64_from_u64(uint64_t v) { double d; memcpy(&d, &v, 8); return d; }\n\n"
            f"{mix_funcs}\n"
            "const struct wz_gl_meta_ent wz_gl_meta[WZ_GL_STATIC_COUNT] = {\n"
            + "\n".join(rows)
            + "\n};\n\n"
            "int wz_gl_find_meta(const char *name) {\n"
            "    if (!name) return -1;\n"
            "    size_t lo = 0, hi = WZ_GL_STATIC_COUNT;\n"
            "    while (lo < hi) {\n"
            "        size_t m = lo + (hi - lo) / 2;\n"
            "        int cmp = strcmp(wz_gl_meta[m].name, name);\n"
            "        if (cmp < 0) lo = m + 1;\n"
            "        else if (cmp > 0) hi = m;\n"
            "        else return (int)m;\n"
            "    }\n"
            "    return -1;\n"
            "}\n"
        )
    return ordered


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--gl-xml", default="projects/warzone2100/build/khronos/gl.xml")
    ap.add_argument("--egl-xml", default="projects/warzone2100/build/khronos/egl.xml")
    ap.add_argument("--out-dir", default="projects/warzone2100/src/gen")
    ap.add_argument("--census", default="projects/warzone2100/analysis/wz/gl-vulkan-sdl-census.json")
    args = ap.parse_args()

    cmds = parse_xml(args.gl_xml) + parse_xml(args.egl_xml)
    ordered = emit(cmds, args.out_dir)

    by_abi = {}
    for c in ordered:
        by_abi[c["abi"]] = by_abi.get(c["abi"], 0) + 1
    print(f"gen_gl_thunks: {len(ordered)} commands -> {args.out_dir}/gl_registry_gen.{{h,c}}")
    print(f"  abi={by_abi}, keeplock={sum(c['keeplock'] for c in ordered)}")

    if args.census and os.path.exists(args.census):
        c = json.load(open(args.census))
        names = {x["name"] for x in ordered}
        gl_strs = c.get("gl_strings", [])
        gl_non_glx = [s for s in gl_strs if not s.startswith("glX")]
        glx_strs = [s for s in gl_strs if s.startswith("glX")]
        egl_strs = c.get("egl_strings", [])
        gl_miss = [s for s in gl_non_glx if s not in names]
        egl_miss = [s for s in egl_strs if s not in names]
        print(f"  G3D-1 census: GL={len(gl_non_glx) - len(gl_miss)}/{len(gl_non_glx)} (glX ignored={len(glx_strs)}, missing={gl_miss}); EGL={len(egl_strs) - len(egl_miss)}/{len(egl_strs)} (missing={egl_miss})")
        if gl_miss or egl_miss:
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
