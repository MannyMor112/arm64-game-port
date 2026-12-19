#!/usr/bin/env python3
"""fix_ir.py - post-lift IR repairs that are cheaper than re-lifting (all idempotent, all text-local).

  * `i32 0x..` literals -> decimal (LLVM only allows hex for i64+)
  * `i128* @eax` loads/stores -> the 32-bit register with zext/trunc
  * `store i32 .. , i32* @<8/16-bit reg>` -> the base register with a mask
  * missing labels (fix_labels.py)
  * blocks that end without a terminator (append `ret i32` of eax)
"""
import glob
import re
import sys

import fix_labels

GPR = "eax|ecx|edx|ebx|esp|ebp|esi|edi"
R8 = {"al": ("eax", 0), "cl": ("ecx", 0), "dl": ("edx", 0), "bl": ("ebx", 0),
      "ah": ("eax", 8), "ch": ("ecx", 8), "dh": ("edx", 8), "bh": ("ebx", 8)}
R16 = {"ax": "eax", "cx": "ecx", "dx": "edx", "bx": "ebx", "sp": "esp", "bp": "ebp", "si": "esi", "di": "edi"}

hex32 = re.compile(r"(i32 )(0x[0-9a-fA-F]+)")
ld128 = re.compile(r"  %(\w+) = load i128, i128\* @(" + GPR + r")\n  %\1 = zext i32 %\1z to i128\n")
st128 = re.compile(r"  store i128 %(\w+), i128\* @(" + GPR + r")\n")
store8 = re.compile(r"  store i32 ([^,]+), i32\* @(al|cl|dl|bl|ah|ch|dh|bh)\n")


def repair(path):
    s = open(path).read()
    s = hex32.sub(lambda m: m.group(1) + str(int(m.group(2), 16)), s)
    s = ld128.sub(lambda m: f"  %zf{m.group(1)} = load i32, i32* @{m.group(2)}\n"
                            f"  %{m.group(1)} = zext i32 %zf{m.group(1)} to i128\n", s)
    s = st128.sub(lambda m: f"  %xtf{m.group(1)} = trunc i128 %{m.group(1)} to i32\n"
                            f"  store i32 %xtf{m.group(1)}, i32* @{m.group(2)}\n", s)

    def wr8(m):
        val, name = m.group(1), m.group(2)
        if name in R16:
            return m.group(0)
        base, sh = R8[name]
        mask = 0xFFFFFEFF if sh else 0xFFFFFF00
        t = f"w8_{abs(hash((path, m.start(), name))) % 1000000}"
        pre = [f"  %{t}o = load i32, i32* @{base}", f"  %{t}m = and i32 %{t}o, {mask}",
               f"  %{t}v = and i32 {val}, 255"]
        if sh:
            pre.append(f"  %{t}s = shl i32 %{t}v, {sh}")
            pre.append(f"  %{t}r = or i32 %{t}m, %{t}s")
        else:
            pre.append(f"  %{t}r = or i32 %{t}m, %{t}v")
        pre.append(f"  store i32 %{t}r, i32* @{base}")
        return "\n".join(pre) + "\n"
    s = store8.sub(wr8, s)
    # MMX registers are 64-bit
    s = re.sub(r"  %(\w+) = load i128, i128\* @(mm[0-7])\n",
               lambda m: f"  %{m.group(1)}m = load i64, i64* @{m.group(2)}\n  %{m.group(1)} = zext i64 %{m.group(1)}m to i128\n", s)
    s = re.sub(r"  store i128 %(\w+), i128\* @(mm[0-7])\n",
               lambda m: f"  %{m.group(1)}t = trunc i128 %{m.group(1)} to i64\n  store i64 %{m.group(1)}t, i64* @{m.group(2)}\n", s)
    open(path, "w").write(s)
    fix_labels.fix(path)
    # blocks without a terminator: a label or `}` directly after a non-terminator instruction
    lines = s.split("\n")
    lines = open(path).read().split("\n")
    out = []
    for i, line in enumerate(lines):
        nxt = lines[i + 1] if i + 1 < len(lines) else ""
        cur = line.strip()
        if cur and not cur.startswith((";", "#", "declare", "define", "}", "target", "@", "attributes")):
            newblock = nxt.startswith("L_") or nxt == "}"
            term = cur.startswith(("br ", "ret ", "unreachable", "switch ", "indirectbr", "resume "))
            if newblock and not term:
                out.append(line)
                out.append("  %tailr = load i32, i32* @eax")
                out.append("  ret i32 %tailr")
                continue
        out.append(line)
    open(path, "w").write("\n".join(out))
    return 1


if __name__ == "__main__":
    files = sys.argv[1:] or sorted(glob.glob("build/ir/*/c*.ll"))
    print("repaired", sum(repair(f) for f in files), "files")
