#!/usr/bin/env python3
"""gl4es 1.1.6 patch 11 (recomp): realize_textures(drawing) calls glGenerateMipmap the first time a texture whose min
filter is mipmapped is used, also when the application set GL_TEXTURE_MAX_LEVEL = 0 (no mipmaps wanted). For a texture
that is attached to a framebuffer object this reallocates the storage in the middle of the first blit into it: the
blit's result stays in the old storage and the first use samples black (Alien Arena: one black square at the first
explosion of a session; Mesa llvmpipe GLES2). Skip mipmap generation when MAX_LEVEL is 0 (patch 6 already picks a
non-mipmapped GLES filter for these textures). Idempotent."""
import sys
p = sys.argv[1] + "/src/gl/texture_params.c"; s = open(p).read()
if "recomp patch 11" in s:
    print("gl4es patch 11: already applied"); sys.exit(0)
a = "            if(tex->mipmap_need && !tex->mipmap_done) {\n                if(!tex->mipmap_auto) {\n"
assert s.count(a) == 1, "anchor"
s = s.replace(a, "            if(tex->mipmap_need && !tex->mipmap_done) {\n"
                 "                if(!tex->mipmap_auto && !(tex->max_level==0 && tex->base_level<=0)) { /* recomp patch 11 */\n")
open(p, "w").write(s); print("gl4es patch 11: no glGenerateMipmap for MAX_LEVEL 0 textures")
