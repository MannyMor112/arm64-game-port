#!/bin/bash
# build_apk.sh - package the APK (no Gradle: javac + d8 + aapt2 + zip + zipalign + apksigner). It contains no game
# files: the start screen imports the player's own copy.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
SDK=/opt/android-sdk; BT=$SDK/build-tools/36.0.0; JAR=$SDK/platforms/android-36/android.jar
QX="/usr/local/bin/qemu-x86_64-static -L /opt/x86_64-sysroot"
SDL_JAVA=/var/oled/df-build/android/src/SDL2-2.30.9/android-project/app/src/main/java/org/libsdl/app
LIBS="libSDL2.so"
W=build/android/apk_tmnt2; rm -rf "$W"; mkdir -p "$W/classes" "$W/stage/lib/arm64-v8a" "$W/stage/assets"
cp android/gamedata.txt "$W/stage/assets/"      # made by make_manifest.py, no game data and no token in it
[ -f build/and/libgame.so ] || { echo "run android/build_bionic.sh first" >&2; exit 1; }
strip -o "$W/stage/lib/arm64-v8a/libgame.so" build/and/libgame.so
for l in $LIBS; do
    [ -f "../alien-arena/build/android/lib/$l" ] || { echo "Missing ../alien-arena/build/android/lib/$l" >&2; exit 1; }
    strip -o "$W/stage/lib/arm64-v8a/$l" "../alien-arena/build/android/lib/$l"; done
SDLJ="$W/sdljava/org/libsdl/app"; mkdir -p "$SDLJ" && cp "$SDL_JAVA"/*.java "$SDLJ/"
python3 - "$SDLJ/HIDDeviceManager.java" <<'PYP'
import sys
p = sys.argv[1]; s = open(p).read()
old = "            sManager = new HIDDeviceManager(context);"
new = ("            try { sManager = new HIDDeviceManager(context); }\n"
       "            catch (UnsatisfiedLinkError e) { android.util.Log.w(\"SDL\", \"hidapi not in libSDL2.so: \" + e); return null; }")
assert s.count(old) == 1, "HIDDeviceManager patch anchor not found"
open(p, "w").write(s.replace(old, new))
PYP
JAVA_SRCS=($(find android/java "$W/sdljava" -name '*.java'))
if ! javac -source 11 -target 11 -nowarn -cp "$JAR" -d "$W/classes" "${JAVA_SRCS[@]}" > "$W/javac.log" 2>&1; then
    grep -v "bootstrap class path" "$W/javac.log" || true; echo "build_apk: javac FAILED" >&2; exit 1; fi
java -cp "$BT/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 29 --lib "$JAR" --output "$W/stage" \
    $(find "$W/classes" -name '*.class')
$QX "$BT/aapt2" link --manifest android/AndroidManifest.xml -I "$JAR" -o "$W/base.apk"
cp "$W/base.apk" "$W/unsigned.apk"
(cd "$W/stage" && zip -q -r ../unsigned.apk classes.dex lib assets)
$QX "$BT/zipalign" -f -p 4 "$W/unsigned.apk" "$W/aligned.apk"; rm -f "$W/unsigned.apk"
KS=$HOME/.android-hb-debug.keystore
[ -f "$KS" ] || keytool -genkeypair -keystore "$KS" -storepass android -keypass android \
    -alias hbdebug -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Recomp debug" >/dev/null 2>&1
APK=build/android/${APK_NAME:-tmnt2-battle-nexus.apk}
java -Xmx2g -jar "$BT/lib/apksigner.jar" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android --out "$APK" "$W/aligned.apk"
java -Xmx2g -jar "$BT/lib/apksigner.jar" verify "$APK" && echo "apksigner verify: OK"
sha256sum "$APK"; ls -l "$APK"
