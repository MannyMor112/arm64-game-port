#!/usr/bin/env python3
"""ppm2png.py IN.ppm [OUT.png] [--scale N] - P6 PPM -> PNG (stdlib only), optional integer downscale; prints mean/nonzero stats."""
import struct, sys, zlib
def read_ppm(p):
    d = open(p, "rb").read(); parts = []; i = 0
    while len(parts) < 4:
        while d[i:i+1].isspace(): i += 1
        if d[i:i+1] == b"#":
            while d[i:i+1] != b"\n": i += 1
            continue
        j = i
        while not d[j:j+1].isspace(): j += 1
        parts.append(d[i:j]); i = j
    i += 1
    w, h = int(parts[1]), int(parts[2])
    return w, h, d[i:i + w * h * 3]
def write_png(p, w, h, px):
    raw = b"".join(b"\0" + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
    def chunk(t, b): return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xffffffff)
    open(p, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                        chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))
if __name__ == "__main__":
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    sc = int(sys.argv[sys.argv.index("--scale") + 1]) if "--scale" in sys.argv else 1
    w, h, px = read_ppm(a[0])
    if sc > 1:
        nw, nh = w // sc, h // sc
        px = b"".join(px[((y * sc) * w + x * sc) * 3:((y * sc) * w + x * sc) * 3 + 3] for y in range(nh) for x in range(nw)); w, h = nw, nh
    out = a[1] if len(a) > 1 else a[0].rsplit(".", 1)[0] + ".png"
    write_png(out, w, h, px)
    nz = sum(1 for k in range(0, len(px), 3) if px[k] or px[k+1] or px[k+2])
    print(f"{out}: {w}x{h} mean={sum(px)/len(px):.1f} nonzero={100*nz/(w*h):.1f}%")
