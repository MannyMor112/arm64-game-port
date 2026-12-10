#!/usr/bin/env bash
# Build the 4 host ARM64 shared libraries missing from OL9 (/usr/lib64 has the other 13):
#   libphysfs.so.1 (3.2.0), libsodium.so.23 (1.0.18-stable), libminiupnpc.so.17 (2.2.4), libopenal.so.1 (1.23.1)
# Caches tarballs in build/third_party/ (reusable for Phase 5 Android bionic builds) and installs into build/arm64-libs/.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

TP="$ROOT/build/third_party"
SRC="$TP/src"
OUT="$ROOT/build/arm64-libs"
mkdir -p "$TP" "$SRC" "$OUT/lib" "$OUT/include"

QX="/usr/local/bin/qemu-x86_64-static -L /opt/x86_64-sysroot"
CMAKE="$QX ${ANDROID_CMAKE:-$ANDROID_SDK_ROOT/cmake/3.22.1/bin/cmake}"

fetch() {
    local url=$1 file=$2
    [ -s "$TP/$file" ] || { echo "== fetching $file"; curl -fsSL "$url" -o "$TP/$file"; }
}

fetch https://github.com/icculus/physfs/archive/refs/tags/release-3.2.0.tar.gz physfs-3.2.0.tar.gz
fetch https://download.libsodium.org/libsodium/releases/old/libsodium-1.0.18-stable.tar.gz libsodium-1.0.18-stable.tar.gz
fetch https://github.com/miniupnp/miniupnp/archive/refs/tags/miniupnpc_2_2_4.tar.gz miniupnpc-2.2.4.tar.gz
fetch https://github.com/kcat/openal-soft/archive/refs/tags/1.23.1.tar.gz openal-soft-1.23.1.tar.gz

# 1. PhysicsFS 3.2.0 -> libphysfs.so.1
if [ ! -f "$OUT/lib/libphysfs.so.1" ] && [ ! -f "$OUT/lib64/libphysfs.so.1" ]; then
    echo "== building physfs 3.2.0"
    rm -rf "$SRC/physfs-release-3.2.0" "$SRC/physfs-build"
    tar -xzf "$TP/physfs-3.2.0.tar.gz" -C "$SRC"
    mkdir -p "$SRC/physfs-build"
    (cd "$SRC/physfs-build" && \
     $CMAKE -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$OUT" -DCMAKE_INSTALL_LIBDIR=lib \
         -DPHYSFS_BUILD_STATIC=OFF -DPHYSFS_BUILD_SHARED=ON -DPHYSFS_BUILD_TEST=OFF -DPHYSFS_BUILD_DOCS=OFF \
         "$SRC/physfs-release-3.2.0" && \
     make -j2 && make install)
fi

# 2. libsodium 1.0.18 -> libsodium.so.23
if [ ! -f "$OUT/lib/libsodium.so.23" ] && [ ! -f "$OUT/lib64/libsodium.so.23" ]; then
    echo "== building libsodium 1.0.18"
    rm -rf "$SRC/libsodium-stable"
    tar -xzf "$TP/libsodium-1.0.18-stable.tar.gz" -C "$SRC"
    (cd "$SRC/libsodium-stable" && \
     ./configure --prefix="$OUT" --disable-static --enable-shared && \
     make -j2 && make install)
fi

# 3. miniupnpc 2.2.4 -> libminiupnpc.so.17
if [ ! -f "$OUT/lib/libminiupnpc.so.17" ]; then
    echo "== building miniupnpc 2.2.4"
    rm -rf "$SRC/miniupnp-miniupnpc_2_2_4"
    tar -xzf "$TP/miniupnpc-2.2.4.tar.gz" -C "$SRC"
    (cd "$SRC/miniupnp-miniupnpc_2_2_4/miniupnpc" && \
     make -j2 build/libminiupnpc.so && \
     mkdir -p "$OUT/include/miniupnpc" "$OUT/lib" && \
     cp -f include/*.h "$OUT/include/miniupnpc/" && \
     install -m 755 build/libminiupnpc.so "$OUT/lib/libminiupnpc.so.17" && \
     ln -sf libminiupnpc.so.17 "$OUT/lib/libminiupnpc.so")
fi

# 4. openal-soft 1.23.1 -> libopenal.so.1
if [ ! -f "$OUT/lib/libopenal.so.1" ] && [ ! -f "$OUT/lib64/libopenal.so.1" ]; then
    echo "== building openal-soft 1.23.1"
    rm -rf "$SRC/openal-soft-1.23.1" "$SRC/openal-build"
    tar -xzf "$TP/openal-soft-1.23.1.tar.gz" -C "$SRC"
    mkdir -p "$SRC/openal-build"
    (cd "$SRC/openal-build" && \
     $CMAKE -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$OUT" -DCMAKE_INSTALL_LIBDIR=lib \
         -DALSOFT_UTILS=OFF -DALSOFT_EXAMPLES=OFF -DALSOFT_TESTS=OFF \
         -DALSOFT_BACKEND_SDL2=ON -DALSOFT_BACKEND_NULL=ON \
         -DALSOFT_BACKEND_ALSA=OFF -DALSOFT_BACKEND_PULSEAUDIO=OFF -DALSOFT_BACKEND_PIPEWIRE=OFF \
         "$SRC/openal-soft-1.23.1" && \
     make -j2 && make install)
fi

# 5. Handle lib64 symlink if cmake installed under lib64/
mkdir -p "$OUT/lib"
if [ -d "$OUT/lib64" ]; then
    for f in "$OUT/lib64"/lib*.so*; do
        [ -e "$f" ] && cp -an "$f" "$OUT/lib/"
    done
fi

echo "=== Built libraries in $OUT/lib ==="
ls -lh "$OUT/lib"/lib*.so*

echo "=== Verify every WZ imported symbol for physfs, openal, sodium, miniupnpc ==="
python3 - << 'PY'
import elftools.elf.elffile as ef, glob, subprocess
f = ef.ELFFile(open("originals/extracted/usr/games/warzone2100", "rb"))
ds = f.get_section_by_name(".dynsym")
undef = {s.name for s in ds.iter_symbols() if s.name and s["st_shndx"] == "SHN_UNDEF"}
want = sorted(s for s in undef if s.startswith(("PHYSFS_", "al", "alc", "crypto_", "sodium_", "randombytes_buf", "UPNP_", "upnp", "GetUPNPUrls", "freeUPNPDevlist", "miniwget", "parserootdesc")) and s not in ("alphasort", "aligned_alloc"))
exported = set()
for so in sorted(glob.glob("build/arm64-libs/lib/lib*.so.*")):
    out = subprocess.check_output(["nm", "-D", "--defined-only", so], text=True)
    for ln in out.splitlines():
        p = ln.split()
        if len(p) >= 3:
            exported.add(p[-1])
miss = [s for s in want if s not in exported]
print(f"Verified {len(want) - len(miss)}/{len(want)} imported symbols across the 4 built libraries; missing={miss}")
if miss:
    raise SystemExit(1)
PY
