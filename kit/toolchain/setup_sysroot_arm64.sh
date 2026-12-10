#!/bin/bash
# Build tools/sysroot-arm64: Ubuntu noble arm64 runtime libs the lifted binary dlopens (SDL2, SDL2_mixer, SDL2_net,
# libpng16, libsamplerate) + their deps + glibc, for `qemu-aarch64-static -L tools/sysroot-arm64`.
# Isolated apt root (system apt config untouched); signatures checked with the host's Ubuntu archive keys.
set -euo pipefail
cd "$(dirname "$0")/.."; T=$PWD/tools; R=$T/apt-arm64; S=$T/sysroot-arm64
mkdir -p $R/etc/apt/sources.list.d $R/etc/apt/preferences.d $R/var/lib/apt/lists/partial $R/var/cache/apt/archives/partial $R/var/lib/dpkg
: > $R/var/lib/dpkg/status
printf 'deb [arch=arm64] http://ports.ubuntu.com/ubuntu-ports noble main universe\ndeb [arch=arm64] http://ports.ubuntu.com/ubuntu-ports noble-updates main universe\n' > $R/etc/apt/sources.list
O=(-o Dir=$R -o Dir::State::status=$R/var/lib/dpkg/status -o APT::Architecture=arm64 -o APT::Architectures=arm64
   -o Dir::Etc::trusted=/etc/apt/trusted.gpg -o Dir::Etc::trustedparts=/etc/apt/trusted.gpg.d)
apt-get "${O[@]}" update
apt-get "${O[@]}" install --download-only -y --no-install-recommends \
  libsdl2-2.0-0 libsdl2-mixer-2.0-0 libsdl2-net-2.0-0 libpng16-16t64 libsamplerate0 libc6
rm -rf "$S"; mkdir -p "$S"
for d in $R/var/cache/apt/archives/*.deb; do dpkg-deb -x "$d" "$S"; done
ln -sfn usr/lib "$S/lib"; ln -sfn usr/bin "$S/bin"; ln -sfn usr/sbin "$S/sbin"   # merged-/usr (interpreter /lib/ld-linux-aarch64.so.1)
test -e "$S/lib/ld-linux-aarch64.so.1" && echo "sysroot ready: $S ($(ls $R/var/cache/apt/archives/*.deb | wc -l) packages)"
