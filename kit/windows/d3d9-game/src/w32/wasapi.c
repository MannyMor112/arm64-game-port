/* wasapi.c - minimal WASAPI (MMDeviceEnumerator) COM stubs for CryEngine's CoreAudio session setup.
 *
 * The engine calls CoCreateInstance(CLSID_MMDeviceEnumerator, IID_IMMDeviceEnumerator), then walks
 * GetDefaultAudioEndpoint -> IMMDevice::Activate(IAudioSessionManager) -> GetAudioSessionControl ->
 * RegisterAudioSessionNotification (an IAudioSessionEvents callback), and may also query simple volume and
 * IAudioClient. Every COM method is stdcall, so each vtable slot must point at a generated thunk whose arity
 * (arguments incl. `this`) matches the real Windows interface method. */
#include <stdint.h>
#include <string.h>

#include "w32.h"
#include "d9_slots.h"

extern const int w32_extra_base;
uint32_t w32_guest_alloc(uint32_t n);

static uint32_t stub_for(int slot) {
    return W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)(w32_extra_base + slot);
}

/* object header: [0]=vtable, [4]=kind, [8]=state/notify obj */
enum { WS_ENUM = 1, WS_DEVICE, WS_COLL, WS_SESSMGR, WS_SESSCTRL, WS_VOLUME, WS_CLIENT, WS_RENDER, WS_STORE };
static uint32_t ws_Wsamk_obj(uint32_t vt, uint32_t kind) {
    uint32_t p = w32_guest_alloc(16);
    uint32_t *q = (uint32_t *)(uintptr_t)p;
    q[0] = vt; q[1] = kind; q[2] = 0; q[3] = 0;
    return p;
}
static uint32_t ws_Wsamk_vt(int n, const int *slots, int mask_n, const int *mask) {
    uint32_t vt = w32_guest_alloc((uint32_t)(4 * n));
    uint32_t *v = (uint32_t *)(uintptr_t)vt;
    for (int i = 0; i < n; i++) v[i] = stub_for(X__NOP0);
    v[0] = stub_for(X_WSAQI); v[1] = stub_for(X_WSAADDREF); v[2] = stub_for(X_WSARELEASE);
    for (int i = 0; i < n && i < mask_n; i++)
        if (mask[i] >= 0 && slots[i] >= 0) v[i] = stub_for(slots[i]);
    return vt;
}
static uint32_t ws_Wsawstr(const char *s) {
    size_t n = strlen(s);
    uint32_t p = w32_guest_alloc(4 + (uint32_t)(2 * (n + 1)));
    *(uint32_t *)(uintptr_t)p = (uint32_t)(2 * n);
    uint16_t *w = (uint16_t *)(uintptr_t)(p + 4);
    for (size_t i = 0; i <= n; i++) w[i] = (uint16_t)(unsigned char)s[i];
    return p + 4;
}

/* ---- IUnknown ---- */
int32_t ws_WsaQI(int32_t o, int32_t riid, int32_t out) { (void)riid; if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = (uint32_t)o; return 0; }
int32_t ws_WsaAddRef(int32_t o) { (void)o; return 1; }
int32_t ws_WsaRelease(int32_t o) { (void)o; return 0; }

/* ---- objects ---- */
static uint32_t ws_Wsaenum_vt, ws_Wsadev_vt, ws_Wsacoll_vt, ws_Wsamgr_vt, ws_Wsactl_vt, ws_Wsavol_vt, ws_Wsacli_vt, ws_Wsaren_vt, ws_Wsastore_vt;
static uint32_t ws_Wsadevice(void);
static uint32_t ws_Wsacollection(void);
static uint32_t ws_Wsasession_mgr(void);
static uint32_t ws_Wsasession_ctrl(void);
static uint32_t ws_Wsasimple_vol(void);
static uint32_t ws_Wsaclient(void);
static uint32_t ws_Wsarender(void);
static uint32_t ws_Wsastore(void);

static uint32_t ws_Wsaenum(void) {
    if (!ws_Wsaenum_vt) {
        /* slots: 0 cv 4 8 c EnumAudioEndpoints 10 GetDefaultAudioEndpoint 14 GetDevice 18 Reg 1c Unreg */
        static const int slots[8] = { X_WSAQI, X_WSAADDREF, X_WSARELEASE, X_WSAENUMAUDIOENDPOINTS,
                                      X_WSAGETDEFAULTENDPOINT, X_WSAGETDEVICE, X_WSAREGISTERENDPOINT,
                                      X_WSAUNREGISTERENDPOINT };
        ws_Wsaenum_vt = ws_Wsamk_vt(8, slots, 8, slots);
    }
    return ws_Wsamk_obj(ws_Wsaenum_vt, WS_ENUM);
}
static uint32_t ws_Wsadevice(void) {
    if (!ws_Wsadev_vt) {
        /* c Activate 10 OpenPropertyStore 14 GetId 18 GetState */
        static const int slots[7] = { X_WSAQI, X_WSAADDREF, X_WSARELEASE, X_WSAACTIVATE,
                                      X_WSAOPENPROPSTORE, X_WSAGETID, X_WSAGETSTATE };
        ws_Wsadev_vt = ws_Wsamk_vt(7, slots, 7, slots);
    }
    return ws_Wsamk_obj(ws_Wsadev_vt, WS_DEVICE);
}
static uint32_t ws_Wsacollection(void) {
    if (!ws_Wsacoll_vt) {
        /* c GetCount 10 Item */
        static const int slots[5] = { X_WSAQI, X_WSAADDREF, X_WSARELEASE, X_WSAGETCOUNT, X_WSAITEM };
        ws_Wsacoll_vt = ws_Wsamk_vt(5, slots, 5, slots);
    }
    return ws_Wsamk_obj(ws_Wsacoll_vt, WS_COLL);
}
static uint32_t ws_Wsasession_mgr(void) {
    if (!ws_Wsamgr_vt) {
        /* c GetAudioSessionControl 10 GetSimpleAudioVolume */
        static const int slots[5] = { X_WSAQI, X_WSAADDREF, X_WSARELEASE, X_WSAGETSESSIONCONTROL,
                                      X_WSAGETSIMPLEVOLUME };
        ws_Wsamgr_vt = ws_Wsamk_vt(5, slots, 5, slots);
    }
    return ws_Wsamk_obj(ws_Wsamgr_vt, WS_SESSMGR);
}
static uint32_t ws_Wsasession_ctrl(void) {
    if (!ws_Wsactl_vt) {
        /* c GetState 10 GetDisplayName 14 SetDisplayName 18 GetIconPath 1c SetIconPath
         * 20 GetGroupingParam 24 SetGroupingParam 28 Register 2c Unregister */
        static const int slots[12] = { X_WSAQI, X_WSAADDREF, X_WSARELEASE, X_WSAGETSTATE,
                                       X_WSAGETDISPLAYNAME, X_WSASETDISPLAYNAME, X_WSAGETICONPATH,
                                       X_WSASETICONPATH, X_WSAGETGROUPINGPARAM, X_WSASETGROUPINGPARAM,
                                       X_WSAREGISTERSESSION, X_WSAUNREGISTERSESSION };
        ws_Wsactl_vt = ws_Wsamk_vt(12, slots, 12, slots);
    }
    return ws_Wsamk_obj(ws_Wsactl_vt, WS_SESSCTRL);
}
static uint32_t ws_Wsasimple_vol(void) {
    if (!ws_Wsavol_vt) {
        /* c GetMasterVolume 10 SetMasterVolume 14 GetMute 18 SetMute */
        static const int slots[7] = { X_WSAQI, X_WSAADDREF, X_WSARELEASE, X_WSAGETMASTERVOLUME,
                                      X_WSASETMASTERVOLUME, X_WSAGETMUTE, X_WSASETMUTE };
        ws_Wsavol_vt = ws_Wsamk_vt(7, slots, 7, slots);
    }
    return ws_Wsamk_obj(ws_Wsavol_vt, WS_VOLUME);
}
static uint32_t ws_Wsaclient(void) {
    if (!ws_Wsacli_vt) {
        /* c Initialize 10 GetBufferSize 14 GetStreamLatency 18 GetCurrentPadding 1c IsFormatSupported
         * 20 GetMixFormat 24 GetDevicePeriod 28 Start 2c Stop 30 Reset 34 SetEventHandle 38 GetService */
        static const int slots[15] = { X_WSAQI, X_WSAADDREF, X_WSARELEASE, X_WSACLIENTINIT,
                                       X_WSAGETBUFFERSIZE, X_WSAGETSTREAMLATENCY, X_WSAGETCURRENTPADDING,
                                       X_WSAISFORMATSUPPORTED, X_WSAGETMIXFORMAT, X_WSAGETDEVICEPERIOD,
                                       X_WSASTART, X_WSASTOP, X_WSARESET, X_WSASETEVENTHANDLE, X_WSAGETSERVICE };
        ws_Wsacli_vt = ws_Wsamk_vt(15, slots, 15, slots);
    }
    return ws_Wsamk_obj(ws_Wsacli_vt, WS_CLIENT);
}
static uint32_t ws_Wsarender(void) {
    if (!ws_Wsaren_vt) {
        /* c GetBuffer 10 ReleaseBuffer */
        static const int slots[5] = { X_WSAQI, X_WSAADDREF, X_WSARELEASE, X_WSAGETBUFFER, X_WSARELEASEBUFFER };
        ws_Wsaren_vt = ws_Wsamk_vt(5, slots, 5, slots);
    }
    return ws_Wsamk_obj(ws_Wsaren_vt, WS_RENDER);
}
static uint32_t ws_Wsastore(void) {
    if (!ws_Wsastore_vt) {
        /* c GetCount 10 GetAt 14 GetValue 18 SetValue 1c Commit */
        static const int slots[8] = { X_WSAQI, X_WSAADDREF, X_WSARELEASE, X_WSAPROPGETCOUNT, X_WSAGETAT,
                                      X_WSAGETVALUE, X_WSASETVALUE, X_WSACOMMIT };
        ws_Wsastore_vt = ws_Wsamk_vt(8, slots, 8, slots);
    }
    return ws_Wsamk_obj(ws_Wsastore_vt, WS_STORE);
}

uint32_t ws_Wsamk_enumerator(void) { return ws_Wsaenum(); }

/* ---- IMMDeviceEnumerator ---- */
int32_t ws_WsaEnumAudioEndpoints(int32_t o, int32_t flow, int32_t mask, int32_t out) {
    (void)o; (void)flow; (void)mask;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsacollection();
    return 0;
}
int32_t ws_WsaGetDefaultEndpoint(int32_t o, int32_t flow, int32_t role, int32_t out) {
    (void)o; (void)flow; (void)role;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsadevice();
    return 0;
}
int32_t ws_WsaGetDevice(int32_t o, int32_t id, int32_t out) {
    (void)o; (void)id;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsadevice();
    return 0;
}
int32_t ws_WsaRegisterEndpoint(int32_t o, int32_t notify) { (void)o; (void)notify; return 0; }
int32_t ws_WsaUnregisterEndpoint(int32_t o, int32_t notify) { (void)o; (void)notify; return 0; }

/* ---- IMMDeviceCollection ---- */
int32_t ws_WsaGetCount(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 1;
    return 0;
}
int32_t ws_WsaItem(int32_t o, int32_t idx, int32_t out) {
    (void)o; (void)idx;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsadevice();
    return 0;
}

/* ---- IMMDevice ---- */
static const uint8_t iid_session_mgr[16] = {
    0xf1, 0x71, 0xa9, 0xbf, 0x5e, 0x4d, 0xbb, 0x40, 0x93, 0x5e, 0x96, 0x70, 0x39, 0xbf, 0xbe, 0xe4 };
static const uint8_t iid_audio_client[16] = {
    0x4c, 0xad, 0xb9, 0x1c, 0xfa, 0xdb, 0x32, 0x4c, 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2 };
static int guid_eq(int32_t g, const uint8_t b[16]) {
    return g && memcmp((const void *)(uintptr_t)(uint32_t)g, b, 16) == 0;
}
int32_t ws_WsaActivate(int32_t o, int32_t iid, int32_t clsctx, int32_t params, int32_t out) {
    (void)o; (void)clsctx; (void)params;
    uint32_t r;
    if (guid_eq(iid, iid_audio_client)) r = ws_Wsaclient();
    else r = ws_Wsasession_mgr();
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = r;
    return 0;
}
int32_t ws_WsaOpenPropStore(int32_t o, int32_t access, int32_t out) {
    (void)o; (void)access;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsastore();
    return 0;
}
int32_t ws_WsaGetId(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsawstr("{0.0.0.00000000}.{fc3-stub}");
    return 0;
}
int32_t ws_WsaGetState(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 1;   /* DEVICE_STATE_ACTIVE / AudioSessionStateActive */
    return 0;
}

/* ---- IAudioSessionManager ---- */
int32_t ws_WsaGetSessionControl(int32_t o, int32_t guid, int32_t flags, int32_t out) {
    (void)o; (void)guid; (void)flags;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsasession_ctrl();
    return 0;
}
int32_t ws_WsaGetSimpleVolume(int32_t o, int32_t guid, int32_t flags, int32_t out) {
    (void)o; (void)guid; (void)flags;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsasimple_vol();
    return 0;
}

/* ---- IAudioSessionControl ---- */
int32_t ws_WsaGetDisplayName(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsawstr("Far Cry 3");
    return 0;
}
int32_t ws_WsaSetDisplayName(int32_t o, int32_t name, int32_t ctx) { (void)o; (void)name; (void)ctx; return 0; }
int32_t ws_WsaSetIconPath(int32_t o, int32_t path, int32_t ctx) { (void)o; (void)path; (void)ctx; return 0; }
int32_t ws_WsaGetIconPath(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsawstr("");
    return 0;
}
int32_t ws_WsaGetGroupingParam(int32_t o, int32_t out) {
    (void)o;
    if (out) memset((void *)(uintptr_t)(uint32_t)out, 0, 16);
    return 0;
}
int32_t ws_WsaSetGroupingParam(int32_t o, int32_t g, int32_t ctx) { (void)o; (void)g; (void)ctx; return 0; }
int32_t ws_WsaRegisterSession(int32_t o, int32_t events) {
    if (o) *(uint32_t *)(uintptr_t)((uint32_t)o + 8) = (uint32_t)events;
    return 0;
}
int32_t ws_WsaUnregisterSession(int32_t o, int32_t events) { (void)o; (void)events; return 0; }

/* ---- ISimpleAudioVolume ---- */
int32_t ws_WsaGetMasterVolume(int32_t o, int32_t out) {
    (void)o;
    if (out) *(float *)(uintptr_t)(uint32_t)out = 1.0f;
    return 0;
}
int32_t ws_WsaSetMasterVolume(int32_t o, int32_t level, int32_t ctx) { (void)o; (void)level; (void)ctx; return 0; }
int32_t ws_WsaGetMute(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0;
    return 0;
}
int32_t ws_WsaSetMute(int32_t o, int32_t mute, int32_t ctx) { (void)o; (void)mute; (void)ctx; return 0; }

/* ---- IAudioClient ---- */
int32_t ws_WsaClientInit(int32_t o, int32_t share, int32_t flags, int32_t dur, int32_t period, int32_t fmt,
                      int32_t session) {
    (void)o; (void)share; (void)flags; (void)dur; (void)period; (void)fmt; (void)session;
    return 0;
}
int32_t ws_WsaGetBufferSize(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 1024;
    return 0;
}
int32_t ws_WsaGetStreamLatency(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint64_t *)(uintptr_t)(uint32_t)out = 0;
    return 0;
}
int32_t ws_WsaGetCurrentPadding(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0;
    return 0;
}
int32_t ws_WsaIsFormatSupported(int32_t o, int32_t share, int32_t fmt, int32_t closest) {
    (void)o; (void)share; (void)fmt;
    if (closest) *(uint32_t *)(uintptr_t)(uint32_t)closest = 0;
    return 0;
}
int32_t ws_WsaGetMixFormat(int32_t o, int32_t out) {
    (void)o;
    if (out) {
        uint32_t p = w32_guest_alloc(32);
        memset((void *)(uintptr_t)p, 0, 32);
        uint8_t *b = (uint8_t *)(uintptr_t)p;
        *(uint16_t *)(b + 0) = 3;            /* WAVE_FORMAT_IEEE_FLOAT */
        *(uint16_t *)(b + 2) = 2;            /* channels */
        *(uint32_t *)(b + 4) = 48000;        /* samples/sec */
        *(uint32_t *)(b + 8) = 48000 * 8;    /* avg bytes/sec */
        *(uint16_t *)(b + 12) = 8;           /* block align */
        *(uint16_t *)(b + 14) = 32;          /* bits/sample */
        *(uint16_t *)(b + 16) = 0;           /* cbSize */
        *(uint32_t *)(uintptr_t)(uint32_t)out = p;
    }
    return 0;
}
int32_t ws_WsaGetDevicePeriod(int32_t o, int32_t def, int32_t minp) {
    (void)o;
    if (def) *(uint64_t *)(uintptr_t)(uint32_t)def = 100000;
    if (minp) *(uint64_t *)(uintptr_t)(uint32_t)minp = 100000;
    return 0;
}
int32_t ws_WsaStart(int32_t o) { (void)o; return 0; }
int32_t ws_WsaStop(int32_t o) { (void)o; return 0; }
int32_t ws_WsaReset(int32_t o) { (void)o; return 0; }
int32_t ws_WsaSetEventHandle(int32_t o, int32_t h) { (void)o; (void)h; return 0; }
int32_t ws_WsaGetService(int32_t o, int32_t iid, int32_t out) {
    (void)o; (void)iid;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = ws_Wsarender();
    return 0;
}

/* ---- IAudioRenderClient ---- */
int32_t ws_WsaGetBuffer(int32_t o, int32_t frames, int32_t out) {
    (void)o;
    if (out) {
        uint32_t n = (uint32_t)(frames > 0 ? frames : 1024) * 8u;
        uint32_t p = w32_guest_alloc(n);
        memset((void *)(uintptr_t)p, 0, n);
        *(uint32_t *)(uintptr_t)(uint32_t)out = p;
    }
    return 0;
}
int32_t ws_WsaReleaseBuffer(int32_t o, int32_t frames, int32_t flags) { (void)o; (void)frames; (void)flags; return 0; }

/* ---- IPropertyStore ---- */
int32_t ws_WsaPropGetCount(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0;
    return 0;
}
int32_t ws_WsaGetAt(int32_t o, int32_t idx, int32_t out) {
    (void)o; (void)idx;
    if (out) memset((void *)(uintptr_t)(uint32_t)out, 0, 20);
    return 0;
}
int32_t ws_WsaGetValue(int32_t o, int32_t key, int32_t var) {
    (void)o; (void)key;
    if (var) memset((void *)(uintptr_t)(uint32_t)var, 0, 16);
    return 0;
}
int32_t ws_WsaSetValue(int32_t o, int32_t key, int32_t var) { (void)o; (void)key; (void)var; return 0; }
int32_t ws_WsaCommit(int32_t o) { (void)o; return 0; }
