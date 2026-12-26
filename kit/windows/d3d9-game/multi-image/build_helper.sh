#!/usr/bin/env bash
# the game's own shader compiler (Bin32/fxc.exe) as a second native program: build/run/fxc GAMEDIR 0, arguments in W32_CMDLINE
set -euo pipefail
cd "$(dirname "$0")/.."; mkdir -p build/fxc/gen build/fxc/obj build/run
[ -e build/fxc/ir/funclist.txt ] || python3 scripts/lift_pe.py game/bin32/fxc.exe --outdir build/fxc/ir --chunks 3 --prefix exe_ > logs/lift_fxc.log 2>&1
OPT=${OPT:--O1} bash scripts/lifted_cc.sh aarch64-linux-gnu build/fxc/ir .ll.o -fPIC build/fxc/ir/c*.ll 2>&1 | tail -3
python3 scripts/derive_arity.py game/bin32/fxc.exe > build/fxc/ir/arity.tsv 2>/dev/null || true
nm build/fxc/ir/c*.ll.o | awk 'NF==3&&$2~/[TtWw]/{d[$3]=1} $1=="U"&&$2~/^f_/{u[$2]=1} END{for(k in u) if(!(k in d)) print "int32_t " k "(void){return w32_unlifted_sym(\"" k "\");}"}' | sort > build/fxc/gen/unlifted.c
sed -i '1i #include <stdint.h>\nint32_t w32_unlifted_sym(const char*);' build/fxc/gen/unlifted.c; [ -s build/fxc/gen/unlifted.c ] || echo '/* none */' > build/fxc/gen/unlifted.c
python3 scripts/gen_img32.py --image exe=game/bin32/fxc.exe --arity exe=build/fxc/ir/arity.tsv --funclist exe=build/fxc/ir/funclist.txt --out build/fxc/gen/w32_img.c --gen build/fxc/gen
for s in build/fxc/gen/*.c; do clang --target=aarch64-linux-gnu -g1 -O1 -fPIC -fno-strict-aliasing -w -Isrc -Ibuild/fxc/gen -c $s -o build/fxc/obj/$(basename $s).o; done
o=$(ls build/obj/*.o | grep -v "/unlifted.c.o\|/w32_img.c.o\|/w32_flat.c.o\|/w32_shims_table.c.o")
clang -o build/run/fxc $o build/fxc/obj/*.o build/fxc/ir/c*.ll.o -lm -lpthread -lEGL -lGLESv2 -fuse-ld=/usr/bin/ld.bfd -Wl,-Ttext-segment=0x6000000000 2>&1 | grep -v "DWARF error" || true
ls -la build/run/fxc
