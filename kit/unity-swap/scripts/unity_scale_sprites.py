#!/usr/bin/env python3
"""Rescale Sprite objects whose textures were shrunk by unity_transcode_textures.py --max-dim.

Sprite rects are in texture pixels, so shrinking a texture without touching its sprites makes every
rect point past the edge (smeared / repeated / cropped UI). Same thing Unity's importer does for Max Size:
scale the rects and pixelsPerUnit, leave the mesh (world units) alone. All fields are fixed-size floats,
so objects are patched in place and a delta update stays small. Always computed from the ORIGINAL file: safe to rerun.
usage: unity_scale_sprites.py ORIGINAL.assets TARGET.assets
"""
import sys, UnityPy

orig, target = sys.argv[1:3]
O = {o.path_id: o for o in UnityPy.load(orig).objects}
env = UnityPy.load(target); N = {o.path_id: o for o in env.objects if o.type.name in ("Sprite", "Texture2D")}
size = {}
def dims(pid):
    if pid not in size:
        a, b = O[pid].read_typetree(), N[pid].read_typetree()
        size[pid] = (a["m_Width"], a["m_Height"], b["m_Width"], b["m_Height"])
    return size[pid]

patches = []; n = 0
for pid, o in O.items():
    if o.type.name != "Sprite": continue
    n += 1; t = o.read_typetree(); rd = t["m_RD"]; ref = rd["texture"]
    assert ref["m_FileID"] == 0 and rd["alphaTexture"]["m_PathID"] == 0 and not rd["secondaryTextures"], t["m_Name"]
    if not ref["m_PathID"]: continue
    w, h, nw, nh = dims(ref["m_PathID"]); sx, sy = nw / w, nh / h
    for r in (t["m_Rect"], rd["textureRect"]):
        r["x"] *= sx; r["width"] *= sx; r["y"] *= sy; r["height"] *= sy
    for v in (rd["textureRectOffset"], t["m_Offset"]): v["x"] *= sx; v["y"] *= sy
    if rd["atlasRectOffset"]["x"] != -1: rd["atlasRectOffset"]["x"] *= sx; rd["atlasRectOffset"]["y"] *= sy
    b = t["m_Border"]; b["x"] *= sx; b["z"] *= sx; b["y"] *= sy; b["w"] *= sy        # left, bottom, right, top
    u = rd["uvTransform"]; u["x"] *= sx; u["y"] *= sx; u["z"] *= sy; u["w"] *= sy    # x: ppu, offset  y: ppu, offset
    t["m_PixelsToUnits"] *= sx
    dst = N[pid]; at, ln = dst.byte_start, dst.byte_size; cur = dst.get_raw_data(); new = dst.save_typetree(t)
    assert len(new) == ln, (t["m_Name"], ln, len(new))
    if new != cur: patches.append((at, new))
del env, N
with open(target, "r+b") as f:
    for at, b in patches: f.seek(at); f.write(b)
print(target, "sprites", n, "rescaled", len(patches), "span MB", (max(p[0] for p in patches) - min(p[0] for p in patches)) / 1e6 if patches else 0)
