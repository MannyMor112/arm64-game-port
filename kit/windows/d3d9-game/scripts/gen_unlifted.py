#!/usr/bin/env python3
"""gen_unlifted.py - emit stubs for functions that are called but were not discovered as starts."""
import glob
import re

defined, decl = set(), set()
for f in glob.glob('build/ir/*/c*.ll'):
    for l in open(f):
        m = re.match(r"define hidden i32 @(\w+)\(", l)
        if m:
            defined.add(m.group(1))
        m = re.match(r"declare i32 @(f_\w+)\(", l)
        if m:
            decl.add(m.group(1))
# hooked functions (guest_patch.py) have their body in C
miss = sorted(n for n in decl - defined if n + '_orig' not in defined)
with open('src/gen/unlifted.c', 'w') as f:
    f.write('#include <stdint.h>\n#include "w32.h"\n\nint32_t w32_unlifted_call(uint32_t vma);\n')
    for n in miss:
        f.write(f"int32_t {n}(void) {{ return w32_unlifted_call(0x{n.rsplit('_', 1)[-1]}); }}\n")
print(f"{len(miss)} unlifted stubs")
