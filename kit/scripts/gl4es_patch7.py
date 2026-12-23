#!/usr/bin/env python3
"""gl4es 1.1.6 patch 7 (recomp): gl4es_glCopyTexImage2D's direct path (gles_glCopyTexImage2D) defines a new texture
image but never updates gl4es' bookkeeping (width/height/nwidth/nheight/valid/format), unlike its glTexImage2D path.
glBlitFramebuffer from the default framebuffer creates a temporary texture that way and then reads tex->nwidth/nheight
= 0 -> texture coordinates divided by 0 -> black. Alien Arena: every screen-to-FBO blit (bloom each frame; the
explosion "heat wave" distortion = black squares / black screen). Record the level-0 size like glTexImage2D does."""
import sys
p = sys.argv[1] + "/src/gl/texture_read.c"; s = open(p).read()
if "recomp patch 7" in s:
    print("gl4es patch 7: already applied"); sys.exit(0)
a = "        LOAD_GLES(glCopyTexImage2D);\n        gles_glCopyTexImage2D(target, level, fmt, x, y, width, height, border);\n"
assert s.count(a) == 1, "anchor"
s = s.replace(a, a + """        if (level == 0) { /* recomp patch 7: same level-0 bookkeeping as glTexImage2D */
            bound->width = bound->nwidth = width;
            bound->height = bound->nheight = height;
            bound->adjust = 0; bound->adjustxy[0] = bound->adjustxy[1] = 1.0f;
            bound->npot = ((width & (width - 1)) || (height & (height - 1)));
            bound->format = bound->inter_format = fmt;
            bound->type = bound->inter_type = GL_UNSIGNED_BYTE;
            bound->fpe_format = (fmt == GL_RGB) ? FPE_TEX_RGB : FPE_TEX_RGBA;
            bound->compressed = 0;
            bound->valid = 1;
        }
""")
open(p, "w").write(s); print("gl4es patch 7: glCopyTexImage2D direct path records the texture size")
