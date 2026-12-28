#!/usr/bin/env bash
# lift every image in images.txt (or the ids given), JOBS at a time; skips finished ones unless FORCE=1
set -uo pipefail
cd "$(dirname "$0")/.."; mkdir -p build/ir logs
one() { id=$1 f=$2 b=$3; o=build/ir/$id; [ "${FORCE:-0}" = 0 ] && [ -e $o/.ok ] && exit 0
  rm -f $o/.ok $o/c*.ll; mkdir -p $o; k=$(stat -c %s ${GAMEDIR:-game/bin32}/$f); n=$((k/400000+1)); a=; [ "$b" = - ] || a="--load-base $b"
  e=$(sed 's/#.*//' scripts/guest_patches.txt | awk -v i=$id '$1=="costack"{n=split($3,p,"+"); if((n==2&&p[1]==i)||(n==1&&i=="exe")) printf "%s%s", c, $3; c=","}'); [ -z "$e" ] || a="$a --entry $e"
  s=$(date +%s); python3 scripts/lift_pe.py ${GAMEDIR:-game/bin32}/$f --outdir $o --chunks $n --prefix ${id}_ $a > logs/lift_$id.log 2>&1 && touch $o/.ok; for x in $o/*/c*.ll.o; do [ -e $o/$(basename $x .o) ] || rm -f $x; done     # objects of chunks that no longer exist
  echo "$id rc=$? $(( $(date +%s)-s ))s funcs=$(wc -l < $o/funclist.txt 2>/dev/null)"; }
export -f one
while read -r id f b; do [ $# = 0 ] || [[ " $* " == *" $id "* ]] || continue; printf '%s\0%s\0%s\0' $id $f $b; done < scripts/images.txt |
 xargs -0 -r -n 3 -P "${JOBS:-2}" bash -c 'one "$@"' _
python3 scripts/guest_patch.py scripts/guest_patches.txt $(ls build/ir/*/c*.ll)
