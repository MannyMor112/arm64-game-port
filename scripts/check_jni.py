#!/usr/bin/env python3
"""check_jni.py LIBDIR JAVA_DIR... [--allow Class.method ...] - every `native` method declared in the APK's Java
sources must be exported as Java_<pkg>_<Class>_<method> by some .so in LIBDIR (WZ build 2: SDL's HIDDeviceManager
natives were missing from a no-JVM SDL build -> UnsatisfiedLinkError on the device). Exit 1 on any missing."""
import glob, os, re, subprocess, sys
args = sys.argv[1:]
allow = set()
if "--allow" in args:
    i = args.index("--allow"); allow = set(args[i + 1:]); args = args[:i]
libdir, srcdirs = args[0], args[1:]
syms = set()
for so in glob.glob(os.path.join(libdir, "*.so")):
    out = subprocess.run(["nm", "-D", "--defined-only", so], capture_output=True, text=True).stdout
    syms |= set(re.findall(r"\b(Java_\w+)", out))
missing, n = [], 0
for d in srcdirs:
    for f in glob.glob(os.path.join(d, "**", "*.java"), recursive=True):
        raw = open(f, encoding="utf-8", errors="replace").read()
        pkg = re.search(r"^\s*package\s+([\w.]+);", raw, re.M).group(1).replace(".", "_")
        # drop comments, string and char literals (keep offsets: replace with spaces)
        src = re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
                     lambda m: " " * len(m.group(0)), raw, flags=re.S)
        # class body spans by brace matching; JNI name uses the top-level class, Outer$Inner -> Outer_00024Inner
        spans = []
        for m in re.finditer(r"\b(?:class|interface|enum)\s+(\w+)[^{;]*\{", src):
            depth, i = 1, m.end()
            while depth and i < len(src):
                depth += {"{": 1, "}": -1}.get(src[i], 0); i += 1
            spans.append((m.start(), i, m.group(1)))
        for m in re.finditer(r"\bnative\s+[\w<>\[\], ]+?\s+(\w+)\s*\(", src):
            enclosing = sorted([sp for sp in spans if sp[0] < m.start() < sp[1]], key=lambda sp: sp[0])
            if not enclosing: continue
            cls = "_00024".join(sp[2] for sp in enclosing)
            n += 1
            if f"Java_{pkg}_{cls}_{m.group(1)}" not in syms and f"{enclosing[-1][2]}.{m.group(1)}" not in allow:
                missing.append(f"{cls}.{m.group(1)}")
print(f"check_jni: {n} native methods, {len(syms)} exported Java_ symbols, missing={missing}, allowed={sorted(allow)}")
sys.exit(1 if missing else 0)
