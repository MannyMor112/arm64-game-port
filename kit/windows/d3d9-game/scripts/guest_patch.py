#!/usr/bin/env python3
"""guest_patch.py PATCHES IR.ll... - small, named changes to lifted code, applied to the IR after the lift. Idempotent; only files that
change are rewritten, so only their objects are rebuilt. Fails if a patch matches nothing. PATCHES has one patch per line:
  hook RVA     the lifted function becomes f_exe_<rva>_orig; a C function f_exe_<rva> (f_<id>_<rva> for ID+RVA) takes over for all callers
  nojump VA    the conditional jump at VA never jumps
  jump VA      the conditional jump at VA always jumps
  costack VA NEXT  the instruction at VA loads esp with a coroutine's own stack: go on at NEXT, on a host stack of its own (src/w32/guest_jmp.c);
               lift_images.sh makes NEXT a function entry, so lift again after adding one
  after VA FN  calls the C function void FN(void) after the instruction at VA; it sees and may change the register bank.
               A long function can be lifted in parts that repeat each other's code: every copy gets the call
An address may be ID+RVA with ID from scripts/images.txt (images that are lifted for another base); then only files in a folder ID are searched.
Text after # is a comment."""
import re, sys
P = [l.split('#')[0].split() for l in open(sys.argv[1])]
P = [p for p in P if p]
hits = {tuple(p): 0 for p in P}
bases = {}
if any('+' in p[1] for p in P): bases = {x[0]: int(x[2], 16) for x in map(str.split, open('scripts/images.txt'))}
for f in sys.argv[2:]:
    img = f.split('/')[-2] if '/' in f else ''
    if bases and not any(p[1].startswith(img + '+') or '+' not in p[1] for p in P): continue
    s = old = open(f).read()
    for p in P:
        kind = p[0]
        if '+' in p[1]:
            i, r = p[1].split('+')
            if i != img: continue
            a = bases[i] + int(r, 16)
        else: a = int(p[1], 16)
        if kind == 'hook':
            n = f"f_{i}_{int(r, 16):x}" if '+' in p[1] else f'f_exe_{a:x}'
            if f'@{n}_orig()' in s: hits[tuple(p)] += 1; continue
            d = f'define hidden i32 @{n}() {{'
            if d in s:
                s = s.replace(d, f'declare hidden i32 @{n}()\n\ndefine hidden i32 @{n}_orig() {{'); hits[tuple(p)] += 1
        elif kind == 'after':
            i, call = -1, f'call void @{p[2]}()\n  '
            while (i := s.find(f'store volatile i64 {a}, i64* @_asm_program_counter', i + 1)) >= 0:
                j = s.index('store volatile i64', i + 5); hits[tuple(p)] += 1
                if s[j - len(call):j] != call: s = s[:j] + call + s[j:]
                if f'declare void @{p[2]}()' not in s: s += f'\ndeclare void @{p[2]}()\n'
        elif kind == 'costack':
            i = s.find(f'store volatile i64 {a}, i64* @_asm_program_counter')
            if i < 0: continue
            nx = bases[p[2].split('+')[0]] + int(p[2].split('+')[1], 16) if '+' in p[2] else int(p[2], 16)
            j = i + re.search(r'store (?:volatile )?i32 [^\n]*@esp[^\n]*\n', s[i:]).end(); call = f'  call void @w32_co_start(i32 {nx})\n'; hits[tuple(p)] += 1
            if not s.startswith(call, j): s = s[:j] + call + s[j:]
            if 'declare void @w32_co_start(i32)' not in s: s += '\ndeclare void @w32_co_start(i32)\n'
        else:
            i = s.find(f'store volatile i64 {a}, i64* @_asm_program_counter')
            if i < 0: continue
            j = s.index('\n  br ', i); e = s.index('\n', j + 1)
            assert s.find('store volatile i64', i + 5) > j, p
            line = s[j:e]
            new = re.sub(r'br i1 [%\w]+,', 'br i1 ' + ('true' if kind == 'jump' else 'false') + ',', line)
            assert 'br i1' in line, (p, line)
            s = s[:j] + new + s[e:]; hits[tuple(p)] += 1
    if s != old: open(f, 'w').write(s); print('patched', f)
bad = [p for p, n in hits.items() if n != 1 and not (p[0] == 'after' and n)]
if bad: sys.exit(f'guest_patch: not applied exactly once (after: at least once): {bad}')
