#!/bin/bash
# run_diff.sh - build the i386 test PE + the x86-64 oracle, run both, diff the results.
set -euo pipefail
P="$(cd "$(dirname "$0")/../.." && pwd)"
T="$P/tests/i386"
W="$P/build/tests"
mkdir -p "$W"
SRC="${1:-arith.c}"
# oracle: the same C, compiled natively for the host (C integer/float semantics are ISA independent)
clang-14 -O1 -fPIC -D_start=guest_start "$T/$SRC" "$T/oracle.c" -o "$W/oracle"
"$W/oracle" > "$W/oracle.txt"
clang-14 --target=i686-pc-windows-msvc -O1 -mno-sse -c "$T/$SRC" -o "$W/t.obj"
ld.lld-14 -flavor link /entry:_start /subsystem:console /nodefaultlib /export:out /export:dout /export:fout \
  /out:"$W/t.exe" "$W/t.obj" "$T"/rtstub.obj
bash "$P/scripts/build32.sh" "$W" exe=t.exe > "$W/build.log" 2>&1 || { tail -20 "$W/build.log"; exit 1; }
"$P/build/run/game" "$W" 0 > "$W/lifted.txt" 2>"$W/lifted.err" || { tail -5 "$W/lifted.err"; }
if diff -u "$W/oracle.txt" "$W/lifted.txt" > "$W/diff.txt"; then
  echo "PASS: $(wc -l < "$W/oracle.txt") values identical"
else
  echo "FAIL"; head -40 "$W/diff.txt"; exit 1
fi
