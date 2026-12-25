#!/usr/bin/env python3
"""stub_lib.py IN.so OUT.so - copy an NDK stub library, turning its non-allocated sections (compressed debug data) into empty ones."""
import struct, sys
d = bytearray(open(sys.argv[1], "rb").read())
off = struct.unpack_from("<Q", d, 0x28)[0]; size, n, stridx = struct.unpack_from("<3H", d, 0x3A)
for i in range(n):
    o = off + i * size
    typ, flags = struct.unpack_from("<IQ", d, o + 4)
    if i != stridx and typ == 1 and not flags & 2:          # PROGBITS without ALLOC
        struct.pack_into("<Q", d, o + 8, 0); struct.pack_into("<Q", d, o + 32, 0)
open(sys.argv[2], "wb").write(d)
