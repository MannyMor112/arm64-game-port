import sys,struct
d=open('game/TMNT2.exe','rb').read()
pe=struct.unpack_from('<I',d,60)[0];n=struct.unpack_from('<H',d,pe+6)[0];o=pe+24+struct.unpack_from('<H',d,pe+20)[0]
S=[struct.unpack_from('<IIII',d,o+40*i+8) for i in range(n)]
def va(f):
    for vs,v,rs,rp in S:
        if rp<=f<rp+rs: return 0x400000+v+f-rp
for a in sys.argv[1:]:
    v=int(a,16); p=struct.pack('<I',v); i=d.find(p); r=[]
    while i>=0: r.append(hex(va(i) or 0)); i=d.find(p,i+1)
    print(a,r)
