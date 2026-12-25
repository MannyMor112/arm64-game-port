#!/usr/bin/env python3
"""sheet.py OUT.png COLS IMAGE... - contact sheet, at most 1900 wide"""
import sys
from PIL import Image
c=int(sys.argv[2]); I=[Image.open(f).convert('RGB') for f in sys.argv[3:]]
w=1900//c; I=[i.resize((w,i.height*w//i.width)) for i in I]; h=max(i.height for i in I)
o=Image.new('RGB',(w*c,h*((len(I)+c-1)//c)))
for k,i in enumerate(I): o.paste(i,(w*(k%c),h*(k//c)))
o.save(sys.argv[1])
