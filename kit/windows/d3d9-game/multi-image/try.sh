#!/usr/bin/env bash
# try.sh NAME SECONDS [ENV=.. ...] - run the host build, log to logs/NAME.log, show the end. RUNDIR=name: another folder in build/, so that runs at the same time do not share saves
cd "$(dirname "$0")/.."; n=$1 t=$2; shift 2
env "$@" timeout $((t+10)) ${GAME:-build/run/${T:-aarch64-linux-gnu}/game} "$PWD/build/${RUNDIR:-rundir}" $t > logs/$n.log 2>&1; echo "rc=$? lines=$(wc -l < logs/$n.log)"
