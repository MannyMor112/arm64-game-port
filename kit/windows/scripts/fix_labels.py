#!/usr/bin/env python3
"""fix_labels.py - insert missing `L_<vma>:` labels where a branch references an emitted-but-unlabelled address."""
import re
import sys

ref = re.compile(r"%L_([0-9a-f]+)")
defn = re.compile(r"^L_([0-9a-f]+):")
pc = re.compile(r"^  store volatile i64 (\d+), i64\* @_asm_program_counter$")


def fix(path):
    lines = open(path).read().split("\n")
    out, i, n = [], 0, 0
    while i < len(lines):
        if not lines[i].startswith("define hidden"):
            out.append(lines[i]); i += 1; continue
        j = i + 1
        while j < len(lines) and lines[j] != "}":
            j += 1
        body = lines[i:j + 1]
        defined = {m.group(1) for m in (defn.match(l) for l in body) if m}
        refd = set()
        for l in body:
            if "label %L_" in l:
                refd.update(ref.findall(l))
        for m in refd - defined:
            want = str(int(m, 16))
            for k, l in enumerate(body):
                pm = pc.match(l)
                if pm and (pm.group(1) == want or int(pm.group(1)) & 0x0FFFFFFF == int(m, 16)):
                    ins = k
                    while ins > 0 and body[ins - 1].startswith("L_"):
                        ins -= 1
                    prev = body[ins - 1].strip() if ins > 0 else ""
                    add = []
                    if prev and not prev.startswith(("br ", "ret ", "unreachable", "switch ")):
                        add.append(f"  br label %L_{m}")
                    add.append(f"L_{m}:")
                    body[ins:ins] = add
                    n += 1
                    break
        # labels with no reachable pc marker: land on a fresh block that returns
        still = set()
        for l in body:
            if "label %L_" in l:
                still.update(ref.findall(l))
        have = {m.group(1) for m in (defn.match(x) for x in body) if m}
        for m in sorted(still - have):
            body.insert(len(body) - 1, f"L_{m}:")
            body.insert(len(body) - 1, f"  %land{m} = load i32, i32* @eax")
            body.insert(len(body) - 1, f"  ret i32 %land{m}")
        # a branch to the entry label needs a separate entry block
        if body and body[0].startswith("define"):
            first = next((k for k, l in enumerate(body) if l.startswith("L_")), None)
            if first is not None:
                entry = body[first].rstrip(":")
                if sum(1 for l in body if f"%{entry}" in l) > 1:
                    body[first:first] = [f"  br label %{entry}", f"{entry}_e:"]
                    body[0:0] = []
        out.extend(body)
        i = j + 1
    open(path, "w").write("\n".join(out))
    return n


if __name__ == "__main__":
    total = sum(fix(p) for p in sys.argv[1:])
    print(f"inserted {total} labels")
