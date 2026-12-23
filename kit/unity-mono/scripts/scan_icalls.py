#!/usr/bin/env python3
"""scan_icalls.py - ABI audit of managed->native boundaries: walks ECMA-335 metadata of the shipped Managed/*.dll and lists
InternalCall methods whose signature is not plain 'integers/pointers/floats' under both SysV x86-64 and AAPCS64:
by-value structs, >6 integer args, >8 float args. Output: analysis/icalls.tsv + summary. (No game code is executed.)
"""
import collections, glob, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tcconf import GAME, ANALYSIS
PRIM = {1: 'void', 2: 'i', 3: 'i', 4: 'i', 5: 'i', 6: 'i', 7: 'i', 8: 'i', 9: 'i', 10: 'i', 11: 'i', 12: 'f', 13: 'd',
        14: 'i', 0x18: 'i', 0x19: 'i', 0x1c: 'i'}
SIZE = {2: 1, 3: 2, 4: 1, 5: 1, 6: 2, 7: 2, 8: 4, 9: 4, 10: 8, 11: 8, 12: 4, 13: 8, 0x18: 8, 0x19: 8}

class PE:
    def __init__(s, p):
        d = s.d = open(p, 'rb').read(); pe = struct.unpack_from('<I', d, 0x3c)[0]
        n = struct.unpack_from('<H', d, pe + 6)[0]; o = struct.unpack_from('<H', d, pe + 20)[0]; opt = pe + 24
        dd = opt + (112 if struct.unpack_from('<H', d, opt)[0] == 0x20b else 96)
        s.sec = [struct.unpack_from('<IIII', d, opt + o + 40 * i + 8) for i in range(n)]
        cli = s.off(struct.unpack_from('<I', d, dd + 14 * 8)[0]); m = s.off(struct.unpack_from('<I', d, cli + 8)[0])
        q = m + 16 + struct.unpack_from('<I', d, m + 12)[0]; k = struct.unpack_from('<H', d, q + 2)[0]; q += 4; st = {}
        for _ in range(k):
            a, z = struct.unpack_from('<II', d, q); e = d.index(b'\0', q + 8); st[d[q + 8:e].decode()] = m + a
            q = (e + 4 - (q + 8)) // 4 * 4 + q + 8
        s.S, s.B = st['#Strings'], st.get('#Blob', 0); s.tables(st.get('#~') or st['#-'])
    def off(s, rva):
        for vs, va, rs, ro in s.sec:
            if va <= rva < va + max(vs, rs): return ro + rva - va
        raise ValueError(hex(rva))
    def str(s, i): return s.d[s.S + i:s.d.index(b'\0', s.S + i)].decode('utf8', 'replace')
    def u(s, p):
        b = s.d[p]
        if b < 0x80: return b, p + 1
        if b < 0xc0: return (b & 0x3f) << 8 | s.d[p + 1], p + 2
        return (b & 0x1f) << 24 | s.d[p + 1] << 16 | s.d[p + 2] << 8 | s.d[p + 3], p + 4
    def blob(s, i): return s.u(s.B + i)[1]
    def tables(s, t):
        d = s.d; hs = d[t + 6]; valid = struct.unpack_from('<Q', d, t + 8)[0]; p = t + 24; R = {}
        for i in range(64):
            if valid >> i & 1: R[i] = struct.unpack_from('<I', d, p)[0]; p += 4
        if hs & 0x40: p += 4
        ST, GU, BL = (4 if hs & b else 2 for b in (1, 2, 4))
        ix = lambda *ts: 4 if max(R.get(x, 0) for x in ts) >= 65536 else 2
        def cod(bits, *ts): return 4 if max(R.get(x, 0) for x in ts) >= 1 << (16 - bits) else 2
        tdr = cod(2, 2, 1, 27)
        C = {0: [2, ST, GU, GU, GU], 1: [cod(2, 0, 26, 35, 1), ST, ST], 2: [4, ST, ST, tdr, ix(4), ix(6)], 3: [ix(4)],
             4: [2, ST, BL], 5: [ix(6)], 6: [4, 2, 2, ST, BL, ix(8)], 7: [ix(8)], 8: [2, 2, ST], 9: [ix(2), tdr],
             10: [cod(3, 2, 1, 26, 6, 27), ST, BL], 11: [2, cod(2, 4, 8, 23), BL], 12: [cod(5, *range(0, 45)), cod(3, 6, 10), BL],
             13: [cod(1, 4, 8), BL], 14: [2, cod(2, 2, 6, 32), BL], 15: [2, 4, ix(2)]}
        s.T = {}
        for i in sorted(R):
            if i not in C: break
            w = C[i]; rows = []; f = '<' + ''.join({2: 'H', 4: 'I'}[x] for x in w); z = sum(w)
            for r in range(R[i]): rows.append(struct.unpack_from(f, d, p)); p += z
            s.T[i] = rows
        s.packsize = {r[2] - 1: r[1] for r in s.T.get(15, [])}

types = {}; pes = {}
for p in sorted(glob.glob(os.path.join(GAME, '*_Data/Managed/*.dll'))):
    try: pes[p] = PE(p)
    except Exception as e: print('skip', os.path.basename(p), repr(e)); continue
    t = pes[p].T; td = t.get(2, [])
    for i, r in enumerate(td):
        types[(pes[p].str(r[2]), pes[p].str(r[1]))] = (pes[p], i)

def tname(pe, coded):
    k, i = coded & 3, (coded >> 2) - 1
    r = pe.T[2 if k == 0 else 1][i]
    return (pe.str(r[2]), pe.str(r[1])) if k < 2 else None

def layout(pe, name, depth=0):
    """flat list of (kind,size) for a value type; [('?',0)] when unknown"""
    q = types.get(name)
    if not q or depth > 6: return [('?', 0)]
    pe, i = q; td = pe.T[2]; lo = td[i][4] - 1; hi = td[i + 1][4] - 1 if i + 1 < len(td) else len(pe.T[4]); out = []
    for f in pe.T[4][lo:hi]:
        if f[0] & 0x10: continue
        p = pe.blob(f[2]) + 1
        while pe.d[p] in (0x1f, 0x20): p = pe.u(p + 1)[1]
        e = pe.d[p]
        if e == 0x11: out += layout(pe, tname(pe, pe.u(p + 1)[0]), depth + 1)
        elif e in SIZE: out.append((PRIM[e], SIZE[e]))
        else: out.append(('i', 8))
    return out or [('i', 1)]

def ty(pe, p):
    d = pe.d
    while d[p] in (0x1f, 0x20): p = pe.u(p + 1)[1]
    e = d[p]; p += 1
    if e == 0x10 or e == 0x0f:
        if e == 0x0f and d[p] == 1: return 'i', p + 1
        return 'i', ty(pe, p)[1]
    if e == 0x11:
        c, p = pe.u(p); n = tname(pe, c); l = layout(pe, n)
        if len(l) == 1 and l[0][0] != '?': return l[0][0], p
        return ('S', '.'.join(n), tuple(l)), p
    if e == 0x12: return 'i', pe.u(p)[1]
    if e == 0x1d: return 'i', ty(pe, p)[1]
    if e == 0x14:
        p = ty(pe, p)[1]; r, p = pe.u(p); n, p = pe.u(p)
        for _ in range(n): p = pe.u(p)[1]
        n, p = pe.u(p)
        for _ in range(n): p = pe.u(p)[1]
        return 'i', p
    if e == 0x15:
        p = ty(pe, p)[1]; n, p = pe.u(p)
        for _ in range(n): p = ty(pe, p)[1]
        return 'i', p
    if e in (0x13, 0x1e): return 'i', pe.u(p)[1]
    return PRIM.get(e, '?'), p

out = []; c = collections.Counter()
for path, pe in pes.items():
    td = pe.T.get(2, []); me = pe.T.get(6, [])
    for i, t in enumerate(td):
        for m in me[t[5] - 1:(td[i + 1][5] - 1 if i + 1 < len(td) else len(me))]:
            if not m[1] & 0x1000: continue
            c['icalls'] += 1
            p = pe.blob(m[4]); cc = pe.d[p]; p += 1; n, p = pe.u(p); ret, p = ty(pe, p); a = ['i'] if cc & 0x20 else []
            for _ in range(n): x, p = ty(pe, p); a.append(x)
            ni = sum(x == 'i' for x in a); nf = sum(x in 'fd' for x in a if isinstance(x, str)); why = []
            if any(isinstance(x, tuple) for x in a + [ret]): why.append('struct')
            if ni > 6: why.append('int>6')
            if nf > 8: why.append('fp>8')
            if ni > 6 and nf > 8: why.append('MIX')
            for w in why: c[w] += 1
            out.append((os.path.basename(path), f"{pe.str(t[2])}.{pe.str(t[1])}::{pe.str(m[3])}", ','.join(why) or 'plain', repr(ret), repr(a)))
with open(os.path.join(ANALYSIS, 'icalls.tsv'), 'w') as f:
    f.write('# dll\tmethod\tclass\tret\targs\n'); f.writelines('\t'.join(r) + '\n' for r in out)
print(dict(c))
for r in out:
    if 'struct' in r[2] and r[0] not in ('mscorlib.dll', 'System.dll'): print(r)
