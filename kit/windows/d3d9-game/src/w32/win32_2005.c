/* win32_2005.c - Win32 functions first needed by run 12 (names in w32_shims.py). */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "w32.h"
#define S(a) ((char *)(uintptr_t)(uint32_t)(a))
void w32_path_a(uint32_t g, char *out, size_t cap);

/* every user folder is <game folder>\UserData, so saves stay inside the port's data */
int32_t SHGetFolderPathA(int32_t hwnd, int32_t csidl, int32_t token, int32_t flags, int32_t out) {
    (void)hwnd; (void)token; (void)flags;
    if (!out) return (int32_t)0x80070057u;
    strcpy(S(out), "C:\\" W32_GAME_DIR "\\UserData");
    char h[1024]; w32_path_a((uint32_t)out, h, sizeof h);
    if (mkdir(h, 0755) && errno != EEXIST) w32_log("SHGetFolderPathA(%#x): cannot create %s", csidl, h);
    return 0;
}
int32_t SysStringLen(int32_t b) { return b ? (int32_t)(*(uint32_t *)S((uint32_t)b - 4) / 2) : 0; }
int32_t GetUserDefaultUILanguage(void) { return 0x409; }
int32_t BeginDeferWindowPos(int32_t n) { (void)n; return 1; }
int32_t DeferWindowPos(int32_t h, int32_t w, int32_t after, int32_t x, int32_t y, int32_t cx, int32_t cy, int32_t fl) { (void)w; (void)after; (void)x; (void)y; (void)cx; (void)cy; (void)fl; return h; }
int32_t EndDeferWindowPos(int32_t h) { (void)h; return 1; }
int32_t timeGetDevCaps(int32_t caps, int32_t n) { if (!caps || n < 8) return 97; ((uint32_t *)S(caps))[0] = 1; ((uint32_t *)S(caps))[1] = 1000000; return 0; }
