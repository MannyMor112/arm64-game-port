#!/usr/bin/env python3
"""Patch Unity globalgamemanagers and boot.config for Android OpenGL ES 3.0."""
import argparse
import os
import UnityPy


def patch_globalgamemanagers(ggm_path):
    env = UnityPy.load(ggm_path)
    changed = []
    for obj in env.objects:
        if obj.type.name == "BuildSettings":
            t = obj.read_typetree()
            old = t.get("m_GraphicsAPIs")
            # 11 = OpenGLES3
            t["m_GraphicsAPIs"] = [11]
            obj.save_typetree(t)
            changed.append(f"BuildSettings.m_GraphicsAPIs: {old} -> [11] (OpenGLES3)")
        elif obj.type.name == "PlayerSettings":
            t = obj.read_typetree()
            if "defaultInterfaceOrientation" in t:
                old = t["defaultInterfaceOrientation"]
                t["defaultInterfaceOrientation"] = 3  # LandscapeLeft / Auto-landscape
                changed.append(f"PlayerSettings.defaultInterfaceOrientation: {old} -> 3")
            if "usePlayerLog" in t:
                t["usePlayerLog"] = True
            obj.save_typetree(t)

    sf = list(env.files.values())[0]
    with open(ggm_path, "wb") as f:
        f.write(sf.save())
    for c in changed:
        print("  Patched:", c)


def patch_boot_config(boot_cfg_path):
    lines = []
    if os.path.exists(boot_cfg_path):
        with open(boot_cfg_path, "r", encoding="utf-8", errors="replace") as f:
            lines = [l.strip() for l in f if l.strip()]
    kv = {}
    for l in lines:
        if "=" in l:
            k, v = l.split("=", 1)
            kv[k.strip()] = v.strip()
    kv["wait-for-native-debugger"] = "0"
    kv["hdr-display-enabled"] = "0"
    kv["gfx-enable-gfx-jobs"] = "0"
    kv["gfx-enable-native-gfx-jobs"] = "0"
    with open(boot_cfg_path, "w", encoding="utf-8") as f:
        for k, v in kv.items():
            f.write(f"{k}={v}\n")
    print(f"  Patched: {boot_cfg_path} ({len(kv)} entries)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("data_dir", help="Path to Unity Data directory (containing globalgamemanagers)")
    args = ap.parse_args()
    ggm = os.path.join(args.data_dir, "globalgamemanagers")
    if os.path.exists(ggm):
        patch_globalgamemanagers(ggm)
    boot = os.path.join(args.data_dir, "boot.config")
    patch_boot_config(boot)


if __name__ == "__main__":
    main()
