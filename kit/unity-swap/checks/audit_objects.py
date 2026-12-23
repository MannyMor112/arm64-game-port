#!/usr/bin/env python3
"""Header-only audit of Unity v22 SerializedFiles: zero-size / out-of-bounds objects. usage: audit_objects.py FILE...

More "zero" objects than the PC file has, or any "oob", means a rewrite emptied or truncated the file (U1)."""
import sys,struct,os
def scan(p):
    sz=os.path.getsize(p)
    with open(p,'rb') as f:
        h=f.read(48); ver=struct.unpack_from('>I',h,8)[0]
        if ver!=22: return None
        meta=struct.unpack_from('>I',h,20)[0]; fsz,doff=struct.unpack_from('>qq',h,24); d=f.read(meta)
    i=d.index(b'\0')+1; plat=struct.unpack_from('<i',d,i)[0]; i+=4; tt=d[i]; i+=1
    n=struct.unpack_from('<i',d,i)[0]; i+=4; types=[]
    for _ in range(n):
        cid,strip,sti=struct.unpack_from('<iBh',d,i); i+=7
        if cid==114 : i+=16
        i+=16; types.append(cid)
        if tt:
            nn,ss=struct.unpack_from('<ii',d,i); i+=8+nn*32+ss
            k=struct.unpack_from('<i',d,i)[0]; i+=4+4*k
    n=struct.unpack_from('<i',d,i)[0]; i+=4; out=[]
    for _ in range(n):
        i=(i+3)&~3 if False else i
        a=(48+i+3)&~3; i=a-48
        pid,off,s,t=struct.unpack_from('<qqIi',d,i); i+=24; out.append((pid,off,s,types[t]))
    return dict(plat=plat,tt=tt,size=sz,hdr=fsz,doff=doff,objs=out)
if __name__=='__main__':
    for p in sys.argv[1:]:
        r=scan(p)
        if not r: print(p,'skip'); continue
        z=[o for o in r['objs'] if o[2]==0]; oob=[o for o in r['objs'] if r['doff']+o[1]+o[2]>r['size']]
        print(os.path.basename(p),'plat',r['plat'],'size',r['size'],'hdr',r['hdr'],'n',len(r['objs']),'zero',len(z),'oob',len(oob))
