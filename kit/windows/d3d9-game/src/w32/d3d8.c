/* d3d8.c - Direct3D 8 shim for Hamsterball (i386 PE guest).
 *
 * Guest-memory COM objects with correct D3D8 vtable layouts (see d3d8_vt.h) and real storage for resources.
 * Fixed-function T&L/lighting/rasterization to GLES lives in d3d8_gles.inc (included at the bottom).
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "w32.h"
#include "d9_slots.h"
#include "d3d8_vt.h"

extern const int w32_extra_base;
extern int w32_verbose;

static uint32_t stub_for(int slot) {
    return W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)(w32_extra_base + slot);
}

enum {
    K_D8D = 1, K_D8DEV, K_D8TEX, K_D8CUBE, K_D8VTEX, K_D8SURF, K_D8VB, K_D8IB, K_D8SWAP, K_D8VOL, K_D8BASE
};

typedef struct {
    uint32_t magic, kind, refs, parent, device;
    uint32_t w, h, depth, levels, usage, pool, fmt;
    uint32_t data, size, extra;
    uint32_t fvf, stride, cur_face, cur_level;
    uint32_t gl_name, gl_dirty, gl_lo, gl_hi, gl_flags;
    uint32_t owner_tex, owner_face, owner_level, container;
} Obj;

#define OBJ_HDR_OFF 4
#define OBJ_VT_OFF 128

static Obj *obj_of(uint32_t o) { return (Obj *)(uintptr_t)(o + OBJ_HDR_OFF); }

static uint32_t mk_object(const int *vt, int nslots, uint32_t kind) {
    uint32_t o = w32_guest_alloc(OBJ_VT_OFF + 4u * (uint32_t)nslots);
    memset((void *)(uintptr_t)o, 0, OBJ_VT_OFF + 4u * (uint32_t)nslots);
    Obj *h = obj_of(o);
    h->magic = 0x38443344u; /* D3D8 */
    h->kind = kind;
    h->refs = 1;
    uint32_t *v = (uint32_t *)(uintptr_t)(o + OBJ_VT_OFF);
    for (int i = 0; i < nslots; i++) v[i] = stub_for(vt[i]);
    *(uint32_t *)(uintptr_t)o = o + OBJ_VT_OFF;
    return o;
}

static uint32_t u32_at(uint32_t a) { return a ? *(const uint32_t *)(uintptr_t)a : 0; }
static void set_u32(uint32_t a, uint32_t v) { if (a) *(uint32_t *)(uintptr_t)a = v; }
static void set_zero(uint32_t a, uint32_t n) { if (a && n) memset((void *)(uintptr_t)a, 0, n); }
static void set_floats(uint32_t a, const float *f, uint32_t n) {
    if (a) memcpy((void *)(uintptr_t)a, f, n * 4);
}

/* ---- shared host-side D3D8 state ---- */
static int g_cur_w = 1024, g_cur_h = 768;
static uint32_t g_back_fmt = 22;
static uint32_t g_d3d8, g_device, g_hwnd, g_behavior_flags;
static uint32_t g_backbuffer, g_swapchain, g_cur_rt, g_cur_ds;
static uint32_t g_render_states[256], g_tex_stage[16][32], g_textures[16];
static uint32_t g_transform[512][16];
static uint32_t g_viewport[6];
static uint32_t g_material[17];
static uint32_t g_lights[256][26]; /* 104 bytes each */
static uint8_t  g_light_enabled[256];
static float    g_clip_plane[8][4];
static uint32_t g_stream_buf[16], g_stream_off[16], g_stream_stride[16];
static uint32_t g_indices, g_base_vertex;
static uint32_t g_vs_handle, g_ps_handle, g_vs_const[256][4], g_ps_const[256][4];
static uint32_t n_present, n_clear, n_draw, n_scene, n_tex, n_cube, n_vtex, n_vb, n_ib, n_surf, n_buf;
static uint32_t n_dp, n_dip, n_dup, n_diup, n_pri;

static int fmt_bpp(uint32_t fmt) {
    switch (fmt) {
    case 21: case 22: case 29: case 71: case 75: case 77: case 78: case 72: case 73: case 74:
        return 4;
    case 23: case 24: case 25: case 26: case 51: case 70: case 80:
        return 2;
    case 28: case 41: case 50:
        return 1;
    case 40: case 36: /* A8P8, A4L4? */
        return 2;
    default:
        return 4;
    }
}
static int fmt_is_dxt(uint32_t fmt) {
    return fmt == 0x31545844u || fmt == 0x32545844u || fmt == 0x33545844u ||
           fmt == 0x34545844u || fmt == 0x35545844u;
}
static uint32_t row_bytes(uint32_t w, uint32_t fmt) {
    if (fmt_is_dxt(fmt)) {
        uint32_t bs = (fmt == 0x31545844u) ? 8 : 16;
        return ((w + 3) / 4) * bs;
    }
    return w * (uint32_t)fmt_bpp(fmt);
}
static uint64_t tex_image_size(uint32_t w, uint32_t h, uint32_t fmt) {
    if (fmt_is_dxt(fmt)) {
        uint32_t bs = (fmt == 0x31545844u) ? 8 : 16;
        return (uint64_t)((w + 3) / 4) * ((h + 3) / 4) * bs;
    }
    return (uint64_t)row_bytes(w, fmt) * h;
}
static uint64_t tex_levels_size(uint32_t w, uint32_t h, uint32_t depth, uint32_t levels, uint32_t fmt, uint32_t faces) {
    uint64_t total = 0;
    for (uint32_t l = 0; l < levels; l++) {
        uint32_t lw = w >> l; if (!lw) lw = 1;
        uint32_t lh = h >> l; if (!lh) lh = 1;
        uint64_t s = tex_image_size(lw, lh, fmt) * (depth ? depth : 1) * faces;
        if (s < 16) s = 16;
        total += s;
    }
    if (total > (64ull << 20)) total = 64ull << 20;
    if (total < 16) total = 16;
    return total;
}
static uint32_t level_offset(const Obj *o, uint32_t level) {
    if (level == 0) return 0;
    uint64_t off = 0;
    uint32_t faces = (o->kind == K_D8CUBE) ? 6 : 1;
    for (uint32_t l = 0; l < level && l < o->levels; l++) {
        uint32_t lw = o->w >> l; if (!lw) lw = 1;
        uint32_t lh = o->h >> l; if (!lh) lh = 1;
        uint64_t s = tex_image_size(lw, lh, o->fmt) * (o->depth ? o->depth : 1) * faces;
        if (s < 16) s = 16;
        off += s;
    }
    return (uint32_t)(off < o->size ? off : 0);
}
static uint32_t calc_levels(uint32_t w, uint32_t h) {
    uint32_t m = w > h ? w : h, l = 1;
    while (m > 1) { m >>= 1; l++; }
    return l;
}
static uint32_t fmt_d3dtype(uint32_t kind) {
    switch (kind) {
    case K_D8SURF: return 1;
    case K_D8VOL: return 2;
    case K_D8TEX: return 3;
    case K_D8VTEX: return 4;
    case K_D8CUBE: return 5;
    case K_D8VB: return 6;
    case K_D8IB: return 7;
    default: return 3;
    }
}

static void fill_caps(uint32_t a) {
    if (!a) return;
    memset((void *)(uintptr_t)a, 0, 212); /* sizeof(D3DCAPS8) = 0xd4; writing 220 clobbers the next field in the guest */
#define CAP(off, val) do { uint32_t _v = (uint32_t)(val); memcpy((void *)(uintptr_t)(a + (off)), &_v, 4); } while (0)
    CAP(0, 1);                 /* DeviceType = D3DDEVTYPE_HAL */
    CAP(4, 0);                 /* AdapterOrdinal */
#if 0
    CAP(8, ...);
#endif
    CAP(8, 0x00020000);        /* Caps: READ_SCANLINE */
    CAP(12, 0x300F0000);       /* Caps2: CANMANAGERESOURCE|DYNAMICTEXTURES|CANRENDERWINDOWED|FULLSCREENGAMMA|CANCALIBRATEGAMMA */
    CAP(16, 0);
    CAP(20, 0x00000005);       /* PresentationIntervals: ONE|IMMEDIATE */
    CAP(24, 0x00000003);       /* CursorCaps: COLOR|LOWRES */
    CAP(28, 0x000900C0);       /* DevCaps: HWTRANSFORMANDLIGHT|HWRASTERIZATION|DRAWPRIMTLVERTEX|TLVERTEXSYSTEMMEMORY|EXECUTEVIDEOMEMORY */
    CAP(32, 0x00001FF2);       /* PrimitiveMiscCaps */
    CAP(36, 0x0073FF73);       /* RasterCaps: ZTEST|FOGVERTEX|FOGTABLE|MIPMAPLODBIAS|ZFOG|WFOG|DITHER|ANTIALIASEDGES|COLORPERSPECTIVE */
    CAP(40, 0x000000FF);       /* ZCmpCaps */
    CAP(44, 0x00001FFF);       /* SrcBlendCaps */
    CAP(48, 0x00001FFF);       /* DestBlendCaps */
    CAP(52, 0x000000FF);       /* AlphaCmpCaps */
    CAP(56, 0x000C4208);       /* ShadeCaps */
    CAP(60, 0x00016CC7);       /* TextureCaps: PERSPECTIVE|ALPHA|NONPOW2CONDITIONAL|PROJECTED|CUBEMAP|VOLUMEMAP|MIPMAP|MIPCUBEMAP|MIPVOLUMEMAP */
    CAP(64, 0x07077F00);       /* TextureFilterCaps */
    CAP(68, 0x07077F00);       /* CubeTextureFilterCaps */
    CAP(72, 0x07077F00);       /* VolumeTextureFilterCaps */
    CAP(76, 0x0000003F);       /* TextureAddressCaps */
    CAP(80, 0x0000000F);       /* VolumeTextureAddressCaps */
    CAP(84, 0x0000001F);       /* LineCaps */
    CAP(88, 2048);             /* MaxTextureWidth */
    CAP(92, 2048);             /* MaxTextureHeight */
    CAP(96, 256);              /* MaxVolumeExtent */
    CAP(100, 8192);            /* MaxTextureRepeat */
    CAP(104, 2048);            /* MaxTextureAspectRatio */
    CAP(108, 16);              /* MaxAnisotropy */
    { float f = 1.0e10f; memcpy((void *)(uintptr_t)(a + 112), &f, 4); }
    { float f = -32768.0f; memcpy((void *)(uintptr_t)(a + 116), &f, 4); }
    { float f = -32768.0f; memcpy((void *)(uintptr_t)(a + 120), &f, 4); }
    { float f =  32768.0f; memcpy((void *)(uintptr_t)(a + 124), &f, 4); }
    { float f =  32768.0f; memcpy((void *)(uintptr_t)(a + 128), &f, 4); }
    { float f =  0.0f;     memcpy((void *)(uintptr_t)(a + 132), &f, 4); }
    CAP(136, 0x000000FF);      /* StencilCaps */
    CAP(140, 0x00180008);      /* FVFCaps */
    CAP(144, 0x03FFFFFF);      /* TextureOpCaps */
    CAP(148, 8);               /* MaxTextureBlendStages */
    CAP(152, 8);               /* MaxSimultaneousTextures */
    CAP(156, 0x0000003F);      /* VertexProcessingCaps */
    CAP(160, 8);               /* MaxActiveLights */
    CAP(164, 6);               /* MaxUserClipPlanes */
    CAP(168, 4);               /* MaxVertexBlendMatrices */
    CAP(172, 255);             /* MaxVertexBlendMatrixIndex */
    { float f = 256.0f; memcpy((void *)(uintptr_t)(a + 176), &f, 4); }
    CAP(180, 0x000FFFFF);      /* MaxPrimitiveCount */
    CAP(184, 0x0000FFFF);      /* MaxVertexIndex */
    CAP(188, 16);              /* MaxStreams */
    CAP(192, 255);             /* MaxStreamStride */
    CAP(196, 0xFFFE0101);      /* VertexShaderVersion 1.1 */
    CAP(200, 96);              /* MaxVertexShaderConst */
    CAP(204, 0xFFFF0101);      /* PixelShaderVersion 1.1 */
    { float f = 1.0f; memcpy((void *)(uintptr_t)(a + 208), &f, 4); }
#undef CAP
}

static void init_defaults(uint32_t w, uint32_t h) {
    memset(g_render_states, 0, sizeof g_render_states);
    memset(g_tex_stage, 0, sizeof g_tex_stage);
    memset(g_textures, 0, sizeof g_textures);
    memset(g_lights, 0, sizeof g_lights);
    memset(g_light_enabled, 0, sizeof g_light_enabled);
    memset(g_clip_plane, 0, sizeof g_clip_plane);
    memset(g_stream_buf, 0, sizeof g_stream_buf);
    memset(g_stream_off, 0, sizeof g_stream_off);
    memset(g_stream_stride, 0, sizeof g_stream_stride);
    memset(g_vs_const, 0, sizeof g_vs_const);
    memset(g_ps_const, 0, sizeof g_ps_const);
    g_indices = 0; g_base_vertex = 0; g_vs_handle = 0; g_ps_handle = 0;
    for (int i = 0; i < 512; i++) {
        memset(g_transform[i], 0, 16 * 4);
        g_transform[i][0] = g_transform[i][5] = g_transform[i][10] = g_transform[i][15] = 0x3F800000u;
    }
    g_viewport[0] = 0; g_viewport[1] = 0; g_viewport[2] = w; g_viewport[3] = h;
    { float z = 0.0f, o = 1.0f; memcpy(&g_viewport[4], &z, 4); memcpy(&g_viewport[5], &o, 4); }
    memset(g_material, 0, sizeof g_material);
    g_material[0] = 0x3F800000u; g_material[1] = 0x3F800000u;
    g_material[2] = 0x3F800000u; g_material[3] = 0x3F800000u;
    g_material[16] = 0x3F800000u; /* Power */
    g_render_states[7] = 1;    /* ZENABLE */
    g_render_states[8] = 3;    /* FILLMODE = SOLID */
    g_render_states[9] = 2;    /* SHADEMODE = GOURAUD */
    g_render_states[14] = 1;   /* ZWRITEENABLE */
    g_render_states[19] = 2;   /* SRCBLEND = ONE */
    g_render_states[20] = 1;   /* DESTBLEND = ZERO */
    g_render_states[22] = 3;   /* CULLMODE = CCW */
    g_render_states[23] = 4;   /* ZFUNC = LESSEQUAL */
    g_render_states[25] = 8;   /* ALPHAFUNC = ALWAYS */
    g_render_states[37] = 0x3F800000u; /* FOGEND = 1.0 */
    g_render_states[38] = 0x3F800000u; /* FOGDENSITY = 1.0 */
    g_render_states[56] = 8;   /* STENCILFUNC = ALWAYS */
    g_render_states[58] = 0xFFFFFFFFu;
    g_render_states[59] = 0xFFFFFFFFu;
    g_render_states[60] = 0xFFFFFFFFu; /* TEXTUREFACTOR */
    g_render_states[136] = 1;  /* CLIPPING */
    g_render_states[137] = 1;  /* LIGHTING */
    g_render_states[141] = 1;  /* COLORVERTEX (D3D default) */
    g_render_states[142] = 1;  /* LOCALVIEWER */
    g_render_states[168] = 0x0F; /* COLORWRITEENABLE */
    g_render_states[171] = 1;  /* BLENDOP = ADD */
    /* D3D8 default texture stage state: stage0 modulate texture*diffuse; other stages disabled */
    g_tex_stage[0][1] = 4; g_tex_stage[0][2] = 2; g_tex_stage[0][3] = 0;
    g_tex_stage[0][4] = 4; g_tex_stage[0][5] = 2; g_tex_stage[0][6] = 0;
    g_tex_stage[0][13] = 1; g_tex_stage[0][14] = 1;
    g_tex_stage[0][17] = 1; g_tex_stage[0][18] = 1; g_tex_stage[0][19] = 0;
    for (int i = 1; i < 16; i++) {
        g_tex_stage[i][1] = 1; g_tex_stage[i][4] = 1;
        g_tex_stage[i][13] = 1; g_tex_stage[i][14] = 1;
        g_tex_stage[i][17] = 1; g_tex_stage[i][18] = 1;
    }
}

static uint32_t make_surface(uint32_t dev, uint32_t w, uint32_t h, uint32_t fmt, uint32_t usage, uint32_t pool,
                             uint32_t kind) {
    uint32_t o = mk_object(kind == K_D8VOL ? vt8_vol : vt8_surf,
                           kind == K_D8VOL ? 11 : 11, kind == K_D8VOL ? K_D8VOL : K_D8SURF);
    Obj *ho = obj_of(o);
    ho->device = dev; ho->w = w; ho->h = h; ho->fmt = fmt; ho->usage = usage; ho->pool = pool;
    ho->levels = 1;
    uint64_t sz = tex_image_size(w, h, fmt);
    if (sz < 16) sz = 16;
    if (sz > (64ull << 20)) sz = 64ull << 20;
    ho->data = w32_guest_alloc((uint32_t)sz);
    ho->size = (uint32_t)sz;
    memset((void *)(uintptr_t)ho->data, 0, (size_t)sz);
    n_surf++;
    return o;
}

static uint32_t make_texture(uint32_t dev, uint32_t kind, uint32_t w, uint32_t h, uint32_t depth,
                             uint32_t levels, uint32_t usage, uint32_t fmt, uint32_t pool) {
    const int *vt = kind == K_D8TEX ? vt8_tex : kind == K_D8CUBE ? vt8_cube : kind == K_D8VTEX ? vt8_vtex : vt8_vol;
    int ns = kind == K_D8VOL ? 11 : 19;
    uint32_t o = mk_object(vt, ns, kind);
    Obj *o2 = obj_of(o);
    o2->device = dev; o2->w = w; o2->h = h; o2->depth = depth;
    o2->extra = (kind == K_D8CUBE) ? 6 : 1;
    o2->levels = levels ? levels : calc_levels(w, h > depth ? h : depth);
    if (o2->levels < 1) o2->levels = 1;
    if (o2->levels > 16) o2->levels = 16;
    o2->usage = usage; o2->fmt = fmt; o2->pool = pool;
    uint64_t sz = tex_levels_size(w, h, depth, o2->levels, fmt, o2->extra);
    o2->data = w32_guest_alloc((uint32_t)sz);
    o2->size = (uint32_t)sz;
    memset((void *)(uintptr_t)o2->data, 0, (size_t)sz);
    if (kind == K_D8TEX) n_tex++; else if (kind == K_D8CUBE) n_cube++; else n_vtex++;
    if (w32_verbose > 1 || getenv("W32_TRACE"))
        w32_log("D3D8 CreateTexture kind=%u %ux%u d=%u lv=%u fmt=%#x usage=%#x pool=%u -> obj %#x data %#x (%u bytes)",
                kind, w, h, depth, o2->levels, fmt, usage, pool, o, o2->data, o2->size);
    return o;
}

static uint32_t make_buffer(uint32_t dev, uint32_t kind, uint32_t len, uint32_t usage, uint32_t fmt_or_fvf,
                            uint32_t pool) {
    if (len < 4) len = 4;
    if (len > (64u << 20)) len = 64u << 20;
    uint32_t o = mk_object(kind == K_D8VB ? vt8_vb : vt8_ib, 14, kind);
    Obj *h = obj_of(o);
    h->device = dev; h->size = len; h->usage = usage; h->pool = pool;
    if (kind == K_D8VB) { h->fvf = fmt_or_fvf; n_vb++; }
    else { h->fmt = fmt_or_fvf; n_ib++; }
    h->data = w32_guest_alloc(len);
    memset((void *)(uintptr_t)h->data, 0, len);
    return o;
}

static void lock_common(const Obj *o, uint32_t lw, uint32_t lh, uint32_t data, uint32_t rect, uint32_t out_rect,
                        int is_box) {
    uint32_t pitch = row_bytes(lw, o->fmt);
    uint32_t pbits = data;
    if (is_box) {
        if (out_rect) {
            uint32_t slice = pitch * ((o->h ? o->h : 1));
            set_u32(out_rect + 0, pitch);
            set_u32(out_rect + 4, slice);
            set_u32(out_rect + 8, pbits);
        }
        return;
    }
    if (rect) {
        uint32_t left = u32_at(rect + 0), top = u32_at(rect + 4);
        uint32_t xoff = fmt_is_dxt(o->fmt) ? (left / 4) * ((o->fmt == 0x31545844u) ? 8 : 16)
                                           : left * (uint32_t)fmt_bpp(o->fmt);
        pbits += top * pitch + xoff;
    }
    if (out_rect) {
        set_u32(out_rect + 0, pitch);
        set_u32(out_rect + 4, pbits);
    }
}

static void fill_surface_desc(const Obj *o, uint32_t out, uint32_t w, uint32_t h, uint32_t fmt, int is_volume) {
    if (!out) return;
    memset((void *)(uintptr_t)out, 0, is_volume ? 32 : 32);
    set_u32(out + 0, fmt ? fmt : o->fmt);
    set_u32(out + 4, fmt_d3dtype(o->kind));
    set_u32(out + 8, o->usage);
    set_u32(out + 12, o->pool);
    uint64_t sz = (o->size && out == 0) ? o->size : tex_image_size(w, h, fmt ? fmt : o->fmt);
    set_u32(out + 16, (uint32_t)sz);
    if (is_volume) {
        set_u32(out + 20, w);
        set_u32(out + 24, h);
        set_u32(out + 28, o->depth);
    } else {
        set_u32(out + 20, 0); /* MultiSampleType */
        set_u32(out + 24, w);
        set_u32(out + 28, h);
    }
}

static void d8_gles_present(void);
static void d8_gles_clear(uint32_t flags, uint32_t color, float z, uint32_t stencil);
static void d8_gles_set_target(uint32_t rt, uint32_t ds);
static void d8_gles_set_viewport(const uint32_t *vp);
static void d8_gles_draw(uint32_t type, uint32_t start, uint32_t count, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f);
static void d8_gles_draw_indexed(uint32_t type, uint32_t minv, uint32_t numv, uint32_t start, uint32_t count, uint32_t base_vertex);
static void d8_gles_draw_up(uint32_t type, uint32_t count, uint32_t data, uint32_t stride);
static void d8_gles_draw_indexed_up(uint32_t type, uint32_t minv, uint32_t numv, uint32_t count, uint32_t idxdata, uint32_t idxfmt, uint32_t vdata, uint32_t stride);

int32_t d8_call(int id, int32_t *a);

#include "d3d8_methods.inc"
#include "d3d8_gles.inc"

/* helper macro for method IDs */
#define IS(prefix) (id >= M_##prefix##_first && id <= M_##prefix##_last)

int32_t d8_call(int id, int32_t *a) {
    uint32_t self = (uint32_t)a[0];
    Obj *o = self ? obj_of(self) : 0;
    uint32_t kind = o ? o->kind : 0;

    /* shared IUnknown / resource base methods */
    if (id == M_d8_d3d_QueryInterface || id == M_d8_dev_QueryInterface || id == M_d8_tex_QueryInterface ||
        id == M_d8_cube_QueryInterface || id == M_d8_vtex_QueryInterface || id == M_d8_surf_QueryInterface ||
        id == M_d8_vb_QueryInterface || id == M_d8_ib_QueryInterface || id == M_d8_swap_QueryInterface ||
        id == M_d8_vol_QueryInterface || id == M_d8_base_QueryInterface) {
        set_u32((uint32_t)a[2], self);
        return 0;
    }
    if (id == M_d8_d3d_AddRef || id == M_d8_dev_AddRef || id == M_d8_tex_AddRef || id == M_d8_cube_AddRef ||
        id == M_d8_vtex_AddRef || id == M_d8_surf_AddRef || id == M_d8_vb_AddRef || id == M_d8_ib_AddRef ||
        id == M_d8_swap_AddRef || id == M_d8_vol_AddRef || id == M_d8_base_AddRef) {
        if (o) return (int32_t)(++o->refs);
        return 1;
    }
    if (id == M_d8_d3d_Release || id == M_d8_dev_Release || id == M_d8_tex_Release || id == M_d8_cube_Release ||
        id == M_d8_vtex_Release || id == M_d8_surf_Release || id == M_d8_vb_Release || id == M_d8_ib_Release ||
        id == M_d8_swap_Release || id == M_d8_vol_Release || id == M_d8_base_Release) {
        if (o && o->refs) o->refs--;
        return (int32_t)(o ? o->refs : 0);
    }
    if (id == M_d8_tex_GetDevice || id == M_d8_cube_GetDevice || id == M_d8_vtex_GetDevice ||
        id == M_d8_surf_GetDevice || id == M_d8_vb_GetDevice || id == M_d8_ib_GetDevice ||
        id == M_d8_vol_GetDevice || id == M_d8_base_GetDevice) {
        uint32_t d = (o && o->device) ? o->device : g_device;
        if (d && !u32_at(d)) d = g_device;
        set_u32((uint32_t)a[1], d);
        return 0;
    }
    if (id == M_d8_tex_SetPrivateData || id == M_d8_cube_SetPrivateData || id == M_d8_vtex_SetPrivateData ||
        id == M_d8_surf_SetPrivateData || id == M_d8_vb_SetPrivateData || id == M_d8_ib_SetPrivateData ||
        id == M_d8_vol_SetPrivateData || id == M_d8_base_SetPrivateData) return 0;
    if (id == M_d8_tex_GetPrivateData || id == M_d8_cube_GetPrivateData || id == M_d8_vtex_GetPrivateData ||
        id == M_d8_surf_GetPrivateData || id == M_d8_vb_GetPrivateData || id == M_d8_ib_GetPrivateData ||
        id == M_d8_vol_GetPrivateData || id == M_d8_base_GetPrivateData) {
        if (a[3]) set_u32((uint32_t)a[3], 0);
        return 0;
    }
    if (id == M_d8_tex_FreePrivateData || id == M_d8_cube_FreePrivateData || id == M_d8_vtex_FreePrivateData ||
        id == M_d8_surf_FreePrivateData || id == M_d8_vb_FreePrivateData || id == M_d8_ib_FreePrivateData ||
        id == M_d8_vol_FreePrivateData || id == M_d8_base_FreePrivateData) return 0;
    if (id == M_d8_tex_SetPriority || id == M_d8_cube_SetPriority || id == M_d8_vtex_SetPriority ||
        id == M_d8_vb_SetPriority || id == M_d8_ib_SetPriority || id == M_d8_base_SetPriority) return 0;
    if (id == M_d8_tex_GetPriority || id == M_d8_cube_GetPriority || id == M_d8_vtex_GetPriority ||
        id == M_d8_vb_GetPriority || id == M_d8_ib_GetPriority || id == M_d8_base_GetPriority) return 0;
    if (id == M_d8_tex_PreLoad || id == M_d8_cube_PreLoad || id == M_d8_vtex_PreLoad ||
        id == M_d8_vb_PreLoad || id == M_d8_ib_PreLoad || id == M_d8_base_PreLoad) return 0;
    if (id == M_d8_tex_GetType || id == M_d8_cube_GetType || id == M_d8_vtex_GetType ||
        id == M_d8_vb_GetType || id == M_d8_ib_GetType || id == M_d8_base_GetType) {
        return (int32_t)fmt_d3dtype(kind);
    }
    if (id == M_d8_tex_SetLOD || id == M_d8_cube_SetLOD || id == M_d8_vtex_SetLOD || id == M_d8_base_SetLOD) return 0;
    if (id == M_d8_tex_GetLOD || id == M_d8_cube_GetLOD || id == M_d8_vtex_GetLOD || id == M_d8_base_GetLOD) return 0;
    if (id == M_d8_tex_GetLevelCount || id == M_d8_cube_GetLevelCount || id == M_d8_vtex_GetLevelCount ||
        id == M_d8_base_GetLevelCount) return (int32_t)(o ? o->levels : 1);

    switch (id) {
    /* ---------------- IDirect3D8 ---------------- */
    case M_d8_d3d_RegisterSoftwareDevice: return 0;
    case M_d8_d3d_GetAdapterCount: return 1;
    case M_d8_d3d_GetAdapterIdentifier: {
        uint32_t out = (uint32_t)a[3];
        if (out) {
            memset((void *)(uintptr_t)out, 0, 1200);
            strcpy((char *)(uintptr_t)out, "hamsterball-d3d8-gles");
            strcpy((char *)(uintptr_t)(out + 512), "Hamsterball D3D8-on-GLES Emulated Adapter");
            set_u32(out + 1024 + 0, 0x00010000u); /* DriverVersion low */
            set_u32(out + 1024 + 4, 0);
            set_u32(out + 1032, 0x1002);
            set_u32(out + 1036, 0x5159);
            set_u32(out + 1040, 0);
            set_u32(out + 1044, 0);
            set_u32(out + 1064, 1); /* WHQLLevel */
        }
        return 0;
    }
    case M_d8_d3d_GetAdapterModeCount: return 5;
    case M_d8_d3d_EnumAdapterModes: {
        uint32_t mode = (uint32_t)a[2], out = (uint32_t)a[3];
        static const uint32_t modes[][2] = {{640,480},{800,600},{1024,768},{1280,1024},{1280,720}};
        if (!out) return -2005530512; /* D3DERR_INVALIDCALL */
        if (mode >= 5) return -2005530512;
        set_u32(out + 0, modes[mode][0]);
        set_u32(out + 4, modes[mode][1]);
        set_u32(out + 8, 60);
        set_u32(out + 12, 22);
        return 0;
    }
    case M_d8_d3d_GetAdapterDisplayMode: {
        uint32_t out = (uint32_t)a[2];
        if (out) {
            set_u32(out + 0, (uint32_t)g_cur_w);
            set_u32(out + 4, (uint32_t)g_cur_h);
            set_u32(out + 8, 60);
            set_u32(out + 12, 22);
        }
        return 0;
    }
    case M_d8_d3d_CheckDeviceType: return 0;
    case M_d8_d3d_CheckDeviceFormat: return 0;
    case M_d8_d3d_CheckDeviceMultiSampleType: return 0;
    case M_d8_d3d_CheckDepthStencilMatch: return 0;
    case M_d8_d3d_GetDeviceCaps: fill_caps((uint32_t)a[3]); return 0;
    case M_d8_d3d_GetAdapterMonitor: return 0x1000;
    case M_d8_d3d_CreateDevice: {
        uint32_t pp = (uint32_t)a[5], out = (uint32_t)a[6];
        uint32_t w = pp ? u32_at(pp + 0) : 1024;
        uint32_t h = pp ? u32_at(pp + 4) : 768;
        uint32_t fmt = pp ? u32_at(pp + 8) : 22;
        uint32_t count = pp ? u32_at(pp + 12) : 1;
        uint32_t windowed = pp ? u32_at(pp + 28) : 1;
        uint32_t auto_ds = pp ? u32_at(pp + 32) : 0;
        uint32_t ds_fmt = pp ? u32_at(pp + 36) : 75;
        if (!w) w = 1024;
        if (!h) h = 768;
        if (!fmt) fmt = 22;
        g_cur_w = (int)w; g_cur_h = (int)h; g_back_fmt = fmt;
        g_hwnd = (uint32_t)a[3];
        g_behavior_flags = (uint32_t)a[4];
        g_device = mk_object(vt8_dev, 97, K_D8DEV);
        Obj *dob = obj_of(g_device);
        dob->device = g_device; dob->w = w; dob->h = h; dob->fmt = fmt;
        init_defaults(w, h);
        g_backbuffer = make_surface(g_device, w, h, fmt, 0, 0, K_D8SURF);
        g_cur_rt = g_backbuffer;
        if (auto_ds || ds_fmt) g_cur_ds = make_surface(g_device, w, h, ds_fmt ? ds_fmt : 75, 0, 0, K_D8SURF);
        if (out) set_u32(out, g_device);
        w32_log("D3D8 CreateDevice: %ux%u fmt=%u count=%u windowed=%u autoDS=%u(%u) flags=%#x -> dev %#x out=%#x readback=%#x",
                w, h, fmt, count, windowed, auto_ds, ds_fmt, g_behavior_flags, g_device, out, out ? u32_at(out) : 0);
        return 0;
    }

    /* ---------------- IDirect3DDevice8 ---------------- */
    case M_d8_dev_TestCooperativeLevel: return 0;
    case M_d8_dev_GetAvailableTextureMem: return 0x10000000;
    case M_d8_dev_ResourceManagerDiscardBytes: return 0;
    case M_d8_dev_GetDirect3D: set_u32((uint32_t)a[1], g_d3d8); return 0;
    case M_d8_dev_GetDeviceCaps: fill_caps((uint32_t)a[1]); return 0;
    case M_d8_dev_GetDisplayMode: {
        uint32_t out = (uint32_t)a[1];
        if (out) {
            set_u32(out + 0, (uint32_t)g_cur_w);
            set_u32(out + 4, (uint32_t)g_cur_h);
            set_u32(out + 8, 60);
            set_u32(out + 12, 22);
        }
        return 0;
    }
    case M_d8_dev_GetCreationParameters: {
        uint32_t out = (uint32_t)a[1];
        if (out) {
            set_u32(out + 0, 0);
            set_u32(out + 4, 1);
            set_u32(out + 8, g_hwnd);
            set_u32(out + 12, g_behavior_flags);
        }
        return 0;
    }
    case M_d8_dev_SetCursorProperties: return 0;
    case M_d8_dev_SetCursorPosition: return 0;
    case M_d8_dev_ShowCursor: return 0;
    case M_d8_dev_CreateAdditionalSwapChain: {
        uint32_t pp = (uint32_t)a[1], out = (uint32_t)a[2];
        uint32_t w = pp ? u32_at(pp + 0) : (uint32_t)g_cur_w;
        uint32_t h = pp ? u32_at(pp + 4) : (uint32_t)g_cur_h;
        uint32_t fmt = pp ? u32_at(pp + 8) : g_back_fmt;
        if (!w) w = (uint32_t)g_cur_w;
        if (!h) h = (uint32_t)g_cur_h;
        if (!fmt) fmt = 22;
        uint32_t s = mk_object(vt8_swap, 5, K_D8SWAP);
        Obj *so = obj_of(s);
        so->device = g_device; so->w = w; so->h = h; so->fmt = fmt;
        so->data = make_surface(g_device, w, h, fmt, 0, 0, K_D8SURF);
        if (!g_swapchain) g_swapchain = s;
        if (out) set_u32(out, s);
        return 0;
    }
    case M_d8_dev_Reset: {
        uint32_t pp = (uint32_t)a[1];
        if (pp) {
            uint32_t w = u32_at(pp + 0), h = u32_at(pp + 4), fmt = u32_at(pp + 8);
            if (!w) w = 1024;
            if (!h) h = 768;
            if (!fmt) fmt = 22;
            if ((int)w != g_cur_w || (int)h != g_cur_h) {
                g_cur_w = (int)w; g_cur_h = (int)h; g_back_fmt = fmt;
                g_backbuffer = make_surface(g_device, w, h, fmt, 0, 0, K_D8SURF);
                g_cur_rt = g_backbuffer;
                g_cur_ds = make_surface(g_device, w, h, u32_at(pp + 36) ? u32_at(pp + 36) : 75, 0, 0, K_D8SURF);
            }
            g_viewport[2] = w; g_viewport[3] = h;
        }
        w32_log("D3D8 Reset -> %dx%d", g_cur_w, g_cur_h);
        return 0;
    }
    case M_d8_dev_Present: {
        n_present++;
        d8_gles_present();
        if (getenv("HB_DRAW_STATS") && (n_present <= 5 || n_present % 100 == 0))
            w32_log("D8STATS present=%u dp=%u dip=%u dup=%u diup=%u pri=%u", n_present, n_dp, n_dip, n_dup, n_diup, n_pri);
        if (getenv("W32_TRACE") && (n_present <= 5 || (n_present % 120) == 0))
            w32_log("D3D8 Present #%u (scene=%u draw=%u clear=%u tex=%u)", n_present, n_scene, n_draw, n_clear, n_tex);
        return 0;
    }
    case M_d8_dev_GetBackBuffer: {
        uint32_t out = (uint32_t)a[3];
        uint32_t bb = g_backbuffer;
        if (!bb) {
            bb = make_surface(g_device, (uint32_t)g_cur_w, (uint32_t)g_cur_h, g_back_fmt, 0, 0, K_D8SURF);
            g_backbuffer = bb;
        }
        if (out) set_u32(out, bb);
        return 0;
    }
    case M_d8_dev_GetRasterStatus: {
        uint32_t out = (uint32_t)a[1];
        if (out) { set_u32(out + 0, 1); set_u32(out + 4, 0); }
        return 0;
    }
    case M_d8_dev_SetGammaRamp: return 0;
    case M_d8_dev_GetGammaRamp: {
        uint32_t out = (uint32_t)a[1];
        if (out) {
            uint16_t *p = (uint16_t *)(uintptr_t)out;
            for (int i = 0; i < 256; i++) { p[i] = (uint16_t)(i * 257); p[256 + i] = (uint16_t)(i * 257); p[512 + i] = (uint16_t)(i * 257); }
        }
        return 0;
    }
    case M_d8_dev_CreateTexture: {
        uint32_t out = (uint32_t)a[7];
        uint32_t t = make_texture(g_device, K_D8TEX, (uint32_t)a[1], (uint32_t)a[2], 1, (uint32_t)a[3],
                                  (uint32_t)a[4], (uint32_t)a[5], (uint32_t)a[6]);
        if (out) set_u32(out, t);
        return 0;
    }
    case M_d8_dev_CreateVolumeTexture: {
        uint32_t out = (uint32_t)a[8];
        uint32_t t = make_texture(g_device, K_D8VTEX, (uint32_t)a[1], (uint32_t)a[2], (uint32_t)a[3],
                                  (uint32_t)a[4], (uint32_t)a[5], (uint32_t)a[6], (uint32_t)a[7]);
        if (out) set_u32(out, t);
        return 0;
    }
    case M_d8_dev_CreateCubeTexture: {
        uint32_t out = (uint32_t)a[6];
        uint32_t t = make_texture(g_device, K_D8CUBE, (uint32_t)a[1], (uint32_t)a[1], 1, (uint32_t)a[2],
                                  (uint32_t)a[3], (uint32_t)a[4], (uint32_t)a[5]);
        if (out) set_u32(out, t);
        return 0;
    }
    case M_d8_dev_CreateVertexBuffer: {
        uint32_t out = (uint32_t)a[5];
        uint32_t b = make_buffer(g_device, K_D8VB, (uint32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], (uint32_t)a[4]);
        if (out) set_u32(out, b);
        return 0;
    }
    case M_d8_dev_CreateIndexBuffer: {
        uint32_t out = (uint32_t)a[5];
        uint32_t b = make_buffer(g_device, K_D8IB, (uint32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], (uint32_t)a[4]);
        if (out) set_u32(out, b);
        return 0;
    }
    case M_d8_dev_CreateRenderTarget: {
        uint32_t out = (uint32_t)a[6];
        uint32_t s = make_surface(g_device, (uint32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], 0, 0, K_D8SURF);
        if (out) set_u32(out, s);
        return 0;
    }
    case M_d8_dev_CreateDepthStencilSurface: {
        uint32_t out = (uint32_t)a[5];
        uint32_t s = make_surface(g_device, (uint32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], 0, 0, K_D8SURF);
        if (out) set_u32(out, s);
        return 0;
    }
    case M_d8_dev_CreateImageSurface: {
        uint32_t out = (uint32_t)a[4];
        uint32_t s = make_surface(g_device, (uint32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], 0, 0, K_D8SURF);
        if (out) set_u32(out, s);
        return 0;
    }
    case M_d8_dev_CopyRects: {
        uint32_t src = (uint32_t)a[1], rects = (uint32_t)a[2], nrects = (uint32_t)a[3];
        uint32_t dst = (uint32_t)a[4], pts = (uint32_t)a[5];
        Obj *so = src ? obj_of(src) : 0, *do_ = dst ? obj_of(dst) : 0;
        if (!so || !do_ || !so->data || !do_->data) return 0;
        uint32_t sbpp = (uint32_t)fmt_bpp(so->fmt), dbpp = (uint32_t)fmt_bpp(do_->fmt);
        if (sbpp == dbpp && so->fmt == do_->fmt) {
            uint32_t srow = row_bytes(so->w, so->fmt), drow = row_bytes(do_->w, do_->fmt);
            if (!nrects || !rects) {
                uint32_t n = so->h < do_->h ? so->h : do_->h;
                if (srow < drow) n = n;
                for (uint32_t y = 0; y < n; y++)
                    memcpy((void *)(uintptr_t)(do_->data + y * drow), (const void *)(uintptr_t)(so->data + y * srow), srow < drow ? srow : drow);
            } else {
                for (uint32_t i = 0; i < nrects; i++) {
                    int32_t l = *(int32_t *)(uintptr_t)(rects + i * 16), t = *(int32_t *)(uintptr_t)(rects + i * 16 + 4);
                    int32_t r = *(int32_t *)(uintptr_t)(rects + i * 16 + 8), b = *(int32_t *)(uintptr_t)(rects + i * 16 + 12);
                    int32_t dx = pts ? *(int32_t *)(uintptr_t)(pts + i * 8) : l;
                    int32_t dy = pts ? *(int32_t *)(uintptr_t)(pts + i * 8 + 4) : t;
                    for (int32_t y = t; y < b; y++)
                        if (y >= 0 && (uint32_t)y < so->h && (uint32_t)(y - t + dy) < do_->h)
                            memcpy((void *)(uintptr_t)(do_->data + (uint32_t)(y - t + dy) * drow + (uint32_t)dx * dbpp),
                                   (const void *)(uintptr_t)(so->data + (uint32_t)y * srow + (uint32_t)l * sbpp),
                                   (size_t)(r - l) * dbpp);
                }
            }
            if (do_->owner_tex) obj_of(do_->owner_tex)->gl_dirty = 1; else do_->gl_dirty = 1;
        } else {
            w32_log("D3D8 CopyRects fmt mismatch %#x(%ux%u) <- %#x(%ux%u)", do_->fmt, do_->w, do_->h, so->fmt, so->w, so->h);
        }
        return 0;
    }
    case M_d8_dev_UpdateTexture: {
        uint32_t src = (uint32_t)a[1], dst = (uint32_t)a[2];
        Obj *so = src ? obj_of(src) : 0, *do_ = dst ? obj_of(dst) : 0;
        if (so && do_ && so->data && do_->data) {
            uint32_t n = so->size < do_->size ? so->size : do_->size;
            memcpy((void *)(uintptr_t)do_->data, (const void *)(uintptr_t)so->data, n);
            do_->gl_dirty = 1;
        }
        return 0;
    }
    case M_d8_dev_GetFrontBuffer: return 0;
    case M_d8_dev_SetRenderTarget: {
        g_cur_rt = (uint32_t)a[1];
        uint32_t zs = (uint32_t)a[2];
        if (zs) g_cur_ds = zs;
        /* also track size from surface for viewport-based rendering */
        if (g_cur_rt) {
            Obj *so = obj_of(g_cur_rt);
            if (so && so->w) { d8_gles_set_target(g_cur_rt, g_cur_ds); }
        }
        return 0;
    }
    case M_d8_dev_GetRenderTarget: set_u32((uint32_t)a[1], g_cur_rt ? g_cur_rt : g_backbuffer); return 0;
    case M_d8_dev_GetDepthStencilSurface: set_u32((uint32_t)a[1], g_cur_ds); return 0;
    case M_d8_dev_BeginScene: n_scene++; return 0;
    case M_d8_dev_EndScene: return 0;
    case M_d8_dev_Clear: {
        n_clear++;
        uint32_t flags = (uint32_t)a[3], color = (uint32_t)a[4];
        float z = 0.0f; memcpy(&z, &a[5], 4);
        d8_gles_clear(flags, color, z, (uint32_t)a[6]);
        return 0;
    }
    case M_d8_dev_SetTransform: {
        uint32_t state = (uint32_t)a[1];
        if (state < 512 && a[2]) memcpy(g_transform[state], (const void *)(uintptr_t)a[2], 64);
        return 0;
    }
    case M_d8_dev_GetTransform: {
        uint32_t state = (uint32_t)a[1];
        if (state < 512 && a[2]) memcpy((void *)(uintptr_t)a[2], g_transform[state], 64);
        else if (a[2]) memset((void *)(uintptr_t)a[2], 0, 64);
        return 0;
    }
    case M_d8_dev_MultiplyTransform: {
        uint32_t state = (uint32_t)a[1];
        if (state < 512 && a[2]) {
            const float *m = (const float *)(uintptr_t)a[2];
            float *d = (float *)(uintptr_t)g_transform[state];
            float out[16];
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 4; c++) {
                    float sum = 0;
                    for (int k = 0; k < 4; k++) sum += d[r * 4 + k] * m[k * 4 + c];
                    out[r * 4 + c] = sum;
                }
            memcpy(d, out, 64);
        }
        return 0;
    }
    case M_d8_dev_SetViewport: {
        if (a[1]) {
            memcpy(g_viewport, (const void *)(uintptr_t)a[1], 24);
            d8_gles_set_viewport(g_viewport);
        }
        return 0;
    }
    case M_d8_dev_GetViewport: if (a[1]) memcpy((void *)(uintptr_t)a[1], g_viewport, 24); return 0;
    case M_d8_dev_SetMaterial: {
        if (a[1]) memcpy(g_material, (const void *)(uintptr_t)a[1], 68);
        if (getenv("D8_TRACE")) {
            const float *mf = (const float *)(uintptr_t)g_material;
            w32_log("D8 MAT diff=%g,%g,%g,%g amb=%g,%g,%g,%g spec=%g,%g,%g,%g emis=%g,%g,%g,%g pow=%g",
                    mf[0],mf[1],mf[2],mf[3], mf[4],mf[5],mf[6],mf[7], mf[8],mf[9],mf[10],mf[11],
                    mf[12],mf[13],mf[14],mf[15], mf[16]);
        }
        return 0;
    }
    case M_d8_dev_GetMaterial: if (a[1]) memcpy((void *)(uintptr_t)a[1], g_material, 68); return 0;
    case M_d8_dev_SetLight: {
        uint32_t idx = (uint32_t)a[1];
        if (idx < 256 && a[2]) memcpy(g_lights[idx], (const void *)(uintptr_t)a[2], 104);
        if (getenv("HB_LIGHTS") && idx < 256 && a[2]) {
            const float *l = (const float *)(uintptr_t)g_lights[idx];
            w32_log("D8 SETLIGHT present=%u idx=%u type=%u diff=%g,%g,%g amb=%g,%g,%g pos=%g,%g,%g dir=%g,%g,%g range=%g", n_present, idx, g_lights[idx][0], l[1],l[2],l[3],l[4],l[5],l[6],l[13],l[14],l[15],l[16],l[17],l[18],l[19]);
        }
        return 0;
    }
    case M_d8_dev_GetLight: {
        uint32_t idx = (uint32_t)a[1];
        if (idx < 256 && a[2]) memcpy((void *)(uintptr_t)a[2], g_lights[idx], 104);
        return 0;
    }
    case M_d8_dev_LightEnable: {
        uint32_t idx = (uint32_t)a[1];
        if (idx < 256) g_light_enabled[idx] = (uint8_t)(a[2] != 0);
        if (getenv("HB_LIGHTS")) w32_log("D8 LIGHTENABLE present=%u idx=%u en=%u", n_present, idx, (uint32_t)a[2]);
        return 0;
    }
    case M_d8_dev_GetLightEnable: {
        uint32_t idx = (uint32_t)a[1];
        if (idx < 256 && a[2]) set_u32((uint32_t)a[2], g_light_enabled[idx] ? 1 : 0);
        return 0;
    }
    case M_d8_dev_SetClipPlane: {
        uint32_t idx = (uint32_t)a[1];
        if (idx < 8 && a[2]) memcpy(g_clip_plane[idx], (const void *)(uintptr_t)a[2], 16);
        return 0;
    }
    case M_d8_dev_GetClipPlane: {
        uint32_t idx = (uint32_t)a[1];
        if (idx < 8 && a[2]) memcpy((void *)(uintptr_t)a[2], g_clip_plane[idx], 16);
        return 0;
    }
    case M_d8_dev_SetRenderState: {
        uint32_t state = (uint32_t)a[1], val = (uint32_t)a[2];
        if (state < 256) g_render_states[state] = val;
        return 0;
    }
    case M_d8_dev_GetRenderState: {
        uint32_t state = (uint32_t)a[1];
        if (a[2]) set_u32((uint32_t)a[2], state < 256 ? g_render_states[state] : 0);
        return 0;
    }
    case M_d8_dev_BeginStateBlock:
        if (getenv("HB_STATEBLOCK")) w32_log("D8SB BeginStateBlock present=%u", n_present);
        return 0;
    case M_d8_dev_EndStateBlock:
        if (getenv("HB_STATEBLOCK")) w32_log("D8SB EndStateBlock present=%u out=%#x", n_present, (uint32_t)a[1]);
        set_u32((uint32_t)a[1], 1); return 0;
    case M_d8_dev_ApplyStateBlock:
        if (getenv("HB_STATEBLOCK")) w32_log("D8SB ApplyStateBlock present=%u h=%#x", n_present, (uint32_t)a[1]);
        return 0;
    case M_d8_dev_CaptureStateBlock:
        if (getenv("HB_STATEBLOCK")) w32_log("D8SB CaptureStateBlock present=%u h=%#x", n_present, (uint32_t)a[1]);
        return 0;
    case M_d8_dev_DeleteStateBlock: return 0;
    case M_d8_dev_CreateStateBlock:
        if (getenv("HB_STATEBLOCK")) w32_log("D8SB CreateStateBlock present=%u type=%u out=%#x", n_present, (uint32_t)a[1], (uint32_t)a[2]);
        set_u32((uint32_t)a[2], 1); return 0;
    case M_d8_dev_SetClipStatus: return 0;
    case M_d8_dev_GetClipStatus: if (a[1]) { set_u32((uint32_t)a[1], 0); set_u32((uint32_t)a[1] + 4, 0); } return 0;
    case M_d8_dev_GetTexture: {
        uint32_t stage = (uint32_t)a[1];
        if (a[2]) set_u32((uint32_t)a[2], stage < 16 ? g_textures[stage] : 0);
        return 0;
    }
    case M_d8_dev_SetTexture: {
        uint32_t stage = (uint32_t)a[1];
        if (stage < 16) g_textures[stage] = (uint32_t)a[2];
        if (getenv("HB_SETTEX") && (int)n_present >= atoi(getenv("HB_SETTEX"))) {
            static uint32_t seen[256]; static int nseen; static uint32_t nnull, nset;
            if (!a[2]) nnull++;
            else {
                nset++;
                int f = 0; for (int i = 0; i < nseen; i++) if (seen[i] == (uint32_t)a[2]) f = 1;
                if (!f && nseen < 256) {
                    seen[nseen++] = (uint32_t)a[2];
                    Obj *to = obj_of((uint32_t)a[2]);
                    w32_log("D8SETTEX present=%u NEW stage=%u tex=%#x %s %ux%u fmt=%#x data=%#x", n_present, stage, (uint32_t)a[2],
                            to ? (to->magic == 0x38443344u ? "OK" : "BADMAGIC") : "null",
                            to ? to->w : 0, to ? to->h : 0, to ? to->fmt : 0, to ? to->data : 0);
                }
            }
            if ((int)n_present == atoi(getenv("HB_SETTEX")) + 2 && stage == 0 && (nset + nnull) > 100) {
                w32_log("D8SETTEX STATS null=%u set=%u distinct=%d", nnull, nset, nseen);
            }
        }
        return 0;
    }
    case M_d8_dev_GetTextureStageState: {
        uint32_t stage = (uint32_t)a[1], type = (uint32_t)a[2];
        if (a[3]) set_u32((uint32_t)a[3], (stage < 16 && type < 32) ? g_tex_stage[stage][type] : 0);
        return 0;
    }
    case M_d8_dev_SetTextureStageState: {
        uint32_t stage = (uint32_t)a[1], type = (uint32_t)a[2];
        if (stage < 16 && type < 32) g_tex_stage[stage][type] = (uint32_t)a[3];
        return 0;
    }
    case M_d8_dev_ValidateDevice: set_u32((uint32_t)a[1], 1); return 0;
    case M_d8_dev_GetInfo: return 0;
    case M_d8_dev_SetPaletteEntries: return 0;
    case M_d8_dev_GetPaletteEntries: return 0;
    case M_d8_dev_SetCurrentTexturePalette: return 0;
    case M_d8_dev_GetCurrentTexturePalette: set_u32((uint32_t)a[1], 0); return 0;
    case M_d8_dev_DrawPrimitive:
        n_draw++; n_dp++;
        d8_gles_draw((uint32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], 0, 0, 0, 0, 0, 0);
        return 0;
    case M_d8_dev_DrawIndexedPrimitive:
        n_draw++; n_dip++;
        d8_gles_draw_indexed((uint32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], (uint32_t)a[4], (uint32_t)a[5], g_base_vertex);
        return 0;
    case M_d8_dev_DrawPrimitiveUP: {
        n_draw++; n_dup++;
        const char *hbdt = getenv("HB_DRAW_TRACE");
        int do_trace = 0;
        if (hbdt && *hbdt) {
            int pv = atoi(hbdt);
            if (pv == 0 || (int)n_present == pv) do_trace = 1;
        } else if (getenv("D8_TRACE") && (n_present <= 2 || n_present == 300 || n_present == 301)) do_trace = 1;
        if (do_trace) {
            uint32_t type = (uint32_t)a[1], cnt = (uint32_t)a[2], data = (uint32_t)a[3], stride = (uint32_t)a[4];
            const float *vf = (const float *)(uintptr_t)data;
            uint32_t tcol = g_render_states[60];
            w32_log("D8 DRAW present=%u #%u type=%u cnt=%u stride=%u fvf=%#x data=%#x tex=%#x rs27=%u rs7=%u rs14=%u rs22=%u rs19=%u rs20=%u rs137=%u rs141=%u rs145=%u rs146=%u rs168=%#x tss1=%u tss2=%u tss3=%u tss4=%u tss5=%u tss6=%u tss13=%u tss17=%u tss18=%u tss19=%u tf=%08x mat=%g,%g,%g,%g,%g",
                    n_present, n_draw, type, cnt, stride, g_vs_handle, data, g_textures[0],
                    g_render_states[27], g_render_states[7], g_render_states[14], g_render_states[22],
                    g_render_states[19], g_render_states[20], g_render_states[137], g_render_states[141],
                    g_render_states[145], g_render_states[146], g_render_states[168],
                    g_tex_stage[0][1], g_tex_stage[0][2], g_tex_stage[0][3], g_tex_stage[0][4], g_tex_stage[0][5], g_tex_stage[0][6],
                    g_tex_stage[0][13], g_tex_stage[0][17], g_tex_stage[0][18], g_tex_stage[0][19], tcol,
                    ((const float*)(uintptr_t)g_material)[0], ((const float*)(uintptr_t)g_material)[1],
                    ((const float*)(uintptr_t)g_material)[2], ((const float*)(uintptr_t)g_material)[3],
                    ((const float*)(uintptr_t)g_material)[16]);
            for (uint32_t i = 0; i < 4 && (i + 1) * stride <= stride * ((cnt * 3) / 2 + 4); i++) {
                const uint8_t *vp = (const uint8_t *)(uintptr_t)(data + i * stride);
                float f[8] = {0}; memcpy(f, vp, stride < 32 ? stride : 32);
                if (g_vs_handle == 0x144) w32_log("  v%u: xyzr=(%g,%g,%g,%g) col=%08x uv=(%g,%g)", i,f[0],f[1],f[2],f[3],*(uint32_t*)(vp+16),f[5],f[6]);
                else if (g_vs_handle == 0x112) w32_log("  v%u: xyz=(%g,%g,%g) n=(%g,%g,%g) uv=(%g,%g)", i,f[0],f[1],f[2],f[3],f[4],f[5],f[6],f[7]);
                else w32_log("  v%u: f0..3=(%g,%g,%g,%g) f4..7=(%g,%g,%g,%g)", i,f[0],f[1],f[2],f[3],f[4],f[5],f[6],f[7]);
            }
            {
                Obj *to = g_textures[0] ? obj_of(g_textures[0]) : 0;
                if (to) w32_log("  tex0: kind=%u %ux%u fmt=%#x data=%#x dirty=%u gl=%u", to->kind, to->w, to->h, to->fmt, to->data, to->gl_dirty, to->gl_name);
            }
        }
        d8_gles_draw_up((uint32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], (uint32_t)a[4]);
        return 0;
    }
    case M_d8_dev_DrawIndexedPrimitiveUP:
        n_draw++; n_diup++;
        d8_gles_draw_indexed_up((uint32_t)a[1], (uint32_t)a[2], (uint32_t)a[3], (uint32_t)a[4],
                                (uint32_t)a[5], (uint32_t)a[6], (uint32_t)a[7], (uint32_t)a[8]);
        return 0;
    case M_d8_dev_ProcessVertices: return 0;
    case M_d8_dev_CreateVertexShader: {
        uint32_t out = (uint32_t)a[3];
        uint32_t h = 0x80000000u + ((uint32_t)a[1] & 0xFFFFu);
        if (out) set_u32(out, h);
        return 0;
    }
    case M_d8_dev_SetVertexShader: g_vs_handle = (uint32_t)a[1]; return 0;
    case M_d8_dev_GetVertexShader: set_u32((uint32_t)a[1], g_vs_handle); return 0;
    case M_d8_dev_DeleteVertexShader: return 0;
    case M_d8_dev_SetVertexShaderConstant: {
        uint32_t reg = (uint32_t)a[1], count = (uint32_t)a[3];
        if (a[2] && reg < 256) {
            if (count > 256 - reg) count = 256 - reg;
            memcpy(g_vs_const[reg], (const void *)(uintptr_t)a[2], count * 16);
        }
        return 0;
    }
    case M_d8_dev_GetVertexShaderConstant: {
        uint32_t reg = (uint32_t)a[1], count = (uint32_t)a[3];
        if (a[2] && reg < 256) {
            if (count > 256 - reg) count = 256 - reg;
            memcpy((void *)(uintptr_t)a[2], g_vs_const[reg], count * 16);
        }
        return 0;
    }
    case M_d8_dev_GetVertexShaderDeclaration:
    case M_d8_dev_GetVertexShaderFunction:
    case M_d8_dev_GetPixelShaderFunction: {
        if (a[3]) set_u32((uint32_t)a[3], 0);
        return 0;
    }
    case M_d8_dev_SetStreamSource: {
        uint32_t st = (uint32_t)a[1];
        if (st < 16) { g_stream_buf[st] = (uint32_t)a[2]; g_stream_stride[st] = (uint32_t)a[3]; }
        return 0;
    }
    case M_d8_dev_GetStreamSource: {
        uint32_t st = (uint32_t)a[1];
        if (st < 16) {
            if (a[2]) set_u32((uint32_t)a[2], g_stream_buf[st]);
            if (a[3]) set_u32((uint32_t)a[3], g_stream_stride[st]);
        }
        return 0;
    }
    case M_d8_dev_SetIndices: g_indices = (uint32_t)a[1]; g_base_vertex = (uint32_t)a[2]; return 0;
    case M_d8_dev_GetIndices: {
        if (a[1]) set_u32((uint32_t)a[1], g_indices);
        if (a[2]) set_u32((uint32_t)a[2], g_base_vertex);
        return 0;
    }
    case M_d8_dev_CreatePixelShader: {
        uint32_t out = (uint32_t)a[2];
        uint32_t h = 0x90000000u + ((uint32_t)a[1] & 0xFFFFu);
        if (out) set_u32(out, h);
        return 0;
    }
    case M_d8_dev_SetPixelShader: g_ps_handle = (uint32_t)a[1]; return 0;
    case M_d8_dev_GetPixelShader: set_u32((uint32_t)a[1], g_ps_handle); return 0;
    case M_d8_dev_DeletePixelShader: return 0;
    case M_d8_dev_SetPixelShaderConstant: {
        uint32_t reg = (uint32_t)a[1], count = (uint32_t)a[3];
        if (a[2] && reg < 256) {
            if (count > 256 - reg) count = 256 - reg;
            memcpy(g_ps_const[reg], (const void *)(uintptr_t)a[2], count * 16);
        }
        return 0;
    }
    case M_d8_dev_GetPixelShaderConstant: {
        uint32_t reg = (uint32_t)a[1], count = (uint32_t)a[3];
        if (a[2] && reg < 256) {
            if (count > 256 - reg) count = 256 - reg;
            memcpy((void *)(uintptr_t)a[2], g_ps_const[reg], count * 16);
        }
        return 0;
    }
    case M_d8_dev_DrawRectPatch:
    case M_d8_dev_DrawTriPatch:
    case M_d8_dev_DeletePatch: return 0;

    /* ---------------- resources ---------------- */
    case M_d8_tex_GetLevelDesc:
    case M_d8_cube_GetLevelDesc:
    case M_d8_vtex_GetLevelDesc: {
        uint32_t level = (uint32_t)a[1], out = (uint32_t)a[2];
        uint32_t lw = o->w, lh = o->h;
        if (o->kind != K_D8VTEX) { lw >>= level; lh >>= level; }
        if (!lw) lw = 1;
        if (!lh) lh = 1;
        fill_surface_desc(o, out, lw, lh, o->fmt, o->kind == K_D8VTEX);
        return 0;
    }
    case M_d8_tex_GetSurfaceLevel: {
        uint32_t level = (uint32_t)a[1], out = (uint32_t)a[2];
        uint32_t lw = o->w >> level, lh = o->h >> level;
        if (!lw) lw = 1;
        if (!lh) lh = 1;
        uint32_t s = mk_object(vt8_surf, 11, K_D8SURF);
        Obj *so = obj_of(s);
        so->device = g_device; so->w = lw; so->h = lh; so->fmt = o->fmt; so->usage = o->usage; so->pool = o->pool;
        so->levels = 1; so->data = o->data + level_offset(o, level);
        so->size = (uint32_t)tex_image_size(lw, lh, o->fmt);
        so->container = 0; so->owner_tex = self; so->owner_level = level;
        if (out) set_u32(out, s);
        return 0;
    }
    case M_d8_cube_GetCubeMapSurface: {
        uint32_t face = (uint32_t)a[1], level = (uint32_t)a[2], out = (uint32_t)a[3];
        uint32_t lw = o->w >> level; if (!lw) lw = 1;
        uint32_t s = mk_object(vt8_surf, 11, K_D8SURF);
        Obj *so = obj_of(s);
        so->device = g_device; so->w = lw; so->h = lw; so->fmt = o->fmt; so->usage = o->usage;
        so->pool = o->pool; so->data = o->data + level_offset(o, level);
        so->owner_tex = self; so->owner_face = face; so->owner_level = level;
        if (out) set_u32(out, s);
        return 0;
    }
    case M_d8_vtex_GetVolumeLevel: {
        uint32_t level = (uint32_t)a[1], out = (uint32_t)a[2];
        uint32_t lw = o->w >> level; if (!lw) lw = 1;
        uint32_t lh = o->h >> level; if (!lh) lh = 1;
        uint32_t ld = o->depth >> level; if (!ld) ld = 1;
        uint32_t v = mk_object(vt8_vol, 11, K_D8VOL);
        Obj *vo = obj_of(v);
        vo->device = g_device; vo->w = lw; vo->h = lh; vo->depth = ld; vo->fmt = o->fmt;
        vo->usage = o->usage; vo->pool = o->pool; vo->data = o->data + level_offset(o, level);
        vo->size = (uint32_t)tex_image_size(lw, lh, o->fmt) * ld;
        vo->container = 0; vo->owner_tex = self; vo->owner_level = level;
        if (out) set_u32(out, v);
        return 0;
    }
    case M_d8_tex_LockRect: {
        uint32_t level = (uint32_t)a[1];
        lock_common(o, o->w >> level ? o->w >> level : 1, o->h >> level ? o->h >> level : 1,
                    o->data + level_offset(o, level), (uint32_t)a[3], (uint32_t)a[2], 0);
        return 0;
    }
    case M_d8_tex_UnlockRect: o->gl_dirty = 1; return 0;
    case M_d8_tex_AddDirtyRect: o->gl_dirty = 1; return 0;
    case M_d8_cube_LockRect: {
        uint32_t face = (uint32_t)a[1], level = (uint32_t)a[2];
        if (face > 5) face = 0;
        uint64_t fsz = tex_image_size(o->w >> level ? o->w >> level : 1, o->h >> level ? o->h >> level : 1, o->fmt);
        uint32_t base = o->data + level_offset(o, level) + (uint32_t)(face * fsz);
        lock_common(o, o->w >> level ? o->w >> level : 1, o->h >> level ? o->h >> level : 1,
                    base, (uint32_t)a[4], (uint32_t)a[3], 0);
        return 0;
    }
    case M_d8_cube_UnlockRect: o->gl_dirty = 1; return 0;
    case M_d8_cube_AddDirtyRect: o->gl_dirty = 1; return 0;
    case M_d8_vtex_LockBox: {
        uint32_t level = (uint32_t)a[1];
        lock_common(o, o->w >> level ? o->w >> level : 1, o->h >> level ? o->h >> level : 1,
                    o->data + level_offset(o, level), (uint32_t)a[3], (uint32_t)a[2], 1);
        return 0;
    }
    case M_d8_vtex_UnlockBox: o->gl_dirty = 1; return 0;
    case M_d8_vtex_AddDirtyBox: o->gl_dirty = 1; return 0;
    case M_d8_surf_LockRect:
        lock_common(o, o->w, o->h, o->data, (uint32_t)a[2], (uint32_t)a[1], 0);
        return 0;
    case M_d8_surf_UnlockRect: if (o->owner_tex) obj_of(o->owner_tex)->gl_dirty = 1; return 0;
    case M_d8_surf_GetDesc:
        fill_surface_desc(o, (uint32_t)a[1], o->w, o->h, o->fmt, 0);
        return 0;
    case M_d8_surf_GetContainer: {
        uint32_t out = (uint32_t)a[2];
        uint32_t c = o->owner_tex ? o->owner_tex : (o->container ? o->container : g_device);
        if (out) set_u32(out, c);
        return 0;
    }
    case M_d8_vol_GetContainer: {
        uint32_t out = (uint32_t)a[2];
        uint32_t c = o->owner_tex ? o->owner_tex : (o->container ? o->container : g_device);
        if (out) set_u32(out, c);
        return 0;
    }
    case M_d8_vol_GetDesc:
        fill_surface_desc(o, (uint32_t)a[1], o->w, o->h, o->fmt, 1);
        return 0;
    case M_d8_vol_LockBox:
        lock_common(o, o->w, o->h, o->data, (uint32_t)a[2], (uint32_t)a[1], 1);
        return 0;
    case M_d8_vol_UnlockBox: return 0;
    case M_d8_vb_Lock:
    case M_d8_ib_Lock: {
        uint32_t off = (uint32_t)a[1], size = (uint32_t)a[2], out = (uint32_t)a[3];
        if (off > o->size) off = o->size;
        uint32_t avail = o->size - off;
        if (!size || size > avail) size = avail;
        if (out) set_u32(out, o->data + off);
        return 0;
    }
    case M_d8_vb_Unlock:
    case M_d8_ib_Unlock: return 0;
    case M_d8_vb_GetDesc: {
        uint32_t out = (uint32_t)a[1];
        if (out) {
            set_u32(out + 0, 0);
            set_u32(out + 4, 6);
            set_u32(out + 8, o->usage);
            set_u32(out + 12, o->pool);
            set_u32(out + 16, o->size);
            set_u32(out + 20, o->fvf);
        }
        return 0;
    }
    case M_d8_ib_GetDesc: {
        uint32_t out = (uint32_t)a[1];
        if (out) {
            set_u32(out + 0, o->fmt);
            set_u32(out + 4, 7);
            set_u32(out + 8, o->usage);
            set_u32(out + 12, o->pool);
            set_u32(out + 16, o->size);
        }
        return 0;
    }
    case M_d8_swap_Present:
        n_present++;
        d8_gles_present();
        return 0;
    case M_d8_swap_GetBackBuffer: {
        uint32_t out = (uint32_t)a[3];
        uint32_t bb = g_backbuffer;
        if (o && o->data) bb = o->data;
        if (out) set_u32(out, bb);
        return 0;
    }
    default:
        break;
    }
    /* generic no-op surface/volume private-data etc. */
    return 0;
}

int32_t Direct3DCreate8(int32_t sdk_version) {
    (void)sdk_version;
    if (!g_d3d8) g_d3d8 = mk_object(vt8_d3d, 16, K_D8D);
    w32_log("Direct3DCreate8(%#x) -> %#x", sdk_version, g_d3d8);
    return (int32_t)g_d3d8;
}
