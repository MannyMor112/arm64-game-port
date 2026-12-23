#!/usr/bin/env bash
# run_bionic.sh <outdir> [secs] - headless run of the Android libraries under Android 14's linker64 + bionic (no Vulkan there: -batchmode
# -nographics). LIBS=dir (default build/android/lib), DATA=dir. PASS = "InitLoad - [8]" in unity.log and no crash. Offline.
set -euo pipefail; cd "$(dirname "$0")/.."; . android/ndk_env.sh; P=$PWD; R=$BIONIC_ROOT; O=$(realpath -m "$1"); S=${2:-300}
L=$(realpath "${LIBS:-build/android/lib}"); D=$(realpath "${DATA:-originals/game}"); rm -rf "$O"; mkdir -p "$O/files/home"
$ACC $ALD -O2 -Wall android/bionic_host.c -o "$O/host" -ldl
cp -rs "$D" "$O/files/data"   # link farm: the log path is <data>/../unity.log
unshare -rn timeout -k 5 "$S" env -i LD_LIBRARY_PATH="$L:$R/apex/com.android.runtime/lib64/bionic:$R/system/lib64:$R/apex/com.android.i18n/lib64" \
    ${XENV:-} COLONISTS_MONO_DIR="$L" HOME="$O/files/home" TMPDIR=/tmp LANG=C ${GFX:+COL_FAKEWIN=1} COL_ARGS="${GFX:--batchmode -nographics}" ANDROID_ROOT="$R/system" ANDROID_DATA="$O/files" \
    "$R/apex/com.android.runtime/bin/linker64" "$O/host" "$L/libcolonists.so" "$O/files/data" "$O/colonists.log" > "$O/host.txt" 2>&1 & p=$!
ok=0
for i in $(seq "$S"); do kill -0 $p 2>/dev/null || break; cat "$O/files/unity.log" 2>/dev/null | command grep -q "InitLoad - \[8\]" && { ok=1; sleep "${EXTRA:-20}"; break; }; sleep 1; done
if [ -n "${GFX:-}" ]; then   # GFX=<any extra argument, e.g. -single-instance>: Vulkan start-up up to the device list (the test root has no GPU driver)
    kill $p 2>/dev/null || true; wait $p || true; command grep -h "dlopen\|vk" "$O/colonists.log" || true; head -n 40 "$O/files/unity.log"
    command grep -q "vkCreateInstance -> 0" "$O/colonists.log" "$O/files/unity.log" && { echo "BIONIC GFX PASS (instance created)"; exit 0; } || { echo "BIONIC GFX FAIL"; exit 1; }
fi
alive=0; kill -0 $p 2>/dev/null && { alive=1; kill $p; }; wait $p || true
[ $ok = 1 ] && [ $alive = 1 ] && echo "BIONIC HEADLESS PASS (${i}s to InitLoad [8], still running ${EXTRA:-20}s later)" || { echo "BIONIC HEADLESS FAIL (reached=$ok alive=$alive)"; for f in "$O/host.txt" "$O/colonists.log"; do tail -n 20 "$f"; done; exit 1; }
