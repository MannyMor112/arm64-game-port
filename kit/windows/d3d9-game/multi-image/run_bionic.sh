#!/usr/bin/env bash
# run_bionic.sh SECONDS [ENV..] - the libraries of the APK under Android's own linker64 and bionic on this ARM64 machine. No GPU driver there, so nothing is drawn.
# The control folder is build/bion/ctl; memory is laid out as on the S23.
P="$(cd "$(dirname "$0")/.." && pwd)"; B=$P/build/bion; R=${BIONIC_ROOT:?folder with apex/com.android.runtime from an arm64 system image}; t=$1; shift
unzip -o -q -j $P/build/android/${APK:?file name} 'lib/arm64-v8a/*' -d $B/lib
exec env -i LD_LIBRARY_PATH="$B/lib:$R/apex/com.android.runtime/lib64/bionic:$R/system/lib64:$R/apex/com.android.i18n/lib64" HOME=$B TMPDIR=/tmp W32_VERBOSE=1 \
  W32_FAKE_MAPS=${FAKE:-10000-300000,2000000-48200000,48383000-4c38b000,6f8c0000-75dbc000} W32_WIDE=1560x720 W32_CTL=$B/ctl HB_GAMEDIR="$P/build/rundir" \
  SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy HB_WATCHDOG=$t "$@" "$R/apex/com.android.runtime/bin/linker64" "$B/host" --so "$B/lib/libgame.so" --threads 1
