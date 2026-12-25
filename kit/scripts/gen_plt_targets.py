#!/usr/bin/env python3
"""PLT stub -> import table for wz / spike / stdcxx / gcc_s.
Supports .plt (16B, skip=1), .plt.sec (16B, skip=0), and .plt.got (8B or 16B, skip=0).
Writes build/ir/<image>/plt-targets.tsv.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from portconf import IRDIR, MAIN, TARGETS  # noqa: E402
from elftools.elf.elffile import ELFFile  # noqa: E402


def main():
    img = sys.argv[sys.argv.index("--image") + 1] if "--image" in sys.argv else MAIN
    T = TARGETS[img]
    BIN = T["bin"]
    B = T["B"]
    data = open(BIN, "rb").read()
    elf = ELFFile(open(BIN, "rb"))
    loads = [
        (g["p_vaddr"], g["p_vaddr"] + g["p_filesz"], g["p_offset"])
        for g in elf.iter_segments()
        if g["p_type"] == "PT_LOAD"
    ]

    def foff(v):
        return next(o + v - lo for lo, hi, o in loads if lo <= v < hi)

    dynsym = elf.get_section_by_name(".dynsym")
    slot2sym = {}
    for secname in (".rela.plt", ".rela.dyn"):
        sec = elf.get_section_by_name(secname)
        if sec is None:
            continue
        for r in sec.iter_relocations():
            t = r["r_info_type"]
            if t in (6, 7):  # R_X86_64_GLOB_DAT=6, R_X86_64_JUMP_SLOT=7
                slot2sym[r["r_offset"]] = (
                    dynsym.get_symbol(r["r_info_sym"]).name,
                    "JUMP_SLOT" if t == 7 else "GLOB_DAT",
                )

    rows = []
    has_sec = elf.get_section_by_name(".plt.sec") is not None
    plan = [(".plt.sec", 16, 0)] if has_sec else [(".plt", 16, 1)]
    pg = elf.get_section_by_name(".plt.got")
    if pg is not None:
        stride_pg = pg["sh_entsize"] if pg["sh_entsize"] in (8, 16) else (16 if has_sec else 8)
        plan.append((".plt.got", stride_pg, 0))

    for secname, stride, skip in plan:
        sec = elf.get_section_by_name(secname)
        if sec is None:
            continue
        a0, n = sec["sh_addr"], sec["sh_size"] // stride
        for k in range(skip, n):
            s = a0 + stride * k
            off = foff(s)
            q = off
            if data[q:q + 4] == b"\xf3\x0f\x1e\xfa":
                q += 4  # endbr64
            if data[q] == 0xf2:
                q += 1  # bnd
            if not (data[q] == 0xff and data[q + 1] == 0x25):
                raise AssertionError((secname, hex(s), data[off:off + stride].hex()))
            disp = struct.unpack_from("<i", data, q + 2)[0]
            slot = (q + 6 - off + s) + disp
            sym, ty = slot2sym[slot]
            rows.append((s, slot, ty, sym))

    d = os.path.join(IRDIR, img)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "plt-targets.tsv"), "w") as f:
        f.write("# stub(B+v)\tadapter symbol\tGOT slot(B+v)\treloc\timport\n")
        for s, slot, ty, sym in rows:
            f.write(f"0x{B + s:x}\tunknown_{B + s:x}\t0x{B + slot:x}\t{ty}\t{sym}\n")
    print(f"plt-targets[{img}]: {len(rows)} stubs ({sum(1 for r in rows if r[2] == 'JUMP_SLOT')} JUMP_SLOT)")


if __name__ == "__main__":
    main()
