#!/usr/bin/env bash
# Build the standalone Linux ARM64 lifted binary build/run/alienarena-arm64 (lifted aa chunks + runtime + gl4es).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
OBJ=build/aa/obj; BIN=build/run/alienarena-arm64
mkdir -p "$OBJ" build/run
[ -f build/gl4es-host/libgl4es.so ] || bash scripts/build_gl4es.sh host
CFLAGS="-O2 -g -fPIC -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fno-strict-aliasing -Isrc -Isrc/x11inc"
RT_C="loader debug imports resolver interp eh x86va shims aa_shims aa_x11 x86raw start start_main gil intrinsics_rt intrinsics_df x87_rt bionic_shims ctype_compat gl_thunks"
GEN_C="link_gen gl_registry_gen"
OBJS=()
for f in $RT_C; do clang-14 $CFLAGS -c "src/$f.c" -o "$OBJ/$f.o"; OBJS+=("$OBJ/$f.o"); done
for f in $GEN_C; do clang-14 $CFLAGS -c "src/gen/$f.c" -o "$OBJ/$f.o"; OBJS+=("$OBJ/$f.o"); done
for s in src/native_thunk.S src/gen/plt_entries.S src/gen/ij_table.S; do
    o="$OBJ/$(basename "$s" .S).o"; clang-14 -fPIC -c "$s" -o "$o"; OBJS+=("$o"); done
for l in src/globals.ll src/intrinsics.ll src/cpuid.ll; do
    o="$OBJ/$(basename "$l" .ll).o"; clang-14 -fPIC -O1 -Wno-override-module -c "$l" -o "$o"; OBJS+=("$o"); done
LIFTED=(build/ir/aa/c00/O1/aa_c00.o build/ir/aa/c01/O1/aa_c01.o)
for f in "${LIFTED[@]}"; do [ -f "$f" ] || { echo "Missing $f (run lift_chunks.py first)" >&2; exit 1; }; done
echo "== check_dup_defs (OBJ gate)"
python3 -I scripts/check_dup_defs.py --objs "${LIFTED[@]}" "${OBJS[@]}"
echo "== link $BIN"
clang-14 -fuse-ld=lld -Bbuild/tools -pie -Wl,-z,text -Wl,-z,noexecstack -Wl,-z,now \
    -Wl,-rpath,"$ROOT/build/gl4es-host" -Wl,-rpath,"$ROOT/../warzone2100/build/arm64-libs/lib" \
    -L"$ROOT/build/gl4es-host" -o "$BIN" "${LIFTED[@]}" "${OBJS[@]}" -Wl,--no-as-needed -lstdc++ -Wl,--as-needed -lSDL2 -lgl4es -ldl -lpthread -lm
readelf -d "$BIN" | grep -q TEXTREL && { echo "FAIL: TEXTREL in $BIN" >&2; exit 1; }
echo "Built $BIN ($(stat -c %s "$BIN") bytes)"
