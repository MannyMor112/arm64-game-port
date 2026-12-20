#!/usr/bin/env python3
"""fix_missing_labels.py - insert labels for `br label %L_x` whose target instruction was emitted inside an
earlier block (misaligned mid-instruction start, bug class W13).  Patches the emitted .ll in place.

usage: fix_missing_labels.py <ir-dir-with-c*.ll> <load-base-hex>
"""
import glob
import os
import re
import sys


def main():
    irdir = sys.argv[1]
    base = int(sys.argv[2], 16)
    fixed = 0
    for f in sorted(glob.glob(os.path.join(irdir, "c*.ll"))):
        txt = open(f).read()
        changed = False
        out = []
        pos = 0
        for m in re.finditer(r"define hidden i32 @f_\w+\(\) \{\n(.*?)\n\}\n", txt, re.S):
            out.append(txt[pos:m.start()])
            body = m.group(1)
            defs = set(re.findall(r"^(L_[0-9a-f]+):", body, re.M))
            refs = set(re.findall(r"label %(L_[0-9a-f]+)", body))
            lines = body.split("\n")
            for lab in sorted(refs - defs):
                a = int(lab[2:], 16)
                for i, l in enumerate(lines):
                    mm = re.search(r"store volatile i64 (\d+),", l)
                    if mm and int(mm.group(1)) - base == a:
                        lines.insert(i, f"  br label %{lab}")
                        lines.insert(i + 1, f"{lab}:")
                        changed = True
                        fixed += 1
                        break
                else:
                    print("unresolved", f, lab)
            name = re.search(r"@f_(\w+)", m.group(0)).group(1)
            out.append("define hidden i32 @f_" + name + "() {\n" + "\n".join(lines) + "\n}\n")
            pos = m.end()
        out.append(txt[pos:])
        if changed:
            open(f, "w").write("".join(out))
    print(f"inserted {fixed} labels")


if __name__ == "__main__":
    main()
