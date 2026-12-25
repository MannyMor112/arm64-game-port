/* d3d8_gles.inc - D3D8 fixed-function T&L + GLES3 raster backend (included at the end of d3d8.c).
 * Software vertex transform/lighting into clip-space, single GLES3 pass-through shader with D3D8 texture
 * stage state, render state mapping, texture decoding/upload and optional PPM frame dumps (HB_GL_DUMP). */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <pthread.h>
#include <math.h>
#ifdef __ANDROID__
#include <SDL.h>
#endif

static struct {
    int active, inited;
    EGLDisplay display;
    EGLContext context;
    EGLSurface surface;
#ifdef __ANDROID__
    SDL_Window *sdl_window;
    SDL_GLContext sdl_ctx;
#endif
    int width, height;
    GLuint fbo, color_rb, depth_rb;
    GLuint vao, vbo;
    GLuint program;
    GLint u_has_tex, u_cop, u_carg1, u_carg2, u_aop, u_aarg1, u_aarg2;
    GLint u_tfactor, u_alpha_test, u_alpha_func, u_alpha_ref;
    uint32_t target_surf, depth_surf;
    uint32_t present_count, draw_count, clear_count, fail_count;
    int dump_parsed, dump_list[16], ndump;
    unsigned errors;
    uint32_t fvf_seen[32]; int nfvf; int n3d_traced; int clear_logged; int nframe_traced; int nframe_traced2;
    uint64_t start_ms;
} hbgl;

static volatile uint64_t hb_last_3d_ms;
static uint64_t hb_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}
/* True while the game is rendering 3D geometry (i.e. gameplay / race), false on 2D menu screens.
 * Used by the Android UI to show the on-screen arrow pad only while navigating menus. */
int w32_hb_is_3d(void) {
    uint64_t t = hb_last_3d_ms;
    return t != 0 && (hb_ms() - t) < 1500;
}

static float hb_clamp01(float x) { return x < 0.f ? 0.f : x > 1.f ? 1.f : x; }
static unsigned hb_ch(float x) { return (unsigned)(hb_clamp01(x) * 255.f + 0.5f); }

static void hb_make_current(void) {
    if (!hbgl.active) return;
#ifdef __ANDROID__
    if (SDL_GL_GetCurrentContext() != hbgl.sdl_ctx) SDL_GL_MakeCurrent(hbgl.sdl_window, hbgl.sdl_ctx);
#else
    if (eglGetCurrentContext() != hbgl.context)
        eglMakeCurrent(hbgl.display, hbgl.surface, hbgl.surface, hbgl.context);
#endif
}

static void hb_log_once(const char *what, unsigned value) {
    static char seen[64][64];
    static unsigned n;
    char line[64];
    snprintf(line, sizeof line, "%s %#x", what, value);
    for (unsigned i = 0; i < n; i++) if (!strcmp(seen[i], line)) return;
    if (n < 64) snprintf(seen[n++], sizeof seen[0], "%s", line);
    w32_log("D8GL: %s", line);
}

/* ---- DXT decode ---- */
static uint32_t hb_565(unsigned v) {
    unsigned r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    return ((r * 255 / 31) << 16) | ((g * 255 / 63) << 8) | (b * 255 / 31);
}
static uint32_t hb_mix(uint32_t a, uint32_t b, unsigned n) {
    uint32_t r = 0;
    for (unsigned sh = 0; sh < 24; sh += 8)
        r |= ((((a >> sh) & 255) * (n - 1) + ((b >> sh) & 255)) / n) << sh;
    return r;
}
static void hb_dxt_block(const uint8_t *p, uint32_t fmt, uint32_t out[16]) {
    uint64_t alpha = 0;
    int bc1 = fmt == 0x31545844u;
    if (!bc1) { memcpy(&alpha, p, 8); p += 8; }
    uint16_t ca, cb; uint32_t sel;
    memcpy(&ca, p, 2); memcpy(&cb, p + 2, 2); memcpy(&sel, p + 4, 4);
    uint32_t col[4] = {hb_565(ca), hb_565(cb)};
    int transparent = bc1 && ca <= cb;
    col[2] = hb_mix(col[0], col[1], transparent ? 2 : 3);
    col[3] = transparent ? 0 : hb_mix(col[1], col[0], 3);
    unsigned tab[8] = {(unsigned)(alpha & 255), (unsigned)((alpha >> 8) & 255), 0, 0, 0, 0, 0, 255};
    unsigned n = tab[0] > tab[1] ? 7 : 5;
    for (unsigned i = 1; i < n; i++) tab[i + 1] = ((n - i) * tab[0] + i * tab[1]) / n;
    for (unsigned i = 0; i < 16; i++) {
        unsigned idx = (sel >> (2 * i)) & 3;
        unsigned a = (transparent && idx == 3) ? 0 : 255;
        if (fmt == 0x33545844u) a = ((alpha >> (4 * i)) & 15) * 17;
        if (fmt == 0x35545844u) a = tab[(alpha >> (16 + 3 * i)) & 7];
        out[i] = col[idx] | (a << 24);
    }
}

/* ---- EGL / GLES init ---- */
static int hb_gl_init(int w, int h) {
    if (hbgl.inited) return hbgl.active;
    hbgl.inited = 1;
    hbgl.start_ms = hb_ms();
    hbgl.width = w; hbgl.height = h;
    const char *dis = getenv("HB_GLES");
    if (dis && !strcmp(dis, "0")) return 0;
#ifdef __ANDROID__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) { w32_log("D8GL: SDL_Init failed: %s", SDL_GetError()); return 0; }
    hbgl.sdl_window = SDL_CreateWindow("Hamsterball", 0, 0, w, h, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN);
    if (!hbgl.sdl_window) { w32_log("D8GL: SDL_CreateWindow failed: %s", SDL_GetError()); return 0; }
    hbgl.sdl_ctx = SDL_GL_CreateContext(hbgl.sdl_window);
    if (!hbgl.sdl_ctx) { w32_log("D8GL: SDL_GL_CreateContext failed: %s", SDL_GetError()); return 0; }
    SDL_GL_MakeCurrent(hbgl.sdl_window, hbgl.sdl_ctx);
#else
    const char *client = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    hbgl.display = EGL_NO_DISPLAY;
    if (client && strstr(client, "EGL_MESA_platform_surfaceless")) {
        PFNEGLGETPLATFORMDISPLAYEXTPROC platform = (void *)eglGetProcAddress("eglGetPlatformDisplayEXT");
        if (platform) hbgl.display = platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    }
    if (hbgl.display == EGL_NO_DISPLAY) hbgl.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (hbgl.display == EGL_NO_DISPLAY || !eglInitialize(hbgl.display, NULL, NULL)) {
        hb_log_once("no EGL display", (unsigned)eglGetError());
        return 0;
    }
    EGLint attrs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
    EGLConfig cfg = NULL; EGLint ncfg = 0;
    if (!eglChooseConfig(hbgl.display, attrs, &cfg, 1, &ncfg) || !ncfg) {
        attrs[2] = EGL_NONE; eglChooseConfig(hbgl.display, attrs, &cfg, 1, &ncfg);
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint ver[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
    hbgl.context = eglCreateContext(hbgl.display, ncfg ? cfg : NULL, EGL_NO_CONTEXT, ver);
    if (hbgl.context == EGL_NO_CONTEXT) { hb_log_once("no GLES3 context", (unsigned)eglGetError()); return 0; }
    const char *ext = eglQueryString(hbgl.display, EGL_EXTENSIONS);
    hbgl.surface = EGL_NO_SURFACE;
    if (!ext || !strstr(ext, "EGL_KHR_surfaceless_context")) {
        EGLint sz[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        hbgl.surface = eglCreatePbufferSurface(hbgl.display, cfg, sz);
    }
    if (!eglMakeCurrent(hbgl.display, hbgl.surface, hbgl.surface, hbgl.context)) {
        hb_log_once("eglMakeCurrent failed", (unsigned)eglGetError());
        return 0;
    }
#endif
    w32_log("D8GL: %s | %s", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
    glGenFramebuffers(1, &hbgl.fbo);
    glGenRenderbuffers(1, &hbgl.color_rb);
    glGenRenderbuffers(1, &hbgl.depth_rb);
    glBindRenderbuffer(GL_RENDERBUFFER, hbgl.color_rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, hbgl.depth_rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, hbgl.fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, hbgl.color_rb);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, hbgl.depth_rb);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        hb_log_once("incomplete fbo", glCheckFramebufferStatus(GL_FRAMEBUFFER));
        return 0;
    }
    glGenVertexArrays(1, &hbgl.vao);
    glBindVertexArray(hbgl.vao);
    glGenBuffers(1, &hbgl.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, hbgl.vbo);
    glBufferData(GL_ARRAY_BUFFER, 4096 * 40, NULL, GL_STREAM_DRAW);

    static const char *vs =
        "#version 300 es\n"
        "precision highp float;\n"
        "layout(location=0) in vec4 a_pos;\n"
        "layout(location=1) in vec4 a_col;\n"
        "layout(location=2) in vec2 a_uv;\n"
        "out vec4 v_col; out vec2 v_uv;\n"
        "void main(){ gl_Position=a_pos; v_col=a_col; v_uv=a_uv; }\n";
    static const char *fs =
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform sampler2D s0;\n"
        "uniform int u_has_tex, u_cop, u_carg1, u_carg2, u_aop, u_aarg1, u_aarg2;\n"
        "uniform vec4 u_tfactor;\n"
        "uniform int u_alpha_test, u_alpha_func;\n"
        "uniform float u_alpha_ref;\n"
        "in vec4 v_col; in vec2 v_uv;\n"
        "layout(location=0) out vec4 fragColor;\n"
        "vec4 hb_arg(int a, vec4 diff, vec4 tex, vec4 tf){\n"
        "  int sel = a & 15; vec4 v;\n"
        "  if(sel==2) v=tex; else if(sel==3) v=tf; else if(sel==4) v=diff; else if(sel==1) v=diff; else v=diff;\n"
        "  if((a & 16)!=0) v = vec4(1.0)-v;\n"
        "  if((a & 32)!=0) v = vec4(v.rrr, v.a);\n"
        "  return v;\n"
        "}\n"
        "vec3 hb_op_rgb(int o, vec3 a1, vec3 a2){\n"
        "  if(o==2) return a1; if(o==3) return a2;\n"
        "  if(o==4) return a1*a2; if(o==5) return a1*a2*2.0; if(o==6) return a1*a2*4.0;\n"
        "  if(o==7) return a1+a2; if(o==8) return a1+a2-0.5; if(o==9) return (a1+a2-0.5)*2.0;\n"
        "  if(o==10) return a1-a2; if(o==11) return a1+a2-a1*a2;\n"
        "  if(o==13) return mix(a1,a2,a2.b); if(o==14) return mix(a1,a2,u_tfactor.a);\n"
        "  return a1*a2;\n"
        "}\n"
        "float hb_op_a(int o, float a1, float a2){\n"
        "  if(o==2) return a1; if(o==3) return a2;\n"
        "  if(o==4) return a1*a2; if(o==5) return a1*a2*2.0; if(o==6) return a1*a2*4.0;\n"
        "  if(o==7) return a1+a2; if(o==8) return a1+a2-0.5; if(o==9) return (a1+a2-0.5)*2.0;\n"
        "  if(o==10) return a1-a2; if(o==11) return a1+a2-a1*a2;\n"
        "  return a1*a2;\n"
        "}\n"
        "void main(){\n"
        "  vec4 tex = u_has_tex!=0 ? texture(s0, v_uv) : vec4(1.0);\n"
        "  vec4 diff = v_col; vec4 tf = u_tfactor;\n"
        "  vec4 r; r.a = hb_op_a(u_aop, hb_arg(u_aarg1,diff,tex,tf).a, hb_arg(u_aarg2,diff,tex,tf).a);\n"
        "  if(u_cop==1) { r.rgb = diff.rgb; if(u_aop==1) r.a = diff.a; }\n"
        "  else r.rgb = hb_op_rgb(u_cop, hb_arg(u_carg1,diff,tex,tf).rgb, hb_arg(u_carg2,diff,tex,tf).rgb);\n"
        "  r.rgb = clamp(r.rgb, 0.0, 1.0); r.a = clamp(r.a, 0.0, 1.0);\n"
        "  if(u_alpha_test!=0){\n"
        "    float av = r.a; float ref = u_alpha_ref;\n"
        "    bool pass = true;\n"
        "    if(u_alpha_func==1) pass=false; else if(u_alpha_func==2) pass=av<ref; else if(u_alpha_func==3) pass=av==ref;\n"
        "    else if(u_alpha_func==4) pass=av<=ref; else if(u_alpha_func==5) pass=av>ref; else if(u_alpha_func==6) pass=av!=ref;\n"
        "    else if(u_alpha_func==7) pass=av>=ref; else pass=true;\n"
        "    if(!pass) discard;\n"
        "  }\n"
        "  fragColor = r;\n"
        "}\n";
    GLuint v = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(v, 1, &vs, NULL); glCompileShader(v);
    GLint ok = 0; glGetShaderiv(v, GL_COMPILE_STATUS, &ok);
    if (!ok) { char l[1024]; glGetShaderInfoLog(v, sizeof l, NULL, l); w32_log("D8GL: vs compile failed: %s", l); return 0; }
    GLuint f = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(f, 1, &fs, NULL); glCompileShader(f);
    glGetShaderiv(f, GL_COMPILE_STATUS, &ok);
    if (!ok) { char l[1024]; glGetShaderInfoLog(f, sizeof l, NULL, l); w32_log("D8GL: fs compile failed: %s", l); return 0; }
    hbgl.program = glCreateProgram();
    glAttachShader(hbgl.program, v); glAttachShader(hbgl.program, f);
    glLinkProgram(hbgl.program);
    glGetProgramiv(hbgl.program, GL_LINK_STATUS, &ok);
    if (!ok) { char l[1024]; glGetProgramInfoLog(hbgl.program, sizeof l, NULL, l); w32_log("D8GL: link failed: %s", l); return 0; }
    glDeleteShader(v); glDeleteShader(f);
    glUseProgram(hbgl.program);
    hbgl.u_has_tex = glGetUniformLocation(hbgl.program, "u_has_tex");
    hbgl.u_cop = glGetUniformLocation(hbgl.program, "u_cop");
    hbgl.u_carg1 = glGetUniformLocation(hbgl.program, "u_carg1");
    hbgl.u_carg2 = glGetUniformLocation(hbgl.program, "u_carg2");
    hbgl.u_aop = glGetUniformLocation(hbgl.program, "u_aop");
    hbgl.u_aarg1 = glGetUniformLocation(hbgl.program, "u_aarg1");
    hbgl.u_aarg2 = glGetUniformLocation(hbgl.program, "u_aarg2");
    hbgl.u_tfactor = glGetUniformLocation(hbgl.program, "u_tfactor");
    hbgl.u_alpha_test = glGetUniformLocation(hbgl.program, "u_alpha_test");
    hbgl.u_alpha_func = glGetUniformLocation(hbgl.program, "u_alpha_func");
    hbgl.u_alpha_ref = glGetUniformLocation(hbgl.program, "u_alpha_ref");
    glUniform1i(glGetUniformLocation(hbgl.program, "s0"), 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glDisable(GL_CULL_FACE); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    hbgl.target_surf = 0; hbgl.depth_surf = 0;
    hbgl.active = 1;
#ifndef __ANDROID__
    eglMakeCurrent(hbgl.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
#endif
    return 1;
}

/* ---- texture decode/upload ---- */
static uint32_t hb_mipdim(uint32_t d, unsigned lvl) {
    uint32_t v = d ? d : 1;
    while (lvl-- && v > 1) v >>= 1;
    return v ? v : 1;
}
static uint8_t *hb_decode_tex(const uint8_t *src, uint32_t w, uint32_t h, uint32_t fmt, size_t *out_size) {
    size_t npix = (size_t)w * h;
    uint8_t *out = malloc(npix * 4);
    if (!out) return NULL;
    *out_size = npix * 4;
    int dxt = (fmt == 0x31545844u || fmt == 0x32545844u || fmt == 0x33545844u || fmt == 0x34545844u || fmt == 0x35545844u);
    if (dxt) {
        int bs = fmt == 0x31545844u ? 8 : 16;
        unsigned bw = (w + 3) / 4, bh = (h + 3) / 4;
        for (unsigned by = 0; by < bh; by++)
            for (unsigned bx = 0; bx < bw; bx++) {
                uint32_t px[16];
                hb_dxt_block(src + ((size_t)by * bw + bx) * bs, fmt, px);
                for (unsigned i = 0; i < 16; i++) {
                    unsigned x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                    if (x >= w || y >= h) continue;
                    uint32_t c = px[i];
                    uint8_t *q = out + 4 * ((size_t)y * w + x);
                    q[0] = (uint8_t)(c >> 16); q[1] = (uint8_t)(c >> 8); q[2] = (uint8_t)c; q[3] = (uint8_t)(c >> 24);
                }
            }
        return out;
    }
    unsigned bpp;
    switch (fmt) {
    case 20: bpp = 3; break;
    case 23: case 24: case 25: case 26: case 40: case 51: case 52: bpp = 2; break;
    case 21: case 22: case 27: case 29: case 30: case 31: case 50: case 28: case 41: bpp = 4; break;
    default: bpp = 4; break;
    }
    if (fmt == 28 || fmt == 41 || fmt == 50 || fmt == 52 || fmt == 40) bpp = 1;
    for (size_t i = 0; i < npix; i++) {
        uint8_t *q = out + 4 * i;
        const uint8_t *p = src + i * bpp;
        unsigned r = 255, g = 255, b = 255, a = 255;
        switch (fmt) {
        case 20: r = p[0]; g = p[1]; b = p[2]; break;
        case 21: case 22: b = p[0]; g = p[1]; r = p[2]; a = fmt == 22 ? 255 : p[3]; break;
        case 23: { unsigned v = p[0] | p[1] << 8; r = ((v >> 11) & 31) * 255 / 31; g = ((v >> 5) & 63) * 255 / 63; b = (v & 31) * 255 / 31; break; }
        case 24: case 25: { unsigned v = p[0] | p[1] << 8; r = ((v >> 10) & 31) * 255 / 31; g = ((v >> 5) & 31) * 255 / 31; b = (v & 31) * 255 / 31; a = (fmt == 25 && !(v & 0x8000)) ? 0 : 255; break; }
        case 26: { unsigned v = p[0] | p[1] << 8; a = ((v >> 12) & 15) * 17; r = ((v >> 8) & 15) * 17; g = ((v >> 4) & 15) * 17; b = (v & 15) * 17; break; }
        case 27: { unsigned v = p[0] | p[1] << 8; r = ((v >> 5) & 7) * 255 / 7; g = ((v >> 2) & 7) * 255 / 7; b = (v & 3) * 85; break; }
        case 28: a = p[0]; r = g = b = 0; break;
        case 29: { unsigned v = p[0] | p[1] << 8 | p[2] << 16 | p[3] << 24; a = (v >> 24) & 255; r = ((v >> 21) & 7) * 255 / 7; g = ((v >> 18) & 7) * 255 / 7; b = ((v >> 16) & 3) * 85; break; }
        case 30: { unsigned v = p[0] | p[1] << 8; r = ((v >> 8) & 15) * 17; g = ((v >> 4) & 15) * 17; b = (v & 15) * 17; break; }
        case 50: r = g = b = p[0]; break;
        case 51: r = g = b = p[0]; a = p[1]; break;
        case 52: { r = g = b = (p[0] & 15) * 17; a = (p[0] >> 4) * 17; break; }
        case 40: r = g = b = 0; a = 255; break;
        case 41: r = g = b = 255; a = 255; break;
        default: hb_log_once("texture fmt", fmt); q[0] = 255; q[1] = 0; q[2] = 255; q[3] = 255; continue;
        }
        q[0] = (uint8_t)r; q[1] = (uint8_t)g; q[2] = (uint8_t)b; q[3] = (uint8_t)a;
    }
    return out;
}

static int hb_tex_upload(Obj *t) {
    if (!t || !t->w || !t->h) return 0;
    if (!t->gl_name) {
        GLenum target = t->kind == K_D8CUBE ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
        glGenTextures(1, &t->gl_name);
        glBindTexture(target, t->gl_name);
        t->gl_dirty = 1;
    }
    GLenum target = t->kind == K_D8CUBE ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    glBindTexture(target, t->gl_name);
    if (t->gl_dirty) {
        int faces = t->kind == K_D8CUBE ? 6 : 1;
        uint32_t lv = t->levels ? t->levels : 1;
        if (lv > 16) lv = 16;
        for (int f = 0; f < faces; f++) {
            for (uint32_t l = 0; l < lv; l++) {
                uint32_t lw = hb_mipdim(t->w, l), lh = t->kind == K_D8CUBE ? hb_mipdim(t->w, l) : hb_mipdim(t->h, l);
                uint64_t off = (uint64_t)level_offset(t, l);
                if (t->kind == K_D8CUBE) off += (uint64_t)f * tex_image_size(hb_mipdim(t->w, l), hb_mipdim(t->w, l), t->fmt);
                const uint8_t *src = t->data ? (const uint8_t *)(uintptr_t)(t->data + (uint32_t)off) : NULL;
                if (!src) { src = (const uint8_t *)calloc(1, (size_t)lw * lh * 4); }
                size_t sz = 0;
                uint8_t *rgba = hb_decode_tex(src, lw, lh, t->fmt, &sz);
                GLenum tg = t->kind == K_D8CUBE ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + f : GL_TEXTURE_2D;
                if (rgba) {
                    glTexImage2D(tg, (GLint)l, GL_RGBA8, (GLsizei)lw, (GLsizei)lh, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
                    free(rgba);
                } else {
                    glTexImage2D(tg, (GLint)l, GL_RGBA8, (GLsizei)lw, (GLsizei)lh, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
                }
            }
        }
        glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, (GLint)(lv - 1));
        t->gl_dirty = 0;
    }
    return 1;
}

static void hb_tex_bind(unsigned stage, uint32_t tex_obj) {
    glActiveTexture(GL_TEXTURE0 + stage);
    if (!tex_obj) { glBindTexture(GL_TEXTURE_2D, 0); return; }
    Obj *t = obj_of(tex_obj);
    if (!t || t->magic != 0x38443344u) { glBindTexture(GL_TEXTURE_2D, 0); return; }
    hb_tex_upload(t);
    glBindTexture(GL_TEXTURE_2D, t->gl_name);
    uint32_t *ts = stage < 16 ? g_tex_stage[stage] : g_tex_stage[0];
    GLenum aw = (ts[13] == 3 || ts[13] == 4) ? GL_CLAMP_TO_EDGE : ts[13] == 2 ? GL_MIRRORED_REPEAT : GL_REPEAT;
    GLenum ah = (ts[14] == 3 || ts[14] == 4) ? GL_CLAMP_TO_EDGE : ts[14] == 2 ? GL_MIRRORED_REPEAT : GL_REPEAT;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (GLint)aw);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (GLint)ah);
    GLint mag = ts[17] == 2 ? GL_LINEAR : GL_NEAREST;
    GLint minf = ts[18] == 2 ? GL_LINEAR : GL_NEAREST;
    if (ts[19] == 1) minf = ts[18] == 2 ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
    else if (ts[19] == 2) minf = ts[18] == 2 ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minf);
}

/* ---- state helpers ---- */
static GLenum hb_compare(uint32_t f) {
    static const GLenum m[] = {GL_ALWAYS, GL_NEVER, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER, GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS};
    return f < 9 ? m[f] : GL_ALWAYS;
}
static GLenum hb_blend(uint32_t b, int alpha_rt) {
    switch (b) {
    case 1: return GL_ZERO;
    case 2: return GL_ONE;
    case 3: return GL_SRC_COLOR;
    case 4: return GL_ONE_MINUS_SRC_COLOR;
    case 5: case 12: return GL_SRC_ALPHA;
    case 6: case 13: return GL_ONE_MINUS_SRC_ALPHA;
    case 7: return alpha_rt ? GL_DST_ALPHA : GL_ONE;
    case 8: return alpha_rt ? GL_ONE_MINUS_DST_ALPHA : GL_ZERO;
    case 9: return GL_DST_COLOR;
    case 10: return GL_ONE_MINUS_DST_COLOR;
    case 11: return GL_SRC_ALPHA_SATURATE;
    default: return GL_ONE;
    }
}
static GLenum hb_blendop(uint32_t op) {
    switch (op) {
    case 2: return GL_FUNC_SUBTRACT;
    case 3: return GL_FUNC_REVERSE_SUBTRACT;
    case 4: return GL_MIN;
    case 5: return GL_MAX;
    default: return GL_FUNC_ADD;
    }
}
static GLenum hb_stencilop(uint32_t op) {
    static const GLenum m[] = {GL_KEEP, GL_KEEP, GL_ZERO, GL_REPLACE, GL_INCR, GL_DECR, GL_INVERT, GL_INCR_WRAP, GL_DECR_WRAP};
    return op < 9 ? m[op] : GL_KEEP;
}
static float hb_state_f(unsigned idx) { float f; uint32_t v = g_render_states[idx & 255]; memcpy(&f, &v, 4); return f; }

static void hb_apply_state(void) {
    const uint32_t *s = g_render_states;
    const uint32_t *v = g_viewport;
    glViewport((GLint)v[0], (GLint)v[1], (GLsizei)v[2], (GLsizei)v[3]);
    float zmin, zmax; memcpy(&zmin, &v[4], 4); memcpy(&zmax, &v[5], 4);
    glDepthRangef(zmin, zmax);
    uint32_t cw = s[168];
    glColorMask((cw & 1) ? GL_TRUE : GL_FALSE, (cw & 2) ? GL_TRUE : GL_FALSE,
                (cw & 4) ? GL_TRUE : GL_FALSE, (cw & 8) ? GL_TRUE : GL_FALSE);
    if (s[7]) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    glDepthMask(s[14] ? GL_TRUE : GL_FALSE);
    glDepthFunc(hb_compare(s[23]));
    if (s[22] == 2 || s[22] == 3) {
        glEnable(GL_CULL_FACE);
        glCullFace(s[22] == 2 ? GL_BACK : GL_FRONT);
    } else glDisable(GL_CULL_FACE);
    if (getenv("HB_NOCULL")) glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
    if (s[27]) {
        glEnable(GL_BLEND);
        uint32_t src = s[19], dst = s[20];
        if (src == 12) { src = 5; dst = 5; }
        if (src == 13) { src = 6; dst = 6; }
        glBlendFunc(hb_blend(src, 0), hb_blend(dst, 0));
        glBlendEquation(hb_blendop(s[171]));
    } else glDisable(GL_BLEND);
    if (s[52]) {
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(hb_compare(s[56]), (GLint)s[57], s[58]);
        glStencilOp(hb_stencilop(s[53]), hb_stencilop(s[54]), hb_stencilop(s[55]));
        glStencilMask(s[59]);
    } else glDisable(GL_STENCIL_TEST);
    glUniform1i(hbgl.u_has_tex, 0);
    glUniform1i(hbgl.u_cop, 4); glUniform1i(hbgl.u_carg1, 2); glUniform1i(hbgl.u_carg2, 0);
    glUniform1i(hbgl.u_aop, 4); glUniform1i(hbgl.u_aarg1, 2); glUniform1i(hbgl.u_aarg2, 0);
    glUniform1i(hbgl.u_alpha_test, s[15] ? 1 : 0);
    glUniform1i(hbgl.u_alpha_func, (GLint)s[25]);
    glUniform1f(hbgl.u_alpha_ref, (float)(s[24] & 255) / 255.f);
    uint32_t tf = s[60];
    glUniform4f(hbgl.u_tfactor, (tf >> 16 & 255) / 255.f, (tf >> 8 & 255) / 255.f, (tf & 255) / 255.f, (tf >> 24) / 255.f);
}

/* ---- CPU vertex processing ---- */
typedef struct { float x, y, z, w, r, g, b, a, u, v; } HbVtx;
static HbVtx *hb_vbuf; static size_t hb_vcap;

static HbVtx *hb_alloc_verts(size_t n) {
    if (n > hb_vcap) {
        size_t nc = hb_vcap ? hb_vcap * 2 : 4096;
        while (nc < n) nc *= 2;
        HbVtx *nv = realloc(hb_vbuf, nc * sizeof(HbVtx));
        if (!nv) return NULL;
        hb_vbuf = nv; hb_vcap = nc;
    }
    return hb_vbuf;
}

static int hb_fvf_parse(uint32_t fvf, int *has_normal, int *has_diffuse, int *has_spec, int *npos, int *ntex,
                        int tex_size[8], uint32_t *voff_n, uint32_t *voff_diff, uint32_t *voff_spec,
                        uint32_t *voff_tex) {
    uint32_t pm = fvf & 0x000E;
    int psize = 0;
    if (pm == 0x2) psize = 3;
    else if (pm == 0x4) psize = 4;
    else if (pm >= 0x6) psize = 3 + (int)((pm - 0x4) / 2); /* XYZB1..B5 */
    else return 0;
    uint32_t off = (uint32_t)psize * 4;
    *npos = pm == 0x4 ? 4 : 3; /* 4 only for XYZRHW */
    *has_normal = (fvf & 0x10) != 0;
    *has_diffuse = (fvf & 0x40) != 0;
    *has_spec = (fvf & 0x80) != 0;
    *voff_n = off; if (*has_normal) off += 12;
    if (fvf & 0x20) off += 4; /* PSIZE */
    *voff_diff = off; if (*has_diffuse) off += 4;
    *voff_spec = off; if (*has_spec) off += 4;
    int nt = (int)((fvf >> 8) & 0xF);
    *ntex = nt;
    *voff_tex = off;
    for (int i = 0; i < nt && i < 8; i++) {
        int code = (int)((fvf >> (16 + 2 * i)) & 3);
        tex_size[i] = code == 0 ? 2 : code == 3 ? 1 : code == 1 ? 3 : 4;
        off += (uint32_t)tex_size[i] * 4;
    }
    return 1;
}

static void hb_mul4(const float *a, const float *b, float *o) {
    float t[16];
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[r * 4 + k] * b[k * 4 + c];
            t[r * 4 + c] = s;
        }
    memcpy(o, t, 64);
}
static void hb_mul4v(const float *m, const float v[4], float o[4]) {
    for (int c = 0; c < 4; c++)
        o[c] = v[0] * m[c] + v[1] * m[4 + c] + v[2] * m[8 + c] + v[3] * m[12 + c];
}

static void hb_lighting(const float *pw, const float *nw, const float mdiff[4], const float mamb[4], const float mspec[4], const float memis[4], float power, float diff[4], float spec[4]) {
    const uint32_t *s = g_render_states;
    if (!(power > 0) || power > 128) power = 1;
    /* ambient: global + enabled light ambient */
    float amb[3];
    uint32_t ga = s[139];
    amb[0] = (ga >> 16 & 255) / 255.f; amb[1] = (ga >> 8 & 255) / 255.f; amb[2] = (ga & 255) / 255.f;
    for (int i = 0; i < 8; i++) {
        if (!g_light_enabled[i]) continue;
        const float *l = (const float *)(const void *)(uintptr_t)g_lights[i];
        amb[0] += l[9]; amb[1] += l[10]; amb[2] += l[11];
    }
    float out_d[3] = {memis[0] + mamb[0] * amb[0], memis[1] + mamb[1] * amb[1], memis[2] + mamb[2] * amb[2]};
    float out_s[3] = {0, 0, 0};
    /* view vector in world space */
    float eye[3] = {0, 0, 0};
    {
        const float *V = (const float *)(const void *)(uintptr_t)g_transform[2];
        /* camera position in world = inverse(V) translation = -row3? compute inverse 3x3 transpose approx:
           world-to-view row-vector: p_view = p_world * V; camera at V^-1 origin: solve t*V = 0 => t = -V[3][0..2] * inv(V3x3) */
        float m[9] = {V[0],V[1],V[2], V[4],V[5],V[6], V[8],V[9],V[10]};
        float det = m[0]*(m[4]*m[8]-m[5]*m[7]) - m[1]*(m[3]*m[8]-m[5]*m[6]) + m[2]*(m[3]*m[7]-m[4]*m[6]);
        if (fabsf(det) > 1e-12f) {
            float invdet = 1.f / det;
            float im[9];
            im[0]=(m[4]*m[8]-m[5]*m[7])*invdet; im[1]=(m[2]*m[7]-m[1]*m[8])*invdet; im[2]=(m[1]*m[5]-m[2]*m[4])*invdet;
            im[3]=(m[5]*m[6]-m[3]*m[8])*invdet; im[4]=(m[0]*m[8]-m[2]*m[6])*invdet; im[5]=(m[2]*m[3]-m[0]*m[5])*invdet;
            im[6]=(m[3]*m[7]-m[4]*m[6])*invdet; im[7]=(m[1]*m[6]-m[0]*m[7])*invdet; im[8]=(m[0]*m[4]-m[1]*m[3])*invdet;
            /* camera pos = -T3 * inv(M) with row vectors => for each j: sum_k -V[12+k] * im[k*3 + j]? */
            for (int j = 0; j < 3; j++) eye[j] = -(V[12]*im[j] + V[13]*im[3 + j] + V[14]*im[6 + j]);
        }
    }
    float Vdir[3] = {eye[0] - pw[0], eye[1] - pw[1], eye[2] - pw[2]};
    float vl = sqrtf(Vdir[0]*Vdir[0] + Vdir[1]*Vdir[1] + Vdir[2]*Vdir[2]);
    if (vl > 1e-8f) { Vdir[0] /= vl; Vdir[1] /= vl; Vdir[2] /= vl; }
    for (int i = 0; i < 8; i++) {
        if (!g_light_enabled[i]) continue;
        const float *l = (const float *)(const void *)(uintptr_t)g_lights[i];
        uint32_t type = *(const uint32_t *)(const void *)(uintptr_t)g_lights[i];
        float L[3], att = 1.f;
        if (type == 3) { /* directional */
            L[0] = -l[16]; L[1] = -l[17]; L[2] = -l[18];
            float ll = sqrtf(L[0]*L[0] + L[1]*L[1] + L[2]*L[2]);
            if (ll < 1e-8f) continue;
            L[0] /= ll; L[1] /= ll; L[2] /= ll;
        } else {
            L[0] = l[13] - pw[0]; L[1] = l[14] - pw[1]; L[2] = l[15] - pw[2];
            float d = sqrtf(L[0]*L[0] + L[1]*L[1] + L[2]*L[2]);
            if (d < 1e-8f) continue;
            if (d > l[19] && l[19] > 0) continue;
            L[0] /= d; L[1] /= d; L[2] /= d;
            float a0 = l[21], a1 = l[22], a2 = l[23];
            float den = a0 + a1 * d + a2 * d * d;
            att = den > 1e-8f ? 1.f / den : 0.f;
            if (type == 2) { /* spot */
                float dx = l[16], dy = l[17], dz = l[18];
                float dl = sqrtf(dx*dx + dy*dy + dz*dz);
                if (dl > 1e-8f) { dx /= dl; dy /= dl; dz /= dl; }
                float cosang = -(L[0]*dx + L[1]*dy + L[2]*dz);
                float phi = l[25] * 0.5f, theta = l[24] * 0.5f;
                if (cosang < cosf(phi)) continue;
                if (cosang < cosf(theta)) {
                    float t = (cosang - cosf(phi)) / (cosf(theta) - cosf(phi) + 1e-8f);
                    att *= powf(t, l[20] > 0 ? l[20] : 1.f);
                }
            }
        }
        float ndl = nw[0]*L[0] + nw[1]*L[1] + nw[2]*L[2];
        if (ndl > 0) {
            for (int c = 0; c < 3; c++)
                out_d[c] += mdiff[c] * l[1 + c] * ndl * att;
        }
        if (s[29] > 0 && (mspec[0] + mspec[1] + mspec[2]) > 0) {
            float H[3] = {L[0] + Vdir[0], L[1] + Vdir[1], L[2] + Vdir[2]};
            float hl = sqrtf(H[0]*H[0] + H[1]*H[1] + H[2]*H[2]);
            if (hl > 1e-8f) { H[0] /= hl; H[1] /= hl; H[2] /= hl;
                float ndh = nw[0]*H[0] + nw[1]*H[1] + nw[2]*H[2];
                if (ndh > 0) {
                    float sp = powf(ndh, power);
                    for (int c = 0; c < 3; c++) out_s[c] += mspec[c] * l[5 + c] * sp * att;
                }
            }
        }
    }
    diff[0] = hb_clamp01(out_d[0]); diff[1] = hb_clamp01(out_d[1]); diff[2] = hb_clamp01(out_d[2]); diff[3] = 1.f;
    spec[0] = hb_clamp01(out_s[0]); spec[1] = hb_clamp01(out_s[1]); spec[2] = hb_clamp01(out_s[2]); spec[3] = 1.f;
}

/* Convert guest vertex stream to clip-space HbVtx array. Returns vertex count (0 on failure). */
static uint32_t hb_process_verts(const uint8_t *base, uint32_t stride, uint32_t count, uint32_t fvf, int indexed,
                                 const void *idxdata, uint32_t idxfmt, int32_t base_vertex) {
    int has_n, has_d, has_s, npos, ntex;
    int texsz[8]; uint32_t offn, offd, offs, offt;
    if (!hb_fvf_parse(fvf, &has_n, &has_d, &has_s, &npos, &ntex, texsz, &offn, &offd, &offs, &offt)) {
        hb_log_once("FVF unsupported", fvf);
        return 0;
    }
    if (!stride) {
        /* derive canonical stride */
        stride = (uint32_t)((fvf & 4) ? 16 : 12) + (has_n ? 12 : 0) + ((fvf & 0x20) ? 4 : 0) +
                 (has_d ? 4 : 0) + (has_s ? 4 : 0);
        for (int i = 0; i < ntex && i < 8; i++) stride += texsz[i] * 4;
    }
    HbVtx *out = hb_alloc_verts(count);
    if (!out) return 0;
    int rhw = (fvf & 0x000E) == 0x0004;
    int lit = g_render_states[137] != 0;
    float W[16], V[16], P[16], WV[16], WVP[16];
    memcpy(W, g_transform[256], 64); memcpy(V, g_transform[2], 64); memcpy(P, g_transform[3], 64);
    hb_mul4(W, V, WV); hb_mul4(WV, P, WVP);
    if (lit && !has_n) { /* default normal */ }
    for (uint32_t i = 0; i < count; i++) {
        uint32_t vidx = i;
        if (indexed) {
            if (idxfmt == 101) vidx = ((const uint16_t *)idxdata)[i];
            else vidx = ((const uint32_t *)idxdata)[i];
            if (base_vertex > 0) vidx = (uint32_t)((int32_t)vidx + base_vertex);
        }
        const uint8_t *vp = base + (size_t)vidx * stride;
        float px, py, pz, pw = 1.f;
        memcpy(&px, vp, 4); memcpy(&py, vp + 4, 4); memcpy(&pz, vp + 8, 4);
        if (rhw) memcpy(&pw, vp + 12, 4);
        HbVtx *v = &out[i];
        float col[4] = {1, 1, 1, 1};
        if (has_d) { const uint8_t *cp = vp + offd; col[0] = cp[2] / 255.f; col[1] = cp[1] / 255.f; col[2] = cp[0] / 255.f; col[3] = cp[3] / 255.f; }
        float uv[2] = {0, 0};
        if (ntex > 0) {
            memcpy(&uv[0], vp + offt, 4);
            if (texsz[0] >= 2) memcpy(&uv[1], vp + offt + 4, 4);
        }
        if (rhw) {
            float vx = g_viewport[0], vy = g_viewport[1], vw = g_viewport[2], vh = g_viewport[3];
            if (!vw) vw = (float)hbgl.width; if (!vh) vh = (float)hbgl.height;
            float ndcx = ((px - vx) / vw) * 2.f - 1.f;
            float ndcy = 1.f - ((py - vy) / vh) * 2.f;
            v->x = ndcx * pw; v->y = ndcy * pw;
            v->z = (pz * 2.f - 1.f) * pw; v->w = pw;
        } else {
            float p4[4] = {px, py, pz, 1.f};
            float clip[4];
            hb_mul4v(WVP, p4, clip);
            v->x = clip[0]; v->y = clip[1];
            v->z = clip[2] * 2.f - clip[3]; /* D3D z [0,w] -> GL z [-w,w] */
            v->w = clip[3];
            if (lit) {
                float nw[3] = {0, 0, 1};
                if (has_n) {
                    float nx, ny, nz; memcpy(&nx, vp + offn, 4); memcpy(&ny, vp + offn + 4, 4); memcpy(&nz, vp + offn + 8, 4);
                    /* normal * world 3x3 */
                    float t0 = nx*W[0] + ny*W[4] + nz*W[8];
                    float t1 = nx*W[1] + ny*W[5] + nz*W[9];
                    float t2 = nx*W[2] + ny*W[6] + nz*W[10];
                    float nl = sqrtf(t0*t0 + t1*t1 + t2*t2);
                    if (nl > 1e-8f) { nw[0] = t0 / nl; nw[1] = t1 / nl; nw[2] = t2 / nl; }
                }
                float pw_w[4], pworld[4];
                hb_mul4v(W, p4, pw_w);
                pworld[0] = pw_w[0]; pworld[1] = pw_w[1]; pworld[2] = pw_w[2];
                float diff[4], spec[4];
                const float *mf = (const float *)(const void *)(uintptr_t)g_material;
                float mdiff[4], mamb[4], mspec[4], memis[4];
                memcpy(mdiff, mf + 0, 16); memcpy(mamb, mf + 4, 16); memcpy(mspec, mf + 8, 16); memcpy(memis, mf + 12, 16);
                float power = mf[16];
                /* material color source selection (0=material, 1=vertex diffuse, 2=vertex specular) */
                uint32_t dsrc = g_render_states[145], asrc = g_render_states[146];
                uint32_t ssrc = g_render_states[147], esrc = g_render_states[148];
                float vcol[4] = {1,1,1,1};
                if (has_d) { const uint8_t *cp = vp + offd; vcol[0]=cp[2]/255.f; vcol[1]=cp[1]/255.f; vcol[2]=cp[0]/255.f; vcol[3]=cp[3]/255.f; }
                if (!g_render_states[141]) { dsrc = asrc = ssrc = esrc = 0; }
                const uint8_t *sp = has_s ? vp + offs : NULL;
                if (dsrc == 1 && has_d) memcpy(mdiff, vcol, 16);
                else if (dsrc == 2 && sp) { mdiff[0]=sp[2]/255.f; mdiff[1]=sp[1]/255.f; mdiff[2]=sp[0]/255.f; mdiff[3]=sp[3]/255.f; }
                if (asrc == 1 && has_d) memcpy(mamb, vcol, 16);
                else if (asrc == 2 && sp) { mamb[0]=sp[2]/255.f; mamb[1]=sp[1]/255.f; mamb[2]=sp[0]/255.f; mamb[3]=sp[3]/255.f; }
                if (ssrc == 1 && has_d) memcpy(mspec, vcol, 16);
                else if (ssrc == 2 && sp) { mspec[0]=sp[2]/255.f; mspec[1]=sp[1]/255.f; mspec[2]=sp[0]/255.f; mspec[3]=sp[3]/255.f; }
                if (esrc == 1 && has_d) memcpy(memis, vcol, 16);
                else if (esrc == 2 && sp) { memis[0]=sp[2]/255.f; memis[1]=sp[1]/255.f; memis[2]=sp[0]/255.f; memis[3]=sp[3]/255.f; }
                hb_lighting(pworld, nw, mdiff, mamb, mspec, memis, power, diff, spec);
                col[0] = diff[0]; col[1] = diff[1]; col[2] = diff[2]; col[3] = diff[3];
                if (g_render_states[29]) { col[0] = hb_clamp01(col[0]+spec[0]); col[1] = hb_clamp01(col[1]+spec[1]); col[2] = hb_clamp01(col[2]+spec[2]); }
            } else if (!has_d) {
                const float *mf = (const float *)(const void *)(uintptr_t)g_material;
                col[0] = mf[0]; col[1] = mf[1]; col[2] = mf[2]; col[3] = mf[3];
            }
        }
        v->r = col[0]; v->g = col[1]; v->b = col[2]; v->a = col[3];
        v->u = uv[0]; v->v = uv[1];
    }
    return count;
}

static GLenum hb_mode(uint32_t type, uint32_t prims, GLsizei *count) {
    switch (type) {
    case 1: *count = (GLsizei)prims; return GL_POINTS;
    case 2: *count = (GLsizei)(2 * prims); return GL_LINES;
    case 3: *count = (GLsizei)(prims + 1); return GL_LINE_STRIP;
    case 4: *count = (GLsizei)(3 * prims); return GL_TRIANGLES;
    case 5: *count = (GLsizei)(prims + 2); return GL_TRIANGLE_STRIP;
    case 6: *count = (GLsizei)(prims + 2); return GL_TRIANGLE_FAN;
    default: *count = 0; return GL_NONE;
    }
}

static int hb_submit(const uint8_t *base, uint32_t stride, uint32_t nverts, uint32_t fvf, int indexed,
                     const void *idx, uint32_t idxfmt, int32_t base_vertex, GLenum mode, GLsizei drawcount) {
    if (!hbgl.active) return 0;
    hb_make_current();
    if (!base || !nverts) return 0;
    if (fvf != 0x144) hb_last_3d_ms = hb_ms(); /* 3D (in-race) vertex stream */
    {
        const char *tp = getenv("HB_TRACE_PRESENT");
        if (getenv("HB_LIGHTS_TRACE") && atoi(getenv("HB_LIGHTS_TRACE")) == (int)hbgl.present_count && hbgl.nframe_traced == 0) {
            int nl = 0; for (int i = 0; i < 8; i++) if (g_light_enabled[i]) nl++;
            w32_log("D8LIGHTS enabled=%d amb=%08x l0en=%u l0type=%u pos=%g,%g,%g dir=%g,%g,%g diff=%g,%g,%g", nl, g_render_states[139], g_light_enabled[0], g_lights[0][0],
                ((const float*)(uintptr_t)g_lights[0])[13],((const float*)(uintptr_t)g_lights[0])[14],((const float*)(uintptr_t)g_lights[0])[15],
                ((const float*)(uintptr_t)g_lights[0])[16],((const float*)(uintptr_t)g_lights[0])[17],((const float*)(uintptr_t)g_lights[0])[18],
                ((const float*)(uintptr_t)g_lights[0])[1],((const float*)(uintptr_t)g_lights[0])[2],((const float*)(uintptr_t)g_lights[0])[3]);
        }
        if (tp && atoi(tp) == (int)hbgl.present_count && hbgl.nframe_traced < 120) {
            hbgl.nframe_traced++;
            Obj *to = g_textures[0] ? obj_of(g_textures[0]) : 0;
            float f0[8] = {0}; memcpy(f0, base, stride < 32 ? stride : 32);
            w32_log("D8FRAME #%d fvf=%#x stride=%u nv=%u mode=%#x dc=%d idx=%d tex=%#x(%ux%u fmt=%#x) rs7=%u rs14=%u rs22=%u rs23=%u rs27=%u rs137=%u rs141=%u rs145=%u rs146=%u tss1=%u tss2=%u tss3=%u tss4=%u tss13=%u tss17=%u tss18=%u tss19=%u mat=%g,%g,%g,%g tf=%08x v0=%g,%g,%g",
                    hbgl.nframe_traced, fvf, stride, nverts, (unsigned)mode, drawcount, indexed,
                    g_textures[0], to ? to->w : 0, to ? to->h : 0, to ? to->fmt : 0,
                    g_render_states[7], g_render_states[14], g_render_states[22], g_render_states[23], g_render_states[27],
                    g_render_states[137], g_render_states[141], g_render_states[145], g_render_states[146],
                    g_tex_stage[0][1], g_tex_stage[0][2], g_tex_stage[0][3], g_tex_stage[0][4],
                    g_tex_stage[0][13], g_tex_stage[0][17], g_tex_stage[0][18], g_tex_stage[0][19],
                    ((const float*)(uintptr_t)g_material)[0], ((const float*)(uintptr_t)g_material)[1],
                    ((const float*)(uintptr_t)g_material)[2], ((const float*)(uintptr_t)g_material)[3], g_render_states[60],
                    f0[0], f0[1], f0[2]);
        }
    }
    if (fvf != 0x144 && g_textures[0] && getenv("HB_TEX3D")) {
        static uint32_t seen[64]; static int nseen;
        Obj *to = obj_of(g_textures[0]);
        int f = 0; for (int i = 0; i < nseen; i++) if (seen[i] == g_textures[0]) f = 1;
        if (!f && nseen < 64) {
            seen[nseen++] = g_textures[0];
            w32_log("TEX3D present=%u tex=%#x %ux%u fmt=%#x nv=%u idx=%d fvf=%#x mat=%g,%g,%g,%g rs137=%u rs141=%u rs139=%08x", hbgl.present_count, g_textures[0], to->w, to->h, to->fmt, nverts, indexed, fvf,
                ((const float*)(uintptr_t)g_material)[0],((const float*)(uintptr_t)g_material)[1],((const float*)(uintptr_t)g_material)[2],((const float*)(uintptr_t)g_material)[3],
                g_render_states[137], g_render_states[141], g_render_states[139]);
            if (to->data && to->w && to->h && to->w*to->h <= 16) {
                const uint8_t *tp = (const uint8_t*)(uintptr_t)to->data;
                char buf[256]; int o = 0;
                for (uint32_t i = 0; i < to->w*to->h && o < 240; i++) o += snprintf(buf+o, sizeof buf-o, " %02x%02x%02x%02x", tp[4*i],tp[4*i+1],tp[4*i+2],tp[4*i+3]);
                w32_log("  texbytes:%s", buf);
            }
            for (uint32_t i = 0; i < nverts && i < 6 && indexed; i++) {
                uint16_t vi = ((const uint16_t*)idx)[i];
                const uint8_t *vp = base + (size_t)vi * stride;
                float pf[8]; memcpy(pf, vp, 32);
                w32_log("  v%u(idx=%u): p=%g,%g,%g n=%g,%g,%g uv=%g,%g", i, vi, pf[0],pf[1],pf[2],pf[3],pf[4],pf[5],pf[6],pf[7]);
            }
        }
    }
    if (fvf != 0x144 && getenv("HB_3D_TRACE") && hbgl.n3d_traced < 4) {
        hbgl.n3d_traced++;
        w32_log("D8GL3D #%d present=%u fvf=%#x stride=%u nverts=%u mode=%#x tex=%#x rs7=%u rs14=%u rs22=%u rs23=%u rs27=%u rs19=%u rs20=%u rs137=%u rs141=%u rs145=%u rs146=%u rs139=%08x tss1=%u tss2=%u tss3=%u tss4=%u tss13=%u tss17=%u tss18=%u tss19=%u tf=%08x mat=%g,%g,%g,%g",
                hbgl.n3d_traced, hbgl.present_count, fvf, stride, nverts, (unsigned)mode, g_textures[0],
                g_render_states[7], g_render_states[14], g_render_states[22], g_render_states[23],
                g_render_states[27], g_render_states[19], g_render_states[20], g_render_states[137],
                g_render_states[141], g_render_states[145], g_render_states[146], g_render_states[139],
                g_tex_stage[0][1], g_tex_stage[0][2], g_tex_stage[0][3], g_tex_stage[0][4],
                g_tex_stage[0][13], g_tex_stage[0][17], g_tex_stage[0][18], g_tex_stage[0][19], g_render_states[60],
                ((const float*)(uintptr_t)g_material)[0], ((const float*)(uintptr_t)g_material)[1],
                ((const float*)(uintptr_t)g_material)[2], ((const float*)(uintptr_t)g_material)[3]);
        Obj *to = g_textures[0] ? obj_of(g_textures[0]) : 0;
        if (to) {
            w32_log("  tex=%ux%u fmt=%#x kind=%u data=%#x", to->w, to->h, to->fmt, to->kind, to->data);
            if (to->data && to->w && to->h && to->fmt == 21) {
                const uint8_t *tp = (const uint8_t *)(uintptr_t)to->data;
                uint32_t np = to->w * to->h;
                unsigned a0 = 0, az = 0;
                for (uint32_t i = 0; i < np; i++) { if (tp[4*i+3] == 0) a0++; if ((tp[4*i]|tp[4*i+1]|tp[4*i+2]|tp[4*i+3]) == 0) az++; }
                w32_log("  tex bytes: p0=%02x%02x%02x%02x p1=%02x%02x%02x%02x alpha0=%u/%u zero=%u", tp[0],tp[1],tp[2],tp[3],tp[4],tp[5],tp[6],tp[7],a0,np,az);
            }
        }
        uint32_t show = nverts < 8 ? nverts : 8;
        for (uint32_t i = 0; i < show && i < 64; i++) {
            const uint8_t *vp = base + (size_t)(indexed ? 0 : i) * stride;
            float f[8] = {0}; memcpy(f, vp, stride < 32 ? stride : 32);
            if (indexed) break;
            w32_log("  v%u: %g %g %g | %g %g %g | %g %g", i, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]);
        }
        for (int m = 0; m < 4; m++) {
            const float *T = (const float *)(const void *)(uintptr_t)g_transform[m < 3 ? (m == 0 ? 256 : m == 1 ? 2 : 3) : 0];
            if (m == 3) { /* world*view*proj */ T = (const float *)(const void *)(uintptr_t)g_transform[256]; }
            w32_log("  xform%d: %g %g %g %g / %g %g %g %g / %g %g %g %g / %g %g %g %g", m,
                T[0],T[1],T[2],T[3],T[4],T[5],T[6],T[7],T[8],T[9],T[10],T[11],T[12],T[13],T[14],T[15]);
        }
    }
    int seen = 0;
    for (int i = 0; i < hbgl.nfvf; i++) if (hbgl.fvf_seen[i] == fvf) seen = 1;
    if (!seen && hbgl.nfvf < 32) {
        hbgl.fvf_seen[hbgl.nfvf++] = fvf;
        w32_log("D8GL: new FVF %#x stride=%u nverts=%u mode=%#x indexed=%d", fvf, stride, nverts, (unsigned)mode, indexed);
    }
    if (getenv("HB_SKIP_UNTEX") && !g_textures[0]) return 0;
    if (getenv("HB_ONLY_3D") && fvf == 0x144) return 0;
    uint32_t n = hb_process_verts(base, stride, nverts, fvf, indexed, idx, idxfmt, base_vertex);
    if (!n) return 0;
    {
        const char *tp2 = getenv("HB_TRACE_PRESENT");
        if (tp2 && atoi(tp2) == (int)hbgl.present_count && hbgl.nframe_traced2 < 120) {
            hbgl.nframe_traced2++;
            float minx=1e9f,maxx=-1e9f,miny=1e9f,maxy=-1e9f,minz=1e9f,maxz=-1e9f,minw=1e9f,maxw=-1e9f;
            int behind=0;
            for (uint32_t i = 0; i < n; i++) {
                HbVtx *q = &hb_vbuf[i];
                if (q->x < minx) minx = q->x; if (q->x > maxx) maxx = q->x;
                if (q->y < miny) miny = q->y; if (q->y > maxy) maxy = q->y;
                if (q->z < minz) minz = q->z; if (q->z > maxz) maxz = q->z;
                if (q->w < minw) minw = q->w; if (q->w > maxw) maxw = q->w;
                if (q->w <= 0) behind++;
            }
            w32_log("D8CLIP #%d idx=%d fvf=%#x n=%u x[%g,%g] y[%g,%g] z[%g,%g] w[%g,%g] behind=%d tex1..3=%#x,%#x,%#x tss1s1=%u,%u,%u mat=%d,%g,%g,%g",
                    hbgl.nframe_traced2, indexed, fvf, n, minx,maxx,miny,maxy,minz,maxz,minw,maxw,behind,
                    g_textures[1], g_textures[2], g_textures[3], g_tex_stage[1][1], g_tex_stage[1][2], g_tex_stage[1][3],
                    hbgl.nframe_traced2, ((const float*)(uintptr_t)g_material)[0], ((const float*)(uintptr_t)g_material)[1], ((const float*)(uintptr_t)g_material)[2]);
        }
    }
    if ((uint32_t)drawcount > n) drawcount = (GLsizei)n;
    glUseProgram(hbgl.program);
    glBindVertexArray(hbgl.vao);
    glBindBuffer(GL_ARRAY_BUFFER, hbgl.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)n * sizeof(HbVtx)), hb_vbuf, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(HbVtx), (const void *)0);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(HbVtx), (const void *)16);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(HbVtx), (const void *)32);
    /* bind stage 0 texture */
    uint32_t tex = g_textures[0];
    Obj *to = tex ? obj_of(tex) : NULL;
    int bound = 0;
    if (to && to->magic == 0x38443344u && (to->kind == K_D8TEX || to->kind == K_D8CUBE)) {
        hb_tex_bind(0, tex);
        if (to->gl_name) bound = 1;
    } else {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    hb_apply_state();
    /* validate texture stage state and program uniforms for stage 0 */
    uint32_t *ts = g_tex_stage[0];
    glUniform1i(hbgl.u_has_tex, bound ? 1 : 0);
    glUniform1i(hbgl.u_cop, (GLint)ts[1]);
    glUniform1i(hbgl.u_carg1, (GLint)ts[2]);
    glUniform1i(hbgl.u_carg2, (GLint)ts[3]);
    glUniform1i(hbgl.u_aop, (GLint)ts[4]);
    glUniform1i(hbgl.u_aarg1, (GLint)ts[5]);
    glUniform1i(hbgl.u_aarg2, (GLint)ts[6]);
    glDrawArrays(mode, 0, drawcount);
    hbgl.draw_count++;
    if (hbgl.errors < 8) {
        GLenum e = glGetError();
        if (e) { hbgl.errors++; w32_log("D8GL: GL error %#x (draw #%u type=%u fvf=%#x tex=%#x)", e, hbgl.draw_count, (unsigned)mode, fvf, tex); }
    }
    return 1;
}

/* ---- public backend entry points ---- */
static int hb_ensure_init(void) {
    if (hbgl.inited) return hbgl.active;
    int w = g_cur_w > 0 ? g_cur_w : 800, h = g_cur_h > 0 ? g_cur_h : 600;
    return hb_gl_init(w, h);
}
static void d8_gles_present(void) {
    hbgl.present_count++;
    if (!hb_ensure_init()) return;
    hb_make_current();
    if (!hbgl.dump_parsed) {
        hbgl.dump_parsed = 1;
        const char *e = getenv("HB_GL_DUMP");
        if (e && *e) {
            char tmp[128]; snprintf(tmp, sizeof tmp, "%s", e);
            char *save = NULL;
            for (char *tok = strtok_r(tmp, ",", &save); tok && hbgl.ndump < 16; tok = strtok_r(NULL, ",", &save)) {
                int v = atoi(tok); if (v > 0) hbgl.dump_list[hbgl.ndump++] = v;
            }
        }
    }
    int do_dump = 0;
    for (int i = 0; i < hbgl.ndump; i++) if ((int)hbgl.present_count == hbgl.dump_list[i]) do_dump = 1;
    if (do_dump) {
        int w = hbgl.width, h = hbgl.height;
        uint8_t *px = malloc((size_t)w * h * 4);
        if (px) {
            glBindFramebuffer(GL_FRAMEBUFFER, hbgl.fbo);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
            size_t nz = 0; unsigned long long sr = 0, sg = 0, sb = 0;
            for (size_t i = 0; i < (size_t)w * h; i++) {
                unsigned r = px[4*i], g = px[4*i+1], b = px[4*i+2];
                if (r | g | b) nz++;
                sr += r; sg += g; sb += b;
            }
            const char *dir = getenv("HB_GL_DUMP_DIR"); if (!dir || !*dir) dir = "/tmp/opencode";
            char name[512]; snprintf(name, sizeof name, "%s/hb_frame_%u.ppm", dir, hbgl.present_count);
            FILE *f = fopen(name, "wb");
            if (f) {
                fprintf(f, "P6 %d %d 255\n", w, h);
                uint8_t *row = malloc((size_t)w * 3);
                for (int y = h - 1; y >= 0; y--) {
                    const uint8_t *s = px + (size_t)y * w * 4;
                    for (int x = 0; x < w; x++) { row[3*x] = s[4*x]; row[3*x+1] = s[4*x+1]; row[3*x+2] = s[4*x+2]; }
                    fwrite(row, 1, (size_t)w * 3, f);
                }
                free(row); fclose(f);
                w32_log("D8GL: dumped %s (%dx%d) nonzero=%zu/%zu avg=%.1f,%.1f,%.1f draws=%u",
                        name, w, h, nz, (size_t)w * h, (double)sr / ((size_t)w*h), (double)sg / ((size_t)w*h),
                        (double)sb / ((size_t)w*h), hbgl.draw_count);
            }
            free(px);
        }
    }
#ifdef __ANDROID__
    if (hbgl.sdl_window) {
        int dw = hbgl.width, dh = hbgl.height;
        SDL_GL_GetDrawableSize(hbgl.sdl_window, &dw, &dh);
        if (dw > 0 && dh > 0) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, hbgl.fbo);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            glDisable(GL_SCISSOR_TEST);
            glBlitFramebuffer(0, 0, hbgl.width, hbgl.height, 0, 0, dw, dh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
            glBindFramebuffer(GL_FRAMEBUFFER, hbgl.fbo);
        }
        SDL_GL_SwapWindow(hbgl.sdl_window);
    }
#endif
    if (hbgl.present_count <= 2 || (hbgl.present_count % 200) == 0)
        w32_log("D8GL: present #%u t=%llums draws=%u clears=%u framebuffer=%dx%d", hbgl.present_count, (unsigned long long)(hb_ms() - hbgl.start_ms), hbgl.draw_count, hbgl.clear_count, hbgl.width, hbgl.height);
}

static void d8_gles_clear(uint32_t flags, uint32_t color, float z, uint32_t stencil) {
    if (!hb_ensure_init()) return;
    hb_make_current();
    hbgl.clear_count++;
    const char *ctp = getenv("HB_TRACE_PRESENT");
    if (ctp && atoi(ctp) == (int)hbgl.present_count) {
        w32_log("D8GL: CLEAR present=%u flags=%#x color=%08x z=%g stencil=%u rt=%#x", hbgl.present_count, flags, color, z, stencil, hbgl.target_surf);
    }
    if (getenv("HB_CLEAR_TRACE") && hbgl.clear_logged < 64) {
        hbgl.clear_logged++;
        w32_log("D8GL: clear trace present=%u flags=%#x color=%08x z=%g stencil=%u rt=%#x", hbgl.present_count, flags, color, z, stencil, hbgl.target_surf);
    }
    if (hbgl.present_count <= 2)
        w32_log("D8GL: clear flags=%#x color=%08x z=%g stencil=%u rt=%#x", flags, color, z, stencil, hbgl.target_surf);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    GLbitfield mask = 0;
    if (flags & 1) {
        glClearColor((color >> 16 & 255) / 255.f, (color >> 8 & 255) / 255.f, (color & 255) / 255.f, (color >> 24 & 255) / 255.f);
        mask |= GL_COLOR_BUFFER_BIT;
    }
    if (flags & 2) { glDepthMask(GL_TRUE); glClearDepthf(z); mask |= GL_DEPTH_BUFFER_BIT; }
    if (flags & 4) { glStencilMask(0xff); glClearStencil((GLint)(stencil & 255)); mask |= GL_STENCIL_BUFFER_BIT; }
    glClear(mask);
}

static void d8_gles_set_target(uint32_t rt, uint32_t ds) {
    hbgl.target_surf = (rt && rt != g_backbuffer) ? rt : 0;
    hbgl.depth_surf = ds;
}
static void d8_gles_set_viewport(const uint32_t *vp) { (void)vp; }

static uint32_t hb_vertex_count_for_prim(uint32_t type, uint32_t count) {
    switch (type) {
    case 1: return count;
    case 2: return 2 * count;
    case 3: case 5: case 6: return count + 2;
    case 4: return 3 * count;
    default: return 0;
    }
}

static void d8_gles_draw(uint32_t type, uint32_t start, uint32_t count, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    uint32_t buf = g_stream_buf[0];
    if (!buf) return;
    Obj *bo = obj_of(buf);
    uint32_t stride = g_stream_stride[0];
    if (!stride) stride = bo->fvf ? (uint32_t)(((bo->fvf & 4) ? 16 : 12) + ((bo->fvf & 0x10) ? 12 : 0) + ((bo->fvf & 0x40) ? 4 : 0) + (((bo->fvf >> 8) & 0xF) * 8)) : 0;
    GLsizei glc = 0; GLenum mode = hb_mode(type, count, &glc);
    if (mode == GL_NONE) return;
    uint32_t nv = hb_vertex_count_for_prim(type, count);
    const uint8_t *base = (const uint8_t *)(uintptr_t)bo->data + (size_t)start * stride;
    hb_submit(base, stride, nv, g_vs_handle, 0, NULL, 0, 0, mode, glc);
}
static void d8_gles_draw_indexed(uint32_t type, uint32_t minv, uint32_t numv, uint32_t start, uint32_t count, uint32_t base_vertex) {
    (void)minv; (void)numv;
    uint32_t buf = g_stream_buf[0], ib = g_indices;
    if (!buf) return;
    Obj *bo = obj_of(buf), *io = ib ? obj_of(ib) : NULL;
    uint32_t stride = g_stream_stride[0];
    if (!stride) stride = bo->fvf ? (uint32_t)(((bo->fvf & 4) ? 16 : 12) + ((bo->fvf & 0x10) ? 12 : 0) + ((bo->fvf & 0x40) ? 4 : 0) + ((bo->fvf & 0x80) ? 4 : 0) + (uint32_t)(((bo->fvf >> 8) & 0xF) * 8)) : 0;
    GLsizei glc = 0; GLenum mode = hb_mode(type, count, &glc);
    if (mode == GL_NONE) return;
    if (!io) return;
    unsigned isz = io->fmt == 101 ? 2 : 4;
    const void *idx = (const void *)(uintptr_t)(io->data + start * isz);
    hb_submit((const uint8_t *)(uintptr_t)bo->data, stride, (uint32_t)glc, g_vs_handle, 1, idx, io->fmt, (int32_t)base_vertex, mode, glc);
}
static void d8_gles_draw_up(uint32_t type, uint32_t count, uint32_t data, uint32_t stride) {
    if (!data) return;
    GLsizei glc = 0; GLenum mode = hb_mode(type, count, &glc);
    if (mode == GL_NONE) return;
    uint32_t nv = hb_vertex_count_for_prim(type, count);
    hb_submit((const uint8_t *)(uintptr_t)data, stride, nv, g_vs_handle, 0, NULL, 0, 0, mode, glc);
}
static void d8_gles_draw_indexed_up(uint32_t type, uint32_t minv, uint32_t numv, uint32_t count, uint32_t idxdata, uint32_t idxfmt, uint32_t vdata, uint32_t stride) {
    (void)minv;(void)numv;
    if (!vdata || !idxdata) return;
    GLsizei glc = 0; GLenum mode = hb_mode(type, count, &glc);
    if (mode == GL_NONE) return;
    uint32_t nv = (uint32_t)(minv + numv) + 64;
    hb_submit((const uint8_t *)(uintptr_t)vdata, stride, nv, g_vs_handle, 1, (const void *)(uintptr_t)idxdata, idxfmt, 0, mode, glc);
}
