#!/usr/bin/env bash
# G7: APK-faithful emulated-Android run (also accepts a Play .aab). Everything comes out of the built package: lib/arm64-v8a/* and assets/data/**.
# Android 14's own linker64 + bionic (BIONIC_ROOT) runs inapp_dlopen_host (cross-compiled for bionic), which loads
# libSDL2.so RTLD_GLOBAL, starts spinner threads and dlopens libalienarena.so on a non-main thread like SDLActivity.
# Cases (dedicated server, no video; under a pty because the game silences stdout otherwise):
#   g4_ded   : +set dedicated 1 +map dm-dynamo                    vs oracle/reference/g4_ded_dynamo.x86.tty
#   g4_sjlj  : +set dedicated 1 +map nosuchmap +map dm-dynamo     vs build/sj_x86 (ERR_DROP -> longjmp -> next map)
set -euo pipefail
. "$(dirname "$0")/ndk_env.sh"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
APK=$(readlink -f "${1:-build/android/aa-debug.apk}")
SO_OVERRIDE=${SO_OVERRIDE:-}
W=$ROOT/build/android/apkrun; R=$BIONIC_ROOT
rm -rf "$W"; mkdir -p "$W/lib" "$W/files/data" "$W/host"
python3 - "$APK" "$W" <<'PY'
import os, sys, zipfile
apk, w = sys.argv[1], sys.argv[2]; n_lib = n_dat = 0
with zipfile.ZipFile(apk) as z:
    for i in z.infolist():
        name = i.filename                                 # an .aab (Play bundle) keeps the same files under module folders
        for m in ("base/", "aa_data/"):
            if name.startswith(m): name = name[len(m):]
        if name.startswith("lib/arm64-v8a/"):
            open(os.path.join(w, "lib", os.path.basename(name)), "wb").write(z.read(i)); n_lib += 1
        elif name.startswith("assets/data/") and not i.is_dir():
            rel = name[len("assets/data/"):]
            if not (rel.startswith("arena/") or rel.startswith("data1/default") or rel.startswith("data1/maps/dm-dynamo")
                    or rel == "data1/pics/colormap.pcx" or rel.startswith("data1/botinfo/") or rel.startswith("data1/scripts/") or rel.endswith(".cfg")):
                continue      # the dedicated-server cases need only these (the full set is unpacked on the phone)
            out = os.path.join(w, "files/data", rel); os.makedirs(os.path.dirname(out), exist_ok=True)
            with z.open(i) as src, open(out, "wb") as dst:
                while True:
                    b = src.read(1 << 20)
                    if not b: break
                    dst.write(b)
            n_dat += 1
print(f"extracted from APK: {n_lib} libs, {n_dat} data files")
PY
[ -n "$SO_OVERRIDE" ] && { cp "$SO_OVERRIDE" "$W/lib/libalienarena.so"; echo "NOTE: libalienarena.so replaced by $SO_OVERRIDE (not APK-faithful)"; }
$ACC $ALD -O2 -Wall -Wextra scripts/inapp_dlopen_host.c -o "$W/host/inapp_dlopen_host" -ldl
LDP="$W/lib:$R/apex/com.android.runtime/lib64/bionic:$R/system/lib64:$R/apex/com.android.i18n/lib64"
fail=0
run_case() {   # name, reference, args...
    local n=$1 ref=$2; shift 2
    local d=$W/$n; rm -rf "$d"; mkdir -p "$d/home/.local/share"
    cat > "$d/run.sh" <<EOS
#!/usr/bin/env bash
exec env -i LD_LIBRARY_PATH="$LDP" HOME="$d/home" AA_DATADIR="$W/files/data" TMPDIR=/tmp LANG=C LC_ALL=C TZ=UTC \
    "$R/apex/com.android.runtime/bin/linker64" "$W/host/inapp_dlopen_host" --so "$W/lib/libalienarena.so" --threads 3 -- $*
EOS
    chmod +x "$d/run.sh"
    timeout ${TIMEOUT_SECS:-120} script -qfec "$d/run.sh" "$d/c.tty" < /dev/null > /dev/null || true
    tr -d '\r' < "$d/c.tty" | sed -e 's/\x1b\[[0-9;]*m//g' -e '/^Script /d' -e '/^\[host\]/d' -e '/^\[recomp\]/d' -e '/linker: Warning: failed to find generated linker configuration/d' \
        -e 's#/[^ ]*/\(arena\|cor-games\)#<DIR>/\1#g' -e '/using zlib version/d' -e '/^\s*$/d' > "$d/c.txt"
    tr -d '\r' < "$ref" | sed -e 's/\x1b\[[0-9;]*m//g' -e '/^Script /d' -e 's#/[^ ]*/\(arena\|cor-games\)#<DIR>/\1#g' \
        -e '/using zlib version/d' -e '/^Created directory/d' -e '/^\s*$/d' > "$d/ref.txt"
    sed -i '/^Created directory/d' "$d/c.txt"
    if diff -q "$d/ref.txt" "$d/c.txt" > /dev/null; then echo "$n: PASS ($(wc -l < "$d/c.txt") lines identical)"
    else echo "$n: FAIL"; diff "$d/ref.txt" "$d/c.txt" | head -20; fail=1; fi
}
run_case g4_ded "$ROOT/oracle/reference/g4_ded_dynamo.x86.tty" +set dedicated 1 +map dm-dynamo
run_case g4_sjlj "$ROOT/oracle/reference/g4_sjlj.x86.tty" +set dedicated 1 +map nosuchmap +map dm-dynamo
[ $fail = 0 ] && echo "APK-FAITHFUL BIONIC RUN PASS ($(sha256sum "$APK" | cut -c1-16))" || { echo "BIONIC RUN FAIL"; exit 1; }
