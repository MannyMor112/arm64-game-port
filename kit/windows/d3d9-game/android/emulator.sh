#!/bin/bash
# emulator.sh - the APK in Google's Android emulator on an x86-64 Linux PC (needs /dev/kvm, about 10 GB of disk). The system image translates ARM64
# libraries, so the real APK runs without a phone. It proves screens, touch, files and the app itself; it says nothing about speed or a phone's GPU driver (T46).
#   emulator.sh install             emulator and system image, about 7 GB
#   emulator.sh boot [WxH]          headless; the first boot takes one or two minutes
#   emulator.sh push FOLDER PKG     a folder made exactly as the app stores it -> files/game (adb push; a tar pipe can hang)
#   emulator.sh env PKG NAME=VALUE..  files/env.txt, read by GameActivity (W32_CTL, W32_SHADER_DUMP, W32_TRACE_PIXELS)
#   emulator.sh shot FILE.png       tap: adb shell input tap X Y; hold a button at a low frame rate: input swipe X Y X Y 500
set -eu
A_HOST=${ANDROID_HOST_DIR:-$HOME/android}; export ANDROID_SDK_ROOT=$A_HOST/sdk ANDROID_AVD_HOME=${ANDROID_AVD_HOME:-$A_HOST/avd} HOME=$A_HOST      # sdkmanager needs a HOME it can write to
IMG="system-images;android-34;google_apis;x86_64"; ADB=$ANDROID_SDK_ROOT/platform-tools/adb; E=$ANDROID_SDK_ROOT/emulator; c=${1:?command}; shift
own() { $ADB shell "U=\$(stat -c %U /data/data/$1); chown -R \$U:\$U /data/data/$1/files; restorecon -R /data/data/$1/files" 2>/dev/null; }
case $c in
install) "$ANDROID_SDK_ROOT/cmdline-tools/latest/bin/sdkmanager" "platform-tools" "emulator" "$IMG";;
boot)
    s=${1:-1560x720}; mkdir -p "$ANDROID_AVD_HOME"; ini=$ANDROID_AVD_HOME/port.avd/config.ini
    [ -d "$ANDROID_AVD_HOME/port.avd" ] || echo no | "$ANDROID_SDK_ROOT/cmdline-tools/latest/bin/avdmanager" create avd -n port -k "$IMG" -d pixel_7
    grep -v 'disk.dataPartition\|hw.ramSize\|hw.lcd\|hw.initialO\|hw.gpu' "$ini" > "$ini.new"
    printf 'disk.dataPartition.size=14G\nhw.ramSize=6144\nhw.lcd.width=%s\nhw.lcd.height=%s\nhw.lcd.density=320\nhw.gpu.enabled=yes\nhw.gpu.mode=swangle_indirect\n' "${s#*x}" "${s%x*}" >> "$ini.new"; mv "$ini.new" "$ini"
    LD_LIBRARY_PATH=$E/lib64:$E/lib64/qt/lib nohup "$E/emulator" -avd port -no-window -no-audio -no-boot-anim -no-snapshot -gpu swangle_indirect > "$A_HOST/emu.log" 2>&1 &
    for _ in $(seq 60); do sleep 3; [ "$($ADB shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && break; done
    $ADB shell getprop ro.product.cpu.abilist; $ADB root; sleep 2; $ADB shell settings put secure immersive_mode_confirmations confirmed;;
push) $ADB shell "mkdir -p /data/data/$2/files/game"; $ADB push -q "$1"/. "/data/data/$2/files/game/"; own "$2";;
env) p=$1; shift; f=$(mktemp); printf '%s\n' "$@" > "$f"; $ADB push -q "$f" "/data/data/$p/files/env.txt"; rm -f "$f"; own "$p";;
shot) $ADB exec-out screencap -p > "$1";;
*) sed -n 2,9p "$0"; exit 2;;
esac
