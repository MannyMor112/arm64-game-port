#!/usr/bin/env bash
# lifted_cc.sh TARGET OUTDIR EXT "FLAGS" CHUNK.ll... - compile lifted chunks with the inline CPU helpers, two at a time.
# Only chunks older than their IR, the helpers or this script are rebuilt.
set -euo pipefail
cd "$(dirname "$0")/.."
export T=$1 O=$2 E=$3 F=$4; shift 4
mkdir -p "$O/tmp"; export B="$O/tmp/cpu_inline.bc"
new=$(ls -t src/inline/cpu_inline.c scripts/tag_alias.py scripts/lifted_cc.sh | head -1)
if [ ! -e "$B" ] || [ "$B" -ot "$new" ]; then
    clang --target=$T $F -O1 -fno-strict-aliasing -fno-math-errno -ffp-contract=off -S -emit-llvm src/inline/cpu_inline.c -o "$O/tmp/i.ll"
    sed -i -E 's/^define (dso_local )?(void|(range\([^)]*\) )?i32|noundef[^@]*i32) @w32_/define weak_odr hidden \2 @w32_/' "$O/tmp/i.ll"
    python3 scripts/tag_alias.py "$O/tmp/i.ll" "$O/tmp/i2.ll"
    clang --target=$T $F -O0 -c -emit-llvm "$O/tmp/i2.ll" -o "$B"
fi
for f in "$@"; do o="$O/$(basename "${f%.ll}")$E"; { [ "$o" -nt "$f" ] && [ "$o" -nt "$B" ]; } || printf '%s\0%s\0' "$f" "$o"; done |
xargs -0 -r -n 2 -P "${JOBS:-2}" sh -c 't="$O/tmp/$(basename "$0")"; python3 scripts/tag_alias.py "$0" "$t" &&
    clang --target=$T $F ${OPT:--O2} -ffp-contract=off -fno-math-errno -w -Xclang -mlink-builtin-bitcode -Xclang "$B" -c "$t" -o "$1.tmp" && mv "$1.tmp" "$1" && rm "$t" || exit 255'
