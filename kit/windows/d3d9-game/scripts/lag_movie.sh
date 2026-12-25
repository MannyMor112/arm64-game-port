#!/usr/bin/env bash
# lag_movie.sh BINARY OUTDIR - opening movie while the process only runs 40 ms out of every 240 ms
cd "$(dirname "$0")/.."; b=$1; d=$2; mkdir -p "$d"; n=$(basename "$b")
printf "[SCREEN]\r\nWIDTH=640\r\nHEIGHT=480\r\nDEPTH=32\r\n" > game/TMNT2.ini
W32_PADS=4 W32_CTL="$d" "$b" game 100 > "$d/log" 2>&1 &
p=$!; sleep 1; export W32_CTL="$d" CTL_PROC="$n"; s='ptap 0 200'
python3 scripts/ctl.py 'f 330' "$s" 'f 60' "$s" 'f 60' "$s" 'f 60' "$s" 'f 230'
( while kill -STOP $p 2>/dev/null; do sleep .2; kill -CONT $p; sleep .04; done ) &
python3 scripts/ctl.py 'f 12' 'shot m1' 'f 12' 'shot m2' 'f 12' 'shot m3' 'f 12' 'shot m4'
kill -CONT $p; kill -9 $p
