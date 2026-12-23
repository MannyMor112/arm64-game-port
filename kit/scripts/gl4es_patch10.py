#!/usr/bin/env python3
"""gl4es 1.1.6 patch 10 (recomp): gl4es_glBlitFramebuffer saves/restores the texture bound on unit 0 as
glstate->texture.bound[ENABLED_TEX2D][0], but the array is bound[unit][target] (state.h). It therefore "restores" an
unrelated (usually empty) binding to unit 0's 2D target after every blit that creates a temporary texture (any blit
from the default framebuffer). Alien Arena binds its distortion texture on unit 0 BEFORE blitting into it, so the
effect then sampled texture 0 -> black squares / black screen at explosions. Use bound[0][ENABLED_TEX2D]."""
import sys
p = sys.argv[1] + "/src/gl/framebuffers.c"; s = open(p).read()
if "recomp patch 10" in s:
    print("gl4es patch 10: already applied"); sys.exit(0)
a = "glstate->texture.bound[ENABLED_TEX2D][0];"
n = s.count(a); assert n == 2, ("anchor", n)
s = s.replace(a, "glstate->texture.bound[0][ENABLED_TEX2D]; /* recomp patch 10 */")
open(p, "w").write(s); print("gl4es patch 10: blit restores unit 0's 2D texture (2 sites)")
