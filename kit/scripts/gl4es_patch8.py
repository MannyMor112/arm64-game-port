#!/usr/bin/env python3
"""gl4es 1.1.6 patch 8 (recomp): GLES2 glCopyTexImage2D fails (GL_INVALID_OPERATION, texture left undefined) when the
requested internal format has components the read framebuffer lacks. gl4es' glBlitFramebuffer asks for GL_RGBA while
EGL window surfaces are typically RGBX (SDL Android: RGBX8888; Mesa surfaceless pbuffer too) -> every screen-to-FBO
blit produced black (Alien Arena bloom + explosion distortion). Use GL_RGB when the read framebuffer has no alpha.
Must run before patch 7 (records fmt). Idempotent."""
import sys
p = sys.argv[1] + "/src/gl/texture_read.c"; s = open(p).read()
if "recomp patch 8" in s:
    print("gl4es patch 8: already applied"); sys.exit(0)
a = "        LOAD_GLES(glCopyTexImage2D);\n        gles_glCopyTexImage2D(target, level, fmt, x, y, width, height, border);\n"
assert s.count(a) == 1, "anchor"
s = s.replace(a, """        { /* recomp patch 8: no alpha in the read framebuffer -> RGBA copy is invalid on GLES2 */
            LOAD_GLES(glGetIntegerv);
            GLint abits = 0; gles_glGetIntegerv(GL_ALPHA_BITS, &abits);
            if (!abits && fmt == GL_RGBA) fmt = GL_RGB;
        }
""" + a)
open(p, "w").write(s); print("gl4es patch 8: RGBA -> RGB copy from alpha-less framebuffers")
