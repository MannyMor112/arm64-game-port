#!/bin/bash
# build_bionic.sh - compile the runtime for arm64 Android (bionic) from the already-lifted chunks.
# Bounded parallelism: JOBS (default 3) compilers at a time - more than that starves this VM.
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
. "$P/android/ndk_env.sh"
JOBS=${JOBS:-3}
python3 "$P/scripts/gen_unlifted.py" || true
B="$P/build/and"; mkdir -p "$B"
CC="clang-14 $TGT -O0 -fPIC -I$P/src -I$P/src/gen -Wno-unused-parameter"

OBJS=()
pending=0
for f in "$P"/build/ir/game/c*.ll "$P"/build/ir/exe/c*.ll; do
    [ -f "$f" ] || continue
    o="$B/$(basename "$(dirname "$f")")_$(basename "${f%.ll}").o"
    OBJS+=("$o")
    [ -f "$o" ] && [ "$o" -nt "$f" ] && continue
    $CC -c "$f" -o "$o" &
    pending=$((pending + 1))
    if [ "$pending" -ge "$JOBS" ]; then wait; pending=0; fi
done
wait
$CC -c "$P/src/globals32.ll" -o "$B/globals32.o"
for c in "$P"/src/*.c "$P"/src/w32/*.c "$P"/src/gen/*.c; do
    o="$B/$(basename "${c%.c}").o"
    $CC -c "$c" -o "$o"
done
# --no-undefined: a -shared link (in-app .so build) otherwise lets a missing object, such as
# src/globals32.ll's hidden TLS/x87 bank, pass the host link and fail only at bionic dlopen.
$CC -fuse-ld=lld -Wl,--no-undefined -o "$B/game" "$B"/*.o -lm -llog
echo "built $B/game"
