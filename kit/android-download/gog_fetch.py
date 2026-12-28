#!/usr/bin/env python3
"""Fetch the owner's GOG copy on a computer (Phase 0), from the same public build data gog_manifest.py uses.
  gog_fetch.py plan  PRODUCT_ID                    list builds and sizes; no account
  gog_fetch.py login CODEFILE                      CODEFILE holds the address GOG ended on after sign-in (or its code)
  gog_fetch.py get   PRODUCT_ID OUTDIR [--build ID] [--lang en] [--jobs 8]   resumable; every chunk is MD5-checked
  gog_fetch.py verify PRODUCT_ID OUTDIR [--build ID] [--lang en]             re-hash the finished copy
The sign-in is kept in --auth (default ~/.config/gog_fetch/token, mode 600), never printed. Keep OUTDIR outside any repository."""
import argparse, hashlib, json, os, re, sys, threading, time, urllib.error, urllib.parse, urllib.request, zlib
from concurrent.futures import ThreadPoolExecutor

CLIENT = "46899977096215655"  # GOG's own launcher; public, used by every open source client (see GogData.java)
KEY = "9d85c43b1482497dbbce61f6e4aa173a433796eeae2ca8c5f6129f2dc4de46d9"
DONE = "https://embed.gog.com/on_login_success?origin=client"
META = "https://gog-cdn.gcdn.co/content-system/v2/meta/"
CONTENT = "https://content-system.gog.com"
md5 = lambda d: hashlib.md5(d).hexdigest()

def get(url, token=None, timeout=60):
    h = {"User-Agent": "Mozilla/5.0"}
    if token: h["Authorization"] = "Bearer " + token
    with urllib.request.urlopen(urllib.request.Request(url, headers=h), timeout=timeout) as r: return r.read()

def meta(url): return json.loads(zlib.decompress(get(url), 47))

class Auth:
    def __init__(self, path): self.path, self.access, self.lock = path, None, threading.Lock()
    def exchange(self, **grant):
        q = urllib.parse.urlencode({"client_id": CLIENT, "client_secret": KEY, **grant})
        try: j = json.loads(get("https://auth.gog.com/token?" + q))
        except urllib.error.HTTPError as e: sys.exit(f"GOG refused the sign-in (HTTP {e.code}); sign in again for a fresh code")
        self.access = j["access_token"]
        os.makedirs(os.path.dirname(self.path), mode=0o700, exist_ok=True)
        tmp = self.path + ".new"
        if os.path.exists(tmp): os.unlink(tmp)
        with os.fdopen(os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w") as f: f.write(j["refresh_token"])
        os.replace(tmp, self.path)
    def refresh(self):
        if not os.path.exists(self.path): sys.exit("not signed in: run login first")
        with open(self.path) as f: self.exchange(grant_type="refresh_token", refresh_token=f.read().strip())

class Links:
    """Signed chunk addresses. They expire, so renew(seen) fetches new ones once, whichever thread notices first."""
    def __init__(self, auth, pid): self.auth, self.pid, self.lock, self.gen, self.urls = auth, pid, threading.Lock(), 0, []
    def renew(self, seen):
        with self.lock:
            if self.gen != seen: return
            self.auth.refresh()
            try: j = json.loads(get(f"{CONTENT}/products/{self.pid}/secure_link?generation=2&path=/&_version=2", self.auth.access))
            except urllib.error.HTTPError as e: sys.exit(f"GOG gives no download link (HTTP {e.code}): does this account own the game?")
            urls = []
            for u in j["urls"]:
                f = u["url_format"]
                for k, v in u["parameters"].items():
                    f = f.replace("{" + k + "}", str(v).rstrip("/") + "{chunk}" if k == "path" else str(v))
                urls.append(f)
            self.urls, self.gen = urls, self.gen + 1

def load(a):
    builds = json.loads(get(f"{CONTENT}/products/{a.pid}/os/windows/builds?generation=2"))["items"]
    builds = [b for b in builds if b["generation"] == 2]
    for b in builds: print("build", b["build_id"], b["version_name"], b["date_published"])
    b = next((b for b in builds if not a.build or b["build_id"] == a.build), None)
    if not b: sys.exit("no such generation 2 build")
    files, boxes = {}, []           # path -> (size, chunks, (box, offset) or None)
    for d in meta(b["link"])["depots"]:
        if d["productId"] != a.pid or not any(l == "*" or l.split("-")[0] == a.lang for l in d["languages"]): continue
        h = d["manifest"]; dep = meta(f"{META}{h[:2]}/{h[2:4]}/{h}")["depot"]; box = None
        if dep.get("smallFilesContainer"): box = len(boxes); boxes.append(dep["smallFilesContainer"]["chunks"])
        for i in dep["items"]:
            if i["type"] != "DepotFile": continue
            n = i["path"].replace("\\", "/")
            if n.startswith("/") or ":" in n or ".." in n.split("/"): sys.exit("unsafe path in manifest: " + n)
            ref = i.get("sfcRef") if box is not None else None
            files[n] = (sum(c["size"] for c in i["chunks"]), i["chunks"], (box, ref["offset"]) if ref else None)
    print(f"using build {b['build_id']}: {len(files)} files, {sum(f[0] for f in files.values())/1e6:.0f} MB")
    return files, boxes

def good(path, chunks):
    if not os.path.isfile(path) or os.path.getsize(path) != sum(c["size"] for c in chunks): return False
    with open(path, "rb") as f: return all(md5(f.read(c["size"])) == c["md5"] for c in chunks)

def fetch(links, c):
    err = None
    for n in range(12):
        gen = links.gen
        if not links.urls: links.renew(gen); gen = links.gen
        h = c["compressedMd5"]
        try:
            d = get(links.urls[n % len(links.urls)].replace("{chunk}", f"/{h[:2]}/{h[2:4]}/{h}"))
            if md5(d) != h: raise ValueError("damaged chunk")
            d = zlib.decompress(d)
            if md5(d) != c["md5"]: raise ValueError("damaged chunk")
            return d
        except urllib.error.HTTPError as e:
            err = f"HTTP {e.code}"      # never the address: it is signed
            if e.code in (401, 403, 404, 410) and n % len(links.urls) == len(links.urls) - 1: links.renew(gen)
        except (OSError, ValueError, zlib.error) as e: err = type(e).__name__
        time.sleep(min(2 ** n, 20))
    raise RuntimeError(f"chunk {c['compressedMd5']}: {err}")

def download(a):
    files, boxes = load(a)
    os.makedirs(a.out, exist_ok=True); jpath = os.path.join(a.out, ".gog_fetch.journal")
    done = set(open(jpath).read().split("\n")) if os.path.exists(jpath) else set()
    todo, small = {}, []
    for n, (size, chunks, ref) in files.items():
        p = os.path.join(a.out, n)
        if os.path.isfile(p) and os.path.getsize(p) == size: continue   # renamed only when whole; `verify` re-hashes
        if ref: small.append(n); todo[f".box{ref[0]}"] = boxes[ref[0]]
        else: todo[n] = chunks
    links, lock = Links(Auth(a.auth), a.pid), threading.Lock()
    jobs, left = [], {}
    for n, chunks in todo.items():
        p = os.path.join(a.out, n); os.makedirs(os.path.dirname(p), exist_ok=True)
        part, size = p + ".download", sum(c["size"] for c in chunks)
        fresh = not (os.path.exists(part) and os.path.getsize(part) == size)
        if fresh:
            with open(part, "wb") as f: f.truncate(size)
        at, left[n] = 0, 0
        for k, c in enumerate(chunks):
            if fresh or f"{n}\t{k}\t{c['md5']}" not in done: jobs.append((n, k, at, c)); left[n] += 1
            at += c["size"]
        if not left[n]: os.replace(part, p)
    total, got, t0, last = sum(j[3]["compressedSize"] for j in jobs), [0], time.time(), [0]
    print(f"{len(jobs)} chunks, {total/1e6:.0f} MB to download", flush=True)
    with open(jpath, "a") as journal, ThreadPoolExecutor(a.jobs) as ex:
        def one(j):
            n, k, at, c = j; d = fetch(links, c); p = os.path.join(a.out, n)
            with open(p + ".download", "r+b") as f: f.seek(at); f.write(d)
            with lock:
                journal.write(f"{n}\t{k}\t{c['md5']}\n"); journal.flush()
                left[n] -= 1; got[0] += c["compressedSize"]
                if not left[n]: os.replace(p + ".download", p)
                if time.time() - last[0] > 15:
                    last[0] = time.time(); r = got[0] / (last[0] - t0)
                    print(f"{got[0]/1e6:.0f}/{total/1e6:.0f} MB, {r/1e6:.1f} MB/s, {(total-got[0])/r/60:.1f} min left", flush=True)
        fs = [ex.submit(one, j) for j in jobs]
        try:
            for f in fs: f.result()
        except BaseException:
            for f in fs: f.cancel()
            raise
    for n in small:
        size, chunks, (box, at) = files[n]; p = os.path.join(a.out, n); os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(os.path.join(a.out, f".box{box}"), "rb") as f: f.seek(at); d = f.read(size)
        if len(d) != size: sys.exit("short container for " + n)
        with open(p + ".download", "wb") as f: f.write(d)
        os.replace(p + ".download", p)
    print("downloaded; checking"); verify(a, files)

def verify(a, files=None):
    files = files or load(a)[0]
    with ThreadPoolExecutor(6) as ex: ok = list(ex.map(lambda n: good(os.path.join(a.out, n), files[n][1]), files))
    bad = [n for n, o in zip(files, ok) if not o]
    print(f"verify: {len(files)-len(bad)} of {len(files)} files match GOG's hashes")
    if bad: sys.exit("missing or different: " + ", ".join(bad[:20]))

p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--auth", default=os.path.expanduser("~/.config/gog_fetch/token")); s = p.add_subparsers(dest="cmd", required=True)
s.add_parser("login").add_argument("codefile")
for c in ("plan", "get", "verify"):
    q = s.add_parser(c); q.add_argument("pid")
    if c != "plan": q.add_argument("out")
    q.add_argument("--build"); q.add_argument("--lang", default="en")
    if c == "get": q.add_argument("--jobs", type=int, default=8)
a = p.parse_args()
if a.cmd == "login":
    with open(a.codefile, encoding="utf-8-sig") as f: t = f.read().strip()
    m = re.search(r"[?&]code=([^&#\s]+)", t)
    Auth(a.auth).exchange(grant_type="authorization_code", code=urllib.parse.unquote(m.group(1)) if m else t, redirect_uri=DONE)
    print("signed in; token stored")
elif a.cmd == "plan": load(a)
elif a.cmd == "get": download(a)
else: verify(a)
