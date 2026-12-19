/* d3d9.c - Direct3D 9 shim: COM vtable objects in guest memory, methods are extra stubs.
 *
 * First milestone: the device can be created, caps answered, state set, primitives "drawn" and frames presented,
 * so the engine's render loop runs. Real GL translation of the draw calls comes after the boot gate.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "w32.h"
#include "d9_slots.h"

extern const int w32_extra_base;

extern volatile uint32_t eax, esp;
extern const uint32_t w32_thunk_tab[];
extern const int w32_thunk_count;

/* extra stub indices live above the import stubs; gen_img32 emits matching thunks */
static void *stub_for(int slot) {
    return (void *)(uintptr_t)(W32_STUB_BASE + 16 * (uint32_t)(w32_extra_base + slot));
}

static uint32_t mk_object(int nslots, const int *slots, int slot_count, int default_slot) {
    uint32_t p = w32_guest_alloc((uint32_t)(4 + 4 * nslots));
    uint32_t *v = (uint32_t *)(uintptr_t)(p + 4);
    for (int i = 0; i < nslots; i++) v[i] = (uint32_t)(uintptr_t)stub_for(default_slot);
    for (int i = 0; i < slot_count; i++) if (slots[i] >= 0) v[slots[i]] = (uint32_t)(uintptr_t)stub_for(slots[i]);
    *(uint32_t *)(uintptr_t)p = p + 4;              /* lpVtbl */
    return p;
}

/* ---- device state kept here ---- */
static int cur_w = 1280, cur_h = 720;
static uint32_t n_present, n_clear, n_draw, n_scene;

/* method implementations (arg0 = this) */
int32_t d9_QueryInterface(int32_t o, int32_t a, int32_t b) { (void)o; (void)a; if (b) *(uint32_t *)(uintptr_t)b = (uint32_t)o; return 0; }
int32_t d9_AddRef(int32_t o) { return o; }
int32_t d9_Release(int32_t o) { return o; }

int32_t d9_GetAdapterCount(int32_t o) { (void)o; return 1; }
int32_t d9_GetAdapterIdentifier(int32_t o, int32_t adapter, int32_t flags, int32_t out) {
    (void)o; (void)adapter; (void)flags;
    if (out) {
        char *p = (char *)(uintptr_t)out;
        memset(p, 0, 0x100);
        snprintf(p, 0x80, "w32 GL4ES");
        *(uint32_t *)(uintptr_t)(out + 0x84) = 0x100;  /* DriverVersion */
        *(uint32_t *)(uintptr_t)(out + 0x88) = 0x2000; /* VendorId */
        *(uint32_t *)(uintptr_t)(out + 0x8C) = 0x3F;   /* DeviceId */
    }
    return 0;
}
int32_t d9_CheckDeviceType(int32_t o, int32_t a, int32_t b, int32_t c, int32_t d, int32_t e) { (void)o;(void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
int32_t d9_GetDeviceCaps(int32_t o, int32_t adapter, int32_t type, int32_t caps) {
    (void)o; (void)adapter; (void)type;
    if (caps) {
        uint8_t *p = (uint8_t *)(uintptr_t)caps;
        memset(p, 0, 0x1A0);
        *(uint32_t *)(uintptr_t)caps = 1;                 /* DeviceType */
        *(uint32_t *)(uintptr_t)(caps + 4) = 0x1F;        /* AdapterOrdinal */
        *(uint32_t *)(uintptr_t)(caps + 16) = 0x10000;    /* MaxTextureWidth */
        *(uint32_t *)(uintptr_t)(caps + 20) = 0x10000;    /* MaxTextureHeight */
        *(uint32_t *)(uintptr_t)(caps + 28) = 0x2000;     /* MaxTextureBlendStages */
        *(uint32_t *)(uintptr_t)(caps + 32) = 8;          /* MaxSimultaneousTextures */
        *(uint32_t *)(uintptr_t)(caps + 164) = 0;         /* VertexShaderVersion: 0 = fixed function available */
        *(uint32_t *)(uintptr_t)(caps + 168) = 3;         /* MaxVertexShaderConst... */
        *(uint32_t *)(uintptr_t)(caps + 208) = 0x10000;   /* MaxVertexIndex */
        *(uint32_t *)(uintptr_t)(caps + 212) = 1;         /* MaxStreams */
        *(uint32_t *)(uintptr_t)(caps + 224) = 1;         /* MaxStreamStride */
        *(uint32_t *)(uintptr_t)(caps + 232) = 0x9000;    /* DevCaps */
        *(uint32_t *)(uintptr_t)(caps + 236) = 0x2;       /* DevCaps2 */
    }
    return 0;
}
int32_t d9_GetDisplayMode(int32_t o, int32_t a, int32_t m) {
    (void)o; (void)a;
    if (m) {
        uint32_t *p = (uint32_t *)(uintptr_t)m;
        p[0] = (uint32_t)cur_w; p[1] = (uint32_t)cur_h; p[2] = 0; p[3] = 0;
        p[4] = 22;    /* D3DFMT_X8R8G8B8 */
        p[5] = 0; p[6] = 75; p[7] = 0;
    }
    return 0;
}
int32_t d9_GetCreationParameters(int32_t o, int32_t out) {
    (void)o;
    if (out) { memset((void *)(uintptr_t)out, 0, 20);
               *(uint32_t *)(uintptr_t)out = 1;
               *(uint32_t *)(uintptr_t)(out + 4) = 1;
               *(uint32_t *)(uintptr_t)(out + 8) = 1;
               *(uint32_t *)(uintptr_t)(out + 12) = (uint32_t)cur_w;
               *(uint32_t *)(uintptr_t)(out + 16) = (uint32_t)cur_h; }
    return 0;
}

int32_t d9_CreateDevice(int32_t o, int32_t adapter, int32_t type, int32_t hwnd, int32_t flags, int32_t params, int32_t devout) {
    (void)o; (void)adapter; (void)type; (void)hwnd; (void)flags;
    w32_log("D3D9 CreateDevice(adapter=%d type=%d flags=%#x params=%#x)", adapter, type, (unsigned)flags, (unsigned)params);
    if (params) {
        cur_w = (int)*(uint32_t *)(uintptr_t)(params + 8);
        cur_h = (int)*(uint32_t *)(uintptr_t)(params + 12);
    }
    uint32_t dev = mk_object(130, 0, 0, X_NOP);
    /* install the device vtables: the object was built with generic slots, overwrite the named ones */
    uint32_t *v = (uint32_t *)(uintptr_t)(*(uint32_t *)(uintptr_t)dev);
    v[0] = (uint32_t)(uintptr_t)stub_for(X_QUERYINTERFACE);
    v[1] = (uint32_t)(uintptr_t)stub_for(X_ADDREF);
    v[2] = (uint32_t)(uintptr_t)stub_for(X_RELEASE);
    v[3] = (uint32_t)(uintptr_t)stub_for(X_RESET);
    v[4] = (uint32_t)(uintptr_t)stub_for(X_PRESENT);
    v[12] = (uint32_t)(uintptr_t)stub_for(X_SETTEXTURE);
    v[16] = (uint32_t)(uintptr_t)stub_for(X_SETSAMPLERSTATE);
    v[28] = (uint32_t)(uintptr_t)stub_for(X_DRAWPRIMITIVE);
    v[29] = (uint32_t)(uintptr_t)stub_for(X_DRAWINDEXEDPRIMITIVE);
    v[30] = (uint32_t)(uintptr_t)stub_for(X_DRAWPRIMITIVEUP);
    v[31] = (uint32_t)(uintptr_t)stub_for(X_DRAWINDEXEDPRIMITIVEUP);
    v[37] = (uint32_t)(uintptr_t)stub_for(X_SETFVF);
    v[39] = (uint32_t)(uintptr_t)stub_for(X_SETVERTEXSHADER);
    v[41] = (uint32_t)(uintptr_t)stub_for(X_SETVERTEXSHADERCONSTANTF);
    v[47] = (uint32_t)(uintptr_t)stub_for(X_SETSTREAMSOURCE);
    v[51] = (uint32_t)(uintptr_t)stub_for(X_SETINDICES);
    v[54] = (uint32_t)(uintptr_t)stub_for(X_SETPIXELSHADER);
    v[56] = (uint32_t)(uintptr_t)stub_for(X_SETPIXELSHADERCONSTANTF);
    v[81] = (uint32_t)(uintptr_t)stub_for(X_CREATETEXTURE);
    v[84] = (uint32_t)(uintptr_t)stub_for(X_CREATEVERTEXBUFFER);
    v[85] = (uint32_t)(uintptr_t)stub_for(X_CREATEINDEXBUFFER);
    v[86] = (uint32_t)(uintptr_t)stub_for(X_CREATERENDERTARGET);
    v[87] = (uint32_t)(uintptr_t)stub_for(X_NOP);
    v[90] = (uint32_t)(uintptr_t)stub_for(X_NOP);
    v[95] = (uint32_t)(uintptr_t)stub_for(X_SETRENDERTARGET);
    v[96] = (uint32_t)(uintptr_t)stub_for(X_GETRENDERTARGET);
    v[97] = (uint32_t)(uintptr_t)stub_for(X_SETDEPTHSTENCILSURFACE);
    v[98] = (uint32_t)(uintptr_t)stub_for(X_GETDEPTHSTENCILSURFACE);
    v[99] = (uint32_t)(uintptr_t)stub_for(X_BEGINSCENE);
    v[100] = (uint32_t)(uintptr_t)stub_for(X_ENDSCENE);
    v[101] = (uint32_t)(uintptr_t)stub_for(X_CLEAR);
    v[102] = (uint32_t)(uintptr_t)stub_for(X_SETTRANSFORM);
    v[103] = (uint32_t)(uintptr_t)stub_for(X_GETTRANSFORM);
    v[105] = (uint32_t)(uintptr_t)stub_for(X_SETVIEWPORT);
    v[106] = (uint32_t)(uintptr_t)stub_for(X_GETVIEWPORT);
    v[115] = (uint32_t)(uintptr_t)stub_for(X_SETRENDERSTATE);
    v[116] = (uint32_t)(uintptr_t)stub_for(X_GETRENDERSTATE);
    v[121] = (uint32_t)(uintptr_t)stub_for(X_GETDEVICECAPS);
    v[122] = (uint32_t)(uintptr_t)stub_for(X_GETDISPLAYMODE);
    v[123] = (uint32_t)(uintptr_t)stub_for(X_NOP);
    v[127] = (uint32_t)(uintptr_t)stub_for(X_SETGAMMARAMP);
    if (devout) *(uint32_t *)(uintptr_t)devout = dev;
    return 0;
}

int32_t d9_Present(int32_t o, int32_t a, int32_t b, int32_t c, int32_t d) {
    (void)o; (void)a; (void)b; (void)c; (void)d;
    if (n_present++ < 3 || (n_present % 100) == 0)
        w32_log("D3D9 Present #%u (%dx%d)", (unsigned)n_present, cur_w, cur_h);
    return 0;
}
int32_t d9_Clear(int32_t o, int32_t a, int32_t b, int32_t c, int32_t color, int32_t z, int32_t stencil) {
    (void)o; (void)a; (void)b; (void)c; (void)color; (void)z; (void)stencil;
    n_clear++;
    return 0;
}
int32_t d9_BeginScene(int32_t o) { (void)o; n_scene++; return 0; }
int32_t d9_EndScene(int32_t o) { (void)o; return 0; }
int32_t d9_SetRenderState(int32_t o, int32_t state, int32_t value) { (void)o; (void)state; (void)value; return 0; }
int32_t d9_GetRenderState(int32_t o, int32_t state, int32_t out) { (void)o; (void)state; if (out) *(uint32_t *)(uintptr_t)out = 0; return 0; }
int32_t d9_SetSamplerState(int32_t o, int32_t stage, int32_t state, int32_t value) { (void)o; (void)stage; (void)state; (void)value; return 0; }
int32_t d9_SetTexture(int32_t o, int32_t stage, int32_t tex) { (void)o; (void)stage; (void)tex; return 0; }
int32_t d9_SetTransform(int32_t o, int32_t kind, int32_t m) { (void)o; (void)kind; (void)m; return 0; }
int32_t d9_GetTransform(int32_t o, int32_t kind, int32_t out) {
    (void)o; (void)kind;
    if (out) { float *f = (float *)(uintptr_t)out;
               memset(f, 0, 64); f[0] = f[5] = f[10] = f[15] = 1.0f; }
    return 0;
}
int32_t d9_SetViewport(int32_t o, int32_t vp) { (void)o; (void)vp; return 0; }
int32_t d9_GetViewport(int32_t o, int32_t vp) {
    (void)o;
    if (vp) { uint32_t *p = (uint32_t *)(uintptr_t)vp; p[0] = 0; p[1] = 0;
              p[2] = (uint32_t)cur_w; p[3] = (uint32_t)cur_h; p[4] = 0; p[5] = 1; }
    return 0;
}
int32_t d9_DrawPrimitive(int32_t o, int32_t pt, int32_t start, int32_t count) {
    (void)o; (void)pt; (void)start; (void)count; n_draw++; return 0;
}
int32_t d9_DrawIndexedPrimitive(int32_t o, int32_t pt, int32_t bv, int32_t minv, int32_t nv, int32_t start, int32_t count) {
    (void)o; (void)pt; (void)bv; (void)minv; (void)nv; (void)start; (void)count; n_draw++; return 0;
}
int32_t d9_DrawPrimitiveUP(int32_t o, int32_t pt, int32_t count, int32_t data, int32_t stride) {
    (void)o; (void)pt; (void)count; (void)data; (void)stride; n_draw++; return 0;
}
int32_t d9_DrawIndexedPrimitiveUP(int32_t o, int32_t pt, int32_t minv, int32_t nv, int32_t count, int32_t idx,
                                  int32_t fmt, int32_t data, int32_t stride) {
    (void)o;(void)pt;(void)minv;(void)nv;(void)count;(void)idx;(void)fmt;(void)data;(void)stride; n_draw++; return 0;
}
int32_t d9_CreateTexture(int32_t o, int32_t w, int32_t h, int32_t levels, int32_t usage, int32_t fmt,
                         int32_t pool, int32_t out) {
    (void)o; (void)levels; (void)usage; (void)fmt; (void)pool;
    uint32_t t = mk_object(20, 0, 0, X_NOP);
    uint32_t *tv = (uint32_t *)(uintptr_t)(t + 4);
    for (int i = 0; i < 3; i++) tv[i] = (uint32_t)(uintptr_t)stub_for(X_QUERYINTERFACE + i);
    tv[17] = (uint32_t)(uintptr_t)stub_for(X_TEX_LOCKRECT);
    tv[18] = (uint32_t)(uintptr_t)stub_for(X_TEX_UNLOCKRECT);
    uint32_t *props = (uint32_t *)(uintptr_t)w32_guest_alloc(16);
    props[0] = (uint32_t)w; props[1] = (uint32_t)h;
    *(uint32_t *)(uintptr_t)(t + 0) = t + 4;   /* vtable */
    if (out) *(uint32_t *)(uintptr_t)out = t;
    return 0;
}
int32_t d9_tex_LockRect(int32_t o, int32_t level, int32_t rect, int32_t out, int32_t flags) {
    (void)o; (void)level; (void)rect; (void)flags;
    if (out) {
        uint32_t *p = (uint32_t *)(uintptr_t)out;
        p[0] = 0; p[1] = 0; p[2] = 256; p[3] = 256;   /* fake pitch/lines */
        p[4] = w32_guest_alloc(256 * 256 * 4);
    }
    return 0;
}
int32_t d9_tex_UnlockRect(int32_t o, int32_t l) { (void)o; (void)l; return 0; }

int32_t d9_CreateVertexBuffer(int32_t o, int32_t len, int32_t usage, int32_t fvf, int32_t pool, int32_t out) {
    (void)o; (void)usage; (void)fvf; (void)pool;
    uint32_t b = mk_object(16, 0, 0, X_NOP);
    uint32_t *bv = (uint32_t *)(uintptr_t)(b + 4);
    for (int i = 0; i < 3; i++) bv[i] = (uint32_t)(uintptr_t)stub_for(X_QUERYINTERFACE + i);
    bv[11] = (uint32_t)(uintptr_t)stub_for(X_BUF_LOCK);
    bv[12] = (uint32_t)(uintptr_t)stub_for(X_BUF_UNLOCK);
    uint32_t store = w32_guest_alloc((uint32_t)len);
    *(uint32_t *)(uintptr_t)b = b + 4;
    *(uint32_t *)(uintptr_t)(b + 8) = store;
    if (out) *(uint32_t *)(uintptr_t)out = b;
    return 0;
}
int32_t d9_buf_Lock(int32_t o, int32_t off, int32_t size, int32_t out, int32_t flags) {
    (void)size; (void)flags;
    uint32_t store = *(uint32_t *)(uintptr_t)(o + 8);
    if (out) *(uint32_t *)(uintptr_t)out = store + (uint32_t)off;
    return 0;
}
int32_t d9_buf_Unlock(int32_t o) { (void)o; return 0; }

int32_t d9_CreateIndexBuffer(int32_t o, int32_t len, int32_t usage, int32_t fmt, int32_t pool, int32_t out) { return d9_CreateVertexBuffer(o, len, usage, fmt, pool, out); }
int32_t d9_CreateVertexShader(int32_t o, int32_t func, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)out = (uint32_t)w32_guest_alloc(4);
    return 0;
}
int32_t d9_CreatePixelShader(int32_t o, int32_t func, int32_t out) { return d9_CreateVertexShader(o, func, out); }
int32_t d9_SetStreamSource(int32_t o, int32_t s, int32_t buf, int32_t off, int32_t stride) { (void)o;(void)s;(void)buf;(void)off;(void)stride; return 0; }
int32_t d9_SetIndices(int32_t o, int32_t ib) { (void)o; (void)ib; return 0; }
int32_t d9_SetFVF(int32_t o, int32_t fvf) { (void)o; (void)fvf; return 0; }
int32_t d9_SetVertexShader(int32_t o, int32_t s) { (void)o; (void)s; return 0; }
int32_t d9_SetPixelShader(int32_t o, int32_t s) { (void)o; (void)s; return 0; }
int32_t d9_SetVertexShaderConstantF(int32_t o, int32_t r, int32_t d, int32_t n) { (void)o;(void)r;(void)d;(void)n; return 0; }
int32_t d9_SetPixelShaderConstantF(int32_t o, int32_t r, int32_t d, int32_t n) { (void)o;(void)r;(void)d;(void)n; return 0; }
int32_t d9_Reset(int32_t o, int32_t params) {
    (void)o;
    if (params) { cur_w = (int)*(uint32_t *)(uintptr_t)(params + 8); cur_h = (int)*(uint32_t *)(uintptr_t)(params + 12); }
    w32_log("D3D9 Reset -> %dx%d", cur_w, cur_h);
    return 0;
}
int32_t d9_SetRenderTarget(int32_t o, int32_t idx, int32_t surf) { (void)o;(void)idx;(void)surf; return 0; }
int32_t d9_GetRenderTarget(int32_t o, int32_t idx, int32_t out) { (void)o;(void)idx; if (out) *(uint32_t *)(uintptr_t)out = 0; return 0; }
int32_t d9_SetDepthStencilSurface(int32_t o, int32_t s) { (void)o; (void)s; return 0; }
int32_t d9_GetDepthStencilSurface(int32_t o, int32_t out) { (void)o; if (out) *(uint32_t *)(uintptr_t)out = 0; return 0; }
int32_t d9_CreateRenderTarget(int32_t o, int32_t w, int32_t h, int32_t fmt, int32_t ms, int32_t msq, int32_t lock, int32_t out) {
    (void)o;(void)fmt;(void)ms;(void)msq;(void)lock;
    uint32_t s = mk_object(4, 0, 0, X_NOP);
    *(uint32_t *)(uintptr_t)s = s + 4;
    if (out) *(uint32_t *)(uintptr_t)out = s;
    (void)w; (void)h;
    return 0;
}
int32_t d9_SetGammaRamp(int32_t o, int32_t flags, int32_t r) { (void)o;(void)flags;(void)r; return 0; }
int32_t d9_nop(void) { return 0; }

/* ---- the D3D9 object (IDirect3D9) ---- */
int32_t Direct3DCreate9(int32_t sdk) {
    (void)sdk;
    uint32_t o = mk_object(32, 0, 0, X_NOP);
    uint32_t *v = (uint32_t *)(uintptr_t)(*(uint32_t *)(uintptr_t)o);
    v[0] = (uint32_t)(uintptr_t)stub_for(X_QUERYINTERFACE);
    v[1] = (uint32_t)(uintptr_t)stub_for(X_ADDREF);
    v[2] = (uint32_t)(uintptr_t)stub_for(X_RELEASE);
    v[4] = (uint32_t)(uintptr_t)stub_for(X_GETADAPTERCOUNT);
    v[5] = (uint32_t)(uintptr_t)stub_for(X_GETADAPTERIDENTIFIER);
    v[6] = (uint32_t)(uintptr_t)stub_for(X_CHECKDEVICETYPE);
    v[7] = (uint32_t)(uintptr_t)stub_for(X_GETDEVICECAPS);
    v[9] = (uint32_t)(uintptr_t)stub_for(X_GETDISPLAYMODE);
    v[16] = (uint32_t)(uintptr_t)stub_for(X_CREATEDEVICE);
    w32_log("D3D9 Direct3DCreate9 -> %#x", o);
    return (int32_t)o;
}


