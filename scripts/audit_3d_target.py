#!/usr/bin/env python3
"""audit_3d_target.py BINARY [--json OUT] - Phase 0 go/no-go facts for a 3D game binary (11 s1), from the ELF alone.

Reports: ELF type/PIE, NEEDED libs and imported-function counts per library; graphics API name census in the data
sections (gl*/egl*/glX*/vk*/SDL_* strings, the names a loader asks GetProcAddress for); *GetProcAddress and
SDL_DYNAMIC_API markers (static SDL with a dynamic-API seam, 11 s2b); JIT risk (mprotect/mmap imported; PROT_EXEC is
decided by call-site arguments, check those in Stage A); x86 features worth knowing before lifting (counts of
`lock`, `pause`, x87, AVX/VEX in .text via capstone, when installed).
Needs: pyelftools; capstone optional. Exit 0 always (it informs a decision, it does not gate).
"""
import json, re, sys
from collections import Counter
from elftools.elf.elffile import ELFFile
from elftools.elf.dynamic import DynamicSection

RX = {k: re.compile(p) for k, p in {
    "gl": r"^gl[A-Z][A-Za-z0-9_]*$", "egl": r"^egl[A-Z][A-Za-z0-9_]*$", "glx": r"^glX[A-Z][A-Za-z0-9_]*$",
    "vk": r"^vk[A-Z][A-Za-z0-9_]*$", "sdl": r"^SDL_[A-Za-z0-9_]+$"}.items()}


def cstrings(buf, minlen=4):
    for m in re.finditer(rb"[\x20-\x7e]{%d,}" % minlen, buf):
        yield m.group().decode()


def main():
    a = sys.argv[1:]
    if not a:
        raise SystemExit(__doc__)
    path = a[0]
    out = {"binary": path}
    with open(path, "rb") as f:
        elf = ELFFile(f)
        out["e_type"] = elf["e_type"]
        secs = {s.name: s for s in elf.iter_sections()}
        dyn = next((s for s in elf.iter_sections() if isinstance(s, DynamicSection)), None)
        needed, flags1 = [], 0
        if dyn:
            for t in dyn.iter_tags():
                if t.entry.d_tag == "DT_NEEDED": needed.append(t.needed)
                if t.entry.d_tag == "DT_FLAGS_1": flags1 = t.entry.d_val
        out["pie"] = bool(flags1 & 0x08000000)
        out["needed"] = needed
        # imported functions grouped by symbol version's library (falls back to "?")
        imports = []
        ds = secs.get(".dynsym")
        if ds:
            for sym in ds.iter_symbols():
                if sym["st_shndx"] == "SHN_UNDEF" and sym.name and sym["st_info"]["type"] in ("STT_FUNC", "STT_NOTYPE"):
                    imports.append(sym.name)
        out["imported_functions"] = len(imports)
        out["jit_risk_imports"] = sorted(n for n in imports if n in ("mprotect", "mmap", "mmap64", "pkey_mprotect"))
        names = {k: set() for k in RX}
        getproc, dynapi = set(), set()
        for sn in (".rodata", ".data", ".data.rel.ro"):
            s = secs.get(sn)
            if not s or s["sh_type"] == "SHT_NOBITS":
                continue
            for st in cstrings(s.data()):
                for k, rx in RX.items():
                    if rx.match(st):
                        names[k].add(st); break
                if "GetProcAddress" in st or "getProcAddress" in st: getproc.add(st)
                if "DYNAMIC_API" in st or "DYNAPI" in st: dynapi.add(st)
        out["api_name_census"] = {k: len(v) for k, v in names.items()}
        out["getprocaddress_strings"] = sorted(getproc)
        out["sdl_dynamic_api_markers"] = sorted(dynapi)
        out["sdl_static"] = bool(names["sdl"]) and not any("SDL2" in n for n in needed)
        try:
            import capstone
            t = secs[".text"]
            md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
            md.skipdata = True
            c = Counter()
            data, base = t.data(), t["sh_addr"]
            for ins in md.disasm_lite(data, base):
                _, size, mn, ops = ins
                c["insns"] += 1
                if mn.startswith("lock"): c["lock"] += 1
                elif mn == "pause": c["pause"] += 1
                elif mn.startswith("f") and mn not in ("femms",) and not mn.startswith("fxsave"): c["x87"] += 1
                if mn.startswith("v") and ("ymm" in ops or "xmm" in ops): c["vex_avx"] += 1
            out["text_features"] = dict(c)
        except ImportError:
            out["text_features"] = "capstone not installed"
    print(json.dumps(out, indent=1))
    if "--json" in a:
        json.dump(out, open(a[a.index("--json") + 1], "w"), indent=1)
    # verdict hints (11 s1)
    h = []
    if out["sdl_static"] and out["sdl_dynamic_api_markers"]: h.append("static SDL with SDL_DYNAMIC_API: use the dynapi seam (11 s2b); prove it under qemu-x86_64 first")
    if names["glx"] and not names["egl"]: h.append("GLX only: needs a GLX-on-EGL shim")
    if names["egl"]: h.append("EGL names present: a GLES path probably exists - look for a backend switch")
    if names["vk"]: h.append("Vulkan names present: possible Vulkan backend (unproven path, 11 s4)")
    if out["jit_risk_imports"]: h.append("mprotect/mmap imported: check call sites for PROT_EXEC (JIT) in Stage A")
    print("hints:\n  " + "\n  ".join(h or ["none"]))


if __name__ == "__main__":
    main()
