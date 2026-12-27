#!/usr/bin/env bash
# image tables, runtime and host link. IMGS="id ..." limits the lifted images (default: all with objects)
set -euo pipefail
cd "$(dirname "$0")/.."; mkdir -p build/obj build/run src/gen
python3 scripts/gen_globals32.py > src/globals32.ll
a=(); O=()
while read -r id f b; do [ -z "${IMGS:-}" ] || [[ " $IMGS " == *" $id "* ]] || continue
  [[ " ${SKIP-rnull} " == *" $id "* ]] && continue
  ls build/ir/$id/c*.ll.o >/dev/null 2>&1 || { echo "skip $id (no objects)"; continue; }
  [ $(ls build/ir/$id/c*.ll | wc -l) = $(ls build/ir/$id/c*.ll.o | wc -l) ] || { echo "skip $id (incomplete)"; continue; }
  [ -s build/ir/$id/arity.tsv ] || python3 scripts/derive_arity.py game/bin32/$f > build/ir/$id/arity.tsv 2>/dev/null || true
  a+=(--image $id=game/bin32/$f --arity $id=build/ir/$id/arity.tsv --funclist $id=build/ir/$id/funclist.txt); [ "$b" = - ] || a+=(--load-base $id=$b)
  O+=(build/ir/$id/c*.ll.o); done < scripts/images.txt
nm "${O[@]}" | awk 'NF==3&&$2~/[TtWw]/{d[$3]=1} $1=="U"&&$2~/^f_/{u[$2]=1} END{for(k in u) if(!(k in d)){print "int32_t " k "(void){return w32_unlifted_sym(\"" k "\");}"}}' | sort | grep -vFf <(grep -oh '^int32_t f_[a-z0-9_]*(void)' src/w32/*.c; echo '//none') > src/gen/unlifted.c || true
sed -i '1i #include <stdint.h>\nint32_t w32_unlifted_sym(const char*);' src/gen/unlifted.c; [ -s src/gen/unlifted.c ] || echo '/* none */' > src/gen/unlifted.c
echo "unlifted direct targets: $(grep -c ^int32_t.f_ src/gen/unlifted.c || true)"
python3 scripts/gen_img32.py "${a[@]}" --out src/gen/w32_img.c
newest=$(ls -t src/*.h src/w32/*.h src/w32/*.inc src/gen/*.h | head -1)
for s in src/*.c src/w32/*.c src/gen/*.c src/globals32.ll; do case $s in */android_entry.c) continue;; esac
  o=build/obj/$(basename "$s").o; { [ "$o" -nt "$s" ] && [ "$o" -nt "$newest" ]; } || printf '%s\0%s\0' "$s" "$o"; done |
 xargs -0 -r -n 2 -P 2 sh -c 'clang --target=aarch64-linux-gnu -g1 -O1 -fPIC -fno-strict-aliasing -w -Isrc -Isrc/gen -c "$0" -o "$1" || exit 255'
clang -o build/run/game build/obj/*.o "${O[@]}" -lm -lpthread -lEGL -lGLESv2 -lz -fuse-ld=/usr/bin/ld.bfd -Wl,-Ttext-segment=0x6000000000
echo "built build/run/game: ${#O[@]} lifted objects"
