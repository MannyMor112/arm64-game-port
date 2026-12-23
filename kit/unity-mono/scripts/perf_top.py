#!/usr/bin/env python3
"""perf_top.py <run dir> [rows] - profile of a running game (perf.data in the run dir): per thread, then self time per symbol; JIT frames named by the game (input "pmip")."""
import collections, os, re, subprocess, sys, time
d = sys.argv[1]; N = int(sys.argv[2]) if len(sys.argv) > 2 else 40
o = subprocess.run(['perf', 'script', '-i', d + '/perf.data', '-G', '-F', 'comm,tid,ip,sym,dso'], capture_output=True, text=True).stdout
R = []
for l in o.splitlines():
    m = re.match(r'\s*(.*?)\s+(\d+)\s+([0-9a-f]+) (.*?) \((.*)\)$', l)
    if m: R.append(m.groups())
jit = sorted({ip for _, _, ip, s, so in R if s == '[unknown]' and not so.endswith('.so') and '.so.' not in so and 'kernel' not in so})
nm = {}
if jit:
    p = d + '/pmip'; out = p + '.out'
    if os.path.exists(out): os.remove(out)
    open(p, 'w').write('\n'.join(jit) + '\n'); open(d + '/input', 'a').write('pmip 0 0\n')
    for _ in range(60):
        if os.path.exists(out): break
        time.sleep(.5)
    if os.path.exists(out):
        for l in open(out):
            a, _, s = l.strip().partition(' '); s = re.sub(r'\s*\[?\{?0x.*', '', s).strip(); nm[a] = 'JIT ' + (s if s != '?' else '? (not Mono: shader code)')
T = collections.Counter(); S = collections.Counter(); C = collections.defaultdict(collections.Counter)
for c, t, ip, s, so in R:
    b = os.path.basename(so)
    n = nm.get(ip) or (f'{b}+?' if s == '[unknown]' else f'{s}  [{b}]' if 'colonists' not in b else s)
    T[c + ' ' + t] += 1; S[n] += 1; C[c + ' ' + t][n] += 1
n = len(R); print(n, 'samples')
for k, v in T.most_common(10): print(f'{100*v/n:5.1f}% {k:28s}', '; '.join(f'{x[:60]} {100*y/v:.0f}%' for x, y in C[k].most_common(4)))
print()
for k, v in S.most_common(N): print(f'{100*v/n:5.2f}% {k[:150]}')
