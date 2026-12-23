#!/usr/bin/env python3
"""After shrinking textures: every sprite must cover the same part of its texture as on PC (U9).

usage: ORIG=<PC data dir> TARGET=<Android data dir> check_sprites.py"""
import UnityPy,collections,os,sys
O=os.environ['ORIG']+'/'; N=os.environ['TARGET']+'/'
A={o.path_id:o for o in UnityPy.load(O+'resources.assets').objects if o.type.name in('Sprite','Texture2D')}; B={o.path_id:o for o in UnityPy.load(N+'resources.assets').objects if o.type.name in('Sprite','Texture2D')}
c=collections.Counter(); D={}
def dim(S,p,k):
    if (p,k) not in D: t=S[p].read_typetree(); D[p,k]=(t['m_Width'],t['m_Height'])
    return D[p,k]
for p,o in A.items():
    if o.type.name!='Sprite': continue
    a,b=o.read_typetree(),B[p].read_typetree(); q=a['m_RD']['texture']['m_PathID']; w,h=dim(A,q,0); W,H=dim(B,q,1); r,R=a['m_RD']['textureRect'],b['m_RD']['textureRect']
    d=max(abs(r['x']/w-R['x']/W),abs(r['width']/w-R['width']/W),abs(r['y']/h-R['y']/H),abs(r['height']/h-R['height']/H)); c['uvok' if d<1e-4 else 'BAD']+=1
    c['inside' if R['x']+R['width']<=W+.01 and R['y']+R['height']<=H+.01 else 'OUT']+=1
    ua,ub=a['m_RD']['uvTransform'],b['m_RD']['uvTransform']; c['uvt ok' if abs(ua['x']/w-ub['x']/W)<1e-4*ua['x']/w+1e-9 and abs(ua['w']/h-ub['w']/H)<1e-4 else 'UVT BAD']+=1
    # world size
    e=abs(a['m_Rect']['width']/a['m_PixelsToUnits']/(b['m_Rect']['width']/b['m_PixelsToUnits'])-1); f=abs(a['m_Rect']['height']/a['m_PixelsToUnits']/(b['m_Rect']['height']/b['m_PixelsToUnits'])-1); c['h err>3%' if f>.03 else 'size ok']+=1; assert e<1e-4
print(c); sys.exit(any(k in c for k in ('BAD','OUT','UVT BAD')))
