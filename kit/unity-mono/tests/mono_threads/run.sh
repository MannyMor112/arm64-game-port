#!/usr/bin/env bash
# Native ARM64 Mono alone (no lifted code): 6 threads start, allocate, exit. $1 = library under test, MANAGED = the game's Managed folder. PASS prints OK.
set -eu; cd "$(dirname "$0")/../.."; R=$PWD/build/arm-root; mkdir -p build/tests; gcc -o build/tests/mono_threads tests/mono_threads/threads.c -ldl
timeout 60 $R/lib/ld-linux-aarch64.so.1 --library-path $R/usr/lib/aarch64-linux-gnu build/tests/mono_threads "${1:-$PWD/build/mono-arm64/lib/libmonobdwgc-2.0.so}" "${MANAGED:?directory of the shipped Managed/*.dll}" 2>&1 | tail -1 | command grep -x OK
