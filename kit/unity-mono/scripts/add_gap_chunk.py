#!/usr/bin/env python3
"""add_gap_chunk.py (Colonists): functions the binary has no FDE for (hand-written asm lying between FDEs) -> one extra chunk.
plan_chunks.py is FDE based, so a direct call to such code links as an undefined function_X. Starts = direct call/jmp targets
from outside, call targets inside, and R_X86_64_RELATIVE code pointers preceded by ret/int3. `call next; pop` (get-pc) splits
the function: the second half pops the pushed address, returns to the caller, and fix_fallthru leaves a plain return after it.
Idempotent: replaces an existing gap chunk. Usage: add_gap_chunk.py [--dry]   (image: player)"""
import bisect, json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tcconf import ANALYSIS, IRDIR, BIN_PLAYER
from elftools.elf.elffile import ELFFile
J = os.path.join(IRDIR, "player/chunks.json")
plan = json.load(open(J)); plan["chunks"] = [c for c in plan["chunks"] if not c.get("gap")]
F = sorted((int(s, 16), int(e, 16)) for c in plan["chunks"] for s, e in c["funcs"])
e = ELFFile(open(BIN_PLAYER, "rb")); tx = e.get_section_by_name(".text"); lo, hi = tx["sh_addr"], tx["sh_addr"] + tx["sh_size"]
G, end = [], lo
for s, x in F + [(hi, hi)]:
    if s > end: G.append((end, s))
    end = max(end, x)
gs = [g[0] for g in G]
def gap(a):
    i = bisect.bisect_right(gs, a) - 1
    return i if i >= 0 and a < G[i][1] else None
ptr = {r["r_addend"] for r in e.get_section_by_name(".rela.dyn").iter_relocations() if r["r_info_type"] == 8 and gap(r["r_addend"]) is not None}
starts, called, ins, prev = set(), set(), {}, ""
for l in open(os.path.join(ANALYSIS, "player/insn-map.tsv")):
    if l[0] == "#": continue
    a, n, m, o = l.rstrip("\n").split("\t"); a = int(a, 16); m = m.replace("notrack ", "").replace("bnd ", "")
    ga = gap(a)
    if ga is not None:
        ins.setdefault(ga, []).append((a, int(n), m))
        if a in ptr and prev in ("ret", "int3", "repz ret"): starts.add(a)
    if (m == "call" or m == "jmp") and o.startswith("0x"):
        t = int(o, 16); g = gap(t)
        if g is not None and (m == "call" or ga != g): starts.add(t); called.add(t)
    prev = m
# a gap whose only "code" is data has no direct callers: skip every gap without a called start
live = {gap(t) for t in called}
funcs = []
for g in sorted(live):
    st = sorted(t for t in starts if gap(t) == g); addrs = {x[0] for x in ins[g]}
    assert all(t in addrs for t in st), "start is not an instruction boundary"
    for s, x in zip(st, st[1:] + [G[g][1]]):
        body = [i for i in ins[g] if s <= i[0] < x]
        if x == G[g][1]:                                    # last one: stop after the last ret/jmp before data or padding
            k = 0
            for j, i in enumerate(body):
                if i[2] == ".byte": break
                if i[2] in ("ret", "repz ret", "jmp"): k = j
            body = body[:k + 1]
        while body[-1][2] in ("int3", "nop"): body.pop()
        funcs.append((s, body[-1][0] + body[-1][1]))
k = len(plan["chunks"])
plan["chunks"].append({"id": k, "gap": True, "functions": len(funcs), "code_bytes": sum(b - a for a, b in funcs), "lo": hex(funcs[0][0]),
                       "hi": hex(funcs[-1][1]), "funcs": [[hex(a), hex(b)] for a, b in funcs], "cold": []})
print(f"gap chunk c{k:02d}: {len(funcs)} functions, {plan['chunks'][-1]['code_bytes']} bytes from {len(live)} of {len(G)} gaps")
for a, b in funcs: print(f"  {a:x} {b:x}")
if "--dry" not in sys.argv:
    json.dump(plan, open(J, "w"))
