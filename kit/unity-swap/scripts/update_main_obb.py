#!/usr/bin/env python3
"""New main OBB = old main OBB + appended changed entries + new central directory.

A phone that has the old file keeps its first `keep` bytes and downloads only the rest.
usage: update_main_obb.py DATA_DIR OLD_MAIN.obb NEW_MAIN.obb    (patch OBB is unchanged, only renamed)
"""
import hashlib, json, os, shutil, sys, zipfile, zlib

SPLIT = 1 << 20
DATA = "assets/bin/Data/"
data, old, new = sys.argv[1:4]
shutil.copyfile(old, new)


def info(name, ctype):
    zi = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0)); zi.compress_type = ctype; zi.external_attr = 0o644 << 16
    return zi


def chunks(path, split):
    with open(path, "rb") as f:
        if not split: yield "", f.read(); return
        i = 0
        while b := f.read(SPLIT): yield f".split{i}", b; i += 1


with zipfile.ZipFile(new, "a", allowZip64=False) as z:
    keep = z.start_dir; have = {i.filename: i for i in z.infolist()}; seen = set(); changed = []
    bases = sorted({n.split(".split")[0] for n in have if n.startswith(DATA) and not n.endswith((".resS", ".resource"))})
    for n in bases:
        for suffix, b in chunks(os.path.join(data, n[len(DATA):]), n not in have):
            name = n + suffix; seen.add(name); zi = have.get(name)
            if zi and zi.file_size == len(b) and zi.CRC == zlib.crc32(b): continue
            if zi: z.filelist.remove(zi); del z.NameToInfo[name]
            z.writestr(info(name, zipfile.ZIP_DEFLATED), b); changed.append(name)
    for n in sorted(os.listdir(data)):  # streamed data: stored whole, only small files are compared by content
        if not n.endswith(".resS") or n == "level0.resS": continue  # level0 ships in the APK
        p = os.path.join(data, n); name = DATA + n; zi = have.get(name); size = os.path.getsize(p)
        if zi and zi.file_size == size and (size > 1 << 25 or zi.CRC == zlib.crc32(open(p, "rb").read())): continue
        if zi: z.filelist.remove(zi); del z.NameToInfo[name]
        i = info(name, zipfile.ZIP_STORED); i.file_size = size
        with open(p, "rb") as f, z.open(i, "w") as o: shutil.copyfileobj(f, o, 1 << 22)
        changed.append(name)
    stale = [n for n in have if n.split(".split")[0] in bases and n not in seen]
    assert not stale, stale
size = os.path.getsize(new); assert size < (1 << 31) - 1
with open(new, "rb") as f: sha = hashlib.file_digest(f, "sha256").hexdigest() if hasattr(hashlib, "file_digest") else None
if sha is None:
    h = hashlib.sha256()
    with open(new, "rb") as f:
        while b := f.read(1 << 22): h.update(b)
    sha = h.hexdigest()
out = dict(name=os.path.basename(new), size=size, sha256=sha, keep=keep, oldSize=os.path.getsize(old), changed=len(changed))
print(json.dumps(out, indent=1)); print(changed[:4], "...", changed[-3:])
json.dump(out, open(os.path.join(os.path.dirname(new), "main_delta.json"), "w"), indent=1)
