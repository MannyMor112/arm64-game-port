#!/usr/bin/env bash
# Package org.recomp.aa debug APK (no Gradle): javac + d8 + aapt2 + zip + zipalign + apksigner.
# Contains Debian alien-arena-data (non-free section; redistribution allowed per its copyright file) + fonts:
# PRIVATE delivery only (release asset), never a public repo.
set -euo pipefail
. "$(dirname "$0")/ndk_env.sh"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
SDK=/opt/android-sdk; BT=$SDK/build-tools/36.0.0; JAR=$SDK/platforms/android-36/android.jar
QX="/usr/local/bin/qemu-x86_64-static -L /opt/x86_64-sysroot"
SDL_JAVA=${ANDROID_HOST_DIR:-$HOME/android}/src/SDL2-2.30.9/android-project/app/src/main/java/org/libsdl/app
DATA=$ROOT/originals/data/usr/share/games/alien-arena
LIBS="libalienarena.so libSDL2.so libgl4es.so libc++_shared.so libopenal.so libjpeg.so libfreetype.so libpng16.so
      libogg.so libvorbis.so libvorbisfile.so"
W=build/android/apk_aa
rm -rf "$W"; mkdir -p "$W/classes" "$W/stage/lib/arm64-v8a" "$W/stage/assets"
# libgl4es.so is staged by build_android_libs.sh; a gl4es patch made after that would silently miss the APK (build 3: caught by
# checksum). Always take the current build, and refuse if the gl4es sources are newer than it.
G=build/gl4es-android/libgl4es.so
[ -n "$(find build/third_party/gl4es-1.1.6/src -newer "$G" -name '*.c' | head -1)" ] && { echo "gl4es sources newer than $G: run scripts/build_gl4es.sh android" >&2; exit 1; }
cp -f "$G" "$AOUT/lib/libgl4es.so"
for l in $LIBS; do
    [ -f "$AOUT/lib/$l" ] || { echo "Missing $AOUT/lib/$l" >&2; exit 1; }
    strip -o "$W/stage/lib/arm64-v8a/$l" "$AOUT/lib/$l"; done
# Game data: zipped through a symlink (zip follows links, so the font links resolve to the real fonts)
ln -s "$DATA" "$W/stage/assets/data"
(cd "$DATA" && find -L . -type f ! -name '.*' | sed 's|^\./||' | LC_ALL=C sort | while read -r f; do
    printf '%s\t%s\n' "$f" "$(stat -L -c %s "$f")"; done) > "$W/payload.body"
{ echo "payload $(sha256sum "$W/payload.body" | cut -c1-16)"; cat "$W/payload.body"; } > "$W/stage/assets/payload.txt"
echo "payload: $(wc -l < "$W/payload.body") files, $(awk -F'\t' '{s+=$2} END {printf "%d", s/1048576}' "$W/payload.body") MB"
# SDL's Java (2.30.9), HIDDeviceManager patched as in run 4 (libSDL2.so has no hidapi)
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
python3 android/check_jni.py "$W/stage/lib/arm64-v8a" android/aa_apk/java "$W/sdljava" --allow \
    HIDDeviceManager.HIDDeviceRegisterCallback HIDDeviceManager.HIDDeviceReleaseCallback HIDDeviceManager.HIDDeviceConnected \
    HIDDeviceManager.HIDDeviceOpenPending HIDDeviceManager.HIDDeviceOpenResult HIDDeviceManager.HIDDeviceDisconnected \
    HIDDeviceManager.HIDDeviceInputReport HIDDeviceManager.HIDDeviceFeatureReport
JAVA_SRCS=($(find android/aa_apk/java "$W/sdljava" -name '*.java'))
if ! javac -source 11 -target 11 -nowarn -cp "$JAR" -d "$W/classes" "${JAVA_SRCS[@]}" > "$W/javac.log" 2>&1; then
    grep -v "bootstrap class path" "$W/javac.log" || true; echo "build_apk: javac FAILED" >&2; exit 1; fi
java -cp "$BT/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 29 --lib "$JAR" --output "$W/stage" $(find "$W/classes" -name '*.class')
$QX "$BT/aapt2" link --manifest android/aa_apk/AndroidManifest.xml -I "$JAR" -o "$W/base.apk"
cp "$W/base.apk" "$W/unsigned.apk"
(cd "$W/stage" && zip -q -r ../unsigned.apk classes.dex lib && zip -q -0 ../unsigned.apk assets/payload.txt \
    && zip -q -r -n .jpg:.ogg:.png:.tga.gz ../unsigned.apk assets/data)
$QX "$BT/zipalign" -f -p 4 "$W/unsigned.apk" "$W/aligned.apk"; rm -f "$W/unsigned.apk"
KS=$HOME/.android-aa-debug.keystore
[ -f "$KS" ] || keytool -genkeypair -keystore "$KS" -storepass android -keypass android \
    -alias aadebug -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=AA recompiled debug" >/dev/null 2>&1
APK=build/android/aa-debug.apk
java -Xmx2g -jar "$BT/lib/apksigner.jar" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android --out "$APK" "$W/aligned.apk"
java -Xmx2g -jar "$BT/lib/apksigner.jar" verify "$APK" && echo "apksigner verify: OK"
rm -f "$W/aligned.apk" "$W/base.apk"
sha256sum "$APK"; ls -l "$APK"
