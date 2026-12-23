/* gl_thunks.c - x86-callable thunks for GL (gl4es), GLX (aa_x11.c) and OpenAL entry points (THUNK window).
 * The game dlopens "libGL.so.1" and "libopenal.so.1" and dlsyms every entry point (Quake 2 qgl/qal design).
 * dlopen of those names returns a virtual handle; dlsym on it returns THUNK_GL_BASE + 16*slot, and the resolver
 * maps a call to that VMA to the native function through the generic x86 -> AAPCS64 adapter (or the registry's
 * STACK_MIX wrapper for the 17 GL commands whose stack layout differs). */
#include "cd_rt.h"
#include "gen/gl_registry_gen.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AA_THUNK_MAX_SLOTS 8192
#define AA_VH_GL ((void *)(uintptr_t)0x7a6c0001)
#define AA_VH_AL ((void *)(uintptr_t)0x7a6c0002)

void *gl4es_GetProcAddress(const char *name);
struct df_override { const char *name; void *fn; };
extern const struct df_override aa_glx_overrides[];

static void *g_real[AA_THUNK_MAX_SLOTS];
static char *g_dyn_names[AA_THUNK_MAX_SLOTS - WZ_GL_STATIC_COUNT];
static int g_dyn_n;
static void *g_al_lib;
static int g_gl_keep = -1;

static uint64_t slot_vma(int slot) { return WZ_THUNK_GL_BASE + 16ULL * (uint64_t)slot; }

/* the same name always gets the same slot (dynamic slots for names outside the Khronos registry) */
static void *thunk_for(const char *name, void *real) {
    if (!name || !real) return 0;
    int idx = wz_gl_find_meta(name);
    if (idx >= 0 && (g_real[idx] == 0 || g_real[idx] == real)) { g_real[idx] = real; return (void *)(uintptr_t)slot_vma(idx); }
    for (int i = 0; i < g_dyn_n; i++)
        if (!strcmp(g_dyn_names[i], name)) { g_real[WZ_GL_STATIC_COUNT + i] = real; return (void *)(uintptr_t)slot_vma(WZ_GL_STATIC_COUNT + i); }
    if (WZ_GL_STATIC_COUNT + g_dyn_n >= AA_THUNK_MAX_SLOTS) cd_fatal("thunks: out of slots (%s)", name);
    int di = g_dyn_n++;
    g_dyn_names[di] = strdup(name);
    g_real[WZ_GL_STATIC_COUNT + di] = real;
    if (cd_env_on("RECOMP_IMPTRACE")) cd_log("thunks: dynamic slot %d for %s", WZ_GL_STATIC_COUNT + di, name);
    return (void *)(uintptr_t)slot_vma(WZ_GL_STATIC_COUNT + di);
}

/* ---- GLSL 1.20 -> what gl4es can turn into GLSL ES 1.00 (the binary's shader text is fixed, so exact rewrites) ----
 * 1. GPU skinning: `uniform mat3x4 bonemats[70]` (non-square matrices are not in ES 1.00) -> vec4 bonemats[210] with
 *    explicit row-vector x mat3x4 products; glUniformMatrix3x4fv uploads the same floats with glUniform4fv.
 * 2. shadow maps: sampler2DShadow/shadow2DProj (ES 1.00 has neither) -> the game's own AMD_GPU path (sampler2D + manual
 *    depth compare), selected by its preamble define. */
static const char ANIM_OLD[] = "uniform mat3x4 bonemats[70]; uniform int GPUANIM; uniform float lerp; attribute vec4 weights; attribute vec4 bones; attribute vec3 oldvertex; attribute vec3 oldnormal; attribute vec4 oldtangent; vec4 anim_vertex; vec3 anim_normal; vec4 anim_tangent; void anim_compute (bool dotangent, bool donormal) { if (GPUANIM == 1) { mat3x4 m = bonemats[int(bones.x)] * weights.x; m += bonemats[int(bones.y)] * weights.y; m += bonemats[int(bones.z)] * weights.z; m += bonemats[int(bones.w)] * weights.w; anim_vertex = vec4 (gl_Vertex * m, gl_Vertex.w); if (donormal) anim_normal = vec4 (gl_Normal, 0.0) * m; if (dotangent) anim_tangent = vec4 (vec4 (tangent.xyz, 0.0) * m, tangent.w); }";
static const char ANIM_NEW[] = "uniform vec4 bonemats[210]; uniform int GPUANIM; uniform float lerp; attribute vec4 weights; attribute vec4 bones; attribute vec3 oldvertex; attribute vec3 oldnormal; attribute vec4 oldtangent; vec4 anim_vertex; vec3 anim_normal; vec4 anim_tangent; "
    "vec3 aa_m34 (vec4 v, vec4 c0, vec4 c1, vec4 c2) { return vec3 (dot (v, c0), dot (v, c1), dot (v, c2)); } "
    "void anim_compute (bool dotangent, bool donormal) { if (GPUANIM == 1) { int i0 = int(bones.x) * 3; int i1 = int(bones.y) * 3; int i2 = int(bones.z) * 3; int i3 = int(bones.w) * 3; "
    "vec4 c0 = bonemats[i0] * weights.x + bonemats[i1] * weights.y + bonemats[i2] * weights.z + bonemats[i3] * weights.w; "
    "vec4 c1 = bonemats[i0 + 1] * weights.x + bonemats[i1 + 1] * weights.y + bonemats[i2 + 1] * weights.z + bonemats[i3 + 1] * weights.w; "
    "vec4 c2 = bonemats[i0 + 2] * weights.x + bonemats[i1 + 2] * weights.y + bonemats[i2 + 2] * weights.z + bonemats[i3 + 2] * weights.w; "
    "anim_vertex = vec4 (aa_m34 (gl_Vertex, c0, c1, c2), gl_Vertex.w); if (donormal) anim_normal = aa_m34 (vec4 (gl_Normal, 0.0), c0, c1, c2); if (dotangent) anim_tangent = vec4 (aa_m34 (vec4 (tangent.xyz, 0.0), c0, c1, c2), tangent.w); }";
static const char SHADOW_OLD[] = "#define shadowsampler_t sampler2DShadow\n";
static const char SHADOW_NEW[] = "#define AMD_GPU\n#define shadowsampler_t sampler2D\n";
/* 3. GLSL 1.20 implicit int -> float conversions (ES has none) and gl4es-unrecognised spellings; exact strings from
 *    the binary's .rodata, found from the driver's compile errors (llvmpipe GLES) */
static const char *const FIXES[][2] = {
    {"/LIQUID", "/float(LIQUID)"},
    {"+ time * 2)", "+ time * 2.0)"},
    {"+ time) - 2 );", "+ time) - 2.0 );"},
    {"(blend_weights - vec3 (0.2)) * 7;", "(blend_weights - vec3 (0.2)) * 7.0;"},
    {"max (blend_weights, 0);", "max (blend_weights, 0.0);"},
    {"useShell == 0", "useShell == 0.0"},
    {"useShell > 0", "useShell > 0.0"},
    {"ftransform ()", "ftransform()"},
    {"coefficientSum += 2 * incrementalGaussian", "coefficientSum += 2.0 * incrementalGaussian"},
    {"deltaTextCoord*lim;", "deltaTextCoord*float(lim);"},
    {"pow (decay, lim)", "pow (decay, float(lim))"},
    {"* size + 1;", "* size + 1.0;"},
    /* vertex-only mesh shaders write gl_FogFragCoord only if (FOG == 1); gl4es' generated fragment stage then reads an
       undefined fog coordinate (desktop drivers happen to give 0 = no fog; llvmpipe gave fully fogged models) */
    {"void main() { fog = 0.0;", "void main() { fog = 0.0; gl_FogFragCoord = 0.0;"},
    {"(gl_Position.z - gl_Fog.start) / (gl_Fog.end - gl_Fog.start)", "(gl_Position.z - AAFOGS) / (AAFOGE - AAFOGS)"},
};
#define NFIX (sizeof FIXES / sizeof FIXES[0])
static int g_shader_rewrites[2 + NFIX];
static int g_eyedir_adds;

static char *str_replace_all(const char *src, const char *old, const char *rep, int *count) {
    size_t lo = strlen(old), lr = strlen(rep), n = 0;
    for (const char *p = strstr(src, old); p; p = strstr(p + lo, old)) n++;
    if (!n) return 0;
    char *out = malloc(strlen(src) + n * (lr > lo ? lr - lo : 0) + 1), *w = out;
    const char *p = src, *q;
    while ((q = strstr(p, old))) { memcpy(w, p, (size_t)(q - p)); w += q - p; memcpy(w, rep, lr); w += lr; p = q + lo; }
    strcpy(w, p);
    *count += (int)n;
    return out;
}
typedef void (*shsrc_t)(unsigned, int, const char *const *, const int *);
static shsrc_t g_real_shsrc;
static void aa_glShaderSource(unsigned sh, int count, const char *const *strs, const int *lens) {
    char **cp = calloc((size_t)(count > 0 ? count : 1), sizeof *cp);
    const char **use = calloc((size_t)(count > 0 ? count : 1), sizeof *use);
    for (int i = 0; i < count; i++) {
        size_t L = lens && lens[i] >= 0 ? (size_t)lens[i] : strlen(strs[i]);
        char *t = malloc(L + 1); memcpy(t, strs[i], L); t[L] = 0;
        char *r = str_replace_all(t, ANIM_OLD, ANIM_NEW, &g_shader_rewrites[0]);
        if (r) { free(t); t = r; }
        r = str_replace_all(t, SHADOW_OLD, SHADOW_NEW, &g_shader_rewrites[1]);
        if (r) { free(t); t = r; }
        for (unsigned f = 0; f < NFIX; f++) {
            if (f == NFIX - 1 && !getenv("RECOMP_FOGEXP")) continue;
            if (f == NFIX - 1) {   /* experiment: constants instead of gl_Fog uniforms */
                static char rep[160]; snprintf(rep, sizeof rep, "(gl_Position.z - %s) / (%s - %s)", getenv("RECOMP_FOGEXP"), "3500.0", getenv("RECOMP_FOGEXP"));
                r = str_replace_all(t, FIXES[f][0], rep, &g_shader_rewrites[2 + f]); if (r) { free(t); t = r; } continue;
            }
            r = str_replace_all(t, FIXES[f][0], FIXES[f][1], &g_shader_rewrites[2 + f]);
            if (r) { free(t); t = r; }
        }
        const char *sub = getenv("RECOMP_SHADER_SUB");   /* diagnostics: "old|new" exact replacement */
        if (sub && strchr(sub, '|')) {
            char o[256]; size_t k = (size_t)(strchr(sub, '|') - sub); if (k > 255) k = 255;
            memcpy(o, sub, k); o[k] = 0; int n = 0;
            r = str_replace_all(t, o, sub + k + 1, &n); if (r) { free(t); t = r; cd_log("RECOMP_SHADER_SUB applied %d", n); }
        }
        cp[i] = t; use[i] = t;
    }
    /* 4. the game prepends its lighting library (declares `varying vec3 EyeDir`) to EVERY fragment shader, also the
     *    post-process ones whose vertex shader never declares it: desktop GL tolerates the unused input, GLES does not
     *    link. A vertex shader that never mentions EyeDir gets an (unwritten) declaration, which GLES allows. */
    if (count > 0) {
        int has_pos = 0, has_eye = 0;
        for (int i = 0; i < count; i++) { if (strstr(use[i], "gl_Position")) has_pos = 1; if (strstr(use[i], "EyeDir")) has_eye = 1; }
        if (has_pos && !has_eye) {
            const char *pre = "varying vec3 EyeDir; ";
            char *t = malloc(strlen(pre) + strlen(use[count - 1]) + 1);
            strcpy(t, pre); strcat(t, use[count - 1]);
            free(cp[count - 1]); cp[count - 1] = t; use[count - 1] = t;
            g_eyedir_adds++;
        } else if (!has_pos && !strstr(use[count - 1], "EyeDir") && !strstr(use[count - 1], "computeDynamicLighting")) {
            /* fragment-only program (gl4es supplies the vertex stage): the library's EyeDir input is unused */
            for (int i = 0; i < count; i++) {
                char *r = str_replace_all(use[i], "varying vec3 EyeDir;", "vec3 EyeDir;", &g_eyedir_adds);
                if (r) { free(cp[i]); cp[i] = r; use[i] = r; }
            }
        }
    }
    if (cd_env_on("RECOMP_SHADER_TRACE")) {
        char b[256]; int o = 0;
        for (unsigned f = 0; f < 2 + NFIX && o < 200; f++) o += snprintf(b + o, sizeof b - (size_t)o, " %d", g_shader_rewrites[f]);
        cd_log("glShaderSource(%u): rewrite counts so far:%s", sh, b);
    }
    if (getenv("RECOMP_GL_DRAWPROBE")) {
        const char *b = use[count - 1]; size_t L = strlen(b);
        cd_log("shader %u: %d strings, body %zu chars: ...%.160s", sh, count, L, L > 160 ? b + L - 160 : b);
    }
    g_real_shsrc(sh, count, use, NULL);
    for (int i = 0; i < count; i++) free(cp[i]);
    free(cp); free(use);
}
typedef void (*u4fv_t)(int, int, const float *);
static u4fv_t g_real_u4fv;
static void aa_glUniformMatrix3x4fv(int loc, int count, unsigned char transpose, const float *v) {
    if (!g_real_u4fv) g_real_u4fv = (u4fv_t)gl4es_GetProcAddress("glUniform4fv");
    if (!transpose) { g_real_u4fv(loc, count * 3, v); return; }
    /* row-major 4x3 input (transpose) -> column vec4s */
    float *t = malloc(sizeof(float) * 12 * (size_t)count);
    for (int m = 0; m < count; m++)
        for (int c = 0; c < 3; c++)
            for (int r = 0; r < 4; r++) t[m * 12 + c * 4 + r] = v[m * 12 + r * 3 + c];
    g_real_u4fv(loc, count * 3, t);
    free(t);
}

int aa_desktop_gl(void) { static int v = -1; if (v < 0) v = cd_env_on("RECOMP_DESKTOP_GL"); return v; }
void *SDL_GL_GetProcAddress(const char *proc);
/* ---- draw probe (diagnostics): RECOMP_GL_DRAWPROBE=x,y,frame -> after every draw call in that frame, read pixel
 *      (x,y) (GL coords) and log the draw whose result changed it, with the x86 return address of the call ---- */
extern long aa_frame_no(void);
static int g_probe_x = -1, g_probe_y, g_probe_frame, g_probe_init, g_probe_px;
static unsigned g_probe_last;
typedef void (*rp_t)(int, int, int, int, unsigned, unsigned, void *);
static void probe_after(const char *what, uint64_t ret) {
    if (!g_probe_init) {
        g_probe_init = 1; const char *e = getenv("RECOMP_GL_DRAWPROBE");
        if (e) sscanf(e, "%d,%d,%d,%d", &g_probe_x, &g_probe_y, &g_probe_frame, &g_probe_px);
    }
    if (g_probe_x < 0 || (g_probe_frame >= 0 && aa_frame_no() != g_probe_frame)) return;   /* frame -1 = every frame */
    static rp_t rp; if (!rp) rp = (rp_t)gl4es_GetProcAddress("glReadPixels");
    extern int aa_win_w, aa_win_h;
    if (g_probe_px) {   /* mode 1: log every draw that changes the single pixel (x, y) */
        unsigned char q[4]; rp(g_probe_x, g_probe_y, 1, 1, 0x1908, 0x1401, q);
        unsigned v = (unsigned)q[0] << 16 | (unsigned)q[1] << 8 | q[2];
        if (v != g_probe_last && (g_probe_px != 2 || v == 0)) {   /* mode 2: only draws that make the pixel black */
            int prog = 0; typedef void (*giv_t)(unsigned, int *); static giv_t giv; if (!giv) giv = (giv_t)gl4es_GetProcAddress("glGetIntegerv");
            giv(0x8B8D, &prog); int fbo = -1; giv(0x8CA6, &fbo);
            cd_log("drawprobe: f%ld %s from x86 0x%llx prog=%d fbo=%d pixel %06x -> %06x", aa_frame_no(), what, (unsigned long long)ret, prog, fbo, g_probe_last, v);
        }
        g_probe_last = v;
        return;
    }
    static unsigned char *buf; if (!buf) buf = malloc((size_t)aa_win_w * aa_win_h * 4);
    rp(0, 0, aa_win_w, aa_win_h, 0x1908, 0x1401, buf);
    unsigned v = 0;
    for (long i = 0; i < (long)aa_win_w * aa_win_h; i++) {
        unsigned char *q = buf + i * 4;
        if ((q[0] == 102 || q[0] == 103) && q[1] == q[0] && q[2] == q[0]) v++;
    }
    if (v != g_probe_last) {
        int prog = 0; typedef void (*giv_t)(unsigned, int *); static giv_t giv; if (!giv) giv = (giv_t)gl4es_GetProcAddress("glGetIntegerv");
        giv(0x8B8D /*GL_CURRENT_PROGRAM*/, &prog);
        int fbo = -1; giv(0x8CA6 /*GL_FRAMEBUFFER_BINDING*/, &fbo);
        cd_log("drawprobe: %s from x86 0x%llx prog=%d fbo=%d fog-colour pixels %u -> %u", what, (unsigned long long)ret, prog, fbo, g_probe_last, v);
        g_probe_last = v;
    }
}
typedef void (*de_t)(unsigned, int, unsigned, const void *); static de_t r_de;
typedef void (*da_t)(unsigned, int, int); static da_t r_da;
typedef void (*dre_t)(unsigned, unsigned, unsigned, int, unsigned, const void *); static dre_t r_dre;
typedef void (*v0_t)(void); static v0_t r_end;
static void w_de(unsigned m, int c, unsigned t, const void *i) { uint64_t ra = *(uint64_t *)(uintptr_t)rsp; r_de(m, c, t, i); probe_after("glDrawElements", ra); }
static void distort_dbg(uint64_t ra) {   /* diagnostics: state at the game's distortion draw (RECOMP_DISTORT_DBG) */
    if (!getenv("RECOMP_DISTORT_DBG") || ra != 0x2000000000ULL + 0x979ed) return;
    typedef void (*giv_t)(unsigned, int *); typedef void (*at_t)(unsigned); typedef void (*bf_t)(unsigned, unsigned);
    typedef void (*rp_t2)(int, int, int, int, unsigned, unsigned, void *);
    giv_t giv = (giv_t)gl4es_GetProcAddress("glGetIntegerv"); at_t at = (at_t)gl4es_GetProcAddress("glActiveTexture");
    bf_t bf = (bf_t)gl4es_GetProcAddress("glBindFramebuffer"); rp_t2 rp = (rp_t2)gl4es_GetProcAddress("glReadPixels");
    int act = 0, t0 = -1, t1 = -1, rfb = -1, dfb = -1; giv(0x84E0, &act);
    at(0x84C0); giv(0x8069, &t0); at(0x84C1); giv(0x8069, &t1); at((unsigned)act);
    giv(0x8CAA, &rfb); giv(0x8CA6, &dfb);
    extern int aa_win_w, aa_win_h; unsigned char q[4] = {9, 9, 9, 9};
    bf(0x8CA8 /*READ*/, 1); rp(aa_win_w / 2, aa_win_h / 2, 1, 1, 0x1908, 0x1401, q); bf(0x8CA8, (unsigned)rfb);
    cd_log("distort-dbg: active=%x tex0=%d tex1=%d readfb=%d drawfb=%d fbo1 centre=%02x%02x%02x", act, t0, t1, rfb, dfb, q[0], q[1], q[2]);
}
static void distort_after(uint64_t ra) {
    if (!getenv("RECOMP_DISTORT_DBG") || ra != 0x2000000000ULL + 0x979ed) return;
    typedef void (*giv_t)(unsigned, int *); typedef void (*rp_t2)(int, int, int, int, unsigned, unsigned, void *);
    giv_t giv = (giv_t)gl4es_GetProcAddress("glGetIntegerv"); rp_t2 rp = (rp_t2)gl4es_GetProcAddress("glReadPixels");
    int vp[4] = {0}; giv(0x0BA2, vp); unsigned char q[4] = {9, 9, 9, 9};
    rp(vp[0] + vp[2] / 2 + 3, vp[1] + vp[3] / 2 + 3, 1, 1, 0x1908, 0x1401, q);
    cd_log("distort-after: f%ld vp=%d,%d %dx%d centre=%02x%02x%02x", aa_frame_no(), vp[0], vp[1], vp[2], vp[3], q[0], q[1], q[2]);
}
static void w_da(unsigned m, int f, int c) { uint64_t ra = *(uint64_t *)(uintptr_t)rsp; distort_dbg(ra); r_da(m, f, c); distort_after(ra); probe_after("glDrawArrays", ra); }
static void w_dre(unsigned m, unsigned s, unsigned e, int c, unsigned t, const void *i) { uint64_t ra = *(uint64_t *)(uintptr_t)rsp; r_dre(m, s, e, c, t, i); probe_after("glDrawRangeElements", ra); }
typedef void (*att_t)(unsigned, unsigned); static att_t r_att;
static void w_att(unsigned p, unsigned sh) { cd_log("attach prog %u <- shader %u", p, sh); r_att(p, sh); }
static void w_end(void) { uint64_t ra = *(uint64_t *)(uintptr_t)rsp; r_end(); probe_after("glEnd", ra); }

/* ---- damage tint ("I can't see when I get shot") ----
 * R_Flash draws a full-screen quad with qglColor4fv(v_blend). The server sets it to (1, k, k) with alpha 0.2..0.6 per hit
 * (red = health, white = armour) and it takes about a second to fade; while it is up the game also re-triggers "pain
 * distortion fx" (cl_paindist: blood ring + a blur that halves green and blue). The in-game option only controls the
 * second part. Here the option controls both: cl_paindist on = the original look, off = tint at AA_TINT_LIGHT strength.
 * Water, slime, lava, power-up and pickup tints have other colours and stay as they are. */
#define AA_IMG 0x2000000000ULL
#define AA_VMA_V_BLEND 0x5622520ULL        /* float v_blend[4] */
#define AA_VMA_CL_PAINDIST 0x41893e0ULL    /* cvar_t *cl_paindist; cvar_t.integer at +0x30 */
#define AA_TINT_LIGHT 0.3f
typedef void (*c4fv_t)(const float *); static c4fv_t r_c4fv;
int aa_light_damage_tint(const float *v, float out[4]) {
    memcpy(out, v, 4 * sizeof(float));
    if (v[0] < 0.7f || v[1] - v[2] > 0.15f || v[2] - v[1] > 0.15f) return 0;
    out[3] = v[3] * AA_TINT_LIGHT;
    return 1;
}
static void w_c4fv(const float *v) {
    if ((uint64_t)(uintptr_t)v == AA_IMG + AA_VMA_V_BLEND) {
        const char *cv = *(const char *const *)(uintptr_t)(AA_IMG + AA_VMA_CL_PAINDIST);
        float t[4];
        if (cv && *(const int *)(cv + 0x30) == 0 && aa_light_damage_tint(v, t)) {
            if (cd_env_on("RECOMP_TINT_TRACE")) cd_log("tint: f%ld (%.2f %.2f %.2f) alpha %.2f -> %.2f", aa_frame_no(), v[0], v[1], v[2], v[3], t[3]);
            r_c4fv(t); return;
        }
        if (cd_env_on("RECOMP_TINT_TRACE")) cd_log("tint: f%ld (%.2f %.2f %.2f) alpha %.2f unchanged", aa_frame_no(), v[0], v[1], v[2], v[3]);
    }
    r_c4fv(v);
}

void *aa_gl_proc(const char *name) {
    if (!name) return 0;
    if (getenv("RECOMP_GL_DRAWPROBE") && !aa_desktop_gl()) {
        if (!strcmp(name, "glDrawElements")) { r_de = (de_t)gl4es_GetProcAddress(name); return thunk_for(name, (void *)w_de); }
        if (!strcmp(name, "glDrawArrays")) { r_da = (da_t)gl4es_GetProcAddress(name); return thunk_for(name, (void *)w_da); }
        if (!strncmp(name, "glDrawRangeElements", 19)) { r_dre = (dre_t)gl4es_GetProcAddress(name); return thunk_for(name, (void *)w_dre); }
        if (!strcmp(name, "glAttachObjectARB") || !strcmp(name, "glAttachShader")) { r_att = (att_t)gl4es_GetProcAddress("glAttachShader"); return thunk_for(name, (void *)w_att); }
        if (!strcmp(name, "glEnd")) { r_end = (v0_t)gl4es_GetProcAddress(name); return thunk_for(name, (void *)w_end); }
    }
    if (aa_desktop_gl()) {   /* diagnostics: Mesa desktop GL directly, no gl4es and no shader rewrites */
        static int loaded;
        if (!loaded) {
            extern int SDL_InitSubSystem(uint32_t); extern int SDL_GL_LoadLibrary(const char *); extern int SDL_GL_SetAttribute(int, int);
            loaded = 1; SDL_InitSubSystem(0x20); SDL_GL_SetAttribute(21 /*PROFILE_MASK*/, 2 /*COMPAT*/);
            if (SDL_GL_LoadLibrary(NULL) != 0) cd_log("desktop GL: SDL_GL_LoadLibrary failed");
        }
        for (const struct df_override *o = aa_glx_overrides; o->name; o++)
            if (!strcmp(o->name, name)) return thunk_for(name, o->fn);
        return thunk_for(name, SDL_GL_GetProcAddress(name));
    }
    for (const struct df_override *o = aa_glx_overrides; o->name; o++)
        if (!strcmp(o->name, name)) return thunk_for(name, o->fn);
    if (!strcmp(name, "glShaderSourceARB") || !strcmp(name, "glShaderSource")) {
        if (!g_real_shsrc) g_real_shsrc = (shsrc_t)gl4es_GetProcAddress("glShaderSource");
        return g_real_shsrc ? thunk_for(name, (void *)aa_glShaderSource) : 0;
    }
    if (!strcmp(name, "glUniformMatrix3x4fv") || !strcmp(name, "glUniformMatrix3x4fvARB"))
        return thunk_for(name, (void *)aa_glUniformMatrix3x4fv);
    if (!strcmp(name, "glColor4fv")) { r_c4fv = (c4fv_t)gl4es_GetProcAddress(name); return thunk_for(name, (void *)w_c4fv); }
    void *real = gl4es_GetProcAddress(name);
    if (!real && cd_env_on("RECOMP_IMPTRACE")) cd_log("gl: %s not provided by gl4es", name);
    return thunk_for(name, real);
}

static void *al_lib(void) {
    if (!g_al_lib) {
#ifdef __ANDROID__
        g_al_lib = dlopen("libopenal.so", RTLD_NOW | RTLD_LOCAL);
#else
        g_al_lib = dlopen("libopenal.so.1", RTLD_NOW | RTLD_LOCAL);
#endif
        if (!g_al_lib) cd_log("openal: dlopen failed: %s", dlerror());
    }
    return g_al_lib;
}
static void *wrap_alGetProcAddress(const char *name);
static void *al_proc(const char *name) {
    if (!name) return 0;
    if (!strcmp(name, "alGetProcAddress") || !strcmp(name, "alcGetProcAddress_x86")) return thunk_for(name, (void *)wrap_alGetProcAddress);
    void *h = al_lib();
    void *real = h ? dlsym(h, name) : 0;
    if (!real) {   /* extension entry points (EFX) */
        void *(*gpa)(const char *) = h ? (void *(*)(const char *))dlsym(h, "alGetProcAddress") : 0;
        if (gpa) real = gpa(name);
    }
    if (!strcmp(name, "alcGetProcAddress")) {
        extern void *aa_alcGetProcAddress(void *dev, const char *n);
        real = (void *)aa_alcGetProcAddress;
    }
    return thunk_for(name, real);
}
static void *wrap_alGetProcAddress(const char *name) { return al_proc(name); }
void *aa_alcGetProcAddress(void *dev, const char *n) {
    (void)dev;
    void *h = al_lib();
    void *(*gpa)(void *, const char *) = h ? (void *(*)(void *, const char *))dlsym(h, "alcGetProcAddress") : 0;
    void *real = gpa ? gpa(dev, n) : 0;
    return thunk_for(n, real);
}

/* ---- dlopen/dlsym/dlclose/dlerror as seen by x86 code (dlerror: NULL unless the last call failed, then cleared) ---- */
static _Thread_local const char *g_dlerr;
void *aa_x86_dlopen(const char *path, int flags) {
    const char *b = path ? strrchr(path, '/') : 0;
    b = b ? b + 1 : path;
    if (b && (!strncmp(b, "libGL.so", 8) || !strcmp(b, "libGL"))) { cd_log("dlopen(%s) -> virtual GL (gl4es)", path); return AA_VH_GL; }
    if (b && (!strncmp(b, "libopenal", 9) || !strncmp(b, "openal", 6))) {
        if (!al_lib()) return 0;
        cd_log("dlopen(%s) -> native OpenAL", path);
        return AA_VH_AL;
    }
    cd_log("dlopen(%s) from x86 code: refused (not an x86 library we can load)", path ? path : "NULL");
    (void)flags;
    g_dlerr = "recomp: library not available";
    return 0;
}
void *aa_x86_dlsym(void *h, const char *sym) {
    void *r = 0;
    if (h == AA_VH_GL) r = aa_gl_proc(sym);
    else if (h == AA_VH_AL) r = al_proc(sym);
    if (!r) g_dlerr = "recomp: symbol not found";
    return r;
}
int aa_x86_dlclose(void *h) { (void)h; return 0; }
const char *aa_x86_dlerror(void) { const char *e = g_dlerr; g_dlerr = 0; return e; }

void *wz_resolve_thunk(uint64_t vma) {
    if (vma >= WZ_THUNK_GL_BASE && vma < WZ_THUNK_GL_BASE + 16ULL * AA_THUNK_MAX_SLOTS) {
        uint32_t slot = (uint32_t)((vma - WZ_THUNK_GL_BASE) >> 4);
        void *fn = g_real[slot];
        if (!fn) cd_fatal("called unpopulated thunk slot %u (%s)", slot,
                          slot >= WZ_GL_STATIC_COUNT ? g_dyn_names[slot - WZ_GL_STATIC_COUNT] : wz_gl_meta[slot].name);
        g_thunk_fn = fn;
        if (slot < WZ_GL_STATIC_COUNT && wz_gl_meta[slot].abi == WZ_GL_ABI_STACK_MIX) {
            g_thunk_mix = (void *)wz_gl_meta[slot].mix_fn;
            return (void *)x86_thunk_raw_gl_mix;
        }
        /* GL (gl4es) calls are leaves: keep the lifted-code lock (no callbacks into x86); RECOMP_GL_UNLOCK=1 to release */
        if (g_gl_keep < 0) g_gl_keep = !cd_env_on("RECOMP_GL_UNLOCK");
        if (slot < WZ_GL_STATIC_COUNT && g_gl_keep) return (void *)x86_thunk_keeplock;
        return (void *)x86_thunk_unlock;
    }
    cd_fatal("unknown thunk vma 0x%llx", (unsigned long long)vma);
}
