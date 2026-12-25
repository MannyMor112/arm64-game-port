#!/usr/bin/env python3
"""check_so_symbols.py [--root BIONIC_ROOT] [--extra-dir DIR] [--allow SYMBOL ...] TARGET

Check the dynamic symbols of the native libraries in a finished Android package (or a directory /
list of .so files) against their DT_NEEDED closure and a real Android bionic root.

Catches the class of first-device-build failure where a `-shared` link succeeds with an object file
missing (for example the hidden thread-local x87/register bank `fptop`/`st*`), or where it imports a
symbol that only exists on glibc. bionic resolves every undefined non-weak symbol at dlopen; glibc's
linker and `--allow-shlib-undefined` do not. Always point this at the libraries extracted from the
signed APK (or .aab), not at the build tree (stripping and packaging can change what shipped).

TARGET may be an .apk, an .apk/.aab with module prefixes, a directory containing .so files, or one or
more .so paths. Exit status: 0 if every non-weak undefined symbol resolves, 1 otherwise.
"""
import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

READELF = os.environ.get("READELF", "readelf")


def dynsyms(path):
    """Return (defined_names, undefined[(name, type, bind)], weak_undefined) from .dynsym."""
    out = subprocess.run([READELF, "--dyn-syms", "-W", path],
                         capture_output=True, text=True, check=True).stdout
    defined, undefined, weak = set(), [], []
    # GNU readelf prints IFUNC/GNU_IFUNC types as "<OS specific>: 10" (two fields).
    pat = re.compile(r"^\s*\d+:\s+([0-9a-fA-F]+)\s+(\d+|0x[0-9a-fA-F]+)\s+"
                     r"(<[^>]+>:\s*\d+|\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s*(.*)$")
    for line in out.splitlines():
        m = pat.match(line)
        if not m:
            continue
        _val, _size, typ, bind, _vis, ndx, rest = m.groups()
        if not rest.strip():
            continue
        name = rest.strip().split()[0].split("@")[0]
        if not name:
            continue
        if ndx == "UND":
            (weak if bind == "WEAK" else undefined).append((name, typ, bind))
        else:
            defined.add(name)
    return defined, undefined, weak


def needed(path):
    out = subprocess.run([READELF, "-d", path], capture_output=True, text=True).stdout
    libs = []
    for line in out.splitlines():
        if "(NEEDED)" in line and "[" in line:
            libs.append(line.split("[", 1)[1].split("]", 1)[0])
    return libs


def collect_targets(targets, tmp):
    """Return {basename: path} for the application libraries under test."""
    libs = {}
    for t in targets:
        if os.path.isdir(t):
            for p in sorted(glob.glob(os.path.join(t, "*.so"))):
                libs[os.path.basename(p)] = p
        elif zipfile.is_zipfile(t):
            with zipfile.ZipFile(t) as z:
                for info in z.infolist():
                    name = info.filename
                    for pref in ("base/", "base-master/"):
                        if name.startswith(pref):
                            name = name[len(pref):]
                    if name.startswith("lib/arm64-v8a/") and name.endswith(".so"):
                        out = os.path.join(tmp, os.path.basename(name))
                        with z.open(info) as src, open(out, "wb") as dst:
                            shutil.copyfileobj(src, dst)
                        libs[os.path.basename(name)] = out
        elif os.path.isfile(t):
            libs[os.path.basename(t)] = t
        else:
            sys.exit(f"check_so_symbols: no such target: {t}")
    if not libs:
        sys.exit("check_so_symbols: no arm64-v8a .so libraries found in the target(s)")
    return libs


def find_root_dirs(root, extra):
    dirs = list(extra)
    dirs += [os.path.join(root, "system/lib64")]
    dirs += sorted(glob.glob(os.path.join(root, "apex/*/lib64")))
    dirs += sorted(glob.glob(os.path.join(root, "apex/*/lib64/bionic")))
    return dirs


def find_lib(name, app_libs, root_dirs):
    if name in app_libs:
        return app_libs[name], True
    for d in root_dirs:
        p = os.path.join(d, name)
        # Absolute symlinks inside a staged root point at /apex/...; the real file is in root_dirs.
        if os.path.isfile(p):
            return p, False
    return None, False


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("targets", nargs="+", help="APK/AAB, directory of .so files, or .so files")
    ap.add_argument("--root", default=os.environ.get("AA_BIONIC_ROOT") or os.environ.get("ANDROID_BIONIC_ROOT"),
                    help="Android bionic root (system/lib64 + apex/*/lib64); default $AA_BIONIC_ROOT")
    ap.add_argument("--extra-dir", action="append", default=[],
                    help="extra directory for bundled/system libraries (repeatable)")
    ap.add_argument("--allow", action="append", default=[],
                    help="symbol allowed to remain undefined (repeatable)")
    a = ap.parse_args()
    if not a.root:
        for cand in (os.path.expanduser("~/android/bionic-root"), "/home/opc/android/bionic-root"):
            if os.path.isdir(cand):
                a.root = cand
                break
    if not a.root or not os.path.isdir(a.root):
        sys.exit("check_so_symbols: give --root BIONIC_ROOT (or set AA_BIONIC_ROOT)")

    tmp = tempfile.mkdtemp(prefix="checksyms.")
    try:
        app_libs = collect_targets(a.targets, tmp)
        root_dirs = find_root_dirs(a.root, a.extra_dir)
        allow = set(a.allow)

        # Walk DT_NEEDED closure of the application libraries.
        queue = []
        parsed = {}
        defs = set()
        missing_needed = {}
        for name, path in app_libs.items():
            parsed[path] = name
            d, _, _ = dynsyms(path)
            defs |= d
            for n in needed(path):
                queue.append((n, name))
        seen_needed = set()
        while queue:
            name, by = queue.pop()
            if (name, by) in seen_needed:
                continue
            seen_needed.add((name, by))
            if name in app_libs:
                continue
            path, is_app = find_lib(name, app_libs, root_dirs)
            if not path:
                missing_needed.setdefault(name, set()).add(by)
                continue
            if path not in parsed:
                parsed[path] = name
                d, _, _ = dynsyms(path)
                defs |= d
                for n in needed(path):
                    queue.append((n, name))

        unresolved = []
        weak_count = 0
        for path, libname in sorted(parsed.items(), key=lambda kv: kv[1]):
            if libname not in app_libs:
                continue
            _, undef, weak = dynsyms(path)
            weak_count += len(weak)
            for sym, typ, bind in undef:
                if sym in defs or sym in allow:
                    continue
                unresolved.append((libname, sym, typ, bind))

        print(f"check_so_symbols: {len(app_libs)} app libs, {len(parsed) - len(app_libs)} needed libs parsed, "
              f"{len(defs)} defined symbols, {weak_count} weak undefined")
        for lib in sorted(missing_needed):
            print(f"  MISSING NEEDED {lib} <- {', '.join(sorted(missing_needed[lib]))}")
        for lib, sym, typ, bind in unresolved:
            print(f"  UNRESOLVED {lib}: {sym} ({typ} {bind})")
        if missing_needed or unresolved:
            if unresolved:
                print("  Hint: link with -Wl,--no-undefined so the build fails instead of the phone's dlopen.")
            sys.exit(1)
        print("check_so_symbols: PASS (all non-weak undefined symbols resolve in the package closure)")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    main()
