#!/usr/bin/env python3
"""Patch Unity globalgamemanagers and boot.config for Android OpenGL ES 3.0."""
import argparse
import glob
import os
import struct
import UnityPy


def patch_target_platform_android(data_dir):
    """Patch SerializedFile header m_TargetPlatform (e.g. 19=Win64 / 5=Win32) -> 13 (Android) in-place."""
    candidates = (
        [os.path.join(data_dir, "globalgamemanagers"), os.path.join(data_dir, "globalgamemanagers.assets")]
        + glob.glob(os.path.join(data_dir, "level*"))
        + glob.glob(os.path.join(data_dir, "sharedassets*.assets"))
        + glob.glob(os.path.join(data_dir, "resources.assets"))
        + glob.glob(os.path.join(data_dir, "Resources", "*"))
    )
    patched = 0
    for p in sorted(set(candidates)):
        if not os.path.isfile(p) or p.endswith((".resS", ".resource")):
            continue
        with open(p, "r+b") as f:
            hdr = f.read(96)
            if len(hdr) < 64:
                continue
            ver = struct.unpack_from(">I", hdr, 8)[0]
            if ver != 22:
                continue
            nul = hdr.find(b"\x00", 48)
            if nul < 0 or nul + 5 > len(hdr):
                continue
            old_plat = struct.unpack_from("<i", hdr, nul + 1)[0]
            if old_plat in (5, 19):  # StandaloneWindows / StandaloneWindows64
                f.seek(nul + 1)
                f.write(struct.pack("<i", 13))  # BuildTarget.Android = 13
                patched += 1
    print(f"  Patched SerializedFile target_platform -> 13 (Android) in {patched} files")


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

        elif obj.type.name == "GraphicsSettings":
            t = obj.read_typetree()
            for d in t.get("m_ShaderDefinesPerShaderCompiler", []):
                if d["shaderPlatform"] == 4:  # D3D11 -> GLES3x
                    d["shaderPlatform"] = 9
                    changed.append("GraphicsSettings shader defines platform: 4 -> 9")
            obj.save_typetree(t)

    # UnityPy reads unmodified objects lazily from the open file. Serialize fully
    # BEFORE touching the destination: open(path, "wb") first truncates the source
    # and silently writes every unmodified object as 0 bytes.
    sizes = {o.path_id: o.byte_size for o in env.objects}
    data = list(env.files.values())[0].save()
    tmp = ggm_path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    emptied = [o.type.name for o in UnityPy.load(tmp).objects if o.byte_size == 0 and sizes[o.path_id] > 0]
    if emptied:
        os.remove(tmp)
        raise SystemExit(f"refusing to write {ggm_path}: emptied objects {emptied}")
    os.replace(tmp, ggm_path)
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
    patch_target_platform_android(args.data_dir)


if __name__ == "__main__":
    main()
