/* dinput.c - DirectInput8A COM shims (objects in guest memory, stdcall methods as extra stubs). */
#include <stdint.h>
#include <string.h>

#include "w32.h"
#include "d9_slots.h"
#include "w32_pad.h"
#include <stdio.h>
#include <stdlib.h>

extern const int w32_extra_base;
extern const int w32_shim_count;
extern uint32_t w32_guest_alloc(uint32_t n);

static uint32_t di_stub(int slot) {
    return W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)(w32_extra_base + slot);
}

/* object layout: [vtbl][kind][refs...] */
static uint32_t mk_input8(void) {
    uint32_t p = w32_guest_alloc(4 + 4 * 12);
    uint32_t *v = (uint32_t *)(uintptr_t)(p + 4);
    for (int i = 0; i < 12; i++) v[i] = di_stub(X__NOP0);
    v[0] = di_stub(X_QUERYINTERFACE);
    v[1] = di_stub(X_ADDREF);
    v[2] = di_stub(X_RELEASE);
    v[3] = di_stub(X__CREATEDEVICE);
    v[4] = di_stub(X__ENUMDEVICES);
    v[5] = di_stub(X__GETDEVICESTATUS);

    v[6] = di_stub(X__RUNCONTROLPANEL);
    v[7] = di_stub(X__INITIALIZE);
    v[8] = di_stub(X__FINDDEVICE);
    *(uint32_t *)(uintptr_t)p = p + 4;
    return p;
}

static uint32_t mk_device(int kind) {
    uint32_t p = w32_guest_alloc(4 + 4 * 36);
    uint32_t *v = (uint32_t *)(uintptr_t)(p + 4);
    for (int i = 0; i < 36; i++) v[i] = di_stub(X__NOP0);
    v[0] = di_stub(X_QUERYINTERFACE);
    v[1] = di_stub(X_ADDREF);
    v[2] = di_stub(X_RELEASE);
    v[3] = di_stub(X__GETCAPABILITIES);
    v[4] = di_stub(X__ENUMOBJECTS);
    v[5] = di_stub(X__GETPROPERTY);
    v[6] = di_stub(X__SETPROPERTY);
    v[7] = di_stub(X__ACQUIRE);
    v[8] = di_stub(X__UNACQUIRE);
    v[9] = di_stub(X__GETDEVICESTATE);
    v[10] = di_stub(X__GETDEVICEDATA);
    v[11] = di_stub(X__SETDATAFORMAT);
    v[12] = di_stub(X__SETEVENTNOTIFICATION);
    v[13] = di_stub(X__SETCOOPERATIVELEVEL);
    v[14] = di_stub(X__GETOBJECTINFO);
    v[15] = di_stub(X__GETDEVICEINFO);
    v[16] = di_stub(X_2_RUNCONTROLPANEL);
    v[17] = di_stub(X_2_INITIALIZE);
    v[18] = di_stub(X__CREATEEFFECT);
    v[19] = di_stub(X__ENUMEFFECTS);
    v[20] = di_stub(X__GETEFFECTINFO);
    v[21] = di_stub(X__GETFORCEFEEDBACKSTATE);
    v[22] = di_stub(X__SENDFORCEFEEDBACKCOMMAND);
    v[23] = di_stub(X__ENUMCREATEDEFFECTOBJECTS);
    v[24] = di_stub(X__ESCAPE);
    v[25] = di_stub(X__POLL);
    v[26] = di_stub(X__SENDDEVICEDATA);
    v[27] = di_stub(X__ENUMEFFECTSINFILE);
    v[28] = di_stub(X__WRITEEFFECTTOFILE);
    v[29] = di_stub(X__BUILDACTIONMAP);
    v[30] = di_stub(X__SETACTIONMAP);
    v[31] = di_stub(X__GETIMAGEINFO);
    *(uint32_t *)(uintptr_t)p = p + 4;
    *(uint32_t *)(uintptr_t)(p + 8) = (uint32_t)kind;
    return p;
}

int32_t DirectInput8Create(int32_t hinst, int32_t version, int32_t iid, int32_t out, int32_t outer) {
    (void)hinst; (void)iid; (void)outer;
    uint32_t o = mk_input8();
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = o;
    w32_log("DirectInput8Create(v%#x) -> %#x", (unsigned)version, o);
    return 0;
}

/* ---- game pads: DIJOYSTATE2 devices, kind 3..6. Filled by the platform layer (or devctl). ---- */
W32Pad w32_pads[W32_MAX_PADS];
int w32_npads = -1;     /* pads reported to the guest; default W32_PADS or 0 on the host, 4 on Android */
static int npads(void) {
    if (w32_npads < 0) {
        const char *e = getenv("W32_PADS");
#ifdef __ANDROID__
        w32_npads = W32_MAX_PADS;
#else
        w32_npads = e ? atoi(e) : 0;
#endif
        if (w32_npads > W32_MAX_PADS) w32_npads = W32_MAX_PADS;
    }
    return w32_npads;
}
#define PAD_GUID 0x50414430u    /* first word of the instance GUID, + pad index */
#define P32(a) (*(uint32_t *)(uintptr_t)(uint32_t)(a))
/* DIPROP_RANGE per axis (lX lY lZ lRx lRy lRz, sliders); a game that sets -1000..1000 and then sees +-32767 has a stick that is always at full deflection */
static struct { int32_t lo, hi; int set; } ax_range[W32_MAX_PADS][8];
static int32_t ax_scale(int pad, int a, float f) {
    f = f > 1 ? 1 : f < -1 ? -1 : f;
    if (!ax_range[pad][a].set) return (int32_t)(f * 32767);
    double lo = ax_range[pad][a].lo, hi = ax_range[pad][a].hi; return (int32_t)__builtin_lrint((lo + hi) / 2 + f * (hi - lo) / 2);
}
__attribute__((weak)) int w32_pad_rz_vertical;     /* a port sets 1 when its game reads the right stick from Z and RZ (the usual PC pad) */
__attribute__((weak)) void w32_pad_poll(int pad, float *axis);      /* the port's own: may change the four stick values just before the game reads them */
static void pad_state(int i, uint32_t data, uint32_t cb) {
    W32Pad now = w32_pads[i], *p = &now;
    if (w32_pad_poll) w32_pad_poll(i, now.axis);
    uint8_t st[272];
    memset(st, 0, sizeof st);
    int32_t *ax = (int32_t *)st;
    int rz = &w32_pad_rz_vertical && w32_pad_rz_vertical;
    /* the right stick: lZ/lRz horizontally, the first slider vertically */
    const float v[8] = {p->axis[0], p->axis[1], p->axis[2], 0, 0, p->axis[rz ? 3 : 2], p->axis[3], 0};
    for (int k = 0; k < 7; k++) if ((k != 3 && k != 4) || ax_range[i][k].set) ax[k] = ax_scale(i, k, v[k]);
    for (int k = 0; k < 4; k++) ((uint32_t *)st)[8 + k] = 0xffffffffu;
    int x = !!(p->buttons & W32_PAD_RIGHT) - !!(p->buttons & W32_PAD_LEFT), y = !!(p->buttons & W32_PAD_DOWN) - !!(p->buttons & W32_PAD_UP);
    static const int pov[9] = {31500, 0, 4500, 27000, -1, 9000, 22500, 18000, 13500};
    ((int32_t *)st)[8] = pov[(y + 1) * 3 + x + 1];
    for (int k = 0; k < 12; k++) st[48 + k] = p->buttons >> k & 1 ? 0x80 : 0;
    memcpy((void *)(uintptr_t)data, st, cb < sizeof st ? cb : sizeof st);
}

/* ---- IDirectInput8 ---- */
int32_t dim_CreateDevice(int32_t o, int32_t rguid, int32_t out, int32_t outer) {
    (void)o; (void)outer;
    uint32_t g0 = rguid ? *(uint32_t *)(uintptr_t)(uint32_t)rguid : 0;
    int kind = g0 == 0x6F1D2B61u ? 1 : g0 - PAD_GUID < W32_MAX_PADS ? 3 + (int)(g0 - PAD_GUID) : 2;   /* keyboard, pad, mouse */
    uint32_t d = mk_device(kind);
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = d;
    w32_log("IDirectInput8::CreateDevice(guid=%#x) -> %#x", (unsigned)g0, d);
    return 0;
}
int32_t dim_EnumDevices(int32_t o, int32_t devtype, int32_t cb, int32_t ref, int32_t flags) {
    (void)o; (void)flags;
    if (cb && (devtype == 0 || devtype == 4))       /* DI8DEVCLASS_ALL / GAMECTRL */
        for (int i = 0; i < npads(); i++) {
            uint32_t d = w32_guest_alloc(580);      /* DIDEVICEINSTANCEA */
            memset((void *)(uintptr_t)d, 0, 580);
            P32(d) = 580; P32(d + 4) = PAD_GUID + (uint32_t)i; P32(d + 20) = PAD_GUID;
            P32(d + 36) = 0x115;                    /* DI8DEVTYPE_GAMEPAD, standard */
            snprintf((char *)(uintptr_t)(d + 40), 260, "Gamepad %d", i + 1);
            snprintf((char *)(uintptr_t)(d + 300), 260, "Gamepad");
            if (!w32_call_guest(cb, (int32_t)d, ref)) break;
        }
    return 0;
}
int32_t dim_GetDeviceStatus(int32_t o, int32_t rguid) { (void)o; (void)rguid; return 0; }
int32_t dim_RunControlPanel(int32_t o, int32_t hwnd, int32_t flags) { (void)o;(void)hwnd;(void)flags; return 0; }
int32_t dim_Initialize(int32_t o, int32_t hinst, int32_t ver) { (void)o;(void)hinst;(void)ver; return 0; }
int32_t dim_FindDevice(int32_t o, int32_t rguid, int32_t name, int32_t out) { (void)o;(void)rguid;(void)name;(void)out; return 0; }

/* ---- IDirectInputDevice8 ---- */
int32_t did_GetCapabilities(int32_t o, int32_t caps) {
    if (caps) {
        memset((void *)(uintptr_t)(uint32_t)caps, 0, 44); P32(caps) = 44; P32(caps + 4) = 1;     /* attached */
        if (o && P32(o + 8) >= 3) { P32(caps + 8) = 0x115; P32(caps + 12) = 4; P32(caps + 16) = 12; P32(caps + 20) = 1; }
    }
    return 0;
}
int32_t did_EnumObjects(int32_t o, int32_t cb, int32_t ref, int32_t flags) {     /* the axes of a pad: games set the range of each one in the callback */
    static const struct { uint32_t guid; const char *name; } ax[5] = {{0xA36D02E0u, "X Axis"}, {0xA36D02E1u, "Y Axis"}, {0xA36D02E2u, "Z Axis"}, {0xA36D02E3u, "Z Rotation"}, {0xA36D02E4u, "Slider"}};
    static const uint8_t ofs[5] = {0, 4, 8, 20, 24};
    if (!o || !cb || P32(o + 8) < 3 || ((flags & 0xff) && !(flags & 3))) return 0;
    for (int i = 0; i < 5; i++) {
        uint32_t d = w32_guest_alloc(316);      /* DIDEVICEOBJECTINSTANCEA */
        memset((void *)(uintptr_t)d, 0, 316);
        P32(d) = 316; P32(d + 4) = ax[i].guid; P32(d + 8) = 0x11CFC9F3u; P32(d + 12) = 0x4544C7BFu; P32(d + 16) = 0x00005453u;
        P32(d + 20) = ofs[i]; P32(d + 24) = (uint32_t)(ofs[i] / 4) << 8 | 2;     /* DIDFT_ABSAXIS | instance */
        snprintf((char *)(uintptr_t)(d + 32), 260, "%s", ax[i].name);
        if (!w32_call_guest(cb, (int32_t)d, ref)) break;
    }
    return 0;
}
int32_t did_GetProperty(int32_t o, int32_t rguid, int32_t ph) { (void)o;(void)rguid;(void)ph; return 0; }
int32_t did_SetProperty(int32_t o, int32_t rguid, int32_t ph) {
    if (rguid == 4 && o && ph && P32(o + 8) >= 3) {      /* DIPROP_RANGE */
        uint32_t obj = P32(ph + 8), how = P32(ph + 12); int pad = (int)P32(o + 8) - 3;
        for (uint32_t a = 0; a < 8; a++)
            if (how == 0 || (how == 1 && obj / 4 == a) || (how == 2 && (obj >> 8 & 0xffff) == a)) {
                ax_range[pad][a].lo = (int32_t)P32(ph + 16); ax_range[pad][a].hi = (int32_t)P32(ph + 20); ax_range[pad][a].set = 1;
            }
    }
    return 0;
}
int32_t did_Acquire(int32_t o) { (void)o; return 0; }
int32_t did_Unacquire(int32_t o) { (void)o; return 0; }
#include <stdlib.h>
#include <stdio.h>
#include <time.h>

/* Host-injected input state. On Android these are fed by the sensor/Java layer. */
static int hb_clock_started;
static uint64_t hb_start_ms;
static uint64_t hb_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}
/* virtual tilt/input axis values, -1..1 */
float w32_tilt_x, w32_tilt_y;
int w32_key_override[256]; /* tilt-injected keys: 0 = no override, else 0/0x80 */
int w32_key_hold[256];     /* explicit hold keys (on-screen pad / taps / physical keys) */

static void hb_apply_key_script(uint8_t *keys, uint32_t cb, uint64_t now) {
    if (!hb_clock_started) { hb_clock_started = 1; hb_start_ms = now; }
    uint64_t t = now - hb_start_ms;
    const char *script = getenv("HB_KEY_SCRIPT");
    if (script && *script) {
        char tmp[1024];
        snprintf(tmp, sizeof tmp, "%s", script);
        char *save = NULL;
        for (char *tok = strtok_r(tmp, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
            unsigned start = 0, dik = 0, dur = 100;
            if (sscanf(tok, "%u:%x:%u", &start, &dik, &dur) >= 2) {
                if (t >= start && t < (uint64_t)start + dur && dik < cb) keys[dik] = 0x80;
            }
        }
    }
    const char *hold = getenv("HB_HOLD_DIKS");
    if (hold && *hold) {
        char tmp[256];
        snprintf(tmp, sizeof tmp, "%s", hold);
        char *save = NULL;
        for (char *tok = strtok_r(tmp, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
            unsigned dik = (unsigned)strtoul(tok, NULL, 16);
            if (dik < cb) keys[dik] = 0x80;
        }
    }
    /* tilt axes and explicit touch/button keys are kept in separate arrays so a sensor
     * update can never clear a pressed on-screen button (or vice versa). */
    for (unsigned d = 0; d < 256 && d < cb; d++) {
        int v = w32_key_override[d] | w32_key_hold[d];
        if (v) keys[d] = (uint8_t)v;
    }
}

/* ---- mouse: relative movement collected by w32_mouse_move until the game reads it; buttons are levels ---- */
static int m_dx, m_dy, m_dz; static unsigned m_btn;
void w32_mouse_move(int dx, int dy, int dz) {
    __atomic_add_fetch(&m_dx, dx, __ATOMIC_RELAXED); __atomic_add_fetch(&m_dy, dy, __ATOMIC_RELAXED); __atomic_add_fetch(&m_dz, dz, __ATOMIC_RELAXED);
}
void w32_mouse_button(int b, int down) {
    if (down) __atomic_or_fetch(&m_btn, 1u << (b & 7), __ATOMIC_RELAXED); else __atomic_and_fetch(&m_btn, ~(1u << (b & 7)), __ATOMIC_RELAXED);
}
static void mouse_state(uint8_t *st, uint32_t cb) {     /* DIMOUSESTATE (16 bytes) or DIMOUSESTATE2 (20) */
    int32_t v[3] = {__atomic_exchange_n(&m_dx, 0, __ATOMIC_RELAXED), __atomic_exchange_n(&m_dy, 0, __ATOMIC_RELAXED), __atomic_exchange_n(&m_dz, 0, __ATOMIC_RELAXED)};
    if (cb >= 12) memcpy(st, v, 12);
    for (uint32_t b = 0; b < 8 && 12 + b < cb; b++) st[12 + b] = m_btn >> b & 1 ? 0x80 : 0;
}

int32_t did_GetDeviceState(int32_t o, int32_t cb, int32_t data) {
    static uint32_t calls;
    static int trace_left = -1;
    if (trace_left < 0) { const char *e = getenv("HB_KEY_TRACE"); trace_left = e ? 40 : 0; }
    int kind = o ? (int)*(uint32_t *)(uintptr_t)(uint32_t)(o + 8) : 0;
    if (data && cb > 0) memset((void *)(uintptr_t)(uint32_t)data, 0, (size_t)cb);
    if (kind >= 3 && data && cb > 0) pad_state(kind - 3, (uint32_t)data, (uint32_t)cb);
    if (kind == 2 && data && cb > 0) mouse_state((uint8_t *)(uintptr_t)(uint32_t)data, (uint32_t)cb);
    if (kind == 1 && data && cb > 0) {
        uint8_t *k = (uint8_t *)(uintptr_t)(uint32_t)data;
        hb_apply_key_script(k, (uint32_t)cb, hb_now_ms());
        calls++;
        static int last_first = -2;
        if (trace_left > 0) {
            int first = -1;
            for (int i = 0; i < cb; i++) if (k[i]) { first = i; break; }
            if (first != last_first) { last_first = first; trace_left--; w32_log("DIN keystate call=%u cb=%d first=%#x val=%#x", calls, cb, first, first >= 0 ? k[first] : 0); }
        }
    }
    return 0;
}
/* buffered input: the difference to the last state read this way, as DIDEVICEOBJECTDATA records. A call with
 * DIGDD_PEEK or a full buffer keeps what was not returned (levels are compared again, movement is put back). */
int32_t did_GetDeviceData(int32_t o, int32_t cb, int32_t data, int32_t inout, int32_t flags) {
    static uint8_t last_key[256]; static unsigned last_btn; static uint32_t seq;
    int kind = o ? (int)P32(o + 8) : 0; uint32_t cap = inout ? P32(inout) : 0, n = 0, t = (uint32_t)hb_now_ms();
    int peek = flags & 1;
#define EV(ofs, val) do { if (data) { uint32_t r = (uint32_t)data + n * (uint32_t)cb; memset((void *)(uintptr_t)r, 0, (size_t)cb); \
        P32(r) = (uint32_t)(ofs); P32(r + 4) = (uint32_t)(val); P32(r + 8) = t; P32(r + 12) = peek ? seq + n : seq++; } n++; } while (0)
    if (kind == 2) {
        int *ax[3] = {&m_dx, &m_dy, &m_dz};
        for (int i = 0; i < 3 && n < cap; i++) { int v = peek ? *ax[i] : __atomic_exchange_n(ax[i], 0, __ATOMIC_RELAXED); if (v) EV(4 * i, v); }
        unsigned now = m_btn, d = now ^ last_btn;
        for (int b = 0; b < 8 && n < cap; b++) if (d >> b & 1) { EV(12 + b, now >> b & 1 ? 0x80 : 0); if (!peek) last_btn ^= 1u << b; }
    } else if (kind == 1) {
        uint8_t k[256] = {0}; hb_apply_key_script(k, 256, hb_now_ms());
        for (int i = 0; i < 256 && n < cap; i++) if ((k[i] ^ last_key[i]) & 0x80) { EV(i, k[i] & 0x80); if (!peek) last_key[i] = k[i]; }
    }
#undef EV
    if (inout) P32(inout) = n;
    return 0;
}
int32_t did_SetDataFormat(int32_t o, int32_t df) { (void)o;(void)df; return 0; }
int32_t did_SetEventNotification(int32_t o, int32_t ev) { (void)o;(void)ev; return 0; }
int32_t did_SetCooperativeLevel(int32_t o, int32_t hwnd, int32_t flags) { (void)o;(void)hwnd;(void)flags; return 0; }
int32_t did_GetObjectInfo(int32_t o, int32_t info, int32_t obj, int32_t how) { (void)o;(void)info;(void)obj;(void)how; return 0; }
int32_t did_GetDeviceInfo(int32_t o, int32_t info) {
    (void)o;
    if (info) { memset((void *)(uintptr_t)(uint32_t)info, 0, 580); *(uint32_t *)(uintptr_t)(uint32_t)info = 580; }
    return 0;
}
int32_t did2_RunControlPanel(int32_t o, int32_t hwnd, int32_t flags) { (void)o;(void)hwnd;(void)flags; return 0; }
int32_t did2_Initialize(int32_t o, int32_t hinst, int32_t ver, int32_t rguid) { (void)o;(void)hinst;(void)ver;(void)rguid; return 0; }
int32_t did_CreateEffect(int32_t o, int32_t rguid, int32_t out, int32_t outer, int32_t x) {
    (void)o;(void)rguid;(void)outer;(void)x;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0;
    return 0;
}
int32_t did_EnumEffects(int32_t o, int32_t cb, int32_t ref, int32_t type) { (void)o;(void)cb;(void)ref;(void)type; return 0; }
int32_t did_GetEffectInfo(int32_t o, int32_t info, int32_t rguid) { (void)o;(void)info;(void)rguid; return 0; }
int32_t did_GetForceFeedbackState(int32_t o, int32_t out) { (void)o; if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0; return 0; }
int32_t did_SendForceFeedbackCommand(int32_t o, int32_t cmd) { (void)o;(void)cmd; return 0; }
int32_t did_EnumCreatedEffectObjects(int32_t o, int32_t cb, int32_t ref, int32_t flags) { (void)o;(void)cb;(void)ref;(void)flags; return 0; }
int32_t did_Escape(int32_t o, int32_t esc) { (void)o;(void)esc; return 0; }
int32_t did_Poll(int32_t o) { (void)o; return 0; }
int32_t did_SendDeviceData(int32_t o, int32_t cb, int32_t data, int32_t inout, int32_t flags) {
    (void)o;(void)cb;(void)data;(void)flags;
    if (inout) *(uint32_t *)(uintptr_t)(uint32_t)inout = 0;
    return 0;
}
int32_t did_EnumEffectsInFile(int32_t o, int32_t fn, int32_t out, int32_t ref, int32_t flags) { (void)o;(void)fn;(void)out;(void)ref;(void)flags; return 0; }
int32_t did_WriteEffectToFile(int32_t o, int32_t fn, int32_t n, int32_t eff, int32_t flags) { (void)o;(void)fn;(void)n;(void)eff;(void)flags; return 0; }
int32_t did_BuildActionMap(int32_t o, int32_t a, int32_t b, int32_t c) { (void)o;(void)a;(void)b;(void)c; return 0; }
int32_t did_SetActionMap(int32_t o, int32_t a, int32_t b, int32_t c) { (void)o;(void)a;(void)b;(void)c; return 0; }
int32_t did_GetImageInfo(int32_t o, int32_t info) { (void)o;(void)info; return 0; }

/* generic COM no-op thunks */
int32_t com_nop0(void) { return 0; }
int32_t com_nop1(int32_t a) { (void)a; return 0; }
int32_t com_nop2(int32_t a, int32_t b) { (void)a;(void)b; return 0; }
int32_t com_nop3(int32_t a, int32_t b, int32_t c) { (void)a;(void)b;(void)c; return 0; }
int32_t com_nop4(int32_t a, int32_t b, int32_t c, int32_t d) { (void)a;(void)b;(void)c;(void)d; return 0; }
int32_t com_nop5(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
int32_t com_nop6(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return 0; }
int32_t com_nop7(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f, int32_t g) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g; return 0; }
int32_t com_nop8(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f, int32_t g, int32_t h) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h; return 0; }
int32_t com_nop9(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f, int32_t g, int32_t h, int32_t i) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h;(void)i; return 0; }
int32_t com_nop10(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f, int32_t g, int32_t h, int32_t i, int32_t j) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h;(void)i;(void)j; return 0; }
