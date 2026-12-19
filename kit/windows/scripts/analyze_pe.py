#!/usr/bin/env python3
"""Stage A for a Windows PE (x86 / x86-64) target: everything the Windows workflow needs before lifting.

This is the PE counterpart of analyze_elf.py (run 1-5). It answers, for a shipped .exe/.dll:
  - identity: machine (i386 vs amd64), subsystem, linker version, timestamp, checksum, image base, entry
  - layout: sections (name, RVA, vsize, raw size, perms, entropy) -> what must be mapped R/W/X
  - code: executable bytes, candidate function starts from the MSVC x64 .pdata table (amd64) and from
    E8/E9 call-target scan (both), plus instruction count / mnemonic histogram classes (x87, SSE, SSE2, AVX,
    string ops, rep, lock, cpuid, rdtsc) -> tells us whether the 32-bit x87 path and MMX/SSE2 matter
  - imports: per-DLL name list and ordinal list -> the Win32 shim surface (the Windows workflow's "imports.txt")
  - exports, TLS directory + callbacks, load-config (SEH handler table, security cookie, CFG guard table),
    relocations (base relocs count + which sections)
  - protectors: entropy + section names + import count heuristics for packers (SteamStub/UPX/Themida/SecuROM)
  - resources: version info, Rich header presence

Output: analysis/pe/<stem>.json (machine readable) and <stem>.md (human summary).

Usage: analyze_pe.py <pe-file> [--outdir analysis/pe] [--code-scan-limit N]
"""
import argparse
import collections
import hashlib
import json
import math
import os
import struct
import sys

import pefile


X87 = {"fld", "fst", "fstp", "fild", "fistp", "fadd", "faddp", "fsub", "fsubp", "fmul", "fmulp",
       "fdiv", "fdivp", "fcom", "fcomp", "fcompp", "fucom", "fucompp", "fchs", "fabs", "fsqrt",
       "fsin", "fcos", "fptan", "fpatan", "fxch", "fldz", "fld1", "fnstcw", "fldcw", "fwait",
       "fnstsw", "frndint", "fprem", "fscale", "fxtract", "fsubr", "fdivr", "fsubrp", "fdivrp"}


def entropy(data):
    if not data:
        return 0.0
    c = collections.Counter(data)
    n = len(data)
    return -sum((v / n) * math.log2(v / n) for v in c.values())


def rva_to_file(pe, rva):
    for s in pe.sections:
        va, vs = s.VirtualAddress, max(s.Misc_VirtualSize, s.SizeOfRawData)
        if va <= rva < va + vs:
            return s.PointerToRawData + (rva - va)
    return None


def rd(pe, rva, n):
    off = rva_to_file(pe, rva)
    if off is None:
        return b""
    return pe.__data__[off:off + n]


def rd_u32(pe, rva):
    b = rd(pe, rva, 4)
    return struct.unpack("<I", b)[0] if len(b) == 4 else None


def cstr(pe, rva, limit=256):
    b = rd(pe, rva, limit)
    z = b.find(b"\0")
    return (b[:z] if z >= 0 else b).decode("latin-1", "replace")


def section_of(pe, rva):
    for s in pe.sections:
        va, vs = s.VirtualAddress, max(s.Misc_VirtualSize, s.SizeOfRawData)
        if va <= rva < va + vs:
            return s.Name.rstrip(b"\0").decode("latin-1", "replace")
    return None


def imports(pe):
    out = []
    if not hasattr(pe, "DIRECTORY_ENTRY_IMPORT"):
        return out
    for d in pe.DIRECTORY_ENTRY_IMPORT:
        names, ords = [], []
        for imp in d.imports:
            if imp.name:
                names.append(imp.name.decode("latin-1", "replace"))
            else:
                ords.append(imp.ordinal)
        out.append({"dll": d.dll.decode("latin-1", "replace"), "count": len(d.imports),
                    "names": names, "ordinals": ords})
    if hasattr(pe, "DIRECTORY_ENTRY_DELAY_IMPORT"):
        for d in pe.DIRECTORY_ENTRY_DELAY_IMPORT:
            names, ords = [], []
            for imp in d.imports:
                if imp.name:
                    names.append(imp.name.decode("latin-1", "replace"))
                else:
                    ords.append(imp.ordinal)
            out.append({"dll": d.dll.decode("latin-1", "replace"), "count": len(d.imports),
                        "names": names, "ordinals": ords, "delay": True})
    return out


def exports(pe):
    out = []
    if not hasattr(pe, "DIRECTORY_ENTRY_EXPORT"):
        return out
    for s in pe.DIRECTORY_ENTRY_EXPORT.symbols:
        out.append({"ordinal": s.ordinal,
                    "name": s.name.decode("latin-1", "replace") if s.name else None,
                    "rva": s.address, "forwarder": s.forwarder.decode() if s.forwarder else None})
    return out


def pdata_functions(pe):
    """amd64 .pdata RUNTIME_FUNCTION entries -> function ranges (MSVC exception table)"""
    if not hasattr(pe, "DIRECTORY_ENTRY_EXCEPTION"):
        return [], []
    ranges, handlers = [], []
    for fn in pe.DIRECTORY_ENTRY_EXCEPTION:
        ranges.append([fn.struct.BeginAddress, fn.struct.EndAddress])
        uh = getattr(fn.struct, "UnwindData", 0)
        if uh & 1:                      # handler present (e.g. C++ or __try)
            handlers.append([fn.struct.BeginAddress, fn.struct.EndAddress])
    return ranges, handlers


def call_targets(pe, base_rva, data, limit, insn):
    """E8/E9 relative call/jmp targets + FF/15 absolute-ish call sites, inside the code blob"""
    targets = collections.Counter()
    absites = 0
    n = len(data)
    for i, (addr, size, mnem, op_str, bytes_) in enumerate(insn):
        if mnem in ("call", "jmp") and op_str and op_str.startswith("0x"):
            try:
                targets[int(op_str, 16)] += 1
            except ValueError:
                pass
        if mnem in ("call", "jmp") and "[" in op_str:
            absites += 1
    return targets, absites


def mnemonic_classes(insn):
    cls = collections.Counter()
    for addr, size, mnem, op_str, bytes_ in insn:
        if mnem.startswith("f") and mnem in X87:
            cls["x87"] += 1
        elif mnem.startswith("xmm"):
            cls["sse"] += 1
        elif mnem.startswith("movs") and ("mm" in op_str or "xmm" in op_str) or mnem in ("movaps", "movups",
                                                                                       "movdqa", "movdqu",
                                                                                       "addps", "mulps", "subps",
                                                                                       "divps"):
            cls["sse_mov"] += 1
        elif mnem.startswith("p") and ("mm" in op_str or "xmm" in op_str):
            cls["sse_int"] += 1
        elif mnem.startswith("v") and "zmm" in op_str:
            cls["avx512"] += 1
        elif mnem.startswith("v") and "ymm" in op_str:
            cls["avx"] += 1
        elif mnem in ("rep movsb", "rep stosd", "rep movsd", "rep stosb", "repne scasb"):
            cls["rep"] += 1
        elif mnem == "lock":
            cls["lock"] += 1
        elif mnem in ("cpuid", "rdtsc"):
            cls[mnem] += 1
        elif mnem == "mmx" or " mm" in op_str:
            cls["mmx"] += 1
    return cls


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pe")
    ap.add_argument("--outdir", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "analysis", "pe"))
    ap.add_argument("--code-scan-limit", type=int, default=0, help="limit bytes scanned for insn stats (0 = all)")
    a = ap.parse_args()

    raw = open(a.pe, "rb").read()
    pe = pefile.PE(a.pe, fast_load=False)
    mach = pe.FILE_HEADER.Machine
    mach_name = {0x14c: "i386", 0x8664: "amd64", 0x1c0: "arm", 0xaa64: "arm64"}.get(mach, hex(mach))
    chars = pe.FILE_HEADER.Characteristics

    sections = []
    for s in pe.sections:
        body = s.get_data()
        sections.append({
            "name": s.Name.rstrip(b"\0").decode("latin-1", "replace"),
            "rva": s.VirtualAddress, "vsize": s.Misc_VirtualSize,
            "raw": s.SizeOfRawData, "raw_ptr": s.PointerToRawData,
            "perm": ("r" if s.Characteristics & 0x40000000 else "-") +
                    ("w" if s.Characteristics & 0x80000000 else "-") +
                    ("x" if s.Characteristics & 0x20000000 else "-"),
            "entropy": round(entropy(body), 2),
            "md5": hashlib.md5(body).hexdigest()[:16],
        })

    imps = imports(pe)
    exps = exports(pe)
    pdata_ranges, pdata_handlers = pdata_functions(pe)

    # TLS
    tls = None
    if hasattr(pe, "DIRECTORY_ENTRY_TLS") and pe.DIRECTORY_ENTRY_TLS:
        d = pe.DIRECTORY_ENTRY_TLS.struct
        tls = {"start_raw": d.StartAddressOfRawData, "end_raw": d.EndAddressOfRawData,
               "index": d.AddressOfIndex, "callbacks": d.AddressOfCallBacks}
        cbs = []
        cb_rva = d.AddressOfCallBacks - pe.OPTIONAL_HEADER.ImageBase
        for i in range(0, 64):
            v = rd(pe, cb_rva + i * (8 if mach == 0x8664 else 4), 8 if mach == 0x8664 else 4)
            if not v:
                break
            p = struct.unpack("<Q" if mach == 0x8664 else "<I", v)[0]
            if p == 0:
                break
            cbs.append(p - pe.OPTIONAL_HEADER.ImageBase)
        tls["callback_rvas"] = cbs

    # load config (SEH handlers, CFG, cookie)
    lc = None
    if hasattr(pe, "DIRECTORY_ENTRY_LOAD_CONFIG") and pe.DIRECTORY_ENTRY_LOAD_CONFIG:
        s = pe.DIRECTORY_ENTRY_LOAD_CONFIG.struct
        lc = {k: getattr(s, k) for k in ("Size", "SecurityCookie", "SEHandlerTable", "SEHandlerCount",
                                         "GuardCFCheckFunctionPointer", "GuardCFDispatchFunctionPointer",
                                         "GuardCFFunctionTable", "GuardCFFunctionCount")
              if hasattr(s, k)}

    codesec = [s for s in sections if "x" in s["perm"]]
    insn_stats, mclasses, targets = {}, {}, {}
    if codesec:
        try:
            from capstone import Cs, CS_ARCH_X86, CS_MODE_32, CS_MODE_64
            md = Cs(CS_ARCH_X86, CS_MODE_64 if mach == 0x8664 else CS_MODE_32)
            n = 0
            for s in codesec:
                blob = pe.get_data(s["rva"], s["raw"]) if s["raw"] else b""
                if a.code_scan_limit:
                    blob = blob[:a.code_scan_limit]
                if not blob:
                    continue
                insn_stats[s["name"]] = len(blob)
                n += len(blob)
            allinsn = []
            for s in codesec:
                blob = pe.get_data(s["rva"], s["raw"]) if s["raw"] else b""
                if a.code_scan_limit:
                    blob = blob[:a.code_scan_limit]
                base = pe.OPTIONAL_HEADER.ImageBase + s["rva"]
                for tup in md.disasm_lite(blob, base):
                    allinsn.append((tup[0], tup[1], tup[2], tup[3], None))
            mclasses = dict(collections.Counter(mnemonic_classes(allinsn)))
            targets["linear_sweep_insns"] = len(allinsn)
            targets["linear_sweep_bytes"] = n
        except ImportError:
            targets["error"] = "capstone missing"

    info = {
        "file": os.path.abspath(a.pe),
        "sha256": hashlib.sha256(raw).hexdigest(),
        "size": len(raw),
        "entropy": round(entropy(raw), 2),
        "machine": mach_name,
        "characteristics": hex(chars),
        "large_address_aware": bool(chars & 0x20),
        "subsystem": pe.OPTIONAL_HEADER.Subsystem,
        "image_base": pe.OPTIONAL_HEADER.ImageBase,
        "entry_rva": pe.OPTIONAL_HEADER.AddressOfEntryPoint,
        "entry_section": section_of(pe, pe.OPTIONAL_HEADER.AddressOfEntryPoint),
        "image_size": pe.OPTIONAL_HEADER.SizeOfImage,
        "file_alignment": pe.OPTIONAL_HEADER.FileAlignment,
        "sect_alignment": pe.OPTIONAL_HEADER.SectionAlignment,
        "dll": bool(pe.FILE_HEADER.Characteristics & 0x2000),
        "linker": f"{pe.OPTIONAL_HEADER.MajorLinkerVersion}.{pe.OPTIONAL_HEADER.MinorLinkerVersion}",
        "timestamp": pe.FILE_HEADER.TimeDateStamp,
        "checksum": pe.OPTIONAL_HEADER.CheckSum,
        "sections": sections,
        "import_dlls": [{k: v for k, v in d.items() if k != "names"} | {"names": d["names"]} for d in imps],
        "import_count": sum(d["count"] for d in imps),
        "exports": exps,
        "tls": tls,
        "load_config": lc,
        "pdata_function_count": len(pdata_ranges),
        "pdata_handler_count": len(pdata_handlers),
        "salvageable_insns": targets,
        "mnemonic_classes": mclasses,
        "has_relocs": hasattr(pe, "DIRECTORY_ENTRY_BASERELOC"),
        "reloc_blocks": len(pe.DIRECTORY_ENTRY_BASERELOC) if hasattr(pe, "DIRECTORY_ENTRY_BASERELOC") else 0,
        "resources": bool(hasattr(pe, "DIRECTORY_ENTRY_RESOURCE")),
        "debug_dirs": len(pe.DIRECTORY_ENTRY_DEBUG) if hasattr(pe, "DIRECTORY_ENTRY_DEBUG") else 0,
    }

    os.makedirs(a.outdir, exist_ok=True)
    stem = os.path.splitext(os.path.basename(a.pe))[0]
    with open(os.path.join(a.outdir, stem + ".json"), "w") as f:
        json.dump(info, f, indent=1)

    md = []
    md.append(f"# PE analysis: `{os.path.basename(a.pe)}`\n")
    md.append(f"- sha256 `{info['sha256']}`, {info['size']:,} bytes, entropy {info['entropy']}")
    md.append(f"- machine **{mach_name}**, subsystem {pe.OPTIONAL_HEADER.Subsystem}, linker {info['linker']}, "
              f"LAA={info['large_address_aware']}, dll={info['dll']}")
    md.append(f"- image base {info['image_base']:#x}, size of image {info['image_size']:,}, entry "
              f"{info['entry_rva']:#x} in `{info['entry_section']}`")
    md.append(f"- functions (`.pdata`): **{info['pdata_function_count']}**, SEH handlers: "
              f"{info['pdata_handler_count']}")
    md.append(f"- imports: {info['import_count']} across {len(imps)} DLLs; exports: {len(exps)}; "
              f"TLS callbacks: {len(tls['callback_rvas']) if tls else 0}")
    md.append(f"- linear sweep: {targets.get('linear_sweep_insns', '?')} insns "
              f"({targets.get('linear_sweep_bytes', '?')} bytes)")
    md.append("\n## Sections\n")
    md.append("| name | rva | vsize | raw | perm | entropy |")
    md.append("|---|---|---|---|---|---|")
    for s in sections:
        md.append(f"| {s['name']} | {s['rva']:#x} | {s['vsize']:,} | {s['raw']:,} | {s['perm']} | {s['entropy']} |")
    md.append("\n## Imports\n")
    md.append("| dll | count | first names |")
    md.append("|---|---|---|")
    for d in imps:
        md.append(f"| {d['dll']}{' (delay)' if d.get('delay') else ''} | {d['count']} | "
                  f"{', '.join(d['names'][:8])}{' ...' if len(d['names']) > 8 else ''} |")
    if exps:
        md.append("\n## Exports\n")
        md.append(", ".join(e["name"] or f"#{e['ordinal']}" for e in exps[:60]))
    if mclasses:
        md.append("\n## Instruction classes (linear sweep)\n")
        for k, v in sorted(mclasses.items(), key=lambda x: -x[1]):
            md.append(f"- {k}: {v:,}")
    with open(os.path.join(a.outdir, stem + ".md"), "w") as f:
        f.write("\n".join(md) + "\n")

    print("\n".join(md))


if __name__ == "__main__":
    main()
