#!/bin/bash
# build_bionic.sh - compile the runtime and the lifted chunks into libgame.so (arm64 Android). Incremental.
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
. "$P/android/ndk_env.sh"
python3 "$P/scripts/gen_globals32.py" > "$P/src/globals32.ll"
B="$P/build/and"; mkdir -p "$B"
SDLROOT="$P/../alien-arena/build/android"
# compile with the native clang (NDK clang-14 here is an emulated x86 binary, about 15x slower); it only links
# local-dynamic TLS: one lookup per function for the whole emulated CPU state, instead of one per register, flag and x87 slot
TLS="-mllvm -aarch64-elf-ldtls-generation"
export CC="clang --target=aarch64-linux-android$API --sysroot=$SR $TLS -O2 -fPIC -fno-strict-aliasing -w -I$P/src -I$P/src/gen -I$SDLROOT/include"
newest=$(ls -t "$P"/src/*.h "$P"/src/w32/*.h "$P"/src/w32/*.inc "$P"/src/gen/*.h | head -1)
OBJS=()
todo=$(mktemp); trap 'rm -f "$todo"' EXIT
bash "$P/scripts/lifted_cc.sh" aarch64-linux-android$API "$B/lifted" .o "--sysroot=$SR -fPIC $TLS" "$P"/build/ir/exe/c*.ll
OBJS+=("$B"/lifted/c*.o)
if [ "${LIFTED_ONLY:-0}" != 1 ]; then
    for c in "$P"/src/globals32.ll "$P"/src/*.c "$P"/src/w32/*.c "$P"/src/gen/*.c; do
        n=$(basename "$c"); o="$B/${n%.*}.o"; OBJS+=("$o")
        { [ "$o" -nt "$c" ] && [ "$o" -nt "$newest" ]; } || printf '%s\0%s\0' "$c" "$o" >> "$todo"
    done
fi
xargs -0 -r -n 2 -P "${JOBS:-2}" sh -c '$CC -c "$0" -o "$1.tmp" && mv "$1.tmp" "$1" || exit 255' < "$todo"
[ "${LIFTED_ONLY:-0}" = 1 ] && { echo "lifted chunks done"; exit 0; }
# GNU ld directly: lld 14 does not know the local-dynamic TLS relocations, and the clang driver hands it lld-only options
L="$SR/usr/lib/aarch64-linux-android/$API"
# the NDK stub libraries carry zstd debug sections that GNU ld cannot read: blank the section table, only the dynamic segment counts
mkdir -p "$B/stub"
for l in log EGL GLESv3 m dl c; do [ -e "$B/stub/lib$l.so" ] || python3 "$P/android/stub_lib.py" "$L/lib$l.so" "$B/stub/lib$l.so"; done
ld.bfd -shared -o "$B/libgame.so" "$L/crtbegin_so.o" "${OBJS[@]}" -soname libgame.so -Bsymbolic --no-undefined --gc-sections --eh-frame-hdr \
    -z max-page-size=16384 -z noexecstack -z now --hash-style=both -L"$SDLROOT/lib" -L"$B/stub" -lSDL2 -llog -lEGL -lGLESv3 -lm -ldl -lc \
    "$(find "$RES" -name 'libclang_rt.builtins-aarch64-android.a' | head -1)" "$L/crtend_so.o"
echo "built $B/libgame.so"
