#!/usr/bin/env python3
"""fix_jtself.py IN.ll [OUT.ll] - jump-table targets whose first instruction is `mov r32, same r32` (compiler's zero extension).
The decoder drops that instruction, so pass_jt found no code at the target and sent it to the interpreter although the next instruction is lifted.
Rewrites the jt_interp block: zero-extend the register, branch to the next instruction's block. Function scoped, idempotent, llvm-as verified."""
import os, re, struct, subprocess, sys
H = os.path.dirname(os.path.abspath(__file__)); R = ['rax', 'rcx', 'rdx', 'rbx', 'rsp', 'rbp', 'rsi', 'rdi'] + ['r%d' % i for i in range(8, 16)]
code = open(os.environ.get('IMAGE') or H + '/../originals/UnityPlayer.so', 'rb').read(); n, = struct.unpack_from('<H', code, 56); off, = struct.unpack_from('<Q', code, 32)
seg = [struct.unpack_from('<IIQQQQQQ', code, off + 56 * i) for i in range(n)]
def at(va):
    for t, _, o, v, _, fs, _, _ in seg:
        if t == 1 and v <= va < v + fs: return code[o + va - v:o + va - v + 4]
def selfmov(va):
    b = at(va); rex = b[0] if b[0] in (0x40, 0x41, 0x44, 0x45) else 0; b = b[1:] if rex else b
    if b[0] not in (0x89, 0x8b) or b[1] < 0xc0: return None
    reg, rm = (b[1] >> 3 & 7) | (8 if rex & 4 else 0), (b[1] & 7) | (8 if rex & 1 else 0)
    return (R[reg], 3 if rex else 2) if reg == rm else None
src = sys.argv[1]; dst = sys.argv[2] if len(sys.argv) > 2 else src; L = open(src).read().split('\n'); done = skip = 0
i = 0; start = 0
while i < len(L):
    if L[i].startswith('define '): start = i
    m = re.match(r'jt_interp_([0-9a-f]+):', L[i])
    if m and '@__x86_interp' in L[i + 1]:
        va = int(m.group(1), 16); s = selfmov(va & 0xffffffff)
        if s:
            lab = 'dec_label_pc_%x' % (va + s[1]); e = i
            while L[e] != '}': e += 1
            if any(x.startswith(lab + ':') for x in L[start:e]):
                v = '%jt_self_' + m.group(1)
                L[i + 1:i + 3] = [f'  {v}_a = load i64, i64* @{s[0]}', f'  {v}_b = and i64 {v}_a, 4294967295', f'  store i64 {v}_b, i64* @{s[0]}', f'  br label %{lab}']; done += 1
            else: skip += 1; print('no lifted code after', hex(va))
    i += 1
if done:
    t = dst + '.tmp'; open(t, 'w').write('\n'.join(L)); subprocess.run([H + '/../tools/bin/llvm-as-14', '-o', '/dev/null', t], check=True); os.replace(t, dst)
print(f'fix_jtself {src}: {done} rewritten, {skip} left')
