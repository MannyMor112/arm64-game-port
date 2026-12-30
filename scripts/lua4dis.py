#!/usr/bin/env python3
"""Disassemble Lua 4.0 bytecode chunks found anywhere in a file. Usage: lua4dis.py FILE [TEXT]  (only functions whose constants contain TEXT)"""
import struct,sys
OPS='END RETURN CALL TAILCALL PUSHNIL POP PUSHINT PUSHSTRING PUSHNUM PUSHNEGNUM PUSHUPVALUE GETLOCAL GETGLOBAL GETTABLE GETDOTTED GETINDEXED PUSHSELF CREATETABLE SETLOCAL SETGLOBAL SETTABLE SETLIST SETMAP ADD ADDI SUB MULT DIV POW CONCAT MINUS NOT JMPNE JMPEQ JMPLT JMPLE JMPGT JMPGE JMPT JMPF JMPONT JMPONF JMP PUSHNILJMP FORPREP FORLOOP LFORPREP LFORLOOP CLOSURE'.split()
KSTR={'PUSHSTRING','GETGLOBAL','GETDOTTED','PUSHSELF','SETGLOBAL'}; KNUM={'PUSHNUM','PUSHNEGNUM'}; AB={'CALL','TAILCALL','SETTABLE','SETLIST','CLOSURE'}
SGN={'PUSHINT','ADDI'}
class R:
    def __init__(s,d,p): s.d=d; s.p=p
    def i(s): v=struct.unpack_from('<i',s.d,s.p)[0]; s.p+=4; return v
    def b(s): s.p+=1; return s.d[s.p-1]
    def s(s):
        n=s.i()
        if n<0 or n>1<<20: raise ValueError('string size')
        v=s.d[s.p:s.p+max(0,n-1)]; s.p+=n; return v.decode('latin1')
def func(r,h):
    f={'src':r.s(),'line':r.i(),'np':r.i(),'va':r.b(),'stack':r.i()}
    f['loc']=[(r.s(),r.i(),r.i()) for _ in range(r.i())]; f['lines']=[r.i() for _ in range(r.i())]
    f['ks']=[r.s() for _ in range(r.i())]; n=r.i(); f['kn']=list(struct.unpack_from('<%d%s'%(n,'f' if h['num']==4 else 'd'),r.d,r.p)); r.p+=n*h['num']
    f['fn']=[func(r,h) for _ in range(r.i())]
    n=r.i(); w=h['ins']; f['code']=[int.from_bytes(r.d[r.p+w*k:r.p+w*k+w],'little') for k in range(n)]; f['at']=r.p; r.p+=n*w; return f
def show(f,h,name,want):
    if not want or any(want in s for s in f['ks']):
        print('\n== %s params=%d upto=%d code at %#x'%(name,f['np'],f['stack'],f['at']))
        ub=h['bits']-h['op']; off=(1<<ub-1)-1
        for pc,c in enumerate(f['code']):
            o=c&(1<<h['op'])-1; u=c>>h['op']; n=OPS[o] if o<len(OPS) else '?%d'%o
            if n in AB: a='A=%d B=%d'%(u>>h['b'],u&(1<<h['b'])-1)
            elif n in KSTR: a=repr(f['ks'][u]) if u<len(f['ks']) else '?'
            elif n in KNUM: a=repr(round(f['kn'][u],6))
            elif n in SGN: a=str(u-off)
            elif o>=32 and o<48: a='-> %d'%(pc+1+u-off)
            else: a=str(u)
            print('%4d  %-12s %s'%(pc,n,a))
    for k,g in enumerate(f['fn']): show(g,h,name+'.%d'%k,want)
d=open(sys.argv[1],'rb').read(); want=sys.argv[2] if len(sys.argv)>2 else ''; p=0
while True:
    p=d.find(b'\x1bLua\x40',p)
    if p<0: break
    q=p+5; h={'ins':d[q+3],'bits':d[q+4],'op':d[q+5],'b':d[q+6],'num':d[q+7]}
    try: show(func(R(d,q+8+h['num']),h),h,'chunk@%#x'%p,want)
    except (ValueError,struct.error,IndexError) as e: print('chunk@%#x: %s'%(p,e))
    p+=5
