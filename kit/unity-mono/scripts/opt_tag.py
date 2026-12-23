#!/usr/bin/env python3
"""opt_tag.py IN.ll OUT.ll - prepare one lifted module for an optimising compile (shipping build only).
1. drops the volatile per-instruction @_asm_program_counter stores (debug aid; they block every optimisation);
2. TBAA: accesses through a register-bank global (@rax, @xmm0, ...) and guest memory accesses (pointer from inttoptr in the same
   function) are tagged as two disjoint types. Guest code can never address the bank, so a guest store must not force the
   optimiser to reload registers. Everything else stays untagged (may alias both). Function scoped, no change of semantics."""
import re, sys
B, G = ', !tbaa !900001', ', !tbaa !900002'
PC = re.compile(r'^  store volatile i64 \d+, i64\* @_asm_program_counter$')
DEF = re.compile(r'^\s+(%[\w.$]+) = inttoptr ')
ACC = re.compile(r'^\s+(?:%[\w.$]+ = )?(?:load|store) ')
PTR = re.compile(r'\* (%[\w.$]+|@[\w.$]+|(?:bitcast|getelementptr)[^@]*\(.*?@([\w.$]+)[^)]*\)+)(?:, align \d+)?$')
bank = set(l.split(' ')[0][1:] for l in open(__file__.rsplit('/', 2)[0] + '/src/globals.ll') if re.match(r'^@\w+ = hidden global (i\d+|double) ', l))
n = dict(pc=0, bank=0, guest=0, other=0); loc = set(); out = open(sys.argv[2], 'w')
for l in open(sys.argv[1]):
    s = l.rstrip('\n')
    if s.startswith('define '): loc = set()
    elif s.startswith('  '):
        if PC.match(s): n['pc'] += 1; continue
        m = DEF.match(s)
        if m: loc.add(m.group(1))
        elif ACC.match(s) and ' atomic ' not in s and '!' not in s:
            m = PTR.search(s); p = m.group(1) if m else ''
            if p[:1] == '@' and p[1:] in bank or m and m.group(2) in bank: s += B; n['bank'] += 1
            elif p in loc: s += G; n['guest'] += 1
            else: n['other'] += 1
            out.write(s + '\n'); continue
    out.write(l)
out.write('\n!900000 = !{!"x86 lifted"}\n!900003 = !{!"register bank", !900000, i64 0}\n!900004 = !{!"guest memory", !900000, i64 0}\n'
          '!900001 = !{!900003, !900003, i64 0}\n!900002 = !{!900004, !900004, i64 0}\n')
print('opt_tag', n)
