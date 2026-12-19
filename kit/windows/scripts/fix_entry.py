#!/usr/bin/env python3
"""fix_entry.py - give every lifted function a separate entry block when its first label is a branch target.

A guest loop whose header is the function's first instruction branches back to the entry label. If that label is the
LLVM entry block, the AArch64 -O0 prologue (sub sp / str x30) is re-executed by the back-edge and the saved return
address is clobbered with the LR of the last call. Split: `entry_sec_<id>: br label %L_<hex>`.
"""
import re
import sys

DEF = re.compile(r"^define hidden i32 @f_(\w+?)\(\) \{$")
LBL = re.compile(r"^(L_[0-9a-f]+):$")


def fix(path):
    lines = open(path).read().split("\n")
    out, i, n = [], 0, 0
    while i < len(lines):
        line = lines[i]
        out.append(line)
        m = DEF.match(line) if line.startswith("define hidden") else None
        if m and i + 1 < len(lines) and LBL.match(lines[i + 1]):
            lbl = LBL.match(lines[i + 1]).group(1)
            k = i + 2
            hit = False
            while k < len(lines) and lines[k] != "}":
                if "%" + lbl in lines[k]:
                    hit = True
                    break
                k += 1
            if hit:
                out.append(f"entry_sec_{m.group(1)}:")
                out.append(f"  br label %{lbl}")
                n += 1
        i += 1
    open(path, "w").write("\n".join(out))
    return n


if __name__ == "__main__":
    print("entry blocks inserted:", sum(fix(p) for p in sys.argv[1:]))
