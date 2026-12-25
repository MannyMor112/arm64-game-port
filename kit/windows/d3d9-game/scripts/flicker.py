#!/usr/bin/env python3
"""flicker.py FILE.rgb W H - find flicker in recorded frames (devctl `rec`): pixels that change for one or two frames and then
return to what they were. Movement and animation do not do that. Prints the worst frames, writes a heat map and the worst triple."""
import sys, numpy as np
from PIL import Image
f, w, h = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
v = np.memmap(f, np.uint8, 'r').reshape(-1, h, w, 3)
heat = np.zeros((h, w), np.uint32); rows = []
for i in range(1, len(v) - 2):
    a, b = v[i - 1].astype(np.int16), v[i].astype(np.int16)
    d = np.abs(b - a).max(2)
    for n in (1, 2):
        c = v[i + n].astype(np.int16)
        m = (d > 40) & (np.abs(c - a).max(2) < 8)
        if n == 2: m &= np.abs(v[i + 1].astype(np.int16) - b).max(2) < 8
        heat += m; rows.append((int(m.sum()), i, n))
rows.sort(reverse=True)
print(len(v), 'frames; flicker pixels per frame: mean %.1f' % (sum(r[0] for r in rows) / len(v)), 'worst', rows[:6])
Image.fromarray(np.clip(heat * 12, 0, 255).astype(np.uint8)).save(f[:-4] + '_heat.png')
if rows:
    i = min(max(rows[0][1], 1), len(v) - 2)
    Image.fromarray(np.concatenate([v[i - 1], v[i], v[i + 1]], 1)).save(f[:-4] + '_worst.png')
