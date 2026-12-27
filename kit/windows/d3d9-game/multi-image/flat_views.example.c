/* flat_views.example.c - run 11 (Far Cry): 4:3 menus split into parts, each enlarged into the free width of a phone screen (W70, W77), the same mapping for touch,
 * the loading screen shown ten times a second (W73), and the time of every load in the log. The rectangles, image offsets (build 1.40 hotfix) and the menu's
 * 800x600 units belong to this one game: record the rectangles of your game's draws first, then write its parts. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../w32.h"
#define U32(a) (*(volatile uint32_t *)(uintptr_t)(uint32_t)(a))
extern volatile unsigned w32_frames;
int w32_in_arena(uint32_t a);
static uint32_t csystem(uint32_t off) {
    static uint32_t slot;
    if (!w32_frames) return 0;                                  /* images are mapped and the game runs */
    if (!slot) for (int i = 0; i < w32_image_count; i++) if (!strcmp(w32_images[i].id, "game")) slot = w32_images[i].base + 0x116d28;
    uint32_t s = slot ? U32(slot) : 0;
    if (!s || !w32_in_arena(s) || !w32_in_arena(s + off)) return 0;
    uint32_t v = U32(s + off);
    return w32_in_arena(v) ? v : 0;
}
int fc_in_menu(void) { uint32_t g = csystem(0x2c10); return g ? *(volatile uint8_t *)(uintptr_t)(g + 0xc18) : 1; }
int w32_flat_43 = 1;
/* ---- menus, loading screens and movies on a wide screen ----
 * All of them are laid out for 4:3. The renderer gives the rectangle of every 2D draw (0..1) and shows it where w32_flat_views says:
 * menu:    background picture enlarged until it covers the screen; top and bottom border keep their ends (logos) at the screen's corners and
 *          repeat their middle part; vines at the real edges; button column at the left, panel at the right, questions in the middle, all enlarged (see zoom).
 * picture: loading screen, content from 11 % to 83 % of the height, enlarged until that fills the screen, the rest of the width stretched.
 * movie:   the video covers 10 % to 90 % of the height; enlarged the same way, a little cut off at the top and bottom. */
typedef struct { float x, y, w, h, clip0, clip1; } W32FlatView;
extern volatile int w32_flat;
enum { OTHER, MENU, PICTURE, MOVIE };
static int kind, strip, full, film, draws; static float asp = 4 / 3.f;
static float col_end, col_end_new;                              /* lower end of the side buttons, from the frame before */
static int dialog, dialog_shown, board, board_shown;                               /* a question lies over the menu */
static void loading(int on);
int w32_flat_frame(float aspect) {
    asp = aspect; kind = strip ? MENU : full && draws > 3 ? PICTURE : full || film ? MOVIE : OTHER; strip = full = film = draws = 0; dialog_shown = dialog; board_shown = board; dialog = board = 0; col_end = col_end_new; col_end_new = 0;      /* a loading screen has its bar on top, a movie is alone */
    loading(kind == PICTURE);
    return w32_frames && fc_in_menu();
}
/* The engine redraws the loading screen for every object it loads, about a thousand times per level, and every frame shown waits for the display.
 * Ten a second are enough to see the bar move. The log gets the time of every load. */
static int64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
extern unsigned fc_compiled;                                  /* helper processes started (shader compiler) */
static unsigned load_c0; static int64_t load_t0, load_last, load_shown; static int load_n, load_skipped;
static void loading(int on) {
    int64_t t = now_ms();
    if (on) { if (!load_t0) { load_t0 = t; load_n = load_skipped = 0; load_c0 = fc_compiled; } load_last = t; load_n++; }
    else if (load_t0 && t - load_last > 3000) { w32_log("LOAD: loading screen for %.1f s, %d frames, %d not shown, %u shaders compiled", (load_last - load_t0) / 1000., load_n, load_skipped, fc_compiled - load_c0); load_t0 = 0; }
}
static int hide;                                                /* the frame being drawn will not be shown: its draws are left out too */
int w32_skip_present(void) {
    static int all = -1; if (all < 0) all = getenv("W32_ALL_FRAMES") != 0;
    int r = hide && kind == PICTURE; int64_t t = now_ms();
    if (kind != PICTURE || all) { hide = 0; return 0; }
    if (r) load_skipped++; else load_shown = t;
    hide = t - load_shown < 100; return r;
}
/* ---- zoom ----
 * The menu is drawn for a monitor: on a phone its texts are 2 mm high. The 4:3 picture leaves a third of a wide screen empty, so the menu is
 * split into parts and each part is enlarged into that room. A point p of the 4:3 picture is shown at a + b * p. */
#define COLUMN .26f                                             /* side buttons: 56..204 of 800; panels start at 200 */
typedef struct { float ax, bx, ay, by; } Part;
static int by_touch; static float cur_x, cur_y;
static float R43(void) { return (4 / 3.f) / asp; }
static Part column(void) {                                      /* side buttons: as large as their number allows */
    float R = R43(), end = col_end > .25f ? col_end : .627f, z = .78f / (end - .2f), m = .27f / (.255f * R); if (z > m) z = m; if (z > 1.7f) z = 1.7f; if (z < 1) z = 1;
    return (Part){-.03f * R * z, R * z, .185f - .2f * z, z};
}
static Part panel(void) {                                       /* 200..780 x 90..510, against the right edge */
    float R = R43(), z = .69f / (.725f * R); if (z > 1.4f) z = 1.4f; if (z < 1) z = 1;
    return (Part){.985f - .975f * R * z, R * z, .5f - .5f * z, z};
}
static Part middle(void) { float R = R43(), z = 1.55f; return (Part){.5f - .5f * R * z, R * z, .5f - .5f * z, z}; }      /* questions and messages */
static int put(W32FlatView *v, Part p) { *v = (W32FlatView){p.ax, p.ay, p.bx, p.by, 0, 1}; return 1; }
static int one(W32FlatView *v, float x, float y, float w, float h) { *v = (W32FlatView){x, y, w, h, 0, 1}; return 1; }
int w32_flat_views(const float r[4], int textured, W32FlatView *v, float aspect) {
    float R = (4 / 3.f) / aspect, w = r[2] - r[0], h = r[3] - r[1]; int wide = w > .98f; draws++;
    if (kind == MENU && by_touch && textured && fabsf(r[0] - cur_x) < .002f && fabsf(r[1] - cur_y) < .002f && fabsf(w - .03f) < .002f && fabsf(h - .04f) < .002f) return -1;      /* no arrow under a finger */
    if (kind == MENU && strip && wide && h > .98f && !textured) dialog = 1;
    if (textured && wide && h > .1f && h < .2f && r[1] < .02f) strip = 1;
    if (textured && wide && h > .98f) full = 1; else if (textured && wide && h > .6f) film = 1;
    if (kind == PICTURE && hide) return -1;
    if (kind == PICTURE || kind == MOVIE) {
        float s = kind == PICTURE ? 1.32f : 1.45f, mid = kind == PICTURE ? .47f : .5f; if (s > 1 / R) s = 1 / R;
        return one(v, 0, wide && h > .98f && !textured ? 0 : .5f - mid * s, 1, wide && h > .98f && !textured ? 1 : s);
    }
    if (kind == MENU) {
        if (wide && h > .6f) return textured ? one(v, 0, .5f - .5f / R, 1, 1 / R) : one(v, 0, 0, 1, 1);
        if (wide && textured && h > .1f && h < .2f && (r[1] < .02f || r[3] > .98f)) {
            float a = r[1] < .02f ? 466 / 1024.f : 324 / 1024.f, b = r[1] < .02f ? 758 / 1024.f : 664 / 1024.f;       /* the part whose ends fit each other */
            int k = (int)((1 - R) / ((b - a) * R) + .5f), n = 0; if (k < 1) k = 1; if (k > 6) k = 6;
            float len = (1 - R) / k, vw = len / (b - a);
            v[n++] = (W32FlatView){0, 0, R, 1, 0, b * R};
            for (int i = 0; i < k; i++) { float x = b * R + i * len; v[n++] = (W32FlatView){x - a * vw, 0, vw, 1, x, x + len}; }
            v[n++] = (W32FlatView){1 - R, 0, R, 1, b * R + 1 - R, 1};
            return n;
        }
        if (h > .7f && r[0] < .01f && w < .1f) return one(v, 0, 0, R, 1);                          /* vine at the left */
        if (textured && r[2] > .99f && w < .14f && r[1] > .15f && r[1] < .18f && h > .15f) return board_shown ? -1 : one(v, 1 - R, 0, R, 1);     /* and at the right */
        if (dialog) return put(v, middle());
        if (!textured && fabsf(r[0] - .25f) < .004f && fabsf(w - .725f) < .006f && h > .6f) board = 1;      /* the panel of a page; vine and version text would lie on it */
        if (r[3] < .16f) return board_shown ? -1 : one(v, 1 - R, 0, R, 1);                                             /* version text */
        if (r[0] < .24f && r[2] <= COLUMN) { if (r[3] > col_end_new) col_end_new = r[3]; return put(v, column()); }
        return put(v, panel());
    }
    return one(v, (1 - R) / 2, 0, R, 1);
}
static void cursor(float x, float y) {                         /* 0..1 of the screen; the reverse of the menu layout above */
    float R = R43();
    if (w32_flat && R < 1 && kind == MENU) {
        Part p = dialog_shown ? middle() : column();
        if (!dialog_shown && x >= p.ax + p.bx * COLUMN) p = panel();
        float left = !dialog_shown && x >= column().ax + column().bx * COLUMN ? 1 : 0;
        x = (x - p.ax) / p.bx; y = (y - p.ay) / p.by;
        if (left && x < .25f) x = y = 0;                        /* the gap must not press side buttons */
    } else if (w32_flat && R < 1) x = (x - (1 - R) / 2) / R;
    uint32_t in = csystem(0x2708); if (!in) return;
    cur_x = x = x < 0 ? 0 : x > 1 ? 1 : x; cur_y = y = y < 0 ? 0 : y > 1 ? 1 : y;
    *(volatile float *)(uintptr_t)(in + 0x338 + 0xb4) = x * 800; *(volatile float *)(uintptr_t)(in + 0x338 + 0xb8) = y * 600;
}
void w32_menu_cursor(float x, float y) { by_touch = 1; cursor(x, y); }
void fc_pad_cursor(float x, float y) { by_touch = 0; cursor(x, y); }
int fc_screen(void) { return !fc_in_menu() ? 0 : kind == MOVIE ? 2 : kind == PICTURE ? 3 : 1; }      /* 0 the game, 1 a menu, 2 a movie, 3 loading */
