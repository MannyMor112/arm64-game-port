#!/usr/bin/env bash
# Gates for a finished Play bundle; every check reads the .aab itself, not the build tree.
# Usage: BUNDLETOOL=bundletool.jar bash android/play/scripts/verify_bundle.sh FILE.aab EXPECTED_VERSION_CODE
#  1 bundletool validate   2 manifest (version, target 36, not debuggable)   3 upload-key signature
#  4 native libs: aarch64, 16 KB LOAD alignment   5 JNI: every native method of the app's Java has an export IN THE BUNDLE
#  6 game data complete vs payload.txt   7 sizes vs Play limits
set -euo pipefail
AAB=$(readlink -f "$1"); VC=$2; PLAY="$(cd "$(dirname "$0")/.." && pwd)"; ROOT="$(cd "$PLAY/../.." && pwd)"
BT=(java -Xmx1500m -jar "${BUNDLETOOL:?path to bundletool jar}"); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fail=0; ok() { echo "PASS $1"; }; bad() { echo "FAIL $1"; fail=1; }
( "${BT[@]}" validate --bundle="$AAB" > "$T/validate.txt" 2>&1 && echo ok > "$T/validate.rc" ) || true &
"${BT[@]}" dump manifest --bundle="$AAB" > "$T/m.xml"
jarsigner -verify "$AAB" > "$T/sig.txt" 2>&1 || true
keytool -printcert -jarfile "$AAB" > "$T/cert.txt" 2>&1 || true
wait
[ -f "$T/validate.rc" ] && ok "bundletool validate" || { bad "bundletool validate"; tail -5 "$T/validate.txt"; }
grep -o 'package="[^"]*"\|android:versionCode="[^"]*"\|android:versionName="[^"]*"\|android:minSdkVersion="[^"]*"\|android:targetSdkVersion="[^"]*"' "$T/m.xml" | tr '\n' ' '; echo
grep -q "android:versionCode=\"$VC\"" "$T/m.xml" && grep -q 'android:targetSdkVersion="36"' "$T/m.xml" && ! grep -q 'debuggable="true"' "$T/m.xml" && ok manifest || bad manifest
grep -q "jar verified" "$T/sig.txt" && ok "signed: $(grep -m1 'SHA256:' "$T/cert.txt" | tr -d ' \t')" || bad signature
unzip -q "$AAB" 'base/lib/*' base/assets/payload.txt -d "$T"
python3 - "$AAB" "$T" <<'PY' && ok "libs + data + sizes" || bad "libs/data/sizes"
import os, sys, zipfile
from elftools.elf.elffile import ELFFile
aab, t = sys.argv[1:]; bad = 0; d = f"{t}/base/lib/arm64-v8a"
assert os.listdir(f"{t}/base/lib") == ["arm64-v8a"], "unexpected ABI"
for f in sorted(os.listdir(d)):
    with open(f"{d}/{f}", "rb") as fp:
        e = ELFFile(fp); al = {s["p_align"] for s in e.iter_segments() if s["p_type"] == "PT_LOAD"}
        if al != {0x4000} or e["e_machine"] != "EM_AARCH64": print("  bad lib", f, al); bad = 1
print("  libs:", len(os.listdir(d)))
want = dict(l.rstrip("\n").split("\t") for l in open(f"{t}/base/assets/payload.txt", encoding="utf-8") if "\t" in l)
z = zipfile.ZipFile(aab); pre = "aa_data/assets/data/"
have = {i.filename[len(pre):]: str(i.file_size) for i in z.infolist() if i.filename.startswith(pre) and not i.is_dir()}
print(f"  data files: {len(have)} in the pack, {len(want)} in payload.txt"); bad |= have != want
sz = lambda m: sum(i.compress_size for i in z.infolist() if i.filename.startswith(m)) / 1e6
print(f"  compressed: base {sz('base/'):.1f} MB (limit 200), aa_data {sz('aa_data/'):.1f} MB (limit 1500)")
bad |= sz("base/") > 200 or sz("aa_data/") > 1500
sys.exit(bad)
PY
python3 "$ROOT/android/check_jni.py" "$T/base/lib/arm64-v8a" "$PLAY/app/src/main/java" --allow $(grep -o 'HIDDeviceManager\.HIDDevice[A-Za-z]*' "$PLAY/scripts/stage_inputs.sh" | sort -u) > "$T/jni.txt" && ok "JNI exports" || { bad "JNI exports"; cat "$T/jni.txt"; }
[ $fail = 0 ] && echo "BUNDLE OK $(sha256sum "$AAB")" || { echo "BUNDLE NOT OK"; exit 1; }
