#!/usr/bin/env python3
"""check_esp.py - static verifier for the lifted i386 IR's guest esp accounting.

Every lifted function starts with esp as the caller left it (the return address on top).  Inside a function the
IR tracks esp symbolically (`%rN = load @esp`, `%spN = sub i32 %rN, K`, `store i32 %spN, i32* @esp`), so the
delta from entry is a constant along any path.  At a `ret` the delta must be 4 (pop the return address) plus the
`ret imm16` operand.  A mismatch means the lifted code does not reproduce the x86 stack effect: the caller's
`pop ebp`/`leave` then reads the wrong slot (bug class W12 in the skill).

usage: check_esp.py <ir-dir> <pe-path> [--prefix game_] [--max N]
"""
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from capstone import Cs, CS_ARCH_X86, CS_MODE_32  # noqa: E402

from lift_pe import PE  # noqa: E402

LOAD_R = re.compile(r"^\s*%(\w+) = load i32, i32\* @esp$")
ADDSP = re.compile(r"^\s*%(\w+) = (add|sub) i32 %(\w+), (\d+)$")
STORE_SP = re.compile(r"^\s*store i32 %(\w+), i32\* @esp$")
PC = re.compile(r"^\s*store volatile i64 (\d+), i64\* @_asm_program_counter$")
LABEL = re.compile(r"^(L_[0-9a-f]+):$")
BR1 = re.compile(r"^\s*br label %(L_[0-9a-f]+)$")
BR2 = re.compile(r"^\s*br i1 .*, label %(L_[0-9a-f]+), label %(L_[0-9a-f]+)$")
RET = re.compile(r"^\s*ret i32 ")
CALL = re.compile(r"^\s*%\w+ = call i32 (@f_\w+|%\w+)\(\)$")


def first_ret_pop(pe, md, rva):
    """bytes the callee pops at its first ret: 4 + ret imm16 (cdecl = 4)"""
    try:
        for ins in md.disasm(pe.code_bytes(rva, 0x400), pe.base + rva):
            if ins.mnemonic == "ret":
                return 4 + (int(ins.op_str, 0) if ins.op_str else 0)
            if ins.mnemonic in ("jmp", "int3", "ud2"):
                break
    except Exception:
        pass
    return 4


def blocks_of(text):
    """split a function body into ordered blocks: {label: [lines]} plus the entry label"""
    out = {}
    cur = None
    for line in text.splitlines():
        m = LABEL.match(line)
        if m:
            cur = m.group(1)
            out[cur] = []
            continue
        if cur is not None:
            out[cur].append(line)
    return out


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("irdir")
    ap.add_argument("pe")
    ap.add_argument("--prefix", default="")
    ap.add_argument("--max", type=int, default=40)
    a = ap.parse_args()
    irdir, pe_path, pfx, maxrep = a.irdir, a.pe, a.prefix, a.max
    pe = PE(pe_path)
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    bad = []
    checked = 0
    callee_pop = {}
    for f in sorted(glob.glob(os.path.join(irdir, "c*.ll"))):
        text = open(f).read()
        for m in re.finditer(r"define hidden i32 @f_" + re.escape(pfx) + r"([0-9a-f]+)\(\) \{\n(.*?)\n\}\n", text, re.S):
            start = int(m.group(1), 16)
            body = m.group(2)
            bl = blocks_of(body)
            entry = "L_%x" % start
            if entry not in bl:
                continue
            delta = {entry: 0}
            vals = {}
            work = [entry]
            seen = set()
            while work:
                lab = work.pop()
                if lab in seen or lab not in bl:
                    continue
                seen.add(lab)
                d = delta[lab]
                pc = None
                terminated = False
                for line in bl[lab]:
                    pm = PC.match(line)
                    if pm:
                        pc = int(pm.group(1))
                        continue
                    lm = LOAD_R.match(line)
                    if lm:
                        vals[lm.group(1)] = d
                        continue
                    am = ADDSP.match(line)
                    if am:
                        tgt, op, src, k = am.group(1), am.group(2), am.group(3), int(am.group(4))
                        if k >= 1 << 31:                  # i32 constant printed as a large positive: -k
                            k -= 1 << 32
                            op = "add" if op == "sub" else "sub"
                        if src in vals:
                            vals[tgt] = vals[src] - k if op == "sub" else vals[src] + k
                        continue
                    sm = STORE_SP.match(line)
                    if sm:
                        if sm.group(1) in vals:
                            d = vals[sm.group(1)]
                        continue
                    cm = CALL.match(line)
                    if cm:
                        # non-tail call: the callee's ret pops the slot the caller pushed (4) plus any stdcall
                        # args; model cdecl (pop 4 -> net 0) for indirect/import calls, the callee's own ret
                        # imm for lifted callees
                        if os.environ.get("DBG") == f"{start:x}":
                            print("DBG call", lab, cm.group(1))
                        if cm.group(1).startswith("@f_" + pfx):
                            t = int(cm.group(1)[len("@f_" + pfx):], 16)
                            n = callee_pop.get(t)
                            if n is None:
                                n = first_ret_pop(pe, md, t)
                                callee_pop[t] = n
                            d += n
                        else:
                            d += 4          # cdecl callee pops the return slot; stdcall args show as mismatches
                        continue
                    if "musttail call" in line:
                        # a tail call transfers with no return slot: the guest esp must be exactly as at entry
                        if d & 0xFFFFFFFF:
                            bad.append((start, lab, d, 0, pc - pe.base if pc else None))
                        terminated = True
                        break
                    if RET.match(line):
                        if os.environ.get("DBG") == f"{start:x}":
                            print("DBG ret", lab, "d=", d, "pc=", hex(pc) if pc else None)
                        checked += 1
                        want = 4
                        if pc is not None:
                            ins = next(md.disasm(pe.code_bytes(pc - pe.base, 8), pc), None)
                            if ins and ins.mnemonic == "ret" and ins.op_str:
                                want += int(ins.op_str, 0)
                        if (d - want) & 0xFFFFFFFF:
                            bad.append((start, lab, d, want, pc - pe.base if pc else None))
                        terminated = True
                        break
                    b2 = BR2.match(line)
                    if b2:
                        for t in b2.groups():
                            if t in bl:
                                if t in delta and ((delta[t] - d) & 0xFFFFFFFF):
                                    bad.append((start, t, delta[t], d, None))
                                else:
                                    delta[t] = d
                                    work.append(t)
                        terminated = True
                        break
                    b1 = BR1.match(line)
                    if b1:
                        if os.environ.get("DBG") == f"{start:x}":
                            print("DBG br", lab, "->", b1.group(1), "d=", d)
                        t = b1.group(1)
                        if t in bl:
                            if t in delta and delta[t] != d:
                                bad.append((start, t, delta[t], d, None))
                            else:
                                delta[t] = d
                                work.append(t)
                        terminated = True
                        break
                _ = terminated
    print(f"checked {checked} ret sites")
    if bad:
        print(f"{len(bad)} mismatches (function, block, got, want, ret-rva):")
        for s, lab, got, want, rva in bad[:maxrep]:
            print(f"  f_{pfx}{s:x} {lab} got {got} want {want}" + (f"  ret at {rva:#x}" if rva is not None else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
