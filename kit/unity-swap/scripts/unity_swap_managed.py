#!/usr/bin/env python3
"""Swap a Windows Unity player's Managed/ DLLs for the Android + Linux ones.

UnityEngine.*Module.dll differ per platform (conditional icalls) and the class
library differs per OS (Windows mscorlib P/Invokes kernel32/BCrypt/registry).
Game and package assemblies are platform-neutral IL and are kept.
"""
import os, shutil, sys

src, engine, bcl, out = sys.argv[1:5]
os.makedirs(out, exist_ok=True)
for f in os.listdir(out):
    os.remove(os.path.join(out, f))
count = {}
for n in sorted(os.listdir(src)):
    for kind, d in (("android-engine", engine), ("linux-bcl", bcl), ("linux-facade", os.path.join(bcl, "Facades")), ("kept", src)):
        p = os.path.join(d, n)
        if os.path.isfile(p):
            shutil.copyfile(p, os.path.join(out, n))
            count[kind] = count.get(kind, 0) + 1
            break
print("Managed:", count)
