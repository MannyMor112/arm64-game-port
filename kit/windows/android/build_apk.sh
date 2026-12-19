#!/bin/bash
# build_apk.sh - package the diagnostic APK (no Gradle: javac + d8 + aapt2 + zip + zipalign + apksigner).
# Far Cry 3 data is non-free: private release asset only.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
SDK=/opt/android-sdk; BT=$SDK/build-tools/36.0.0; JAR=$SDK/platforms/android-36/android.jar
QX="/usr/local/bin/qemu-x86_64-static -L /opt/x86_64-sysroot"
GAMEDIR=${GAMEDIR:-<game dir>}
W=build/android/apk_fc3; rm -rf "$W"; mkdir -p "$W/classes" "$W/stage/lib/arm64-v8a" "$W/stage/assets"
[ -f build/and/game ] || { echo "run android/build_bionic.sh first" >&2; exit 1; }
strip -o "$W/stage/lib/arm64-v8a/libgame.so" build/and/game; chmod +x "$W/stage/lib/arm64-v8a/libgame.so"
# game directory as a zip asset (runtime reads it from filesDir)
(cd "$GAMEDIR" && zip -q -r -X "$ROOT/$W/stage/assets/gamedir.zip" . -x '*.cab' '*.hdr')
echo "gamedir.zip: $(stat -c %s "$W/stage/assets/gamedir.zip") bytes"
JAVA_SRCS=($(find android/java -name '*.java'))
javac -source 11 -target 11 -nowarn -cp "$JAR" -d "$W/classes" "${JAVA_SRCS[@]}"
java -cp "$BT/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 29 --lib "$JAR" --output "$W/stage" \
    $(find "$W/classes" -name '*.class')
$QX "$BT/aapt2" link --manifest android/AndroidManifest.xml -I "$JAR" -o "$W/base.apk"
cp "$W/base.apk" "$W/unsigned.apk"
(cd "$W/stage" && zip -q -r ../unsigned.apk classes.dex lib && zip -q -0 ../unsigned.apk assets/gamedir.zip)
$QX "$BT/zipalign" -f -p 4 "$W/unsigned.apk" "$W/aligned.apk"; rm -f "$W/unsigned.apk"
KS=$HOME/.android-fc3-debug.keystore
[ -f "$KS" ] || keytool -genkeypair -keystore "$KS" -storepass android -keypass android \
    -alias fc3debug -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=FC3 recompiled debug" >/dev/null 2>&1
APK=build/android/fc3-boot1.apk
java -Xmx2g -jar "$BT/lib/apksigner.jar" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android --out "$APK" "$W/aligned.apk"
java -Xmx2g -jar "$BT/lib/apksigner.jar" verify "$APK" && echo "apksigner verify: OK"
sha256sum "$APK"; ls -l "$APK"
