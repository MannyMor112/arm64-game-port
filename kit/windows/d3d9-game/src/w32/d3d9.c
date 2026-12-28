/* d3d9.c - Direct3D 9 shim: COM objects in guest memory + stdcall method thunks.
 *
 * Correct IDirect3D9 / IDirect3DDevice9 / resource vtable layouts (see d3d9_vt.h).
 * Current stage: real per-object metadata and storage (textures, buffers, surfaces, shaders, render states,
 * transforms, constants) so the engine can boot and run its render loop; GLES translation is layered on later.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#include <unistd.h>

#include "w32.h"
#include "d9_slots.h"
#include "d3d9_vt.h"

extern const int w32_extra_base;
extern __thread volatile uint64_t _asm_program_counter;
extern __thread volatile uint32_t ebp;

static uint32_t stub_for(int slot) {
    return W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)(w32_extra_base + slot);
}

/* object layout in guest memory: [vtbl ptr][Obj header][vtbl slots...] */
enum {
    K_D3D9 = 1, K_DEV, K_TEX, K_CUBE, K_VOL, K_SURF, K_VB, K_IB,
    K_VS, K_PS, K_DECL, K_QUERY, K_STATE, K_SWAP
};

typedef struct {
    uint32_t magic, kind, refs, parent, device;
    uint32_t w, h, depth, levels, fmt, usage, pool;
    uint32_t data, size, extra;
    /* GLES backend bookkeeping (host only) */
    uint32_t gl_name, gl_dirty, gl_lo, gl_hi, gl_flags, gl_updates; uint64_t gl_pers;
    uint32_t owner_tex, owner_face, owner_level;
} Obj;

#define OBJ_HDR_OFF 4
#define OBJ_VT_OFF 128

static Obj *obj_of(uint32_t o) { return (Obj *)(uintptr_t)(o + OBJ_HDR_OFF); }

static uint32_t mk_object(const int *vt, int nslots, uint32_t kind) {
    uint32_t o = w32_galloc(OBJ_VT_OFF + 4u * (uint32_t)nslots);
    Obj *h = obj_of(o);
    memset((void *)(uintptr_t)o, 0, OBJ_VT_OFF);
    h->magic = 0x39334457u;
    h->kind = kind;
    h->refs = 1;
    uint32_t *v = (uint32_t *)(uintptr_t)(o + OBJ_VT_OFF);
    for (int i = 0; i < nslots; i++) v[i] = stub_for(vt[i]);
    *(uint32_t *)(uintptr_t)o = o + OBJ_VT_OFF;
    return o;
}

/* ---- host-side device state ---- */
void w32_set_display(int w, int h);
static int cur_w = 1280, cur_h = 720;
static uint32_t g_back_fmt = 22;
static uint32_t g_d3d9, g_device, g_hwnd, g_behavior_flags;
static uint32_t g_backbuffer, g_swapchain, g_cur_rt, g_cur_ds;
static uint32_t g_autods;   /* the implicit depth-stencil surface */
#define MAX_LIGHTS 64
/* Everything a state block can hold, as words, so recording a block is a bitmap over this struct. */
typedef struct {
    uint32_t render[256], tex_stage[16][34], sampler[16][14], textures[16];
    uint32_t vs_const[256][4], ps_const[256][4], vs_const_i[16][4], ps_const_i[16][4], vs_const_b[16], ps_const_b[16];
    uint32_t transform[512][16], viewport[6], scissor[4];
    uint32_t stream_buf[16], stream_off[16], stream_stride[16], stream_freq[16];
    uint32_t indices, decl, vs, ps, fvf;
    uint32_t material[17], lights[MAX_LIGHTS][26], light_on[MAX_LIGHTS], clip_plane[6][4];
} DevState;
#define STATE_WORDS (sizeof(DevState) / 4)
typedef struct { DevState v; uint8_t mask[STATE_WORDS]; } StateBlock;
static DevState S;
static StateBlock *g_rec;       /* block being recorded, or NULL */
static DevState g_rec_saved;
static void st_touch(const void *p, size_t n) {
    if (g_rec) memset(g_rec->mask + ((const uint32_t *)p - (const uint32_t *)&S), 1, (n + 3) / 4);
}
#define g_render_states S.render
#define g_tex_stage S.tex_stage
#define g_sampler S.sampler
#define g_textures S.textures
#define g_vs_const S.vs_const
#define g_ps_const S.ps_const
#define g_vs_const_i S.vs_const_i
#define g_ps_const_i S.ps_const_i
#define g_vs_const_b S.vs_const_b
#define g_ps_const_b S.ps_const_b
#define g_transform S.transform
#define g_viewport S.viewport
#define g_scissor S.scissor
#define g_stream_buf S.stream_buf
#define g_stream_off S.stream_off
#define g_stream_stride S.stream_stride
#define g_stream_freq S.stream_freq
#define g_indices S.indices
#define g_cur_decl S.decl
#define g_cur_vs S.vs
#define g_cur_ps S.ps
#define g_fvf S.fvf
#define g_material S.material
#define g_lights S.lights
#define g_light_on S.light_on
static uint32_t n_present, n_clear, n_draw, n_scene, n_tex, n_buf, n_vb, n_ib, n_surf;
static uint32_t n_cre_vs, n_cre_ps, n_set_vs, n_set_ps, n_cre_decl, n_set_decl, n_set_fvf;

static uint32_t u32_at(uint32_t a) { return a ? *(const uint32_t *)(uintptr_t)a : 0; }
static void set_u32(uint32_t a, uint32_t v) { if (a) *(uint32_t *)(uintptr_t)a = v; }
static void set_zero(uint32_t a, uint32_t n) { if (a && n) memset((void *)(uintptr_t)a, 0, n); }

static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static void init_defaults(uint32_t w, uint32_t h) {
    memset(&S, 0, sizeof S);
    for (int i = 0; i < 512; i++)
        g_transform[i][0] = g_transform[i][5] = g_transform[i][10] = g_transform[i][15] = 0x3f800000u;
    g_viewport[2] = w; g_viewport[3] = h; g_viewport[5] = 0x3f800000u;
    g_scissor[2] = w; g_scissor[3] = h;
    static const uint16_t defs[][2] = {
        {7,1},{8,3},{9,2},{14,1},{16,1},{19,2},{20,1},{22,3},{23,4},{25,8},{53,1},{54,1},{55,1},{56,8},
        {136,1},{137,1},{141,1},{142,1},{145,1},{146,2},{161,1},{168,15},{171,1},{186,1},{187,1},{188,1},{189,8},
        {190,15},{191,15},{192,15},{207,2},{208,1},{209,1}
    };
    for (unsigned i = 0; i < sizeof defs / sizeof defs[0]; i++) g_render_states[defs[i][0]] = defs[i][1];
    static const uint8_t ones[] = {37, 38, 154, 155, 158};
    for (unsigned i = 0; i < sizeof ones; i++) g_render_states[ones[i]] = 0x3f800000u;
    g_render_states[166] = fbits(64.f);
    g_render_states[58] = g_render_states[59] = g_render_states[60] = g_render_states[193] = 0xffffffffu;
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t *t = g_tex_stage[i], *m = g_sampler[i];
        t[1] = i ? 1 : 4; t[4] = i ? 1 : 2;
        t[2] = t[5] = 2; t[3] = t[6] = 1; t[11] = i; t[26] = t[27] = 1; t[28] = 1;
        m[1] = m[2] = m[3] = 1; m[5] = m[6] = 1; m[10] = 1;
        g_stream_freq[i] = 1;
    }
    /* default light: directional, white diffuse, along +z */
    for (int i = 0; i < MAX_LIGHTS; i++) {
        g_lights[i][0] = 3; g_lights[i][1] = g_lights[i][2] = g_lights[i][3] = g_lights[i][18] = 0x3f800000u;
    }
    g_cur_rt = 0; g_cur_ds = g_autods;
}

/* D3DFORMAT sizes */
static int fmt_block_bytes(uint32_t f) {
    switch (f) {
    case 0x31545844u: return 8;   /* D3DFMT_DXT1 */
    case 0x32545844u: case 0x33545844u: case 0x34545844u: case 0x35545844u: return 16; /* DXT3/DXT5 */
    case 0x32444331u: return 16;
    default: return 0;
    }
}
static int fmt_bpp(uint32_t f) {
    int b = fmt_block_bytes(f);
    if (b) return -b;
    switch (f) {
    case 27: case 28: case 41: case 50: case 52: return 1;
    case 23: case 24: case 25: case 26: case 29: case 30: case 40: case 51: case 60: case 61:
    case 70: case 73: case 80: case 81: case 101: case 111:
    case 0x32595559u: case 0x59565955u: return 2;
    case 36: case 110: case 113: case 115: return 8;
    case 116: return 16;
    default: return 4;
    }
}
static uint32_t fmt_level_size(uint32_t fmt, uint32_t w, uint32_t h, uint32_t d) {
    if (!w) w = 1; if (!h) h = 1; if (!d) d = 1;
    int bp = fmt_bpp(fmt);
    if (bp < 0) return ((w + 3) / 4) * ((h + 3) / 4) * (uint32_t)(-bp) * d;
    return w * h * (uint32_t)bp * d;
}
static uint32_t calc_chain_size(uint32_t fmt, uint32_t w, uint32_t h, uint32_t levels) {
    if (!levels) levels = 1;
    uint32_t total = 0, cw = w ? w : 1, ch = h ? h : 1;
    for (uint32_t i = 0; i < levels && i < 16; i++) {
        total += fmt_level_size(fmt, cw, ch, 1);
        if (cw > 1) cw >>= 1; if (ch > 1) ch >>= 1;
    }
    return total ? total : 4;
}
static uint32_t calc_volume_size(uint32_t fmt, uint32_t w, uint32_t h, uint32_t depth, uint32_t levels) {
    if (!levels) levels = 1;
    uint32_t total = 0, cw = w ? w : 1, ch = h ? h : 1, cd = depth ? depth : 1;
    for (uint32_t i = 0; i < levels && i < 16; i++) {
        total += fmt_level_size(fmt, cw, ch, cd);
        if (cw > 1) cw >>= 1; if (ch > 1) ch >>= 1; if (cd > 1) cd >>= 1;
    }
    return total ? total : 4;
}
static uint32_t level_offset(const Obj *t, uint32_t level, uint32_t depth) {
    uint32_t off = 0, cw = t->w ? t->w : 1, ch = t->h ? t->h : 1, cd = depth ? depth : 1;
    for (uint32_t i = 0; i < level && i < 16; i++) {
        off += fmt_level_size(t->fmt, cw, ch, cd);
        if (cw > 1) cw >>= 1; if (ch > 1) ch >>= 1; if (cd > 1) cd >>= 1;
    }
    return off;
}
static uint32_t level_pitch(const Obj *t, uint32_t level) {
    uint32_t cw = t->w ? t->w : 1, ch = t->h ? t->h : 1;
    for (uint32_t i = 0; i < level && i < 16; i++) { if (cw > 1) cw >>= 1; if (ch > 1) ch >>= 1; }
    (void)ch;
    int bp = fmt_bpp(t->fmt);
    if (bp < 0) return ((cw + 3) / 4) * (uint32_t)(-bp);
    return cw * (uint32_t)bp;
}

/* ---- D3D9 caps ---- */
static void write_caps(uint32_t dest) {
    if (!dest) return;
    /* D3DCAPS9 by dword: a shader model 2 card with full fixed-function support, minus bump mapping and clip planes */
    static const uint32_t caps[76] = {
        [0] = 1, [3] = 0x60020000, [4] = 0x20, [5] = 0x80000001, [6] = 1, [7] = 0x19bff0, [8] = 0x28cf2, [9] = 0x7332191,
        [10] = 0xff, [11] = 0x3fff, [12] = 0x3fff, [13] = 0xff, [14] = 0x84208, [15] = 0x1ec05,
        [16] = 0x3030700, [17] = 0x3030300, [18] = 0x3030300, [19] = 0x17, [20] = 0x17, [21] = 0x1f,
        [22] = 4096, [23] = 4096, [24] = 256, [25] = 8192, [26] = 4096, [27] = 16, [28] = 0x501502f9,
        [29] = 0xccbebc20, [30] = 0xccbebc20, [31] = 0x4cbebc20, [32] = 0x4cbebc20, [34] = 0x1ff, [35] = 0x100008,
        [36] = 0x39effff & ~0x10000, [37] = 8, [38] = 8, [39] = 0x13b, [40] = 8, [41] = 0, [42] = 4, [43] = 0,
        [44] = 0x42800000, [45] = 0xfffff, [46] = 0xffffff, [47] = 16, [48] = 255,
        [49] = 0xfffe0200, [50] = 256, [51] = 0xffff0200, [52] = 0x41000000,
        [53] = 0x11, [58] = 1, [59] = 0x3ff, [60] = 1, [61] = 0x3000300, [63] = 0, [64] = 12, [65] = 1,
        [68] = 12, [70] = 96, [72] = 65535, [73] = 65535, [74] = 512, [75] = 512
    };
    memcpy((void *)(uintptr_t)dest, caps, sizeof caps);
}

/* ---- GLES backend hooks (d3d9_gles.inc) ---- */
static int gles_init(int w, int h);
static void gles_resize(int w, int h);
static void gles_tex_dirty(Obj *t);
static void gles_tex_dirty_level(Obj *t, uint32_t level);
static void gles_read_surface(uint32_t surf, uint32_t dst);
static void gles_surface_written(uint32_t surf);
static void gles_fill(uint32_t surf, const int32_t *rect, uint32_t color);
static void gles_buf_dirty(Obj *b, uint32_t off, uint32_t size, uint32_t flags);
static void gles_set_render_target(uint32_t surf_obj);
static void gles_set_depth(uint32_t surf_obj);
static void gles_clear(uint32_t flags, uint32_t color, uint32_t zbits, uint32_t stencil, uint32_t nrects, const int32_t *rects);
static void gles_present(void);
static void gles_stats_log(int frames);
static int gles_draw(int32_t prim_type, int32_t base, int32_t minv, int32_t nv,
                     int32_t start, int32_t primcount, int indexed);
static int gles_draw_up(int32_t prim_type, int32_t primitives, int32_t data, int32_t stride,
                        int indexed, int32_t minv, int32_t nv, int32_t count_idx,
                        int32_t idx, int32_t idxfmt);
static void gles_stretch_rect(uint32_t src, const int32_t *sr, uint32_t dst, const int32_t *dr, int filter);

/* ---- common IUnknown / resource methods ---- */
int32_t d9_QueryInterface(int32_t o, int32_t a, int32_t b) {
    (void)a; if (b) set_u32((uint32_t)b, (uint32_t)o); return 0;
}
/* Lifetimes: a surface of a texture shares the texture's count. A resource whose count reaches 0 is queued and
 * freed at the next Present after which the device no longer has it bound (binding holds no count of its own). */
static uint32_t *g_dead; static int n_dead, cap_dead;
static Obj *counted(uint32_t o) { Obj *h = obj_of(o); return h->kind == K_SURF && h->owner_tex ? obj_of(h->owner_tex) : h; }
int32_t d9_AddRef(int32_t o) {
    if (o) return (int32_t)(++counted((uint32_t)o)->refs);
    return 1;
}
int32_t d9_Release(int32_t o) {
    if (!o) return 0;
    Obj *h = counted((uint32_t)o);
    if (!h->refs) return 0;
    if (--h->refs == 0 && ((h->kind >= K_TEX && h->kind <= K_IB) || h->kind == K_QUERY)) {
        uint32_t self = h == obj_of((uint32_t)o) ? (uint32_t)o : obj_of((uint32_t)o)->owner_tex;
        if (n_dead == cap_dead) g_dead = realloc(g_dead, (size_t)(cap_dead = cap_dead ? cap_dead * 2 : 256) * 4);
        g_dead[n_dead++] = self;
    }
    return (int32_t)h->refs;
}
static void gles_forget(Obj *h);
static void occ_free(Obj *h); static void occ_issue(Obj *h, int begin); static uint32_t occ_result(Obj *h);
static int is_bound(uint32_t o) {
    if (o == g_backbuffer || o == g_autods || o == g_cur_rt || o == g_cur_ds || o == S.indices) return 1;
    for (int i = 0; i < 16; i++) if (S.textures[i] == o || S.stream_buf[i] == o) return 1;
    return 0;
}
static void reap_dead(void) {
    int keep = 0;
    for (int i = 0; i < n_dead; i++) {
        uint32_t o = g_dead[i]; Obj *h = obj_of(o);
        if (h->refs || h->magic != 0x39334457u) continue;                          /* taken again through a Get call; Release queues it anew */
        int bound = is_bound(o);
        if (h->kind != K_SURF && h->kind != K_VB && h->kind != K_IB)
            for (uint32_t s = h->owner_tex; s && !bound; s = obj_of(s)->gl_flags) bound = is_bound(s);
        if (bound) { g_dead[keep++] = o; continue; }
        if (h->kind == K_TEX || h->kind == K_CUBE || h->kind == K_VOL)
            for (uint32_t s = h->owner_tex, nx; s; s = nx) { nx = obj_of(s)->gl_flags; obj_of(s)->magic = 0; w32_gfree(s); }
        if (h->kind == K_QUERY) occ_free(h); else gles_forget(h);
        w32_res_free(h->data); h->magic = 0; w32_gfree(o);
    }
    n_dead = keep;
}
int32_t d9_res_GetDevice(int32_t o, int32_t out) {
    (void)o; if (out) set_u32((uint32_t)out, g_device); return 0;
}
int32_t d9_res_GetType(int32_t o) {
    if (!o) return 3;
    switch (obj_of((uint32_t)o)->kind) {
    case K_SURF: return 1;
    case K_TEX: return 3;
    case K_VOL: return 4;
    case K_CUBE: return 5;
    case K_VB: return 6;
    case K_IB: return 7;
    case K_DECL: return 8;
    case K_VS: return 9;
    case K_PS: return 10;
    default: return 3;
    }
}
int32_t d9_res_GetLevelCount(int32_t o) {
    if (!o) return 1;
    Obj *h = obj_of((uint32_t)o);
    if (h->kind == K_TEX || h->kind == K_CUBE || h->kind == K_VOL) return (int32_t)(h->levels ? h->levels : 1);
    return 1;
}

/* ---- IDirect3D9 ---- */
int32_t d9_RegisterSoftwareDevice(int32_t o, int32_t p) { (void)o; (void)p; return 0; }
int32_t d9_GetAdapterCount(int32_t o) { (void)o; return 1; }
int32_t d9_GetAdapterIdentifier(int32_t o, int32_t adapter, int32_t flags, int32_t out) {
    (void)o; (void)adapter; (void)flags;
    if (out) {
        uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)out;
        memset(p, 0, 1100);
        strcpy((char *)p, "fc3-d3d9");
        strcpy((char *)p + 512, "ATI Radeon X800 Pro");
        strcpy((char *)p + 1024, "display0");
        *(uint32_t *)(uintptr_t)(uint32_t)(out + 0x420) = 0x00040000u;
        *(uint32_t *)(uintptr_t)(uint32_t)(out + 0x428) = 0x1002;
        *(uint32_t *)(uintptr_t)(uint32_t)(out + 0x42C) = 0x4A49;     /* Radeon X800 Pro: games of 2004-2006 pick shader model 2.x for it */
    }
    return 0;
}
__attribute__((weak)) int w32_wide_mode(uint32_t *w, uint32_t *h);
static uint32_t resolutions[][2] = {{0,0},{640,480},{960,720},{1280,960},{1440,1080},{1600,1200},{800,600},{1024,768},{1280,720},{1920,1080}};
__attribute__((weak)) void w32_before_modes(void);     /* a port may unlock display modes here */
int32_t d9_GetAdapterModeCount(int32_t o, int32_t adapter, int32_t fmt) {
    (void)o; (void)adapter;
    if (w32_before_modes) w32_before_modes();
    if (!w32_wide_mode || !w32_wide_mode(&resolutions[0][0], &resolutions[0][1])) { resolutions[0][0] = 640; resolutions[0][1] = 480; }
    return (fmt == 22 || fmt == 23 || fmt == 21) ? (int32_t)(sizeof resolutions / sizeof resolutions[0]) : 0;
}
int32_t d9_EnumAdapterModes(int32_t o, int32_t adapter, int32_t fmt, int32_t mode, int32_t out) {
    (void)o; (void)adapter;
    int n = (fmt == 22 || fmt == 23 || fmt == 21) ? (int)(sizeof resolutions / sizeof resolutions[0]) : 0;
    if (mode < 0 || mode >= n || !out) return (int32_t)0x8876086Cu;
    uint32_t *p = (uint32_t *)(uintptr_t)(uint32_t)out;
    p[0] = resolutions[mode][0]; p[1] = resolutions[mode][1]; p[2] = 60; p[3] = (uint32_t)fmt;
    return 0;
}
int32_t d9_GetAdapterDisplayMode(int32_t o, int32_t adapter, int32_t out) {
    (void)o; (void)adapter;
    if (out) {
        uint32_t *p = (uint32_t *)(uintptr_t)(uint32_t)out;
        p[0] = (uint32_t)cur_w; p[1] = (uint32_t)cur_h; p[2] = 60; p[3] = 22;
    }
    return 0;
}
int32_t d9_CheckDeviceType(int32_t o, int32_t adapter, int32_t devtype, int32_t displayfmt, int32_t backfmt, int32_t windowed) {
    (void)o;(void)adapter;(void)devtype;(void)displayfmt;(void)backfmt;(void)windowed; return 0;
}
static int d3d_depth_fmt(uint32_t f) { return f == 75 || f == 77 || f == 80 || f == 71 || f == 82 || f == 83; }
static int tex_fmt_ok(uint32_t f) {
    switch (f) {
    case 21: case 22: case 23: case 24: case 25: case 26: case 28: case 30: case 32: case 50: case 51: case 60: case 63:
    case 0x31545844u: case 0x32545844u: case 0x33545844u: case 0x34545844u: case 0x35545844u: case 0x32595559u: return 1;
    default: return 0;
    }
}
int32_t d9_CheckDeviceFormat(int32_t o, int32_t adapter, int32_t devtype, int32_t adapterfmt,
                             int32_t usage, int32_t rtype, int32_t fmt) {
    (void)o;(void)adapter;(void)devtype;(void)adapterfmt;
    uint32_t f = (uint32_t)fmt;
    const int32_t no = (int32_t)0x8876086Au;
    if (rtype == 6 || rtype == 7) return 0;
    if (usage & 2) return d3d_depth_fmt(f) && rtype == 1 ? 0 : no;
    if (usage & 1) return f == 21 || f == 22 || f == 23 || f == 25 ? 0 : no;
    if (rtype == 1 && d3d_depth_fmt(f)) return no;
    return tex_fmt_ok(f) ? 0 : no;
}
int32_t d9_CheckDeviceMultiSampleType(int32_t o, int32_t adapter, int32_t devtype, int32_t fmt,
                                      int32_t windowed, int32_t ms, int32_t q) {
    (void)o;(void)adapter;(void)devtype;(void)fmt;(void)windowed;
    if (q) set_u32((uint32_t)q, 1);
    return ms == 0 ? 0 : (int32_t)0x8876086Au;
}
int32_t d9_CheckDepthStencilMatch(int32_t o, int32_t adapter, int32_t devtype, int32_t adapterfmt,
                                  int32_t rtf, int32_t dsf) {
    (void)o;(void)adapter;(void)devtype;(void)adapterfmt;(void)rtf;
    return d3d_depth_fmt((uint32_t)dsf) ? 0 : (int32_t)0x8876086Au;
}
int32_t d9_CheckDeviceFormatConversion(int32_t o, int32_t adapter, int32_t devtype, int32_t src, int32_t dst) {
    (void)o;(void)adapter;(void)devtype;(void)src;(void)dst; return 0;
}
int32_t d9_GetDeviceCaps(int32_t o, int32_t adapter, int32_t devtype, int32_t caps) {
    (void)o;(void)adapter;(void)devtype; write_caps((uint32_t)caps); return 0;
}
int32_t d9_GetAdapterMonitor(int32_t o, int32_t adapter) { (void)o;(void)adapter; return 1; }
extern int w32_d3d_mt; void w32_d3d_enter(void);
int32_t d9_CreateDevice(int32_t o, int32_t adapter, int32_t type, int32_t hwnd, int32_t flags,
                        int32_t params, int32_t devout) {
    (void)o;(void)adapter;(void)type;
    g_hwnd = (uint32_t)hwnd; g_behavior_flags = (uint32_t)flags;
    uint32_t bw = 0, bh = 0, bfmt = 22, depthfmt = 75, windowed = 1;
    if (params) {
        const uint32_t *pp = (const uint32_t *)(uintptr_t)(uint32_t)params;
        bw = pp[0]; bh = pp[1]; bfmt = pp[2]; windowed = pp[8]; depthfmt = pp[10];
    }
    (void)depthfmt;
    if (!bw) bw = 1280; if (!bh) bh = 720;
    if (bw > 4096) bw = 4096; if (bh > 4096) bh = 4096;
    cur_w = (int)bw; cur_h = (int)bh; g_back_fmt = bfmt;
    w32_d3d_mt = (flags & 4) != 0;                       /* D3DCREATE_MULTITHREADED */
    if (w32_d3d_mt) w32_d3d_enter();
    w32_log("D3D9 CreateDevice(%dx%d fmt=%u windowed=%u flags=%#x params=%#x)", cur_w, cur_h, bfmt, windowed,
            (unsigned)g_behavior_flags, (unsigned)params);
    g_device = mk_object(vt_dev, 119, K_DEV);
    if (params && ((const uint32_t *)(uintptr_t)(uint32_t)params)[9]) {
        g_autods = mk_object(vt_surf, 17, K_SURF);
        Obj *ds = obj_of(g_autods);
        ds->w = bw; ds->h = bh; ds->depth = ds->levels = 1; ds->fmt = depthfmt; ds->usage = 2; ds->device = g_device;
    }
    init_defaults(bw, bh);
    g_backbuffer = mk_object(vt_surf, 17, K_SURF);
    Obj *bb = obj_of(g_backbuffer);
    bb->w = bw; bb->h = bh; bb->depth = 1; bb->fmt = bfmt; bb->levels = 1;
    bb->size = fmt_level_size(bfmt, bw, bh, 1);
    bb->data = w32_res_alloc(bb->size ? bb->size : 4);
    bb->device = g_device;
    g_swapchain = mk_object(vt_swap, 10, K_SWAP);
    obj_of(g_swapchain)->device = g_device;
    if (devout) set_u32((uint32_t)devout, g_device);
    bb->usage = 1;
    if (!windowed) w32_set_display(cur_w, cur_h);
    gles_init(cur_w, cur_h);
    return 0;
}

/* ---- IDirect3DDevice9 ---- */
int32_t d9d_TestCooperativeLevel(int32_t o) { (void)o; return 0; }
int32_t d9d_GetAvailableTextureMem(int32_t o) { (void)o; return 128 << 20; }
int32_t d9d_EvictManagedResources(int32_t o) { (void)o; return 0; }
int32_t d9d_GetDirect3D(int32_t o, int32_t out) { (void)o; if (out) set_u32((uint32_t)out, g_d3d9); return 0; }
int32_t d9d_GetDeviceCaps(int32_t o, int32_t caps) { (void)o; write_caps((uint32_t)caps); return 0; }
int32_t d9d_GetDisplayMode(int32_t o, int32_t sc, int32_t out) {
    (void)o;(void)sc;
    if (out) { uint32_t *p = (uint32_t *)(uintptr_t)(uint32_t)out; p[0] = (uint32_t)cur_w; p[1] = (uint32_t)cur_h; p[2] = 60; p[3] = 22; }
    return 0;
}
int32_t d9d_GetCreationParameters(int32_t o, int32_t out) {
    (void)o;
    if (out) { uint32_t *p = (uint32_t *)(uintptr_t)(uint32_t)out; p[0] = 0; p[1] = 1; p[2] = g_hwnd; p[3] = g_behavior_flags; }
    return 0;
}
int32_t d9d_SetCursorProperties(int32_t o, int32_t x, int32_t y, int32_t s) { (void)o;(void)x;(void)y;(void)s; return 0; }
int32_t d9d_SetCursorPosition(int32_t o, int32_t x, int32_t y) { (void)o;(void)x;(void)y; return 0; }
int32_t d9d_ShowCursor(int32_t o, int32_t b) { (void)o; return b ? 1 : 0; }
static uint32_t new_swapchain(void) {
    uint32_t s = mk_object(vt_swap, 10, K_SWAP);
    obj_of(s)->device = g_device;
    return s;
}
int32_t d9d_CreateAdditionalSwapChain(int32_t o, int32_t params, int32_t out) {
    (void)o;(void)params; if (out) set_u32((uint32_t)out, new_swapchain()); return 0;
}
int32_t d9d_GetSwapChain(int32_t o, int32_t i, int32_t out) {
    (void)o; if (i != 0) return (int32_t)0x8876086Cu;
    if (out) set_u32((uint32_t)out, g_swapchain ? g_swapchain : (g_swapchain = new_swapchain()));
    return 0;
}
int32_t d9d_GetNumberOfSwapChains(int32_t o) { (void)o; return 1; }
int32_t d9d_Reset(int32_t o, int32_t params) {
    (void)o;
    if (params) {
        const uint32_t *pp = (const uint32_t *)(uintptr_t)(uint32_t)params;
        if (pp[0]) cur_w = (int)pp[0];
        if (pp[1]) cur_h = (int)pp[1];
    }
    w32_log("D3D9 Reset -> %dx%d", cur_w, cur_h);
    if (params) g_back_fmt = ((const uint32_t *)(uintptr_t)(uint32_t)params)[2];
    if (g_backbuffer) { Obj *bb = obj_of(g_backbuffer); bb->w = (uint32_t)cur_w; bb->h = (uint32_t)cur_h;
        bb->fmt = g_back_fmt; bb->size = fmt_level_size(g_back_fmt, bb->w, bb->h, 1); w32_res_free(bb->data); bb->data = w32_res_alloc(bb->size); }
    if (g_autods) { Obj *ds = obj_of(g_autods); ds->w = (uint32_t)cur_w; ds->h = (uint32_t)cur_h; }
    if (params && !((const uint32_t *)(uintptr_t)(uint32_t)params)[8]) w32_set_display(cur_w, cur_h);
    gles_resize(cur_w, cur_h);
    init_defaults((uint32_t)cur_w, (uint32_t)cur_h);
    gles_set_depth(g_cur_ds);
    return 0;
}
#define PERF_N 300
int32_t d9d_Present(int32_t o, int32_t a, int32_t b, int32_t c, int32_t d) {
    (void)o;(void)a;(void)b;(void)c;(void)d;
    extern volatile unsigned w32_frames;
    n_present++; w32_frames++;
    {   /* once per PERF_N frames: rate, CPU time of this thread outside Present, time in Present (GL driver, display and the 60 Hz limit) */
        static int64_t t_wall, t_cpu, in_present, cpu_present;
        struct timespec w0, c0, w1, c1;
        clock_gettime(CLOCK_MONOTONIC, &w0); clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c0);
        gles_present();
        clock_gettime(CLOCK_MONOTONIC, &w1); clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c1);
#define NS(t) ((t).tv_sec * 1000000000LL + (t).tv_nsec)
        in_present += NS(w1) - NS(w0); cpu_present += NS(c1) - NS(c0);
        if (n_present % PERF_N == 0) {
            if (t_wall) w32_log("PERF: %.1f fps, game+draw calls %.2f ms CPU, present %.2f ms", PERF_N * 1e9 / (double)(NS(w1) - t_wall),
                                (double)(NS(c1) - t_cpu - cpu_present) / 1e6 / PERF_N, (double)in_present / 1e6 / PERF_N);
            gles_stats_log(PERF_N);
            t_wall = NS(w1); t_cpu = NS(c1); in_present = cpu_present = 0;
        }
    }
    reap_dead();
    if (n_present % 1000 == 0) { unsigned a, b; w32_heap_stats(&a, &b); w32_log("MEM: %u MB live, %u MB of the arena used, %u MB graphics copies", a, b, w32_res_mb()); }
    return 0;
}
static void ref_out(int32_t out, uint32_t obj) { if (out) set_u32((uint32_t)out, obj); if (obj) d9_AddRef((int32_t)obj); }
int32_t d9d_GetBackBuffer(int32_t o, int32_t sc, int32_t idx, int32_t type, int32_t out) {
    (void)o;(void)sc;(void)idx;(void)type; ref_out(out, g_backbuffer); return 0;
}
int32_t d9d_GetRasterStatus(int32_t o, int32_t sc, int32_t out) {
    (void)o;(void)sc; if (out) { set_u32((uint32_t)out, 0); set_u32((uint32_t)out + 4, 0); } return 0;
}
int32_t d9d_SetDialogBoxMode(int32_t o, int32_t b) { (void)o;(void)b; return 0; }
int32_t d9d_SetGammaRamp(int32_t o, int32_t i, int32_t flags, int32_t ramp) { (void)o;(void)i;(void)flags;(void)ramp; return 0; }
int32_t d9d_GetGammaRamp(int32_t o, int32_t i, int32_t ramp) { (void)o;(void)i; set_zero((uint32_t)ramp, 1536); return 0; }

static int32_t full_levels(uint32_t w, uint32_t h) {
    int32_t n = 1;
    while (w > 1 || h > 1) { w >>= 1; h >>= 1; n++; }
    return n;
}
int32_t d9d_CreateTexture(int32_t o, int32_t w, int32_t h, int32_t levels, int32_t usage, int32_t fmt,
                          int32_t pool, int32_t out, int32_t shared) {
    (void)o;(void)shared;
    if (!out) return (int32_t)0x8876086Cu;
    if (usage & 0x400) levels = 1;
    if (!levels) levels = full_levels((uint32_t)w, (uint32_t)h);
    uint32_t t = mk_object(vt_tex, 22, K_TEX);
    Obj *th = obj_of(t);
    th->device = g_device; th->w = (uint32_t)w; th->h = (uint32_t)h; th->depth = 1;
    th->levels = (uint32_t)levels; th->fmt = (uint32_t)fmt; th->usage = (uint32_t)usage; th->pool = (uint32_t)pool;
    th->size = calc_chain_size(th->fmt, th->w, th->h, th->levels);
    th->data = w32_res_alloc(th->size);
    set_u32((uint32_t)out, t);
    n_tex++;
    if (n_tex <= 8) w32_log("D3D9 CreateTexture %dx%d lv=%d fmt=%u usage=%#x pool=%u -> %#x",
                            w, h, levels, (unsigned)fmt, (unsigned)usage, pool, t);
    return 0;
}
int32_t d9d_CreateVolumeTexture(int32_t o, int32_t w, int32_t h, int32_t d, int32_t levels, int32_t usage,
                                int32_t fmt, int32_t pool, int32_t out, int32_t shared) {
    (void)o;(void)shared;
    if (!out) return (int32_t)0x8876086Cu;
    uint32_t t = mk_object(vt_vol, 22, K_VOL);
    Obj *th = obj_of(t);
    th->device = g_device; th->w = (uint32_t)w; th->h = (uint32_t)h; th->depth = (uint32_t)d;
    th->levels = (uint32_t)levels; th->fmt = (uint32_t)fmt; th->usage = (uint32_t)usage; th->pool = (uint32_t)pool;
    th->size = calc_volume_size(th->fmt, th->w, th->h, th->depth, th->levels);
    th->data = w32_res_alloc(th->size);
    { static int n_vol; if (n_vol++ < 16)
        w32_log("D3D9 CreateVolumeTexture %ux%ux%u lv=%u fmt=%d usage=%#x pool=%d -> %#x pc=%#llx", w, h, d, levels, fmt, (unsigned)usage, pool, t, (unsigned long long)_asm_program_counter); }
    set_u32((uint32_t)out, t);
    return 0;
}
int32_t d9d_CreateCubeTexture(int32_t o, int32_t edge, int32_t levels, int32_t usage, int32_t fmt,
                              int32_t pool, int32_t out, int32_t shared) {
    (void)o;(void)shared;
    if (!out) return (int32_t)0x8876086Cu;
    if (usage & 0x400) levels = 1;
    if (!levels) levels = full_levels((uint32_t)edge, (uint32_t)edge);
    uint32_t t = mk_object(vt_cube, 22, K_CUBE);
    Obj *th = obj_of(t);
    th->device = g_device; th->w = (uint32_t)edge; th->h = (uint32_t)edge; th->depth = 6;
    th->levels = (uint32_t)levels; th->fmt = (uint32_t)fmt; th->usage = (uint32_t)usage; th->pool = (uint32_t)pool;
    uint32_t face = calc_chain_size(th->fmt, th->w, th->h, th->levels);
    th->size = face * 6;
    th->extra = face;
    th->data = w32_res_alloc(th->size);
    set_u32((uint32_t)out, t);
    return 0;
}
int32_t d9d_CreateVertexBuffer(int32_t o, int32_t len, int32_t usage, int32_t fvf, int32_t pool, int32_t out, int32_t shared) {
    (void)o;(void)shared;
    if (!out) return (int32_t)0x8876086Cu;
    uint32_t b = mk_object(vt_buf, 14, K_VB);
    Obj *bh = obj_of(b);
    bh->device = g_device; bh->size = (uint32_t)len; bh->usage = (uint32_t)usage; bh->pool = (uint32_t)pool;
    bh->extra = (uint32_t)fvf; bh->levels = 1;
    bh->data = w32_res_alloc(len ? (uint32_t)len : 4);
    set_u32((uint32_t)out, b);
    n_vb++;
    if (n_vb <= 4) w32_log("D3D9 CreateVertexBuffer len=%d usage=%#x fvf=%#x pool=%d -> %#x", len, (unsigned)usage, (unsigned)fvf, pool, b);
    return 0;
}
int32_t d9d_CreateIndexBuffer(int32_t o, int32_t len, int32_t usage, int32_t fmt, int32_t pool, int32_t out, int32_t shared) {
    (void)o;(void)shared;
    if (!out) return (int32_t)0x8876086Cu;
    uint32_t b = mk_object(vt_buf, 14, K_IB);
    Obj *bh = obj_of(b);
    bh->device = g_device; bh->size = (uint32_t)len; bh->usage = (uint32_t)usage; bh->pool = (uint32_t)pool;
    bh->fmt = (uint32_t)fmt; bh->levels = 1;
    bh->data = w32_res_alloc(len ? (uint32_t)len : 4);
    set_u32((uint32_t)out, b);
    n_ib++;
    if (n_ib <= 4) w32_log("D3D9 CreateIndexBuffer len=%d fmt=%d -> %#x", len, fmt, b);
    return 0;
}
static uint32_t mk_surface(uint32_t w, uint32_t h, uint32_t fmt, uint32_t parent, uint32_t data, uint32_t size) {
    uint32_t s = mk_object(vt_surf, 17, K_SURF);
    Obj *sh = obj_of(s);
    sh->device = g_device; sh->w = w; sh->h = h; sh->depth = 1; sh->levels = 1;
    sh->fmt = fmt; sh->parent = parent; sh->data = data; sh->size = size;
    n_surf++;
    return s;
}
int32_t d9d_CreateRenderTarget(int32_t o, int32_t w, int32_t h, int32_t fmt, int32_t ms, int32_t msq,
                               int32_t lockable, int32_t out, int32_t shared) {
    (void)o;(void)ms;(void)msq;(void)lockable;(void)shared;
    if (!out) return (int32_t)0x8876086Cu;
    uint32_t size = fmt_level_size((uint32_t)fmt, (uint32_t)w, (uint32_t)h, 1);
    uint32_t s = mk_surface((uint32_t)w, (uint32_t)h, (uint32_t)fmt, 0, w32_res_alloc(size), size);
    obj_of(s)->usage = 1;
    set_u32((uint32_t)out, s);
    w32_log("D3D9 CreateRenderTarget %dx%d fmt=%u -> %#x", w, h, (unsigned)fmt, s);
    return 0;
}
int32_t d9d_CreateDepthStencilSurface(int32_t o, int32_t w, int32_t h, int32_t fmt, int32_t ms, int32_t msq,
                                      int32_t discard, int32_t out, int32_t shared) {
    (void)o;(void)ms;(void)msq;(void)discard;(void)shared;
    if (!out) return (int32_t)0x8876086Cu;
    uint32_t size = fmt_level_size((uint32_t)fmt, (uint32_t)w, (uint32_t)h, 1);
    uint32_t s = mk_surface((uint32_t)w, (uint32_t)h, (uint32_t)fmt, 0, w32_res_alloc(size), size);
    obj_of(s)->usage = 2;
    set_u32((uint32_t)out, s);
    w32_log("D3D9 CreateDepthStencilSurface %dx%d fmt=%u -> %#x", w, h, (unsigned)fmt, s);
    return 0;
}
static uint32_t surf_pitch(const Obj *s) {
    int bp = fmt_bpp(s->fmt);
    return bp < 0 ? ((s->w + 3) / 4) * (uint32_t)-bp : s->w * (uint32_t)bp;
}
static uint32_t surf_addr(const Obj *s, uint32_t x, uint32_t y) {
    int bp = fmt_bpp(s->fmt);
    return bp < 0 ? s->data + (y / 4) * surf_pitch(s) + (x / 4) * (uint32_t)-bp : s->data + y * surf_pitch(s) + x * (uint32_t)bp;
}
int32_t d9d_UpdateSurface(int32_t o, int32_t src, int32_t sr, int32_t dst, int32_t dp) {
    (void)o;
    if (!src || !dst) return (int32_t)0x8876086Cu;
    Obj *a = obj_of((uint32_t)src), *b = obj_of((uint32_t)dst);
    int32_t r[4] = {0, 0, (int32_t)a->w, (int32_t)a->h}, p[2] = {0, 0};
    if (sr) memcpy(r, (const void *)(uintptr_t)(uint32_t)sr, 16);
    if (dp) memcpy(p, (const void *)(uintptr_t)(uint32_t)dp, 8);
    int bp = fmt_bpp(a->fmt), blk = bp < 0 ? 4 : 1;
    int32_t w = r[2] - r[0], h = r[3] - r[1];
    if (a->fmt != b->fmt || w <= 0 || h <= 0 || p[0] + w > (int32_t)((b->w + blk - 1) / blk * blk) || p[1] + h > (int32_t)((b->h + blk - 1) / blk * blk))
        return (int32_t)0x8876086Cu;
    uint32_t row = (uint32_t)((w + blk - 1) / blk) * (uint32_t)(bp < 0 ? -bp : bp);
    for (int32_t y = 0; y < h; y += blk)
        memcpy((void *)(uintptr_t)surf_addr(b, (uint32_t)p[0], (uint32_t)(p[1] + y)), (const void *)(uintptr_t)surf_addr(a, (uint32_t)r[0], (uint32_t)(r[1] + y)), row);
    gles_surface_written((uint32_t)dst);
    return 0;
}
int32_t d9d_UpdateTexture(int32_t o, int32_t src, int32_t dst) {
    (void)o; Obj *a = obj_of((uint32_t)src), *b = obj_of((uint32_t)dst);
    if (a->data && b->data && a->size && b->size) memcpy((void *)(uintptr_t)b->data, (const void *)(uintptr_t)a->data,
                                                         a->size < b->size ? a->size : b->size);
    gles_tex_dirty(b);
    return 0;
}
int32_t d9d_GetRenderTargetData(int32_t o, int32_t rt, int32_t dst) {
    (void)o; if (rt && dst) gles_read_surface((uint32_t)rt, (uint32_t)dst); return 0;
}
int32_t d9d_GetFrontBufferData(int32_t o, int32_t sc, int32_t dst) { (void)o;(void)sc; if (dst) gles_read_surface(g_backbuffer, (uint32_t)dst); return 0; }
int32_t d9d_StretchRect(int32_t o, int32_t src, int32_t sr, int32_t dst, int32_t dr, int32_t filter) {
    (void)o;
    if (!src || !dst) return (int32_t)0x8876086Cu;
    gles_stretch_rect((uint32_t)src, (const int32_t *)(uintptr_t)(uint32_t)sr, (uint32_t)dst, (const int32_t *)(uintptr_t)(uint32_t)dr, filter);
    return 0;
}
int32_t d9d_ColorFill(int32_t o, int32_t surf, int32_t rect, int32_t color) {
    (void)o; if (!surf) return (int32_t)0x8876086Cu;
    gles_fill((uint32_t)surf, (const int32_t *)(uintptr_t)(uint32_t)rect, (uint32_t)color); return 0;
}
int32_t d9d_CreateOffscreenPlainSurface(int32_t o, int32_t w, int32_t h, int32_t fmt, int32_t pool,
                                        int32_t out, int32_t shared) {
    (void)o;(void)pool;(void)shared;
    if (!out) return (int32_t)0x8876086Cu;
    uint32_t size = fmt_level_size((uint32_t)fmt, (uint32_t)w, (uint32_t)h, 1);
    uint32_t s = mk_surface((uint32_t)w, (uint32_t)h, (uint32_t)fmt, 0, w32_res_alloc(size), size);
    set_u32((uint32_t)out, s);
    return 0;
}
int32_t d9d_SetRenderTarget(int32_t o, int32_t idx, int32_t surf) {
    (void)o;
    if (idx != 0) {
        static int n_mrtlog;
        if (n_mrtlog++ < 20) w32_log("D3D9 SetRenderTarget idx=%d surf=%#x", idx, surf);
        return 0;
    }
    g_cur_rt = (uint32_t)surf; gles_set_render_target(g_cur_rt);
    { Obj *rt = obj_of(surf ? (uint32_t)surf : g_backbuffer);
      g_viewport[0] = g_viewport[1] = g_viewport[4] = 0; g_viewport[2] = rt->w; g_viewport[3] = rt->h; g_viewport[5] = 0x3f800000u;
      g_scissor[0] = g_scissor[1] = 0; g_scissor[2] = rt->w; g_scissor[3] = rt->h; }
    return 0;
}
int32_t d9d_GetRenderTarget(int32_t o, int32_t idx, int32_t out) {
    (void)o; if (idx) { set_u32((uint32_t)out, 0); return (int32_t)0x88760866u; } ref_out(out, g_cur_rt ? g_cur_rt : g_backbuffer); return 0;
}
int32_t d9d_SetDepthStencilSurface(int32_t o, int32_t s) {
    (void)o;
    if ((uint32_t)s != g_cur_ds) {
        static int n_dslog;
        if (n_dslog++ < 40) {
            Obj *ds = s ? obj_of((uint32_t)s) : NULL;
            w32_log("D3D9 SetDepthStencilSurface %#x -> %#x tex=%#x fmt=%#x %ux%u", g_cur_ds, (uint32_t)s,
                    ds ? ds->owner_tex : 0, ds ? ds->fmt : 0, ds ? ds->w : 0, ds ? ds->h : 0);
        }
    }
    g_cur_ds = (uint32_t)s;
    gles_set_depth(g_cur_ds);
    return 0;
}
int32_t d9d_GetDepthStencilSurface(int32_t o, int32_t out) { (void)o; ref_out(out, g_cur_ds); return g_cur_ds ? 0 : (int32_t)0x88760866u; }
int32_t d9d_BeginScene(int32_t o) { (void)o; n_scene++; return 0; }
int32_t d9d_EndScene(int32_t o) { (void)o; return 0; }
int32_t d9d_Clear(int32_t o, int32_t count, int32_t rects, int32_t flags, int32_t color, int32_t z, int32_t stencil) {
    (void)o;
    n_clear++;
    gles_clear((uint32_t)flags, (uint32_t)color, (uint32_t)z, (uint32_t)stencil, rects ? (uint32_t)count : 0, (const int32_t *)(uintptr_t)(uint32_t)rects);
    return 0;
}
int32_t d9d_SetTransform(int32_t o, int32_t kind, int32_t m) {
    (void)o;
    if (m && (uint32_t)kind < 512) { memcpy(g_transform[kind], (const void *)(uintptr_t)(uint32_t)m, 64); st_touch(g_transform[kind], 64); }
    return 0;
}
int32_t d9d_GetTransform(int32_t o, int32_t kind, int32_t out) {
    (void)o;
    if (out) {
        if ((uint32_t)kind < 512) memcpy((void *)(uintptr_t)(uint32_t)out, g_transform[kind], 64);
        else memset((void *)(uintptr_t)(uint32_t)out, 0, 64);
    }
    return 0;
}
int32_t d9d_MultiplyTransform(int32_t o, int32_t kind, int32_t m) {
    (void)o;
    if (!m || (uint32_t)kind >= 512) return 0;
    const float *a = (const float *)(uintptr_t)(uint32_t)m;
    float out[16];
    float *b = (float *)(void *)g_transform[kind];
    /* D3D row-vector convention: result = m * existing (or existing * m; boot only needs no crash) */
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[r * 4 + k] * b[k * 4 + c];
            out[r * 4 + c] = s;
        }
    memcpy(g_transform[kind], out, 64); st_touch(g_transform[kind], 64);
    return 0;
}
int32_t d9d_SetViewport(int32_t o, int32_t vp) { (void)o; if (vp) { memcpy(g_viewport, (const void *)(uintptr_t)(uint32_t)vp, 24); st_touch(g_viewport, 24); } return 0; }
int32_t d9d_GetViewport(int32_t o, int32_t vp) { (void)o; if (vp) memcpy((void *)(uintptr_t)(uint32_t)vp, g_viewport, 24); return 0; }
int32_t d9d_SetMaterial(int32_t o, int32_t m) { (void)o; if (m) { memcpy(g_material, (const void *)(uintptr_t)(uint32_t)m, 68); st_touch(g_material, 68); } return 0; }
int32_t d9d_GetMaterial(int32_t o, int32_t m) { (void)o; if (m) memcpy((void *)(uintptr_t)(uint32_t)m, g_material, 68); return 0; }
int32_t d9d_SetLight(int32_t o, int32_t idx, int32_t l) {
    (void)o;
    if ((uint32_t)idx >= MAX_LIGHTS) { w32_log("D3D9 SetLight index %d ignored", idx); return 0; }
    if (l) { memcpy(g_lights[idx], (const void *)(uintptr_t)(uint32_t)l, 104); st_touch(g_lights[idx], 104); }
    return 0;
}
int32_t d9d_GetLight(int32_t o, int32_t idx, int32_t l) { (void)o; if (l && (uint32_t)idx < MAX_LIGHTS) memcpy((void *)(uintptr_t)(uint32_t)l, g_lights[idx], 104); return 0; }
int32_t d9d_LightEnable(int32_t o, int32_t idx, int32_t en) { (void)o; if ((uint32_t)idx < MAX_LIGHTS) { g_light_on[idx] = en != 0; st_touch(&g_light_on[idx], 4); } return 0; }
int32_t d9d_GetLightEnable(int32_t o, int32_t idx, int32_t en) { (void)o; set_u32((uint32_t)en, (uint32_t)idx < MAX_LIGHTS ? g_light_on[idx] : 0); return 0; }
int32_t d9d_SetClipPlane(int32_t o, int32_t idx, int32_t pl) { (void)o; if (pl && (uint32_t)idx < 6) { memcpy(S.clip_plane[idx], (const void *)(uintptr_t)(uint32_t)pl, 16); st_touch(S.clip_plane[idx], 16); } return 0; }
int32_t d9d_GetClipPlane(int32_t o, int32_t idx, int32_t pl) { (void)o; if (pl && (uint32_t)idx < 6) memcpy((void *)(uintptr_t)(uint32_t)pl, S.clip_plane[idx], 16); return 0; }
int32_t d9d_SetRenderState(int32_t o, int32_t st, int32_t v) { (void)o; if ((uint32_t)st < 256) { g_render_states[st] = (uint32_t)v; st_touch(&g_render_states[st], 4); } return 0; }
int32_t d9d_GetRenderState(int32_t o, int32_t st, int32_t out) { (void)o; if (out) set_u32((uint32_t)out, (uint32_t)st < 256 ? g_render_states[st] : 0); return 0; }
/* State blocks live on the host; the guest object's `extra` is an index into this table. */
static StateBlock **g_blocks; static uint32_t g_nblocks;
static uint32_t mk_block(StateBlock *b) {
    g_blocks = realloc(g_blocks, (g_nblocks + 1) * sizeof *g_blocks);
    g_blocks[g_nblocks] = b;
    uint32_t o = mk_object(vt_state, 6, K_STATE);
    obj_of(o)->extra = g_nblocks++; obj_of(o)->device = g_device;
    return o;
}
int32_t d9d_CreateStateBlock(int32_t o, int32_t type, int32_t out) {
    (void)o;(void)type;
    StateBlock *b = malloc(sizeof *b);
    b->v = S; memset(b->mask, 1, sizeof b->mask);
    if (out) set_u32((uint32_t)out, mk_block(b));
    return 0;
}
int32_t d9d_BeginStateBlock(int32_t o) {
    (void)o;
    if (g_rec) return (int32_t)0x8876086Cu;
    g_rec_saved = S; g_rec = calloc(1, sizeof *g_rec);
    return 0;
}
int32_t d9d_EndStateBlock(int32_t o, int32_t out) {
    (void)o;
    if (!g_rec) return (int32_t)0x8876086Cu;
    g_rec->v = S; S = g_rec_saved;
    if (out) set_u32((uint32_t)out, mk_block(g_rec));
    g_rec = NULL;
    return 0;
}
static StateBlock *block_of(int32_t o) { uint32_t i = o ? obj_of((uint32_t)o)->extra : g_nblocks; return i < g_nblocks ? g_blocks[i] : NULL; }
int32_t d9d_StateBlock_Capture(int32_t o) {
    StateBlock *b = block_of(o);
    if (b) for (size_t i = 0; i < STATE_WORDS; i++) if (b->mask[i]) ((uint32_t *)&b->v)[i] = ((uint32_t *)&S)[i];
    return 0;
}
int32_t d9d_StateBlock_Apply(int32_t o) {
    StateBlock *b = block_of(o);
    if (b) for (size_t i = 0; i < STATE_WORDS; i++) if (b->mask[i]) ((uint32_t *)&S)[i] = ((uint32_t *)&b->v)[i];
    return 0;
}
int32_t d9d_SetClipStatus(int32_t o, int32_t c) { (void)o;(void)c; return 0; }
int32_t d9d_GetClipStatus(int32_t o, int32_t c) { (void)o; set_zero((uint32_t)c, 32); return 0; }
int32_t d9d_GetTexture(int32_t o, int32_t stage, int32_t out) { (void)o; ref_out(out, (uint32_t)stage < 16 ? g_textures[stage] : 0); return 0; }
int32_t d9d_SetTexture(int32_t o, int32_t stage, int32_t tex) { (void)o; if ((uint32_t)stage < 16) { g_textures[stage] = (uint32_t)tex; st_touch(&g_textures[stage], 4); } return 0; }
int32_t d9d_GetTextureStageState(int32_t o, int32_t stage, int32_t type, int32_t out) {
    (void)o; if (out) set_u32((uint32_t)out,
        (uint32_t)stage < 16 && (uint32_t)type < 34 ? g_tex_stage[stage][type] : 0);
    return 0;
}
int32_t d9d_SetTextureStageState(int32_t o, int32_t stage, int32_t type, int32_t v) {
    (void)o; if ((uint32_t)stage < 16 && (uint32_t)type < 34) { g_tex_stage[stage][type] = (uint32_t)v; st_touch(&g_tex_stage[stage][type], 4); } return 0;
}
int32_t d9d_GetSamplerState(int32_t o, int32_t sampler, int32_t type, int32_t out) {
    (void)o; if (out) set_u32((uint32_t)out,
        (uint32_t)sampler < 16 && (uint32_t)type < 14 ? g_sampler[sampler][type] : 0);
    return 0;
}
int32_t d9d_SetSamplerState(int32_t o, int32_t sampler, int32_t type, int32_t v) {
    (void)o; if ((uint32_t)sampler < 16 && (uint32_t)type < 14) { g_sampler[sampler][type] = (uint32_t)v; st_touch(&g_sampler[sampler][type], 4); } return 0;
}
int32_t d9d_ValidateDevice(int32_t o, int32_t out) { (void)o; set_u32((uint32_t)out, 1); return 0; }
int32_t d9d_SetPaletteEntries(int32_t o, int32_t num, int32_t e) { (void)o;(void)num;(void)e; return 0; }
int32_t d9d_GetPaletteEntries(int32_t o, int32_t num, int32_t e) { (void)o;(void)num; set_zero((uint32_t)e, 1024); return 0; }
int32_t d9d_SetCurrentTexturePalette(int32_t o, int32_t n) { (void)o;(void)n; return 0; }
int32_t d9d_GetCurrentTexturePalette(int32_t o, int32_t n) { (void)o; set_u32((uint32_t)n, 0); return 0; }
int32_t d9d_SetScissorRect(int32_t o, int32_t r) { (void)o; if (r) { memcpy(g_scissor, (const void *)(uintptr_t)(uint32_t)r, 16); st_touch(g_scissor, 16); } return 0; }
int32_t d9d_GetScissorRect(int32_t o, int32_t r) { (void)o; if (r) memcpy((void *)(uintptr_t)(uint32_t)r, g_scissor, 16); return 0; }
int32_t d9d_SetSoftwareVertexProcessing(int32_t o, int32_t b) { (void)o;(void)b; return 0; }
int32_t d9d_GetSoftwareVertexProcessing(int32_t o) { (void)o; return 0; }
int32_t d9d_SetNPatchMode(int32_t o, int32_t n) { (void)o;(void)n; return 0; }
int32_t d9d_GetNPatchMode(int32_t o) { (void)o; return 0; }
int32_t d9d_DrawPrimitive(int32_t o, int32_t pt, int32_t start, int32_t count) {
    (void)o; n_draw++;
    gles_draw(pt, start, 0, 0, 0, count, 0);
    return 0;
}
int32_t d9d_DrawIndexedPrimitive(int32_t o, int32_t pt, int32_t bv, int32_t minv, int32_t nv, int32_t start, int32_t count) {
    (void)o; n_draw++;
    gles_draw(pt, bv, minv, nv, start, count, 1);
    return 0;
}
int32_t d9d_DrawPrimitiveUP(int32_t o, int32_t pt, int32_t count, int32_t data, int32_t stride) {
    (void)o; n_draw++;
    gles_draw_up(pt, count, data, stride, 0, 0, 0, 0, 0, 0);
    return 0;
}
int32_t d9d_DrawIndexedPrimitiveUP(int32_t o, int32_t pt, int32_t minv, int32_t nv, int32_t count, int32_t idx,
                                   int32_t fmt, int32_t data, int32_t stride) {
    (void)o; n_draw++;
    gles_draw_up(pt, count, data, stride, 1, minv, nv, count, idx, fmt);
    return 0;
}
int32_t d9d_ProcessVertices(int32_t o, int32_t si, int32_t di, int32_t vc, int32_t dst, int32_t decl, int32_t flags) {
    (void)o;(void)si;(void)di;(void)vc;(void)dst;(void)decl;(void)flags; return 0;
}
int32_t d9d_CreateVertexDeclaration(int32_t o, int32_t elems, int32_t out) {
    (void)o; n_cre_decl++;
    if (!out) return (int32_t)0x8876086Cu;
    uint32_t d = mk_object(vt_decl, 5, K_DECL);
    if (elems) {
        const uint32_t *p = (const uint32_t *)(uintptr_t)(uint32_t)elems;
        uint32_t n = 0;
        while (n < 64 && (p[2 * n] & 0xffffu) != 0xffu) n++;
        n++;
        uint32_t bytes = n * 8u;
        uint32_t copy = w32_guest_alloc(bytes);
        memcpy((void *)(uintptr_t)copy, p, bytes);
        obj_of(d)->data = copy;
        obj_of(d)->size = bytes;
    }
    set_u32((uint32_t)out, d);
    return 0;
}
int32_t d9d_SetVertexDeclaration(int32_t o, int32_t d) { (void)o; n_set_decl++; g_cur_decl = (uint32_t)d; g_fvf = 0; st_touch(&S.decl, 4); st_touch(&S.fvf, 4); return 0; }
int32_t d9d_GetVertexDeclaration(int32_t o, int32_t out) { (void)o; ref_out(out, g_cur_decl); return 0; }
int32_t d9d_SetFVF(int32_t o, int32_t fvf) { (void)o; n_set_fvf++; if (fvf) { g_fvf = (uint32_t)fvf; g_cur_decl = 0; st_touch(&S.decl, 4); st_touch(&S.fvf, 4); } return 0; }
int32_t d9d_GetFVF(int32_t o, int32_t out) { (void)o; if (out) set_u32((uint32_t)out, g_fvf); return 0; }
static uint32_t shader_words(const uint32_t *p) {
    if (!p) return 0;
    unsigned major = (p[0] >> 8) & 255;
    uint32_t len = 1;
    while (len < 16384) {
        uint32_t tok = p[len];
        uint32_t op = tok & 0xffffu;
        len++;
        if (op == 0xffffu) break;
        if (op == 0xfffeu) { len += (tok >> 16) & 0x7fffu; continue; }
        if (major <= 1) {
            if (op == 0x0051u) { len += 5; continue; } /* DEF: 5 parameter tokens */
            if (op == 0x002au) { len += 4; continue; } /* CALL/LOOP? conservative */
            while (len < 16384 && (p[len] & 0x80000000u)) len++;
        } else {
            len += (tok >> 24) & 15u;
        }
    }
    return len > 16384 ? 16384 : len;
}
static uint32_t mk_shader(uint32_t kind, uint32_t func) {
    uint32_t s = mk_object(vt_shd, 5, kind);
    Obj *sh = obj_of(s);
    sh->device = g_device;
    /* D3D9 copies shader bytecode at Create*Shader time; copy it into guest memory too. */
    if (func) {
        const uint32_t *p = (const uint32_t *)(uintptr_t)func;
        uint32_t words = shader_words(p);
        uint32_t bytes = words * 4u;
        uint32_t copy = w32_guest_alloc(bytes ? bytes : 4u);
        if (words) memcpy((void *)(uintptr_t)copy, p, bytes);
        sh->data = copy;
        sh->size = bytes;
    }
    return s;
}
int32_t d9d_CreateVertexShader(int32_t o, int32_t func, int32_t out) {
    (void)o; n_cre_vs++; if (!out) return (int32_t)0x8876086Cu;
    set_u32((uint32_t)out, mk_shader(K_VS, (uint32_t)func)); return 0;
}
int32_t d9d_GetVertexShader(int32_t o, int32_t out) { (void)o; ref_out(out, g_cur_vs); return 0; }
int32_t d9d_SetVertexShader(int32_t o, int32_t s) { (void)o; n_set_vs++; g_cur_vs = (uint32_t)s; st_touch(&S.vs, 4); return 0; }
int32_t d9d_GetVertexShaderConstantF(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o; if (!data) return 0;
    for (int i = 0; i < n && reg + i < 256; i++) memcpy((void *)(uintptr_t)(uint32_t)(data + (uint32_t)(i * 16)), g_vs_const[reg + i], 16);
    return 0;
}
int32_t d9d_SetVertexShaderConstantF(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o;
    if (!data || reg < 0 || n <= 0 || reg >= 256) return 0;
    if (n > 256 - reg) n = 256 - reg;
    memcpy(g_vs_const[reg], (const void *)(uintptr_t)(uint32_t)data, (size_t)n * 16); st_touch(g_vs_const[reg], (size_t)n * 16);
    return 0;
}
int32_t d9d_GetVertexShaderConstantI(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o; if (!data) return 0;
    for (int i = 0; i < n && reg + i >= 0 && reg + i < 16; i++) memcpy((void *)(uintptr_t)(uint32_t)(data + (uint32_t)(i * 16)), g_vs_const_i[reg + i], 16);
    return 0;
}
int32_t d9d_SetVertexShaderConstantI(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o; if (!data) return 0;
    for (int i = 0; i < n && reg + i >= 0 && reg + i < 16; i++) memcpy(g_vs_const_i[reg + i], (const void *)(uintptr_t)(uint32_t)(data + (uint32_t)(i * 16)), 16);
    return 0;
}
int32_t d9d_GetVertexShaderConstantB(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o; if (!data) return 0;
    for (int i = 0; i < n && reg + i >= 0 && reg + i < 16; i++) set_u32((uint32_t)data + (uint32_t)(i * 4), g_vs_const_b[reg + i]);
    return 0;
}
int32_t d9d_SetVertexShaderConstantB(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o; if (!data) return 0;
    for (int i = 0; i < n && reg + i >= 0 && reg + i < 16; i++) g_vs_const_b[reg + i] = u32_at((uint32_t)data + (uint32_t)(i * 4));
    return 0;
}
int32_t d9d_SetStreamSource(int32_t o, int32_t stream, int32_t buf, int32_t off, int32_t stride) {
    (void)o;
    if ((uint32_t)stream < 16) { g_stream_buf[stream] = (uint32_t)buf; g_stream_off[stream] = (uint32_t)off; g_stream_stride[stream] = (uint32_t)stride;
        st_touch(&g_stream_buf[stream], 4); st_touch(&g_stream_off[stream], 4); st_touch(&g_stream_stride[stream], 4); }
    return 0;
}
int32_t d9d_GetStreamSource(int32_t o, int32_t stream, int32_t outbuf, int32_t outoff, int32_t outstride) {
    (void)o;
    if ((uint32_t)stream < 16) {
        ref_out(outbuf, g_stream_buf[stream]);
        if (outoff) set_u32((uint32_t)outoff, g_stream_off[stream]);
        if (outstride) set_u32((uint32_t)outstride, g_stream_stride[stream]);
    } else { if (outbuf) set_u32((uint32_t)outbuf, 0); if (outoff) set_u32((uint32_t)outoff, 0); if (outstride) set_u32((uint32_t)outstride, 0); }
    return 0;
}
int32_t d9d_SetStreamSourceFreq(int32_t o, int32_t stream, int32_t setting) {
    (void)o; if ((uint32_t)stream < 16) g_stream_freq[stream] = (uint32_t)setting; return 0;
}
int32_t d9d_GetStreamSourceFreq(int32_t o, int32_t stream, int32_t out) {
    (void)o; if (out) set_u32((uint32_t)out, (uint32_t)stream < 16 ? g_stream_freq[stream] : 1); return 0;
}
int32_t d9d_SetIndices(int32_t o, int32_t ib) { (void)o; g_indices = (uint32_t)ib; st_touch(&S.indices, 4); return 0; }
int32_t d9d_GetIndices(int32_t o, int32_t out) { (void)o; ref_out(out, g_indices); return 0; }
int32_t d9d_CreatePixelShader(int32_t o, int32_t func, int32_t out) { n_cre_ps++;
    (void)o; if (!out) return (int32_t)0x8876086Cu;
    set_u32((uint32_t)out, mk_shader(K_PS, (uint32_t)func)); return 0;
}
int32_t d9d_GetPixelShader(int32_t o, int32_t out) { (void)o; ref_out(out, g_cur_ps); return 0; }
int32_t d9d_SetPixelShader(int32_t o, int32_t s) { (void)o; n_set_ps++; g_cur_ps = (uint32_t)s; st_touch(&S.ps, 4); return 0; }
int32_t d9d_GetPixelShaderConstantF(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o; if (!data) return 0;
    for (int i = 0; i < n && reg + i >= 0 && reg + i < 256; i++) memcpy((void *)(uintptr_t)(uint32_t)(data + (uint32_t)(i * 16)), g_ps_const[reg + i], 16);
    return 0;
}
int32_t d9d_SetPixelShaderConstantF(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o;
    if (!data || reg < 0 || n <= 0 || reg >= 256) return 0;
    if (n > 256 - reg) n = 256 - reg;
    memcpy(g_ps_const[reg], (const void *)(uintptr_t)(uint32_t)data, (size_t)n * 16); st_touch(g_ps_const[reg], (size_t)n * 16);
    return 0;
}
int32_t d9d_GetPixelShaderConstantI(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o; if (!data) return 0;
    for (int i = 0; i < n && reg + i >= 0 && reg + i < 16; i++) memcpy((void *)(uintptr_t)(uint32_t)(data + (uint32_t)(i * 16)), g_ps_const_i[reg + i], 16);
    return 0;
}
int32_t d9d_SetPixelShaderConstantI(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o; if (!data) return 0;
    for (int i = 0; i < n && reg + i >= 0 && reg + i < 16; i++) memcpy(g_ps_const_i[reg + i], (const void *)(uintptr_t)(uint32_t)(data + (uint32_t)(i * 16)), 16);
    return 0;
}
int32_t d9d_GetPixelShaderConstantB(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o; if (!data) return 0;
    for (int i = 0; i < n && reg + i >= 0 && reg + i < 16; i++) set_u32((uint32_t)data + (uint32_t)(i * 4), g_ps_const_b[reg + i]);
    return 0;
}
int32_t d9d_SetPixelShaderConstantB(int32_t o, int32_t reg, int32_t data, int32_t n) {
    (void)o; if (!data) return 0;
    for (int i = 0; i < n && reg + i >= 0 && reg + i < 16; i++) g_ps_const_b[reg + i] = u32_at((uint32_t)data + (uint32_t)(i * 4));
    return 0;
}
int32_t d9d_DrawRectPatch(int32_t o, int32_t h, int32_t segs, int32_t info) { (void)o;(void)h;(void)segs;(void)info; return 0; }
int32_t d9d_DrawTriPatch(int32_t o, int32_t h, int32_t segs, int32_t info) { (void)o;(void)h;(void)segs;(void)info; return 0; }
int32_t d9d_DeletePatch(int32_t o, int32_t h) { (void)o;(void)h; return 0; }
int32_t d9d_CreateQuery(int32_t o, int32_t type, int32_t out) {
    if (!out) return type == 8 || type == 9 ? 0 : (int32_t)0x8876086Au;   /* NULL asks whether the type is supported */
    (void)o; if (!out) return (int32_t)0x8876086Cu;
    uint32_t q = mk_object(vt_query, 8, K_QUERY);
    obj_of(q)->extra = (uint32_t)type;
    set_u32((uint32_t)out, q);
    return 0;
}

/* ---- textures ---- */
static void fill_surf_desc(uint32_t out, uint32_t fmt, uint32_t type, uint32_t usage, uint32_t pool, uint32_t w, uint32_t h) {
    if (!out) return;
    uint32_t *p = (uint32_t *)(uintptr_t)out;
    p[0] = fmt; p[1] = type; p[2] = usage; p[3] = pool; p[4] = 0; p[5] = 0; p[6] = w; p[7] = h;
}
int32_t d9_tex_GetLevelDesc(int32_t o, int32_t level, int32_t out) {
    if (!o) return (int32_t)0x8876086Cu;
    Obj *t = obj_of((uint32_t)o);
    uint32_t cw = t->w, ch = t->h;
    for (int i = 0; i < level && i < 16; i++) { if (cw > 1) cw >>= 1; if (ch > 1) ch >>= 1; }
    fill_surf_desc((uint32_t)out, t->fmt, t->kind == K_TEX ? 3 : t->kind == K_CUBE ? 5 : 4,
                   t->usage, t->pool, cw, ch);
    return 0;
}
static uint32_t get_tex_surface(uint32_t tex, uint32_t face, uint32_t level) {
    Obj *t = obj_of(tex);
    for (uint32_t s = t->owner_tex; s; s = obj_of(s)->gl_flags)   /* the texture's list of surfaces made so far */
        if (obj_of(s)->owner_face == face && obj_of(s)->owner_level == level) { t->refs++; return s; }
    uint32_t cw = t->w ? t->w : 1, ch = t->h ? t->h : 1;
    for (uint32_t i = 0; i < level && i < 16; i++) { if (cw > 1) cw >>= 1; if (ch > 1) ch >>= 1; }
    uint32_t off;
    if (t->kind == K_CUBE) off = (t->kind == K_CUBE ? face * t->extra : 0) + level_offset(t, level, 1);
    else if (t->kind == K_VOL) {
        uint32_t d = t->depth ? t->depth : 1;
        for (uint32_t i = 0; i < level && i < 16; i++) if (d > 1) d >>= 1;
        off = level_offset(t, level, t->depth);
    } else off = level_offset(t, level, 1);
    uint32_t size = fmt_level_size(t->fmt, cw, ch, t->kind == K_VOL ? (t->depth ? t->depth : 1) : 1);
    uint32_t s = mk_surface(cw, ch, t->fmt, tex, t->data + off, size);
    { Obj *so = obj_of(s); so->owner_tex = tex; so->owner_face = face; so->owner_level = level; }
    { Obj *so = obj_of(s); so->gl_flags = t->owner_tex; t->owner_tex = s; so->usage = t->usage; so->pool = t->pool; }
    t->refs++;
    return s;
}
int32_t d9_tex_GetSurfaceLevel(int32_t o, int32_t level, int32_t out) {
    if (!o || !out) return (int32_t)0x8876086Cu;
    set_u32((uint32_t)out, get_tex_surface((uint32_t)o, 0, (uint32_t)level));
    return 0;
}
static uint32_t rect_offset(uint32_t fmt, uint32_t pitch, int32_t rect) {
    if (!rect) return 0;
    const uint32_t *r = (const uint32_t *)(uintptr_t)(uint32_t)rect;
    int bp = fmt_bpp(fmt);
    return bp < 0 ? r[1] / 4 * pitch + r[0] / 4 * (uint32_t)-bp : r[1] * pitch + r[0] * (uint32_t)bp;
}
int32_t d9_tex_LockRect(int32_t o, int32_t level, int32_t out, int32_t rect, int32_t flags) {
    (void)rect;(void)flags;
    if (!o || !out) return 0;
    Obj *t = obj_of((uint32_t)o);
    uint32_t off = level_offset(t, (uint32_t)level, 1);
    if (t->usage & 1) { uint32_t s = get_tex_surface((uint32_t)o, 0, (uint32_t)level); t->refs--; gles_read_surface(s, s); }
    set_u32((uint32_t)out, level_pitch(t, (uint32_t)level));
    set_u32((uint32_t)out + 4, t->data + off + rect_offset(t->fmt, level_pitch(t, (uint32_t)level), rect));
    if (!(flags & 0x10)) t->extra = 1;
    return 0;
}
int32_t d9_tex_UnlockRect(int32_t o, int32_t level) {
    if (o) { Obj *t = obj_of((uint32_t)o); if (t->extra) gles_tex_dirty_level(t, (uint32_t)level); t->extra = 0; }
    return 0;
}
int32_t d9_tex_AddDirtyRect(int32_t o, int32_t r) { (void)o;(void)r; return 0; }
int32_t d9_tex_GetCubeMapSurface(int32_t o, int32_t face, int32_t level, int32_t out) {
    if (!o || !out) return (int32_t)0x8876086Cu;
    set_u32((uint32_t)out, get_tex_surface((uint32_t)o, (uint32_t)face, (uint32_t)level));
    return 0;
}
int32_t d9_tex_LockRectCube(int32_t o, int32_t face, int32_t level, int32_t out, int32_t rect, int32_t flags) {
    (void)rect;(void)flags;
    if (!o || !out) return 0;
    Obj *t = obj_of((uint32_t)o);
    uint32_t off = (uint32_t)face * t->extra + level_offset(t, (uint32_t)level, 1);
    set_u32((uint32_t)out, level_pitch(t, (uint32_t)level));
    set_u32((uint32_t)out + 4, t->data + off + rect_offset(t->fmt, level_pitch(t, (uint32_t)level), rect));
    return 0;
}
int32_t d9_tex_UnlockRectCube(int32_t o, int32_t face, int32_t level) { (void)face;(void)level; if (o) gles_tex_dirty(obj_of((uint32_t)o)); return 0; }
int32_t d9_tex_AddDirtyRectCube(int32_t o, int32_t face, int32_t rect) { (void)o;(void)face;(void)rect; return 0; }
int32_t d9_tex_GetVolumeLevel(int32_t o, int32_t level, int32_t out) {
    if (!o || !out) return (int32_t)0x8876086Cu;
    set_u32((uint32_t)out, get_tex_surface((uint32_t)o, 0, (uint32_t)level));
    return 0;
}
int32_t d9_tex_LockBox(int32_t o, int32_t level, int32_t out, int32_t box, int32_t flags) {
    (void)box;(void)flags;
    if (!o || !out) return 0;
    Obj *t = obj_of((uint32_t)o);
    uint32_t off = level_offset(t, (uint32_t)level, t->depth);
    set_u32((uint32_t)out, level_pitch(t, (uint32_t)level));
    set_u32((uint32_t)out + 4, level_pitch(t, (uint32_t)level) * (t->h ? t->h : 1));
    set_u32((uint32_t)out + 8, t->data + off);
    { static int lbl; if (lbl++ < 200) {
        uint32_t bx[6] = {0,0,0,0,0,0};
        if (box) memcpy(bx, (const void *)(uintptr_t)(uint32_t)box, 24);
        w32_log("D3D9 LockBox %#x %ux%ux%u lv=%d box=%u,%u,%u..%u,%u,%u flags=%#x pitch=%u slice=%u",
                o, t->w, t->h, t->depth, level, bx[0], bx[1], bx[2], bx[3], bx[4], bx[5], flags,
                level_pitch(t, (uint32_t)level), level_pitch(t, (uint32_t)level) * (t->h ? t->h : 1));
    } }
    return 0;
}
int32_t d9_tex_UnlockBox(int32_t o, int32_t level) { (void)level; if (o) gles_tex_dirty(obj_of((uint32_t)o)); return 0; }
int32_t d9_tex_AddDirtyBox(int32_t o, int32_t box) { (void)o;(void)box; return 0; }

/* ---- surfaces / buffers / shaders / queries / declarations ---- */
int32_t d9_surf_GetContainer(int32_t o, int32_t riid, int32_t out) {
    (void)riid; ref_out(out, !o ? 0 : obj_of((uint32_t)o)->parent ? obj_of((uint32_t)o)->parent : g_device); return 0;
}
int32_t d9_surf_GetDesc(int32_t o, int32_t out) {
    if (o) { Obj *s = obj_of((uint32_t)o); fill_surf_desc((uint32_t)out, s->fmt, 1, s->usage, s->pool, s->w, s->h); }
    return 0;
}
int32_t d9_surf_LockRect(int32_t o, int32_t out, int32_t rect, int32_t flags) {
    if (!o || !out) return (int32_t)0x8876086Cu;
    Obj *s = obj_of((uint32_t)o);
    if (s->usage & 1) gles_read_surface((uint32_t)o, (uint32_t)o);
    set_u32((uint32_t)out, surf_pitch(s));
    set_u32((uint32_t)out + 4, s->data + rect_offset(s->fmt, surf_pitch(s), rect));
    s->extra = !(flags & 0x10);
    return 0;
}
int32_t d9_surf_UnlockRect(int32_t o) {
    if (o) { Obj *s = obj_of((uint32_t)o); if (s->extra) gles_surface_written((uint32_t)o); s->extra = 0; }
    return 0;
}
int32_t d9_buf_Lock(int32_t o, int32_t off, int32_t size, int32_t out, int32_t flags) {
    if (!o) { if (out) set_u32((uint32_t)out, 0); return 0; }
    Obj *b = obj_of((uint32_t)o);
    if (out) set_u32((uint32_t)out, b->data + (uint32_t)off);
    if (!(flags & 0x10)) gles_buf_dirty(b, (uint32_t)off, size ? (uint32_t)size : b->size - (uint32_t)off, (uint32_t)flags);
    return 0;
}
int32_t d9_buf_Unlock(int32_t o) { (void)o; return 0; }
int32_t d9_buf_GetDesc(int32_t o, int32_t out) {
    if (o && out) {
        Obj *b = obj_of((uint32_t)o);
        uint32_t *p = (uint32_t *)(uintptr_t)(uint32_t)out;
        /* D3DINDEXBUFFER_DESC is 20 bytes (Format,Type,Usage,Pool,Size); D3DVERTEXBUFFER_DESC adds FVF = 24 */
        int n = (b->kind == K_VB) ? 24 : 20;
        memset(p, 0, (size_t)n);
        p[0] = b->kind == K_VB ? 100 : b->fmt; p[1] = b->kind == K_VB ? 6 : 7; p[2] = b->usage; p[3] = b->pool;
        p[4] = b->size;
        if (b->kind == K_VB) p[5] = b->extra;
    }
    return 0;
}
int32_t d9_shd_GetFunction(int32_t o, int32_t data, int32_t size_out) {
    if (!o) return 0;
    Obj *s = obj_of((uint32_t)o);
    if (size_out) {
        uint32_t cap = u32_at((uint32_t)size_out);
        uint32_t n = s->size < cap ? s->size : cap;
        if (data && n && s->data) memcpy((void *)(uintptr_t)(uint32_t)data, (const void *)(uintptr_t)s->data, n);
        set_u32((uint32_t)size_out, s->size);
    }
    return 0;
}
int32_t d9_query_GetDevice(int32_t o, int32_t out) { (void)o; if (out) set_u32((uint32_t)out, g_device); return 0; }
int32_t d9_query_GetType(int32_t o) { return o ? (int32_t)obj_of((uint32_t)o)->extra : 0; }
int32_t d9_query_GetDataSize(int32_t o) { (void)o; return 4; }
int32_t d9_query_Issue(int32_t o, int32_t flags) {
    if (o && obj_of((uint32_t)o)->extra == 9) occ_issue(obj_of((uint32_t)o), flags & 2);    /* 2 begin, 1 end */
    return 0;
}
int32_t d9_query_GetData(int32_t o, int32_t data, int32_t size, int32_t flags) {
    (void)o;(void)flags; if (data && size > 0) memset((void *)(uintptr_t)(uint32_t)data, 0, (size_t)size);
    if (o && data && size >= 4 && obj_of((uint32_t)o)->extra == 8) set_u32((uint32_t)data, 1);   /* event queries are always done */
    if (o && data && size >= 4 && obj_of((uint32_t)o)->extra == 9) set_u32((uint32_t)data, occ_result(obj_of((uint32_t)o)));
    return 0;
}
int32_t d9_decl_GetDeclaration(int32_t o, int32_t data, int32_t count_out) {
    if (!o) return (int32_t)0x8876086Cu;
    Obj *d = obj_of((uint32_t)o);
    /* the count is output only, in elements; callers leave it uninitialised and pass a MAXD3DDECLLENGTH array */
    if (data && d->data) memcpy((void *)(uintptr_t)(uint32_t)data, (const void *)(uintptr_t)d->data, d->size);
    if (count_out) set_u32((uint32_t)count_out, d->size / 8);
    return 0;
}

/* ---- swap chain / state block extras ---- */
int32_t swap_Present(int32_t o, int32_t a, int32_t b, int32_t c, int32_t d) {
    (void)o;(void)a;(void)b;(void)c;(void)d; return d9d_Present(0,0,0,0,0);
}

/* ---- the D3D9 object (IDirect3D9) ---- */
int32_t Direct3DCreate9(int32_t sdk) {
    (void)sdk;
    g_d3d9 = mk_object(vt_d3d9, 17, K_D3D9);
    w32_log("D3D9 Direct3DCreate9 -> %#x", g_d3d9);
    return (int32_t)g_d3d9;
}

/* ---- helpers for D3DX (d3dx9_extra.c) to create resources without 32-bit host pointers ---- */
uint32_t w32_d3d9_new_tex(uint32_t w, uint32_t h, uint32_t levels, uint32_t usage, uint32_t fmt, uint32_t pool) {
    uint32_t t = mk_object(vt_tex, 22, K_TEX);
    Obj *th = obj_of(t);
    th->device = g_device; th->w = w; th->h = h; th->depth = 1; th->levels = levels;
    th->fmt = fmt; th->usage = usage; th->pool = pool;
    th->size = calc_chain_size(fmt, w, h, levels);
    th->data = w32_res_alloc(th->size ? th->size : 4);
    n_tex++;
    if (n_tex <= 8) w32_log("D3D9 new_tex %ux%u lv=%u fmt=%u -> %#x", w, h, levels, fmt, t);
    return t;
}
uint32_t w32_d3d9_new_cube(uint32_t edge, uint32_t levels, uint32_t usage, uint32_t fmt, uint32_t pool) {
    uint32_t t = mk_object(vt_cube, 22, K_CUBE);
    Obj *th = obj_of(t);
    th->device = g_device; th->w = edge; th->h = edge; th->depth = 6; th->levels = levels;
    th->fmt = fmt; th->usage = usage; th->pool = pool;
    uint32_t face = calc_chain_size(fmt, edge, edge, levels);
    th->size = face * 6; th->extra = face;
    th->data = w32_res_alloc(th->size ? th->size : 4);
    n_tex++;
    return t;
}
uint32_t w32_d3d9_new_vol(uint32_t w, uint32_t h, uint32_t d, uint32_t levels, uint32_t usage, uint32_t fmt, uint32_t pool) {
    uint32_t t = mk_object(vt_vol, 22, K_VOL);
    Obj *th = obj_of(t);
    th->device = g_device; th->w = w; th->h = h; th->depth = d; th->levels = levels;
    th->fmt = fmt; th->usage = usage; th->pool = pool;
    th->size = calc_volume_size(fmt, w, h, d, levels);
    th->data = w32_res_alloc(th->size ? th->size : 4);
    { static int n_vol2; if (n_vol2++ < 16)
        w32_log("D3D9 new_vol %ux%ux%u lv=%u fmt=%d usage=%#x -> %#x", w, h, d, levels, fmt, usage, t); }
    n_tex++;
    return t;
}
uint32_t w32_d3d9_res_data(uint32_t o) { return o ? obj_of(o)->data : 0; }
uint32_t w32_d3d9_res_size(uint32_t o) { return o ? obj_of(o)->size : 0; }
int w32_d3d9_surf_info(uint32_t o, uint32_t *w, uint32_t *h, uint32_t *fmt, uint32_t *data) {
    if (!o) return 0;
    Obj *s = obj_of(o);
    if (w) *w = s->w;
    if (h) *h = s->h;
    if (fmt) *fmt = s->fmt;
    if (data) *data = s->data;
    return 1;
}
int w32_d3d9_fmt_bpp(uint32_t f) { return fmt_bpp(f); }

#include "d3d9_gles.inc"
