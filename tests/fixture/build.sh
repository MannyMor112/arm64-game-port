#!/usr/bin/env bash
# Rebuild the committed fixture after a change to mini.c or the lifter: mini.elf (x86-64) and mini.dec.ll (decoder output).
# Needs clang, ld.lld and MINI_LIFTER (kit/toolchain). These files come from mini.c only, never from a game.
set -euo pipefail
cd "$(dirname "$0")"
${CC:-clang} --target=x86_64-linux-gnu -O2 -fPIC -fno-vectorize -fno-slp-vectorize -mno-sse -mno-mmx -mno-80387 -ffreestanding \
    -fno-stack-protector -fasynchronous-unwind-tables -fvisibility=hidden -c mini.c -o mini.tmp.o
${LD:-ld.lld} -shared --eh-frame-hdr -z separate-code --hash-style=sysv --build-id=none -s mini.tmp.o -o mini.elf
rm mini.tmp.o
python3 ../run_e2e.py --record
