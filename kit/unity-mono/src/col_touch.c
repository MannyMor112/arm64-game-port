/* col_touch.c - fingers -> what the game understands (mouse buttons, wheel). Android passes raw touches, the test input file does too ("tdown/tmove/tup id x y").
 *   one finger:  tap = click; drag over the world = grab the ground and move the camera (right button), with a short glide after a flick;
 *                drag over windows and panels = left drag (lists, sliders); long press = right click (closes a panel, leaves a mode)
 *   placing a building: tap or drag puts the preview there, a second tap on it (or the app's tick button) builds
 *   painting modes (priority tiles, terrain, bridges): one finger drags with the left button
 *   two fingers: the ground stays under them: pinch = zoom, twist = turn, slide = move, all at once; both straight up/down = tilt. This moves the
 *                game's camera itself (col_cam, col_ui.c): with mouse input the game cannot zoom while it turns and drops the first 10 pixels.
 *                Over windows a pinch is the wheel. One finger may leave and come back (thumb stays, the other finger turns again).
 * Runs once per frame on the thread that polls X events; what the game is doing (mode, pointer over UI) comes from col_ui.c. At most one button
 * change per frame, so the game sees every press at any frame rate. */
#include "cd_rt.h"
#include "col_x11.h"
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int col_game_mode(void);        /* InputManager's mode, -1 = no running game */
void col_cam(float yaw, float zoom, float tilt, float fx, float fy, float tx, float ty); void col_cam_end(void);   /* move the game's camera; pixels, degrees */
int col_game_over_ui(void);     /* the pointer is over a panel, a button or an open window */
unsigned col_vk_frames(void); void col_perf_thread(int role);
enum { IDLE, WAIT, LEFT, PAN, GHOST, TWO, REST, GLIDE, DEAD };
struct ev { int act, id; float x, y; double t; };
static struct ev g_ev[256]; static unsigned g_er, g_ew; static pthread_mutex_t g_lk = PTHREAD_MUTEX_INITIALIZER;
static struct { int type, a, b; } g_out[256]; static unsigned g_or, g_ow;
static struct { int id; float x, y; } g_f[2]; static int g_nf;
static int g_st, g_frames, g_btn, g_kind, g_turn, g_zoom; static double g_t0, g_park, g_last;
static float g_x0, g_y0, g_px, g_py, g_gx, g_gy, g_span, g_ang, g_mx, g_my, g_vx, g_vy, g_s0, g_a0; static float g_lift, g_fx, g_fy; static int g_gset, g_gmode = -1, g_sw, g_sh; static struct { float x, y; } g_b[2], g_w[2]; static float g_dy, g_dz;
static struct { float x, y; double t; } g_tr[8]; static unsigned g_ntr;

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
void col_touch(int act, int id, int x, int y) {         /* any thread; act: 0 down, 1 move, 2 up, 3 cancel everything */
    pthread_mutex_lock(&g_lk);
    if (act == 1 && g_ew != g_er) for (unsigned i = g_ew; i != g_er; i--) { struct ev *e = &g_ev[(i - 1) % 256]; if (e->act != 1) break; if (e->id == id) { e->x = (float)x; e->y = (float)y; e->t = now(); pthread_mutex_unlock(&g_lk); return; } }
    if (g_ew - g_er < 256) g_ev[g_ew++ % 256] = (struct ev){act, id, (float)x, (float)y, now()};
    pthread_mutex_unlock(&g_lk);
}
static void out(int type, int a, int b) { if (g_ow - g_or < 256) { g_out[g_ow % 256].type = type; g_out[g_ow % 256].a = a; g_out[g_ow++ % 256].b = b; } }
static void move(float x, float y) {
    x = fminf(fmaxf(x, 1), (float)g_sw - 2); y = fminf(fmaxf(y, 1), (float)g_sh - 2); g_px = x; g_py = y;
    if (g_ow != g_or && g_out[(g_ow - 1) % 256].type == COLX_MOVE) { g_out[(g_ow - 1) % 256].a = (int)x; g_out[(g_ow - 1) % 256].b = (int)y; } else out(COLX_MOVE, (int)x, (int)y);
}
static void press(int b) { out(COLX_BUTTON, b, 1); g_btn = b; }
static void release(void) { if (g_btn) out(COLX_BUTTON, g_btn, 0); g_btn = 0; }
static void click(int b) { out(COLX_BUTTON, b, 1); out(COLX_BUTTON, b, 0); }
static int building(int m) { return m == 1 || m == 14; }
/* modes in which the game itself drags with the left button: sculpting, bridge, priority tiles, the map editor's brushes */
static int painting(int m) { return m == 4 || m == 6 || m == 7 || m == 8 || m == 10 || (m >= 15 && m <= 17) || (m >= 19 && m <= 23) || (m >= 25 && m <= 27) || (m >= 30 && m <= 32) || m == 34 || m == 35 || m == 39 || m == 40; }
void col_touch_place(void) { pthread_mutex_lock(&g_lk); if (g_ew - g_er < 256) g_ev[g_ew++ % 256] = (struct ev){4, 0, 0, 0, now()}; pthread_mutex_unlock(&g_lk); }   /* the app's tick button */
void col_touch_cancel(void) { pthread_mutex_lock(&g_lk); if (g_ew - g_er < 256) g_ev[g_ew++ % 256] = (struct ev){5, 0, 0, 0, now()}; pthread_mutex_unlock(&g_lk); }  /* its cross */

static void park_in(double s) { g_park = now() + s; }
enum { UNSURE, FREE, TILT, WHEEL };
static float wrap(float a) { while (a > 180) a -= 360; while (a < -180) a += 360; return a; }
static void two_geo(float *s, float *a, float *mx, float *my) {
    float dx = g_f[1].x - g_f[0].x, dy = g_f[1].y - g_f[0].y;
    *s = fmaxf(hypotf(dx, dy), 1); *a = atan2f(dy, dx) * 57.29578f; *mx = (g_f[0].x + g_f[1].x) / 2; *my = (g_f[0].y + g_f[1].y) / 2;
}
static void two_begin(void) {       /* the pointer is where the first finger is; two_move waits until the game has said what is there */
    g_st = TWO; g_kind = UNSURE; g_turn = g_zoom = 0; g_dy = 0; g_dz = 1; g_frames = 0;
    for (int i = 0; i < 2; i++) { g_b[i].x = g_f[i].x; g_b[i].y = g_f[i].y; }
    two_geo(&g_span, &g_ang, &g_mx, &g_my); g_s0 = g_span; g_a0 = g_ang;
}
static int parallel(float ax, float ay, float bx, float by, float h) {      /* both fingers up, or both down, side by side */
    float lo = fminf(fabsf(ay), fabsf(by)), hi = fmaxf(fabsf(ay), fabsf(by));
    return ay * by > 0 && lo > h * 0.009f && lo > 0.3f * hi && fabsf(ay + by) > 1.25f * fabsf(ax + bx) && fabsf(bx - ax) < 0.7f * fabsf(ay + by);
}
static void two_move(void) {        /* once per frame, with the newest place of both fingers */
    float s, a, mx, my, h = (float)g_sh; two_geo(&s, &a, &mx, &my);
    if (g_frames < 3) return;
    float ax = g_f[0].x - g_b[0].x, ay = g_f[0].y - g_b[0].y, bx = g_f[1].x - g_b[1].x, by = g_f[1].y - g_b[1].y;
    float rel = hypotf(bx - ax, by - ay), cx = fabsf(ax + bx) / 2, cy = fabsf(ay + by) / 2;     /* against each other, together */
    float turned = fabsf(wrap(a - g_a0)) / 57.29578f * g_s0, spread = fabsf(s - g_s0);           /* both as ways in pixels */
    if (g_kind == UNSURE) {
        int m = col_game_mode();
        if (m < 0 || col_game_over_ui()) g_kind = WHEEL;
        else {
            float la = hypotf(ax, ay), lb = hypotf(bx, by), lo = fminf(la, lb), hi = fmaxf(la, lb); int up = la >= lb ? fabsf(ay) > 0.8f * fabsf(ax) : fabsf(by) > 0.8f * fabsf(bx);
            if (parallel(ax, ay, bx, by, h)) g_kind = TILT;
            else if (lo > h * 0.008f && ax * bx + ay * by < 0) { if (rel < h * 0.018f) return; g_kind = FREE; }     /* against each other */
            else if (hi > h * (up ? 0.055f : 0.02f) && lo < 0.3f * hi) g_kind = FREE;      /* one finger rests; one that goes up or down may only be the first of two */
            else if (cx > h * 0.035f && cx > cy) g_kind = FREE;
            else if (hi > h * 0.10f) g_kind = FREE;
            else return;
        }
        for (int i = 0; i < 2; i++) { g_w[i].x = g_f[i].x; g_w[i].y = g_f[i].y; }
        if (g_kind == FREE) { if (rel > h * 0.018f) { if (turned >= spread) g_turn = 1; else g_zoom = 1; } }
        if (building(m) && g_gset) move(g_gx, g_gy);        /* the preview goes back to its place */
    }
    if (g_kind == WHEEL) {
        for (int k = 0; k < 6 && s > g_span * 1.10f; k++) { out(COLX_WHEEL, 1, 0); g_span *= 1.10f; }
        for (int k = 0; k < 6 && s < g_span / 1.10f; k++) { out(COLX_WHEEL, -1, 0); g_span /= 1.10f; }
        return;
    }
    /* not decided for good: hardly turned or zoomed so far, and now both go up or down side by side */
    if (g_kind == FREE && fabsf(wrap(a - g_a0)) < 22 && fabsf(logf(s / g_s0)) < 0.35f) {
        float wx = g_f[0].x - g_w[0].x, wy = g_f[0].y - g_w[0].y, vx = g_f[1].x - g_w[1].x, vy = g_f[1].y - g_w[1].y;
        if (parallel(wx, wy, vx, vy, h) && fabsf(wy + vy) > h * 0.05f && fabsf(wy + vy) > 1.6f * fabsf(wx + vx)) {      /* take back the little turn the first finger made on its own; the tilt follows in the next frame, from where it began */
            g_kind = TILT; g_my = (g_w[0].y + g_w[1].y) / 2; if (g_dy != 0 || g_dz != 1) { col_cam(-g_dy, 1 / g_dz, 0, mx, my, mx, my); g_dy = 0; g_dz = 1; return; }
        }
        else if (hypotf(wx + vx, wy + vy) > h * 0.16f) for (int i = 0; i < 2; i++) { g_w[i].x = g_f[i].x; g_w[i].y = g_f[i].y; }
    }
    if (g_kind == TILT && rel > h * 0.10f && rel > 1.1f * cy) { g_kind = FREE; g_turn = turned >= spread; g_zoom = !g_turn; g_span = s; g_ang = a; g_mx = mx; g_my = my; }   /* it was a twist or a pinch after all */
    if (g_kind == TILT) { if (my != g_my) col_cam(0, 1, (my - g_my) * 0.16f * 1080 / h, mx, my, mx, my); g_mx = mx; g_my = my; return; }
    /* a pinch always turns a little and a twist always spreads a little: the second of the two joins in once it is clearly meant */
    if (!g_turn) { if (fabsf(wrap(a - g_a0)) > 9 && turned > h * 0.03f) g_turn = 1; g_ang = a; }
    if (!g_zoom) { if (fabsf(logf(s / g_s0)) > 0.14f && spread > h * 0.03f) g_zoom = 1; g_span = s; }
    float tw = wrap(a - g_ang), z = s / g_span; if (s < h * 0.05f) tw = 0;     /* fingers nearly on top of each other have no direction */
    if (tw != 0 || z != 1 || mx != g_mx || my != g_my) { col_cam(tw, z, 0, g_mx, g_my, mx, my); g_dy += tw; g_dz *= z; }
    g_ang = a; g_span = s; g_mx = mx; g_my = my;
}
static void track(float x, float y, double t) { g_tr[g_ntr++ % 8].x = x; g_tr[(g_ntr - 1) % 8].y = y; g_tr[(g_ntr - 1) % 8].t = t; }
/* the camera drag: the pointer stays in the lower part of the screen; at its upper limit it lets go and grips lower down again. A right button that
 * went up without 10 pixels of way would leave the build mode, so every grip gets its way at once. */
static void pan_to(float x, float y) {
    float lim = (float)g_sh * 0.40f, w = fmaxf((float)g_sh * 0.026f, 12);
    while (y + g_lift < lim) { move(x, lim); release(); g_lift += (float)g_sh * 0.30f; move(x, lim + (float)g_sh * 0.30f + w); press(3); }
    move(x, y + g_lift);
}
static void decide(void) {      /* one finger moved: what does it drag? */
    int m = col_game_mode(), ui = m < 0 || col_game_over_ui(); float r = (float)g_sh * 0.3f;
    if (ui || painting(m)) { g_st = LEFT; move(g_x0, g_y0); press(1); }
    else if (building(m) && g_gset && hypotf(g_x0 - g_gx, g_y0 - g_gy) < r) { g_st = GHOST; }
    else {      /* the game keeps the ground under the pointer; far away, near the horizon, a small way is half the island: the pointer grabs the ground lower down (pan_to) */
        g_lift = fmaxf(0, (float)g_sh * 0.62f - g_y0); g_st = PAN; move(g_x0, g_y0 + g_lift); press(3); g_ntr = 0;
    }
}
static void on_event(const struct ev *e) {
    int m = col_game_mode(), k = -1; float slop = (float)g_sh * 0.028f;
    for (int i = 0; i < g_nf; i++) if (g_f[i].id == e->id) k = i;
    switch (e->act) {
    case 0:
        g_park = 0;
        if (g_st == GLIDE) { release(); g_st = IDLE; }
        if (g_nf == 2 || k >= 0) return;
        g_f[g_nf].id = e->id; g_f[g_nf].x = e->x; g_f[g_nf++].y = e->y;
        if (g_nf == 1) {
            if (m != g_gmode) { g_gmode = m; g_gset = 0; }
            g_st = WAIT; g_t0 = e->t; g_frames = 0; g_x0 = e->x; g_y0 = e->y; move(e->x, e->y);
        } else if (g_st != DEAD) { release(); two_begin(); }
        return;
    case 1:
        if (k < 0) return;
        g_f[k].x = e->x; g_f[k].y = e->y;
        if ((g_st == WAIT || g_st == REST) && g_frames >= 2 && hypotf(e->x - g_x0, e->y - g_y0) > slop) decide();
        if (g_st == LEFT) move(e->x, e->y);
        if (g_st == PAN) { pan_to(e->x, e->y); track(e->x, e->y, e->t); }
        if (g_st == GHOST) move(g_gx + e->x - g_x0, g_gy + e->y - g_y0);
        return;
    case 2: case 3:
        if (k < 0 && e->act == 2) return;
        if (e->act == 3) g_nf = 0; else { if (k == 0) g_f[0] = g_f[1]; g_nf--; }
        if (g_st == TWO) {      /* the finger that stays may go on moving the ground, or wait for the other one */
            if (g_kind > UNSURE && g_kind < WHEEL) col_cam_end();
            if (g_nf) { g_st = REST; g_frames = 0; g_x0 = g_f[0].x; g_y0 = g_f[0].y; if (!building(m)) move(g_x0, g_y0); } else { g_st = IDLE; park_in(0.15); }
            return;
        }
        if (g_st == REST && !g_nf) { g_st = IDLE; park_in(0.15); return; }
        if (g_nf) return;
        if (g_st == WAIT && e->act == 2) {
            g_st = IDLE;
            if (building(m) && !col_game_over_ui()) {
                if (g_gset && hypotf(g_x0 - g_gx, g_y0 - g_gy) < (float)g_sh * 0.085f) { move(g_gx, g_gy); click(1); }
                else { g_gset = 1; g_gx = g_x0; g_gy = g_y0; }
                return;
            }
            click(1); park_in(m < 0 || col_game_over_ui() ? 1.5 : 0.6); return;
        }
        if (g_st == GHOST) { g_gx = g_px; g_gy = g_py; g_st = IDLE; return; }
        if (g_st == PAN) {
            if (building(m)) { release(); g_st = IDLE; move(e->x, e->y); g_gset = 1; g_gx = g_px; g_gy = g_py; return; }
            else if (g_ntr >= 3) {
                unsigned n = g_ntr < 8 ? g_ntr : 8; int l = (int)((g_ntr - 1) % 8), f = l;
                for (unsigned i = 0; i < n; i++) if (e->t - g_tr[i].t < 0.12 && g_tr[i].t < g_tr[f].t) f = (int)i;
                double dt = g_tr[l].t - g_tr[f].t; g_vx = g_vy = 0;
                if (dt > 0.02 && e->t - g_tr[l].t < 0.06) { g_vx = (float)((g_tr[l].x - g_tr[f].x) / dt); g_vy = (float)((g_tr[l].y - g_tr[f].y) / dt); }
                if (hypotf(g_vx, g_vy) > (float)g_sh * 0.6f) { g_st = GLIDE; g_last = e->t; g_fx = e->x; g_fy = e->y; return; }
            }
        }
        release(); if (g_st == PAN && m > 0) move(e->x, e->y);       /* laying a road: the preview belongs under the finger */
        g_st = IDLE; park_in(0.15);
        return;
    case 4: if (building(m)) { g_gset = 1; click(1); } return;
    case 5: click(3); return;
    }
}
/* 1 = a frame has passed since the last call */
void col_touch_tick(void) {
    static unsigned lf; unsigned f = col_vk_frames(); if (f == lf) return; lf = f;
    if (f) col_perf_thread(0);
    if (g_ew == g_er && g_or == g_ow && g_st == IDLE && !g_park) return;
    col_x11_get_size(&g_sw, &g_sh); g_frames++; double t = now();
    for (;;) {
        pthread_mutex_lock(&g_lk); int have = g_er != g_ew; struct ev e = g_ev[g_er % 256];
        if (have && e.act != 0 && e.act < 4 && g_st == WAIT && g_frames < 3 && !(e.act == 1 && g_nf == 1 && hypotf(e.x - g_x0, e.y - g_y0) < (float)g_sh * 0.028f)) have = 0;   /* the game first has to say what is under the finger */
        int lift = have && g_st == TWO && e.act != 1 && e.act < 4; if (lift && g_frames < 3) have = 0;
        if (have) g_er++;
        pthread_mutex_unlock(&g_lk); if (!have) break;
        if (lift && g_nf == 2) two_move();         /* a finger lifts: first everything both did until then, else a slow frame would lose it */
        on_event(&e);
    }
    if (g_st == TWO && g_nf == 2) two_move();
    if (g_st == WAIT && t - g_t0 > 0.5 && g_frames >= 3) { g_st = DEAD; click(3); }
    if (g_st == DEAD && !g_nf) { g_st = IDLE; park_in(0.1); }
    if (g_st == GLIDE) {
        float dt = (float)fmin(t - g_last, 0.1), k = expf(-dt / 0.22f); g_last = t; float x = g_fx += g_vx * dt, y = g_fy += g_vy * dt; g_vx *= k; g_vy *= k;
        if (hypotf(g_vx, g_vy) < (float)g_sh * 0.06f || x < 2 || x > (float)g_sw - 3 || y + g_lift > (float)g_sh - 3) { release(); g_st = IDLE; park_in(0.15); } else pan_to(x, y);
    }
    /* afterwards the pointer leaves the place: no tooltip or highlight stays behind (not while a road or a building is being laid out) */
    if (g_park && t > g_park && g_st == IDLE && g_or == g_ow) { g_park = 0; int m = col_game_mode(); if (m <= 0 || m == 29) move((float)g_sw - 2, (float)g_sh * 0.36f); }
    for (int moved = 0; g_or != g_ow;) {
        int ty = g_out[g_or % 256].type; if (ty == COLX_BUTTON && !g_out[g_or % 256].b && moved) break;       /* the way first, the release in the next frame: otherwise a quick flick is lost */
        moved |= ty == COLX_MOVE; col_x11_inject(ty, g_out[g_or % 256].a, g_out[g_or % 256].b); g_or++; if (ty == COLX_BUTTON) break;
    }
}
