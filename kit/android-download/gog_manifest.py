#!/usr/bin/env python3
"""gog_manifest.py PRODUCT_ID GAMEDIR "Title" [--build ID] [--lang en] [--skip GLOB]... [--move FROM=TO]... [--keep GLOB]... > gogdata.txt
File list of a game on GOG for GogData.java. The metadata is public, no account is needed; the chunks themselves need the owner's sign-in.
GAMEDIR is the unpacked copy that was recompiled: every file is compared with it (MD5) and a difference stops the script, so the phone
gets exactly these files. --move app/=  puts installer-only files (settings, profiles) where the installer would put them.
--keep: files the game rewrites (settings); they are fetched once and never replaced or compared again."""
import argparse, fnmatch, hashlib, json, os, sys, urllib.request, zlib
CDN = "https://gog-cdn.gcdn.co/content-system/v2/meta/"
a = argparse.ArgumentParser(); a.add_argument("pid"); a.add_argument("game"); a.add_argument("title"); a.add_argument("--build"); a.add_argument("--lang", default="en")
a.add_argument("--skip", action="append", default=[]); a.add_argument("--move", action="append", default=[]); a.add_argument("--keep", action="append", default=[]); a = a.parse_args()
say = lambda *x: print(*x, file=sys.stderr)
def get(u): return urllib.request.urlopen(urllib.request.Request(u, headers={"User-Agent": "Mozilla/5.0"}), timeout=60).read()
def meta(u): return json.loads(zlib.decompress(get(u), 47))
def tree(h): return meta(f"{CDN}{h[:2]}/{h[2:4]}/{h}")
builds = json.loads(get(f"https://content-system.gog.com/products/{a.pid}/os/windows/builds?generation=2"))["items"]
builds = [b for b in builds if b["generation"] == 2]
for b in builds: say("build", b["build_id"], b["version_name"], b["date_published"])
b = next(x for x in builds if not a.build or x["build_id"] == a.build)
local = {}
for r, _, fs in os.walk(a.game):
    for f in fs: p = os.path.join(r, f); local[os.path.relpath(p, a.game).lower()] = p
def md5(d): return hashlib.md5(d).hexdigest()
out, boxes, same, unseen, bad, size = {}, [], 0, [], [], 0
for d in meta(b["link"])["depots"]:
    if d["productId"] != a.pid or not any(l == "*" or l.split("-")[0] == a.lang for l in d["languages"]): continue
    dep = tree(d["manifest"])["depot"]; box = None; c = dep.get("smallFilesContainer")
    if c: box = f".box{len(boxes)}"; boxes.append((box, c["chunks"], [0]))
    for i in dep["items"]:
        if i["type"] != "DepotFile": continue
        n = i["path"].replace("\\", "/").lower(); mine = local.get(n)
        if any(fnmatch.fnmatch(n, s) for s in a.skip): continue
        total = sum(x["size"] for x in i["chunks"])
        if mine:
            with open(mine, "rb") as f: ok = os.path.getsize(mine) == total and all(md5(f.read(x["size"])) == x["md5"] for x in i["chunks"])
            same += ok; bad += [] if ok else [n]
        else: unseen.append(n)
        for m in a.move:
            x, y = m.split("=")
            if n.startswith(x): n = y + n[len(x):]
        ref = i.get("sfcRef") if box else None
        if ref: boxes[-1][2][0] += 1; out[n] = [f"in {box} {ref['offset']} {ref['size']} {n}"]; assert ref["size"] == total, n
        else: out[n] = [f"file {total} {n}"] + [f"+ {x['compressedSize']} {x['size']} {x['compressedMd5']} {x['md5']}" for x in i["chunks"]]
        size += total
say(f"build {b['build_id']}: {len(out)} files, {size/1e6:.0f} MB; {same} identical to the copy, {len(bad)} different, not in the copy: {unseen}")
if bad: sys.exit("different: " + ", ".join(bad[:20]))
print("title", a.title); print("product", a.pid)
for n, ch, used in boxes:
    if not used[0]: continue
    print(f"box {sum(x['size'] for x in ch)} {n}")
    for x in ch: print(f"+ {x['compressedSize']} {x['size']} {x['compressedMd5']} {x['md5']}")
for n in sorted(out): print("\n".join(out[n]))
for n in sorted(out):
    if any(fnmatch.fnmatch(n, k) for k in a.keep): print("keep", n)
