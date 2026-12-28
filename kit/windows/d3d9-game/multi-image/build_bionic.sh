#!/bin/bash
# build_bionic.sh - libgame.so (runtime + every lifted image); with build/fxc/ir also libfxc.so (a helper program of the game, W54). Incremental.
# The lifted images are compiled by lifted_bionic.sh; the image table in src/gen comes from scripts/link_host.sh with SKIP=rnull. ANDROID_HOST_DIR: see ndk_env.sh.
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"; cd "$P"
. "$P/android/ndk_env.sh"
B="$P/build/and"; mkdir -p "$B/fxc"; FXC=0; [ -d build/fxc/ir ] && FXC=1
: "${SDLROOT:?folder with include/ and lib/libSDL2.so for arm64 Android}"; LD="${LDBFD:-ld.bfd}"
# the computer's own clang with the NDK sysroot; local-dynamic TLS: one lookup per function for the CPU state
TLS="-mllvm -aarch64-elf-ldtls-generation"
export CC="clang --target=aarch64-linux-android$API --sysroot=$SR $TLS -O2 -fPIC -fno-strict-aliasing -w -I$P/src -I$SDLROOT/include -I$SDLROOT/include/SDL2"
newest=$(ls -t src/*.h src/w32/*.h src/w32/*.inc src/gen/*.h | head -1)
todo=$(mktemp); trap 'rm -f "$todo"' EXIT
RT=(); G=(); F=()
add() { { [ "$2" -nt "$1" ] && [ "$2" -nt "$newest" ]; } || printf '%s\0%s\0%s\0' "$1" "$2" "$3" >> "$todo"; }
for c in src/globals32.ll src/*.c src/w32/*.c; do n=$(basename "$c"); o="$B/${n%.*}.o"; add "$c" "$o" src/gen
    case $n in android_entry.c|*_touch.c) G+=("$o");; *) RT+=("$o");; esac; done
for c in src/gen/*.c; do n=$(basename "$c"); o="$B/${n%.*}.o"; add "$c" "$o" src/gen; case $n in unlifted.c|w32_img.c|w32_flat.c|w32_shims_table.c) G+=("$o");; *) RT+=("$o");; esac; done
[ $FXC = 0 ] || for c in build/fxc/gen/*.c; do n=$(basename "$c"); o="$B/fxc/${n%.*}.o"; add "$c" "$o" build/fxc/gen; F+=("$o"); done
xargs -0 -r -n 3 -P "${JOBS:-2}" sh -c '$CC -I"$2" -c "$0" -o "$1.tmp" && mv "$1.tmp" "$1" || exit 255' < "$todo"
[ $FXC = 0 ] || bash scripts/lifted_cc.sh aarch64-linux-android$API "$B/fxc" .o "--sysroot=$SR -fPIC $TLS" build/fxc/ir/c*.ll
# GNU ld directly: lld 14 does not know the local-dynamic TLS relocations, and the clang driver hands it lld-only options
L="$SR/usr/lib/aarch64-linux-android/$API"
# the NDK stub libraries carry zstd debug sections that GNU ld cannot read: blank the section table, only the dynamic segment counts
mkdir -p "$B/stub"
for l in log EGL GLESv3 m z dl c; do [ -e "$B/stub/lib$l.so" ] || python3 "$P/android/stub_lib.py" "$L/lib$l.so" "$B/stub/lib$l.so"; done
COMMON=(--gc-sections --eh-frame-hdr -z max-page-size=16384 -z noexecstack -z now --hash-style=both -L"$SDLROOT/lib" -L"$B/stub")
LIBS=(-lSDL2 -lz -llog -lEGL -lGLESv3 -lm -ldl -lc "$(find "$RES" -name 'libclang_rt.builtins-aarch64-android.a' | head -1)")
if [ $FXC = 1 ]; then
# the compiler draws nothing: stand-ins for SDL, EGL and GL instead of loading those libraries at every start
nm "${RT[@]}" "${F[@]}" "$B"/fxc/c*.o | awk '$1=="U"&&$2~/^(SDL_|egl[A-Z]|gl[A-Z])/{u[$2]=1} NF==3{d[$3]=1} END{print "#include <stdlib.h>"; for(k in u) if(!(k in d)) print "void " k "(void){abort();}"}' > "$B/fxc/stubs.c"
$CC -c "$B/fxc/stubs.c" -o "$B/fxc/stubs.o"
$LD -pie -dynamic-linker /system/bin/linker64 -o "$B/libfxc.so" "$L/crtbegin_dynamic.o" "${RT[@]}" "${F[@]}" "$B"/fxc/c*.o "$B/fxc/stubs.o" "${COMMON[@]}" -llog -lm -ldl -lc "${LIBS[-1]}" "$L/crtend_android.o"
[ "${FXC_ONLY:-0}" = 1 ] && exit 0
fi
while read -r id f b; do [[ " ${SKIP-rnull} " == *" $id "* ]] && continue
    [ $(ls build/ir/$id/c*.ll | wc -l) = $(ls "$B/lifted/$id"/c*.o 2>/dev/null | wc -l) ] || { echo "$id: run android/lifted_bionic.sh first" >&2; exit 1; }
    G+=("$B/lifted/$id"/c*.o); done < scripts/images.txt
$LD -shared -o "$B/libgame.so" "$L/crtbegin_so.o" "${RT[@]}" "${G[@]}" -soname libgame.so -Bsymbolic --no-undefined "${COMMON[@]}" "${LIBS[@]}" "$L/crtend_so.o"
ls -l "$B/libgame.so"
