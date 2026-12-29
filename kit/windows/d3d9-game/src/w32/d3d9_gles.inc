/* d3d9_gles.inc - GLES 3.0 rendering backend for the FC3 D3D9 shim (included at the end of d3d9.c).
 * Adapted from the Warzone/SS2 D3D9->GLES reference (d3d9_gles.inc + d3d9_glsl.c) onto the FC3 Obj storage model.
 * Offscreen EGL surfaceless framebuffer; Present optionally dumps a PPM frame (FC3_GL_DUMP=<frame>). */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <pthread.h>
#include "d3d9_glsl.h"
#ifdef __ANDROID__
#include <SDL.h>
static SDL_Window *g_sdl_window;
static SDL_GLContext g_sdl_ctx;
#endif

#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif

static struct {
    int active, inited, s3tc;
    EGLDisplay display;
    EGLContext context;
    EGLSurface surface;
    GLuint fbo, color, depth, target_fbo, read_fbo, vao, samplers[16];
    GLuint cur_program;
    uint32_t attribs;       /* enabled vertex attributes */
    int points;
    int depth_bound;
    uint32_t depth_surf;    /* current depth-stencil surface Obj or 0 */
    uint32_t target_surf;   /* 0 or g_backbuffer = main fbo; else render-target surface Obj */
    uint8_t *scratch;
    size_t scratch_size;
    uint32_t draws, present_count;
    int dump_frame;
    int dump_list[16], ndump, dump_parsed;
    unsigned errors;
    uint32_t st_draw_main, st_draw_off, st_clear, last_clear, last_clear_flags, st_draw_fail, st_rt_switches;
} gl = { .dump_frame = -1 };

static int trace_wanted = -2;
static int gles_trace(void) {
    if (trace_wanted == -2) {
        const char *e = getenv("FC3_GL_TRACE");
        trace_wanted = (e && *e) ? atoi(e) : 0;
    }
    return trace_wanted > 0 && (int)gl.present_count == trace_wanted;
}
static char gles_vtext[1 << 17], gles_ptext[1 << 17];
static unsigned long gles_tid(void) { return (unsigned long)pthread_self(); }
static __thread int gles_tls_bound;
static void gles_make_current(void) {
    if (!gl.active || gles_tls_bound) return;
#ifdef __ANDROID__
    if (SDL_GL_GetCurrentContext() != g_sdl_ctx) SDL_GL_MakeCurrent(g_sdl_window, g_sdl_ctx);
#else
    if (eglGetCurrentContext() != gl.context) eglMakeCurrent(gl.display, gl.surface, gl.surface, gl.context);
#endif
    gles_tls_bound = 1;
    { static int n; if (n++ < 6) w32_log("GLES: made current tid=%lu", gles_tid()); }
}
#include "d3d9_mt.inc"
static int gles_log_once(const char *what, unsigned value) {
    static char seen[64][56];
    static unsigned count;
    char line[56];
    snprintf(line, sizeof(line), "%s %#x", what, value);
    for (unsigned i = 0; i < count; ++i)
        if (!strcmp(seen[i], line)) return 0;
    if (count < 64) snprintf(seen[count++], sizeof(seen[0]), "%s", line);
    w32_log("GLES: %s", line);
    return 0;
}

/* what a frame costs, for the PERF lines in the log */
static struct { uint32_t draws, puts, put_kb, subs, sub_kb, moves, stalls, consts, texs, slow; int64_t swap_ns, pace_ns, worst_ns, gpu_ns, gpu_n; } gst;
static int gles_safe(void) { static int v = -1; if (v < 0) { const char *e = getenv("W32_SAFE"); v = e && *e == '1'; } return v; }

/* ---- state cache ---- */
/* Every draw applies the whole Direct3D state. These wrappers drop the calls that change nothing; the names below replace the GL
 * functions in the rest of this file, so nothing can bypass the cache. gc_reset() forgets everything (new context). */
static struct { uint32_t v[48][5]; uint8_t known[48]; GLuint tex[16][3], vao, sampler[16][6]; uint8_t tex_known[16][3]; int unit; } gc;
static void gc_reset(void) { memset(&gc, 0, sizeof gc); gc.unit = -1; gl.cur_program = 0; }
static int gc_same(int slot, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) {
    uint32_t n[5] = {a, b, c, d, e};
    if (gc.known[slot] && !memcmp(gc.v[slot], n, sizeof n)) return 1;
    memcpy(gc.v[slot], n, sizeof n); gc.known[slot] = 1; return 0;
}
static uint32_t gc_f(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
enum { GC_VP, GC_RANGE, GC_MASK, GC_DMASK, GC_DFUNC, GC_FRONT, GC_CULL, GC_BF, GC_BE, GC_BCOL, GC_SCISSOR, GC_SFUNC_F, GC_SFUNC_B, GC_SOP_F, GC_SOP_B,
       GC_SMASK, GC_OFFSET, GC_CCOL, GC_CDEPTH, GC_CSTENCIL, GC_CAP0 };
static int gc_cap(GLenum c) {
    switch (c) { case GL_DEPTH_TEST: return 0; case GL_CULL_FACE: return 1; case GL_BLEND: return 2; case GL_SCISSOR_TEST: return 3;
                 case GL_STENCIL_TEST: return 4; case GL_POLYGON_OFFSET_FILL: return 5; default: return 6; }
}
static void gc_enable(GLenum c, int on) { if (!gc_same(GC_CAP0 + gc_cap(c), c, (uint32_t)on, 0, 0, 0)) { if (on) (glEnable)(c); else (glDisable)(c); } }
#define glEnable(c) gc_enable(c, 1)
#define glDisable(c) gc_enable(c, 0)
#define GC1(slot, call, a, b, c, d, e) do { if (!gc_same(slot, a, b, c, d, e)) call; } while (0)
#define glViewport(x, y, w, h) GC1(GC_VP, (glViewport)(x, y, w, h), (uint32_t)(x), (uint32_t)(y), (uint32_t)(w), (uint32_t)(h), 0)
#define glDepthRangef(a, b) GC1(GC_RANGE, (glDepthRangef)(a, b), gc_f(a), gc_f(b), 0, 0, 0)
#define glColorMask(a, b, c, d) GC1(GC_MASK, (glColorMask)(a, b, c, d), (a) != 0, (b) != 0, (c) != 0, (d) != 0, 0)
#define glDepthMask(a) GC1(GC_DMASK, (glDepthMask)(a), (a) != 0, 0, 0, 0, 0)
#define glDepthFunc(a) GC1(GC_DFUNC, (glDepthFunc)(a), a, 0, 0, 0, 0)
#define glFrontFace(a) GC1(GC_FRONT, (glFrontFace)(a), a, 0, 0, 0, 0)
#define glCullFace(a) GC1(GC_CULL, (glCullFace)(a), a, 0, 0, 0, 0)
#define glBlendFuncSeparate(a, b, c, d) GC1(GC_BF, (glBlendFuncSeparate)(a, b, c, d), a, b, c, d, 0)
#define glBlendFunc(a, b) glBlendFuncSeparate(a, b, a, b)
#define glBlendEquationSeparate(a, b) GC1(GC_BE, (glBlendEquationSeparate)(a, b), a, b, 0, 0, 0)
#define glBlendEquation(a) glBlendEquationSeparate(a, a)
#define glBlendColor(a, b, c, d) GC1(GC_BCOL, (glBlendColor)(a, b, c, d), gc_f(a), gc_f(b), gc_f(c), gc_f(d), 0)
#define glScissor(x, y, w, h) GC1(GC_SCISSOR, (glScissor)(x, y, w, h), (uint32_t)(x), (uint32_t)(y), (uint32_t)(w), (uint32_t)(h), 0)
#define glStencilFuncSeparate(f, a, b, c) GC1((f) == GL_FRONT ? GC_SFUNC_F : GC_SFUNC_B, (glStencilFuncSeparate)(f, a, b, c), a, (uint32_t)(b), c, 0, 0)
#define glStencilOpSeparate(f, a, b, c) GC1((f) == GL_FRONT ? GC_SOP_F : GC_SOP_B, (glStencilOpSeparate)(f, a, b, c), a, b, c, 0, 0)
#define glStencilMask(a) GC1(GC_SMASK, (glStencilMask)(a), a, 0, 0, 0, 0)
#define glPolygonOffset(a, b) GC1(GC_OFFSET, (glPolygonOffset)(a, b), gc_f(a), gc_f(b), 0, 0, 0)
#define glClearColor(a, b, c, d) GC1(GC_CCOL, (glClearColor)(a, b, c, d), gc_f(a), gc_f(b), gc_f(c), gc_f(d), 0)
#define glClearDepthf(a) GC1(GC_CDEPTH, (glClearDepthf)(a), gc_f(a), 0, 0, 0, 0)
#define glClearStencil(a) GC1(GC_CSTENCIL, (glClearStencil)(a), (uint32_t)(a), 0, 0, 0, 0)
static void gc_active(GLenum u) { if (gc.unit != (int)(u - GL_TEXTURE0)) { gc.unit = (int)(u - GL_TEXTURE0); (glActiveTexture)(u); } }
#define glActiveTexture(u) gc_active(u)
static int gc_target(GLenum t) { return t == GL_TEXTURE_2D ? 0 : t == GL_TEXTURE_CUBE_MAP ? 1 : 2; }
static void gc_bind_texture(GLenum t, GLuint n) {
    int k = gc_target(t), u = gc.unit;
    if (u < 0) { (glBindTexture)(t, n); return; }
    if (gc.tex_known[u][k] && gc.tex[u][k] == n) return;
    gc.tex[u][k] = n; gc.tex_known[u][k] = 1; (glBindTexture)(t, n);
}
#define glBindTexture(t, n) gc_bind_texture(t, n)
static void gc_delete_textures(int n, const GLuint *names) {   /* deleting unbinds, and the name can come back for another texture */
    for (int i = 0; i < n; i++) for (int u = 0; u < 16; u++) for (int k = 0; k < 3; k++) if (gc.tex[u][k] == names[i]) gc.tex_known[u][k] = 0;
    (glDeleteTextures)(n, names);
}
#define glDeleteTextures(n, p) gc_delete_textures(n, p)
static void gc_vao(GLuint n) { if (gc.vao != n) { gc.vao = n; (glBindVertexArray)(n); } }
#define glBindVertexArray(n) gc_vao(n)

/* ---- DXT decode ---- */
static uint32_t unpack565(unsigned v) {
    unsigned r = v >> 11, g = (v >> 5) & 63, b = v & 31;
    return ((r * 8 + r / 4) << 16) | ((g * 4 + g / 16) << 8) | (b * 8 + b / 4);
}
static uint32_t mix_rgb(uint32_t a, uint32_t b, unsigned n) {
    uint32_t r = 0;
    for (unsigned sh = 0; sh < 24; sh += 8)
        r |= ((((a >> sh) & 255) * (n - 1) + ((b >> sh) & 255)) / n) << sh;
    return r;
}
static void decode_block(const uint8_t *p, uint32_t format, uint32_t *out) {
    uint64_t alpha = 0;
    int bc1 = format == 0x31545844u;
    if (!bc1) { memcpy(&alpha, p, 8); p += 8; }
    uint16_t a, b; uint32_t sel;
    memcpy(&a, p, 2); memcpy(&b, p + 2, 2); memcpy(&sel, p + 4, 4);
    uint32_t color[4] = {unpack565(a), unpack565(b)};
    int transparent = bc1 && a <= b;
    color[2] = mix_rgb(color[0], color[1], transparent ? 2 : 3);
    color[3] = transparent ? 0 : mix_rgb(color[1], color[0], 3);
    unsigned table[8] = {(unsigned)(alpha & 255), (unsigned)((alpha >> 8) & 255), 0, 0, 0, 0, 0, 255};
    unsigned n = table[0] > table[1] ? 7 : 5;
    for (unsigned i = 1; i < n; i++) table[i + 1] = ((n - i) * table[0] + i * table[1]) / n;
    for (unsigned i = 0; i < 16; i++) {
        unsigned index = (sel >> (2 * i)) & 3;
        unsigned opacity = transparent && index == 3 ? 0 : 255;
        if (format == 0x33545844u || format == 0x32545844u) opacity = ((alpha >> (4 * i)) & 15) * 17;
        if (format == 0x35545844u || format == 0x34545844u) opacity = table[(alpha >> (16 + 3 * i)) & 7];
        out[i] = color[index] | (opacity << 24);
    }
}
static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static uint32_t channel(float x) { return (uint32_t)(clamp01(x) * 255.f + 0.5f); }
static void rgba_bytes(uint8_t *o, uint32_t argb) {
    o[0] = (uint8_t)(argb >> 16); o[1] = (uint8_t)(argb >> 8); o[2] = (uint8_t)argb; o[3] = (uint8_t)(argb >> 24);
}
static uint32_t mip_dim(uint32_t d, unsigned level) {
    uint32_t v = d ? d : 1;
    for (unsigned i = 0; i < level && v > 1; i++) v >>= 1;
    return v ? v : 1;
}
static uint8_t *gles_scratch(size_t size) {
    if (size > gl.scratch_size) {
        free(gl.scratch);
        gl.scratch = malloc(size);
        gl.scratch_size = gl.scratch ? size : 0;
    }
    return gl.scratch;
}

/* ---- init / resize ---- */
static GLuint g_query;
static void gles_gpu_init(const char *ext) { if (ext && strstr(ext, "GL_EXT_disjoint_timer_query")) glGenQueries(1, &g_query); }
static void gles_storage_init(const char *ext);
static int gles_init(int w, int h) {
    if (gl.inited) return gl.active;
    gl.inited = 1;
    const char *disable = getenv("FC3_GLES");
    if (disable && !strcmp(disable, "0")) return 0;
#ifdef __ANDROID__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) { w32_log("GLES: SDL_Init failed: %s", SDL_GetError()); return 0; }
    g_sdl_window = SDL_CreateWindow("game", 0, 0, w, h, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN);
    if (!g_sdl_window) { w32_log("GLES: SDL_CreateWindow failed: %s", SDL_GetError()); return 0; }
    g_sdl_ctx = SDL_GL_CreateContext(g_sdl_window);
    if (!g_sdl_ctx) { w32_log("GLES: SDL_GL_CreateContext failed: %s", SDL_GetError()); return 0; }
    SDL_GL_MakeCurrent(g_sdl_window, g_sdl_ctx);
#else
    const char *client = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    gl.display = EGL_NO_DISPLAY;
    if (client && strstr(client, "EGL_MESA_platform_surfaceless")) {
        PFNEGLGETPLATFORMDISPLAYEXTPROC platform = (void *)eglGetProcAddress("eglGetPlatformDisplayEXT");
        if (platform) gl.display = platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    }
    if (gl.display == EGL_NO_DISPLAY) gl.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (gl.display == EGL_NO_DISPLAY || !eglInitialize(gl.display, NULL, NULL)) {
        gles_log_once("no EGL display", eglGetError());
        return 0;
    }
    EGLint attrs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
    EGLConfig config = NULL;
    EGLint nconf = 0;
    if (!eglChooseConfig(gl.display, attrs, &config, 1, &nconf) || !nconf) {
        attrs[2] = EGL_NONE;
        eglChooseConfig(gl.display, attrs, &config, 1, &nconf);
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint ver[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
    gl.context = eglCreateContext(gl.display, nconf ? config : NULL, EGL_NO_CONTEXT, ver);
    if (gl.context == EGL_NO_CONTEXT) { gles_log_once("no GLES 3 context", eglGetError()); return 0; }
    const char *ext = eglQueryString(gl.display, EGL_EXTENSIONS);
    gl.surface = EGL_NO_SURFACE;
    if (!ext || !strstr(ext, "EGL_KHR_surfaceless_context")) {
        EGLint size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        gl.surface = eglCreatePbufferSurface(gl.display, config, size);
    }
    if (!eglMakeCurrent(gl.display, gl.surface, gl.surface, gl.context)) {
        gles_log_once("eglMakeCurrent failed", eglGetError());
        return 0;
    }
#endif
    /* a Win32 shim is also called glGetString (sysdet_shims.c) and wins at link time: ask EGL for the real one */
    const unsigned char *(*ext_gs)(unsigned) = (const unsigned char *(*)(unsigned))eglGetProcAddress("glGetString");
    const char *gext = ext_gs ? (const char *)ext_gs(GL_EXTENSIONS) : NULL;
    gl.s3tc = gext && (strstr(gext, "GL_EXT_texture_compression_s3tc") || strstr(gext, "GL_EXT_texture_compression_dxt1"))
              && strstr(gext, "s3tc") && !getenv("FC3_NO_S3TC");
    {
        typedef const unsigned char *(*gs_t)(unsigned);
        gs_t real_gs = (gs_t)eglGetProcAddress("glGetString");
        const char *r = real_gs ? (const char *)real_gs(0x1F01) : (const char *)glGetString(0x1F01);
        const char *v = real_gs ? (const char *)real_gs(0x1F02) : (const char *)glGetString(0x1F02);
        w32_log("GLES: %s, %s%s tid=%lu", r ? r : "?", v ? v : "?", gl.s3tc ? ", S3TC" : "", gles_tid());
    }
    gles_storage_init(gext);
    gles_gpu_init(gext);
    gc_reset();
    (glDisable)(GL_DITHER);
    if (gext && strstr(gext, "GL_EXT_clip_control") && !gles_safe() && !getenv("W32_NO_CLIPCTL")) {   /* full depth precision */
        void (*clip)(GLenum, GLenum) = (void *)eglGetProcAddress("glClipControlEXT");
        if (clip) { clip(0x8CA1, 0x935F); d3d9_zero_to_one = glGetError() == GL_NO_ERROR; }
        w32_log("GLES: clip control %d", d3d9_zero_to_one);
    }
    glGenFramebuffers(1, &gl.fbo);
    glGenRenderbuffers(1, &gl.color);
    glGenRenderbuffers(1, &gl.depth);
    glBindRenderbuffer(GL_RENDERBUFFER, gl.color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, gl.depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, gl.fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, gl.color);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, gl.depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        gles_log_once("incomplete main fbo", glCheckFramebufferStatus(GL_FRAMEBUFFER));
        return 0;
    }
    glGenSamplers(16, gl.samplers);
    for (unsigned i = 0; i < 16; ++i) glBindSampler(i, gl.samplers[i]);
    glGenVertexArrays(1, &gl.vao);
    glBindVertexArray(gl.vao);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    if (g_autods) obj_of(g_autods)->gl_name = gl.depth;
    gl.depth_surf = g_autods;
    gl.depth_bound = 1;
    gl.target_surf = 0;
    gl.active = 1;
    #ifdef __ANDROID__
    SDL_GL_MakeCurrent(g_sdl_window, NULL);
#else
    eglMakeCurrent(gl.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
#endif
    gles_tls_bound = 0;
    return 1;
}
static void gles_resize(int w, int h) {
    gles_make_current();
    if (!gl.active) return;
    glBindRenderbuffer(GL_RENDERBUFFER, gl.color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, gl.depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
}

/* ---- texture upload ---- */
static int gles_upload(Obj *t, int face, unsigned level) {
    gles_make_current();
    gst.texs++;
    unsigned w = mip_dim(t->w, level), h = mip_dim(t->h, level);
    unsigned d = t->kind == K_VOL ? mip_dim(t->depth, level) : 1;
    uint32_t off = (t->kind == K_CUBE ? (uint32_t)face * t->extra : 0) + level_offset(t, level, t->kind == K_VOL ? t->depth : 1);
    if (!t->data) return 1;
    const uint8_t *src = (const uint8_t *)(uintptr_t)(t->data + off);
    int blocks = t->kind == K_VOL ? 0 : fmt_block_bytes(t->fmt);
    GLenum target = t->kind == K_CUBE ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + face : t->kind == K_VOL ? GL_TEXTURE_3D : GL_TEXTURE_2D;
    int is3d = t->kind == K_VOL;
    unsigned npix = w * h * d;
    if (blocks && gl.s3tc) {
        GLenum format = t->fmt == 0x31545844u ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT :
                        t->fmt == 0x33545844u || t->fmt == 0x32545844u ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
        glCompressedTexImage2D(target, (GLint)level, format, (GLsizei)w, (GLsizei)h, 0,
                               (GLsizei)(((w + 3) / 4) * ((h + 3) / 4) * (uint32_t)blocks), src);
        return 1;
    }
    if (t->fmt == 60 || t->fmt == 63) {                                 /* V8U8, Q8W8V8U8: signed; missing blue reads as 1 */
        GLenum ifmt = t->fmt == 60 ? GL_RG8_SNORM : GL_RGBA8_SNORM, fmt = t->fmt == 60 ? GL_RG : GL_RGBA, par = t->kind == K_CUBE ? GL_TEXTURE_CUBE_MAP : target;
        if (is3d) glTexImage3D(target, (GLint)level, (GLint)ifmt, (GLsizei)w, (GLsizei)h, (GLsizei)d, 0, fmt, GL_BYTE, src);
        else glTexImage2D(target, (GLint)level, (GLint)ifmt, (GLsizei)w, (GLsizei)h, 0, fmt, GL_BYTE, src);
        if (t->fmt == 60) glTexParameteri(par, GL_TEXTURE_SWIZZLE_B, GL_ONE);
        return 1;
    }
    uint8_t *out = gles_scratch((size_t)npix * 4);
    if (!out) return 0;
    int bpp = fmt_bpp(t->fmt);
    if (blocks) {
        unsigned bw = (w + 3) / 4;
        for (unsigned by = 0; by < (h + 3) / 4; ++by)
            for (unsigned bx = 0; bx < bw; ++bx) {
                uint32_t px[16];
                decode_block(src + (by * bw + bx) * (unsigned)blocks, t->fmt, px);
                for (unsigned i = 0; i < 16; ++i) {
                    unsigned x = bx * 4 + i % 4, y = by * 4 + i / 4;
                    if (x < w && y < h) rgba_bytes(out + 4 * (y * w + x), px[i]);
                }
            }
    } else {
        if (bpp < 0) bpp = 4;
        for (unsigned i = 0; i < npix; ++i) {
            const uint8_t *p = src + (size_t)i * (unsigned)bpp;
            uint32_t v = bpp == 4 ? (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24 :
                         bpp == 2 ? (uint32_t)p[0] | (uint32_t)p[1] << 8 : p[0];
            uint32_t argb;
            switch (t->fmt) {
            case 21: argb = v; break;
            case 22: argb = v | 0xff000000u; break;
            case 23: argb = 0xff000000u | unpack565(v); break;
            case 24: argb = 0xff000000u | ((v >> 10 & 31) * 255 / 31) << 16 | ((v >> 5 & 31) * 255 / 31) << 8 |
                            (v & 31) * 255 / 31; break;
            case 25: argb = (v & 0x8000 ? 0xff000000u : 0) | ((v >> 10 & 31) * 255 / 31) << 16 |
                            ((v >> 5 & 31) * 255 / 31) << 8 | (v & 31) * 255 / 31; break;
            case 26: argb = ((v >> 12) & 15) * 17u << 24 | ((v >> 8) & 15) * 17u << 16 |
                            ((v >> 4) & 15) * 17u << 8 | (v & 15) * 17u; break;
            case 27: argb = 0xff000000u | ((v >> 5) & 7) * 255 / 7 << 16 | ((v >> 2) & 7) * 255 / 7 << 8 | (v & 3) * 85; break;
            case 28: argb = v << 24; break;
            case 32: argb = (v & 0xff00ff00u) | (v & 255) << 16 | (v >> 16 & 255); break;
            case 30: argb = 0xff000000u | ((v >> 8) & 15) * 17u << 16 |
                            ((v >> 4) & 15) * 17u << 8 | (v & 15) * 17u; break;
            case 50: argb = 0xff000000u | v * 0x010101u; break;
            case 51: argb = ((v >> 8) & 255) << 24 | (v & 255) * 0x010101u; break;
            case 0x32595559u: {
                const uint8_t *pair = src + ((size_t)(i & ~1u)) * 2;
                float luma = ((i & 1 ? pair[2] : pair[0]) - 16) / 219.f;
                float u = (pair[1] - 128) / 224.f, vv = (pair[3] - 128) / 224.f;
                argb = 0xff000000u | channel(luma + 1.402f * vv) << 16 |
                       channel(luma - .344136f * u - .714136f * vv) << 8 | channel(luma + 1.772f * u);
                break;
            }
            default:
                gles_log_once("texture format", t->fmt);
                rgba_bytes(out + 4 * i, 0xffff00ffu);
                continue;
            }
            rgba_bytes(out + 4 * i, argb);
        }
    }
    if (is3d)
        glTexImage3D(target, (GLint)level, GL_RGBA8, (GLsizei)w, (GLsizei)h, (GLsizei)d, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    else
        glTexImage2D(target, (GLint)level, GL_RGBA8, (GLsizei)w, (GLsizei)h, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    return 1;
}

/* Mark a texture object dirty (all faces/levels re-uploaded on next bind). */
static void gles_tex_dirty(Obj *t) { if (t && (t->kind == K_TEX || t->kind == K_CUBE || t->kind == K_VOL)) t->gl_dirty = ~0u; }
static void gles_tex_dirty_level(Obj *t, uint32_t level) {
    if (t->kind == K_TEX) t->gl_dirty |= 1u << (level & 31); else gles_tex_dirty(t);
}

static int gles_env(const char *name) { const char *e = getenv(name); return e && *e && *e != '0'; }
static void gles_tex_ensure(Obj *t) {
    if (!gl.active || !t || t->gl_name) return;
    GLenum target = t->kind == K_CUBE ? GL_TEXTURE_CUBE_MAP : t->kind == K_VOL ? GL_TEXTURE_3D : GL_TEXTURE_2D;
    glGenTextures(1, &t->gl_name);
    glBindTexture(target, t->gl_name);
    int levels = (int)(t->levels ? t->levels : 1);
    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, levels - 1);
    glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
    if (t->fmt == 0x5a544e49u || (t->usage & 2u)) {
        /* depth-stencil texture (INTZ): GPU depth storage, no CPU upload */
        for (int f = 0; f < (t->kind == K_CUBE ? 6 : 1); ++f)
            for (int l = 0; l < levels; ++l) {
                GLenum tg = t->kind == K_CUBE ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + f : t->kind == K_VOL ? GL_TEXTURE_3D : GL_TEXTURE_2D;
                if (t->kind == K_VOL)
                    glTexImage3D(tg, l, GL_DEPTH24_STENCIL8, (GLsizei)mip_dim(t->w, (unsigned)l),
                                 (GLsizei)mip_dim(t->h, (unsigned)l), (GLsizei)mip_dim(t->depth, (unsigned)l), 0,
                                 GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, NULL);
                else
                    glTexImage2D(tg, l, GL_DEPTH24_STENCIL8,
                                 (GLsizei)mip_dim(t->w, (unsigned)l), (GLsizei)mip_dim(t->h, (unsigned)l), 0,
                                 GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, NULL);
            }
        t->gl_dirty = 0;
        return;
    }
    if (t->usage & 1) {
        /* render target: allocate GPU storage, no CPU upload */
        GLint ifmt = GL_RGBA8; GLenum fmt = GL_RGBA, type = GL_UNSIGNED_BYTE;
        if (t->fmt == 0x71) { ifmt = GL_RGBA16F; type = GL_HALF_FLOAT; }
        else if (t->fmt == 0x72) { ifmt = GL_R32F; fmt = GL_RED; type = GL_FLOAT; }
        for (int f = 0; f < (t->kind == K_CUBE ? 6 : 1); ++f)
            for (int l = 0; l < levels; ++l) {
                GLenum tg = t->kind == K_CUBE ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + f : t->kind == K_VOL ? GL_TEXTURE_3D : GL_TEXTURE_2D;
                if (t->kind == K_VOL)
                    glTexImage3D(tg, l, ifmt, (GLsizei)mip_dim(t->w, (unsigned)l), (GLsizei)mip_dim(t->h, (unsigned)l),
                                 (GLsizei)mip_dim(t->depth, (unsigned)l), 0, fmt, type, NULL);
                else
                    glTexImage2D(tg, l, ifmt, (GLsizei)mip_dim(t->w, (unsigned)l), (GLsizei)mip_dim(t->h, (unsigned)l), 0,
                                 fmt, type, NULL);
            }
        t->gl_dirty = 0;
    } else {
        t->gl_dirty = ~0u;
    }
}

static void gles_bind_texture(unsigned unit, uint32_t tex_obj, int *is_cube_rt) {
    gles_make_current();
    glActiveTexture(GL_TEXTURE0 + unit);
    *is_cube_rt = 0;
    if (!tex_obj) {
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
        glBindTexture(GL_TEXTURE_3D, 0);
        return;
    }
    Obj *t = obj_of(tex_obj);
    if (t->magic != 0x39334457u) return;
    gles_tex_ensure(t);
    GLenum target = t->kind == K_CUBE ? GL_TEXTURE_CUBE_MAP : t->kind == K_VOL ? GL_TEXTURE_3D : GL_TEXTURE_2D;
    glBindTexture(target, t->gl_name);
    *is_cube_rt = t->kind == K_CUBE;
    if (t->gl_dirty) {
        int faces = t->kind == K_CUBE ? 6 : 1;
        int levels = (int)(t->levels ? t->levels : 1);
        for (int f = 0; f < faces; ++f)
            for (int l = 0; l < levels; ++l)
                if ((t->kind != K_TEX || (t->gl_dirty >> l & 1)) && !gles_upload(t, f, (unsigned)l)) { t->gl_dirty = 0; return; }
        if (t->usage & 0x400) { glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, 1000); glGenerateMipmap(target); }
        t->gl_dirty = 0;
    }
}

/* ---- buffers ---- */
static void gles_buf_dirty(Obj *b, uint32_t off, uint32_t size, uint32_t flags) {
    if (!b) return;
    uint32_t hi = off + size;
    /* top bit: every lock since the last upload promised not to touch vertices in use */
    flags = (flags & 0x7fffffffu) | ((flags & 0x1000) && (!b->gl_dirty || b->gl_flags >> 31) ? 0x80000000u : 0);
    if (b->gl_dirty) b->gl_flags &= flags | 0x7fffffffu;
    if (!b->gl_dirty) { b->gl_lo = off; b->gl_hi = hi; b->gl_flags = flags; b->gl_dirty = 1; }
    else {
        if (off < b->gl_lo) b->gl_lo = off;
        if (hi > b->gl_hi) b->gl_hi = hi;
        b->gl_flags |= flags;
    }
}
/* Persistent mapping (EXT_buffer_storage): uploads are plain memory copies, no driver call and no wait. A buffer is a row of slices; a slice
 * is written again only after the GPU has finished the last frame that used it. Without the extension: glBufferSubData. */
#define SLICES 24      /* most a buffer can have */
typedef struct { GLuint name; uint32_t size, slice, n; uint8_t *map; uint32_t used[SLICES]; } Pers;
static void (*gles_storage)(GLenum, GLsizeiptr, const void *, GLbitfield);
static GLsync g_fence[16]; static uint32_t g_frame = 1, g_frame_done;
static void gles_storage_init(const char *ext) {
    if (!gles_safe() && !getenv("W32_NO_PERSIST") && ext && strstr(ext, "GL_EXT_buffer_storage")) gles_storage = (void *)eglGetProcAddress("glBufferStorageEXT");
    w32_log("GLES: persistent buffers %d, safe mode %d", gles_storage != NULL, gles_safe());
}
static void gles_frame_reach(uint32_t frame) {      /* returns once the GPU is through with this frame */
    while ((int32_t)(g_frame_done - frame) < 0) {
        uint32_t f = g_frame_done + 1; GLsync *s = &g_fence[f & 15];
        if (f == g_frame) { gst.stalls++; glFinish(); g_frame_done = frame - 1; return; }      /* still being recorded */
        if (*s) {
            if (glClientWaitSync(*s, 0, 0) == GL_TIMEOUT_EXPIRED) { gst.stalls++; glClientWaitSync(*s, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ull); }
            glDeleteSync(*s); *s = NULL;
        }
        g_frame_done = f;
    }
}
static void gles_frame_end(void) {
    if (!gles_storage) return;
    if (g_frame - g_frame_done >= 15) gles_frame_reach(g_frame_done + 1);
    g_fence[g_frame & 15] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    g_frame++;
#ifndef __ANDROID__
    glFlush();      /* the phone's buffer swap does this */
#endif
}
static int pers_make(Pers *p, GLenum target, uint32_t size, uint32_t slices) {
    size = (size + 255) & ~255u;
    memset(p, 0, sizeof *p);
    glGenBuffers(1, &p->name); glBindBuffer(target, p->name);
    gles_storage(target, (GLsizeiptr)size * slices, NULL, GL_MAP_WRITE_BIT | 0x40 | 0x80);     /* persistent, coherent */
    p->map = glMapBufferRange(target, 0, (GLsizeiptr)size * slices, GL_MAP_WRITE_BIT | 0x40 | 0x80);
    p->size = size; p->n = slices;
    if (p->map) return 1;
    glDeleteBuffers(1, &p->name); memset(p, 0, sizeof *p); gles_storage = NULL;
    w32_log("GLES: persistent map failed, error %#x", glGetError());
    return 0;
}
static void pers_next(Pers *p) {
    p->used[p->slice] = g_frame;
    p->slice = (p->slice + 1) % p->n;
    if (p->used[p->slice]) gles_frame_reach(p->used[p->slice]);
    gst.moves++;
}
static uint32_t gles_buf_base(const Obj *b) { const Pers *p = (const Pers *)(uintptr_t)b->gl_pers; return p ? p->slice * p->size : 0; }
static GLuint gles_bind_buffer(GLenum target, Obj *b) {
    gles_make_current();
    if (!b) return 0;
    const uint8_t *data = (const uint8_t *)(uintptr_t)b->data;
    GLenum use = (b->usage & 512) ? GL_STREAM_DRAW : GL_STATIC_DRAW;
    if (!b->gl_name) {
        Pers *p = gles_storage && (b->usage & 512) && b->size ? malloc(sizeof *p) : NULL;
        if (p && pers_make(p, target, b->size, 6)) { b->gl_pers = (uint64_t)(uintptr_t)p; b->gl_name = p->name; memcpy(p->map, data, b->size); }
        else {
            free(p);
            glGenBuffers(1, &b->gl_name);
            glBindBuffer(target, b->gl_name);
            glBufferData(target, b->size ? b->size : 4, data, use);
        }
        b->gl_dirty = 0;
        return b->gl_name;
    }
    if (b->gl_dirty) {
        if (b->gl_hi > b->size) b->gl_hi = b->size;
        uint32_t lo = b->gl_lo, n = b->gl_lo < b->gl_hi ? b->gl_hi - b->gl_lo : 0;
        Pers *p = (Pers *)(uintptr_t)b->gl_pers;
        /* A "static" buffer that is rewritten all the time (RenderWare shares 128 KB ones between animated models, several writes per frame).
         * Writing into it while the GPU reads it makes a mobile driver wait or copy the whole buffer behind our back. */
        if (n && !p && gles_storage && b->size <= 1u << 18 && b->gl_updates < 60 && ++b->gl_updates == 60 && (p = malloc(sizeof *p))) {
            GLuint old = b->gl_name;
            if (pers_make(p, target, b->size, SLICES)) { glDeleteBuffers(1, &old); b->gl_pers = (uint64_t)(uintptr_t)p; b->gl_name = p->name; lo = 0; n = b->size; memcpy(p->map, data, n); n = 0; }
            else { free(p); p = NULL; }
        }
        if (n && p) {
            if (!(b->gl_flags & 0x80000000u)) {                      /* not only D3DLOCK_NOOVERWRITE locks */
                pers_next(p);
                if (!(b->gl_flags & 0x2000)) { lo = 0; n = b->size; }   /* no D3DLOCK_DISCARD: the rest of the contents stays valid */
            }
            memcpy(p->map + p->slice * p->size + lo, data + lo, n); gst.puts++; gst.put_kb += n;
        } else if (n) {
            glBindBuffer(target, b->gl_name); gst.subs++; gst.sub_kb += n;
            if (n == b->size) glBufferData(target, n, data, use); else glBufferSubData(target, lo, n, data + lo);
        }
        b->gl_dirty = 0;
    }
    glBindBuffer(target, b->gl_name);
    return b->gl_name;
}

/* drop the GL side of a resource that is being freed */
static void gles_forget(Obj *h) {
    if (!h->gl_name || !gl.active) return;
    gles_make_current();
    if (h->kind == K_VB || h->kind == K_IB) { glDeleteBuffers(1, &h->gl_name); free((void *)(uintptr_t)h->gl_pers); h->gl_pers = 0; h->gl_updates = 0; }
    else if (h->kind == K_SURF) glDeleteRenderbuffers(1, &h->gl_name);
    else glDeleteTextures(1, &h->gl_name);
    h->gl_name = 0;
}

/* ---- render target binding ---- */
static void gles_attach_surface(GLenum binding, uint32_t surf_obj) {
    gles_make_current();
    if (!surf_obj || surf_obj == g_backbuffer) {
        glFramebufferRenderbuffer(binding, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, gl.color);
        return;
    }
    Obj *s = obj_of(surf_obj);
    if (s->owner_tex) {
        Obj *t = obj_of(s->owner_tex);
        gles_tex_ensure(t);
        GLenum target = t->kind == K_CUBE ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + s->owner_face : GL_TEXTURE_2D;
        glFramebufferTexture2D(binding, GL_COLOR_ATTACHMENT0, target, t->gl_name, (GLint)s->owner_level);
    } else {
        if (!s->gl_name) {
            glGenRenderbuffers(1, &s->gl_name);
            glBindRenderbuffer(GL_RENDERBUFFER, s->gl_name);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, (GLsizei)s->w, (GLsizei)s->h);
        }
        glFramebufferRenderbuffer(binding, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, s->gl_name);
    }
}
static void gles_attach_depth(void) {
    if (!gl.depth_bound || !gl.depth_surf) {
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
        return;
    }
    Obj *ds = obj_of(gl.depth_surf);
    if (ds->owner_tex) {
        Obj *t = obj_of(ds->owner_tex);
        gles_tex_ensure(t);
        GLenum target = t->kind == K_CUBE ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + ds->owner_face : GL_TEXTURE_2D;
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, target, t->gl_name, (GLint)ds->owner_level);
        return;
    }
    if (!ds->gl_name) {
        GLuint rb = 0;
        glGenRenderbuffers(1, &rb);
        ds->gl_name = rb;
        glBindRenderbuffer(GL_RENDERBUFFER, rb);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8,
                              (GLsizei)(ds->w ? ds->w : cur_w), (GLsizei)(ds->h ? ds->h : cur_h));
    }
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ds->gl_name);
}
static void gles_bind_target(void) {
    gles_make_current();
    if (!gl.active) return;
    if (!gl.target_surf || gl.target_surf == g_backbuffer) {
        glBindFramebuffer(GL_FRAMEBUFFER, gl.fbo);
        gles_attach_depth();
        return;
    }
    if (!gl.target_fbo) glGenFramebuffers(1, &gl.target_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, gl.target_fbo);
    gles_attach_surface(GL_FRAMEBUFFER, gl.target_surf);
    gles_attach_depth();
    if (gles_trace()) {
        GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (st != GL_FRAMEBUFFER_COMPLETE)
            w32_log("GLES: TRACE incomplete fbo st=%#x tgt=%#x ds=%#x", st, gl.target_surf, gl.depth_surf);
    }
}
static void gles_set_render_target(uint32_t surf_obj) {
    gles_make_current();
    if (!gl.active) return;
    gl.st_rt_switches++;
    if (surf_obj && surf_obj != g_backbuffer) {
        static uint32_t seen_tex[64], seen_surf[64]; static unsigned n_seen;
        int found = 0;
        for (unsigned i = 0; i < n_seen; ++i) if (seen_surf[i] == surf_obj) { found = 1; break; }
        if (!found && n_seen < 64) {
            seen_surf[n_seen] = surf_obj; Obj *so = obj_of(surf_obj); seen_tex[n_seen] = so->owner_tex; n_seen++;
            Obj *ot = so->owner_tex ? obj_of(so->owner_tex) : NULL;
            w32_log("GLES: RT attach surf=%#x tex=%#x gl=%u lvl=%u %ux%u fmt=%#x usage=%#x",
                    surf_obj, so->owner_tex, ot ? ot->gl_name : 0, so->owner_level, so->w, so->h, so->fmt, ot ? ot->usage : 0);
        }
    }
    gl.target_surf = (surf_obj && surf_obj != g_backbuffer) ? surf_obj : 0;
    if (gles_trace()) {
        if (gl.target_surf) { Obj *so = obj_of(gl.target_surf); w32_log("GLES: TRACE rt surf=%#x tex=%#x lvl=%u %dx%d fmt=%#x", gl.target_surf, so->owner_tex, so->owner_level, so->w, so->h, so->fmt); }
        else w32_log("GLES: TRACE rt backbuffer");
    }
    gles_bind_target();
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        gles_log_once("incomplete render target", glCheckFramebufferStatus(GL_FRAMEBUFFER));
        gl.target_surf = 0;
        gles_bind_target();
    }
}
static void gles_set_depth(uint32_t surf_obj) {
    gles_make_current();
    if (!gl.active) return;
    if (gles_trace()) {
        Obj *ds = surf_obj ? obj_of(surf_obj) : NULL;
        w32_log("GLES: TRACE depth surf=%#x tex=%#x fmt=%#x %dx%d", surf_obj, ds ? ds->owner_tex : 0,
                ds ? ds->fmt : 0, ds ? ds->w : 0, ds ? ds->h : 0);
    }
    gl.depth_surf = surf_obj;
    gl.depth_bound = surf_obj ? 1 : 0;
    gles_bind_target();
}

/* ---- samplers & state ---- */
static GLenum gles_address(uint32_t mode) {
    switch (mode) {
    case 2: case 5: return GL_MIRRORED_REPEAT;
    case 3: case 4: return GL_CLAMP_TO_EDGE;
    default: return GL_REPEAT;
    }
}
static void gles_sampler(unsigned unit) {
    const uint32_t *s = g_sampler[unit];
    static uint32_t last[16][6]; static uint8_t known[16];
    uint32_t key[6] = {s[1], s[2], s[3], s[5], s[6], s[7]};
    if (known[unit] && !memcmp(last[unit], key, sizeof key)) return;
    memcpy(last[unit], key, sizeof key); known[unit] = 1;
    GLuint sampler = gl.samplers[unit];
    glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, (GLint)gles_address(s[1]));
    glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, (GLint)gles_address(s[2]));
    glSamplerParameteri(sampler, GL_TEXTURE_WRAP_R, (GLint)gles_address(s[3]));
    int mag = s[5] >= 2, min = s[6] >= 2;
    glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, mag ? GL_LINEAR : GL_NEAREST);
    GLenum filter = s[7] == 0 ? (min ? GL_LINEAR : GL_NEAREST) :
                    s[7] == 1 ? (min ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST) :
                                (min ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR);
    glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, (GLint)filter);
}
static GLenum gles_compare(uint32_t f) {
    static const GLenum map[] = {GL_ALWAYS, GL_NEVER, GL_LESS, GL_EQUAL, GL_LEQUAL,
                                 GL_GREATER, GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS};
    return f < sizeof(map) / sizeof(map[0]) ? map[f] : GL_ALWAYS;
}
static GLenum gles_blend(uint32_t b, int alpha_target) {
    switch (b) {
    case 1: return GL_ZERO;
    case 2: return GL_ONE;
    case 3: return GL_SRC_COLOR;
    case 4: return GL_ONE_MINUS_SRC_COLOR;
    case 5: case 12: return GL_SRC_ALPHA;
    case 6: case 13: return GL_ONE_MINUS_SRC_ALPHA;
    case 7: return alpha_target ? GL_DST_ALPHA : GL_ONE;
    case 8: return alpha_target ? GL_ONE_MINUS_DST_ALPHA : GL_ZERO;
    case 9: return GL_DST_COLOR;
    case 10: return GL_ONE_MINUS_DST_COLOR;
    case 11: return GL_SRC_ALPHA_SATURATE;
    case 14: return GL_CONSTANT_COLOR;
    case 15: return GL_ONE_MINUS_CONSTANT_COLOR;
    default: return GL_ONE;
    }
}
static GLenum gles_blend_op(uint32_t op) {
    switch (op) {
    case 2: return GL_FUNC_SUBTRACT;
    case 3: return GL_FUNC_REVERSE_SUBTRACT;
    case 4: return GL_MIN;
    case 5: return GL_MAX;
    default: return GL_FUNC_ADD;
    }
}
static GLenum gles_stencil_op(uint32_t op) {
    static const GLenum map[] = {GL_KEEP, GL_KEEP, GL_ZERO, GL_REPLACE, GL_INCR,
                                 GL_DECR, GL_INVERT, GL_INCR_WRAP, GL_DECR_WRAP};
    return op < sizeof(map) / sizeof(map[0]) ? map[op] : GL_KEEP;
}
static float state_float(unsigned index) {
    float f; uint32_t v = g_render_states[index & 255];
    memcpy(&f, &v, 4);
    return f;
}
/* Pictures without a 3D world (menus, loading screens, movies) are 4:3 art that the game stretches over the whole target. On a wider
 * screen they are shown in their own shape with black sides (only when the port asks for it). A frame counts as "world" when enough draws wrote depth to the back buffer. */
static unsigned world_draws; volatile int w32_flat;
__attribute__((weak)) int w32_flat_43;      /* a port whose menus are not widened defines it as 1 */
typedef struct { float x, y, w, h, clip0, clip1; } W32FlatView;    /* viewport and horizontal cut, 0..1 of the screen */
int w32_flat_views(const float r[4], int textured, W32FlatView *v, float aspect) __attribute__((weak));
int w32_flat_frame(float aspect) __attribute__((weak));     /* end of a frame: may say at once that a menu is open */
int w32_skip_present(void) __attribute__((weak));           /* a port says yes for loading screens that are redrawn for every file: each shown frame waits for the display */
float w32_flat_width(void) { float r = cur_w ? cur_h * (4 / 3.f) / cur_w : 1; return w32_flat && r < 1 ? r : 1; }     /* part of the picture's width in use */
/* a 3D view inside a flat picture (character preview in a menu) moves and grows with the widgets around it and keeps its shape */
static int flat_view(int q[4]) {                            /* q: x, y, w, h in pixels, in and out; relative to the same rectangle as the viewport */
    if (!w32_flat || !w32_flat_views || (gl.target_surf && gl.target_surf != g_backbuffer) || (int)g_viewport[2] * 10 >= cur_w * 9 || cur_w * 3 <= cur_h * 4) return 0;
    float a = (float)g_viewport[0] / cur_w, w = (float)g_viewport[2] / cur_w, c = a + w / 2, r[4] = {a, (float)g_viewport[1] / cur_h, a + w, (float)(g_viewport[1] + g_viewport[3]) / cur_h};
    W32FlatView v[8]; if (w32_flat_views(r, 0, v, (float)cur_w / cur_h) < 1) return 0;
    float z = v[0].h, x0 = (v[0].x + c * v[0].w) * cur_w - c * cur_w * z, y0 = v[0].y * cur_h;
    q[0] = (int)lrintf(x0 + q[0] * z); q[1] = (int)lrintf(y0 + q[1] * z); q[2] = (int)lrintf(q[2] * z); q[3] = (int)lrintf(q[3] * z);
    return 1;
}
static void flat_update(void) {
    static int off = -1; if (off < 0) off = !w32_flat_43 || getenv("W32_STRETCH_MENUS");
    static int run = 99; run = world_draws < 8 ? run + 1 : 0; world_draws = 0;
    int hint = w32_flat_frame ? w32_flat_frame((float)cur_w / cur_h) : 0;
    int f = !off && (run > 6 || (hint && run > 0));                                    /* a level start has a few empty frames in between */
    if (f != w32_flat) { static int n; w32_flat = f; if (n++ < 40) w32_log("GLES: frame %u: %s", gl.present_count, f ? "flat picture, 4:3" : "3D world, full width"); }
}
static float film_shape;                                    /* of the draw being set up, 0 = not a film (d3d9_ffp.inc) */
static void gles_apply_state(void) {
    const uint32_t *s = g_render_states;
    const uint32_t *v = g_viewport;
    int q[4] = {(int)v[0], (int)v[1], (int)v[2], (int)v[3]}; flat_view(q);
    if (film_shape > 0 && q[2] > q[3] * film_shape + 1) { int w = (int)lrintf(q[3] * film_shape); q[0] += (q[2] - w) / 2; q[2] = w; }
    glViewport(q[0], q[1], q[2], q[3]);
    float zmin, zmax;
    memcpy(&zmin, &v[4], 4); memcpy(&zmax, &v[5], 4);
    glDepthRangef(zmin, zmax);
    { uint32_t cw = s[168]; glColorMask((cw & 1) ? GL_TRUE : GL_FALSE, (cw & 2) ? GL_TRUE : GL_FALSE,
                                       (cw & 4) ? GL_TRUE : GL_FALSE, (cw & 8) ? GL_TRUE : GL_FALSE); }
    if (s[7]) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    glDepthMask(s[14] ? GL_TRUE : GL_FALSE);
    glDepthFunc(gles_compare(s[23]));
    glFrontFace(GL_CCW);
    if (s[22] == 2 || s[22] == 3) {
        glEnable(GL_CULL_FACE);
        glCullFace(s[22] == 3 ? GL_BACK : GL_FRONT);
    } else glDisable(GL_CULL_FACE);
    int alpha_target = g_back_fmt == 21;
    if (s[27]) {
        glEnable(GL_BLEND);
        uint32_t src = s[19], dst = s[20];
        if (src == 12) dst = 6;
        if (src == 13) { src = 6; dst = 5; }
        if (s[206]) {
            glBlendFuncSeparate(gles_blend(src, alpha_target), gles_blend(dst, alpha_target),
                                gles_blend(s[207], alpha_target), gles_blend(s[208], alpha_target));
            glBlendEquationSeparate(gles_blend_op(s[171]), gles_blend_op(s[209]));
        } else {
            glBlendFunc(gles_blend(src, alpha_target), gles_blend(dst, alpha_target));
            glBlendEquation(gles_blend_op(s[171]));
        }
        uint32_t f = s[193];
        glBlendColor((f >> 16 & 255) / 255.f, (f >> 8 & 255) / 255.f, (f & 255) / 255.f, (f >> 24) / 255.f);
    } else glDisable(GL_BLEND);
    uint32_t mask = s[168];
    glColorMask(mask & 1, mask >> 1 & 1, mask >> 2 & 1, mask >> 3 & 1);
    if (s[174]) {
        glEnable(GL_SCISSOR_TEST);
        int x0 = (int)g_scissor[0], y0 = (int)g_scissor[1];
        int w = (int)g_scissor[2] - x0, h = (int)g_scissor[3] - y0;
        int c[4] = {x0, y0, w > 0 ? w : 0, h > 0 ? h : 0}; flat_view(c); glScissor(c[0], c[1], c[2], c[3]);
    } else glDisable(GL_SCISSOR_TEST);
    if (s[52]) {
        glEnable(GL_STENCIL_TEST);
        glStencilFuncSeparate(GL_FRONT, gles_compare(s[56]), (GLint)s[57], s[58]);
        glStencilOpSeparate(GL_FRONT, gles_stencil_op(s[53]), gles_stencil_op(s[54]), gles_stencil_op(s[55]));
        if (s[185]) {
            glStencilFuncSeparate(GL_BACK, gles_compare(s[189]), (GLint)s[57], s[58]);
            glStencilOpSeparate(GL_BACK, gles_stencil_op(s[186]), gles_stencil_op(s[187]), gles_stencil_op(s[188]));
        } else {
            glStencilFuncSeparate(GL_BACK, gles_compare(s[56]), (GLint)s[57], s[58]);
            glStencilOpSeparate(GL_BACK, gles_stencil_op(s[53]), gles_stencil_op(s[54]), gles_stencil_op(s[55]));
        }
        glStencilMask((GLuint)s[59]);
    } else glDisable(GL_STENCIL_TEST);
    float slope = state_float(175), bias = state_float(195);
    /* Shadows and marks are blended on top of a surface that was drawn by another program, on the same plane. Mobile GPUs do not give
     * both exactly the same depth, so the two flicker; pull what blends without writing depth a hair towards the viewer. */
    if (!gles_safe() && slope == 0 && bias == 0 && s[27] && !s[14] && s[7] && s[23] == 4) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(-1.f, -4.f);
    } else if (slope != 0 || bias != 0) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(slope, bias * 16777215.f);
    } else glDisable(GL_POLYGON_OFFSET_FILL);
    if (s[152]) gles_log_once("user clip planes", s[152]);
    if (s[9] == 1) gles_log_once("flat shading", 1);
    if (s[8] != 3) gles_log_once("fill mode", s[8]);
}

/* ---- shaders ---- */
typedef struct { uint32_t obj; D3dShaderInfo info; uint8_t state; } ShaderScan;
static ShaderScan g_scans[4096];
static const D3dShaderInfo *gles_scan(uint32_t shader_obj) {
    if (!shader_obj) return NULL;
    uint32_t h = (shader_obj * 2654435761u) & 4095u;
    for (unsigned probe = 0; probe < 4096; ++probe) {
        ShaderScan *e = &g_scans[(h + probe) & 4095u];
        if (e->obj == shader_obj) return e->state == 1 ? &e->info : NULL;
        if (!e->obj) {
            Obj *s = obj_of(shader_obj);
            e->state = d3d9_shader_scan((const uint32_t *)(uintptr_t)s->data, s->size / 4, &e->info) ? 1 : 2;
            e->obj = shader_obj;
            if (e->state == 2) w32_log("GLES: shader scan failed vs/ps kind %u size %u: %s (w0=%#x)", s->kind, s->size,
                                       e->info.error, s->data ? *(const uint32_t *)(uintptr_t)s->data : 0);
            return e->state == 1 ? &e->info : NULL;
        }
    }
    return NULL;
}
static GLuint gles_compile(GLenum type, const char *text) {
    GLuint sh = glCreateShader(type);
    GLenum ce = glGetError();
    glShaderSource(sh, 1, &text, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok && !sh) w32_log("GLES: glCreateShader=0 err=%#x tid=%lu active=%d", ce, gles_tid(), gl.active);
    if (!ok) {
        char log[1024];
        memset(log, 0, sizeof log);
        GLsizei llen = 0;
        glGetShaderInfoLog(sh, sizeof(log) - 1, &llen, log);
        if (llen < 0) llen = 0;
        if (llen > (GLsizei)sizeof(log) - 1) llen = (GLsizei)sizeof(log) - 1;
        log[llen] = 0;
        static unsigned fail_seq;
        unsigned seq = fail_seq++;
        const char *dir = getenv("FC3_GL_DUMP_DIR");
        if (seq < 16 && dir) {
            char name[512];
            snprintf(name, sizeof(name), "%s/fail_%u_%s.glsl", dir, seq, type == GL_VERTEX_SHADER ? "vs" : "ps");
            FILE *f = fopen(name, "wb");
            if (f) { fwrite(text, 1, strlen(text), f); fclose(f); }
        }
        w32_log("GLES: shader compile failed (%s sh=%u len=%d tid=%lu): %.*s", type == GL_VERTEX_SHADER ? "vs" : "ps",
                sh, (int)llen, gles_tid(), (int)llen, log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}
/* ---- vertex declarations / attributes ---- */
typedef struct { uint16_t stream, offset; uint8_t type, method, usage, index; } VtxElem;
static int gles_parse_decl(VtxElem *out, int max) {
    if (!g_cur_decl) return 0;
    Obj *d = obj_of(g_cur_decl);
    const VtxElem *e = d->data ? (const VtxElem *)(uintptr_t)d->data : NULL;
    if (!e) return 0;
    int n = 0;
    for (; n < max; ++n) {
        if (e[n].stream == 0xFF) break;
        out[n] = e[n];
    }
    return n;
}
static int gles_decl_type(unsigned type, GLint *size, GLenum *gtype, GLboolean *norm) {
    static const struct { GLint size; GLenum type; GLboolean norm; } map[] = {
        {1, GL_FLOAT, 0}, {2, GL_FLOAT, 0}, {3, GL_FLOAT, 0}, {4, GL_FLOAT, 0},
        {4, GL_UNSIGNED_BYTE, 1}, {4, GL_UNSIGNED_BYTE, 0}, {2, GL_SHORT, 0}, {4, GL_SHORT, 0},
        {4, GL_UNSIGNED_BYTE, 1}, {2, GL_UNSIGNED_SHORT, 1}, {4, GL_UNSIGNED_SHORT, 1},
        {4, GL_UNSIGNED_INT_2_10_10_10_REV, 0}, {4, GL_INT_2_10_10_10_REV, 1},
        {2, GL_HALF_FLOAT, 0}, {4, GL_HALF_FLOAT, 0}};
    if (type >= sizeof(map) / sizeof(map[0])) return 0;
    *size = map[type].size; *gtype = map[type].type; *norm = map[type].norm;
    return 1;
}
static GLenum gles_mode(uint32_t type, uint32_t primitives, GLsizei *count) {
    switch (type) {
    case 1: *count = (GLsizei)primitives; return GL_POINTS;
    case 2: *count = (GLsizei)(2 * primitives); return GL_LINES;
    case 3: *count = (GLsizei)(primitives + 1); return GL_LINE_STRIP;
    case 4: *count = (GLsizei)(3 * primitives); return GL_TRIANGLES;
    case 5: *count = (GLsizei)(primitives + 2); return GL_TRIANGLE_STRIP;
    case 6: *count = (GLsizei)(primitives + 2); return GL_TRIANGLE_FAN;
    default: *count = 0; return GL_NONE;
    }
}

/* ---- draw ---- */
#include "d3d9_ffp.inc"

/* ---- clear / stretch / present ---- */
static void gles_clear(uint32_t flags, uint32_t color, uint32_t zbits, uint32_t stencil, uint32_t nrects, const int32_t *rects) {
    gles_make_current();
    if (!gl.active) return;
    gl.st_clear++; gl.last_clear = color; gl.last_clear_flags = flags;
    if (gles_trace()) w32_log("GLES: clear flags=%u color=%08x z=%08x rects=%u rt=%#x", flags, color, zbits, nrects, gl.target_surf);
    float z; memcpy(&z, &zbits, 4);
    Obj *rt = obj_of(gl.target_surf ? gl.target_surf : g_backbuffer);
    /* the clear is limited to the target, the viewport, the scissor rectangle and the given rectangles */
    int vx0 = (int)g_viewport[0], vy0 = (int)g_viewport[1], vx1 = vx0 + (int)g_viewport[2], vy1 = vy0 + (int)g_viewport[3];
    if (vx0 < 0) vx0 = 0; if (vy0 < 0) vy0 = 0;
    if (vx1 > (int)rt->w) vx1 = (int)rt->w; if (vy1 > (int)rt->h) vy1 = (int)rt->h;
    if (g_render_states[174]) {
        const int *sc = (const int *)g_scissor;
        if (vx0 < sc[0]) vx0 = sc[0]; if (vy0 < sc[1]) vy0 = sc[1];
        if (vx1 > sc[2]) vx1 = sc[2]; if (vy1 > sc[3]) vy1 = sc[3];
    }
    GLbitfield mask = 0;
    if (flags & 1) {
        float c[4]; unpack_color(c, color);
        glColorMask(1, 1, 1, 1); glClearColor(c[0], c[1], c[2], c[3]);
        mask |= GL_COLOR_BUFFER_BIT;
    }
    if (flags & 2) { glDepthMask(GL_TRUE); glClearDepthf(z); mask |= GL_DEPTH_BUFFER_BIT; }
    if (flags & 4) { glStencilMask(0xff); glClearStencil((GLint)(stencil & 255)); mask |= GL_STENCIL_BUFFER_BIT; }
    glEnable(GL_SCISSOR_TEST);
    for (uint32_t i = 0; i < (nrects ? nrects : 1); i++) {
        int x0 = vx0, y0 = vy0, x1 = vx1, y1 = vy1;
        if (nrects) {
            const int32_t *r = rects + 4 * i;
            if (x0 < r[0]) x0 = r[0]; if (y0 < r[1]) y0 = r[1]; if (x1 > r[2]) x1 = r[2]; if (y1 > r[3]) y1 = r[3];
        }
        if (x1 <= x0 || y1 <= y0) continue;
        int q[4] = {x0, y0, x1 - x0, y1 - y0}; flat_view(q); glScissor(q[0], q[1], q[2], q[3]);
        glClear(mask);
    }
}
static int gles_is_target(uint32_t surf) { return surf == g_backbuffer || (obj_of(surf)->usage & 1); }
static void gles_bind_read(uint32_t surf) {
    if (!gl.read_fbo) glGenFramebuffers(1, &gl.read_fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, gl.read_fbo);
    gles_attach_surface(GL_READ_FRAMEBUFFER, surf);
}
static void gles_stretch_rect(uint32_t src, const int32_t *sr, uint32_t dst, const int32_t *dr, int filter) {
    gles_make_current();
    if (!gl.active) return;
    Obj *s = obj_of(src), *d = obj_of(dst);
    if (!gles_is_target(dst)) { gles_log_once("StretchRect to a plain surface", d->fmt); return; }
    GLuint tmp = 0;
    if (gles_is_target(src)) gles_bind_read(src);
    else {  /* plain surface: go through a temporary texture */
        Obj t = {.kind = K_TEX, .w = s->w, .h = s->h, .depth = 1, .levels = 1, .fmt = s->fmt, .data = s->data, .size = s->size};
        int had = gl.s3tc; gl.s3tc = 0;
        glGenTextures(1, &tmp); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tmp);
        gles_upload(&t, 0, 0); gl.s3tc = had;
        if (!gl.read_fbo) glGenFramebuffers(1, &gl.read_fbo);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, gl.read_fbo);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tmp, 0);
    }
    if (!gl.target_fbo) glGenFramebuffers(1, &gl.target_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, gl.target_fbo);
    gles_attach_surface(GL_DRAW_FRAMEBUFFER, dst);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
    int a[4] = {0, 0, (int)s->w, (int)s->h}, b[4] = {0, 0, (int)d->w, (int)d->h};
    if (sr) memcpy(a, sr, 16);
    if (dr) memcpy(b, dr, 16);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(1, 1, 1, 1);
    glBlitFramebuffer(a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3], GL_COLOR_BUFFER_BIT, filter == 2 ? GL_LINEAR : GL_NEAREST);
    if (tmp) glDeleteTextures(1, &tmp);
    gles_bind_target();
}
static void gles_fill(uint32_t surf, const int32_t *rect, uint32_t color) {
    Obj *s = obj_of(surf);
    int r[4] = {0, 0, (int)s->w, (int)s->h};
    if (rect) memcpy(r, rect, 16);
    if (!gles_is_target(surf)) {
        int bp = fmt_bpp(s->fmt);
        if (bp != 4) { gles_log_once("ColorFill format", s->fmt); return; }
        for (int y = r[1]; y < r[3]; y++) { uint32_t *p = (uint32_t *)(uintptr_t)surf_addr(s, (uint32_t)r[0], (uint32_t)y); for (int x = r[0]; x < r[2]; x++) *p++ = color; }
        gles_surface_written(surf);
        return;
    }
    gles_make_current();
    if (!gl.active) return;
    if (!gl.target_fbo) glGenFramebuffers(1, &gl.target_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, gl.target_fbo);
    gles_attach_surface(GL_FRAMEBUFFER, surf);
    float c[4]; unpack_color(c, color);
    glEnable(GL_SCISSOR_TEST); glScissor(r[0], r[1], r[2] - r[0], r[3] - r[1]);
    glColorMask(1, 1, 1, 1); glClearColor(c[0], c[1], c[2], c[3]); glClear(GL_COLOR_BUFFER_BIT);
    gles_bind_target();
}
/* Copy a render target's pixels into the memory of surface dst (which may be the same surface). */
static void gles_read_surface(uint32_t surf, uint32_t dst) {
    Obj *s = obj_of(surf), *d = obj_of(dst);
    if (!d->data) return;
    if (!gles_is_target(surf)) { if (surf != dst) memcpy((void *)(uintptr_t)d->data, (void *)(uintptr_t)s->data, s->size < d->size ? s->size : d->size); return; }
    gles_make_current();
    if (!gl.active) return;
    unsigned w = s->w < d->w ? s->w : d->w, h = s->h < d->h ? s->h : d->h;
    uint8_t *px = gles_scratch((size_t)w * h * 4);
    if (!px) return;
    gles_bind_read(surf);
    glReadPixels(0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    int bp = fmt_bpp(d->fmt);
    for (unsigned y = 0; y < h; y++) {
        uint8_t *o = (uint8_t *)(uintptr_t)surf_addr(d, 0, y);
        for (unsigned x = 0; x < w; x++, px += 4) {
            uint32_t r = px[0], g = px[1], b = px[2], a = px[3];
            if (bp == 4) ((uint32_t *)o)[x] = a << 24 | r << 16 | g << 8 | b;
            else if (bp == 2) ((uint16_t *)o)[x] = (uint16_t)(d->fmt == 23 ? r >> 3 << 11 | g >> 2 << 5 | b >> 3 : (a >> 7) << 15 | r >> 3 << 10 | g >> 3 << 5 | b >> 3);
        }
    }
    if (d->owner_tex && surf != dst) gles_tex_dirty_level(obj_of(d->owner_tex), d->owner_level);
    gles_bind_target();
}
/* The guest wrote a surface's memory: refresh whatever the GPU holds for it. */
static void gles_surface_written(uint32_t surf) {
    Obj *s = obj_of(surf);
    if (gles_is_target(surf)) {
        Obj plain = *s; plain.usage = 0; plain.gl_name = 0; plain.owner_tex = 0;
        static uint32_t tmp;
        if (!tmp) tmp = mk_object(vt_surf, 17, K_SURF);
        plain.kind = K_SURF; *obj_of(tmp) = plain;
        gles_stretch_rect(tmp, NULL, surf, NULL, 1);
    } else if (s->owner_tex) gles_tex_dirty_level(obj_of(s->owner_tex), s->owner_level);
}
/* The game steps once per frame and expects a 60 Hz display; phones run at up to 120 Hz and the host build has no display at all.
 * Absolute deadlines, so a late frame does not push the following ones back. W32_HZ: another rate, 0 for none (tests). */
#ifdef __ANDROID__
/* Tells Android how long a frame took and how long it may take, so that the CPU clock follows the game (Android 13 and later). */
#include <dlfcn.h>
#include <sys/resource.h>
#include <unistd.h>
static void gles_hint(int64_t work) {
    static void *ses; static int (*report)(void *, int64_t); static int init;
    if (!init) {
        init = 1;
        setpriority(PRIO_PROCESS, 0, -8);
        void *lib = dlopen("libandroid.so", RTLD_NOW);
        void *(*mgr)(void) = lib ? (void *(*)(void))dlsym(lib, "APerformanceHint_getManager") : NULL;
        void *(*make)(void *, const int32_t *, size_t, int64_t) = lib ? (void *(*)(void *, const int32_t *, size_t, int64_t))dlsym(lib, "APerformanceHint_createSession") : NULL;
        report = lib ? (int (*)(void *, int64_t))dlsym(lib, "APerformanceHint_reportActualWorkDuration") : NULL;
        int32_t tid = (int32_t)gettid(); void *m = mgr ? mgr() : NULL;
        if (m && make && report) ses = make(m, &tid, 1, 12000000);      /* leave room for the compositor */
        w32_log("PERF: CPU clock hints %s", ses ? "on" : "not supported");
    }
    if (ses && work > 0) report(ses, work);
}
#endif
static int64_t gles_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000LL + t.tv_nsec; }
/* GPU time of one frame in 30 */
static GLuint g_query; static int g_query_state;
static void gles_gpu_frame(void) {
    if (!g_query) return;
    if (g_query_state == 1) { glEndQuery(0x88BF); g_query_state = 2; }
    else if (g_query_state == 2) {
        GLuint ok = 0, ns = 0; glGetQueryObjectuiv(g_query, GL_QUERY_RESULT_AVAILABLE, &ok);
        if (ok) { glGetQueryObjectuiv(g_query, GL_QUERY_RESULT, &ns); gst.gpu_ns += ns; gst.gpu_n++; g_query_state = 0; }
    } else if (gl.present_count % 30 == 0) { glBeginQuery(0x88BF, g_query); g_query_state = 1; }
}
static void gles_pace(void) {
    static struct timespec due; struct timespec now;
    static long period = -1;
    if (period < 0) { const char *e = getenv("W32_HZ"); int hz = e && *e ? atoi(e) : 60; period = hz > 0 ? 1000000000L / hz : 0; }
    if (!period) return;
    clock_gettime(CLOCK_MONOTONIC, &now);
    int64_t late = (now.tv_sec - due.tv_sec) * 1000000000LL + (now.tv_nsec - due.tv_nsec);
    if (late > 50000000LL || due.tv_sec == 0) due = now;
    else if (late < 0) {
        int give = w32_d3d_mt && w32_d3d_waiting;       /* do not keep the device while asleep */
        if (give) mt_release();
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &due, NULL);
        if (give) w32_d3d_enter();
    }
    due.tv_nsec += period;
    if (due.tv_nsec >= 1000000000) { due.tv_nsec -= 1000000000; due.tv_sec++; }
}
extern char w32_shot_path[600]; extern volatile int w32_shot_req;
#ifdef __ANDROID__
void w32_sound_away(int away) __attribute__((weak));
#endif
static void gles_present(void) {
    gles_make_current();
    gl.present_count++;
    { extern volatile int w32_trace_req; if (w32_trace_req == 1) { trace_wanted = (int)gl.present_count; w32_trace_req = 2; } else if (w32_trace_req) w32_trace_req = 0; }
    flat_update();
    if (gl.present_count <= 1) w32_log("GLES: present #1 tid=%lu", gles_tid());
    if (!gl.active) return;
    static int64_t frame_start;
    if (w32_skip_present && !w32_shot_req && w32_skip_present()) { frame_start = 0; return; }
#ifdef __ANDROID__
    if (g_sdl_window) {
        int dw = cur_w, dh = cur_h;
        SDL_GL_GetDrawableSize(g_sdl_window, &dw, &dh);
        if (dw > 0 && dh > 0) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, gl.fbo);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            glDisable(GL_SCISSOR_TEST);
            /* row 0 of our target is the top line, row 0 of the window is the bottom one; keep the aspect ratio */
            int vw = dw, vh = dw * cur_h / cur_w;
            if (vh > dh) { vh = dh; vw = dh * cur_w / cur_h; }
            if (!w32_flat_views) vw = (int)(vw * w32_flat_width() + .5f);
            int x0 = (dw - vw) / 2, y0 = (dh - vh) / 2;
            glColorMask(1, 1, 1, 1);
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            glBlitFramebuffer(0, 0, cur_w, cur_h, x0, y0 + vh, x0 + vw, y0, GL_COLOR_BUFFER_BIT,
                              vw == cur_w && vh == cur_h ? GL_NEAREST : GL_LINEAR);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            gles_bind_target();
        }
        gles_gpu_frame(); gles_frame_end();
        if (frame_start) gles_hint(gles_now() - frame_start);
        int64_t t1 = gles_now();
        SDL_GL_SwapWindow(g_sdl_window);
        gst.swap_ns += gles_now() - t1;
        /* Pumping here is what lets SDL park the game while the app is in the background: SDL puts the context of the thread that pumps aside before
         * Android takes the window away. So the thread that presents pumps, whichever it is (a loading screen has its own, W93), and draws nothing
         * more until the app is back; the others wait for the device. */
        static int away; int was = away; SDL_Event ev;
        do {
            while (SDL_PollEvent(&ev)) {
                if (ev.type == SDL_QUIT) { w32_log("SDL_QUIT"); _exit(0); }
                if (ev.type == SDL_APP_DIDENTERBACKGROUND) away = 1; else if (ev.type == SDL_APP_DIDENTERFOREGROUND) away = 0;
            }
            if (away != was) { if (w32_sound_away) w32_sound_away(away); was = away; }
            if (away) SDL_Delay(2);
        } while (away);
    }
#else
    gles_gpu_frame(); gles_frame_end();
#endif
    { int64_t t1 = gles_now(); gles_pace(); int64_t t2 = gles_now(); gst.pace_ns += t2 - t1;
      if (frame_start) { int64_t d = t2 - frame_start; if (d > gst.worst_ns) gst.worst_ns = d; if (d > 18500000) gst.slow++; }
      frame_start = t2; }
    if (!gl.dump_parsed) {
        gl.dump_parsed = 1;
        const char *e = getenv("FC3_GL_DUMP");
        if (e && *e) {
            char tmp[128];
            snprintf(tmp, sizeof tmp, "%s", e);
            char *save = NULL;
            for (char *tok = strtok_r(tmp, ",", &save); tok && gl.ndump < 16; tok = strtok_r(NULL, ",", &save)) {
                int v = atoi(tok);
                if (v > 0) gl.dump_list[gl.ndump++] = v;
            }
        }
    }
    int do_dump = w32_shot_req;
    for (int i = 0; i < gl.ndump; i++) if ((int)gl.present_count == gl.dump_list[i]) do_dump = 1;
    if (gl.present_count <= 3 || (gl.present_count % 3000) == 0 || do_dump)
        w32_log("GLES: present #%u draws=%u target=%#x main=%u off=%u fail=%u clears=%u lastclr=%08x/%u rtsw=%u vp=%d,%d,%d,%d",
                gl.present_count, gl.draws, gl.target_surf, gl.st_draw_main, gl.st_draw_off, gl.st_draw_fail,
                gl.st_clear, gl.last_clear, gl.last_clear_flags, gl.st_rt_switches,
                (int)g_viewport[0], (int)g_viewport[1], (int)g_viewport[2], (int)g_viewport[3]);
    if (gl.present_count <= 3 || (gl.present_count % 3000) == 0)
        w32_log("GLES: api cre_vs=%u set_vs=%u cre_ps=%u set_ps=%u cre_decl=%u set_decl=%u set_fvf=%u cur_vs=%#x cur_ps=%#x decl=%#x",
                n_cre_vs, n_set_vs, n_cre_ps, n_set_ps, n_cre_decl, n_set_decl, n_set_fvf, g_cur_vs, g_cur_ps, g_cur_decl);
    extern volatile int w32_rec;
    if (w32_rec > 0) {
        size_t n = (size_t)cur_w * (size_t)cur_h; uint8_t *px = gles_scratch(n * 4);
        FILE *f = fopen(w32_shot_path, "ab");
        glBindFramebuffer(GL_FRAMEBUFFER, gl.fbo);
        glReadPixels(0, 0, cur_w, cur_h, GL_RGBA, GL_UNSIGNED_BYTE, px);
        for (size_t i = 0; i < n; i++) memcpy(px + 3 * i, px + 4 * i, 3);
        if (f) { fwrite(px, 3, n, f); fclose(f); }
        gles_bind_target(); w32_rec--;
    }
    if (do_dump) {
        glBindFramebuffer(GL_FRAMEBUFFER, gl.fbo);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        size_t px = (size_t)cur_w * (size_t)cur_h;
        uint8_t *rgba = malloc(px * 4);
        if (rgba) {
            glReadPixels(0, 0, cur_w, cur_h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            size_t nz = 0; unsigned long long s0 = 0, s1 = 0, s2 = 0;
            for (size_t i = 0; i < px; ++i) {
                unsigned r = rgba[4*i], gg = rgba[4*i+1], b = rgba[4*i+2];
                if (r | gg | b) nz++;
                s0 += r; s1 += gg; s2 += b;
            }
            const char *dir = getenv("FC3_GL_DUMP_DIR");
            if (!dir) dir = "/tmp";
            char name[512];
            snprintf(name, sizeof(name), "%s/fc3_frame_%u.ppm", dir, gl.present_count);
            if (w32_shot_req) snprintf(name, sizeof(name), "%s", w32_shot_path);
            FILE *f = fopen(name, "wb");
            if (f) {
                fprintf(f, "P6 %d %d 255\n", cur_w, cur_h);
                for (size_t i = 0; i < px; ++i) fwrite(rgba + 4 * i, 1, 3, f);
                fclose(f);
                w32_log("GLES: dumped %s (%dx%d) nonzero=%zu/%zu avg=%.1f,%.1f,%.1f", name, cur_w, cur_h,
                        nz, px, (double)s0/px, (double)s1/px, (double)s2/px);
                w32_shot_req = 0;
            }
            free(rgba);
        }
    }
    GLenum err = gl.present_count % 60 == 0 ? glGetError() : 0;      /* asks a threaded driver to finish its work: not every frame */
    if (err && gl.errors++ < 8) w32_log("GLES: GL error %#x", err);
}
static void gles_stats_log(int n) {
    long khz = 0; int cpu = 0;
#ifdef __ANDROID__
    extern int sched_getcpu(void); cpu = sched_getcpu();
    char path[80]; snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", cpu);
    FILE *f = fopen(path, "r"); if (f) { if (fscanf(f, "%ld", &khz) != 1) khz = 0; fclose(f); }
#endif
    w32_log("PERF:   swap %.2f ms, spare %.2f ms, GPU %.2f ms, slow frames %u of %d, worst %.1f ms, core %d at %ld MHz", gst.swap_ns / 1e6 / n, gst.pace_ns / 1e6 / n,
            gst.gpu_n ? gst.gpu_ns / 1e6 / gst.gpu_n : 0., gst.slow, n, gst.worst_ns / 1e6, cpu, khz / 1000);
    double d = n;
    w32_log("PERF:   %.0f draws, %.1f copies %.0f KB, %.1f subdata %.0f KB, %.1f slices, %u stalls, %.1f constants, %.2f textures", (gl.draws - gst.draws) / d,
            gst.puts / d, gst.put_kb / d / 1024, gst.subs / d, gst.sub_kb / d / 1024, gst.moves / d, gst.stalls, gst.consts / d, gst.texs / d);
    memset(&gst, 0, sizeof gst); gst.draws = gl.draws;
}
