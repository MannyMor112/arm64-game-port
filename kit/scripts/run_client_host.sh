#!/usr/bin/env bash
# Run the lifted client on the ARM64 Linux host, offscreen on Mesa llvmpipe (GLES2 via gl4es), dumping frames.
# Usage: run_client_host.sh OUTDIR FRAMES EVERY [game args...]   (data via build/armrun/{data1,arena} symlinks)
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT=$(realpath -m "$1"); N=$2; EV=$3; shift 3
mkdir -p "$OUT"; rm -rf "$OUT/home" "$OUT/frames"; mkdir -p "$OUT/home/.local/share"
cd "$ROOT/build/armrun"
SDL_VIDEODRIVER=offscreen EGL_PLATFORM=surfaceless GALLIUM_DRIVER=llvmpipe HOME="$OUT/home" \
RECOMP_GL_DUMP_DIR="$OUT/frames" RECOMP_GL_DUMP_EVERY="$EV" RECOMP_GL_QUIT_AFTER="$N" \
timeout ${TIMEOUT:-900} script -qfec "$ROOT/build/run/alienarena-arm64 +set gl_mode -1 +set vid_width ${W:-640} +set vid_height ${H:-480} +set vid_fullscreen 0 $*" "$OUT/console.tty" < /dev/null > /dev/null
rc=$?; tr -d '\r' < "$OUT/console.tty" | sed 's/\x1b\[[0-9;]*m//g' > "$OUT/console.txt"
echo "rc=$rc shader_errors=$(grep -c 'Compile Error\|Linking Error\|compile failed\|link failed' "$OUT/console.txt") frames=$(ls "$OUT/frames" 2>/dev/null | wc -l)"
exit $rc
