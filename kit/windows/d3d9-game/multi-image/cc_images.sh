#!/usr/bin/env bash
# compile lifted images to host objects, two chunks at a time; incremental (lifted_cc.sh skips fresh objects)
cd "$(dirname "$0")/.."; [ $# = 0 ] && set -- exe crt cpp sys game script input font movie ent snds ai anim net e3d phys snd rnull divxm fpars divx bink ijl cg cgd9 rd3d
rc=0; for i in "$@"; do s=$(date +%s); bash scripts/lifted_cc.sh aarch64-linux-gnu build/ir/$i .ll.o -fPIC build/ir/$i/c*.ll > logs/cc_$i.log 2>&1; r=$?; [ $r = 0 ] || rc=1; echo "$i rc=$r $(( $(date +%s)-s ))s"; done; exit $rc
