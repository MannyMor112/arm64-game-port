#!/usr/bin/env python3
"""Compare every object's raw bytes original vs. built; list differing types.

usage: ORIG=<PC data dir> TARGET=<Android data dir> compare_objects.py   Only the classes you meant to change may show up."""
import sys,os,glob,mmap
from collections import Counter
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from audit_objects import scan
O=os.environ['ORIG']+'/'; B=os.environ['TARGET']+'/'
fs=[f[len(B):] for f in glob.glob(B+'*')+glob.glob(B+'Resources/*') if os.path.isfile(f) and not f.endswith(('.resS','.resource','.json','.info','.config'))]
for f in sorted(fs):
    a,b=scan(O+f),scan(B+f)
    fa,fb=open(O+f,'rb'),open(B+f,'rb'); A=mmap.mmap(fa.fileno(),0,access=1); C=mmap.mmap(fb.fileno(),0,access=1)
    da={o[0]:o for o in a['objs']}; d=Counter(); miss=0
    for p,o,s,t in b['objs']:
        q=da.pop(p,None)
        if q is None: miss+=1; continue
        if A[a['doff']+q[1]:a['doff']+q[1]+q[2]]!=C[b['doff']+o:b['doff']+o+s]: d[t]+=1
    al=Counter(o%8 for _,o,_,_ in b['objs'])
    if d or miss or da or b['tt']!=a['tt'] or set(al)!={0}: print(f,'diff-by-class',dict(d),'new',miss,'lost',len(da),'align',dict(al))
print('files',len(fs))
