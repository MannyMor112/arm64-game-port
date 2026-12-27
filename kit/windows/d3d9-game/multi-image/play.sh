#!/usr/bin/env bash
# play.sh NAME SECONDS [ENV..] - run in the background with its own control folder build/ctl_NAME, wait until the menu shows
# (the intro is skipped with the space bar) or 60 s have passed. Drive it with: W32_CTL=build/ctl_NAME python3 scripts/ctl.py ...
cd "$(dirname "$0")/.."; n=$1 t=$2; shift 2; export W32_CTL=$PWD/build/ctl_$n; mkdir -p $W32_CTL
nohup bash scripts/try.sh $n $t "$@" > logs/$n.rc 2>&1 &
sleep 2
for i in $(seq 45); do sleep 1; python3 scripts/ctl.py 'tap 39' >/dev/null; grep -aq "${READY:?a text the game writes when its menu is up}" "${GAMELOG:-build/rundir/log.txt}" && [ $i -gt 8 ] && c=$((${c:-0}+1)); [ "${c:-0}" -ge 5 ] && break; done; echo "ready after ${i}s"
