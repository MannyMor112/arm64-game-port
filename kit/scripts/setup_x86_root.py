#!/usr/bin/env python3
"""Build a Debian bookworm amd64 sysroot under build/x86-root/ from build/debian-bookworm-Packages.xz.
Resolves transitive Depends for warzone2100 + SDL2 + Mesa GLES/GL software rendering + apitrace.
Idempotent and resumable (caches .deb files in build/x86-debs/).
"""
import collections
import lzma
import os
import re
import subprocess
import sys
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from portconf import BUILD, X86_ROOT  # noqa: E402

PKG_XZ = os.path.join(BUILD, "debian-bookworm-Packages.xz")
DEB_CACHE = os.path.join(BUILD, "x86-debs")
MIRROR = "https://deb.debian.org/debian/"

SEED_PACKAGES = [
    "warzone2100",
    "libsdl2-2.0-0",
    "libgl1",
    "libegl1",
    "libgles2",
    "libgl1-mesa-dri",
    "libegl-mesa0",
    "libglx-mesa0",
    "libglapi-mesa",
    "libvulkan1",
    "apitrace-tracers",
    "apitrace",
    "libc-bin",
]

# Preferred providers when a dependency lists a virtual package or alternative
PREFERRED_VIRTUAL = {
    "debconf-2.0": "debconf",
    "awk": "mawk",
    "perl-api-5.36.0": "perl-base",
    "libgl1-mesa-glx": "libgl1",
    "libudev1": "libudev1",
    "default-dbus-session-browser": None,
    "dbus-session-bus": None,
    "oss-compat": None,
    "xfonts-utils": None,
    "python3:any": None,
    "python3-minimal:any": None,
}

# Packages we do not need in a headless/SDL qemu-user sysroot (pull systemd/udev/dbus/gtk/python trees)
SKIP_PACKAGES = {
    "warzone2100",        # we already run originals/extracted/usr/games/warzone2100
    "warzone2100-data",   # extracted under originals/extracted
    "warzone2100-music",
    "sensible-utils",
    "xdg-utils",
    "shared-mime-info",
    "fonts-dejavu-core",
    "fontconfig-config",
    "libfontconfig1",     # let's check if wz or mesa needs it; wait - keep fontconfig if depended by cairo/etc!
}
# Actually keep fontconfig/libfontconfig1 in case pango/harfbuzz/mesa/apitrace needs them; only skip giant non-lib leaves.
SKIP_PACKAGES = {
    "warzone2100",
    "warzone2100-data",
    "warzone2100-music",
    "debconf",
    "perl-base",
    "perl",
    "python3",
    "python3-minimal",
    "libpython3-stdlib",
    "dpkg",
    "systemd",
    "udev",
    "dbus",
    "dmsetup",
    "kbd",
    "init-system-helpers",
    "base-files",
    "base-passwd",
    "bash",
    "dash",
    "coreutils",
    "grep",
    "sed",
    "tar",
    "gzip",
    "xz-utils",
    "findutils",
    "diffutils",
    "procps",
    "adduser",
    "passwd",
    "login",
    "xdg-utils",
    "libgtk-3-0",
    "libqt5widgets5",
    "libqt5gui5",
    "libqt5core5a",
}


def parse_packages(path):
    pkgs = {}
    provides = collections.defaultdict(list)
    cur = {}
    with lzma.open(path, "rt", encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.rstrip("\n")
            if not line:
                name = cur.get("Package")
                if name:
                    pkgs[name] = cur
                    for p in cur.get("Provides", "").split(","):
                        pn = p.strip().split(" ")[0].split(":")[0]
                        if pn:
                            provides[pn].append(name)
                cur = {}
            elif not line.startswith(" ") and ":" in line:
                k, v = line.split(":", 1)
                cur[k.strip()] = v.strip()
        if cur.get("Package"):
            pkgs[cur["Package"]] = cur
    return pkgs, provides


def split_deps(dep_str):
    if not dep_str:
        return []
    out = []
    for item in dep_str.split(","):
        alts = []
        for alt in item.split("|"):
            name = alt.strip().split(" ")[0].split(":")[0]
            if name:
                alts.append(name)
        if alts:
            out.append(alts)
    return out


def extract_deb(deb_path, dst_dir):
    t_out = subprocess.check_output(["ar", "t", deb_path], text=True)
    member = next((ln.strip() for ln in t_out.splitlines() if ln.strip().startswith("data.tar.")), None)
    if not member:
        raise RuntimeError(f"No data.tar.* in {deb_path}")
    ar_p = subprocess.Popen(["ar", "p", deb_path, member], stdout=subprocess.PIPE)
    if member.endswith(".xz"):
        tar_p = subprocess.Popen(["tar", "-xJf", "-", "-C", dst_dir, "--keep-directory-symlink"], stdin=ar_p.stdout)
    elif member.endswith(".zst"):
        z_p = subprocess.Popen(["zstd", "-dc"], stdin=ar_p.stdout, stdout=subprocess.PIPE)
        ar_p.stdout.close()
        tar_p = subprocess.Popen(["tar", "-xf", "-", "-C", dst_dir, "--keep-directory-symlink"], stdin=z_p.stdout)
        z_p.stdout.close()
        rc_z = z_p.wait()
        rc_t = tar_p.wait()
        rc_a = ar_p.wait()
        if rc_a or rc_z or rc_t:
            raise RuntimeError(f"extract failed {deb_path}: {rc_a}/{rc_z}/{rc_t}")
        return
    elif member.endswith(".gz"):
        tar_p = subprocess.Popen(["tar", "-xzf", "-", "-C", dst_dir, "--keep-directory-symlink"], stdin=ar_p.stdout)
    else:
        tar_p = subprocess.Popen(["tar", "-xf", "-", "-C", dst_dir, "--keep-directory-symlink"], stdin=ar_p.stdout)
    ar_p.stdout.close()
    rc_t = tar_p.wait()
    rc_a = ar_p.wait()
    if rc_a or rc_t:
        raise RuntimeError(f"extract failed {deb_path}: {rc_a}/{rc_t}")


def main():
    os.makedirs(DEB_CACHE, exist_ok=True)
    os.makedirs(X86_ROOT, exist_ok=True)
    # Pre-create merged-usr layout symlinks so tar --keep-directory-symlink preserves /lib -> usr/lib etc.
    for sub in ("usr/lib/x86_64-linux-gnu", "usr/bin", "usr/sbin", "usr/lib64"):
        os.makedirs(os.path.join(X86_ROOT, sub), exist_ok=True)
    for lnk, tgt in (("lib", "usr/lib"), ("lib64", "usr/lib64"), ("bin", "usr/bin"), ("sbin", "usr/sbin")):
        p = os.path.join(X86_ROOT, lnk)
        if not os.path.lexists(p):
            os.symlink(tgt, p)

    print("[setup_x86_root] parsing Packages.xz...", flush=True)
    pkgs, provides = parse_packages(PKG_XZ)

    chosen = set()
    q = collections.deque(SEED_PACKAGES)
    # Always resolve warzone2100's Depends directly without extracting warzone2100 itself
    for alt in split_deps(pkgs["warzone2100"].get("Depends", "")):
        for a in alt:
            if a not in SKIP_PACKAGES:
                q.append(a)
                break

    while q:
        name = q.popleft()
        if name in SKIP_PACKAGES or name in chosen:
            continue
        if name in PREFERRED_VIRTUAL:
            pref = PREFERRED_VIRTUAL[name]
            if pref is None:
                continue
            name = pref
        if name not in pkgs:
            cands = [c for c in provides.get(name, []) if c not in SKIP_PACKAGES]
            if not cands:
                continue
            name = cands[0]
        if name in chosen or name in SKIP_PACKAGES:
            continue
        chosen.add(name)
        info = pkgs[name]
        for field in ("Pre-Depends", "Depends"):
            for alts in split_deps(info.get(field, "")):
                if any(a in chosen for a in alts):
                    continue
                picked = None
                for a in alts:
                    if a in SKIP_PACKAGES:
                        continue
                    if a in pkgs:
                        picked = a
                        break
                    if a in PREFERRED_VIRTUAL:
                        if PREFERRED_VIRTUAL[a] is not None:
                            picked = PREFERRED_VIRTUAL[a]
                        break
                    vc = [c for c in provides.get(a, []) if c not in SKIP_PACKAGES]
                    if vc:
                        picked = vc[0]
                        break
                if picked and picked not in chosen:
                    q.append(picked)

    print(f"[setup_x86_root] resolved {len(chosen)} packages", flush=True)
    stamp_dir = os.path.join(X86_ROOT, ".stamps")
    os.makedirs(stamp_dir, exist_ok=True)
    for name in sorted(chosen):
        info = pkgs[name]
        fn = info["Filename"]
        deb_dst = os.path.join(DEB_CACHE, os.path.basename(fn))
        sz = int(info["Size"])
        if not os.path.exists(deb_dst) or os.path.getsize(deb_dst) != sz:
            url = MIRROR + fn
            print(f"[dl] {name} ({sz // 1024} KiB)", flush=True)
            urllib.request.urlretrieve(url, deb_dst + ".part")
            os.replace(deb_dst + ".part", deb_dst)
        stamp = os.path.join(stamp_dir, name)
        if not os.path.exists(stamp):
            extract_deb(deb_dst, X86_ROOT)
            open(stamp, "w").close()

    # Convert any absolute symlinks (e.g. /lib/x86_64-linux-gnu/ld-linux-x86-64.so.2, /etc/fonts/conf.d/*)
    # to relative symlinks so qemu-x86_64-static -L resolves them inside X86_ROOT.
    fixed_links = 0
    for dirpath, dirnames, filenames in os.walk(X86_ROOT):
        for n in dirnames + filenames:
            p = os.path.join(dirpath, n)
            if os.path.islink(p):
                t = os.readlink(p)
                if t.startswith("/"):
                    target_in_root = os.path.join(X86_ROOT, t.lstrip("/"))
                    rel = os.path.relpath(target_in_root, dirpath)
                    os.unlink(p)
                    os.symlink(rel, p)
                    fixed_links += 1

    print(f"[setup_x86_root] done. fixed_abs_symlinks={fixed_links}, "
          f"ld-linux exists={os.path.exists(os.path.join(X86_ROOT, 'lib64/ld-linux-x86-64.so.2'))}")


if __name__ == "__main__":
    main()
