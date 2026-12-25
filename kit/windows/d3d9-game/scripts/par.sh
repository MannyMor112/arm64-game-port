#!/usr/bin/env bash
# par.sh NAME WxH [wide] - boot into stage 0-1 with two players in an own copy of the control and save folders, so several builds or shapes can
# run at the same time. Walks and fights for about 25 s, then prints the PERF lines. Env BIN, plus any W32_* switch. SOLO timing needs one at a time.
cd "$(dirname "$0")/.."; N=t_$1; D=build/par/$1; mkdir -p "$D/game"
for f in game/*; do b=$(basename "$f"); case $b in TMNT2.ini|tmntsave.dat) ;; *) ln -f "$(readlink -f "$f")" "$D/game/$b";; esac; done
cp build/ctl/save-unlocked.dat "$D/game/tmntsave.dat"; cp "${BIN:-build/run/game}" "$D/$N"
printf "[SCREEN]\r\nWIDTH=${2%x*}\r\nHEIGHT=${2#*x}\r\nDEPTH=32\r\n" > "$D/game/TMNT2.ini"; [ "${3:-}" = wide ] && export W32_WIDE=$2
pkill -x "$N"; rm -f "$D"/cmd* ; export W32_CTL=$D CTL_PROC=$N
W32_PADS=4 W32_WAV=$D/a.wav setsid "$D/$N" "$D/game" 3000 > "$D/log" 2>&1 &
sleep 1; pgrep -x "$N" >/dev/null || { tail -3 "$D/log"; exit 1; }; s='ptap 0 200'; a='ptap 0 1'; b='ptap 1 1'; g='f 22'
python3 scripts/ctl.py 'f 400' "$s" 'f 60' "$s" 'f 60' "$s" 'f 60' "$s" 'f 200' "$s" 'f 90' "$s" 'f 90' "$s" 'f 70'
python3 scripts/ctl.py 'f 60' 'ptap 0 200' 'f 90' 'ptap 0 20000' 'f 10' "$a" 'f 90' "$a" "$g" 'ptap 1 200' 'f 40' "$b" "$g" "$a" "$g" "$b" "$g" "$b" "$g" "$a" 'f 120' "$a" 'f 110'
python3 scripts/ctl.py "$a" 'f 150' "$a" 'f 150' "$a" 'f 100' 'shot s1'
echo "STAGE $(date +%s)" >> "$D/log"
for i in 1 2; do python3 scripts/ctl.py 'pad 0 0 100 -20' 'pad 1 0 100 -20' 'f 200' 'ptap 0 1 100 -20' 'ptap 1 1 100 -20' 'f 60' 'ptap 0 2 -60 20' 'f 60'; done
python3 scripts/ctl.py 'pad 0 0 0 0' 'pad 1 0 0 0' 'shot s2'
[ "${KEEP:-0}" = 1 ] || pkill -x "$N"
echo "== $1 $2 ${3:-}"; sed -n '/^STAGE/,$p' "$D/log" | grep -a 'PERF\|GLES: GL err\|fail=[1-9]\|SIG'
