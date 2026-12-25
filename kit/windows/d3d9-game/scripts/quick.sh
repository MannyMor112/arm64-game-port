#!/usr/bin/env bash
# compile the named runtime sources and relink, without touching the lifted objects
set -e; cd "$(dirname "$0")/.."
for s in "$@"; do echo "$s"; done | xargs -P 2 -I{} sh -c 'clang --target=aarch64-linux-gnu -g1 -O1 -fPIC -fno-strict-aliasing -w -Isrc -Isrc/gen -c {} -o build/obj/$(basename {}).o'
clang -o build/run/game build/obj/*.o build/ir/exe/c*.ll.o -lm -lpthread -lEGL -lGLESv2 -fuse-ld=/usr/bin/ld.bfd -Wl,-Ttext-segment=0x6000000000
