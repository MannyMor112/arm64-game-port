#!/usr/bin/env python3
"""fix_fallthru.py [--detect] IN.ll [OUT.ll] - synthesized pop+ret where the x86 code does not return (bug class L33).

mini_lifter ends a function piece with `ret` when the next pc is the entry of another piece. If the last x86 instruction
is neither a ret, a jump nor a trap, control really falls through to pc+len. The pop+ret is replaced by
  br label %dec_label_pc_<next>             when that label is in the same function (merged piece)
  musttail call @function_<next>() ; ret    when <next> is a function entry (cross-function fall-through)
  resolver tail call (__ij_resolve(<next>)) when <next> is in the middle of another function (hand-written asm)
The same three forms repair a `jmp imm` lifted as pop+ret and a jcc to another function that lost its branch (the
condition is rebuilt from the flag globals, pass_cfrepair.cond_lines).
`call next; next: pop r` (get-pc) split at next: the pop is dropped, a plain return stays.
For a call as the last instruction the site is kept if the callee is noreturn (list files) and rewritten otherwise only
if <next> is a known label/function; the rest is reported. Idempotent, function scoped, verified by llvm-as.
"""
import collections, os, re, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lift_common import *
from pass_cfrepair import cond_lines
det = '--detect' in sys.argv; a = [x for x in sys.argv[1:] if not x.startswith('--')]
src = a[0]; dst = a[1] if len(a) > 1 else None
ins = insn_map(); starts = {int(x[1]) for x in load_funclist()}
PRE = [r'^define ', r'^}', r'^; 0x[0-9a-f]', r'^dec_label_pc_', r'^  %ir[0-9]* = load i64, i64\* @rsp', r'call i64 @', r'^  br ']
nor = set()
f = os.environ.get('DF_NORETURN_FILE')
if f and os.path.exists(f): nor |= {l.strip() for l in open(f) if l.strip()}
NRI = {'exit', '_exit', 'abort', '__stack_chk_fail', '__assert_fail', '__chk_fail', 'longjmp', '__longjmp_chk', '__cxa_throw',
       '__cxa_rethrow', '_Unwind_Resume', '__cxa_pure_virtual', '__cxa_throw_bad_array_new_length', '__cxa_bad_cast', '__cxa_bad_typeid', '__cxa_call_unexpected'}
p = os.path.join(os.path.dirname(os.path.abspath(src)), '..', 'plt-targets.tsv')
for l in open(p):
    q = l.rstrip('\n').split('\t')
    if l[0] != '#' and len(q) >= 5 and q[4].strip() in NRI: nor.add(f'unknown_{int(q[0], 16):x}')
g = subprocess.Popen(['grep', '-n'] + [x for k in PRE for x in ('-e', k)] + [src], stdout=subprocess.PIPE, text=True, env={**os.environ, 'LC_ALL': 'C'})
sites = []; st = collections.Counter(); fn = None; pc = None; call = None; labs = set(); mk = set(); pend = []
def where(nx): return 'label' if nx in labs else 'func' if nx in starts else 'midblock' if nx in mk else 'none'
def flush():
    for ln, pc, call in pend:
        l, mn, op = ins[pc]; nx = pc + l
        if mn[0] == 'j':                          # jmp imm lifted as pop+ret
            dt = direct_target(pc)
            if mn != 'jmp' or not dt or call: st['odd_' + mn] += 1; rep.append((fn, pc, 'ODD', mn, op, call)); continue
            t = where(dt[1]); st['jmp->' + t] += 1; sites.append((ln, 'ret', pc, dt[1], t)); rep.append((fn, pc, 'jmp', op, t)); continue
        k = 'call' if mn == 'call' else 'insn'
        if mn == 'call' and call == f'function_{nx:x}':   # get-pc `call next; next: pop r`: the callee ran the rest and popped OUR caller's address
            st['getpc'] += 1; sites.append((ln, 'getpc', pc, nx, 'func')); rep.append((fn, pc, 'getpc')); continue
        if mn == 'call' and call is None: st['call_indirect_last'] += 1; continue
        if mn == 'call' and call in nor: st['call_noreturn'] += 1; continue
        t = where(nx); nmn = ins.get(nx, (0, 'undecoded'))[1]; st[f'{k}->{t}'] += 1
        if k == 'call' and (nmn in ('int3', 'ud2', 'hlt', 'undecoded', 'nop') or t == 'none'): st['  call_then_trap_or_pad'] += 1; continue
        if k == 'insn' and nmn == 'undecoded': st['insn_then_undecoded'] += 1; rep.append((fn, pc, 'UNDECODED next')); continue
        rep.append((fn, pc, k, call, t, nmn)); sites.append((ln, 'ret', pc, nx, t))
    for ln, pc in jcc:
        dt = direct_target(pc); t = where(dt[1]); st['jcc_dropped->' + t] += 1; sites.append((ln, 'jcc', pc, dt[1], t)); rep.append((fn, pc, 'jcc', ins[pc][1], t))
rep = []; jcc = []; jp = None         # jp: jcc pc whose group has shown no `br i1` yet
JCCS = set(JCC)
for l in g.stdout:
    ln, _, s = l.partition(':'); c = s[0]
    if c == ';' or c == '}':
        if jp: jcc.append((int(ln), jp)); jp = None
    if c == 'd':
        if s.startswith('define'): fn = re.search(r'@([\w.$]+)\(', s).group(1); labs = set(); mk = set(); pend = []; jcc = []; pc = None; call = None; jp = None
        else:
            m = re.match(r'dec_label_pc_([0-9a-f]+):', s)
            if m:
                labs.add(int(m.group(1), 16))
                if jp: jcc.append((int(ln), jp)); jp = None
    elif c == ';':
        m = re.match(r'; 0x([0-9a-f]+)', s); pc = int(m.group(1), 16); mk.add(pc); call = None
        if pc in ins and ins[pc][1] in JCCS: jp = pc
    elif c == '}': flush(); fn = None
    elif s.startswith('  br '):
        if jp:
            if not s.startswith('  br i1'): jcc.append((int(ln), jp))
            jp = None
    elif 'call i64 @' in s:
        m = re.search(r'call i64 @((?:function|unknown)_[0-9a-f]+)\(\)', s)
        if m: call = m.group(1)
    elif pc is not None:
        if pc not in ins: st['pc_not_in_map'] += 1; continue
        mn = ins[pc][1]
        if 'ret' in mn or mn in ('int3', 'ud2', 'hlt'): continue
        if jp: jp = None; st['odd_jcc_popret'] += 1; rep.append((fn, pc, 'ODD jcc+popret')); continue
        pend.append((int(ln), pc, call))
print(f'fix_fallthru {os.path.relpath(src)}:', dict(st), 'to_fix', len(sites))
for r in rep[:int(os.environ.get('FT_SHOW', '0'))]: print('  ', r[0], hex(r[1]), *r[2:])
if det: sys.exit(0)
L = open(src).read().split('\n') if sites else None
if not sites:
    if dst and os.path.abspath(dst) != os.path.abspath(src): import shutil; shutil.copyfile(src, dst)
    sys.exit(0)
PR = [re.compile(x) for x in (r'^\s+%ir\d+ = load i64, i64\* @rsp', r'^\s+%is\d+ = add i64 %ir\d+, 8', r'^\s+store i64 %is\d+, i64\* @rsp',
                              r'^\s+%it\d+ = load i64, i64\* @rax', r'^\s+ret i64 %it\d+')]
need = set(); n = 0
def goto(nx, t, u):
    if t == 'label': return [f'  br label %dec_label_pc_{nx:x}']
    if t == 'func': need.add(f'function_{nx:x}'); return [f'  %{u} = musttail call i64 @function_{nx:x}()', f'  ret i64 %{u}']
    return [f'  %{u}f = call i64* @__ij_resolve(i64 {nx})', f'  %{u}p = bitcast i64* %{u}f to i64 ()*', f'  %{u} = musttail call i64 %{u}p()', f'  ret i64 %{u}']
for ln, k, pc, nx, t in sorted(sites, reverse=True):
    i = ln - 1; u = f'ft{pc:x}_{ln}'
    if k == 'getpc':
        if not all(PR[q].match(L[i + q]) for q in range(5)): print('ERROR: unexpected pop+ret shape at line', ln); sys.exit(3)
        L[i:i + 3] = []                       # keep `load rax; ret`, no second pop
    elif k == 'ret':
        if not all(PR[q].match(L[i + q]) for q in range(5)): print('ERROR: unexpected pop+ret shape at line', ln); sys.exit(3)
        L[i:i + 5] = goto(nx, t, u)
    else:
        L[i:i] = cond_lines(ins[pc][1], u) + [f'  br i1 %cfr{u}c, label %{u}_t, label %{u}_f', f'{u}_t:'] + goto(nx, t, u) + [f'{u}_f:'] + ([f'  br label %{L[i].split(":")[0]}'] if re.match(r'^[\w.$]+:', L[i]) else [])
    n += 1
txt = '\n'.join(L)
have = set(re.findall(r'^(?:define|declare)[^@\n]*@(function_[0-9a-f]+)\(', txt, re.M))
if '@__ij_resolve(' in txt and 'declare i64* @__ij_resolve(' not in txt: txt += '\ndeclare i64* @__ij_resolve(i64)\n'
for x in sorted(need - have): txt += f'\ndeclare i64 @{x}()\n'
tmp = dst + '.tmp'; open(tmp, 'w').write(txt)
if subprocess.run(['llvm-as-14', tmp, '-o', '/dev/null']).returncode: print('ERROR: llvm-as rejected the result'); sys.exit(4)
os.replace(tmp, dst); print(f'fix_fallthru: {n} fixed; verified + written {dst}')
