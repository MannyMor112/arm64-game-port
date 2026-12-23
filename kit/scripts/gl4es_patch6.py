#!/usr/bin/env python3
"""gl4es 1.1.6 patch 6 (recomp): GL_TEXTURE_MAX_LEVEL is stored (texture->max_level) but GLES2 has no such parameter,
and get_texture_min_filter keeps a mipmapped min filter for a texture whose only level is 0. Desktop GL: max level 0
makes level 0 alone a complete texture; GLES2: the texture is incomplete and samples black (0,0,0,1).
Alien Arena's post-process textures (R_Postprocess_AllocFBOTexture: MAX_LEVEL 0, default min filter
GL_NEAREST_MIPMAP_LINEAR) -> explosion "heat wave" distortion drew black squares / a black screen.
Fix: when max_level == 0 (and base_level <= 0) drop the mipmap part of the min filter. Idempotent."""
import sys
p = sys.argv[1] + "/src/gl/texture_params.c"; s = open(p).read()
if "recomp patch 6" in s:
    print("gl4es patch 6: already applied"); sys.exit(0)
a = "    || (texture->compressed && (texture->mipmap_auto==0))) {"
assert s.count(a) == 1, "anchor"
s = s.replace(a, "    || (texture->compressed && (texture->mipmap_auto==0))\n"
                 "    || (texture->max_level==0 && texture->base_level<=0)) { /* recomp patch 6 */")
open(p, "w").write(s); print("gl4es patch 6: MAX_LEVEL 0 -> non-mipmap min filter")
