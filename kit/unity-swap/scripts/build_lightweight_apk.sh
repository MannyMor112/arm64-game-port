#!/usr/bin/env bash
# Build the lightweight (~45 MB) single-download Android APK with built-in resumable OBB downloader.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

DATA_DIR="${1:-build/android_data}"
OUT_APK="${2:-build/android/project-digimon-v1.17-android-installer.apk}"
ANDROID_JAR="/opt/android-sdk/platforms/android-36/android.jar"
BT="/opt/android-sdk/build-tools/36.0.0"
PLAYER="input/android-player/Variations/mono/Release"
KEYSTORE="${HOME}/.android-digimon-debug.keystore"

mkdir -p build/android/classes build/android/dex

python3 - <<'PY'
import json, re
m = json.load(open("build/android/obb122/manifest.json"))
p = "android/src/com/draco74/projectdigimon/ObbDownloader.java"
s = open(p).read()
rows = "".join('        new Obb("%(name)s", "%(remote)s", %(size)dL,\n            "%(sha256)s", %(reuseAt)dL, %(reuseLen)dL, %(oldAt)dL,\n            "%(prev)s", %(prevSize)dL, %(keep)dL),\n' % r for r in m)
s = re.sub(r"(OBBS = \{\n).*?(    \};)", lambda k: k[1] + rows + k[2], s, flags=re.S)
open(p, "w").write(s)
PY

echo "=== 1. Compile Java (DigimonActivity + ObbDownloader + TouchControlsView) -> classes.dex ==="
rm -rf build/android/classes/* build/android/dex/*
javac --release 11 \
    -cp "${ANDROID_JAR}:${PLAYER}/Classes/classes.jar" \
    -d build/android/classes \
    android/src/com/draco74/projectdigimon/ObbDownloader.java \
    android/src/com/draco74/projectdigimon/ObbDownloadService.java \
    android/src/com/draco74/projectdigimon/TouchControlsView.java \
    android/src/com/draco74/projectdigimon/DigimonActivity.java

"$BT/d8" --min-api 24 --lib "$ANDROID_JAR" --output build/android/dex \
    build/android/classes/com/draco74/projectdigimon/*.class \
    "${PLAYER}/Classes/classes.jar"

echo "=== 2. Compile resources + Link AndroidManifest.xml -> base.apk ==="
mkdir -p build/android/res-flat
rm -rf build/android/res-flat/*
"$BT/aapt2" compile --dir android/res -o build/android/res-flat/res.zip
"$BT/aapt2" link \
    -o build/android/base.apk \
    -I "$ANDROID_JAR" \
    --manifest android/AndroidManifest.xml \
    build/android/res-flat/res.zip \
    --min-sdk-version 24 \
    --target-sdk-version 34 \
    --version-code 122 \
    --version-name "1.17-android-b6"

echo "=== 3. Assemble lightweight APK (bootstrap data + Managed + Unity libs + OBB settings) ==="
python3 - "$DATA_DIR" "$PLAYER" build/android/base.apk build/android/unaligned-lite.apk <<'PY'
import os, sys, zipfile

data_dir, player, base_apk, out_apk = sys.argv[1:5]
OBB_GUID = "d1610000117045f288f88f591b2e0001"
SETTINGS_XML = '<?xml version="1.0" encoding="utf-8"?>\n<settings>\n  <bool name="useObb">True</bool>\n</settings>\n'
APK_KEEP_FILES = {
    "app.info", "boot.config", "globalgamemanagers", "globalgamemanagers.assets",
    "RuntimeInitializeOnLoads.json", "ScriptingAssemblies.json",
    "level0", "level0.resS", "sharedassets0.assets",
}

with zipfile.ZipFile(base_apk, "r") as zin, \
     zipfile.ZipFile(out_apk, "w", allowZip64=False) as zout:

    for item in zin.infolist():
        zout.writestr(item, zin.read(item.filename))

    zout.write("build/android/dex/classes.dex", "classes.dex", compress_type=zipfile.ZIP_DEFLATED)

    for lp in [
        f"{player}/Libs/armeabi-v7a/libmain.so",
        f"{player}/Libs/armeabi-v7a/libunity.so",
        f"{player}/MonoLibs/armeabi-v7a/libmonobdwgc-2.0.so",
        f"{player}/MonoLibs/armeabi-v7a/libmono-native.so",
        f"{player}/MonoLibs/armeabi-v7a/libMonoPosixHelper.so",
    ]:
        zout.write(lp, "lib/armeabi-v7a/" + os.path.basename(lp), compress_type=zipfile.ZIP_STORED)

    # Unity OBB mount triggers
    # libunity opens AssetManager "unity_obb_guid" and the OBB zip-root entry of the same name
    zout.writestr("assets/unity_obb_guid", OBB_GUID.encode("ascii"), compress_type=zipfile.ZIP_STORED)
    zout.writestr("assets/bin/Data/settings.xml", SETTINGS_XML.encode("utf-8"), compress_type=zipfile.ZIP_DEFLATED)

    n = 0
    for fn in sorted(APK_KEEP_FILES):
        full = os.path.join(data_dir, fn)
        if os.path.exists(full):
            ctype = zipfile.ZIP_STORED if fn.endswith(".resS") or fn == "globalgamemanagers" else zipfile.ZIP_DEFLATED
            zout.write(full, "assets/bin/Data/" + fn, compress_type=ctype)
            n += 1

    for sub in ("Managed", "Resources"):
        sdir = os.path.join(data_dir, sub)
        if not os.path.isdir(sdir):
            continue
        for dirpath, _, filenames in os.walk(sdir):
            for fn in sorted(filenames):
                if fn.startswith("unity default resources"):
                    continue  # desktop version; Unity's own Android file is added below
                full = os.path.join(dirpath, fn)
                rel = os.path.relpath(full, data_dir).replace("\\", "/")
                zout.write(full, "assets/bin/Data/" + rel, compress_type=zipfile.ZIP_DEFLATED)
                n += 1

    # libunity opens Data/"unity default resources" (Data root, not Data/Resources) before anything else renders
    zout.write("input/android-player/Data/unity default resources", "assets/bin/Data/unity default resources",
               compress_type=zipfile.ZIP_STORED)
    zout.write(os.path.join(data_dir, "StreamingAssets/UnityServicesProjectConfiguration.json"),
               "assets/UnityServicesProjectConfiguration.json", compress_type=zipfile.ZIP_DEFLATED)

    # Include Mono etc/mono config files (machine.config, browscap.ini, etc.)
    mono_etc = "input/extracted/ProjectDIGIMON/MonoBleedingEdge/etc"
    if os.path.isdir(mono_etc):
        for dirpath, _, filenames in os.walk(mono_etc):
            for fn in sorted(filenames):
                full = os.path.join(dirpath, fn)
                rel = os.path.relpath(full, mono_etc).replace("\\", "/")
                zout.write(full, "assets/bin/Data/Managed/etc/" + rel, compress_type=zipfile.ZIP_DEFLATED)
                n += 1
    print(f"Lightweight APK packed: {n} bootstrap data files")
PY

echo "=== 4. Zipalign + Sign lightweight APK ==="
rm -f "$OUT_APK"
"$BT/zipalign" -p -f 4 build/android/unaligned-lite.apk "$OUT_APK"
rm -f build/android/unaligned-lite.apk
"$BT/apksigner" sign --ks "$KEYSTORE" --ks-pass pass:android --key-pass pass:android \
    --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
    "$OUT_APK"
"$BT/apksigner" verify --verbose "$OUT_APK"
ls -lh "$OUT_APK"
sha256sum "$OUT_APK"
