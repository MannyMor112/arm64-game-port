/* d3dx9_extra.c - small native implementations of the D3DX9 math helpers the engine imports.
 * D3DX9 functions are stdcall; all operate on host-copied 32-bit guest floats (little-endian, same as ARM64). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include "w32.h"
#include "d3d9_glsl.h"
extern __thread volatile uint64_t _asm_program_counter;

static float rd(const uint8_t *p, int i) { float f; memcpy(&f, p + 4 * i, 4); return f; }
static void wr(uint8_t *p, int i, float f) { memcpy(p + 4 * i, &f, 4); }

int32_t D3DXMatrixTranspose(int32_t out, int32_t m) {
    if (!out || !m) return out;
    uint8_t t[64];
    const uint8_t *s = (const uint8_t *)(uintptr_t)(uint32_t)m;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) wr(t, c * 4 + r, rd(s, r * 4 + c));
    memcpy((void *)(uintptr_t)(uint32_t)out, t, 64);
    return out;
}

int32_t D3DXMatrixInverse(int32_t out, int32_t pdet, int32_t m) {
    if (!out || !m) return out;
    float a[4][4];
    const uint8_t *s = (const uint8_t *)(uintptr_t)(uint32_t)m;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) a[r][c] = rd(s, r * 4 + c);
    /* 2x2 minors */
    float s0 = a[0][0] * a[1][1] - a[1][0] * a[0][1];
    float s1 = a[0][0] * a[1][2] - a[1][0] * a[0][2];
    float s2 = a[0][0] * a[1][3] - a[1][0] * a[0][3];
    float s3 = a[0][1] * a[1][2] - a[1][1] * a[0][2];
    float s4 = a[0][1] * a[1][3] - a[1][1] * a[0][3];
    float s5 = a[0][2] * a[1][3] - a[1][2] * a[0][3];
    float c5 = a[2][2] * a[3][3] - a[3][2] * a[2][3];
    float c4 = a[2][1] * a[3][3] - a[3][1] * a[2][3];
    float c3 = a[2][1] * a[3][2] - a[3][1] * a[2][2];
    float c2 = a[2][0] * a[3][3] - a[3][0] * a[2][3];
    float c1 = a[2][0] * a[3][2] - a[3][0] * a[2][2];
    float c0 = a[2][0] * a[3][1] - a[3][0] * a[2][1];
    float det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    if (pdet) { float d = det; memcpy((void *)(uintptr_t)(uint32_t)pdet, &d, 4); }
    if (det == 0.0f) return 0;
    float id = 1.0f / det;
    float r[4][4];
    r[0][0] = (a[1][1] * c5 - a[1][2] * c4 + a[1][3] * c3) * id;
    r[0][1] = (-a[0][1] * c5 + a[0][2] * c4 - a[0][3] * c3) * id;
    r[0][2] = (a[3][1] * s5 - a[3][2] * s4 + a[3][3] * s3) * id;
    r[0][3] = (-a[2][1] * s5 + a[2][2] * s4 - a[2][3] * s3) * id;
    r[1][0] = (-a[1][0] * c5 + a[1][2] * c2 - a[1][3] * c1) * id;
    r[1][1] = (a[0][0] * c5 - a[0][2] * c2 + a[0][3] * c1) * id;
    r[1][2] = (-a[3][0] * s5 + a[3][2] * s2 - a[3][3] * s1) * id;
    r[1][3] = (a[2][0] * s5 - a[2][2] * s2 + a[2][3] * s1) * id;
    r[2][0] = (a[1][0] * c4 - a[1][1] * c2 + a[1][3] * c0) * id;
    r[2][1] = (-a[0][0] * c4 + a[0][1] * c2 - a[0][3] * c0) * id;
    r[2][2] = (a[3][0] * s4 - a[3][1] * s2 + a[3][3] * s0) * id;
    r[2][3] = (-a[2][0] * s4 + a[2][1] * s2 - a[2][3] * s0) * id;
    r[3][0] = (-a[1][0] * c3 + a[1][1] * c1 - a[1][2] * c0) * id;
    r[3][1] = (a[0][0] * c3 - a[0][1] * c1 + a[0][2] * c0) * id;
    r[3][2] = (-a[3][0] * s3 + a[3][1] * s1 - a[3][2] * s0) * id;
    r[3][3] = (a[2][0] * s3 - a[2][1] * s1 + a[2][2] * s0) * id;
    uint8_t *o = (uint8_t *)(uintptr_t)(uint32_t)out;
    for (int rr = 0; rr < 4; rr++)
        for (int cc = 0; cc < 4; cc++) wr(o, rr * 4 + cc, r[rr][cc]);
    return out;
}

int32_t D3DXPlaneNormalize(int32_t out, int32_t p) {
    if (!out || !p) return out;
    const uint8_t *s = (const uint8_t *)(uintptr_t)(uint32_t)p;
    float x = rd(s, 0), y = rd(s, 1), z = rd(s, 2), w = rd(s, 3);
    float len = sqrtf(x * x + y * y + z * z);
    float o[4];
    if (len != 0.0f) { o[0] = x / len; o[1] = y / len; o[2] = z / len; o[3] = w / len; }
    else { o[0] = x; o[1] = y; o[2] = z; o[3] = w; }
    memcpy((void *)(uintptr_t)(uint32_t)out, o, 16);
    return out;
}

int32_t D3DXPlaneTransform(int32_t out, int32_t p, int32_t m) {
    if (!out || !p || !m) return out;
    const uint8_t *s = (const uint8_t *)(uintptr_t)(uint32_t)p;
    const uint8_t *mm = (const uint8_t *)(uintptr_t)(uint32_t)m;
    float x = rd(s, 0), y = rd(s, 1), z = rd(s, 2), w = rd(s, 3);
    float o[4];
    for (int c = 0; c < 4; c++)
        o[c] = x * rd(mm, 0 * 4 + c) + y * rd(mm, 1 * 4 + c) + z * rd(mm, 2 * 4 + c) + w * rd(mm, 3 * 4 + c);
    memcpy((void *)(uintptr_t)(uint32_t)out, o, 16);
    return out;
}

/* guest string scratch for shader profile queries (must live in the 32-bit guest arena) */
int32_t D3DXGetPixelShaderProfile(int32_t dev) {
    (void)dev;
    static uint32_t p;
    if (!p) { p = w32_guest_alloc(16); memcpy((void *)(uintptr_t)p, "ps_3_0", 7); }
    return (int32_t)p;
}
int32_t D3DXGetVertexShaderProfile(int32_t dev) {
    (void)dev;
    static uint32_t p;
    if (!p) { p = w32_guest_alloc(16); memcpy((void *)(uintptr_t)p, "vs_3_0", 7); }
    return (int32_t)p;
}

/* ---- D3DX9 texture/image helpers (stdcall; 32-bit guest data pointers) ---- */
extern uint32_t w32_d3d9_new_tex(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
extern uint32_t w32_d3d9_new_cube(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
extern uint32_t w32_d3d9_new_vol(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
extern uint32_t w32_d3d9_res_data(uint32_t);
extern uint32_t w32_d3d9_res_size(uint32_t);
extern int w32_d3d9_surf_info(uint32_t, uint32_t *, uint32_t *, uint32_t *, uint32_t *);
extern int w32_d3d9_fmt_bpp(uint32_t);
extern void w32_log(const char *, ...);

typedef struct { uint32_t w, h, depth, levels, fmt, type; } ImgInfo;

static uint32_t rd32le(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t rd16le(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static uint32_t dds_fourcc_fmt(uint32_t cc) {
    switch (cc) {
    case 0x31545844u: return 0x31545844u; /* DXT1 */
    case 0x33545844u: return 0x33545844u; /* DXT3 */
    case 0x35545844u: return 0x35545844u; /* DXT5 */
    case 0x32444331u: return 0x32444331u; /* ATI2/BC5 */
    case 0x32495441u: return 0x32495441u; /* ATI2 */
    default: return 22;                    /* X8R8G8B8 fallback */
    }
}
static uint32_t dds_parse(const uint8_t *d, uint32_t n, ImgInfo *o, uint32_t *hdrlen) {
    if (n < 128 || memcmp(d, "DDS ", 4) != 0) return 0;
    uint32_t flags = rd32le(d + 8);
    o->h = rd32le(d + 12);
    o->w = rd32le(d + 16);
    o->depth = (flags & 0x800000u) ? (rd32le(d + 24) ? rd32le(d + 24) : 1) : 1;
    uint32_t mips = (flags & 0x20000u) ? rd32le(d + 28) : 1;
    if (!mips) mips = 1;
    o->levels = mips;
    uint32_t pfflags = rd32le(d + 80);
    uint32_t fourcc = rd32le(d + 84);
    uint32_t bits = rd32le(d + 88);
    uint32_t rmask = rd32le(d + 92), gmask = rd32le(d + 96), bmask = rd32le(d + 100), amask = rd32le(d + 104);
    uint32_t fmt = 22;
    if (pfflags & 4) {
        fmt = dds_fourcc_fmt(fourcc);
    } else if (pfflags & 0x40) {
        if (bits == 32) fmt = amask ? 21 : 22;
        else if (bits == 24) fmt = 21;
        else if (bits == 16) {
            if (rmask == 0xF800) fmt = 23;
            else if (amask == 0x8000) fmt = 25;
            else fmt = 26;
        } else if (bits == 8) fmt = 28;
    }
    o->fmt = fmt;
    uint32_t caps2 = rd32le(d + 112);
    if (caps2 & 0x200) o->type = 5; /* cube */
    else if (o->depth > 1) o->type = 4;
    else o->type = 3;
    if (hdrlen) *hdrlen = 128;
    return 1;
}
static uint32_t bmp_parse(const uint8_t *d, uint32_t n, ImgInfo *o, uint32_t *hdrlen, uint32_t *bpp) {
    if (n < 54 || d[0] != 'B' || d[1] != 'M') return 0;
    uint32_t off = rd32le(d + 10);
    int32_t w = (int32_t)rd32le(d + 18), h = (int32_t)rd32le(d + 22);
    uint16_t b = rd16le(d + 28);
    o->w = (uint32_t)(w < 0 ? -w : w);
    o->h = (uint32_t)(h < 0 ? -h : h);
    o->depth = 1; o->levels = 1; o->type = 3;
    o->fmt = (b == 32) ? 21 : 22;
    if (hdrlen) *hdrlen = off;
    if (bpp) *bpp = b;
    return 1;
}
static uint32_t png_parse(const uint8_t *d, uint32_t n, ImgInfo *o) {
    static const uint8_t sig[8] = {0x89,'P','N','G',0x0d,0x0a,0x1a,0x0a};
    if (n < 33 || memcmp(d, sig, 8) != 0) return 0;
    o->w = ((uint32_t)d[16] << 24) | ((uint32_t)d[17] << 16) | ((uint32_t)d[18] << 8) | d[19];
    o->h = ((uint32_t)d[20] << 24) | ((uint32_t)d[21] << 16) | ((uint32_t)d[22] << 8) | d[23];
    o->depth = 1; o->levels = 1; o->type = 3;
    o->fmt = 21; /* decoded later if needed */
    return o->w && o->h;
}
static uint32_t tga_parse(const uint8_t *d, uint32_t n, ImgInfo *o, uint32_t *hdrlen) {
    if (n < 18) return 0;
    uint32_t bpp = d[16];
    if (bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) return 0;
    o->w = rd16le(d + 12); o->h = rd16le(d + 14);
    o->depth = 1; o->levels = 1; o->type = 3;
    o->fmt = (bpp == 32) ? 21 : 22;
    if (!o->w || !o->h) return 0;
    if (hdrlen) *hdrlen = 18 + (uint32_t)d[0];
    return 1;
}
static uint32_t img_parse(const uint8_t *d, uint32_t n, ImgInfo *o, uint32_t *hdrlen, uint32_t *bpp) {
    memset(o, 0, sizeof *o);
    if (hdrlen) *hdrlen = 0;
    if (bpp) *bpp = 0;
    if (dds_parse(d, n, o, hdrlen)) return 1;
    if (bmp_parse(d, n, o, hdrlen, bpp)) return 2;
    if (png_parse(d, n, o)) return 3;
    if (n >= 4 && rd32le(d) == 0x474E5089u) return 0;
    if (tga_parse(d, n, o, hdrlen)) return 4;
    return 0;
}
static uint32_t full_levels(uint32_t w, uint32_t h) {
    uint32_t m = w > h ? w : h, l = 1;
    while (m > 1) { m >>= 1; l++; }
    return l;
}

int32_t D3DXGetImageInfoFromFileInMemory(int32_t src, int32_t size, int32_t out) {
    if (!src || size <= 0 || !out) return (int32_t)0x88760B59u;
    ImgInfo info; uint32_t hl = 0, bpp = 0;
    const uint8_t *d = (const uint8_t *)(uintptr_t)(uint32_t)src;
    uint32_t kind = img_parse(d, (uint32_t)size, &info, &hl, &bpp);
    if (!kind) { w32_log("D3DXGetImageInfo: unknown image %u bytes", (unsigned)size); return (int32_t)0x88760B59u; }
    uint32_t *p = (uint32_t *)(uintptr_t)(uint32_t)out;
    p[0] = info.w; p[1] = info.h; p[2] = info.depth; p[3] = info.levels; p[4] = info.fmt; p[5] = info.type;
    if (info.type == 5) p[3] = 1;
    return 0;
}

int32_t D3DXFillTexture(int32_t tex, int32_t fn, int32_t ud) {
    (void)tex; (void)fn; (void)ud;
    return 0;
}
int32_t D3DXGetShaderInputSemantics(int32_t fn, int32_t sem, int32_t count) {
    if (!fn || !count) return (int32_t)0x88760B59u;
    uint32_t *cnt = (uint32_t *)(uintptr_t)(uint32_t)count;
    uint32_t cap = sem ? *cnt : 0;
    if (getenv("FC3_NO_SEMANTICS")) { *cnt = 0; return 0; }
    const uint32_t *code = (const uint32_t *)(uintptr_t)(uint32_t)fn;
    uint32_t version = code[0];
    if ((version >> 16) == 0xffff) { *cnt = 0; return 0; }   /* pixel shader: no input semantics */
    if ((version >> 16) != 0xfffe) return (int32_t)0x88760B59u;
    unsigned major = (version >> 8) & 255, minor = version & 255;
    if (major < 1 || major > 3) { *cnt = 0; return 0; }
    D3dShaderInfo info;
    /* The scanner needs the word count; walk the token stream to the END token. */
    size_t pc = 1, words = 1;
    bool sm1 = major == 1;
    while (pc < 4096) {
        uint32_t tok = code[pc];
        uint32_t op = tok & 0xffff;
        unsigned len;
        if (op == 0xffff) { words = pc + 1; break; }
        if (op == 0xfffe) len = 1 + ((tok >> 16) & 0x7fffu);
        else if (sm1) {
            if (op == 0x51) len = 6;   /* DEF */
            else {
                len = 1;
                while ((code[pc + len] & 0x80000000u) && len < 64) ++len;
            }
        } else len = 1 + ((tok >> 24) & 15);
        if (len == 0) { words = pc; break; }
        pc += len;
    }
    if (!words) words = pc;
    uint32_t n = 0;
    if (words > 1 && d3d9_shader_scan(code, words, &info)) {
        for (unsigned r = 0; r < 16; ++r)
            if ((info.input_mask >> r) & 1) {
                uint32_t usage = info.input_usage[r], index = info.input_index[r];
                if (n < cap) {
                    uint32_t *e = (uint32_t *)(uintptr_t)((uint32_t)sem + n * 8u);
                    e[0] = usage; e[1] = index;
                }
                n++;
            }
    }
    static int log_n;
    if (log_n++ < 8)
        w32_log("D3DXGetShaderInputSemantics fn=%#x major=%u minor=%u count=%u cap=%u", (uint32_t)fn, major, minor, n, cap);
    *cnt = n;
    return 0;
}
int32_t D3DXSaveTextureToFileInMemory(int32_t pp, int32_t fmt, int32_t tex, int32_t pal) {
    (void)fmt; (void)tex; (void)pal;
    if (pp) *(uint32_t *)(uintptr_t)(uint32_t)pp = 0;
    return 0;
}
int32_t D3DXFilterTexture(int32_t tex, int32_t pal, int32_t level, int32_t filter) {
    (void)tex; (void)pal; (void)level; (void)filter;
    return 0;
}
int32_t D3DXSHProjectCubeMap(int32_t order, int32_t cube, int32_t r, int32_t g, int32_t b) {
    (void)cube;
    uint32_t n = (uint32_t)order * (uint32_t)order;
    if (r) memset((void *)(uintptr_t)(uint32_t)r, 0, n * 4);
    if (g) memset((void *)(uintptr_t)(uint32_t)g, 0, n * 4);
    if (b) memset((void *)(uintptr_t)(uint32_t)b, 0, n * 4);
    return 0;
}
int32_t D3DXLoadSurfaceFromSurface(int32_t dst, int32_t dpal, int32_t drect, int32_t src, int32_t spal,
                                   int32_t srect, int32_t filter, int32_t key) {
    (void)dpal; (void)drect; (void)spal; (void)srect; (void)filter; (void)key;
    uint32_t dw, dh, df, dd, sw, sh, sf, sd;
    if (!w32_d3d9_surf_info((uint32_t)dst, &dw, &dh, &df, &dd) ||
        !w32_d3d9_surf_info((uint32_t)src, &sw, &sh, &sf, &sd))
        return (int32_t)0x8876086Cu;
    int dbpp = w32_d3d9_fmt_bpp((uint32_t)df), sbpp = w32_d3d9_fmt_bpp((uint32_t)sf);
    if (dbpp < 0) dbpp = -dbpp; if (sbpp < 0) sbpp = -sbpp;
    if (dbpp <= 0 || sbpp <= 0 || !dd || !sd) return 0;
    uint32_t cw = dw < sw ? dw : sw, ch = dh < sh ? dh : sh;
    for (uint32_t y = 0; y < ch; y++)
        memcpy((uint8_t *)(uintptr_t)(dd + y * dw * (uint32_t)dbpp),
               (const uint8_t *)(uintptr_t)(sd + y * sw * (uint32_t)sbpp),
               (size_t)cw * (uint32_t)(dbpp < sbpp ? dbpp : sbpp));
    return 0;
}
int32_t D3DXSaveTextureToFileW(int32_t file, int32_t fmt, int32_t tex, int32_t pal) {
    (void)file; (void)fmt; (void)tex; (void)pal;
    return 0;
}
int32_t D3DXCreateTextureFromFileInMemoryEx(int32_t dev, int32_t src, int32_t size, int32_t pw, int32_t ph,
    int32_t plevels, int32_t usage, int32_t pfmt, int32_t pool, int32_t filter, int32_t mipf,
    int32_t colorkey, int32_t pinfo, int32_t pal, int32_t pout) {
    (void)dev; (void)filter; (void)mipf; (void)colorkey; (void)pal;
    if (!src || size <= 0 || !pout) return (int32_t)0x88760B59u;
    ImgInfo info; uint32_t hl = 0, bpp = 0;
    const uint8_t *d = (const uint8_t *)(uintptr_t)(uint32_t)src;
    uint32_t kind = img_parse(d, (uint32_t)size, &info, &hl, &bpp);
    if (!kind) { w32_log("D3DXCreateTextureFromFileInMemoryEx: unknown image %u bytes", (unsigned)size); return (int32_t)0x88760B59u; }
    uint32_t w = pw > 0 ? (uint32_t)pw : info.w;
    uint32_t h = ph > 0 ? (uint32_t)ph : info.h;
    uint32_t levels = plevels > 0 ? (uint32_t)plevels : full_levels(w, h);
    uint32_t fmt = pfmt ? (uint32_t)pfmt : info.fmt;
    uint32_t t = w32_d3d9_new_tex(w, h, levels, (uint32_t)usage, fmt, (uint32_t)pool);
    uint32_t cap = w32_d3d9_res_size(t), dat = w32_d3d9_res_data(t);
    if (kind == 1 && dat && cap) {
        uint32_t avail = (uint32_t)size > hl ? (uint32_t)size - hl : 0;
        uint32_t n = avail < cap ? avail : cap;
        memcpy((void *)(uintptr_t)dat, d + hl, n);
    }
    if (pinfo) {
        uint32_t *q = (uint32_t *)(uintptr_t)(uint32_t)pinfo;
        q[0] = info.w; q[1] = info.h; q[2] = info.depth; q[3] = info.levels; q[4] = info.fmt; q[5] = 3;
    }
    *(uint32_t *)(uintptr_t)(uint32_t)pout = t;
    if (kind != 1) w32_log("D3DXCreateTextureFromFileInMemoryEx: image kind %u (%dx%d) not decoded", kind, w, h);
    return 0;
}
int32_t D3DXCreateCubeTextureFromFileInMemoryEx(int32_t dev, int32_t src, int32_t size, int32_t psize,
    int32_t plevels, int32_t usage, int32_t pfmt, int32_t pool, int32_t filter, int32_t mipf,
    int32_t colorkey, int32_t pinfo, int32_t pal, int32_t pout) {
    (void)dev; (void)filter; (void)mipf; (void)colorkey; (void)pal;
    if (!src || size <= 0 || !pout) return (int32_t)0x88760B59u;
    ImgInfo info; uint32_t hl = 0, bpp = 0;
    const uint8_t *d = (const uint8_t *)(uintptr_t)(uint32_t)src;
    uint32_t kind = img_parse(d, (uint32_t)size, &info, &hl, &bpp);
    if (!kind) return (int32_t)0x88760B59u;
    uint32_t edge = psize > 0 ? (uint32_t)psize : info.w;
    uint32_t levels = plevels > 0 ? (uint32_t)plevels : full_levels(edge, edge);
    uint32_t fmt = pfmt ? (uint32_t)pfmt : info.fmt;
    uint32_t t = w32_d3d9_new_cube(edge, levels, (uint32_t)usage, fmt, (uint32_t)pool);
    uint32_t cap = w32_d3d9_res_size(t), dat = w32_d3d9_res_data(t);
    if (kind == 1 && dat && cap) {
        uint32_t avail = (uint32_t)size > hl ? (uint32_t)size - hl : 0;
        uint32_t n = avail < cap ? avail : cap;
        memcpy((void *)(uintptr_t)dat, d + hl, n);
    }
    if (pinfo) { uint32_t *q = (uint32_t *)(uintptr_t)(uint32_t)pinfo; q[0] = info.w; q[1] = info.h; q[2] = 1; q[3] = 1; q[4] = info.fmt; q[5] = 5; }
    *(uint32_t *)(uintptr_t)(uint32_t)pout = t;
    return 0;
}
int32_t D3DXCreateVolumeTextureFromFileInMemoryEx(int32_t dev, int32_t src, int32_t size, int32_t pw, int32_t ph,
    int32_t pd, int32_t plevels, int32_t usage, int32_t pfmt, int32_t pool, int32_t filter, int32_t mipf,
    int32_t colorkey, int32_t pinfo, int32_t pal, int32_t pout) {
    (void)dev; (void)filter; (void)mipf; (void)colorkey; (void)pal;
    if (!src || size <= 0 || !pout) return (int32_t)0x88760B59u;
    ImgInfo info; uint32_t hl = 0, bpp = 0;
    const uint8_t *d = (const uint8_t *)(uintptr_t)(uint32_t)src;
    uint32_t kind = img_parse(d, (uint32_t)size, &info, &hl, &bpp);
    if (!kind) return (int32_t)0x88760B59u;
    uint32_t w = pw > 0 ? (uint32_t)pw : info.w;
    uint32_t h = ph > 0 ? (uint32_t)ph : info.h;
    uint32_t dep = pd > 0 ? (uint32_t)pd : info.depth;
    uint32_t levels = plevels > 0 ? (uint32_t)plevels : full_levels(w > h ? w : h, dep);
    uint32_t fmt = pfmt ? (uint32_t)pfmt : info.fmt;
    if (w == 32 && h == 32 && dep == 32) {
        static int vd;
        if (vd++ < 8) {
            extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
            w32_log("VOL32 stack esp=%#x ebp=%#x eax=%#x ecx=%#x edx=%#x ebx=%#x esi=%#x edi=%#x", esp, ebp, eax, ecx, edx, ebx, esi, edi);
            if (ebp) {
                uint32_t fp = ebp;
                for (int f = 0; f < 12 && fp; f++) {
                    uint32_t *bp = (uint32_t *)(uintptr_t)fp;
                    w32_log("VOL32 frame%d fp=%#x ret=%#x args=%08x %08x %08x %08x %08x %08x", f, fp, bp[1], bp[2],bp[3],bp[4],bp[5],bp[6],bp[7]);
                    uint32_t nfp = bp[0];
                    if (nfp <= fp || nfp - fp > 0x100000) break;
                    fp = nfp;
                }
            }
            uint32_t *st = (uint32_t *)(uintptr_t)esp;
            for (int k = 0; k < 96; k++) {
                uint32_t v = st[k];
                if ((v >= 0x10000000u && v < 0x11489000u) || (v >= 0x400000u && v < 0x2010000u))
                    w32_log("VOL32 stk[%d]=%#x", k, v);
            }
            const uint8_t *pay = d + hl; uint32_t avail = (uint32_t)size > hl ? (uint32_t)size - hl : 0;
            uint32_t nzr = 0, nzg = 0, nzb = 0, nza = 0;
            for (uint32_t i = 0; i + 4 <= avail && i < 131072; i += 4) {
                if (pay[i + 2]) nzr++; if (pay[i + 1]) nzg++; if (pay[i]) nzb++; if (pay[i + 3]) nza++;
            }
            w32_log("D3DX vol32 src size=%d hl=%u avail=%u info=%ux%ux%u lv=%u fmt=%u nz R=%u G=%u B=%u A=%u px0=%02x%02x%02x%02x px1=%02x%02x%02x%02x",
                    size, hl, avail, info.w, info.h, info.depth, info.levels, info.fmt, nzr, nzg, nzb, nza,
                    pay[2], pay[1], pay[0], pay[3], pay[6], pay[5], pay[4], pay[7]);
            char vn[64]; snprintf(vn, sizeof vn, "/tmp/opc_fc3_vol32_%d.dds", vd);
            FILE *vf = fopen(vn, "wb");
            if (vf) { fwrite(d, 1, (size_t)size, vf); fclose(vf); }
            w32_log("D3DX vol32 dump %s first=%02x%02x%02x%02x mid=%02x%02x%02x%02x last=%02x%02x%02x%02x",
                    vn, pay[2], pay[1], pay[0], pay[3], pay[65536+2], pay[65536+1], pay[65536], pay[65536+3],
                    pay[131068+2], pay[131068+1], pay[131068], pay[131068+3]);
        }
    }
    uint32_t t = w32_d3d9_new_vol(w, h, dep, levels, (uint32_t)usage, fmt, (uint32_t)pool);
    if (w == 32 && h == 32 && dep == 32) {
        static int scanned;
        if (!scanned++) {
            FILE *mf = fopen("/proc/self/maps", "r");
            FILE *of = fopen("/tmp/opencode/memstrings.txt", "w");
            char line[512];
            int nhit = 0;
            while (mf && fgets(line, sizeof line, mf) && nhit < 30000) {
                unsigned long a, b; char perms[8];
                if (sscanf(line, "%lx-%lx %7s", &a, &b, perms) < 3) continue;
                if (perms[0] != 'r' || perms[1] != 'w') continue;
                if (b - a > 0x80000000ul || b - a < 0x10000) continue;
                const char *p = (const char *)(uintptr_t)a, *pe = p + (b - a);
                for (const char *q = p; q < pe; q++) {
                    if (*q < 32 || *q >= 127) continue;
                    const char *e = q;
                    while (e < pe && *e >= 32 && *e < 127 && e - q < 400) e++;
                    size_t len = (size_t)(e - q);
                    if (len >= 6 && len < 400) {
                        int has = 0;
                        for (size_t j = 0; j + 4 <= len; j++) {
                            char c0=q[j]|32,c1=q[j+1]|32,c2=q[j+2]|32,c3=q[j+3]|32;
                            if (c0=='.' && ((c1=='x'&&c2=='b'&&c3=='t')||(c1=='d'&&c2=='d'&&c3=='s')||(c1=='t'&&c2=='b'&&c3=='x'))) { has=1; break; }
                        }
                        if (has && of) { fwrite(q,1,len,of); fputc('\n',of); nhit++; }
                    }
                    q = e;
                }
            }
            if (mf) fclose(mf);
            if (of) fclose(of);
        }
        w32_log("D3DXCreateVolumeTextureFromFileInMemoryEx -> %#x pc=%#llx src=%#x size=%d", t, (unsigned long long)_asm_program_counter, src, size);
        {
            FILE *mf = fopen("/proc/self/maps", "r");
            char line[512]; int found = 0;
            while (mf && fgets(line, sizeof line, mf) && found < 12) {
                unsigned long a, b; char perms[8];
                if (sscanf(line, "%lx-%lx %7s", &a, &b, perms) < 3) continue;
                if (perms[0] != 'r' || perms[1] != 'w') continue;
                if (b - a > 0x80000000ul || b - a < 0x10000) continue;
                const uint8_t *p = (const uint8_t *)(uintptr_t)a;
                size_t n = (size_t)(b - a);
                for (size_t off = 0; off + 4 <= n; off += 4) {
                    uint32_t v; memcpy(&v, p + off, 4);
                    if (v == (uint32_t)src) {
                        char hex[3*64+1]; char asc[65];
                        const uint8_t *ctx = p + (off >= 48 ? off - 48 : 0);
                        for (int j = 0; j < 48; j++) sprintf(hex + 3*j, "%02x ", ctx[j]);
                        for (int j = 0; j < 48; j++) asc[j] = (ctx[j] >= 32 && ctx[j] < 127) ? (char)ctx[j] : '.';
                        asc[48] = 0;
                        w32_log("SRCREF at %#lx: %s | %s", a + off, hex, asc);
                        found++;
                        if (found >= 12) break;
                    }
                }
            }
            if (mf) fclose(mf);
        }
    }
    uint32_t cap = w32_d3d9_res_size(t), dat = w32_d3d9_res_data(t);
    if (kind == 1 && dat && cap) {
        uint32_t avail = (uint32_t)size > hl ? (uint32_t)size - hl : 0;
        uint32_t n = avail < cap ? avail : cap;
        memcpy((void *)(uintptr_t)dat, d + hl, n);
    }
    if (pinfo) { uint32_t *q = (uint32_t *)(uintptr_t)(uint32_t)pinfo; q[0] = info.w; q[1] = info.h; q[2] = dep; q[3] = info.levels; q[4] = info.fmt; q[5] = 4; }
    *(uint32_t *)(uintptr_t)(uint32_t)pout = t;
    return 0;
}
int32_t D3DXLoadSurfaceFromMemory(int32_t dst, int32_t dpal, int32_t drect, int32_t mem, int32_t sfmt,
                                  int32_t pitch, int32_t spal, int32_t srect, int32_t filter, int32_t key) {
    (void)dpal; (void)drect; (void)spal; (void)srect; (void)filter; (void)key;
    uint32_t dw, dh, df, dd;
    if (!w32_d3d9_surf_info((uint32_t)dst, &dw, &dh, &df, &dd)) return (int32_t)0x8876086Cu;
    int dbpp = w32_d3d9_fmt_bpp((uint32_t)df), sbpp = w32_d3d9_fmt_bpp((uint32_t)sfmt);
    if (dbpp < 0) dbpp = -dbpp; if (sbpp < 0) sbpp = -sbpp;
    if (dbpp <= 0 || sbpp <= 0 || !mem || !dd) return 0;
    uint32_t row = dw * (uint32_t)(dbpp < sbpp ? dbpp : sbpp);
    for (uint32_t y = 0; y < dh; y++) {
        const uint8_t *sp = (const uint8_t *)(uintptr_t)((uint32_t)mem + (uint32_t)pitch * y);
        uint8_t *dp = (uint8_t *)(uintptr_t)(dd + y * dw * (uint32_t)dbpp);
        memcpy(dp, sp, row);
    }
    return 0;
}
