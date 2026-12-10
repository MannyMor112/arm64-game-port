#!/usr/bin/env bash
# bench_engines.sh - time the same verified workload under several execution engines (G10 "faster than emulation?").
#
# Usage: bench_engines.sh OUTDIR VERIFY_CMD NAME=WRAPPER [NAME=WRAPPER ...]
#   WRAPPER   an executable that behaves like the game binary (e.g. a 2-line script: `exec qemu-x86_64-static -L
#             ROOT orig "$@"`, `exec box64 orig "$@"`, `exec env LD_LIBRARY_PATH=... ./game-arm64 "$@"`).
#   VERIFY_CMD a command that runs the project's oracle case against "$BIN" and exits 0 only on PASS
#             (e.g. 'bash scripts/oracle_verify_wz.sh g6_replay'); it gets BIN=<timed wrapper> and OUT=<dir>.
# Env: REPS (default 3), TIMEOUT_SECS (exported to VERIFY_CMD). Needs GNU awk (asort) and GNU time (/usr/bin/time).
#
# Rules this enforces (run 4, Warzone 2100): only a run whose oracle PASSes is timed; CPU time (user+sys of the whole
# process tree, /usr/bin/time) is the headline figure because wall time includes the workload's own pacing and the
# harness's fixed waits; every rep is recorded; an engine that cannot finish gets "no number", never an estimate.
set -uo pipefail
[ $# -ge 3 ] || { sed -n 2,14p "$0"; exit 2; }
OUTDIR=$(readlink -f "$1"); VERIFY=$2; shift 2
mkdir -p "$OUTDIR"
RES="$OUTDIR/results.tsv"
printf 'engine\trep\tverdict\tcpu_user\tcpu_sys\twall\tmaxrss_kb\n' > "$RES"
for spec in "$@"; do
    name=${spec%%=*}; wrap=$(readlink -f "${spec#*=}")
    [ -x "$wrap" ] || { echo "$name: wrapper $wrap not executable" >&2; continue; }
    timed="$OUTDIR/timed_$name"
    printf '#!/usr/bin/env bash\nexec /usr/bin/time -a -o %q -f "%%U\\t%%S\\t%%e\\t%%M" %q "$@"\n' "$OUTDIR/time_$name.txt" "$wrap" > "$timed"
    chmod +x "$timed"
    for rep in $(seq 1 "${REPS:-3}"); do
        rm -f "$OUTDIR/time_$name.txt"; o="$OUTDIR/${name}_$rep"; rm -rf "$o"
        if BIN="$timed" OUT="$o" bash -c "$VERIFY" > "$OUTDIR/${name}_$rep.log" 2>&1; then v=PASS; else v=FAIL; fi
        # several game processes per case: sum CPU, max RSS, sum wall
        t=$(awk -F'\t' '{u+=$1; s+=$2; w+=$3; if ($4>m) m=$4} END {printf "%.2f\t%.2f\t%.1f\t%d", u, s, w, m}' "$OUTDIR/time_$name.txt" 2>/dev/null)
        printf '%s\t%s\t%s\t%s\n' "$name" "$rep" "$v" "${t:-NA}" | tee -a "$RES"
    done
done
echo "--- median CPU (user+sys) of PASS runs"
awk -F'\t' 'NR>1 && $3=="PASS" {c[$1]=c[$1] " " ($4+$5)} END {for (e in c) {n=split(c[e], a, " "); asort(a);
    m = (n % 2) ? a[(n+1)/2] : (a[n/2] + a[n/2+1]) / 2; printf "%s: %.1f s (n=%d, min %.1f, max %.1f)\n", e, m, n, a[1], a[n]}}' "$RES"
awk -F'\t' 'NR>1 && $3!="PASS" {f[$1]++} END {for (e in f) printf "%s: %d run(s) did not PASS - no number for these\n", e, f[e]}' "$RES"
