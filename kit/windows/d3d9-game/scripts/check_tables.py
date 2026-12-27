#!/usr/bin/env python3
"""check_tables.py IR_DIR PE - every entry of every `jmp [reg*4+table]` must be in the lifter's function list (independent of the lifter)"""
import pefile,re,struct,sys
d,f=sys.argv[1:3]; pe=pefile.PE(f); b=pe.OPTIONAL_HEADER.ImageBase; m=pe.get_memory_mapped_image()
S={int(x.split()[0],16) for x in open(d+'/funclist.txt') if x.strip()}
R=[(s.VirtualAddress,s.VirtualAddress+s.Misc_VirtualSize) for s in pe.sections if s.Characteristics&0x20000000]
code=lambda o:0<=o<=len(m)-4 and any(a<=struct.unpack_from('<I',m,o)[0]-b<e for a,e in R)
miss=set();n=0
for x in re.finditer(rb'\xff\x24[\x85\x8d\x95\x9d\xad\xb5\xbd](....)',m,re.S):
    t=struct.unpack('<I',x[1])[0]-b
    if not 0<=t<len(m): continue
    for r in (range(0,4096),range(-1,-9,-1)):
        for k in r:
            if not code(t+4*k):
                if k==0: continue
                break
            n+=1; v=struct.unpack_from('<I',m,t+4*k)[0]-b
            if v not in S: miss.add(v)
print(f"{d}: {n} entries, {len(miss)} not lifted",[hex(v) for v in sorted(miss)[:6]])
