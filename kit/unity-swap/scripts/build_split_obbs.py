#!/usr/bin/env python3
"""Build main+patch OBBs that Unity 2021.3's 32-bit Android player can actually mount.

Rules read out of libunity.so (VerifyAndMountObb / zip::ReadEOCD / AndroidSplitFile):
  * `unity_obb_guid` must be at the OBB zip ROOT and match APK `assets/unity_obb_guid`.
  * The zip reader seeks with a 32-bit signed long -> every OBB must be < 2 GiB.
  * main.<versionCode>.<pkg>.obb and patch.<versionCode>.<pkg>.obb are both mounted.
  * Big *.assets are read as 1 MiB `<name>.splitN` pieces (.resS/.resource stay STORED).

Emits a JSON manifest (sizes, hashes, ranges reusable from an older OBB).
"""
import hashlib, json, os, sys, zipfile

SPLIT = 1 << 20
IN_APK = {"app.info", "boot.config", "globalgamemanagers", "globalgamemanagers.assets",
          "RuntimeInitializeOnLoads.json", "ScriptingAssemblies.json",
          "level0", "level0.resS", "sharedassets0.assets"}
DATA = "assets/bin/Data/"


def info(name, ctype):
    zi = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
    zi.compress_type = ctype
    zi.external_attr = 0o644 << 16
    return zi


def add_file(z, name, path, ctype):
    zi = info(name, ctype)
    zi.file_size = os.path.getsize(path)
    with open(path, "rb") as f, z.open(zi, "w") as o:
        while b := f.read(1 << 22):
            o.write(b)


def add_assets(z, name, path):
    if os.path.getsize(path) <= SPLIT:
        return add_file(z, name, path, zipfile.ZIP_DEFLATED)
    with open(path, "rb") as f:
        i = 0
        while True:
            b = f.read(SPLIT)
            if not b:
                break
            z.writestr(info(f"{name}.split{i}", zipfile.ZIP_DEFLATED), b)
            i += 1


def raw_range(path, member):
    with zipfile.ZipFile(path) as z, open(path, "rb") as f:
        zi = z.getinfo(member)
        assert zi.compress_type == zipfile.ZIP_STORED
        f.seek(zi.header_offset + 26)
        n, e = int.from_bytes(f.read(2), "little"), int.from_bytes(f.read(2), "little")
        return zi.header_offset + 30 + n + e, zi.file_size, zi.CRC


def main():
    data, guid, version, out, old = sys.argv[1:6]
    pkg = "com.draco74.projectdigimon"
    os.makedirs(out, exist_ok=True)
    mainp, patchp = (os.path.join(out, f"{k}.{version}.{pkg}.obb") for k in ("main", "patch"))
    small, assets = [], []
    for dp, dn, fn in os.walk(data):
        dn.sort()
        for n in sorted(fn):
            rel = os.path.relpath(os.path.join(dp, n), data)
            if rel in IN_APK or rel.split(os.sep)[0] in ("Managed", "Resources") \
               or rel in ("resources.assets.resS", "resources.resource"):
                continue
            (assets if n.endswith(".assets") or n.startswith("level") and "." not in n else small).append(rel)
    with zipfile.ZipFile(mainp, "w", allowZip64=False) as z:
        z.writestr(info("unity_obb_guid", zipfile.ZIP_STORED), guid)
        for rel in small:
            if rel.startswith("StreamingAssets" + os.sep):
                name = "assets/" + rel.split(os.sep, 1)[1]
            else:
                name = DATA + rel
            add_file(z, name, os.path.join(data, rel),
                     zipfile.ZIP_STORED if rel.endswith((".resS", ".resource")) else zipfile.ZIP_DEFLATED)
        for rel in assets:
            add_assets(z, DATA + rel, os.path.join(data, rel))
        add_file(z, DATA + "resources.assets.resS", os.path.join(data, "resources.assets.resS"), zipfile.ZIP_STORED)
    with zipfile.ZipFile(patchp, "w", allowZip64=False) as z:
        z.writestr(info("unity_obb_guid", zipfile.ZIP_STORED), guid)
        add_file(z, DATA + "resources.resource", os.path.join(data, "resources.resource"), zipfile.ZIP_STORED)

    manifest = []
    for p, m in ((mainp, "resources.assets.resS"), (patchp, "resources.resource")):
        size = os.path.getsize(p)
        assert size < (1 << 31) - 1, (p, size)
        off, n, crc = raw_range(p, DATA + m)
        ooff, on, ocrc = raw_range(old, DATA + m)
        assert (n, crc) == (on, ocrc), f"{m}: old OBB data differs"
        h = hashlib.sha256()
        with open(p, "rb") as f:
            while b := f.read(1 << 22):
                h.update(b)
        manifest.append(dict(name=os.path.basename(p), size=size, sha256=h.hexdigest(),
                             reuseAt=off, reuseLen=n, oldAt=ooff))
    json.dump(manifest, open(os.path.join(out, "manifest.json"), "w"), indent=1)
    print(json.dumps(manifest, indent=1))


main()
