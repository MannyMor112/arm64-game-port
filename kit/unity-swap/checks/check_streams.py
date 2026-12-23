#!/usr/bin/env python3
"""Every external data reference of every object in every file must be readable, and mesh/audio/video bytes must
equal the PC data (U12). Exit 1 on any BROKEN line.

usage: ORIG=<PC data dir> TARGET=<Android data dir> check_streams.py"""
import UnityPy,os,sys,glob,collections,multiprocessing as mp
O=os.environ['ORIG']+'/'; D=os.environ['TARGET']+'/'
TEX={'Texture2D','Cubemap','Texture2DArray','Texture3D','CubemapArray'}
def refs(t):
    for k in('m_StreamData','m_Resource'):
        q=t.get(k)
        if isinstance(q,dict):
            p=q.get('path',q.get('m_Source','')); yield p,q.get('offset',q.get('m_Offset',0)),q.get('size',q.get('m_Size',0))
    q=t.get('m_ExternalResources')
    if isinstance(q,dict): yield q.get('m_Source',''),q.get('m_Offset',0),q.get('m_Size',0)
def one(a):
    f,part,n=a; c=collections.Counter(); ex=[]; fh={}
    def rd(b,p,o,k):
        if b+p not in fh: fh[b+p]=open(b+p,'rb') if os.path.exists(b+p) else None
        h=fh[b+p]
        if not h: return None
        h.seek(o); return h.read(k)
    env=UnityPy.load(D+f)
    for o in env.objects:
        T=o.type.name
        if T not in TEX|{'Mesh','AudioClip','VideoClip'} or o.path_id%n!=part: continue
        t=o.read_typetree()
        for p,off,k in refs(t):
            if not p or not k: continue
            p=p.split('/')[-1]; size=os.path.getsize(D+p) if os.path.exists(D+p) else -1
            ok=off+k<=size
            if ok and T not in TEX: ok=rd(D,p,off,k)==SRC(f,o.path_id,T,rd)
            c[(T,p,'ok' if ok else 'BROKEN')]+=1
            if not ok and len(ex)<3: ex.append((f,o.path_id,t.get('m_Name'),p,off,k,size))
    return c,ex
_s={}
def SRC(f,pid,T,rd):
    if f not in _s: _s[f]={o.path_id:o for o in UnityPy.load(O+f).objects}
    p,off,k=next(refs(_s[f][pid].read_typetree())); return rd(O,p.split('/')[-1],off,k)
if __name__=='__main__':
    fs=[os.path.relpath(p,D) for p in glob.glob(D+'*')+glob.glob(D+'Resources/*') if os.path.isfile(p) and (p.endswith('.assets') or os.path.basename(p).startswith('level') and '.' not in os.path.basename(p) or p.endswith('unity_builtin_extra'))]
    jobs=[(f,i,8) for f in fs if f=='resources.assets' for i in range(8)]+[(f,0,1) for f in fs if f!='resources.assets']
    C=collections.Counter(); X=[]
    with mp.Pool(4) as p:
        for c,ex in p.imap_unordered(one,jobs): C+=c; X+=ex
    for k,v in sorted(C.items()): print(v,*k)
    print(X[:20]); sys.exit(any('BROKEN' in k for k in C))
