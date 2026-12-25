#!/usr/bin/env python3
"""Stage A 3D / SDL / security / C-library import audit for Warzone 2100 4.3.3.
Run after stage_a.py and setup_x86_root.py.
Outputs:
  analysis/wz/gl-vulkan-sdl-census.json
  analysis/wz/imports-audit.json
"""
import collections
import json
import os
import re
import sys

import capstone
from elftools.elf.elffile import ELFFile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from portconf import ANALYSIS, BIN_MAIN, MAIN, X86_ROOT  # noqa: E402


def extract_cstrings(buf):
    out = []
    cur = bytearray()
    start = 0
    for idx, b in enumerate(buf):
        if 0x20 <= b <= 0x7E:
            if not cur:
                start = idx
            cur.append(b)
        else:
            if b == 0 and len(cur) >= 3:
                out.append((start, cur.decode("ascii")))
            cur.clear()
    return out


def main():
    wz_dir = os.path.join(ANALYSIS, MAIN)
    report = json.load(open(os.path.join(wz_dir, "report.json")))
    summary = json.load(open(os.path.join(wz_dir, "stage-a-summary.json")))
    import_calls = json.load(open(os.path.join(wz_dir, "import-calls.json")))
    funcs = json.load(open(os.path.join(wz_dir, "functions.json")))["functions"]
    fn_by_start = {int(f["start"], 16): f for f in funcs}
    pauses = json.load(open(os.path.join(wz_dir, "pause-sites.json")))["sites"]

    with open(BIN_MAIN, "rb") as f:
        elf = ELFFile(f)
        secs = {s.name: s for s in elf.iter_sections()}
        text_sec = secs[".text"]
        text_vma = text_sec["sh_addr"]
        text_data = text_sec.data()

        # 1. String census in .rodata and .data
        gl_syms = set()
        egl_syms = set()
        glx_syms = set()
        vk_syms = set()
        sdl_syms = set()
        getproc_strs = []
        dynapi_strs = []
        gl_ext_strs = set()

        re_gl = re.compile(r"^gl[A-Z][A-Za-z0-9_]*$")
        re_egl = re.compile(r"^egl[A-Z][A-Za-z0-9_]*$")
        re_glx = re.compile(r"^glX[A-Z][A-Za-z0-9_]*$")
        re_vk = re.compile(r"^vk[A-Z][A-Za-z0-9_]*$")
        re_sdl = re.compile(r"^SDL_[A-Za-z0-9_]+$")

        for sname in (".rodata", ".data", ".data.rel.ro"):
            s = secs.get(sname)
            if not s:
                continue
            base = s["sh_addr"]
            for off, st in extract_cstrings(s.data()):
                if re_gl.match(st):
                    gl_syms.add(st)
                elif re_egl.match(st):
                    egl_syms.add(st)
                elif re_glx.match(st):
                    glx_syms.add(st)
                elif re_vk.match(st):
                    vk_syms.add(st)
                elif re_sdl.match(st):
                    sdl_syms.add(st)
                if "GetProcAddress" in st or "getProcAddress" in st:
                    getproc_strs.append({"vma": hex(base + off), "sec": sname, "str": st})
                if "DYNAPI" in st or "DYNAMIC_API" in st or "override SDL" in st:
                    dynapi_strs.append({"vma": hex(base + off), "sec": sname, "str": st})
                if st.startswith("GL_") or st.startswith("EGL_") or st.startswith("VK_"):
                    gl_ext_strs.add(st)

    # 2. Disassemble context around mprotect / mmap / pause / dlopen / dlsym
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

    def disasm_window(vma, before=64, after=24):
        lo = max(text_vma, vma - before)
        hi = min(text_vma + len(text_data), vma + after)
        # align back to FDE start if inside one, to avoid mid-insn decode
        for f in funcs:
            s = int(f["start"], 16)
            e = int(f["end"], 16)
            if s <= vma < e:
                lo = max(s, vma - before)
                hi = min(e, vma + after)
                break
        insns = [f"{i.address:#x}: {i.mnemonic} {i.op_str}" for i in md.disasm(text_data[lo - text_vma:hi - text_vma], lo)]
        return insns[-18:]

    mem_prot_audits = {}
    for sym in ("mprotect", "mmap", "mmap64", "dlopen", "dlsym"):
        sites = import_calls.get(sym, [])
        entries = []
        for s in sites[:40]:
            addr = int(s["site"], 16)
            entries.append({
                "site": s["site"],
                "kind": s["kind"],
                "function": s["function"],
                "disasm_tail": disasm_window(addr, before=48, after=12) if sym in ("mprotect", "mmap", "mmap64") else [],
            })
        mem_prot_audits[sym] = {"count": len(sites), "sites": entries}

    pause_audits = []
    for p in pauses[:30]:
        a = int(p["addr"], 16)
        pause_audits.append({
            "addr": p["addr"],
            "function": p["fn"],
            "context": disasm_window(a, before=32, after=32),
        })

    # 3. Map imported symbols to owning NEEDED library in build/x86-root
    lib_dirs = [
        os.path.join(X86_ROOT, "usr/lib/x86_64-linux-gnu"),
        os.path.join(X86_ROOT, "lib/x86_64-linux-gnu"),
    ]
    sym_owner = {}
    needed_found = {}
    for libname in report["needed_libraries"]:
        p = None
        for d in lib_dirs:
            cand = os.path.join(d, libname)
            if os.path.exists(cand):
                p = cand
                break
        needed_found[libname] = p
        if not p:
            continue
        try:
            with open(p, "rb") as lf:
                lelf = ELFFile(lf)
                ds = lelf.get_section_by_name(".dynsym")
                if ds:
                    for sym in ds.iter_symbols():
                        if sym.name and sym["st_shndx"] != "SHN_UNDEF" and sym.name not in sym_owner:
                            sym_owner[sym.name] = libname
        except Exception as e:
            print(f"[warn] failed reading {p}: {e}")

    by_lib = collections.defaultdict(list)
    unmapped = []
    all_imps = [(n, "FUNC") for n in report["imported_functions"]] + [(n, "OBJ") for n in report["imported_objects"]]
    for sym, kind in all_imps:
        owner = sym_owner.get(sym)
        if not owner:
            # Check version map as fallback
            ver = report["import_versions"].get(sym, "")
            if "GLIBCXX" in ver or "CXXABI" in ver:
                owner = "libstdc++.so.6"
            elif "GCC_" in ver:
                owner = "libgcc_s.so.1"
            elif "GLIBC_" in ver:
                owner = "libc.so.6/libm.so.6"
        if owner:
            by_lib[owner].append({"name": sym, "kind": kind, "calls": len(import_calls.get(sym, []))})
        else:
            unmapped.append({"name": sym, "kind": kind, "calls": len(import_calls.get(sym, []))})

    # Flag callback/variadic/ABI-sensitive imports
    abi_risks = {
        "callbacks": [s for s in ("pthread_create", "pthread_once", "qsort", "bsearch", "__cxa_atexit",
                                   "atexit", "signal", "sigaction", "dl_iterate_phdr",
                                   "_ZNSt6thread15_M_start_threadESt10unique_ptrINS_6_StateESt14default_deleteIS1_EEPFvvE")
                      if s in set(report["imported_functions"])],
        "variadic_and_valist": [s for s in report["imported_functions"]
                                if any(k in s for k in ("printf", "scanf", "snprintf", "vsnprintf", "vfprintf",
                                                        "asprintf", "vasprintf", "ioctl", "fcntl", "open", "prctl", "syscall"))],
        "stat_family": [s for s in report["imported_functions"] if "stat" in s and not s.startswith("_Z")],
        "pthread_sync": [s for s in report["imported_functions"] if s.startswith("pthread_") or "sem_" in s],
        "network_libs": {lib: len(by_lib.get(lib, [])) for lib in ("libcurl-gnutls.so.4", "libminiupnpc.so.17")},
    }

    census_out = {
        "gl_strings_count": len(gl_syms),
        "egl_strings_count": len(egl_syms),
        "glx_strings_count": len(glx_syms),
        "vk_strings_count": len(vk_syms),
        "sdl_strings_count": len(sdl_syms),
        "gl_strings": sorted(gl_syms),
        "egl_strings": sorted(egl_syms),
        "glx_strings": sorted(glx_syms),
        "vk_strings": sorted(vk_syms),
        "sdl_strings_sample": sorted(sdl_syms)[:80],
        "sdl_strings_all": sorted(sdl_syms),
        "getproc_strings": getproc_strs,
        "dynapi_strings": dynapi_strs,
        "mem_prot_and_dl_audits": mem_prot_audits,
        "pause_audits": pause_audits,
        "scale_estimate": {
            "wz_insns": summary["insns_total"],
            "wz_est_ir_mb_per_copy": summary["estimated_ir_mb_per_copy"],
            "chunking_required": summary["insns_total"] > 1_000_000,
        },
    }
    json.dump(census_out, open(os.path.join(wz_dir, "gl-vulkan-sdl-census.json"), "w"), indent=1)

    imp_out = {
        "needed_resolved": {k: (v is not None) for k, v in needed_found.items()},
        "counts_by_library": {k: len(v) for k, v in sorted(by_lib.items(), key=lambda kv: -len(kv[1]))},
        "unmapped_count": len(unmapped),
        "unmapped": unmapped,
        "abi_risks": abi_risks,
        "by_library": {k: sorted(v, key=lambda x: x["name"]) for k, v in sorted(by_lib.items())},
    }
    json.dump(imp_out, open(os.path.join(wz_dir, "imports-audit.json"), "w"), indent=1)
    print(f"[audit] gl={len(gl_syms)} egl={len(egl_syms)} glx={len(glx_syms)} vk={len(vk_syms)} sdl={len(sdl_syms)}")
    print(f"[audit] mprotect={mem_prot_audits['mprotect']['count']} mmap={mem_prot_audits['mmap']['count']} "
          f"dlopen={mem_prot_audits['dlopen']['count']} dlsym={mem_prot_audits['dlsym']['count']} pauses={len(pauses)}")
    print(f"[audit] imports by library: {imp_out['counts_by_library']} (unmapped={len(unmapped)})")


if __name__ == "__main__":
    main()
