/* user32.c - window, message pump and input surface. Windows are SDL2 windows; handles are table indices. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "w32.h"

extern volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;

void w32_a2u(uint32_t asrc, char *dst, size_t cap);
uint32_t w32_w2u_buf(uint32_t wsrc, char *dst, uint32_t cap);
int w32_ht_add(void *obj, int kind);

static int fake_w, fake_h;
static uint32_t last_msg_result;
static int quit_posted;

int32_t RegisterClassA(int32_t cls) { (void)cls; return 1; }
int32_t RegisterClassExA(int32_t cls) { (void)cls; return 1; }
int32_t UnregisterClassA(int32_t a, int32_t b) { (void)a; (void)b; return 1; }
int32_t LoadCursorA(int32_t inst, int32_t name) { (void)inst; return name; }
int32_t LoadIconA(int32_t inst, int32_t name) { (void)inst; return name; }
int32_t SetCursor(int32_t c) { (void)c; return 1; }

int32_t CreateWindowExA(int32_t ex, int32_t cls, int32_t title, int32_t style, int32_t x, int32_t y,
                        int32_t w, int32_t h, int32_t parent, int32_t menu, int32_t inst, int32_t param) {
    (void)ex; (void)cls; (void)style; (void)x; (void)y; (void)parent; (void)menu; (void)inst; (void)param;
    char t[256];
    w32_a2u((uint32_t)title, t, sizeof t);
    fake_w = w;
    fake_h = h;
    w32_log("CreateWindowExA(\"%s\", %dx%d)", t, w, h);
    return w32_ht_add(NULL, 10);
}
int32_t CreateWindowExW(int32_t ex, int32_t cls, int32_t title, int32_t style, int32_t x, int32_t y,
                        int32_t w, int32_t h, int32_t parent, int32_t menu, int32_t inst, int32_t param) {
    (void)ex; (void)cls; (void)style; (void)x; (void)y; (void)parent; (void)menu; (void)inst; (void)param;
    fake_w = w;
    fake_h = h;
    return w32_ht_add(NULL, 10);
}
int32_t DestroyWindow(int32_t h) { (void)h; return 1; }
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
    if (rect) { uint32_t *r = (uint32_t *)(uintptr_t)rect; r[0] = 0; r[1] = 0; r[2] = (uint32_t)fake_w; r[3] = (uint32_t)fake_h; }
    return 1;
}
int32_t GetWindowRect(int32_t h, int32_t rect) { return GetClientRect(h, rect); }
int32_t ScreenToClient(int32_t h, int32_t pt) { (void)h; (void)pt; return 1; }
int32_t ClientToScreen(int32_t h, int32_t pt) { (void)h; (void)pt; return 1; }
int32_t GetDC(int32_t h) { (void)h; return 1; }
int32_t ReleaseDC(int32_t h, int32_t dc) { (void)h; (void)dc; return 1; }
int32_t SetWindowLongA(int32_t h, int32_t idx, int32_t v) { (void)h; (void)idx; (void)v; return 0; }
int32_t GetWindowLongA(int32_t h, int32_t idx) { (void)h; (void)idx; return 0; }
int32_t SetWindowTextA(int32_t h, int32_t s) { (void)h; (void)s; return 1; }
int32_t GetFocus(void) { return 1; }
int32_t SetFocus(int32_t h) { (void)h; return 1; }
int32_t SetForegroundWindow(int32_t h) { (void)h; return 1; }
int32_t SetActiveWindow(int32_t h) { (void)h; return 1; }
int32_t SetCapture(int32_t h) { (void)h; return 0; }
int32_t ReleaseCapture(void) { return 1; }
int32_t ClipCursor(int32_t r) { (void)r; return 1; }
int32_t SetCursorPos(int32_t x, int32_t y) { (void)x; (void)y; return 1; }
int32_t GetCursorPos(int32_t pt) { if (pt) { uint32_t *p = (uint32_t *)(uintptr_t)pt; p[0] = (uint32_t)fake_w / 2; p[1] = (uint32_t)fake_h / 2; } return 1; }
int32_t GetSystemMetrics(int32_t idx) {
    switch (idx) {
    case 0: return fake_w ? fake_w : 1280;      /* SM_CXSCREEN */
    case 1: return fake_h ? fake_h : 720;       /* SM_CYSCREEN */
    case 4: return 1;                            /* SM_CYCAPTION */
    case 5: return 4;                            /* SM_CXBORDER */
    default: return 0;
    }
}
int32_t GetKeyState(int32_t vk) { (void)vk; return 0; }
int32_t GetAsyncKeyState(int32_t vk) { (void)vk; return 0; }
int32_t MapVirtualKeyA(int32_t c, int32_t t) { (void)c; (void)t; return 0; }
int32_t TranslateMessage(int32_t msg) { (void)msg; return 1; }
int32_t DispatchMessageA(int32_t msg) { (void)msg; return 0; }
int32_t PostQuitMessage(int32_t code) { (void)code; quit_posted = 1; return 0; }
int32_t PostMessageA(int32_t h, int32_t msg, int32_t w, int32_t l) { (void)h; (void)msg; (void)w; (void)l; return 1; }
int32_t SendMessageA(int32_t h, int32_t msg, int32_t w, int32_t l) {
    (void)h; (void)msg; (void)w; (void)l;
    return (int32_t)last_msg_result;
}
int32_t DefWindowProcA(int32_t h, int32_t msg, int32_t w, int32_t l) { (void)h; (void)msg; (void)w; (void)l; return 0; }

/* PeekMessage: no pump yet (SDL integration comes with the display phase) */
int32_t PeekMessageA(int32_t msg, int32_t hwnd, int32_t min, int32_t max, int32_t remove) {
    (void)msg; (void)hwnd; (void)min; (void)max; (void)remove;
    return 0;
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
    if (info) { uint32_t *p = (uint32_t *)(uintptr_t)info; p[0] = 40; p[1] = 0; p[2] = 0;
                p[3] = (uint32_t)fake_w; p[4] = (uint32_t)fake_h; p[5] = 0; p[6] = 0;
                p[7] = (uint32_t)fake_w; p[8] = (uint32_t)fake_h; p[9] = 1; }
    return 1;
}
int32_t ChangeDisplaySettingsA(int32_t devmode, int32_t flags) { (void)devmode; (void)flags; return 0; }
int32_t EnumDisplaySettingsA(int32_t dev, int32_t mode, int32_t dm) { (void)dev; (void)mode; (void)dm; return 1; }
int32_t SystemParametersInfoA(int32_t act, int32_t p, int32_t pv, int32_t winini) {
    (void)p; (void)pv; (void)winini;
    if (act == 0x1003 && pv) *(uint32_t *)(uintptr_t)pv = 1;   /* SPI_GETSCREENSAVEACTIVE-ish */
    return 1;
}
int32_t GetKeyboardLayout(int32_t tid) { (void)tid; return 0x04090409; }
int32_t ActivateKeyboardLayout(int32_t l, int32_t f) { (void)l; (void)f; return 1; }
int32_t GetKeyboardState(int32_t buf) { if (buf) memset((void *)(uintptr_t)buf, 0, 256); return 1; }
int32_t ToUnicodeEx(int32_t vk, int32_t sc, int32_t state, int32_t buf, int32_t n, int32_t flags, int32_t lay) {
    (void)vk; (void)sc; (void)state; (void)n; (void)flags; (void)lay;
    if (buf) *(uint16_t *)(uintptr_t)buf = 0;
    return 0;
}
int32_t MapVirtualKeyExA(int32_t c, int32_t t, int32_t lay) { (void)c; (void)t; (void)lay; return 0; }
int32_t GetForegroundWindow(void) { return 1; }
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
