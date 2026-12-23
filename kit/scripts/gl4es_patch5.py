#!/usr/bin/env python3
"""gl4es 1.1.6 patch 5 (recomp): realize_glenv refreshes the fixed-function texture state (fpe_state->texture[i].textype,
texformat, texadjust) from the bound textures only when NO GLSL program is bound. Patch 4's draw-time fragment stage for
vertex-only programs reads exactly that state, so it saw whatever the last fixed-function draw left behind (Alien Arena
lens flares: texture "off" -> untextured additive quads = grey/white squares around every light). Refresh it also when
the bound program is vertex-only (default_fragment). Idempotent. Usage: gl4es_patch5.py SRC_DIR"""
import sys
p = sys.argv[1] + "/src/gl/fpe.c"; s = open(p).read()
if "recomp patch 5" in s:
    print("gl4es patch 5: already applied"); sys.exit(0)
a = "    if(glstate->fpe_bound_changed && !glstate->glsl->program) {"
assert s.count(a) == 1, "anchor"
s = s.replace(a, "    if(glstate->fpe_bound_changed && (!glstate->glsl->program /* recomp patch 5 */\n"
                 "        || (glstate->glsl->glprogram && glstate->glsl->glprogram->default_fragment && glstate->glsl->glprogram->default_need))) {")
open(p, "w").write(s); print("gl4es patch 5: texture state refreshed for vertex-only programs")
