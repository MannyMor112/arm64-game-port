#!/usr/bin/env bash
# lifted_cc.sh TARGET OUTDIR EXT "FLAGS" CHUNK.ll... - compile lifted chunks with the inline CPU helpers, two at a time.
# Only chunks older than their IR, the helpers or this script are rebuilt.
set -euo pipefail
cd "$(dirname "$0")/.."
export T=$1 O=$2 E=$3 F=$4; shift 4
mkdir -p "$O/tmp"; export B="$O/tmp/cpu_inline.bc" B2="$O/tmp/packed.bc"
new=$(ls -t src/inline/cpu_inline.c src/inline/packed.c scripts/tag_alias.py scripts/lifted_cc.sh | head -1)
if [ ! -e "$B" ] || [ ! -e "$B2" ] || [ "$B" -ot "$new" ]; then
    clang --target=$T $F -O1 -fno-strict-aliasing -fno-math-errno -ffp-contract=off -S -emit-llvm src/inline/cpu_inline.c -o "$O/tmp/i.ll"
    sed -i -E 's/^define (dso_local )?(void|(range\([^)]*\) )?i32|noundef[^@]*i32) @w32_/define weak_odr hidden \2 @w32_/' "$O/tmp/i.ll"
    python3 scripts/tag_alias.py "$O/tmp/i.ll" "$O/tmp/i2.ll"
    # MMX and SSE2: vector IR without a target. clang passes __int128 as the lifted IR does only for ARM64, hence that target here.
    clang --target=aarch64-linux-gnu -O1 -S -emit-llvm src/inline/packed.c -o "$O/tmp/p.ll"
    sed -i -E 's/^define (dso_local )?/define weak_odr hidden /; /^target (triple|datalayout)/d; s/ "(target-cpu|target-features|tune-cpu)"="[^"]*"//g; /^!llvm.module.flags/d' "$O/tmp/p.ll"
    clang --target=$T $F -O0 -c -emit-llvm "$O/tmp/p.ll" -o "$B2"
    clang --target=$T $F -O0 -c -emit-llvm "$O/tmp/i2.ll" -o "$B"
fi
# whole images (chunks c*.ll of a folder build/ir/ID): condition flags become local to each function. FLAGS=shared leaves them alone.
d=$(dirname "$1")
if [ "${FLAGS:-local}" = local ] && [ $# = $(ls "$d"/c*.ll 2>/dev/null | wc -l) ]; then
    l="build/flags/$(basename "$(dirname "$d")")_$(basename "$d")"; new=$(ls -t "$@" scripts/flag_local.py | head -1)
    if [ ! -e "$l/.ok" ] || [ "$l/.ok" -ot "$new" ]; then rm -f "$l/.ok"; python3 scripts/flag_local.py "$l" "$@"; touch "$l/.ok"; fi
    set -- $(for f in "$@"; do echo "$l/$(basename "$f")"; done)
fi
for f in "$@"; do o="$O/$(basename "${f%.ll}")$E"; { [ "$o" -nt "$f" ] && [ "$o" -nt "$B" ]; } || printf '%s\0%s\0' "$f" "$o"; done |
xargs -0 -r -n 2 -P "${JOBS:-2}" sh -c 't="$O/tmp/$(basename "$0")"; python3 scripts/tag_alias.py "$0" "$t" &&
    clang --target=$T $F ${OPT:--O2} -ffp-contract=off -fno-math-errno -w -Xclang -mlink-builtin-bitcode -Xclang "$B" -Xclang -mlink-builtin-bitcode -Xclang "$B2" -c "$t" -o "$1.tmp" && mv "$1.tmp" "$1" && rm "$t" || exit 255'
