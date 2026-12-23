#!/usr/bin/env python3
"""Draw one level offscreen from the converted data (meshes, skinning, base textures; no game shaders).

usage: TARGET=<Android data dir> [DEV=1] render_stage.py LEVEL_NUMBER OUT.png [camx camy camz fov pitch]
DEV is the EGL device index (1 was llvmpipe here). Assumes meshes and materials live in resources.assets."""
import sys,os,ctypes,numpy as np,UnityPy,moderngl
from UnityPy.helpers.MeshHelper import MeshHandler
from PIL import Image
DATA=os.environ['TARGET']
sys.argv,av=[sys.argv[0],DATA,sys.argv[1]],sys.argv
from unity_scene import env,T,G,g2t,act,world
sys.argv=av
RES=UnityPy.load(DATA+'/resources.assets'); R={o.path_id:o for o in RES.objects}
ctx=moderngl.create_standalone_context(backend='egl',device_index=int(os.environ.get('DEV','1'))); W,H=1280,720
fbo=ctx.framebuffer([ctx.texture((W,H),4)],ctx.depth_renderbuffer((W,H))); fbo.use(); ctx.clear(.3,.1,.4,1); ctx.enable(moderngl.DEPTH_TEST|moderngl.CULL_FACE); ctx.front_face=os.environ.get('FF','cw')
P=ctx.program(vertex_shader='''#version 330
in vec3 p;in vec3 n;in vec2 u;out vec3 N;out vec2 U;uniform mat4 vp;void main(){gl_Position=vp*vec4(p,1);N=n;U=u;}''',fragment_shader='''#version 330
in vec3 N;in vec2 U;out vec4 o;uniform sampler2D t;void main(){vec4 c=texture(t,U);if(c.a<.3)discard;o=vec4(c.rgb*(.45+.55*abs(dot(normalize(N+1e-5),normalize(vec3(.4,.8,-.5))))),1);}''')
a=list(map(float,av[3:8])) or [0,6,-17,34,5]
x,y,z,fov,pitch=a; f=1/np.tan(np.radians(fov)/2); n_,f_=.3,1000; c,s=np.cos(np.radians(pitch)),np.sin(np.radians(pitch))
view=np.array([[1,0,0,0],[0,c,s,0],[0,-s,c,0],[0,0,0,1.]])@np.array([[1,0,0,-x],[0,1,0,-y],[0,0,1,-z],[0,0,0,1.]])
proj=np.array([[f*H/W,0,0,0],[0,f,0,0],[0,0,(f_+n_)/(f_-n_),-2*f_*n_/(f_-n_)],[0,0,1,0]]); P['vp'].write((proj@view).T.astype('f4').tobytes())
RF=1+[e.path for e in list(env.files.values())[0].externals].index('resources.assets'); cache={}; tex={}
def texture(mat):
    if mat in tex: return tex[mat]
    img=None
    try:
        t=R[mat].read_typetree()
        for k,v in t['m_SavedProperties']['m_TexEnvs']:
            if k in('_MainTex','_BaseMap') and v['m_Texture']['m_PathID'] in R: img=R[v['m_Texture']['m_PathID']].read().image.convert('RGBA')
        col=dict((k,v) for k,v in t['m_SavedProperties']['m_Colors']).get('_Color')
        if img is None: img=Image.new('RGBA',(2,2),tuple(int(255*min(1,max(0,col[k]))) for k in 'rgba') if col else (255,0,255,255))
    except Exception as e: img=Image.new('RGBA',(2,2),(255,0,255,255))
    t=ctx.texture(img.size,4,img.transpose(Image.FLIP_TOP_BOTTOM).tobytes()); tex[mat]=t; return t
SZ=[4,2,1,1,2,2,1,1,2,2,4,4]; DT=['f4','f2','u1','i1','u2','i2','u1','i1','u2','i2','u4','i4']; NORM={2:255,3:127,4:65535,5:32767}
def mesh(pid):
    if pid in cache: return cache[pid]
    k=R[pid].read_typetree(); vd=k['m_VertexData']; n=vd['m_VertexCount']; ch=vd['m_Channels']; st={}
    for c in ch:
        d=c['dimension']&15
        if d: st[c['stream']]=max(st.get(c['stream'],0),c['offset']+d*SZ[c['format']])
    sd=k['m_StreamData']; data=bytes(vd['m_DataSize'])
    if sd['size']: 
        with open(DATA+'/'+sd['path'].split('/')[-1],'rb') as f: f.seek(sd['offset']); data=f.read(sd['size'])
    off={}; o=0
    for q in sorted(st): off[q]=o; o=(o+n*(st[q]+3&~3)+15)&~15
    A={}
    for i,c in enumerate(ch):
        d=c['dimension']&15
        if not d or not n: continue
        stv=st[c['stream']]+3&~3; w=d*SZ[c['format']]
        raw=np.frombuffer(data,'u1',n*stv,off[c['stream']]).reshape(n,stv)[:,c['offset']:c['offset']+w].tobytes()
        x=np.frombuffer(raw,DT[c['format']]).reshape(n,d); A[i]=x/NORM[c['format']] if c['format'] in NORM else x
    cache[pid]=(k,A,np.frombuffer(bytes(k['m_IndexBuffer']),'u4' if k['m_IndexFormat'] else 'u2')); return cache[pid]
mode=os.environ.get('SKIN','good')
mf={}
for o in env.objects:
    if o.type.name=='MeshFilter': t=o.read_typetree(); mf[t['m_GameObject']['m_PathID']]=t['m_Mesh']
for o in env.objects:
    if o.type.name not in('MeshRenderer','SkinnedMeshRenderer'): continue
    t=o.read_typetree(); g=t['m_GameObject']['m_PathID']
    if not(act(g) and t['m_Enabled']): continue
    sk=o.type.name[0]=='S'; m=t['m_Mesh'] if sk else mf.get(g)
    if not m or m['m_FileID']!=RF or m['m_PathID'] not in R: continue
    k,A,ib=mesh(m['m_PathID'])
    if 0 not in A: print('NO VERTS',G[g]['m_Name'],k['m_Name'],k['m_MeshCompression']); continue
    v=A[0][:,:3].astype('f8'); nn=A[1][:,:3].astype('f8') if 1 in A else np.zeros_like(v); uv=A[4][:,:2].astype('f8') if 4 in A else np.zeros((len(v),2))
    M=world(g2t[g])
    if sk and t['m_Bones']:
        BP=[np.array([[b['e%d%d'%(i,j)] for j in range(4)] for i in range(4)]) for b in k['m_BindPose']]
        BM=np.array([world(b['m_PathID'])@bp for b,bp in zip(t['m_Bones'],BP)])
        bi=A[13].astype(int); w=A[12] if 12 in A else np.ones((len(v),1))
        if mode=='zero': bi=bi*0
        if mode=='raw': MM=np.repeat(M[None],len(v),0)
        else: MM=(BM[bi[:,:w.shape[1]]]*w[:,:,None,None]).sum(1)
    else: MM=np.repeat(M[None],len(v),0)
    wv=np.einsum('nij,nj->ni',MM[:,:3,:3],v)+MM[:,:3,3]; wn=np.einsum('nij,nj->ni',MM[:,:3,:3],nn); wn/=np.linalg.norm(wn,axis=1,keepdims=True)+1e-9
    vb=ctx.buffer(np.hstack([wv,wn,uv]).astype('f4').tobytes())
    print(o.type.name[:4],G[g]['m_Name'],len(v),wv.min(0).round(1),wv.max(0).round(1))
    sz=4 if k['m_IndexFormat'] else 2
    for si,sm in enumerate(k['m_SubMeshes']):
        ms=t['m_Materials']; 
        if si>=len(ms): break
        ix=ib[sm['firstByte']//sz:sm['firstByte']//sz+sm['indexCount']].astype('i8')+sm['baseVertex']
        if not len(ix): continue
        if R.get(ms[si]['m_PathID']) and R[ms[si]['m_PathID']].read_typetree()['m_Name']=='Nothing': continue
        texture(ms[si]['m_PathID']).use(); ctx.vertex_array(P,[(vb,'3f 3f 2f','p','n','u')],ctx.buffer(ix.astype('u4').tobytes())).render()
Image.frombytes('RGBA',(W,H),fbo.read(components=4)).transpose(Image.FLIP_TOP_BOTTOM).convert('RGB').save(av[2])
