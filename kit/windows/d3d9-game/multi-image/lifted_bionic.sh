#!/bin/bash
# lifted_bionic.sh [ids] - compile every lifted image for Android: build/and/lifted/<id>/c*.o. Incremental, two chunks at a time.
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"; . "$P/android/ndk_env.sh"; cd "$P"
TLS="-mllvm -aarch64-elf-ldtls-generation"
[ $# = 0 ] && set -- $(cut -d' ' -f1 scripts/images.txt)
for i in "$@"; do s=$(date +%s)
  [[ " ${SKIP-rnull} " == *" $i "* ]] && continue       # images that are a host debugging aid
  mkdir -p "$P/build/and/lifted/$i"
  bash scripts/lifted_cc.sh aarch64-linux-android$API "$P/build/and/lifted/$i" .o "--sysroot=$SR -fPIC $TLS" build/ir/$i/c*.ll > logs/and_$i.log 2>&1 && r=0 || r=$?
  echo "$i rc=$r $(( $(date +%s)-s ))s"; [ $r = 0 ] || tail -3 logs/and_$i.log; done; echo ALLDONE
