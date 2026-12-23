#!/usr/bin/env bash
# Build the Android arm64 native libraries with 16 KB-aligned ELF LOAD segments (Play requirement for
# Android 15+ 16 KB page-size devices), into projects/alien-arena/build/android/play16k/lib.
#
# Sources (versions match the build-4 libraries):
#   SDL2 2.30.9, OpenAL Soft 1.23.1 (OpenSL backend), gl4es 1.1.6 + local patches,
#   FreeType 2.13.3, libpng 1.6.43, libjpeg-turbo 2.1.5, libogg 1.3.5, libvorbis 1.3.7,
#   LLVM libc++_shared.so from NDK r27c.
# All are built with -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON (CMake) or
# -Wl,-z,max-page-size=16384 (NDK clang/lld via android/ndk_env.sh).
#
# Usage: bash android/play/scripts/build_16k_libs.sh
# Re-runnable; existing installed libraries in build/android/play16k/lib are reused.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"   # projects/alien-arena
cd "$ROOT"
NDK="${ANDROID_NDK_HOME:?path to NDK r27c}"
OUT="$ROOT/build/android/play16k"
SRC="$ROOT/build/android/play-deps/src"
BLD="$ROOT/build/android/play-deps/build"
JOBS="${BUILD_JOBS:-2}"
mkdir -p "$OUT" "$OUT/lib" "$OUT/include" "$SRC" "$BLD"

fetch() { # filename url sha256
    local f="$SRC/$1" url="$2" sha="$3"
    [ -s "$f" ] || curl -fsSL "$url" -o "$f"
    echo "$sha  $f" | sha256sum -c - >/dev/null || { echo "sha256 mismatch: $f" >&2; exit 1; }
    local d="${4:-}"
    if [ -n "$d" ] && [ ! -d "$SRC/$d" ]; then tar xzf "$f" -C "$SRC"; fi
}
fetch freetype-VER-2-13-3.tar.gz https://github.com/freetype/freetype/archive/refs/tags/VER-2-13-3.tar.gz \
    bc5c898e4756d373e0d991bab053036c5eb2aa7c0d5c67e8662ddc6da40c4103 freetype-VER-2-13-3
fetch libogg-1.3.5.tar.gz https://github.com/xiph/ogg/archive/refs/tags/v1.3.5.tar.gz \
    f6f1b04cfa4e98b70ffe775d5e302d9c6b98541f05159af6de2d6617817ed7d6 ogg-1.3.5
fetch libpng-1.6.43.tar.gz https://github.com/pnggroup/libpng/archive/refs/tags/v1.6.43.tar.gz \
    fecc95b46cf05e8e3fc8a414750e0ba5aad00d89e9fdf175e94ff041caf1a03a libpng-1.6.43
fetch libvorbis-1.3.7.tar.gz https://github.com/xiph/vorbis/archive/refs/tags/v1.3.7.tar.gz \
    270c76933d0934e42c5ee0a54a36280e2d87af1de3cc3e584806357e237afd13 vorbis-1.3.7
fetch openal-soft-1.23.1.tar.gz https://github.com/kcat/openal-soft/archive/refs/tags/1.23.1.tar.gz \
    dfddf3a1f61059853c625b7bb03de8433b455f2f79f89548cbcbd5edca3d4a4a openal-soft-1.23.1
fetch sdl2-2.30.9.tar.gz https://github.com/libsdl-org/SDL/archive/refs/tags/release-2.30.9.tar.gz \
    682a055004081e37d81a7d4ce546c3ee3ef2e0e6a675ed2651e430ccd14eb407 SDL-release-2.30.9
fetch libjpeg-turbo-2.1.5.tar.gz https://github.com/libjpeg-turbo/libjpeg-turbo/archive/refs/tags/2.1.5.tar.gz \
    254f3642b04e309fee775123133c6464181addc150499561020312ec61c1bf7c libjpeg-turbo-2.1.5
# gl4es is unpacked under build/third_party for scripts/build_gl4es.sh
if [ ! -d build/third_party/gl4es-1.1.6/src ]; then
    fetch gl4es-1.1.6.tar.gz https://github.com/ptitSeb/gl4es/archive/refs/tags/v1.1.6.tar.gz \
        dca1d897e492a0cb163a3390f273fbd4cc7ab2367d236d93dc2b321ce108ed5c gl4es-1.1.6
    mkdir -p build/third_party
    tar xzf "$SRC/gl4es-1.1.6.tar.gz" -C build/third_party
fi

COMMON=(-DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a
        -DANDROID_PLATFORM=android-29 -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$OUT" -DCMAKE_INSTALL_LIBDIR="$OUT/lib")
build() {
    local n=$1 outlib=$2; shift 2
    if [ -f "$OUT/lib/$outlib" ]; then echo "== $n (cached $outlib)"; return; fi
    echo "== $n"
    cmake -S "$1" -B "$BLD/$n" "${COMMON[@]}" "${@:2}" > "$BLD/$n.cmake.log" 2>&1 || { tail -80 "$BLD/$n.cmake.log"; exit 1; }
    cmake --build "$BLD/$n" -j"$JOBS" > "$BLD/$n.build.log" 2>&1 || { tail -100 "$BLD/$n.build.log"; exit 1; }
    cmake --install "$BLD/$n" > "$BLD/$n.install.log" 2>&1 || { tail -40 "$BLD/$n.install.log"; exit 1; }
}
build png libpng16.so "$SRC/libpng-1.6.43" -DPNG_SHARED=ON -DPNG_STATIC=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF -DPNG_FRAMEWORK=OFF
build ogg libogg.so "$SRC/ogg-1.3.5" -DBUILD_SHARED_LIBS=ON
build freetype libfreetype.so "$SRC/freetype-VER-2-13-3" -DBUILD_SHARED_LIBS=ON -DFT_DISABLE_HARFBUZZ=TRUE -DFT_DISABLE_BROTLI=TRUE -DFT_DISABLE_BZIP2=TRUE -DFT_DISABLE_PNG=TRUE -DCMAKE_PREFIX_PATH="$OUT"
build vorbis libvorbis.so "$SRC/vorbis-1.3.7" -DBUILD_SHARED_LIBS=ON -DINSTALL_CMAKE_PACKAGE_MODULE=OFF -DOGG_INCLUDE_DIR="$OUT/include" -DOGG_LIBRARY="$OUT/lib/libogg.so"
build openal libopenal.so "$SRC/openal-soft-1.23.1" -DALSOFT_UTILS=OFF -DALSOFT_NO_CONFIG_UTIL=ON -DALSOFT_EXAMPLES=OFF -DALSOFT_INSTALL_CONFIG=OFF -DALSOFT_INSTALL_HRTF_DATA=OFF -DALSOFT_INSTALL_AMBDEC_PRESETS=OFF -DALSOFT_BACKEND_PIPEWIRE=OFF -DALSOFT_BACKEND_PULSEAUDIO=OFF -DALSOFT_BACKEND_ALSA=OFF -DALSOFT_BACKEND_OSS=OFF -DALSOFT_BACKEND_SDL2=OFF -DALSOFT_BACKEND_OPENSL=ON -DALSOFT_UPDATE_BUILD_VERSION=OFF
build sdl2 libSDL2.so "$SRC/SDL-release-2.30.9" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF -DSDL_TESTS=OFF -DSDL_HIDAPI=OFF
build jpeg libjpeg.so "$SRC/libjpeg-turbo-2.1.5" -DENABLE_STATIC=OFF -DWITH_TURBOJPEG=OFF -DWITH_SIMD=OFF -DWITH_JPEG8=OFF -DWITH_12BIT=OFF

# libc++_shared.so: NDK r27c prebuilt is already 0x4000-aligned
cp -f "$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" "$OUT/lib/libc++_shared.so"

# gl4es 1.1.6 + local patches (scripts/build_gl4es.sh android uses ndk_env.sh ALD with max-page-size=16384)
if [ ! -f "$ROOT/build/gl4es-android/libgl4es.so" ] || [ -n "$(find build/third_party/gl4es-1.1.6/src -newer build/gl4es-android/libgl4es.so -name '*.c' | head -1)" ]; then
    echo "== gl4es"
    bash scripts/build_gl4es.sh android
fi
cp -f "$ROOT/build/gl4es-android/libgl4es.so" "$OUT/lib/libgl4es.so"

echo "== libalienarena.so (link with 16 KB max page size)"
AA_ANDROID_OUT="$OUT" bash android/build_android.sh

echo "== alignment gate"
python3 - "$OUT/lib" <<'PY'
import os, sys
from elftools.elf.elffile import ELFFile
bad = False
for f in sorted(os.listdir(sys.argv[1])):
    if not f.endswith('.so'): continue
    p = os.path.join(sys.argv[1], f)
    with open(p, 'rb') as fp:
        e = ELFFile(fp)
        aligns = sorted({seg['p_align'] for seg in e.iter_segments() if seg['p_type'] == 'PT_LOAD'})
        machine = e['e_machine']
    ok = aligns == [0x4000] and machine == 'EM_AARCH64'
    print(f"  {f:24s} LOAD align={','.join(hex(a) for a in aligns)} {machine} {'OK' if ok else 'FAIL'}")
    bad |= not ok
sys.exit(1 if bad else 0)
PY
