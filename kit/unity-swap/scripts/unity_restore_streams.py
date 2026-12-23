#!/usr/bin/env python3
"""Bring back streamed data (meshes, cubemaps) lost when the texture transcoder rebuilt resources.assets.resS.

The original .resS also holds mesh vertex data. The rebuilt one only holds textures, so every other reference
points past its end. Copies the missing ranges into resources.meshes.resS (deduplicated) and patches the
references in place: the new name has the same length, so no object moves. Safe to rerun.
usage: unity_restore_streams.py ORIGINAL_DATA TARGET_DATA
"""
import hashlib, os, struct, sys
import UnityPy

orig, target = sys.argv[1:3]
OLD, NEW = b"resources.assets.resS", b"resources.meshes.resS"; assert len(OLD) == len(NEW)


def pack(off, size, path): return struct.pack("<QII", off, size, len(path)) + path


def patch(f, o, old, new):
    f.seek(o.byte_start); b = f.read(o.byte_size); assert b.count(old) == 1, (o.path_id, b.count(old))
    f.seek(o.byte_start + b.index(old)); f.write(new)


ress = os.path.join(orig, OLD.decode()); todo = []
srcs = {o.path_id: o for o in UnityPy.load(os.path.join(orig, "resources.assets")).objects if o.type.name in ("Mesh", "Cubemap")}
for o in UnityPy.load(os.path.join(target, "resources.assets")).objects:
    if o.type.name not in ("Mesh", "Cubemap"): continue
    s = srcs[o.path_id].read_typetree()["m_StreamData"]; q = o.read_typetree()["m_StreamData"]
    if s["size"]: todo.append((s["offset"], s["size"], o, q))
todo.sort(key=lambda t: t[0]); seen = {}; pos = 0
with open(ress, "rb") as src, open(os.path.join(target, NEW.decode()), "wb") as out, open(os.path.join(target, "resources.assets"), "r+b") as f:
    for off, size, o, q in todo:
        src.seek(off); b = src.read(size); assert len(b) == size
        h = hashlib.sha256(b).digest()
        if h not in seen:
            out.write(bytes(-pos % 16)); pos += -pos % 16; seen[h] = pos; out.write(b); pos += size
        patch(f, o, pack(q["offset"], q["size"], q["path"].encode()), pack(seen[h], size, NEW))
print(f"resources.assets: {len(todo)} references, {len(seen)} unique, {pos / 1e6:.1f} MB")

for n in sorted(os.listdir(target)):
    if not n.startswith("level") or "." in n: continue
    p = os.path.join(target, n); r = p + ".resS"; size = os.path.getsize(r) if os.path.exists(r) else 0
    for o in UnityPy.load(p).objects:
        if o.type.name not in ("Mesh", "Cubemap"): continue
        q = o.read_typetree()["m_StreamData"]
        if not q["size"] or q["offset"] + q["size"] <= size: continue
        with open(os.path.join(orig, n + ".resS"), "rb") as src: src.seek(q["offset"]); b = src.read(q["size"])
        with open(r, "ab") as out: out.write(bytes(-size % 16)); at = size + -size % 16; out.write(b)
        with open(p, "r+b") as f: patch(f, o, pack(q["offset"], q["size"], q["path"].encode()), pack(at, q["size"], q["path"].encode()))
        print(f"{n}: {o.type.name} {q['size']} bytes restored at {at}")
