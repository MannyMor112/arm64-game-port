#!/usr/bin/env bash
# lock_bench.sh <secs> <name> [ENV=v ...] - load to the main menu with the given lock settings, then print loading times and lock counters
cd "$(dirname "$0")/.."; S=$1 N=$2; shift 2; O=build/lock_$N; rm -rf "$O"; mkdir -p "$O"
env OFFLINE=1 COL_FAKEX=1 "$@" bash scripts/run_shot.sh "$S" "$O" 999 > "$O.txt" 2>&1
echo "== $N $*"; command grep -h "InitLoad.*took\|InitLoad - \[[89]\]\|lock:\|vk: \|FATAL" "$O/unity.log" | cut -c1-140
