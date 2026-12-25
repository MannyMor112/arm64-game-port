#!/usr/bin/env python3
"""derive_arity.py - estimate each import's argument count from its call sites (stdcall cleanup for unknown APIs).

For every `ff 15 <iat>` call site, walk backwards over the argument-setup run and count the stack words the callee
must pop: consecutive `push` instructions, or (MSVC's argument-area form) the `sub esp, N` that allocated the area,
minus the words the same area serves for locals (conservatively N/4 capped by the number of `mov [esp+k]` seen).

Output: TSV `iat<TAB>arity` on stdout; the generator uses it when w32_shims has no entry for the name.
"""
import collections
import sys

from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from lift_pe import PE

PUSH = {0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x68, 0x6A}


def sites(pe, iat):
    pat = bytes([0xFF, 0x15]) + (pe.base + iat).to_bytes(4, "little")
    out = []
    for lo, hi in pe.code_ranges:
        blob = pe.code_bytes(lo, hi - lo)
        i = blob.find(pat)
        while i >= 0:
            out.append(lo + i)
            i = blob.find(pat, i + 1)
    return out


def estimate(pe, site):
    """words the callee pops at this call site"""
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    start = max(pe.code_ranges[0][0], site - 160)
    blob = pe.code_bytes(start, site - start)
    insns = []
    for i in md.disasm(blob, pe.base + start):
        if i.address - pe.base + i.size > site:
            break
        insns.append(i)
    pushes = 0
    area = 0
    marked = 0
    maxoff = -1
    for i in reversed(insns):
        b = i.bytes[0]
        if b in PUSH:
            pushes += 1
            continue
        if i.mnemonic == "mov" and i.op_str.startswith("dword ptr [esp"):
            marked += 1
            try:
                off = int(i.op_str.split("[esp")[1].split("]")[0].replace(" + ", "").strip() or "0", 0)
            except ValueError:
                off = 0
            maxoff = max(maxoff, off)
            continue
        if i.mnemonic in ("mov", "lea") and "esp" not in i.op_str:
            continue
        if i.mnemonic == "sub" and i.op_str.startswith("esp, "):
            try:
                area = int(i.op_str.split(", ")[1], 0)
            except ValueError:
                area = 0
            break
        break
    if pushes:
        return pushes
    if maxoff >= 0:
        return (maxoff + 4) // 4
    if area:
        return min(area // 4, marked)
    return 0


def main():
    pe = PE(sys.argv[1])
    worst = collections.defaultdict(int)
    for imp in pe.imports:
        n = 0
        for s in sites(pe, imp["iat"]):
            n = max(n, estimate(pe, s))
        worst[imp["iat"]] = n
    for iat, n in sorted(worst.items()):
        print(f"{iat:#x}\t{n}")


if __name__ == "__main__":
    main()
