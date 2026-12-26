#!/usr/bin/env bash
# chain.sh NAME LEVEL.. - APK library without a GPU, all levels one after another in ONE process (as a player goes through the game): memory after each
cd "$(dirname "$0")/.."; n=$1; shift; export CTL_PROC=linker64 W32_CTL=$PWD/build/bion/ctl; log=logs/$n.log
nohup bash android/run_bionic.sh ${T:-1700} FC_FXC=$PWD/build/bion/fxc.sh ${EXTRA:-} > $log 2>&1 & sleep 4
for i in $(seq 14); do sleep 1; python3 scripts/ctl.py 'tap 39' >/dev/null; done
for l in "$@"; do s=$(date +%s); b=$(stat -c %s build/rundir/log.txt)
  printf "Game:LoadLevel('%s')\n" $l > build/rundir/fctest.lua; timeout 20 python3 scripts/ctl.py 'tap 3f' >/dev/null
  for i in $(seq 100); do sleep 2; tail -c +$b build/rundir/log.txt | grep -aq "Saving first checkpoint" && break; pgrep -x linker64 >/dev/null || break; done
  timeout 60 python3 scripts/ctl.py 'f 120' 'tap 39' 'down 11' 'mdown 0' 'f 300' 'mup 0' 'up 11' 'tap 22' 'f 700' >/dev/null
  echo "$l $(pgrep -x linker64 >/dev/null && echo alive || echo DEAD) $(( $(date +%s)-s ))s $(grep -o 'MEM:.*' $log | tail -1) | $(grep -a 'FATAL\|signal\|heap: reg' $log | tail -1)"; done | tee logs/$n.txt
pkill -TERM -x linker64
