/* tmnt_wide.c - real widescreen for a 4:3 game: a wider horizontal field of view and a wider virtual 2D screen, nothing stretched.
 * The shape comes from W32_WIDE=<width>x<height>, which is also offered as a display mode (d3d9.c). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "w32.h"
extern __thread volatile uint32_t eax, esp;
int32_t f_exe_14ab50_orig(void), f_exe_12e4a0_orig(void);
#define F(a) (*(float *)(uintptr_t)(uint32_t)(a))
#define U(a) (*(uint32_t *)(uintptr_t)(uint32_t)(a))

int w32_wide_mode(uint32_t *w, uint32_t *h) {
    static int ok = -1; static unsigned mw, mh;
    if (ok < 0) { const char *e = getenv("W32_WIDE"); ok = e && sscanf(e, "%ux%u", &mw, &mh) == 2 && mw && mh; }
    if (ok) { *w = mw; *h = mh; }
    return ok;
}
/* how much wider than 4:3 the picture is */
float w32_wide_factor(void) {
    static float k;
    if (k == 0) { uint32_t w, h; k = w32_wide_mode(&w, &h) && w * 3 > h * 4 ? (float)w * 3 / ((float)h * 4) : 1; }
    return k;
}
/* RwCameraSetViewWindow(camera, half sizes): every game camera passes y = 0.75 x. Culling follows this window as well. */
int32_t f_exe_14ab50(void) {
    uint32_t cam = U(esp + 4), v = U(esp + 8);
    float x = F(v), y = F(v + 4), k = w32_wide_factor();
    int32_t r = f_exe_14ab50_orig();
    if (k > 1 && x > 0 && fabsf(y / x - 0.75f) < 0.005f) { F(cam + 0x68) = x * k; F(cam + 0x70) = 1 / (x * k); }
    return r;
}
/* the 2D layer places everything in units of a 640x480 screen centred on 0: keep the units square, add room left and right */
int32_t f_exe_12e4a0(void) {
    int32_t r = f_exe_12e4a0_orig();
    float k = w32_wide_factor();
    F(0x6a08d4) = -320 * k; F(0x6a08dc) = 640 * k;
    return r;
}
/* The game's frame limiter waits for 16 whole milliseconds with Sleep(). Next to a display that has its own rhythm this gives uneven
 * frames at 48-57 fps. Present keeps an exact 60 Hz deadline (d3d9_gles.inc), so nothing is left to wait for here. */
int32_t f_exe_1353a0_orig(void);
int32_t f_exe_1353a0(void) {
    static int keep = -1;
    if (keep < 0) keep = getenv("W32_KEEP_LIMITER") != NULL;
    if (keep) return f_exe_1353a0_orig();
    esp += 4;
    return 0;
}
/* Rt2dDeviceSetMetric(x, y, w, h): the text library's copy of the 640x480 screen */
int32_t f_exe_1b4c50_orig(void);
int32_t f_exe_1b4c50(void) {
    float k = w32_wide_factor();
    if (F(esp + 4) == -320 && F(esp + 12) == 640) { F(esp + 4) = -320 * k; F(esp + 12) = 640 * k; }
    return f_exe_1b4c50_orig();
}
/* Rt2dDeviceGetStep(xstep, ystep, origin): the 2D animations (title, world map, legends) measure the screen with it at 0x4fa300 and
 * stretch themselves to fit. Tell that one caller about the 4:3 part in the middle. */
int32_t f_exe_1b4b10_orig(void);
int32_t f_exe_1b4b10(void) {
    float k = w32_wide_factor();
    uint32_t ret = U(esp), a = U(esp + 4), b = U(esp + 8), c = U(esp + 12);
    int32_t r = f_exe_1b4b10_orig();
    if (k > 1 && ret == 0x4fa305) { F(a) /= k; F(b) /= k; F(c) /= k; }
    return r;
}
