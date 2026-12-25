#!/usr/bin/env python3
"""guest_patch.py PATCHES IR.ll... - small, named changes to lifted code, applied to the IR after the lift. Idempotent; only files that
change are rewritten, so only their objects are rebuilt. Fails if a patch matches nothing. PATCHES has one patch per line:
  hook RVA     the lifted function becomes f_exe_<rva>_orig; a C function f_exe_<rva> takes over for all callers
  nojump VA    the conditional jump at VA never jumps
  jump VA      the conditional jump at VA always jumps
Text after # is a comment."""
import re, sys
P = [l.split('#')[0].split() for l in open(sys.argv[1])]
P = [p for p in P if p]
hits = {tuple(p): 0 for p in P}
for f in sys.argv[2:]:
    s = old = open(f).read()
    for p in P:
        kind, a = p[0], int(p[1], 16)
        if kind == 'hook':
            n = f'f_exe_{a:x}'
            if f'@{n}_orig()' in s: hits[tuple(p)] += 1; continue
            d = f'define hidden i32 @{n}() {{'
            if d in s:
                s = s.replace(d, f'declare hidden i32 @{n}()\n\ndefine hidden i32 @{n}_orig() {{'); hits[tuple(p)] += 1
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
bad = [p for p, n in hits.items() if n != 1]
if bad: sys.exit(f'guest_patch: not applied exactly once: {bad}')
