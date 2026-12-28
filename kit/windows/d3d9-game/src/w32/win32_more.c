/* win32_more.c - remaining boot-path API surface: GDI32, GDI+, OLE32/OLEAUT32, VERSION, SHELL32, ADVAPI32, misc. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "w32.h"
#include "d9_slots.h"

extern __thread volatile uint32_t eax, esp;
extern const int w32_extra_base;
extern const uint32_t w32_thunk_tab[];
uint32_t w32_guest_alloc(uint32_t n);
uint32_t w32_w2u_buf(uint32_t wsrc, char *dst, uint32_t cap);
uint32_t w32_u2w_buf(const char *src, uint32_t wdst, uint32_t wcap);
void w32_path_a(uint32_t g, char *out, size_t cap);
void w32_path_w(uint32_t g, char *out, size_t cap);
void w32_a2u(uint32_t asrc, char *dst, size_t cap);
int w32_ht_add(void *obj, int kind);
int32_t RegOpenKeyExA(int32_t, int32_t, int32_t, int32_t, int32_t);
int32_t RegQueryValueExA(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);
int32_t RegCloseKey(int32_t);

static uint32_t stub_for(int slot) {
    return W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)(w32_extra_base + slot);
}
static uint32_t mk_com(int nslots) {
    if (nslots < 4) nslots = 4;
    uint32_t p = w32_guest_alloc((uint32_t)(4 + 4 * nslots));
    uint32_t vt = p + 4;
    for (int i = 0; i < nslots; i++) *(uint32_t *)(uintptr_t)(vt + 4 * i) = stub_for(X__NOP0);
    *(uint32_t *)(uintptr_t)(vt + 0) = stub_for(X_QUERYINTERFACE);
    *(uint32_t *)(uintptr_t)(vt + 4) = stub_for(X_ADDREF);
    *(uint32_t *)(uintptr_t)(vt + 8) = stub_for(X_RELEASE);
    *(uint32_t *)(uintptr_t)p = vt;
    return p;
}

/* ---- GDI32 ---- */
static uint32_t fake_dc = 0x710, fake_obj = 0x720;
int32_t GetStockObject(int32_t i) { return 0x600 + (i & 0xff); }
int32_t SelectObject(int32_t dc, int32_t obj) { (void)dc; (void)obj; return (int32_t)fake_obj; }
int32_t DeleteObject(int32_t obj) { (void)obj; return 1; }
int32_t CreateCompatibleDC(int32_t dc) { (void)dc; return (int32_t)fake_dc; }
int32_t DeleteDC(int32_t dc) { (void)dc; return 1; }
int32_t CreateDCA(int32_t driver, int32_t device, int32_t out, int32_t init) {
    (void)driver; (void)device; (void)out; (void)init;
    return (int32_t)fake_dc;
}
int32_t ExtEscape(int32_t dc, int32_t esc, int32_t insz, int32_t inb, int32_t outsz, int32_t outb) {
    (void)dc; (void)esc; (void)insz; (void)inb; (void)outsz; (void)outb;
    return 0;
}
int32_t D3DKMTEscape(int32_t p) { (void)p; return (int32_t)0xC0000001u; }          /* STATUS_UNSUCCESSFUL */
int32_t D3DKMTOpenAdapterFromHdc(int32_t p) { (void)p; return (int32_t)0xC0000001u; }
int32_t CreateSolidBrush(int32_t color) { (void)color; return (int32_t)fake_obj; }

/* ---- OLE32 / OLEAUT32 ---- */
int32_t CreateStreamOnHGlobal(int32_t hglobal, int32_t del, int32_t out) {
    uint32_t obj = mk_com(16);
    *(uint32_t *)(uintptr_t)(obj + 8) = (uint32_t)hglobal;
    *(uint32_t *)(uintptr_t)(obj + 12) = (uint32_t)del;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = obj;
    if (getenv("W32_TRACE")) w32_log("CreateStreamOnHGlobal(%#x) -> %#x", hglobal, obj);
    return 0;
}
int32_t CoInitializeEx(int32_t reserved, int32_t coinit) { (void)reserved; (void)coinit; return 0; }
int32_t CoInitialize(int32_t reserved) { (void)reserved; return 0; }
int32_t CoUninitialize(void) { return 0; }
int32_t CoTaskMemAlloc(int32_t size) { return (int32_t)w32_guest_alloc((uint32_t)(size > 0 ? size : 1)); }
int32_t CoTaskMemFree(int32_t p) { (void)p; return 0; }

/* ---- DxDiag provider/container COM shims (for systemdetection's DirectX detection) ----
 * Object layout: [0]=vtable ptr, [4]=kind (1 provider, 2 container), [8]=subkind
 * (1 root, 2 DxDiag_SystemInfo, 3 DxDiag_DisplayDevices, 4 DisplayDevice0).
 * Variant layout: vt at +0, value at +8 (VT_UI4=19, VT_BSTR=8). */
static uint32_t g_dxd_prov_vt, g_dxd_cont_vt;
static uint32_t g_dxd_root_obj;

static int dxx_wstr_eq(uint32_t pw, const char *ascii) {
    if (!pw) return 0;
    const uint16_t *w = (const uint16_t *)(uintptr_t)pw;
    for (; *ascii; ascii++, w++) {
        uint16_t c = *w;
        if (c >= 'A' && c <= 'Z') c = (uint16_t)(c + 32);
        char a = *ascii;
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (c != (uint8_t)a) return 0;
    }
    return *w == 0;
}
static uint32_t dxx_gwstr(const char *s) {
    size_t n = strlen(s) + 1;
    uint32_t p = w32_guest_alloc((uint32_t)(2 * n));
    uint16_t *w = (uint16_t *)(uintptr_t)p;
    for (size_t i = 0; i < n; i++) w[i] = (uint8_t)s[i];
    return p;
}
static uint32_t dxx_mk_obj(uint32_t kind, uint32_t subkind, uint32_t vt) {
    uint32_t p = w32_guest_alloc(16);
    *(uint32_t *)(uintptr_t)(p + 0) = vt;
    *(uint32_t *)(uintptr_t)(p + 4) = kind;
    *(uint32_t *)(uintptr_t)(p + 8) = subkind;
    *(uint32_t *)(uintptr_t)(p + 12) = 0;
    return p;
}
int32_t dxx_QueryInterface(int32_t o, int32_t riid, int32_t out) {
    (void)riid;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = (uint32_t)o;
    return 0;
}
int32_t dxx_AddRef(int32_t o) { (void)o; return 1; }
int32_t dxx_Release(int32_t o) { (void)o; return 0; }
static uint32_t dxx_prov_vt(void) {
    if (!g_dxd_prov_vt) {
        uint32_t vt = w32_guest_alloc(4 * 8);
        uint32_t *v = (uint32_t *)(uintptr_t)vt;
        for (int i = 0; i < 8; i++) v[i] = stub_for(X__NOP0);
        v[0] = stub_for(X__QUERYINTERFACE);
        v[1] = stub_for(X__ADDREF);
        v[2] = stub_for(X__RELEASE);
        v[3] = stub_for(X__INITPROVIDER);
        v[4] = stub_for(X__GETROOT);
        g_dxd_prov_vt = vt;
    }
    return g_dxd_prov_vt;
}
static uint32_t dxx_cont_vt(void) {
    if (!g_dxd_cont_vt) {
        uint32_t vt = w32_guest_alloc(4 * 12);
        uint32_t *v = (uint32_t *)(uintptr_t)vt;
        for (int i = 0; i < 12; i++) v[i] = stub_for(X__NOP0);
        v[0] = stub_for(X__QUERYINTERFACE);
        v[1] = stub_for(X__ADDREF);
        v[2] = stub_for(X__RELEASE);
        v[5] = stub_for(X__GETCHILD);
        v[8] = stub_for(X__GETPROP);
        g_dxd_cont_vt = vt;
    }
    return g_dxd_cont_vt;
}
static uint32_t dxx_mk_cont(uint32_t subkind) {
    return dxx_mk_obj(2, subkind, dxx_cont_vt());
}
int32_t dxx_InitProvider(int32_t o, int32_t params) { (void)o; (void)params; return 0; }
int32_t dxx_GetRoot(int32_t o, int32_t out) {
    (void)o;
    if (!g_dxd_root_obj) g_dxd_root_obj = dxx_mk_cont(1);
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = g_dxd_root_obj;
    return 0;
}
int32_t dxx_GetChild(int32_t o, int32_t nameW, int32_t out) {
    if (!o) return 0x80004005;
    uint32_t kind = *(uint32_t *)(uintptr_t)((uint32_t)o + 4);
    uint32_t sub = *(uint32_t *)(uintptr_t)((uint32_t)o + 8);
    if (kind != 2) return 0x80004005;
    if (sub == 1) {
        if (dxx_wstr_eq((uint32_t)nameW, "DxDiag_SystemInfo")) {
            if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = dxx_mk_cont(2);
            return 0;
        }
        if (dxx_wstr_eq((uint32_t)nameW, "DxDiag_DisplayDevices")) {
            if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = dxx_mk_cont(3);
            return 0;
        }
    } else if (sub == 3) {
        if (dxx_wstr_eq((uint32_t)nameW, "0")) {
            if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = dxx_mk_cont(4);
            return 0;
        }
    }
    return 0x80004005;
}
static void dxx_v_u32(int32_t var, uint32_t val) {
    uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)var;
    memset(p, 0, 16);
    *(uint16_t *)p = 19; /* VT_UI4 */
    *(uint32_t *)(p + 8) = val;
}
static void dxx_v_bstr(int32_t var, const char *s) {
    uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)var;
    memset(p, 0, 16);
    *(uint16_t *)p = 8; /* VT_BSTR */
    *(uint32_t *)(p + 8) = dxx_gwstr(s);
}
int32_t dxx_GetProp(int32_t o, int32_t nameW, int32_t var) {
    if (!o || !var) return 0x80004005;
    uint32_t kind = *(uint32_t *)(uintptr_t)((uint32_t)o + 4);
    uint32_t sub = *(uint32_t *)(uintptr_t)((uint32_t)o + 8);
    if (kind != 2) return 0x80004005;
    if (sub == 2) { /* DxDiag_SystemInfo */
        if (dxx_wstr_eq((uint32_t)nameW, "dwDirectXVersionMajor")) { dxx_v_u32(var, 10); return 0; }
        if (dxx_wstr_eq((uint32_t)nameW, "dwDirectXVersionMinor")) { dxx_v_u32(var, 1); return 0; }
        if (dxx_wstr_eq((uint32_t)nameW, "szDirectXVersionLetter")) { dxx_v_bstr(var, "A"); return 0; }
    } else if (sub == 4) { /* DisplayDevice0 */
        if (dxx_wstr_eq((uint32_t)nameW, "dwWidth")) { dxx_v_u32(var, 1920); return 0; }
        if (dxx_wstr_eq((uint32_t)nameW, "dwHeight")) { dxx_v_u32(var, 1080); return 0; }
        if (dxx_wstr_eq((uint32_t)nameW, "dwBpp")) { dxx_v_u32(var, 32); return 0; }
        if (dxx_wstr_eq((uint32_t)nameW, "dwRefreshRate")) { dxx_v_u32(var, 60); return 0; }
        if (dxx_wstr_eq((uint32_t)nameW, "szDisplayMemoryEnglish")) { dxx_v_bstr(var, "2048 MB"); return 0; }
        if (dxx_wstr_eq((uint32_t)nameW, "szDeviceName") ||
            dxx_wstr_eq((uint32_t)nameW, "szDescription") ||
            dxx_wstr_eq((uint32_t)nameW, "szAdapterName")) { dxx_v_bstr(var, "NVIDIA GeForce GTX 660"); return 0; }
        if (dxx_wstr_eq((uint32_t)nameW, "szChipType") ||
            dxx_wstr_eq((uint32_t)nameW, "szManufacturer")) { dxx_v_bstr(var, "NVIDIA"); return 0; }
    }
    return 0x80004005;
}
static int guid_is(int32_t g, const uint8_t b[16]) {
    return g && memcmp((const void *)(uintptr_t)(uint32_t)g, b, 16) == 0;
}
static void guid_fmt(int32_t g, char *out) {
    if (!g) { strcpy(out, "(null)"); return; }
    const uint8_t *b = (const uint8_t *)(uintptr_t)(uint32_t)g;
    sprintf(out, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
            b[3], b[2], b[1], b[0], b[5], b[4], b[7], b[6], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
}
uint32_t ws_Wsamk_enumerator(void);
uint32_t xa_XaCreate(void);
int32_t CoCreateInstance(int32_t clsid, int32_t outer, int32_t ctx, int32_t iid, int32_t out) {
    (void)outer; (void)ctx;
    /* CLSID_DxDiagProvider {a65b8071-3bfe-4213-9a5b-491da4461ca7} */
    static const uint8_t clsid_dxdiag[16] = {
        0x71, 0x80, 0x5b, 0xa6, 0xfe, 0x3b, 0x13, 0x42,
        0x9a, 0x5b, 0x49, 0x1d, 0xa4, 0x46, 0x1c, 0xa7
    };
    /* CLSID_MMDeviceEnumerator {bcde0395-e52f-467c-8e3d-c4579291692e} */
    static const uint8_t clsid_mmdev[16] = {
        0x95, 0x03, 0xde, 0xbc, 0x2f, 0xe5, 0x7c, 0x46,
        0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e
    };
    /* CLSID_XAudio2 {5a508685-a254-4fba-9b82-9a24b00306af} */
    static const uint8_t clsid_xaudio2[16] = {
        0x85, 0x86, 0x50, 0x5a, 0x54, 0xa2, 0xba, 0x4f,
        0x9b, 0x82, 0x9a, 0x24, 0xb0, 0x03, 0x06, 0xaf
    };
    /* CLSID_XAudio2Debug {db05ea35-0329-4d4b-a53a-6dead03d3852} */
    static const uint8_t clsid_xaudio2dbg[16] = {
        0x35, 0xea, 0x05, 0xdb, 0x29, 0x03, 0x4b, 0x4d,
        0xa5, 0x3a, 0x6d, 0xea, 0xd0, 0x3d, 0x38, 0x52
    };
    /* CLSID_WindowsParentalControls {9a5ea990-3034-4d6f-9128-01f3c61022bc} */
    static const uint8_t clsid_wpc[16] = {
        0x90, 0xa9, 0x5e, 0x9a, 0x34, 0x30, 0x6f, 0x4d,
        0x91, 0x28, 0x01, 0xf3, 0xc6, 0x10, 0x22, 0xbc
    };
    /* CLSID_DirectSound {47d4d946-62e8-11cf-93bc-444553540000}, CLSID_DirectSound8 {3901cc3f-84b5-4fa4-ba35-aa8172b8a09b} */
    static const uint8_t clsid_ds[16] = {0x46, 0xd9, 0xd4, 0x47, 0xe8, 0x62, 0xcf, 0x11, 0x93, 0xbc, 0x44, 0x45, 0x53, 0x54, 0, 0};
    static const uint8_t clsid_ds8[16] = {0x3f, 0xcc, 0x01, 0x39, 0xb5, 0x84, 0xa4, 0x4f, 0xba, 0x35, 0xaa, 0x81, 0x72, 0xb8, 0xa0, 0x9b};
    uint32_t o;
    if (guid_is(clsid, clsid_wpc)) {
        w32_log("CoCreateInstance(WindowsParentalControls) -> CLASS_E_CLASSNOTAVAILABLE");
        return (int32_t)0x80040111u;
    }
    if (guid_is(clsid, clsid_dxdiag)) {
        o = dxx_mk_obj(1, 0, dxx_prov_vt());
        if (getenv("W32_TRACE")) w32_log("CoCreateInstance(DxDiagProvider) -> %#x", o);
    } else if (guid_is(clsid, clsid_ds) || guid_is(clsid, clsid_ds8)) {
        int32_t DirectSoundCreate(int32_t guid, int32_t out, int32_t outer);
        return DirectSoundCreate(0, out, 0);                 /* OpenAL32.dll (Creative, 2004) creates it this way */
    } else if (guid_is(clsid, clsid_mmdev)) {
        o = ws_Wsamk_enumerator();
        w32_log("CoCreateInstance(MMDeviceEnumerator) -> %#x", o);
    } else if (guid_is(clsid, clsid_xaudio2) || guid_is(clsid, clsid_xaudio2dbg)) {
        o = xa_XaCreate();
    } else {
        char cs[40], is[40];
        guid_fmt(clsid, cs); guid_fmt(iid, is);
        /* as on a PC without that class: a made-up object has methods with the wrong argument counts and corrupts the caller's stack */
        w32_log("CoCreateInstance(unknown clsid %s iid %s) -> class not registered", cs, is);
        if (!getenv("W32_FAKE_COM")) { if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0; return (int32_t)0x80040154; }
        o = mk_com(32);
    }
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = o;
    return 0;
}
int32_t CoSetProxyBlanket(int32_t proxy, int32_t authn, int32_t authz, int32_t princ, int32_t authlvl,
                          int32_t implevel, int32_t authinfo, int32_t caps) {
    (void)proxy;(void)authn;(void)authz;(void)princ;(void)authlvl;(void)implevel;(void)authinfo;(void)caps;
    return 0;
}
int32_t SysAllocString(int32_t wsrc) {
    uint32_t n = 0;
    if (wsrc) while (*(const uint16_t *)(uintptr_t)(uint32_t)(wsrc + 2 * n)) n++;
    uint32_t p = w32_guest_alloc(4 + 2 * (n + 1));
    *(uint32_t *)(uintptr_t)p = 2 * n;
    if (wsrc) memcpy((void *)(uintptr_t)(p + 4), (const void *)(uintptr_t)(uint32_t)wsrc, 2 * n);
    *(uint16_t *)(uintptr_t)(p + 4 + 2 * n) = 0;
    return (int32_t)(p + 4);
}
int32_t SysFreeString(int32_t bstr) { (void)bstr; return 0; }
int32_t VariantInit(int32_t v) { if (v) memset((void *)(uintptr_t)(uint32_t)v, 0, 16); return 0; }
int32_t VariantClear(int32_t v) { if (v) memset((void *)(uintptr_t)(uint32_t)v, 0, 16); return 0; }

/* ---- GDI+ ---- */
static uint32_t fake_token = 0x12345678;
int32_t GdiplusStartup(int32_t token, int32_t input, int32_t output) {
    (void)input; (void)output;
    if (token) *(uint32_t *)(uintptr_t)(uint32_t)token = fake_token;
    return 0; /* Ok */
}
int32_t GdiplusShutdown(int32_t token) { (void)token; return 0; }
int32_t GdipAlloc(int32_t size) { return (int32_t)w32_guest_alloc((uint32_t)(size > 0 ? size : 1)); }
int32_t GdipFree(int32_t p) { (void)p; return 0; }
int32_t GdipCreateBitmapFromStream(int32_t stream, int32_t out) {
    (void)stream;
    uint32_t b = w32_guest_alloc(32);
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = b;
    return 0;
}
int32_t GdipCreateBitmapFromStreamICM(int32_t stream, int32_t out) { return GdipCreateBitmapFromStream(stream, out); }
int32_t GdipDisposeImage(int32_t img) { (void)img; return 0; }
int32_t GdipCloneImage(int32_t img, int32_t out) {
    uint32_t b = w32_guest_alloc(32);
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = b;
    (void)img; return 0;
}
int32_t GdipCreateHBITMAPFromBitmap(int32_t bmp, int32_t out, int32_t bg) {
    (void)bmp; (void)bg;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0x730;
    return 0;
}

/* ---- VERSION ---- */
int32_t GetFileVersionInfoSizeA(int32_t file, int32_t handle) {
    (void)file;
    if (handle) *(uint32_t *)(uintptr_t)(uint32_t)handle = 0;
    return 512;
}
int32_t GetFileVersionInfoA(int32_t file, int32_t handle, int32_t len, int32_t data) {
    (void)file; (void)handle;
    if (data && len >= 52) {
        uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)data;
        memset(p, 0, (size_t)(len > 512 ? 512 : len));
        /* minimal VS_FIXEDFILEINFO at offset 40 */
        uint32_t *f = (uint32_t *)(uintptr_t)(uint32_t)(data + 40);
        f[0] = 0xFEEF04BD; f[1] = 0x00010000;
        f[2] = 0x00010000; f[3] = 0x00010000;  /* file version 1.0.0.1 */
        f[4] = 0x00010000; f[5] = 0x00010000;
    }
    return 1;
}
int32_t VerQueryValueA(int32_t block, int32_t sub, int32_t out, int32_t len) {
    uint32_t version_ptr = (uint32_t)block + 40;
    (void)sub;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = version_ptr;
    if (len) *(uint32_t *)(uintptr_t)(uint32_t)len = 52;
    return 1;
}

/* ---- SHELL32 ---- */
int32_t SHGetFolderPathW(int32_t hwnd, int32_t csidl, int32_t token, int32_t flags, int32_t path) {
    (void)hwnd; (void)csidl; (void)token; (void)flags;
    char d[512];
    snprintf(d, sizeof d, "%s", "/tmp/");
    w32_u2w_buf(d, (uint32_t)path, 260);
    return 0;
}
int32_t ShellExecuteA(int32_t hwnd, int32_t op, int32_t file, int32_t params, int32_t dir, int32_t show) {
    (void)hwnd; (void)op; (void)file; (void)params; (void)dir; (void)show;
    return 32;
}

/* ---- ADVAPI32 ---- */
int32_t RegisterEventSourceA(int32_t server, int32_t source) { (void)server; (void)source; return w32_ht_add((void *)(uintptr_t)6, 30); }
int32_t DeregisterEventSource(int32_t h) { (void)h; return 1; }
int32_t ReportEventA(int32_t h, int32_t type, int32_t cat, int32_t id, int32_t sid, int32_t nstr, int32_t dsize,
                     int32_t strs, int32_t raw) {
    (void)h;(void)type;(void)cat;(void)id;(void)sid;(void)nstr;(void)dsize;(void)strs;(void)raw;
    return 1;
}

/* ---- PSAPI / IPHLPAPI / WININET ---- */
int32_t GetPerformanceInfo(int32_t info, int32_t size) {
    if (info) memset((void *)(uintptr_t)(uint32_t)info, 0, (size_t)size);
    return 1;
}
int32_t GetAdaptersAddresses(int32_t family, int32_t flags, int32_t reserved, int32_t addrs, int32_t size) {
    (void)family;(void)flags;(void)reserved;(void)addrs;
    if (size) *(uint32_t *)(uintptr_t)(uint32_t)size = 0;
    return 232; /* ERROR_NO_DATA */
}
int32_t GetAdaptersInfo(int32_t info, int32_t size) { (void)info; if (size) *(uint32_t *)(uintptr_t)(uint32_t)size = 0; return 111; }
int32_t GetIfEntry(int32_t row) { (void)row; return 1168; }
int32_t GetBestInterface(int32_t dest, int32_t out) { (void)dest; if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 1; return 0; }
int32_t GetBestRoute(int32_t dest, int32_t src, int32_t out) { (void)dest;(void)src; if (out) memset((void *)(uintptr_t)(uint32_t)out, 0, 24); return 0; }
int32_t GetBestInterfaceEx(int32_t dest, int32_t out) { (void)dest; if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 1; return 0; }
int32_t GetIpAddrTable(int32_t table, int32_t size, int32_t order) { (void)table;(void)order; if (size) *(uint32_t *)(uintptr_t)(uint32_t)size = 0; return 122; }
int32_t InternetSetCookieExA(int32_t url, int32_t name, int32_t data, int32_t flags, int32_t cookie) {
    (void)url;(void)name;(void)data;(void)flags;(void)cookie; return 0;
}
int32_t InternetGetCookieExA(int32_t url, int32_t name, int32_t data, int32_t size, int32_t flags, int32_t res) {
    (void)url;(void)name;(void)data;(void)flags;(void)res;
    if (size) *(uint32_t *)(uintptr_t)(uint32_t)size = 0;
    return 0;
}

/* ---- XINPUT / DINPUT8 ---- */
int32_t XInputGetState(int32_t idx, int32_t state) { (void)idx; if (state) memset((void *)(uintptr_t)(uint32_t)state, 0, 16); return 1167; }
int32_t XInputSetState(int32_t idx, int32_t vib) { (void)idx; (void)vib; return 1167; }
/* ---- wsprintfA: simple user32 cdecl varargs ---- */
int32_t wsprintfA(int32_t out, int32_t fmt, int32_t a2, int32_t a3, int32_t a4, int32_t a5, int32_t a6,
                  int32_t a7, int32_t a8, int32_t a9, int32_t a10, int32_t a11) {
    const char *f = (const char *)(uintptr_t)(uint32_t)fmt;
    char *o = (char *)(uintptr_t)(uint32_t)out;
    int32_t av[10] = { a2, a3, a4, a5, a6, a7, a8, a9, a10, a11 };
    int ai = 0;
    char *w = o;
    while (*f) {
        if (*f != '%') { *w++ = *f++; continue; }
        f++;
        if (*f == '%') { *w++ = '%'; f++; continue; }
        while (*f && strchr("-+ #0.123456789l", *f)) f++;
        int32_t v = ai < 10 ? av[ai++] : 0;
        if (*f == 's') { const char *s = v ? (const char *)(uintptr_t)(uint32_t)v : "(null)"; while (*s) *w++ = *s++; }
        else if (*f == 'c') { *w++ = (char)v; }
        else if (*f == 'x' || *f == 'X') { w += sprintf(w, *f == 'x' ? "%x" : "%X", (unsigned)v); }
        else if (*f == 'p') { w += sprintf(w, "%08X", (unsigned)v); }
        else if (*f == 'u') { w += sprintf(w, "%u", (unsigned)v); }
        else if (*f == 'd' || *f == 'i') { w += sprintf(w, "%d", (int)v); }
        else { *w++ = '%'; if (*f) *w++ = *f; }
        if (*f) f++;
    }
    *w = 0;
    return (int32_t)(w - o);
}
