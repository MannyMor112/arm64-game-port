#!/usr/bin/env python3
"""helpers_ae.py ALL.ll OUT.ll - instruction helpers as available_externally bodies (for build_helpers_bc.sh).
Functions that touch a mutable global keep only a declaration: that state must exist once, in the runtime."""
import re, sys
L = open(sys.argv[1]).read().split('\n'); mut = set(); head = []; fns = []; i = 0
while i < len(L):
    l = L[i]
    if l.startswith('define '):
        j = i
        while L[j] != '}': j += 1
        fns.append(L[i:j + 1]); i = j + 1; continue
    m = re.match(r'^(@[\w.$]+) = (.*)$', l)
    if m:
        if ' alias ' in l: i += 1; continue
        if ' constant ' not in l and ' external ' not in ' ' + m.group(2):
            mut.add(m.group(1)); i += 1; continue
    if l.startswith('target triple'): l = 'target triple = "aarch64-unknown-linux-gnu"'
    head.append(re.sub(r' "(target-features|target-cpu)"="[^"]*"', '', l)); i += 1
name = lambda f: re.search(r'(@[\w.$]+)\(', f[0]).group(1)
refs = {name(f): set(re.findall(r'@[\w.$]+', '\n'.join(f[1:]))) for f in fns}
internal = {name(f) for f in fns if f[0].startswith('define internal')}
bad = {n for n, r in refs.items() if r & mut}
while True:                                       # a dropped static function takes its callers with it
    more = {n for n, r in refs.items() if n not in bad and r & bad & internal}
    if not more: break
    bad |= more
out = []
for f in fns:
    n = name(f)
    if n in bad:
        if n in internal: continue
        h = re.sub(r'(local_unnamed_addr|unnamed_addr)', '', f[0]); h = re.sub(r'\s(align \d+ )?(personality .*)?\{\s*$', '', h)
        out.append(re.sub(r'^define ', 'declare ', h)); continue
    if n not in internal: f[0] = f[0].replace('define ', 'define available_externally ', 1)
    out += f
open(sys.argv[2], 'w').write('\n'.join(head[:4] + out[:0] + head[4:] + out) + '\n')
print(f'helpers: {len(fns) - len(bad)} inlinable, {len(bad)} kept as calls: {" ".join(sorted(bad))}')
