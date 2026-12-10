#!/usr/bin/env bash
# Stage the bionic arm64 libraries libalienarena.so needs into build/android/lib:
#  - reused from run 4 (projects/warzone2100/build/android/lib): SDL2 (JNI-complete), openal (OpenSL), vorbisfile,
#    vorbis, ogg, freetype, png16, c++_shared
#  - built here: libjpeg.so (libjpeg-turbo 2.1.5 = Debian bookworm's version, jpeg62 ABI) and libgl4es.so
set -euo pipefail
. "$(dirname "$0")/ndk_env.sh"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
WZA=$ROOT/../warzone2100/build/android
for l in libSDL2.so libopenal.so libvorbisfile.so libvorbis.so libogg.so libfreetype.so libpng16.so libc++_shared.so; do
    cp -f "$WZA/lib/$l" "$AOUT/lib/$l"; done
mkdir -p "$AOUT/include" && cp -rn "$WZA/include/." "$AOUT/include/" 2>/dev/null || true
if [ ! -f "$AOUT/lib/libjpeg.so" ]; then
    TP=$ROOT/build/third_party; mkdir -p "$TP"
    [ -f "$TP/libjpeg-turbo-2.1.5.tar.gz" ] || curl -sSL -o "$TP/libjpeg-turbo-2.1.5.tar.gz" \
        https://github.com/libjpeg-turbo/libjpeg-turbo/archive/refs/tags/2.1.5.tar.gz
    sha256sum "$TP/libjpeg-turbo-2.1.5.tar.gz"
    rm -rf "$AOUT/src/libjpeg-turbo-2.1.5" "$AOUT/bld/jpeg"; mkdir -p "$AOUT/src" "$AOUT/bld/jpeg"
    tar xzf "$TP/libjpeg-turbo-2.1.5.tar.gz" -C "$AOUT/src"
    QX="/usr/local/bin/qemu-x86_64-static -L /opt/x86_64-sysroot"
    CMAKE="$QX ${ANDROID_CMAKE:-$ANDROID_SDK_ROOT/cmake/3.22.1/bin/cmake}"
    (cd "$AOUT/bld/jpeg" && $CMAKE -DCMAKE_TOOLCHAIN_FILE="$WZA/toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
        -DENABLE_STATIC=OFF -DWITH_TURBOJPEG=OFF -DWITH_SIMD=OFF -DWITH_JPEG8=OFF -DCMAKE_INSTALL_PREFIX="$AOUT" \
        "$AOUT/src/libjpeg-turbo-2.1.5" > cmake.log 2>&1 && make -j2 jpeg > make.log 2>&1)
    cp -fL "$AOUT/bld/jpeg/libjpeg.so" "$AOUT/lib/libjpeg.so"
fi
readelf -d "$AOUT/lib/libjpeg.so" | grep -E 'SONAME|NEEDED'
[ -f build/gl4es-android/libgl4es.so ] || bash scripts/build_gl4es.sh android
cp -f build/gl4es-android/libgl4es.so "$AOUT/lib/libgl4es.so"
readelf -d "$AOUT/lib/libgl4es.so" | grep -E 'SONAME|NEEDED'
ls -la "$AOUT/lib"
