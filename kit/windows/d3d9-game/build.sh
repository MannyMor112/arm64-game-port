#!/usr/bin/env bash
# Incremental host build. FULL=1 also re-lifts the game image.
set -euo pipefail
cd "$(dirname "$0")"
[ "${FULL:-0}" = 1 ] && bash scripts/lift_all.sh
python3 scripts/guest_patch.py scripts/guest_patches.txt build/ir/exe/c*.ll
mkdir -p build/obj build/run src/gen
python3 scripts/gen_globals32.py > src/globals32.ll
python3 scripts/derive_arity.py game/TMNT2.exe > build/ir/exe/arity.tsv 2>/dev/null || true
( cd src/.. && python3 scripts/gen_unlifted.py >/dev/null || true
  python3 scripts/gen_img32.py --image exe=game/TMNT2.exe --arity exe=build/ir/exe/arity.tsv --funclist exe=build/ir/exe/funclist.txt --out src/gen/w32_img.c )
bash scripts/lifted_cc.sh aarch64-linux-gnu build/ir/exe .ll.o "-fPIC" build/ir/exe/c*.ll
newest=$(ls -t src/*.h src/w32/*.h src/w32/*.inc src/gen/*.h | head -1)
for s in src/*.c src/w32/*.c src/gen/*.c src/globals32.ll; do
    o=build/obj/$(basename "$s").o
    { [ "$o" -nt "$s" ] && [ "$o" -nt "$newest" ]; } || printf '%s\0%s\0' "$s" "$o"
done | xargs -0 -r -n 2 -P 2 sh -c 'clang --target=aarch64-linux-gnu -g1 -O1 -fPIC -fno-strict-aliasing -w -Isrc -Isrc/gen -c "$0" -o "$1" || exit 255'
clang -o build/run/game build/obj/*.o build/ir/exe/c*.ll.o -lm -lpthread -lEGL -lGLESv2 -fuse-ld=/usr/bin/ld.bfd -Wl,-Ttext-segment=0x6000000000
echo "built build/run/game"
