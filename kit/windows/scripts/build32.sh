#!/bin/bash
# build32.sh - lift PE image(s) and build the ARM64 runtime.  Usage: build32.sh <game-dir> <id=file> [id=file ...]
#   e.g. build32.sh /home/opc/fc3/bin exe=FarCry3.exe crt=msvcr100.dll cpp=msvcp100.dll
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
GAMEDIR="$(readlink -f "$1")"; shift
B="$P/build"; IR="$B/ir"; mkdir -p "$IR" "$P/src/gen" "$B/run"
CC="clang-14 --target=aarch64-linux-gnu ${OPT:--O1} -fPIC -fno-strict-aliasing -I$P/src -I$P/src/gen -Wno-unused-parameter"
CH="${CHUNKS:-4}"

python3 "$P/scripts/gen_globals32.py" > "$P/src/globals32.ll"

IMGARGS=(); FLARGS=(); OBJS=()
for spec in "$@"; do
    id="${spec%%=*}"; file="${spec#*=}"
    path="$GAMEDIR/$file"
    [ -f "$path" ] || { echo "missing $path"; exit 1; }
    base=""
    case "$id" in exe) ;; *) base="0x$(( 0x20000000 + 0x800000 * $(printf '%d' "'\x01") * 0 ))";; esac
    outdir="$IR/$id"
    if [ "${NOLIFT:-0}" != 1 ]; then
        echo "lifting $id ($file)"
        # W23b: a new discovery set can yield fewer chunks; drop stale c*.ll/.o or old functions leak into the link
        rm -f "$outdir"/c*.ll "$outdir"/c*.o
        python3 "$P/scripts/lift_pe.py" "$path" --outdir "$outdir" --chunks "$CH" --prefix "${id}_" \
            ${BASE_OVERRIDE:+--load-base "$BASE_OVERRIDE"}
    fi
    python3 "$P/scripts/derive_arity.py" "$path" > "$IR/$id/arity.tsv" 2>/dev/null || true
    IMGARGS+=(--image "$id=$path" --arity "$id=$IR/$id/arity.tsv")
    FLARGS+=(--funclist "$id=$outdir/funclist.txt")
done
# compile the changed chunks with bounded parallelism (JOBS, default 3): unbounded clang starves the VM
JOBS="${JOBS:-3}"
pending=0
for f in "$IR"/*/c*.ll; do
    [ -f "$f" ] || continue
    o="${f%.ll}.o"
    [ "$o" -nt "$f" ] && [ "${FORCE:-0}" != 1 ] && { OBJS+=("$o"); continue; }
    OBJS+=("$o")
    $CC -c "$f" -o "$o" &
    pending=$((pending + 1))
    if [ "$pending" -ge "$JOBS" ]; then wait; pending=0; fi
done
wait

python3 "$P/scripts/gen_unlifted.py" || true
python3 "$P/scripts/gen_crt.py" $(for spec in "$@"; do echo "$GAMEDIR/${spec#*=}"; done) --out "$P/src/gen/crt_shims.c" || true
python3 "$P/scripts/gen_img32.py" "${IMGARGS[@]}" "${FLARGS[@]}" --out "$P/src/gen/w32_img.c"

$CC -c "$P/src/globals32.ll" -o "$B/globals32.o"; OBJS+=("$B/globals32.o")
for c in "$P"/src/*.c "$P"/src/w32/*.c; do
    case "$c" in */rt32.c) continue;; esac
    o="$B/$(basename "${c%.c}").o"; $CC -c "$c" -o "$o"; OBJS+=("$o")
done
for c in "$P/src/gen/"*.c; do o="$B/$(basename "${c%.c}").o"; $CC -c "$c" -o "$o"; OBJS+=("$o"); done
$CC -c "$P/src/rt32.c" -o "$B/rt32.o"; OBJS+=("$B/rt32.o")

BIN="$B/run/game"
clang-14 --target=aarch64-linux-gnu ${OPT:--O1} -o "$BIN" "${OBJS[@]}" -lm -lpthread -Wl,-Ttext-segment=0x6000000000
echo "built $BIN  (game dir $GAMEDIR)"
