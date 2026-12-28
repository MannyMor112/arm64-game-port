#!/usr/bin/env python3
"""compile_hlsl9.py SRCDIR GLOB OUT.bin --profile ps_2_0 [--entry main] [--define N[=V]]... [--flags 0x20]
Compile a game's Direct3D 9 HLSL source files to shader bytecode with Microsoft's d3dcompiler_47.dll (part of Windows; run on Windows).
For games that call D3DXCompileShader at run time (P-class: no compiler on the phone). OUT.bin is read by src/w32/d3dx9_compile.c:
  'HLS9', count, then per shader: FNV-1a 64 of the source bytes, bytecode size, bytecode (padded to 4).
The output is derived from the game's files: never commit it."""
import argparse, ctypes as C, fnmatch, os, struct, sys
a = argparse.ArgumentParser(); a.add_argument("src"); a.add_argument("glob"); a.add_argument("out"); a.add_argument("--profile", required=True)
a.add_argument("--entry", default="main"); a.add_argument("--define", action="append", default=[]); a.add_argument("--flags", default="0"); a = a.parse_args()
dll = C.WinDLL("d3dcompiler_47.dll")
class Macro(C.Structure): _fields_ = [("n", C.c_char_p), ("v", C.c_char_p)]
macros = (Macro * (len(a.define) + 1))(*[Macro(*(x.encode() for x in (d.split("=", 1) + [""])[:2])) for d in a.define])
def blob(p):
    vt = C.cast(C.cast(p, C.POINTER(C.c_void_p))[0], C.POINTER(C.c_void_p))
    d = C.string_at(C.WINFUNCTYPE(C.c_void_p, C.c_void_p)(vt[3])(p), C.WINFUNCTYPE(C.c_size_t, C.c_void_p)(vt[4])(p))
    C.WINFUNCTYPE(C.c_ulong, C.c_void_p)(vt[2])(p); return d
def fnv(b):
    h = 0xcbf29ce484222325
    for c in b: h = (h ^ c) * 0x100000001b3 & 0xffffffffffffffff
    return h
def inline(text, seen=()):                       # own #include handling, so that names match without regard to case
    out = []; low = {f.lower(): f for f in os.listdir(a.src)}
    for l in text.split(b"\n"):
        if l.strip().startswith(b"#include"):
            n = l.split(b'"')[1].decode().replace("\\", "/").split("/")[-1].lower()
            l = b"" if n in seen else inline(open(os.path.join(a.src, low[n]), "rb").read(), (*seen, n))
        out.append(l)
    return b"\n".join(out)
recs, bad = [], 0
for f in sorted(os.listdir(a.src)):
    if not fnmatch.fnmatch(f.lower(), a.glob.lower()): continue
    raw = open(os.path.join(a.src, f), "rb").read(); s = inline(raw); code, err = C.c_void_p(), C.c_void_p()
    hr = dll.D3DCompile(s, C.c_size_t(len(s)), f.encode(), macros, None, a.entry.encode(), a.profile.encode(), int(a.flags, 0), 0, C.byref(code), C.byref(err))
    msg = blob(err).decode(errors="replace").strip("\0\n ") if err else ""
    if hr < 0: bad += 1; print("FAILED", f, msg[:400]); continue
    recs.append((fnv(raw), blob(code)))
with open(a.out, "wb") as o:
    o.write(b"HLS9" + struct.pack("<I", len(recs)))
    for h, b in recs: o.write(struct.pack("<QI", h, len(b)) + b + b"\0" * (-len(b) % 4))
print(f"{len(recs)} compiled, {bad} failed, {len({h for h, _ in recs})} distinct sources, {os.path.getsize(a.out)} bytes"); sys.exit(bad > 0)
