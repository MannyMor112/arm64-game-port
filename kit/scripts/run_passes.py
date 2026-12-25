#!/usr/bin/env python3
"""Run several lift passes over one module in one process: the IR and the instruction map are read once and the
result is written once. Every pass still runs in the given order and prints its own counts.
Usage: run_passes.py IN.ll OUT.ll PASS.py [PASS.py ...]
Validation follows verify_write (RECOMP_DEFER_VERIFY). To see which pass broke the IR, run them one at a time
(lift_chunks.py --strict, which it does by itself when a fast run fails).
"""
import importlib, io, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lift_common import apply_pass, read_lines, verify_write

# module -> marker name written into the IR (the name each script passes to run_pass)
MARK = {"pass_chunkfix": "chunkfix", "pass_merge": "merge", "pass_cfrepair": "cfrepair", "pass_ab": "ab",
        "fix_tailjmp_push": "tailjmp", "pass_c": "c", "pass_d": "d", "fix_repstr": "repstr", "pass_e": "e",
        "fix_movsx32": "movsx32", "pass_tls": "tls", "pass_f": "f", "fix_shadow_labels": "shadow",
        "pass_jtlabels": "jtlabels", "fix_f80_double": "f80double", "fix_ea_index": "ea_index"}


def main():
    if len(sys.argv) < 4:
        print(__doc__); sys.exit(1)
    src, dst, names = sys.argv[1], sys.argv[2], [n[:-3] if n.endswith(".py") else n for n in sys.argv[3:]]
    lines = read_lines(src)
    for n in names:
        t = time.time()
        lines = apply_pass(MARK[n], importlib.import_module(n).run, lines, src)
        # passes may return several lines in one list item; the next pass expects what readlines() would give
        lines = io.StringIO("".join(lines)).readlines()
        print(f"  [{n} {time.time() - t:.1f}s]", flush=True)
    verify_write(lines, dst)


if __name__ == "__main__":
    main()
