# usage: unity_scene.py DATA_DIR LEVEL_NUMBER. dump a stage: every renderer with world pos, scale, mesh bounds, material/shader, flags
import UnityPy,sys,numpy as np
D=sys.argv[1]; i=sys.argv[2]
env=UnityPy.load(f'{D}/level{i}'); 
objs={o.path_id:o for o in env.objects}
T={}; G={}
for o in env.objects:
    if o.type.name in('Transform','RectTransform'): T[o.path_id]=o.read_typetree()
    if o.type.name=='GameObject': G[o.path_id]=o.read_typetree()
def loc(t):
    q=t['m_LocalRotation'];x,y,z,w=q['x'],q['y'],q['z'],q['w'];s=t['m_LocalScale'];p=t['m_LocalPosition']
    R=np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
    M=np.eye(4);M[:3,:3]=R*np.array([s['x'],s['y'],s['z']]);M[:3,3]=p['x'],p['y'],p['z'];return M
def world(pid):
    M=np.eye(4)
    while pid: t=T[pid];M=loc(t)@M;pid=t['m_Father']['m_PathID']
    return M
g2t={t['m_GameObject']['m_PathID']:p for p,t in T.items()}
def act(g):
    p=g2t[g]
    while p:
        t=T[p]
        if not G[t['m_GameObject']['m_PathID']]['m_IsActive']: return False
        p=t['m_Father']['m_PathID']
    return True
if __name__=='__main__':
    for o in env.objects:
        if o.type.name=='Camera':
            c=o.read_typetree(); g=c['m_GameObject']['m_PathID']; print('CAM',G[g]['m_Name'],act(g),world(g2t[g]).round(2).tolist(),{k:c[k] for k in c if k in('near clip plane','far clip plane','field of view','m_RenderingPath','m_ClearFlags','orthographic','m_HDR','m_AllowMSAA','m_OcclusionCulling','m_Depth')})
        if o.type.name=='Light':
            c=o.read_typetree(); print('LIGHT',c['m_Type'],c['m_Intensity'],c['m_Shadows']['m_Type'])
    n=0
    for o in env.objects:
        if o.type.name in('MeshRenderer','SkinnedMeshRenderer'):
            t=o.read_typetree(); g=t['m_GameObject']['m_PathID']; M=world(g2t[g])
            print(o.type.name[:4],G[g]['m_Name'][:30],'on' if act(g) and t['m_Enabled'] else 'OFF',M[:3,3].round(1).tolist(),np.linalg.norm(M[:3,:3],axis=0).round(2).tolist(),[(m['m_FileID'],m['m_PathID']) for m in t['m_Materials']][:3]); n+=1
            if n>70: break
