/* flat_views.example.c - 4:3 menus, loading screens and movies that fill a wide screen without stretching (W70).
 * Example from run 11 (host: functionally tested at 1560x720): the rectangles and scales below belong to that game, replace them. Copy it into the port's src/w32/,
 * d3d9_gles.inc and d3d9_ffp.inc find w32_flat_frame() and w32_flat_views() by weak symbols. */
#include "../w32.h"
extern volatile unsigned w32_frames;
int game_in_menu(void);                       /* the port's own test: is the game showing its menu, a movie or a loading screen? */
void game_set_cursor(float x, float y);       /* 0..1 of the 4:3 picture */
int w32_flat_43 = 1;
/* ---- menus, loading screens and movies on a wide screen ----
 * All of them are laid out for 4:3. The renderer gives the rectangle of every 2D draw (0..1) and shows it where w32_flat_views says:
 * menu:    background picture enlarged until it covers the screen; top and bottom border keep their ends (logos) at the screen's corners and
 *          repeat their middle part; vines at the real edges; button column at the left, all other widgets in the middle, unstretched.
 * picture: loading screen, content from 11 % to 83 % of the height, enlarged until that fills the screen, the rest of the width stretched.
 * movie:   the video covers 10 % to 90 % of the height; enlarged the same way, a little cut off at the top and bottom. */
typedef struct { float x, y, w, h, clip0, clip1; } W32FlatView;
extern volatile int w32_flat;
enum { OTHER, MENU, PICTURE, MOVIE };
static int kind, strip, full, film, draws; static float asp = 4 / 3.f;
int w32_flat_frame(float aspect) {
    asp = aspect; kind = strip ? MENU : full && draws > 3 ? PICTURE : full || film ? MOVIE : OTHER; strip = full = film = draws = 0;      /* a loading screen has its bar on top, a movie is alone */
    return w32_frames && game_in_menu();
}
#define COLUMN .26f                                             /* side buttons: 56..204 of 800; panels start at 200 */
static int one(W32FlatView *v, float x, float y, float w, float h) { *v = (W32FlatView){x, y, w, h, 0, 1}; return 1; }
int w32_flat_views(const float r[4], int textured, W32FlatView *v, float aspect) {
    float R = (4 / 3.f) / aspect, w = r[2] - r[0], h = r[3] - r[1]; int wide = w > .98f; draws++;
    if (textured && wide && h > .1f && h < .2f && r[1] < .02f) strip = 1;
    if (textured && wide && h > .98f) full = 1; else if (textured && wide && h > .6f) film = 1;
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
        if (textured && r[2] > .99f && w < .14f && r[1] > .15f && r[1] < .18f && h > .15f) return one(v, 1 - R, 0, R, 1);     /* and at the right */
        if (r[0] < .24f && r[2] <= COLUMN) return one(v, 0, 0, R, 1);
    }
    return one(v, (1 - R) / 2, 0, R, 1);
}
void menu_cursor(float x, float y) {                              /* 0..1 of the screen; the reverse of the menu layout above */
    float R = (4 / 3.f) / asp;
    if (w32_flat && R < 1) {
        if (kind == MENU && x < COLUMN * R) x /= R;
        else { x = (x - (1 - R) / 2) / R; if (kind == MENU && x < .256f) x = 0; }       /* the gap must not press side buttons */
    }
    game_set_cursor(x < 0 ? 0 : x > 1 ? 1 : x, y < 0 ? 0 : y > 1 ? 1 : y);
}
