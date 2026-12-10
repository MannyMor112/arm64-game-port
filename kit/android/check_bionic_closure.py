#!/usr/bin/env python3
"""check_bionic_closure.py ROOT [--extra-dir DIR ...] [lib ...] - NEEDED closure of libraries inside an
Android root (system/lib64 + apex/*/lib64[/bionic] + optional --extra-dir dirs). Exits 1 on missing libs."""
import glob, os, subprocess, sys

args = sys.argv[1:]
R = args[0]
extra_dirs = []
start = []
i = 1
while i < len(args):
    if args[i] == "--extra-dir" and i + 1 < len(args):
        extra_dirs.append(args[i + 1])
        i += 2
    else:
        start.append(args[i])
        i += 1
if not start:
    start = ['libandroid.so', 'liblog.so', 'libGLESv1_CM.so', 'libGLESv2.so', 'libOpenSLES.so',
             'libEGL.so', 'libaaudio.so', 'libc.so', 'libm.so', 'libdl.so']
dirs = extra_dirs + [R + '/system/lib64'] + sorted(glob.glob(R + '/apex/*/lib64')) + sorted(glob.glob(R + '/apex/*/lib64/bionic'))

def find(n):
    for d in dirs:
        p = os.path.join(d, n)
        if os.path.exists(p):
            return p

def needed(p):
    out = subprocess.run(['readelf', '-d', p], capture_output=True, text=True).stdout
    return [l.split('[')[1].split(']')[0] for l in out.splitlines() if '(NEEDED)' in l]

todo, seen, missing = list(start), set(), {}
while todo:
    n = todo.pop()
    if n in seen:
        continue
    seen.add(n)
    p = find(n)
    if not p:
        missing.setdefault(n, ['(start)'])
        continue
    for m in needed(p):
        (todo.append(m) if find(m) else missing.setdefault(m, []).append(n))
print(f'{len(seen)} libraries in the closure, {len(missing)} missing')
for m, by in sorted(missing.items()):
    print(f'  MISSING {m} <- {", ".join(sorted(set(by)))}')
sys.exit(1 if missing else 0)
