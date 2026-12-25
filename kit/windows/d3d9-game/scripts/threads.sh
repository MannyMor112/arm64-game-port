#!/usr/bin/env bash
# threads.sh NAME - CPU ms per frame of each busy thread of a par.sh run left alive with KEEP=1, over 10 s, and the off-CPU stacks of the game thread
P=$(pgrep -x t_$1); L=$(dirname "$0")/../build/par/$1/log
python3 - $P <<'P'
import os,sys,time
p=sys.argv[1]
def s():
    r={}
    for t in os.listdir(f'/proc/{p}/task'):
        c=open(f'/proc/{p}/task/{t}/comm').read().strip(); r[t]=(c,int(open(f'/proc/{p}/task/{t}/schedstat').read().split()[0])/1e6, int(open(f'/proc/{p}/task/{t}/schedstat').read().split()[1])/1e6)
    return r
a=s(); time.sleep(10); b=s()
for t in b:
    if t in a and b[t][1]-a[t][1]>50: print(f'{t} {b[t][0]:12} {(b[t][1]-a[t][1])/100:.1f}% cpu, {(b[t][2]-a[t][2])/100:.1f}% waiting for a core')
P
for i in 1 2 3 4 5 6; do gdb -p $P -batch -ex "bt 9" 2>/dev/null | grep '^#' | grep -o 'in [a-zA-Z_0-9]* \|^#[0-9]* *[a-z_A-Z0-9]* (' | tr '\n' ' '; echo; done
