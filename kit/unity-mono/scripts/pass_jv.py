#!/usr/bin/env python3
"""pass_jv.py IN.ll OUT.ll - value dispatch for PIC jump tables that Stage A could not parse (base hoisted / copied /
spilled, index clobbered ...). Site: `jmp reg` still in resolver-tail form (pass_c: %jc<site>t -> __ij_resolve) with a
`movsxd r, [b + i*4]` in the 40 instructions before it. Targets: for every `lea r, [rip+X]` of the same IR function the
int32 table at X is read while X+entry is an instruction of this function or a function entry. Before the resolver call:
  switch i64 %jc<site>t, label %jvd_<site> [ i64 <pc>, label %<block of pc> ... ]   jvd_<site>: <unchanged resolver tail>
A superfluous target is harmless (value compare), a missing one still reaches the resolver. Idempotent (`; JV-DONE`),
function scoped, verified by llvm-as."""
import bisect, os, re, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lift_common import *
from cdconf import B
src, dst = sys.argv[1:3]
from tcconf import ROOT
IMGF = {'player': 'UnityPlayer.so'}.get(os.environ.get('DF_IMAGE', ''))
import glob, shutil
def done_nochange(msg):
    print(msg)
    if os.path.abspath(src) != os.path.abspath(dst): shutil.copyfile(src, dst)
    sys.exit(0)
if not IMGF: done_nochange('pass_jv: image without config, skipped')
d = open(os.environ.get('IMAGE') or os.path.join(ROOT, 'originals', IMGF), 'rb').read()
ph, = struct.unpack_from('<Q', d, 32); pn, = struct.unpack_from('<H', d, 56)
S = [x for x in (struct.unpack_from('<IIQQQQQQ', d, ph + 56 * i) for i in range(pn)) if x[0] == 1 and not x[1] & 2]
def i32(va):
    for _, _, o, v, _, fs, _, _ in S:
        if v <= va and va + 4 <= v + fs: return struct.unpack_from('<i', d, o + va - v)[0]
ins = insn_map(); starts = {int(x[1]) for x in load_funclist()}; keys = sorted(ins)
L = open(src).read().split('\n')
# table starts: every rip-relative lea target of the chunk + the tables Stage A parsed
RIP = re.compile(r'\[rip ([+-]) (0x[0-9a-f]+|\d+)\]')
TB = {a - B + v[0] + int(m.group(2), 0) * (1 if m.group(1) == '+' else -1) for a, v in ins.items() if v[1] == 'lea' and (m := RIP.search(v[2]))}
import json
TB |= {int(t['table'], 16) for t in json.load(open(os.path.join(ROOT, 'analysis/player/jump-tables.json')))['tables']}; TB = sorted(TB)
SITE = re.compile(r'^\s+%jc([0-9a-f]+)rf = call i64\* @__ij_resolve\(i64 (%jc[0-9a-f]+t)\)')
RIP = re.compile(r'\[rip ([+-]) (0x[0-9a-f]+|\d+)\]')
TERM = re.compile(r'^\s+(br |ret |switch |unreachable)')
defs = []; cur = None
DONE = {int(m.group(1), 16) for l in L if l.lstrip().startswith('; J') and (m := re.match(r'^\s*; J[TV]-DONE (?:0x)?([0-9a-f]+)', l))}
for i, l in enumerate(L):
    if l.startswith('define'): cur = [i, None, []]
    elif l == '}' and cur: cur[1] = i; cur[2] and defs.append(cur); cur = None
    elif cur and '@__ij_resolve(' in l and (m := SITE.match(l)):
        if int(m.group(1), 16) not in DONE: cur[2].append((i, int(m.group(1), 16), m.group(2)))
edits = []; st = dict(sites=0, no_table=0, targets=0, split=0, tail_defs=0); bad = []; need = set()
for i0, i1, sites in defs:
    js = []
    for ln, pc, v in sites:
        k = bisect.bisect_left(keys, pc)
        if ins.get(pc, (0, ''))[1] == 'jmp' and any(ins[x][1] == 'movsxd' and '*4' in ins[x][2] for x in keys[max(0, k - 40):k]): js.append((ln, pc, v))
    if not js: continue
    mk = {int(L[i][4:], 16): i for i in range(i0, i1) if L[i].startswith('; 0x')}
    tg = set(); bases = set()
    for a in mk:
        if a not in ins: continue
        n, mn, op = ins[a]
        if mn != 'lea' or not (m := RIP.search(op)): continue
        bases.add(a - B + n + int(m.group(2), 0) * (1 if m.group(1) == '+' else -1))
    for x in bases:
        k = bisect.bisect_right(TB, x); lim = (TB[k] - x) // 4 if k < len(TB) else 4096; t = []     # a table ends where the next one starts
        while len(t) < min(lim, 4096) and (e := i32(x + 4 * len(t))) is not None and (B + x + e in mk or B + x + e in starts): t.append(B + x + e)
        if len(t) >= 2: tg |= set(t)
    if not tg: st['no_table'] += len(js); bad += [hex(pc) for _, pc, _ in js]; continue
    lab = {}
    for t in tg:
        if t not in mk:
            lab[t] = f'jvt_{i0}_{t:x}'; need.add(t); st['tail_defs'] += 1; continue
        j = mk[t] - 1
        while not L[j].strip() or L[j].startswith(';'): j -= 1
        m = re.match(r'^([\w.$]+):', L[j])
        if m: lab[t] = m.group(1)
        elif L[j].startswith('define'): lab[t] = None
        else:
            lab[t] = f'jv_{t:x}'; st['split'] += 1
            edits.append((mk[t], [f'  br label %{lab[t]}', f'{lab[t]}:']))    # after a terminator the br is the implicit numbered block
    for ln, pc, v in js:
        st['sites'] += 1; st['targets'] += len(tg)
        edits.append((ln, [f'; JV-DONE {pc:x}', f'  switch i64 {v}, label %jvd_{pc:x} ['] + [f'    i64 {t}, label %{lab[t]}' for t in sorted(tg) if lab[t]] + ['  ]', f'jvd_{pc:x}:']))
    for t in sorted(t for t in tg if t not in mk):
        edits.append((i1, [f'{lab[t]}:', f'  %{lab[t]}r = musttail call i64 @function_{t:x}()', f'  ret i64 %{lab[t]}r']))
print('pass_jv:', st, 'no_table:', ' '.join(bad[:20]))
if not edits: done_nochange('pass_jv: nothing to do')
E2 = {}
for ln, x in edits: E2.setdefault(ln, []).extend(x)
out = []
for i, l in enumerate(L):
    if i in E2: out += E2[i]
    out.append(l)
txt = '\n'.join(out); have = set(re.findall(r'^(?:define|declare)[^@\n]*@(function_[0-9a-f]+)\(', txt, re.M))
for t in sorted(need):
    if f'function_{t:x}' not in have: txt += f'\ndeclare i64 @function_{t:x}()\n'
tmp = dst + '.tmp'; open(tmp, 'w').write(txt)
if subprocess.run(['llvm-as-14', tmp, '-o', '/dev/null']).returncode: print('ERROR: llvm-as rejected', tmp); sys.exit(4)
os.replace(tmp, dst); print('pass_jv: verified + written', dst)
