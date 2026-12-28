#!/usr/bin/env bash
# compile lifted images to host objects; incremental (lifted_cc.sh skips fresh objects). JOBS: chunks at a time (about 1 GB each).
# T=x86_64-linux-gnu builds for debugging on an x86-64 computer, into build/ir/ID/T.
cd "$(dirname "$0")/.."; [ $# = 0 ] && set -- $(cut -d' ' -f1 scripts/images.txt)
export T=${T:-aarch64-linux-gnu}; rc=0; for i in "$@"; do s=$(date +%s); bash scripts/lifted_cc.sh $T build/ir/$i/$T .ll.o -fPIC build/ir/$i/c*.ll > logs/cc_$i.$T.log 2>&1; r=$?; [ $r = 0 ] || rc=1; echo "$i rc=$r $(( $(date +%s)-s ))s"; done; exit $rc
