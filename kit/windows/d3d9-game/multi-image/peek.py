"""peek.py PID ADDR[,ADDR..] [N] - 32-bit words of the running host game's guest memory; ADDR may be an expression with [x] = load"""
import sys,struct,re
f=open(f'/proc/{sys.argv[1]}/mem','rb',0)
def ld(a): f.seek(a); return struct.unpack('<I',f.read(4))[0]
def ev(e):
    while (m:=re.search(r'\[([^\[\]]+)\]',e)): e=e[:m.start()]+str(ld(eval(m.group(1))))+e[m.end():]
    return eval(e)
n=int(sys.argv[3]) if len(sys.argv)>3 else 1
for e in sys.argv[2].split(','):
    a=ev(e); print(e,'=',hex(a),':',' '.join('%08x'%ld(a+4*i) for i in range(n)))
