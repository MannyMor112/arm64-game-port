#!/usr/bin/env python3
"""flag_local.py OUTDIR IR.ll... (all chunks of ONE image) - keep the x86 condition flags inside a function.

The lifter keeps cf pf zf sf of af in thread-local variables, so every function has to store the flags of its last arithmetic before each call and
return, although compiled x86 code never looks at them there. This pass follows the flags through the whole image and gives each function its own
copy (an alloca, which LLVM turns into registers or drops). The shared variables are written and read only where a flag really crosses:
  in(F)    flags F may read before it writes them: every direct caller stores them first, F loads them at its start
  out(F)   flags some direct caller of F reads after the call: F stores them before it returns, the caller loads them again
  helpers  runtime functions that read or write flags: all flags stored before and loaded after
Calls through a pointer are taken to follow the calling conventions (flags dead); reads that would need one are counted and printed."""
import re, sys, os
FL = ['cf', 'pf', 'zf', 'sf', 'of', 'af']; BIT = {f: 1 << i for i, f in enumerate(FL)}; ALL = 63; CROSS = 31       # af serves decimal arithmetic only: never passed between functions
C, P, Z, S, O, A = 1, 2, 4, 8, 16, 32
FPU_FLAGS = {25, 26, 27, 28}; FPU_COND = set(range(67, 75))
SAFE = re.compile(r'w32_(parity|imul_\w+|mul_\w+|i?div\w*|bswap|sext\w+|in|out|enter|int|cpuid|rdtsc_\w+|undef|hlt|bitop|bit|bsf|bsr|setjmp_slot|guest_longjmp|import_call)$|cdi_\w+$|__ij_resolve$|llvm\.|_?setjmp')
def helper(name, args):
    """(flags read, flags written) by a runtime function, (0, 0) for most. A shift by a count of 0 keeps the flags: no compiler counts on that."""
    a = [x.split()[-1] for x in args.split(',')] if args.strip() else []; k = int(a[0]) if a and a[0].lstrip('-').isdigit() else None
    if SAFE.match(name): return 0, 0
    if name == 'w32_fpu': return 0, 0
    if name == 'w32_fpu_reg': return (0, ALL) if k in FPU_FLAGS else (ALL, 0) if k in FPU_COND else (0, 0)
    if name in ('w32_shift', 'w32_shld', 'w32_shrd', 'w32_sahf', 'w32_unpack_flags'): return 0, ALL
    if name == 'w32_rotate': return (0 if a[2] in ('1', '2') else C), C | O
    if name in ('w32_lahf', 'w32_pack_flags'): return ALL, 0
    if name == 'w32_string': return (ALL, ALL) if k in STR_CMP or k is None else (0, 0)
    return ALL, ALL
STR_CMP = {4, 5}
R_ACC = re.compile(r'(?:(%\S+) = load i1, i1\* @([cpzsoa]f)\b)|(?:store i1 (\S+), i1\* @([cpzsoa]f)\b)')
R_CALL = re.compile(r'(musttail )?call \S+(?: \S+)? (@[\w.]+|%\w+)\(([^)]*)\)')
class F: pass
def parse(lines):                       # -> blocks {label: [ops, succ]}, ops: ('r',bit) ('w',bit) ('c',callee|None) ('t',) ('ret',)
    f = F(); f.b = {}; f.order = []; cur = None
    for n, l in enumerate(lines):
        if l and l[0] not in ' \t}' and l.endswith(':'):
            cur = l[:-1]; f.b[cur] = [[], []]; f.order.append(cur); continue
        if cur is None: continue
        s = l.strip(); o, su = f.b[cur]
        m = R_ACC.match(s)
        if m: o.append(('r', BIT[m.group(2)]) if m.group(2) else ('w', BIT[m.group(4)])); continue
        if 'call ' in s:
            m = R_CALL.search(s); assert m, s
            c = m.group(2)
            if c[0] == '%': o.append(('c', None, n))
            elif c.startswith('@f_'): o.append(('c', c[1:], n))
            elif c[1:].startswith('fc_'): pass           # C functions called by guest_patch.py (prefix of the port)
            else:
                r, w = helper(c[1:], m.group(3))
                if r or w: o.append(('t', r, w))
            continue
        if s.startswith('br ') or s.startswith('switch ') or s.startswith('indirectbr'): su += re.findall(r'label %([\w.$-]+)', s)
        elif s.startswith('i32 ') and 'label %' in s: su += re.findall(r'label %([\w.$-]+)', s)        # switch cases, one per line
        elif s.startswith('ret '): o.append(('ret',))
    return f
def main():
    out, files = sys.argv[1], sys.argv[2:]; os.makedirs(out, exist_ok=True)
    fn = {}; text = {}
    for p in files:
        L = open(p).read().split('\n'); text[p] = L; i = 0
        while i < len(L):
            if L[i].startswith('define ') and '@f_' in L[i]:
                if not L[i + 1].endswith(':'): L.insert(i + 1, 'entry:')            # written by hand (guest_patch.py)
                j = i
                while L[j] != '}': j += 1
                name = re.search(r'@(f_\w+)\(', L[i]).group(1); fn[name] = parse(L[i + 1:j]); i = j
            i += 1
    IN = {k: 0 for k in fn}; OUT = {k: 0 for k in fn}; ext = {}
    def flow(k, note=None):              # live flags at the start of each block, backwards
        f = fn[k]; live = {b: 0 for b in f.b}; ch = True
        def back(b, note):
            ops, su = f.b[b]; x = 0
            for s in su: x |= live[s]
            for o in reversed(ops):
                if o[0] == 'ret': x = OUT[k]
                elif o[0] == 'r': x |= o[1]
                elif o[0] == 'w': x &= ~o[1]
                elif o[0] == 't': x = x & ~(o[2] if o[1] != ALL else 0) | o[1]
                elif o[0] == 'c':
                    if note is not None: note.append((o[1], x, o[2]))
                    # the callee may or may not write a flag that is needed afterwards: it is handed in as well (in the callee's in-set through OUT)
                    x = IN.get(o[1], 0)
            return x
        while ch:
            ch = False
            for b in reversed(f.order):
                x = back(b, None)
                if x != live[b]: live[b] = x; ch = True
        if note is not None:
            for b in f.order: back(b, note)
        return live[f.order[0]]
    work = True; rounds = 0
    while work:
        work = False; rounds += 1
        for k in fn:
            note = []; x = flow(k, note) & CROSS
            if x != IN[k]: IN[k] = x; work = True
            for c, need, _ in note:
                need &= CROSS
                if need and c in OUT and OUT[c] | need != OUT[c]: OUT[c] |= need; work = True
    ind = 0; un = 0
    for k in fn:
        note = []; flow(k, note); ind += sum(1 for c, n, _ in note if c is None and n & CROSS); un += sum(1 for c, n, _ in note if c and c not in fn and n & CROSS)
    ni = sum(1 for k in fn if IN[k]); no = sum(1 for k in fn if OUT[k])
    print(f'{len(fn)} functions, {rounds} rounds: {ni} take flags in, {no} hand flags out, reads after a call through a pointer: {ind}, after a missing function: {un}')
    if os.environ.get('STAT'): return
    def sync(bits, u):                   # local copies -> shared variables
        return [x for f in FL if BIT[f] & bits for x in (f'  %fls{u}{f} = load i8, i8* %fl_{f}', f'  %flt{u}{f} = trunc i8 %fls{u}{f} to i1', f'  store i1 %flt{u}{f}, i1* @{f}')]
    def back(bits, u):
        return [x for f in FL if BIT[f] & bits for x in (f'  %flr{u}{f} = load i1, i1* @{f}', f'  %flz{u}{f} = zext i1 %flr{u}{f} to i8', f'  store i8 %flz{u}{f}, i8* %fl_{f}')]
    for p in files:
        L = text[p]; o = []; k = None; u = 0
        for n, l in enumerate(L):
            if k is None:
                o.append(l); m = re.search(r'@(f_\w+)\(', l) if l.startswith('define ') else None
                if m: k = m.group(1); first = True; note = []; flow(k, note); after = {n + 1 + j: x for _, x, j in note}
                continue
            if l == '}': o.append(l); k = None; continue
            if first and l.endswith(':'):                                # entry block
                first = False; o.append(l); o += [f'  %fl_{f} = alloca i8' for f in FL]
                o += [f'  store i8 0, i8* %fl_{f}' for f in FL if not BIT[f] & IN[k]]; u += 1; o += back(IN[k], u); continue
            t = l.strip(); m = R_ACC.match(t)
            if m:
                u += 1
                if m.group(2): o += [f'  %flv{u} = load i8, i8* %fl_{m.group(2)}', f'  {m.group(1)} = trunc i8 %flv{u} to i1']
                else: o += [f'  %flv{u} = zext i1 {m.group(3)} to i8', f'  store i8 %flv{u}, i8* %fl_{m.group(4)}']
                continue
            if 'call ' in t:
                m = R_CALL.search(t); c = m.group(2); u += 1
                if c[0] == '%' or c.startswith('@f_'):
                    x = after.get(n, 0); g = c[1:] if c[0] == '@' else None
                    o += sync(IN.get(g, 0), u); o.append(l)
                    if not m.group(1): o += back(x & CROSS, u)
                    continue
                if c == '@w32_shift':
                    o.append(l.replace('@w32_shift(', '@w32_shift_l(').rstrip()[:-1] + ''.join(f', i8* %fl_{f}' for f in FL[:5]) + ')'); continue
                r, w = (0, 0) if c.startswith('@fc_') else helper(c[1:], m.group(3))
                o += sync(r, u); o.append(l); o += back(w, u); continue
            if t.startswith('ret ') and not o[-1].strip().split('= ')[-1].startswith('musttail'): u += 1; o += sync(OUT[k], u)
            o.append(l)
        q = os.path.join(out, os.path.basename(p)); new = '\n'.join(o) + '\ndeclare i32 @w32_shift_l(i32, i32, i32, i32, i8*, i8*, i8*, i8*, i8*)\n'
        if not os.path.exists(q) or open(q).read() != new: open(q, 'w').write(new)
        else: os.utime(q)
if __name__ == '__main__': main()
