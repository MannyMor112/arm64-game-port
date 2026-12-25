#!/usr/bin/env python3
"""ctl.py [cmd ...] - send devctl commands (see src/w32/devctl.c) to the running host build, wait, and
convert the screenshots taken to PNG. Example: ctl.py 'tap 1c' 'wait 500' 'shot menu'"""
import os, sys, time
T = time.time()

D = os.environ.get('W32_CTL', 'build/ctl')
if os.path.exists(D + '/out.png'): os.remove(D + '/out.png')
open(D + '/cmd.new', 'w').write('\n'.join(sys.argv[1:]) + '\n')
os.rename(D + '/cmd.new', D + '/cmd')
time.sleep(.05)
end = time.time() + 60
alive = lambda: os.system('pgrep -x ' + os.environ.get('CTL_PROC', 'tmnt2') + ' >/dev/null') == 0
while time.time() < end and alive() and (os.path.exists(D + '/cmd') or os.path.exists(D + '/cmd.run')): time.sleep(.02)
if not alive(): print('GAME IS NOT RUNNING')
shots = [c.split()[1] for c in sys.argv[1:] if c.startswith('shot')]
shots = [s for s in shots if os.path.exists(f'{D}/{s}.ppm') and os.path.getmtime(f'{D}/{s}.ppm') >= T]
if shots:
    from PIL import Image
    ims = [Image.open(f'{D}/{s}.ppm').convert('RGB') for s in shots]
    W, H = ims[-1].size
    n = len(ims); w = min(n, 2 if n < 5 else 3)
    o = Image.new('RGB', (W * w, H * ((n + w - 1) // w)))
    for i, im in enumerate(ims): o.paste(im, (W * (i % w), H * (i // w)))
    if o.width > 1950: o = o.resize((1950, o.height * 1950 // o.width))
    o.save(D + '/out.png')
