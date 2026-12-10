#!/usr/bin/env bash
# G8b: hosted non-main-thread dlopen test of libwarzone2100_host.so on ARM64 Linux
# (same -DCD_SHARED_OBJECT -DDF_EMBED_IMAGES + version script model as the Android APK).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

OUT=build/wz/so
mkdir -p "$OUT" build/run

CFLAGS="-O2 -g -fPIC -std=gnu11 -Wall -Wextra -Wno-unused-parameter -fno-strict-aliasing -Isrc -DCD_SHARED_OBJECT -DDF_EMBED_IMAGES"
RT_C="loader debug imports resolver interp eh x86va shims wz_shims x86raw start gil intrinsics_rt intrinsics_df x87_rt bionic_shims ctype_compat sdl_dynapi gl_thunks"
GEN_C="link_gen sdl_dynapi_gen gl_registry_gen"

OBJS=()
for f in $RT_C; do
    clang-14 $CFLAGS -c "src/$f.c" -o "$OUT/$f.o"
    OBJS+=("$OUT/$f.o")
done
for f in $GEN_C; do
    clang-14 $CFLAGS -c "src/gen/$f.c" -o "$OUT/$f.o"
    OBJS+=("$OUT/$f.o")
done
clang-14 $CFLAGS -c android/so_entry.c -o "$OUT/so_entry.o"
OBJS+=("$OUT/so_entry.o")
for s in src/native_thunk.S src/gen/plt_entries.S src/gen/ij_table.S; do
    o="$OUT/$(basename "$s" .S).o"
    clang-14 -fPIC -c "$s" -o "$o"
    OBJS+=("$o")
done
clang-14 -fPIC -DDF_EMBED_IMAGES -c src/gen/img_embed.S -o "$OUT/img_embed.o"
OBJS+=("$OUT/img_embed.o")
for l in src/globals.ll src/intrinsics.ll src/cpuid.ll; do
    o="$OUT/$(basename "$l" .ll).o"
    clang-14 -fPIC -O1 -Wno-override-module -c "$l" -o "$o"
    OBJS+=("$o")
done

LIFTED=(
    build/ir/wz/c00/O1/wz_c00.o
    build/ir/wz/c01/O1/wz_c01.o
    build/ir/wz/c02/O1/wz_c02.o
    build/ir/wz/c03/O1/wz_c03.o
    build/ir/wz/c04/O1/wz_c04.o
    build/ir/wz/c05/O1/wz_c05.o
    build/ir/stdcxx/c00/O1/stdcxx_c00.o
    build/ir/gcc_s/c00/O1/gcc_s_c00.o
)

echo "== check_dup_defs (G8b SO OBJ gate)"
python3 -I scripts/check_dup_defs.py --objs "${LIFTED[@]}" "${OBJS[@]}"

SO="$OUT/libwarzone2100_host.so"
echo "== link $SO"
clang-14 -fuse-ld=lld -Bbuild/tools -shared -fPIC -Wl,-z,text -Wl,-z,noexecstack -Wl,-z,now \
    -Wl,--version-script="$ROOT/android/libwarzone2100.map" \
    -Wl,-rpath,"$ROOT/build/arm64-libs/lib" \
    -L"$ROOT/build/arm64-libs/lib" \
    -o "$SO" "${LIFTED[@]}" "${OBJS[@]}" \
    -lSDL2 -lphysfs -lsodium -lminiupnpc -lopenal -ldl -lpthread -lm

readelf -d "$SO" | grep -q TEXTREL && { echo "GATE FAIL: TEXTREL in $SO" >&2; exit 1; }
BAD_ABS=$(readelf --dyn-syms -W "$SO" | awk '$7=="ABS" {print $0}' || true)
[ -z "$BAD_ABS" ] || { echo "GATE FAIL: SHN_ABS symbols in $SO: $BAD_ABS" >&2; exit 1; }
EXPORTS=$(readelf --dyn-syms -W "$SO" | awk '$7!="UND" && $5=="GLOBAL" {print $8}' | tr '\n' ' ')
[ "$EXPORTS" = "SDL_main " ] || { echo "GATE FAIL: unexpected exports [$EXPORTS]" >&2; exit 1; }
echo "Built $SO ($(stat -c %s "$SO") bytes), exports: [$EXPORTS]"

clang-14 -O2 -Wall -Wextra -c scripts/inapp_dlopen_host.c -o "$OUT/inapp_dlopen_host.o"
clang-14 -o "$OUT/inapp_dlopen_host" "$OUT/inapp_dlopen_host.o" -ldl -lpthread

DATADIR="$ROOT/originals/extracted/usr/share/games/warzone2100"

echo "== G8b test 1: --version on non-main thread with 3 spinner threads"
set +e
LD_LIBRARY_PATH="$ROOT/build/arm64-libs/lib" "$OUT/inapp_dlopen_host" \
    --so "$SO" --threads "${THREADS:-3}" -- --version >"$OUT/ver_stdout.txt" 2>"$OUT/ver_stderr.txt"
rc=$?
set -e
[ "$rc" = "1" ] || { echo "FAIL G8b version rc=$rc"; cat "$OUT/ver_stderr.txt"; exit 1; }
diff -u "$ROOT/oracle/reference/g3_version/stdout.txt" "$OUT/ver_stdout.txt"
grep -q "HOST ATEXIT HANDLER RAN" "$OUT/ver_stderr.txt" && { echo "FAIL: host atexit ran"; exit 1; }
grep -q "image window mapping: 2000000000-" "$OUT/ver_stderr.txt" || { echo "FAIL: missing B mapping"; exit 1; }
echo "PASS G8b --version (rc=1, B mapped, host atexit untouched)"

echo "== G8b test 2: g4_saveandquit on non-main thread with 3 spinner threads"
CFG="$OUT/cfg_g4"
rm -rf "$CFG" && mkdir -p "$CFG"
LD_LIBRARY_PATH="$ROOT/build/arm64-libs/lib" timeout 180 "$OUT/inapp_dlopen_host" \
    --so "$SO" --threads "${THREADS:-3}" -- \
    "--configdir=$CFG" "--datadir=$DATADIR" \
    --nosound --notexturecompression --headless --autogame \
    --skirmish=highground.json --saveandquit=savegames/skirmish/init_check.gam \
    --debug=wz --debug=net --debug=sync --flush-debug-stderr \
    >"$OUT/g4_stdout.txt" 2>"$OUT/g4_stderr.txt"
grep -q "HOST ATEXIT HANDLER RAN" "$OUT/g4_stderr.txt" && { echo "FAIL: host atexit ran"; exit 1; }
grep -q "image window mapping: 2000000000-" "$OUT/g4_stderr.txt" || { echo "FAIL: missing B mapping"; exit 1; }
python3 - "$ROOT/oracle/reference/g4_saveandquit" "$OUT" "$CFG" <<'PY'
import hashlib, os, re, sys
ref_dir, out_dir, cfg = sys.argv[1], sys.argv[2], sys.argv[3]
pat = re.compile(r"(\[calcDataHash:111\] DataHash\[\s*\d+\] = [0-9a-f]+)")
log_txt = open(os.path.join(out_dir, "g4_stderr.txt"), errors="replace").read()
got = pat.findall(log_txt)
ref = [l.strip() for l in open(os.path.join(ref_dir, "datahashes.txt")) if l.strip()]
if got != ref:
    raise SystemExit(f"DataHash mismatch: got {len(got)} vs ref {len(ref)}")
save_dir = os.path.join(cfg, "savegames/skirmish/init_check")
checked = 0
for line in open(os.path.join(ref_dir, "savegame_sha256.txt")):
    status, sz, digest, name = line.strip().split("\t")
    if status == "IDENTICAL":
        h = hashlib.sha256(open(os.path.join(save_dir, name), "rb").read()).hexdigest()
        if h != digest:
            raise SystemExit(f"Save file {name} mismatch")
        checked += 1
print(f"PASS G8b g4_saveandquit: {len(got)}/{len(ref)} DataHash identical; {checked} deterministic saves identical")
PY
echo "G8b HOSTED WZ SO TEST PASS"
