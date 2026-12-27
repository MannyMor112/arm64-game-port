#!/usr/bin/env python3
"""Publish games and updates for the store app. No dependencies besides openssl and the Android build tools.

  store.py add ID APK [--notes TEXT] [--url URL ...]   put an APK (or an update of it) into the catalog source
  store.py check                                       check every entry: rights, signer, versions, pictures
  store.py upload ID APK [--tag TAG]                   upload that APK to a GitHub release (needs GH_TOKEN)
  store.py build [--key NAME]                          check, sign, write docs/store/v1/catalog.json
  store.py verify [--online] [--url URL]               verify the signed catalog; --online also asks the servers for every file

The catalog source is store/ in the site repository: store.json (the store app itself, optional) and games/<id>.json with
pictures in docs/store/img/. Set RECOMP_SITE or use --site for its path. See store/README.md.
"""
import argparse, base64, datetime, hashlib, json, os, re, subprocess, sys, tempfile, urllib.error, urllib.request

CONTEXT = b"recomp-store-catalog-v1\n"
SCHEMA = 1
BASE = "https://mannymor112.github.io/recomp-games/store/"
REPO = "MannyMor112/recomp-games"
KEYS = os.path.expanduser(os.environ.get("RECOMP_STORE_KEYS", "~/.config/recomp-store"))
SDK = os.environ.get("ANDROID_HOME", "/opt/android-sdk")
SHA = re.compile(r"[0-9a-f]{64}")
PACKAGE = re.compile(r"[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+")
LIMIT = 2 * 1024 ** 3  # GitHub's limit for one release asset
MAX_IMAGE = 8 * 1024 ** 2


class Problem(Exception):
    pass


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def save(path, data):
    """Never leaves half a file behind."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    fd, temp = tempfile.mkstemp(dir=os.path.dirname(path))
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        f.write(data if isinstance(data, str) else json.dumps(data, indent=2, ensure_ascii=False) + "\n")
    os.chmod(temp, 0o644)
    os.replace(temp, path)


def build_tool(name):
    root = os.path.join(SDK, "build-tools")
    versions = sorted(os.listdir(root), key=lambda v: [int(x) for x in re.findall(r"\d+", v)])
    return os.path.join(root, versions[-1], name)


def run(*command):
    r = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if r.returncode:
        raise Problem(f"{os.path.basename(command[0])}: {(r.stderr or r.stdout).strip()[:600]}")
    return r.stdout


def inspect(apk):
    """What Android will see in the APK, read from the APK itself."""
    text = run(build_tool("aapt2"), "dump", "badging", apk)
    head = re.search(r"package: name='([^']+)' versionCode='(\d+)' versionName='([^']*)'", text)
    if not head:
        raise Problem("no package line in the APK")
    number = lambda key, default: int((re.search(key + r":'(\d+)'", text) or [0, default])[1])
    native = re.search(r"native-code: (.*)", text)
    alt = re.search(r"alt-native-code: (.*)", text)
    certs = run("java", "-jar", build_tool("lib/apksigner.jar"), "verify", "--print-certs", apk)
    return {
        "packageName": head[1], "versionCode": int(head[2]), "versionName": head[3],
        "minSdk": number("minSdkVersion", 1), "targetSdk": number("targetSdkVersion", 1),
        "abis": re.findall(r"'([^']+)'", (native[1] if native else "") + (alt[1] if alt else "")),
        "debuggable": "application-debuggable" in text,
        "launchable": "launchable-activity" in text,
        "signers": sorted(set(re.findall(r"certificate SHA-256 digest: ([0-9a-f]{64})", certs))),
        "size": os.path.getsize(apk), "sha256": sha256(apk),
    }


def check_apk(app, info):
    """Mistakes that would strand users who already have the game."""
    errors = []
    if info["packageName"] != app["packageName"]:
        errors.append(f"package is {info['packageName']}, the entry says {app['packageName']}")
    if not info["signers"]:
        errors.append("APK is not signed")
    if app.get("signers") and not set(info["signers"]) & set(app["signers"]):
        errors.append("signed with another key: Android would refuse the update on every phone. Use the old key")
    if info["debuggable"]:
        errors.append("debuggable build")
    if not info["launchable"]:
        errors.append("nothing to open in this app")
    old = app.get("release", {})
    if old:
        if info["versionCode"] < old["versionCode"]:
            errors.append(f"version code {info['versionCode']} is lower than the published {old['versionCode']}")
        if info["versionCode"] == old["versionCode"] and info["sha256"] != old["sha256"]:
            errors.append(f"version code {old['versionCode']} is already published with other content: raise it")
    return errors


def check_entry(app, is_store=False):
    errors = []
    need = lambda ok, text: ok or errors.append(text)
    text = lambda *keys: [need(isinstance(app.get(k), str) and app[k].strip(), f"{k} is missing") for k in keys]
    text("id", "packageName", "name", "summary")
    need(PACKAGE.fullmatch(app.get("packageName", "")), "packageName is not valid")
    need(app.get("signers") and all(SHA.fullmatch(s) for s in app["signers"]), "signers: SHA-256 of the signing certificate is missing")
    r = app.get("release")
    if not r:
        errors.append("no release: run `store.py add`")
    else:
        need(r.get("versionCode", 0) > 0 and r.get("versionName"), "release: version is missing")
        need(SHA.fullmatch(r.get("sha256", "")), "release: sha256 is missing")
        need(r.get("files"), "release: no download address")
        for f in r.get("files", []):
            need(f["url"].startswith("https://"), f"not https: {f['url']}")
            need(0 < f["size"] < LIMIT, f"{f['url']}: size {f['size']}")
        need(re.fullmatch(r"\d{4}-\d\d-\d\d", r.get("date", "")), "release: date is missing")
    if is_store:
        return errors
    text("description", "developer", "category", "licencesUrl")
    # The rights gate. Nobody but the publisher can answer this, so an entry without an answer is not published.
    rights = app.get("rights") or {}
    need(rights.get("redistribution") in ("licence", "permission", "own-work"),
         'rights.redistribution must be "licence", "permission" or "own-work": may this game AND its data be given to anyone?')
    need(len(rights.get("evidence", "")) >= 40, "rights.evidence: say which licence or permission covers the code and which covers the data, and where it can be read")
    need(rights.get("checked"), "rights.checked: date of the check")
    need(app.get("licences"), "licences are missing")
    for l in app.get("licences", []):
        need(l.get("what") and l.get("id"), "licences: each needs `what` and `id`")
    if any(re.search(r"\b[AL]?GPL", l.get("id", "")) for l in app.get("licences", [])):
        need(app.get("sourceUrl", "").startswith("https://"), "a GPL game needs sourceUrl with the source of exactly this build")
    for name in ("icon", "banner"):
        need(app.get(name), f"{name} is missing")
    return errors


class Site:
    def __init__(self, root):
        self.root = os.path.abspath(os.path.expanduser(root))
        if not os.path.isdir(os.path.join(self.root, "docs")):
            raise Problem(f"{self.root} is not the site repository (no docs/)")
        self.source = os.path.join(self.root, "store")
        self.output = os.path.join(self.root, "docs/store/v1/catalog.json")
        self.images = os.path.join(self.root, "docs/store/img")

    def path(self, ident):
        if not re.fullmatch(r"[a-z0-9][a-z0-9-]*", ident):
            raise Problem(f"id {ident!r}: use small letters, digits and -")
        return os.path.join(self.source, "store.json" if ident == "store" else f"games/{ident}.json")

    def entries(self):
        store = self.path("store")
        order = os.path.join(self.source, "order.json")
        order = load(order) if os.path.exists(order) else []
        games = os.path.join(self.source, "games")
        ids = sorted(f[:-5] for f in os.listdir(games) if f.endswith(".json")) if os.path.isdir(games) else []
        ids.sort(key=lambda i: order.index(i) if i in order else len(order))
        return (load(store) if os.path.exists(store) else None), [(i, load(self.path(i))) for i in ids]

    def image(self, value):
        """"file.webp" or {"file":…, "description":…} -> what the app gets."""
        value = {"file": value} if isinstance(value, str) else value
        path = os.path.join(self.images, value["file"])
        if not os.path.isfile(path):
            raise Problem(f"picture {value['file']} is not in docs/store/img")
        size = os.path.getsize(path)
        if size > MAX_IMAGE:
            raise Problem(f"picture {value['file']} is larger than 8 MB")
        digest = sha256(path)
        # The hash in the address keeps an old copy in a cache from failing the check in the app.
        return {"url": f"{BASE}img/{value['file']}?v={digest[:8]}", "sha256": digest, "size": size, "description": value.get("description", "")}

    def check(self):
        store, games = self.entries()
        errors, seen = [], {}
        for ident, app in ([("store", store)] if store else []) + games:
            found = check_entry(app, is_store=ident == "store")
            if app.get("id") != ident:
                found.append(f"id is {app.get('id')!r}, the file is called {ident}")
            for field in ("packageName", "name"):
                other = seen.setdefault((field, str(app.get(field)).lower()), ident)
                if other != ident:
                    found.append(f"same {field} as {other}")
            for value in [app.get("icon"), app.get("banner")] + app.get("screenshots", []):
                if value:
                    try:
                        self.image(value)
                    except Problem as e:
                        found.append(str(e))
            errors += [f"{ident}: {e}" for e in found]
        if not games:
            errors.append("no games")
        if errors:
            raise Problem("\n".join(errors))
        return store, games

    def public(self, app):
        """The entry as the app gets it: pictures resolved, internal notes left out."""
        app = {k: v for k, v in app.items() if k != "rights"}
        for name in ("icon", "banner"):
            if app.get(name):
                app[name] = self.image(app[name])
        app["screenshots"] = [self.image(s) for s in app.get("screenshots", [])]
        return app


def sign(payload, key):
    with tempfile.NamedTemporaryFile() as f:
        f.write(CONTEXT + payload)
        f.flush()
        r = subprocess.run(["openssl", "dgst", "-sha256", "-sign", os.path.join(KEYS, f"catalog-{key}.pem"), f.name], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if r.returncode:
        raise Problem(f"signing: {r.stderr.decode().strip()}")
    return base64.b64encode(r.stdout).decode()


def app_keys():
    """The public keys the app was built with, from its source, so that this tool checks what phones check."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../app/src/main/kotlin/io/github/mannymor112/store/core/Config.kt")
    with open(path, encoding="utf-8") as f:
        return dict(re.findall(r'"(\w+)" to "([A-Za-z0-9+/=]{80,})"', f.read()))


def open_envelope(data):
    envelope = json.loads(data)
    payload = base64.b64decode(envelope["payload"], validate=True)
    keys = app_keys()
    with tempfile.TemporaryDirectory() as d:
        for s in envelope["signatures"]:
            if s["key"] not in keys:
                continue
            for name, content in (("key", base64.b64decode(keys[s["key"]])), ("sig", base64.b64decode(s["sig"])), ("data", CONTEXT + payload)):
                with open(os.path.join(d, name), "wb") as f:
                    f.write(content)
            run("openssl", "pkey", "-pubin", "-inform", "DER", "-in", f"{d}/key", "-out", f"{d}/pem")
            r = subprocess.run(["openssl", "dgst", "-sha256", "-verify", f"{d}/pem", "-signature", f"{d}/sig", f"{d}/data"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if r.returncode == 0:
                return json.loads(payload)
    raise Problem("no signature that the app would accept")


def cmd_add(site, a):
    path = site.path(a.id)
    if not os.path.exists(path):
        raise Problem(f"write {os.path.relpath(path, site.root)} first (copy store/tools/game.example.json)")
    app = load(path)
    info = inspect(a.apk)
    if a.id != "store" and info["size"] >= LIMIT:
        raise Problem("2 GB or larger: split it and list the parts with --url (see README)")
    errors = check_apk(app, info)
    if errors:
        raise Problem("\n".join(errors))
    old = app.get("release", {})
    same = old.get("sha256") == info["sha256"]
    if not same and old and not a.notes:
        raise Problem("--notes: tell the players what is new")
    app["signers"] = app.get("signers") or info["signers"]
    urls = a.url or ([f["url"] for f in old["files"]] if same else [])
    app["release"] = {
        "versionCode": info["versionCode"], "versionName": info["versionName"],
        "date": old["date"] if same else datetime.date.today().isoformat(),
        "minSdk": info["minSdk"], "abis": info["abis"],
        "files": [{"url": u, "size": s} for u, s in zip(urls, part_sizes(urls, info["size"]))],
        "sha256": info["sha256"], "changelog": a.notes or old.get("changelog", ""), "extraBytes": old.get("extraBytes", app.pop("extraBytes", 0)),
    }
    save(path, app)
    print(f"{app['name']}: {info['versionName']} ({info['versionCode']}), {info['size']} bytes, target API {info['targetSdk']}")
    if info["targetSdk"] < 34:
        print("note: newer Android versions may ask before updating a game with such an old target API")
    if not urls:
        print(f"no address yet: run `store.py upload {a.id} {a.apk}`")


def part_sizes(urls, total):
    if len(urls) <= 1:
        return [total] * len(urls)
    sizes = [head(u)[0] for u in urls]
    if sum(sizes) != total:
        raise Problem(f"the parts have {sum(sizes)} bytes together, the APK has {total}")
    return sizes


def head(url):
    request = urllib.request.Request(url, method="HEAD", headers={"User-Agent": "recomp-store-tool"})
    try:
        with urllib.request.urlopen(request, timeout=30) as r:
            return int(r.headers.get("Content-Length") or -1), r.status
    except urllib.error.HTTPError as e:
        return -1, e.code


def api(method, url, data=None, headers=None):
    token = os.environ.get("GH_TOKEN")
    if not token:
        raise Problem("GH_TOKEN is not set")
    request = urllib.request.Request(url, data=data, method=method, headers={
        "Authorization": f"Bearer {token}", "Accept": "application/vnd.github+json", "User-Agent": "recomp-store-tool", **(headers or {})})
    with urllib.request.urlopen(request, timeout=1800) as r:
        body = r.read()
        return json.loads(body) if body else None


def cmd_upload(site, a):
    path = site.path(a.id)
    app = load(path)
    digest, size = sha256(a.apk), os.path.getsize(a.apk)
    release = app.get("release") or {}
    if release.get("sha256") != digest:
        raise Problem("this is not the APK of the entry: run `store.py add` first")
    tag = a.tag or f"{a.id}-v{release['versionCode']}"
    base = f"https://api.github.com/repos/{REPO}/releases"
    try:
        target = api("GET", f"{base}/tags/{tag}")
    except urllib.error.HTTPError as e:
        if e.code != 404:
            raise
        target = api("POST", base, json.dumps({
            "tag_name": tag, "name": f"{app['name']} {release['versionName']}", "body": release["changelog"], "make_latest": "false"}).encode())
    name = f"{a.id}-{release['versionCode']}.apk"
    asset = next((x for x in target["assets"] if x["name"] == name), None)
    if asset is None:
        with open(a.apk, "rb") as f:
            asset = api("POST", target["upload_url"].split("{")[0] + f"?name={name}", f, {
                "Content-Type": "application/vnd.android.package-archive", "Content-Length": str(size)})
    # GitHub reports the hash of what it stored.
    if asset["size"] != size or asset.get("digest", f"sha256:{digest}") != f"sha256:{digest}":
        raise Problem(f"{name} on GitHub has other content. Published files are never replaced: raise the version code")
    release["files"] = [{"url": asset["browser_download_url"], "size": size}]
    save(path, app)
    print(asset["browser_download_url"])


def cmd_check(site, a):
    store, games = site.check()
    print(f"OK: {len(games)} game(s)" + (", store entry" if store else ""))


def cmd_build(site, a):
    store, games = site.check()
    old = None
    if os.path.exists(site.output):
        with open(site.output, "rb") as f:
            old = open_envelope(f.read())
    catalog = {
        "schema": SCHEMA, "sequence": old["sequence"] + 1 if old else 1,
        "generated": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "store": site.public(store) if store else None, "games": [site.public(g) for _, g in games],
    }
    changes = [k for k in ("store", "games") if not old or old.get(k) != catalog[k]]
    if not changes:
        print("nothing changed")
        return
    for app in ([catalog["store"]] if store else []) + catalog["games"]:
        before = next((x for x in ([old.get("store")] if old and old.get("store") else []) + (old["games"] if old else []) if x["packageName"] == app["packageName"]), None)
        if before:
            if app["release"]["versionCode"] < before["release"]["versionCode"]:
                raise Problem(f"{app['id']}: a lower version than the published one never reaches anybody. Publish a fixed, higher version")
            if app["release"]["versionCode"] == before["release"]["versionCode"] and app["release"]["sha256"] != before["release"]["sha256"]:
                raise Problem(f"{app['id']}: other content under the same version code")
            if not set(app["signers"]) & set(before["signers"]):
                raise Problem(f"{app['id']}: the signer changed; every installed copy would be cut off from updates")
    payload = json.dumps(catalog, ensure_ascii=False, separators=(",", ":")).encode()
    envelope = {"payload": base64.b64encode(payload).decode(), "signatures": [{"key": a.key, "sig": sign(payload, a.key)}]}
    data = json.dumps(envelope)
    open_envelope(data)
    save(site.output, data + "\n")
    print(f"catalog {catalog['sequence']}: {len(games)} game(s), changed: {', '.join(changes)}. Commit and push the site to publish it.")


def cmd_verify(site, a):
    if a.url:
        with urllib.request.urlopen(urllib.request.Request(a.url, headers={"User-Agent": "recomp-store-tool"}), timeout=30) as r:
            data = r.read()
    else:
        with open(site.output, "rb") as f:
            data = f.read()
    catalog = open_envelope(data)
    apps = ([catalog["store"]] if catalog.get("store") else []) + catalog["games"]
    errors = []
    if a.online:
        for app in apps:
            files = app["release"]["files"] + [x for x in [app.get("icon"), app.get("banner")] + app.get("screenshots", []) if x]
            for f in files:
                size, status = head(f["url"])
                if status != 200 or size != f["size"]:
                    errors.append(f"{app['id']}: {f['url']}: HTTP {status}, {size} bytes instead of {f['size']}")
    if errors:
        raise Problem("\n".join(errors))
    print(f"OK: catalog {catalog['sequence']} of {catalog['generated']}: " + ", ".join(f"{x['name']} {x['release']['versionName']}" for x in apps))


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--site", default=os.environ.get("RECOMP_SITE", "~/recomp-games"))
    sub = p.add_subparsers(dest="command", required=True)
    c = sub.add_parser("add"); c.add_argument("id"); c.add_argument("apk"); c.add_argument("--notes", default=""); c.add_argument("--url", action="append")
    c = sub.add_parser("upload"); c.add_argument("id"); c.add_argument("apk"); c.add_argument("--tag")
    sub.add_parser("check")
    c = sub.add_parser("build"); c.add_argument("--key", default="primary", choices=("primary", "backup"))
    c = sub.add_parser("verify"); c.add_argument("--online", action="store_true"); c.add_argument("--url")
    a = p.parse_args(argv)
    try:
        {"add": cmd_add, "upload": cmd_upload, "check": cmd_check, "build": cmd_build, "verify": cmd_verify}[a.command](Site(a.site), a)
    except (Problem, OSError) as e:
        print(f"store.py: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
