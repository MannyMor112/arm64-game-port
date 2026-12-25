#!/usr/bin/env python3
"""opt_tag.py IN.ll OUT.ll - prepare one lifted module for an optimising compile (lift_chunks.py runs it for -O2 and up).
1. Drops the volatile per-instruction @_asm_program_counter stores: a debug aid that blocks most optimisation. The store that
   belongs to an indirect transfer stays, because the resolver reads it: C++ exceptions recognise the unwinder's context
   install by its pc (src/eh.c), and the fatal messages print it. If a resolver call has no store in its own block, the
   last store of every block of that function stays.
   Direct calls lose their pc, so crash reports of an -O2 build are coarser: debug with -O0 or -O1.
2. TBAA: accesses through a register-bank global (@rax, @xmm0, ...) and guest memory accesses (pointer from inttoptr in the same
   function) are tagged as two disjoint types. Guest code can never address the bank, so a guest store must not force the
   optimiser to reload registers. Everything else stays untagged (may alias both).
Function scoped, idempotent."""
import os, re, sys
B, G = ', !tbaa !900001', ', !tbaa !900002'
PC = re.compile(r'^  store volatile i64 \d+, i64\* @_asm_program_counter$')
DEF = re.compile(r'^\s+(%[\w.$]+) = inttoptr ')
ACC = re.compile(r'^\s+(?:%[\w.$]+ = )?(?:load|store) ')
PTR = re.compile(r'\* (%[\w.$]+|@[\w.$]+|(?:bitcast|getelementptr)[^@]*\(.*?@([\w.$]+)[^)]*\)+)(?:, align \d+)?$')
LABEL = re.compile(r'^[\w.$]+:')
GLOBALS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'src/globals.ll')


def keep_pcs(body):
    """indices of the pc stores a resolver call can observe"""
    keep, ends, last, unpaired = set(), set(), None, False
    for i, l in enumerate(body):
        if LABEL.match(l):
            if last is not None: ends.add(last)
            last = None
        elif PC.match(l): last = i
        elif '@__ij_resolve' in l:
            if last is None: unpaired = True        # the store is in a predecessor block
            else: keep.add(last)
    if last is not None: ends.add(last)
    return keep | ends if unpaired else keep


def tag_function(body, bank, n):
    keep, loc, out = keep_pcs(body), set(), []
    for i, s in enumerate(body):
        if PC.match(s):
            if i not in keep: n['pc_dropped'] += 1; continue
            n['pc_kept'] += 1
        m = DEF.match(s)
        if m: loc.add(m.group(1))
        elif ACC.match(s) and ' atomic ' not in s and ' volatile ' not in s and '!' not in s:
            m = PTR.search(s); p = m.group(1) if m else ''
            if p[:1] == '@' and p[1:] in bank or m and m.group(2) in bank: s += B; n['bank'] += 1
            elif p in loc: s += G; n['guest'] += 1
            else: n['other'] += 1
        out.append(s)
    return out


def main():
    bank = set(l.split(' ')[0][1:] for l in open(GLOBALS) if re.match(r'^@\w+ = hidden global (i\d+|double) ', l))
    bank.discard('_asm_program_counter')
    n = dict(pc_dropped=0, pc_kept=0, bank=0, guest=0, other=0)
    lines = open(sys.argv[1]).read().split('\n')
    if any(l.startswith('!900001 = ') for l in lines):
        print('opt_tag: already applied (no-op)'); out = lines
    else:
        out, i = [], 0
        while i < len(lines):
            out.append(lines[i])
            if lines[i].startswith('define '):
                j = lines.index('}', i)
                out += tag_function(lines[i + 1:j], bank, n) + ['}']
                i = j
            i += 1
        out += ['!900000 = !{!"x86 lifted"}', '!900003 = !{!"register bank", !900000, i64 0}',
                '!900004 = !{!"guest memory", !900000, i64 0}', '!900001 = !{!900003, !900003, i64 0}',
                '!900002 = !{!900004, !900004, i64 0}', '']
        print('opt_tag', n)
    with open(sys.argv[2] + '.tmp', 'w') as f:
        f.write('\n'.join(out))
    os.replace(sys.argv[2] + '.tmp', sys.argv[2])


if __name__ == '__main__':
    main()
