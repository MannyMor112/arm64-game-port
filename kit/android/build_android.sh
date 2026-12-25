#!/usr/bin/env bash
# Cross-compile libalienarena.so for Android bionic arm64 (API 29): lifted aa chunks + runtime (+ embedded x86 image),
# exports SDL_main + 2 JNI calls per Java package, -z text, no SHN_ABS; links the bionic libs staged by build_android_libs.sh.
set -euo pipefail
. "$(dirname "$0")/ndk_env.sh"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
for l in libSDL2 libgl4es libc++_shared libjpeg libopenal; do
    [ -f "$AOUT/lib/$l.so" ] || { echo "Missing $AOUT/lib/$l.so (run android/build_android_libs.sh)" >&2; exit 1; }; done
LIFTED=(build/ir/aa/c00/O1/aa_c00.o build/ir/aa/c01/O1/aa_c01.o)
OBJ="$AOUT/obj_aa"; mkdir -p "$OBJ"
CFLAGS="-O2 -g -fPIC -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fno-strict-aliasing -Isrc -Isrc/x11inc -I$AOUT/include -DCD_SHARED_OBJECT -DDF_EMBED_IMAGES"
RT_C="loader debug imports resolver interp eh x86va shims aa_shims aa_x11 x86raw start gil intrinsics_rt intrinsics_df x87_rt bionic_shims ctype_compat gl_thunks"
OBJS=()
for f in $RT_C; do $ACC $CFLAGS -c "src/$f.c" -o "$OBJ/$f.o"; OBJS+=("$OBJ/$f.o"); done
for f in link_gen gl_registry_gen; do $ACC $CFLAGS -c "src/gen/$f.c" -o "$OBJ/$f.o"; OBJS+=("$OBJ/$f.o"); done
$ACC $CFLAGS -c android/so_entry.c -o "$OBJ/so_entry.o"; OBJS+=("$OBJ/so_entry.o")
for s in src/native_thunk.S src/gen/plt_entries.S src/gen/ij_table.S; do
    o="$OBJ/$(basename "$s" .S).o"; $ACC -fPIC -c "$s" -o "$o"; OBJS+=("$o"); done
$ACC -fPIC -DDF_EMBED_IMAGES -c src/gen/img_embed.S -o "$OBJ/img_embed.o"; OBJS+=("$OBJ/img_embed.o")
for l in src/globals.ll src/intrinsics.ll src/cpuid.ll; do
    o="$OBJ/$(basename "$l" .ll).o"; $ACC -fPIC -O1 -Wno-override-module -c "$l" -o "$o"; OBJS+=("$o"); done
echo "== check_dup_defs (Android OBJ gate)"
python3 -I scripts/check_dup_defs.py --objs "${LIFTED[@]}" "${OBJS[@]}"
SO="$AOUT/lib/libalienarena.so"
echo "== link $SO"
$ACC $ALD -shared -fPIC -Wl,-z,text -Wl,-z,noexecstack -Wl,-z,now -Wl,--no-undefined \
    -Wl,--version-script="$ROOT/android/libalienarena.map" -L"$AOUT/lib" -o "$SO" "${LIFTED[@]}" "${OBJS[@]}" \
    -Wl,--no-as-needed -lc++_shared -ljpeg -lvorbisfile -lfreetype -Wl,--as-needed \
    -lSDL2 -lgl4es -llog -landroid -lz -ldl -lm -lc
readelf -d "$SO" | grep -q TEXTREL && { echo "GATE FAIL: TEXTREL in $SO" >&2; exit 1; }
BAD_ABS=$(readelf --dyn-syms -W "$SO" | awk '$7=="ABS" {print $0}' || true)
[ -z "$BAD_ABS" ] || { echo "GATE FAIL: SHN_ABS symbols in $SO: $BAD_ABS" >&2; exit 1; }
EXPORTS=$(readelf --dyn-syms -W "$SO" | awk '$7!="UND" && $5=="GLOBAL" {print $8}' | sort | tr '\n' ' ')
echo "exports: [$EXPORTS]"
[ "$(echo $EXPORTS | wc -w)" = 5 ] || { echo "GATE FAIL: unexpected exports" >&2; exit 1; }
if readelf -d "$SO" | grep -E '\(NEEDED\)' | grep -q '\.so\.[0-9]'; then echo "GATE FAIL: versioned DT_NEEDED" >&2; exit 1; fi
echo "Built $SO ($(stat -c %s "$SO") bytes)"; readelf -d "$SO" | grep NEEDED
python3 android/check_bionic_closure.py "$BIONIC_ROOT" --extra-dir "$AOUT/lib" libalienarena.so
python3 android/check_so_symbols.py --root "$BIONIC_ROOT" --extra-dir "$AOUT/lib" "$SO"
