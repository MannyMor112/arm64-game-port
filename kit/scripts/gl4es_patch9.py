#!/usr/bin/env python3
"""gl4es 1.1.6 patch 9 (recomp): glBlitFramebuffer's temporary source texture gets its filters/wraps through
gl4es_glTexParameteri, which only records them in gl4es' sampler state (applied lazily when a draw "realizes" the
texture). gl4es_blitTexture draws with raw GLES calls, so the GLES texture keeps the default min filter
GL_NEAREST_MIPMAP_LINEAR with only level 0 -> incomplete -> samples black. Every blit from the default framebuffer
was black (Alien Arena bloom input + explosion distortion = black squares/screen). Set the GLES parameters directly
on the (bound) temporary texture right after the copy. Idempotent."""
import sys
p = sys.argv[1] + "/src/gl/framebuffers.c"; s = open(p).read()
if "recomp patch 9" in s:
    print("gl4es patch 9: already applied"); sys.exit(0)
a = "        gl4es_glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, srcX0, srcY0, srcX1-srcX0, srcY1-srcY0, 0);\n"
assert s.count(a) == 1, "anchor"
s = s.replace(a, a + """        { /* recomp patch 9: the GLES texture is bound here (CopyTexImage2D realized it); make it complete now */
            LOAD_GLES(glTexParameteri);
            GLint f = (filter==GL_LINEAR)?GL_LINEAR:GL_NEAREST;
            gles_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
            gles_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
            gles_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gles_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
""")
open(p, "w").write(s); print("gl4es patch 9: blit temp texture complete (direct GLES filters)")
