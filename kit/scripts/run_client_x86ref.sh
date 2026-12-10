#!/usr/bin/env bash
# x86 REFERENCE: the shipped alienarena under qemu-x86_64 (bookworm x86 root), Xlib/GLX from build/libaa_x86ref.so
# (src/x86ref, same aa_x11.c), desktop GL from x86 Mesa llvmpipe (offscreen EGL). Usage like run_client_host.sh.
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT=$(realpath -m "$1"); N=$2; EV=$3; shift 3
mkdir -p "$OUT"; rm -rf "$OUT/home" "$OUT/frames"; mkdir -p "$OUT/home/.local/share"
Q=${QEMU_X86_64:-qemu-x86_64-static}
XR=$(realpath "$ROOT/build/x86-root"); LIB=$ROOT/build/libaa_x86ref.so
cd "$ROOT/build/x86run"
QEMU_SET_ENV="LD_PRELOAD=$LIB" SDL_VIDEODRIVER=offscreen EGL_PLATFORM=surfaceless GALLIUM_DRIVER=llvmpipe LP_NUM_THREADS=0 \
HOME="$OUT/home" RECOMP_GL_DUMP_DIR="$OUT/frames" RECOMP_GL_DUMP_EVERY="$EV" RECOMP_GL_QUIT_AFTER="$N" \
timeout ${TIMEOUT:-3600} script -qfec "$Q -L $XR $ROOT/originals/extracted/usr/lib/games/alien-arena/alienarena +set gl_driver $LIB +set gl_mode -1 +set vid_width ${W:-640} +set vid_height ${H:-480} +set vid_fullscreen 0 $*" "$OUT/console.tty" < /dev/null > /dev/null
rc=$?; tr -d '\r' < "$OUT/console.tty" | sed 's/\x1b\[[0-9;]*m//g' > "$OUT/console.txt"
echo "rc=$rc frames=$(ls "$OUT/frames" 2>/dev/null | wc -l)"
exit $rc
