/* user32_extra.c - additional user32 boot-path shims (window sizing, clipboard, display devices, layered window). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "w32.h"

extern __thread volatile uint32_t eax;
int w32_ht_add(void *obj, int kind);
uint32_t w32_u2w_buf(const char *src, uint32_t wdst, uint32_t wcap);
extern int32_t GetCurrentProcessId(void);
extern int32_t GetCurrentThreadId(void);

int32_t AdjustWindowRectEx(int32_t rect, int32_t style, int32_t menu, int32_t ex) {
    (void)style; (void)menu; (void)ex; (void)rect;
    return 1;
}
int32_t GetWindowThreadProcessId(int32_t hwnd, int32_t pid_out) {
    (void)hwnd;
    if (pid_out) *(uint32_t *)(uintptr_t)(uint32_t)pid_out = (uint32_t)GetCurrentProcessId();
    return GetCurrentThreadId();
}
int32_t OpenClipboard(int32_t hwnd) { (void)hwnd; return 1; }
int32_t EmptyClipboard(void) { return 1; }
int32_t CloseClipboard(void) { return 1; }
int32_t SetClipboardData(int32_t fmt, int32_t hmem) { (void)fmt; return hmem; }
int32_t GetClipboardData(int32_t fmt) { (void)fmt; return 0; }
int32_t IsClipboardFormatAvailable(int32_t fmt) { (void)fmt; return 0; }
int32_t UpdateLayeredWindow(int32_t hwnd, int32_t hdcDst, int32_t dst, int32_t size, int32_t hdcSrc,
                            int32_t src, int32_t key, int32_t blend, int32_t flags) {
    (void)hwnd;(void)hdcDst;(void)dst;(void)size;(void)hdcSrc;(void)src;(void)key;(void)blend;(void)flags;
    return 1;
}
int32_t GetDesktopWindow(void) { return 1; }
int32_t GetProcessWindowStation(void) { return 1; }
int32_t GetUserObjectInformationW(int32_t h, int32_t idx, int32_t buf, int32_t len, int32_t needed) {
    (void)h;
    if (idx == 1) { /* UOI_FLAGS */
        if (needed) *(uint32_t *)(uintptr_t)(uint32_t)needed = 12;
        if (buf && len >= 12) { uint32_t *p = (uint32_t *)(uintptr_t)(uint32_t)buf; p[0] = 0; p[1] = 0; p[2] = 1; }
        return 1;
    }
    if (idx == 2) { /* UOI_NAME */
        const char *nm = "WinSta0";
        if (needed) *(uint32_t *)(uintptr_t)(uint32_t)needed = (uint32_t)(strlen(nm) + 1) * 2;
        if (buf && len >= (int)(strlen(nm) + 1) * 2) w32_u2w_buf(nm, (uint32_t)buf, (uint32_t)len / 2);
        return 1;
    }
    if (buf && len > 0) memset((void *)(uintptr_t)(uint32_t)buf, 0, (size_t)len);
    if (needed) *(uint32_t *)(uintptr_t)(uint32_t)needed = 0;
    return 1;
}
int32_t LockWorkStation(void) { return 1; }
int32_t EnumDisplayDevicesA(int32_t dev, int32_t num, int32_t dd, int32_t flags) {
    (void)dev; (void)flags;
    if (num != 0) return 0;
    if (dd) {
        uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)dd;
        memset(p, 0, 424);
        *(uint32_t *)(uintptr_t)(uint32_t)dd = 424;
        snprintf((char *)(p + 4), 32, "\\\\.\\DISPLAY1");
        snprintf((char *)(p + 36), 128, "w32 display");
        *(uint32_t *)(uintptr_t)(uint32_t)(dd + 164) = 0x5;   /* ATTACHED_TO_DESKTOP | PRIMARY_DEVICE */
    }
    return 1;
}
int32_t RegisterDeviceNotificationA(int32_t hwnd, int32_t filt, int32_t flags) {
    (void)hwnd; (void)filt; (void)flags;
    return w32_ht_add((void *)(uintptr_t)7, 31);
}
static int cursor_visible = 0;
int32_t ShowCursor(int32_t show) {
    if (show) cursor_visible++; else cursor_visible--;
    return show ? cursor_visible : cursor_visible;
}
int32_t LoadImageA(int32_t hinst, int32_t name, int32_t type, int32_t cx, int32_t cy, int32_t flags) {
    (void)hinst; (void)name; (void)cx; (void)cy; (void)flags;
    (void)type;
    return 0x900;
}
