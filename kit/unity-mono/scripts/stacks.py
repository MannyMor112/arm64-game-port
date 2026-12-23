# gdb -batch -p PID -x scripts/stacks.py : native backtrace + x86 return chain (estack) of every thread, lifted functions by name
import gdb, os, re, subprocess, bisect
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); BIN = R + '/build/run/colonists-arm64'; NM = R + '/tools/llvm14-arm64/bin/llvm-nm'
base = next(int(l.split()[0], 16) for l in gdb.execute('info proc mappings', to_string=True).splitlines() if 'colonists-arm64' in l)
S = sorted((int(a, 16), n) for a, t, n in (l.split() for l in subprocess.run([NM, '--defined-only', BIN], capture_output=True, text=True).stdout.splitlines() if len(l.split()) == 3) if t in 'tT')
K = [s[0] for s in S]
def nm(pc):
    i = bisect.bisect_right(K, pc - base) - 1
    return S[i][1] if 0 <= i and pc - base < K[-1] + 4096 else None
for t in gdb.selected_inferior().threads():
    t.switch(); print(f'--- {t.num} {t.name} lwp {t.ptid[1]}'); out = []
    # frame-pointer walk (x29 chain), robust without unwind info
    r = lambda n: int(gdb.parse_and_eval('$' + n)) & (1 << 64) - 1
    pc, fp, lr = r('pc'), r('x29'), r('x30'); out.append(pc); out.append(lr)
    q = lambda a: int.from_bytes(gdb.selected_inferior().read_memory(a, 8).tobytes(), 'little')
    for _ in range(40):
        try: n, l = q(fp), q(fp + 8)
        except Exception: break
        out.append(l)
        if n <= fp: break
        fp = n
    for p in out[:int(os.environ.get('N', 24))]:
        s = nm(p) or gdb.execute(f'info symbol {p}', to_string=True).strip().split(' of file')[0][:80]; print('   ', hex(p), s)
