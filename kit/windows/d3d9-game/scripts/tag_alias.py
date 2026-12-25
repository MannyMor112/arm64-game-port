#!/usr/bin/env python3
"""tag_alias.py IN.ll OUT.ll - tell LLVM that guest memory and the emulated CPU state never overlap (TBAA tags), so a guest store no
longer forces every register, flag and x87 slot to be reloaded. Also makes the program-counter stores non-volatile: the last one before
each call survives, which is what crash reports need. Works on lifted chunks and on the clang output for src/inline/cpu_inline.c."""
import re, sys
CPU = re.compile(r"@(?:_asm_program_counter|[cpazstdio]f|nt|rf|vm|ac|vif|vip|id|eflags|e[abcd]x|e[sd]i|e[sb]p|[cdefgs]s|__[fg]s_base|gs_base"
                 r"|x?mm[0-7]|st[0-7]|w32_sti?|fptop|fpu_[cs]w)\b")
ACC = re.compile(r"^\s+(?:%\S+ = load |store )")
PTR = re.compile(r"(?:\*|ptr) ([@%][\w.\"$-]+)(?=,|$)")
DL = 'target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i8:8:32-i16:16:32-i64:64-i128:128-n32:64-S128-Fn32"\n'
der = {}
with open(sys.argv[1]) as f, open(sys.argv[2], "w") as o:
    for l in f:
        if l.startswith("define"): der = {}
        elif l.startswith("target datalayout"): l = DL
        elif ACC.match(l):
            l = l.rstrip("\n")
            if "@_asm_program_counter" in l: l = l.replace("store volatile", "store")
            p = PTR.findall(l)
            if p and "!tbaa" not in l and " volatile " not in l:
                q = p[-1]
                l += ", !tbaa !" + ("90001" if CPU.fullmatch(q) or der.get(q) else "90002" if q[0] == "%" else "90000")
                if l.endswith("!90000"): l = l[:l.rindex(", !tbaa")]
            l += "\n"
        else:
            m = re.match(r"^\s+(%\S+) = (?:tail )?(?:call .*@llvm\.threadlocal\.address|getelementptr|select|phi)", l)
            if m and (CPU.search(l) or any(der.get(x) for x in re.findall(r"%[\w.]+", l.split("=", 1)[1]))): der[m.group(1)] = True
        o.write(l)
    o.write('\n!90001 = !{!90003, !90003, i64 0}\n!90002 = !{!90004, !90004, i64 0}\n!90003 = !{!"cpu state", !90005, i64 0}\n'
            '!90004 = !{!"guest memory", !90005, i64 0}\n!90005 = !{!"recomp tbaa"}\n')
