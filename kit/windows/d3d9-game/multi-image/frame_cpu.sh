#!/usr/bin/env bash
# frame_cpu.sh NAME [FRAMES] - the game started by play.sh NAME stands where you want to measure: CPU time per frame of the program itself (translated code and
# runtime) apart from the software GL, whose share a phone does not have. Compare two binaries with GAME=other/game play.sh ... at the same place.
cd "$(dirname "$0")/.."; n=$1; export N=${2:-60} W32_CTL=$PWD/build/ctl_$1; P=$(pgrep -x game | tail -1)
perf record -e cpu-clock -F 1000 -p $P -o build/perf_$n.data -- python3 scripts/ctl.py "f $N" > /dev/null 2>&1
perf script -i build/perf_$n.data -F comm,ip,sym,dso 2>/dev/null | python3 -c "
import sys,collections,os; c=collections.Counter()
for l in sys.stdin:
    if l.split()[:1]==['game']: c[l.rsplit('(',1)[-1].strip().rstrip(')').split('/')[-1]]+=1
for k,v in c.most_common(5): print('  %6.2f ms per frame in %s'%(v/int(os.environ['N']),k))"
