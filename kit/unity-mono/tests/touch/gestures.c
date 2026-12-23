/* gestures.c - src/col_touch.c against thousands of untidy two-finger gestures (one finger starts late, moves less, drifts, shakes). No game needed.
 * What a gesture counts as = what it did to the camera. Run: tests/touch/run.sh */
#include <stdio.h>
#include TOUCH_C
static unsigned fr; unsigned col_vk_frames(void) { return fr; } void col_perf_thread(int r) { (void)r; }
int col_game_mode(void) { return 0; } int col_game_over_ui(void) { return 0; }
void col_x11_inject(int a, int b, int c) { (void)a; (void)b; (void)c; } void col_x11_get_size(int *w, int *h) { *w = 2340; *h = 1080; }
static float yaw, zoom, tilt, way;
void col_cam(float y, float z, float t, float fx, float fy, float tx, float ty) { yaw += y; zoom += logf(z); tilt += t; if (t == 0) way += hypotf(tx - fx, ty - fy); }
void col_cam_end(void) {}
static float rnd(float a, float b) { return a + (b - a) * (float)drand48(); }
enum { G_TILT, G_TWIST, G_THUMB, G_PINCH, G_SIDE, G_N }; static const char *nm[] = {"slide up/down", "twist", "twist, thumb stays", "pinch", "slide sideways"};
static int one(int g) {     /* 1 = did what was meant */
    yaw = zoom = tilt = way = 0; float sp = rnd(220, 700), an = rnd(-.7f, 1.0f), cx = rnd(700, 1600), cy = rnd(450, 700), s = drand48() < .5 ? -1 : 1, len = rnd(130, 380), px[2], py[2], qx[2], qy[2];
    float lag = rnd(0, .35f), less = rnd(.55f, 1), drift = rnd(-.25f, .25f), turn = s * rnd(.35f, 1.1f), z = drand48() < .5 ? rnd(1.4f, 2.2f) : rnd(.45f, .7f), spread = rnd(-.08f, .08f), wob = rnd(-25, 25); int late = drand48() < .5, n = (int)rnd(8, 40);
    for (int i = 0; i < 2; i++) { px[i] = cx + (i ? 1 : -1) * cosf(an) * sp / 2; py[i] = cy + (i ? 1 : -1) * sinf(an) * sp / 2; col_touch(0, i, (int)px[i], (int)py[i]); if (drand48() < .5) { fr++; col_touch_tick(); } }
    for (int k = 1; k <= n; k++) {
        for (int i = 0; i < 2; i++) {
            float t = (float)k / (float)n; if (i == late) t = fmaxf(0, (t - lag) / (1 - lag)); t = t * t * (3 - 2 * t); float m = i == late ? less : 1, x = px[i], y = py[i];
            if (g == G_TILT) { y += s * len * m * t; x += (drift * len + (i ? 1 : -1) * spread * len) * t; }
            else if (g == G_SIDE) { x += s * len * m * t; y += drift * len * t; }
            else if (g == G_PINCH) { float f = 1 + (z - 1) * t * m, a = an + drift * .3f * t; x = cx + (i ? 1 : -1) * cosf(a) * sp / 2 * f + wob * t; y = cy + (i ? 1 : -1) * sinf(a) * sp / 2 * f + wob * t; }
            else if (g == G_TWIST) { float a = an + turn * t * m, f = 1 + spread * t; x = cx + (i ? 1 : -1) * cosf(a) * sp / 2 * f + wob * t; y = cy + (i ? 1 : -1) * sinf(a) * sp / 2 * f + wob * t; }
            else if (i) { float a = an + turn * t, f = 1 + spread * t; x = px[0] + cosf(a) * sp * f; y = py[0] + sinf(a) * sp * f; } else { x += wob * .5f * t; y += wob * .4f * t; }
            qx[i] = x + rnd(-2, 2); qy[i] = y + rnd(-2, 2); col_touch(1, i, (int)qx[i], (int)qy[i]);
        }
        fr++; col_touch_tick();
    }
    for (int i = 0; i < 2; i++) col_touch(2, i, (int)qx[i], (int)qy[i]);
    for (int k = 0; k < 6; k++) { fr++; col_touch_tick(); }
    float want = fabsf(turn) * 57.3f, ty = fabsf(yaw), tz = fabsf(zoom), tt = fabsf(tilt);
    if (g == G_TILT && getenv("WHY") && !(tt > len * .08f && ty < 6 && tz < .1f && tilt * s > 0)) printf("len %3.0f span %3.0f angle %4.0f lag %.2f less %.2f drift %5.2f spread %5.2f steps %2d: tilt %5.1f yaw %5.1f zoom %5.2f way %3.0f\n", len, sp, an * 57.3f, lag, less, drift, spread, n, tilt * s, yaw, zoom, way);
    if (g == G_TILT) return tt > len * .08f && ty < 6 && tz < .1f && tilt * s > 0;
    if (g == G_SIDE) return way > len * .5f && tt < 3 && ty < 12;
    if (g == G_PINCH) return tz > fabsf(logf(z)) * .5f && tt < 3;
    return ty > want * .5f && tt < 3 && yaw * turn > 0;
}
int main(void) {
    int bad = 0; for (int g = 0; g < G_N; g++) { int ok = 0, n = 4000; srand48(7 + g); for (int i = 0; i < n; i++) ok += one(g); double p = 100.0 * ok / n; bad |= p < 97; printf("%s %-20s %5.1f %% understood\n", p < 97 ? "FAIL" : "PASS", nm[g], p); }
    return bad;
}
