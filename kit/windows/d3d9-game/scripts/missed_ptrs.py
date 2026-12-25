#!/usr/bin/env python3
"""missed_ptrs.py EXE FUNCLIST - code pointers stored in data sections whose target is not a lifted function start.
Each one is an UNLIFTED stub waiting to be called through a vtable or callback table."""
import sys, pefile, struct, collections
pe = pefile.PE(sys.argv[1], fast_load=True); base = pe.OPTIONAL_HEADER.ImageBase
starts = {int(l, 16) for l in open(sys.argv[2])}
mem = pe.get_memory_mapped_image()
code = [(s.VirtualAddress, s.VirtualAddress + s.Misc_VirtualSize) for s in pe.sections if s.Characteristics & 0x20000000]
is_code = lambda r: any(a <= r < b for a, b in code)
miss = collections.defaultdict(list)
for s in pe.sections:
    if s.Characteristics & 0x20000000 or s.Name.startswith(b'.rsrc'): continue
    for o in range(s.VirtualAddress, min(s.VirtualAddress + s.Misc_VirtualSize, len(mem) - 3), 4):
        r = struct.unpack_from('<I', mem, o)[0] - base
        if is_code(r) and r not in starts: miss[r].append(o)
def near(o):      # a neighbouring dword is a code pointer too: a real table, not stray data
    return any(is_code(struct.unpack_from('<I', mem, p)[0] - base) for p in (o - 4, o + 4) if 0 <= p < len(mem) - 3)
for r in sorted(miss):
    print(f"{base + r:x} align16={int(r % 16 == 0)} table={int(any(map(near, miss[r])))} refs={len(miss[r])} prev={mem[r-6:r].hex()} code={mem[r:r+6].hex()} at={base + miss[r][0]:x}")
