/* d3dx9_compile.c - D3DXCompileShader for a port that has no HLSL compiler: scripts/compile_hlsl9.py compiles the game's own source files
 * beforehand with Microsoft's compiler, and the call looks its source text up by hash. Also ID3DXBuffer and ID3DXConstantTable (read from
 * the CTAB comment in the bytecode). File: $W32_SHADERS, else <game folder>/shaders.bin. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "w32.h"
#include "d9_slots.h"
extern const int w32_extra_base;
extern const char *w32_gamedir(void);
extern uint32_t w32_guest_alloc(uint32_t n);
int32_t d9d_SetPixelShaderConstantF(int32_t o, int32_t reg, int32_t data, int32_t n);
int32_t d9d_SetVertexShaderConstantF(int32_t o, int32_t reg, int32_t data, int32_t n);
#define U32(a) (*(uint32_t *)(uintptr_t)(uint32_t)(a))
#define P(a) ((void *)(uintptr_t)(uint32_t)(a))
#define BAD ((int32_t)0x8876086Cu)      /* D3DERR_INVALIDCALL */
#define XBAD ((int32_t)0x88760B59u)     /* D3DXERR_INVALIDDATA */
extern uint32_t w32_crt_malloc(uint32_t n);
extern void w32_crt_free(uint32_t p);

/* object: [vtable pointer][refs][size or constant count][payload][vtable ...] */
static uint32_t object(const int *slots, int n) {
    uint32_t o = w32_crt_malloc(16 + 4u * (uint32_t)n);
    U32(o) = o + 16; U32(o + 4) = 1; U32(o + 8) = U32(o + 12) = 0;
    for (int i = 0; i < n; i++) U32(o + 16 + 4 * i) = W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)(w32_extra_base + slots[i]);
    return o;
}
int32_t dx_obj_QueryInterface(int32_t o, int32_t iid, int32_t out) { (void)iid; U32(o + 4)++; U32(out) = (uint32_t)o; return 0; }
int32_t dx_obj_AddRef(int32_t o) { return (int32_t)++U32(o + 4); }
int32_t dx_obj_Release(int32_t o) { uint32_t r = --U32(o + 4); if (!r) { w32_crt_free(U32(o + 12)); w32_crt_free((uint32_t)o); } return (int32_t)r; }
int32_t dx_obj_GetBufferPointer(int32_t o) { return (int32_t)U32(o + 12); }
int32_t dx_obj_GetBufferSize(int32_t o) { return (int32_t)U32(o + 8); }
static const int buf_vt[] = {X_OBJ_QUERYINTERFACE, X_OBJ_ADDREF, X_OBJ_RELEASE, X_OBJ_GETBUFFERPOINTER, X_OBJ_GETBUFFERSIZE};
int32_t D3DXCreateBuffer(int32_t n, int32_t out) {
    if (!out) return BAD;
    uint32_t o = object(buf_vt, 5); U32(o + 8) = (uint32_t)n; U32(o + 12) = w32_crt_malloc((uint32_t)n + 4); memset(P(U32(o + 12)), 0, (size_t)n);
    U32(out) = o; return 0;
}

/* ---- constant table: payload = copy of the CTAB data; a handle is the guest address of the constant's 20-byte record in it ---- */
static const int ct_vt[] = {X_OBJ_QUERYINTERFACE, X_OBJ_ADDREF, X_OBJ_RELEASE, X_OBJ_GETBUFFERPOINTER, X_OBJ_GETBUFFERSIZE, X_CT_GETDESC, X_CT_GETCONSTANTDESC,
    X_CT_GETSAMPLERINDEX, X_CT_GETCONSTANT, X_CT_GETCONSTANTBYNAME, X_CT_OTHER4, X_CT_SETDEFAULTS, X_CT_SETVALUE, X_CT_OTHER4, X_CT_OTHER5, X_CT_OTHER4, X_CT_OTHER5,
    X_CT_SETFLOAT, X_CT_SETFLOATARRAY, X_CT_SETVECTOR, X_CT_SETVECTORARRAY, X_CT_OTHER4, X_CT_OTHER5, X_CT_OTHER5, X_CT_OTHER4, X_CT_OTHER5, X_CT_OTHER5};
int32_t D3DXGetShaderConstantTable(int32_t fn, int32_t out) {
    if (!fn || !out) return BAD;
    U32(out) = 0;
    for (uint32_t p = (uint32_t)fn + 4, t; (t = U32(p)) != 0x0000FFFFu; p += 4) {
        if ((t & 0xFFFF) == 0xFFFE) {
            uint32_t n = (t >> 16 & 0x7FFF) * 4;
            if (n > 32 && U32(p + 4) == 0x42415443u) {      /* 'CTAB' */
                uint32_t o = object(ct_vt, sizeof ct_vt / sizeof *ct_vt); U32(o + 8) = n - 4; U32(o + 12) = w32_crt_malloc(n);
                memcpy(P(U32(o + 12)), P(p + 8), n - 4); U32(out) = o; return 0;
            }
            p += n;
        } else if (U32(fn) >> 8 & 0xFE) p += (t >> 24 & 15) * 4;                    /* shader model 2: the length is in the token */
        else return XBAD;                                                           /* model 1 has no table after the first instruction */
    }
    return XBAD;
}
static uint32_t tab(int32_t o) { return U32(o + 12); }        /* D3DXSHADER_CONSTANTTABLE: size, creator, version, constants, info, flags, target */
int32_t dx_ct_GetDesc(int32_t o, int32_t d) { uint32_t t = tab(o); if (!d) return BAD; U32(d) = t + U32(t + 4); U32(d + 4) = U32(t + 8); U32(d + 8) = U32(t + 12); return 0; }
int32_t dx_ct_GetConstant(int32_t o, int32_t parent, int32_t i) { uint32_t t = tab(o); return parent || (uint32_t)i >= U32(t + 12) ? 0 : (int32_t)(t + U32(t + 16) + 20u * (uint32_t)i); }
int32_t dx_ct_GetConstantByName(int32_t o, int32_t parent, int32_t name) {
    uint32_t t = tab(o); if (parent || !name) return 0;
    for (uint32_t i = 0; i < U32(t + 12); i++) { uint32_t c = t + U32(t + 16) + 20 * i; if (!strcmp(P(t + U32(c)), P(name))) return (int32_t)c; }
    return 0;
}
/* a handle may also be the constant's name */
static uint32_t find(int32_t o, int32_t h) { uint32_t t = tab(o), a = t + U32(t + 16); return (uint32_t)h >= a && (uint32_t)h < a + 20 * U32(t + 12) ? (uint32_t)h : (uint32_t)dx_ct_GetConstantByName(o, 0, h); }
int32_t dx_ct_GetSamplerIndex(int32_t o, int32_t h) { uint32_t c = h ? find(o, h) : 0; return c && *(uint16_t *)P(c + 4) == 3 ? *(uint16_t *)P(c + 6) : -1; }
int32_t dx_ct_GetConstantDesc(int32_t o, int32_t h, int32_t d, int32_t cnt) {
    uint32_t t = tab(o), c = h ? find(o, h) : 0; if (!c) return BAD;
    if (d) { uint32_t y = t + U32(c + 12); const uint16_t *r = P(c + 4), *u = P(y);
        U32(d) = t + U32(c); U32(d + 4) = r[0]; U32(d + 8) = r[1]; U32(d + 12) = r[2]; for (int i = 0; i < 6; i++) U32(d + 16 + 4 * i) = u[i];
        U32(d + 40) = r[0] == 3 ? 4 : 4u * u[2] * u[3] * (u[4] ? u[4] : 1); U32(d + 44) = U32(c + 16) ? t + U32(c + 16) : 0; }
    if (cnt) U32(cnt) = 1;
    return 0;
}
/* n floats, `step` floats per register */
static int32_t setf(int32_t o, int32_t dev, int32_t h, const float *v, uint32_t n, uint32_t step) {
    uint32_t c = h ? find(o, h) : 0; if (!c || !dev || !v) return BAD;
    const uint16_t *r = P(c + 4);
    if (r[0] != 2) { static int once; if (!once++) w32_log("ID3DXConstantTable: set of register kind %u ignored", r[0]); return 0; }
    static __thread uint32_t tmp; if (!tmp) tmp = w32_guest_alloc(1024 * 16);
    uint32_t regs = (n + step - 1) / step; if (regs > r[2]) regs = r[2]; if (regs > 224) regs = 224;
    float *q = P(tmp); memset(q, 0, regs * 16);
    for (uint32_t i = 0; i < regs; i++) for (uint32_t k = 0; k < step && i * step + k < n; k++) q[i * 4 + k] = v[i * step + k];
    uint32_t t = tab(o); int ps = U32(t + 8) >> 16 == 0xFFFF;
    return ps ? d9d_SetPixelShaderConstantF(dev, r[1], (int32_t)tmp, (int32_t)regs) : d9d_SetVertexShaderConstantF(dev, r[1], (int32_t)tmp, (int32_t)regs);
}
static uint32_t cols(int32_t o, int32_t h) { uint32_t c = find(o, h); uint32_t n = c ? *(uint16_t *)P(tab(o) + U32(c + 12) + 6) : 4; return n && n < 4 ? n : 4; }
int32_t dx_ct_SetDefaults(int32_t o, int32_t dev) {
    uint32_t t = tab(o);
    for (uint32_t i = 0; i < U32(t + 12); i++) { uint32_t c = t + U32(t + 16) + 20 * i; if (U32(c + 16) && *(uint16_t *)P(c + 4) == 2) setf(o, dev, (int32_t)c, P(t + U32(c + 16)), 4u * *(uint16_t *)P(c + 8), 4); }
    return 0;
}
int32_t dx_ct_SetValue(int32_t o, int32_t dev, int32_t h, int32_t p, int32_t bytes) { return setf(o, dev, h, P(p), (uint32_t)bytes / 4, cols(o, h)); }
int32_t dx_ct_SetFloat(int32_t o, int32_t dev, int32_t h, int32_t bits) { float f; memcpy(&f, &bits, 4); return setf(o, dev, h, &f, 1, 4); }
int32_t dx_ct_SetFloatArray(int32_t o, int32_t dev, int32_t h, int32_t p, int32_t n) { return setf(o, dev, h, P(p), (uint32_t)n, cols(o, h)); }
int32_t dx_ct_SetVector(int32_t o, int32_t dev, int32_t h, int32_t p) { return setf(o, dev, h, P(p), 4, 4); }
int32_t dx_ct_SetVectorArray(int32_t o, int32_t dev, int32_t h, int32_t p, int32_t n) { return setf(o, dev, h, P(p), 4u * (uint32_t)n, 4); }
static int32_t other(void) { static int n; if (n++ < 8) w32_log("ID3DXConstantTable: method not implemented"); return BAD; }
int32_t dx_ct_other4(void) { return other(); }
int32_t dx_ct_other5(void) { return other(); }

/* ---- compiled shaders ---- */
static uint8_t *lib; static size_t lib_n;
static void lib_load(void) {
    static int done; if (done) return; done = 1;
    char path[1200]; const char *e = getenv("W32_SHADERS"); snprintf(path, sizeof path, "%s", e ? e : ""); if (!e) snprintf(path, sizeof path, "%s/shaders.bin", w32_gamedir());
    FILE *f = fopen(path, "rb"); if (!f) { w32_log("compiled shaders: cannot open %s", path); return; }
    fseek(f, 0, SEEK_END); lib_n = (size_t)ftell(f); rewind(f); lib = malloc(lib_n); if (fread(lib, 1, lib_n, f) != lib_n) lib_n = 0; fclose(f);
    if (lib_n < 8 || memcmp(lib, "HLS9", 4)) { w32_log("compiled shaders: %s is damaged", path); lib_n = 0; }
}
int32_t D3DXCompileShader(int32_t src, int32_t n, int32_t defs, int32_t inc, int32_t func, int32_t profile, int32_t flags, int32_t code, int32_t err, int32_t table) {
    (void)defs; (void)inc; (void)func; (void)flags;
    lib_load(); if (code) U32(code) = 0; if (err) U32(err) = 0; if (table) U32(table) = 0;
    uint64_t h = 0xcbf29ce484222325ull; for (int32_t i = 0; i < n; i++) h = (h ^ ((uint8_t *)P(src))[i]) * 0x100000001b3ull;
    for (size_t p = 8; p + 12 <= lib_n; ) {
        uint64_t k; uint32_t z; memcpy(&k, lib + p, 8); memcpy(&z, lib + p + 8, 4); p += 12; if (z > lib_n - p) break;
        if (k == h && code) { int32_t r = D3DXCreateBuffer((int32_t)z, code); memcpy(P(U32(U32(code) + 12)), lib + p, z); if (table) D3DXGetShaderConstantTable((int32_t)U32(U32(code) + 12), table); return r; }
        p += (z + 3) & ~3u;
    }
    w32_log("D3DXCompileShader: %s source %016llx (%d bytes) was not compiled beforehand: %.60s", profile ? (char *)P(profile) : "?", (unsigned long long)h, n, n > 0 ? (char *)P(src) : "");
    return XBAD;
}
int32_t D3DXAssembleShader(int32_t src, int32_t n, int32_t defs, int32_t inc, int32_t flags, int32_t code, int32_t err) {
    (void)defs; (void)inc; (void)flags; if (code) U32(code) = 0; if (err) U32(err) = 0;
    w32_log("D3DXAssembleShader: no assembler (%d bytes): %.80s", n, n > 0 ? (char *)P(src) : ""); return XBAD;
}
int32_t D3DXSaveSurfaceToFileA(int32_t f, int32_t fmt, int32_t s, int32_t pal, int32_t rc) { (void)f; (void)fmt; (void)s; (void)pal; (void)rc; return BAD; }
