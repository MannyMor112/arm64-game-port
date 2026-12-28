/* user32.c - window, message pump and input surface. Windows are SDL2 windows; handles are table indices. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "w32.h"

extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;

void w32_a2u(uint32_t asrc, char *dst, size_t cap);
uint32_t w32_w2u_buf(uint32_t wsrc, char *dst, uint32_t cap);
int w32_ht_add(void *obj, int kind);

static int fake_w, fake_h;
static uint32_t last_msg_result;
static int quit_posted;

/* one top-level window: the guest window procedure gets a real activation sequence and queued messages */
int32_t w32_call_guest_n(uint32_t vma, int n, const uint32_t *args);
static uint32_t g_wndproc, g_wnd, g_style;
static struct { uint32_t msg, w, l; } msgq[64];
static unsigned mq_head, mq_tail;
void w32_post_msg(uint32_t msg, uint32_t w, uint32_t l) {
    if (mq_tail - mq_head < 64) { unsigned i = mq_tail & 63; msgq[i].msg = msg; msgq[i].w = w; msgq[i].l = l; mq_tail++; }
}
static int32_t wndproc_call(uint32_t msg, uint32_t w, uint32_t l) {
    if (!g_wndproc) return 0;
    uint32_t a[4] = {g_wnd, msg, w, l};
    return w32_call_guest_n(g_wndproc, 4, a);
}
static uint32_t reg_wndproc;     /* taken over by the next main window; a sound library may register its own hidden one */
int32_t RegisterClassA(int32_t cls) { if (cls) reg_wndproc = ((uint32_t *)(uintptr_t)(uint32_t)cls)[1]; if (!g_wnd) g_wndproc = reg_wndproc; return 1; }
int32_t RegisterClassExA(int32_t cls) { return RegisterClassA(cls ? cls + 4 : 0); }      /* cbSize comes first */
int32_t UnregisterClassA(int32_t a, int32_t b) { (void)a; (void)b; return 1; }
int32_t LoadCursorA(int32_t inst, int32_t name) { (void)inst; return name; }
int32_t LoadIconA(int32_t inst, int32_t name) { (void)inst; return name; }
int32_t SetCursor(int32_t c) { (void)c; return 1; }

int32_t CreateWindowExA(int32_t ex, int32_t cls, int32_t title, int32_t style, int32_t x, int32_t y,
                        int32_t w, int32_t h, int32_t parent, int32_t menu, int32_t inst, int32_t param) {
    (void)ex; (void)cls; (void)style; (void)x; (void)y; (void)parent; (void)menu; (void)inst; (void)param;
    char t[256];
    w32_a2u((uint32_t)title, t, sizeof t);
    if (g_wnd) { w32_log("CreateWindowExA(\"%s\"): second window, not shown", t); return w32_ht_add((void *)(uintptr_t)1, 10); }
    if (w == (int32_t)0x80000000) w = 640;
    if (h == (int32_t)0x80000000 || h <= 0) h = 480;
    fake_w = w;
    fake_h = h;
    g_style = (uint32_t)style;
    w32_log("CreateWindowExA(\"%s\", %dx%d) wndproc %#x", t, w, h, g_wndproc);
    g_wnd = (uint32_t)w32_ht_add((void *)(uintptr_t)1, 10);
    if (g_wndproc) {
        uint32_t cs = w32_guest_alloc(48);
        memset((void *)(uintptr_t)cs, 0, 48);
        if (wndproc_call(1, 0, cs) == -1) return 0;          /* WM_CREATE */
        w32_post_msg(0x1C, 1, 0);                            /* WM_ACTIVATEAPP */
        w32_post_msg(6, 1, 0);                               /* WM_ACTIVATE */
        w32_post_msg(7, 0, 0);                               /* WM_SETFOCUS */
        w32_post_msg(5, 0, (uint32_t)(w & 0xFFFF) | (uint32_t)h << 16);
    }
    return (int32_t)g_wnd;
}
int32_t CreateWindowExW(int32_t ex, int32_t cls, int32_t title, int32_t style, int32_t x, int32_t y,
                        int32_t w, int32_t h, int32_t parent, int32_t menu, int32_t inst, int32_t param) {
    (void)ex; (void)cls; (void)style; (void)x; (void)y; (void)parent; (void)menu; (void)inst; (void)param;
    fake_w = w;
    fake_h = h;
    return w32_ht_add(NULL, 10);
}
int32_t DestroyWindow(int32_t h) { if (h && (uint32_t)h == g_wnd) { g_wnd = 0; g_wndproc = reg_wndproc; } return 1; }
int32_t ShowWindow(int32_t h, int32_t cmd) { (void)h; (void)cmd; return 1; }
int32_t UpdateWindow(int32_t h) { (void)h; return 1; }
int32_t SetWindowPos(int32_t h, int32_t after, int32_t x, int32_t y, int32_t cx, int32_t cy, int32_t flags) {
    (void)h; (void)after; (void)x; (void)y; (void)flags;
    if (cx > 0) fake_w = cx;
    if (cy > 0) fake_h = cy;
    return 1;
}
int32_t MoveWindow(int32_t h, int32_t x, int32_t y, int32_t w, int32_t hh, int32_t repaint) {
    (void)h; (void)x; (void)y; (void)repaint;
    if (w > 0) fake_w = w;
    if (hh > 0) fake_h = hh;
    return 1;
}
int32_t GetClientRect(int32_t h, int32_t rect) {
    (void)h;
    if (rect) { uint32_t *r = (uint32_t *)(uintptr_t)(uint32_t)rect; r[0] = 0; r[1] = 0; r[2] = (uint32_t)fake_w; r[3] = (uint32_t)fake_h; }
    return 1;
}
int32_t GetWindowRect(int32_t h, int32_t rect) { return GetClientRect(h, rect); }
int32_t ScreenToClient(int32_t h, int32_t pt) { (void)h; (void)pt; return 1; }
int32_t ClientToScreen(int32_t h, int32_t pt) { (void)h; (void)pt; return 1; }
int32_t GetDC(int32_t h) { (void)h; return 1; }
int32_t ReleaseDC(int32_t h, int32_t dc) { (void)h; (void)dc; return 1; }
int32_t SetWindowLongA(int32_t h, int32_t idx, int32_t v) { (void)h; if (idx != -16) return 0; int32_t o = (int32_t)g_style; g_style = (uint32_t)v; return o; }
int32_t GetWindowLongA(int32_t h, int32_t idx) { (void)h; return idx == -16 ? (int32_t)g_style : 0; }
int32_t SetWindowTextA(int32_t h, int32_t s) { (void)h; (void)s; return 1; }
int32_t GetFocus(void) { return g_wnd ? (int32_t)g_wnd : 1; }     /* games compare it with their own handle and stop reading input */
int32_t SetFocus(int32_t h) { (void)h; return GetFocus(); }
int32_t SetForegroundWindow(int32_t h) { (void)h; return 1; }
int32_t SetActiveWindow(int32_t h) { (void)h; return 1; }
int32_t SetCapture(int32_t h) { (void)h; return 0; }
int32_t ReleaseCapture(void) { return 1; }
int32_t ClipCursor(int32_t r) { (void)r; return 1; }
int32_t SetCursorPos(int32_t x, int32_t y) { (void)x; (void)y; return 1; }
int32_t GetCursorPos(int32_t pt) { if (pt) { uint32_t *p = (uint32_t *)(uintptr_t)(uint32_t)pt; p[0] = (uint32_t)fake_w / 2; p[1] = (uint32_t)fake_h / 2; } return 1; }
/* exclusive fullscreen: the display mode becomes the back buffer size and the device window covers it */
static int disp_w = 1280, disp_h = 720;
void w32_set_display(int w, int h) { fake_w = disp_w = w; fake_h = disp_h = h; }
int32_t GetSystemMetrics(int32_t idx) {
    switch (idx) {
    case 0: return disp_w;                         /* SM_CXSCREEN */
    case 1: return disp_h;                          /* SM_CYSCREEN */
    case 4: return 1;                            /* SM_CYCAPTION */
    case 5: return 4;                            /* SM_CXBORDER */
    default: return 0;
    }
}
int32_t TranslateMessage(int32_t msg) { (void)msg; return 1; }
int32_t DispatchMessageA(int32_t msg) { uint32_t *m = (uint32_t *)(uintptr_t)(uint32_t)msg; return wndproc_call(m[1], m[2], m[3]); }
int32_t PostQuitMessage(int32_t code) { (void)code; quit_posted = 1; return 0; }
int32_t PostMessageA(int32_t h, int32_t msg, int32_t w, int32_t l) { (void)h; (void)msg; (void)w; (void)l; return 1; }
int32_t SendMessageA(int32_t h, int32_t msg, int32_t w, int32_t l) {
    (void)h; (void)msg; (void)w; (void)l;
    return (int32_t)last_msg_result;
}
int32_t DefWindowProcA(int32_t h, int32_t msg, int32_t w, int32_t l) { (void)h; (void)msg; (void)w; (void)l; return 0; }

/* PeekMessage: no pump yet (SDL integration comes with the display phase) */
/* WM_KEYDOWN / WM_CHAR / WM_KEYUP from the DirectInput key state, for a game that reads typed text in its window procedure. Off unless the
 * project defines `int w32_key_messages = 1;`: a game that takes both would act twice. */
extern int w32_key_override[256], w32_key_hold[256];
extern __attribute__((weak)) int w32_key_messages;
int32_t MapVirtualKeyExA(int32_t c, int32_t type, int32_t lay);
int w32_key_char(int dik);
static void pump_keys(void) {
    static uint8_t was[256];
    if (!&w32_key_messages || !w32_key_messages) return;
    for (int k = 1; k < 256; k++) {
        uint8_t now = (w32_key_override[k] | w32_key_hold[k]) != 0;
        if (now == was[k]) continue;
        was[k] = now;
        uint32_t vk = (uint32_t)MapVirtualKeyExA(k & 0x80 ? 0xE000 | (k & 0x7F) : k, 1, 0), l = 1u | (uint32_t)(k & 0x7F) << 16 | (uint32_t)(k >> 7) << 24;
        if (!vk) continue;
        w32_post_msg(now ? 0x100 : 0x101, vk, now ? l : l | 0xC0000000u);
        int c = now ? w32_key_char(k) : 0;
        if (c) w32_post_msg(0x102, (uint32_t)c, l);
    }
}
int32_t PeekMessageA(int32_t msg, int32_t hwnd, int32_t min, int32_t max, int32_t remove) {
    (void)hwnd; (void)min; (void)max;
    if (quit_posted) { memset((void *)(uintptr_t)(uint32_t)msg, 0, 28); ((uint32_t *)(uintptr_t)(uint32_t)msg)[1] = 0x12; return 1; }
    pump_keys();
    if (mq_head == mq_tail) return 0;
    uint32_t *m = (uint32_t *)(uintptr_t)(uint32_t)msg; unsigned i = mq_head & 63;
    m[0] = g_wnd; m[1] = msgq[i].msg; m[2] = msgq[i].w; m[3] = msgq[i].l; m[4] = m[5] = m[6] = 0;
    if (remove & 1) mq_head++;
    return 1;
}
int32_t GetMessageA(int32_t msg, int32_t hwnd, int32_t min, int32_t max) {
    (void)msg; (void)hwnd; (void)min; (void)max;
    if (quit_posted) return 0;
    return 1;
}
int32_t MsgWaitForMultipleObjects(int32_t n, int32_t hs, int32_t waitall, int32_t ms, int32_t mask) {
    (void)n; (void)hs; (void)waitall; (void)mask;
    if (ms > 0) usleep((useconds_t)ms * 1000);
    return 1;
}
int32_t WaitMessage(void) { return 1; }
int32_t MonitorFromWindow(int32_t h, int32_t flags) { (void)h; (void)flags; return 1; }
int32_t GetMonitorInfoA(int32_t m, int32_t info) {
    (void)m;
    if (info) { uint32_t *p = (uint32_t *)(uintptr_t)(uint32_t)info; p[0] = 40; p[1] = 0; p[2] = 0;
                p[3] = (uint32_t)fake_w; p[4] = (uint32_t)fake_h; p[5] = 0; p[6] = 0;
                p[7] = (uint32_t)fake_w; p[8] = (uint32_t)fake_h; p[9] = 1; }
    return 1;
}
int32_t ChangeDisplaySettingsA(int32_t devmode, int32_t flags) { (void)devmode; (void)flags; return 0; }
int32_t EnumDisplaySettingsA(int32_t dev, int32_t mode, int32_t dm) {
    (void)dev;
    static const struct { uint32_t w, h; } modes[] = {
        { 1280, 720 }, { 1366, 768 }, { 1600, 900 }, { 1920, 1080 },
        { 1024, 768 }, { 800, 600 }, { 640, 480 }, { 1280, 1024 },
    };
    if (!dm) return 0;
    int nm = (int)(sizeof modes / sizeof modes[0]);
    int idx;
    if (mode == -1 || (uint32_t)mode == 0xFFFFFFFFu) idx = 0;   /* ENUM_CURRENT_SETTINGS */
    else { idx = mode; if (idx < 0 || idx >= nm) return 0; }
    uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)dm;
    memset(p + 32, 0, 124);                  /* clear fields after dmDeviceName[32] */
    *(uint16_t *)(p + 32) = 0x0401;          /* dmSpecVersion */
    *(uint16_t *)(p + 36) = 156;             /* dmSize */
    *(uint32_t *)(p + 40) = 0x00040000u | 0x00080000u | 0x00100000u | 0x00400000u;
    *(uint32_t *)(p + 104) = 32;             /* dmBitsPerPel */
    *(uint32_t *)(p + 108) = modes[idx].w;   /* dmPelsWidth */
    *(uint32_t *)(p + 112) = modes[idx].h;   /* dmPelsHeight */
    *(uint32_t *)(p + 120) = 60;             /* dmDisplayFrequency */
    return 1;
}
int32_t SystemParametersInfoA(int32_t act, int32_t p, int32_t pv, int32_t winini) {
    (void)p; (void)pv; (void)winini;
    if (act == 0x1003 && pv) *(uint32_t *)(uintptr_t)(uint32_t)pv = 1;   /* SPI_GETSCREENSAVEACTIVE-ish */
    return 1;
}
int32_t GetKeyboardLayout(int32_t tid) { (void)tid; return 0x04090409; }
int32_t ActivateKeyboardLayout(int32_t l, int32_t f) { (void)l; (void)f; return 1; }
int32_t GetForegroundWindow(void) { return g_wnd ? (int32_t)g_wnd : 1; }
int32_t IsIconic(int32_t h) { (void)h; return 0; }
int32_t IsWindowVisible(int32_t h) { (void)h; return 1; }
int32_t BringWindowToTop(int32_t h) { (void)h; return 1; }
int32_t FlashWindow(int32_t h, int32_t invert) { (void)h; (void)invert; return 0; }
int32_t SetTimer(int32_t h, int32_t id, int32_t ms, int32_t fn) { (void)h; (void)ms; (void)fn; return id ? id : 1; }
int32_t KillTimer(int32_t h, int32_t id) { (void)h; (void)id; return 1; }
int32_t MessageBoxA(int32_t h, int32_t text, int32_t caption, int32_t type) {
    (void)h; (void)type;
    char t[512], c[256];
    w32_a2u((uint32_t)text, t, sizeof t);
    w32_a2u((uint32_t)caption, c, sizeof c);
    w32_log("MessageBox(\"%s\": \"%s\")", c, t);
    return 1;
}
int32_t MessageBoxW(int32_t h, int32_t text, int32_t caption, int32_t type) {
    (void)h; (void)type;
    char t[512], c[256];
    w32_w2u_buf((uint32_t)text, t, sizeof t);
    w32_w2u_buf((uint32_t)caption, c, sizeof c);
    w32_log("MessageBoxW(\"%s\": \"%s\")", c, t);
    return 1;
}
