/* devctl.c - drive a running host build from a shell: W32_CTL=<dir> polls <dir>/cmd every 5 ms.
 * pad N MASK [X Y [RX RY]] sets pad N (buttons in hex, sticks in percent); ptap N MASK presses it for 5 frames.
 * mouse DX DY [DZ] | mdown B | mup B | click B (0 left, 1 right).
 * Lines: down DIK | up DIK | tap DIK | f N (wait N frames) | wait MS | shot NAME (writes <dir>/NAME.ppm). DIK in hex. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "w32.h"
#include "w32_pad.h"
extern int w32_key_hold[256];
char w32_shot_path[600];            /* Present writes the frame here and clears it */
volatile int w32_shot_req, w32_trace_req;    /* trace: log every draw of the next frame */
volatile int w32_rec;               /* frames still to record */
volatile unsigned w32_frames;      /* presents so far */
#if 1  /* does nothing unless W32_CTL is set, so it can stay in the Android library */
void w32_mouse_move(int dx, int dy, int dz); void w32_mouse_button(int b, int down);
__attribute__((weak)) void w32_touch(float x, float y);         /* the port's own: a finger tap at 0..1 of the screen */
__attribute__((weak)) void w32_touch_look(float dx, float dy); /* the port's own: a drag turns the camera by so many degrees */
__attribute__((weak)) void w32_menu_cursor(float x, float y);   /* the port's own: places the game's menu cursor */
static void frames(int n) { unsigned t = w32_frames + (unsigned)n; for (int i = 0; i < 20000 && (int)(t - w32_frames) > 0; i++) usleep(1000); }
static void *ctl(void *arg) {
    const char *dir = arg;
    char p[512], q[512], line[256];
    snprintf(p, sizeof p, "%s/cmd", dir); snprintf(q, sizeof q, "%s/cmd.run", dir);
    for (;;) {
        usleep(5000);
        if (rename(p, q)) continue;
        FILE *f = fopen(q, "r");
        while (f && fgets(line, sizeof line, f)) {
            char w[32] = "", a[128] = "";
            sscanf(line, "%31s %127s", w, a);
            unsigned k = strtoul(a, NULL, 16) & 255;
            if (!strcmp(w, "down")) w32_key_hold[k] = 0x80;
            else if (!strcmp(w, "up")) w32_key_hold[k] = 0;
            else if (!strcmp(w, "tap")) { w32_key_hold[k] = 0x80; frames(5); w32_key_hold[k] = 0; frames(5); }
            else if (!strcmp(w, "pad") || !strcmp(w, "ptap")) {
                unsigned n = 0, m = 0; int x = 0, y = 0;
                int rx = 0, ry = 0;
                sscanf(line, "%*s %u %x %d %d %d %d", &n, &m, &x, &y, &rx, &ry);
                W32Pad *p = &w32_pads[n & 3];
                p->buttons = m; p->axis[0] = x / 100.f; p->axis[1] = y / 100.f; p->axis[2] = rx / 100.f; p->axis[3] = ry / 100.f;
                if (w[1] == 't') { frames(5); p->buttons = 0; frames(5); }
            }
            else if (!strcmp(w, "mouse")) { int x = 0, y = 0, z = 0; sscanf(line, "%*s %d %d %d", &x, &y, &z); w32_mouse_move(x, y, z); frames(2); }
            else if (!strcmp(w, "mdown") || !strcmp(w, "mup")) { w32_mouse_button(atoi(a), w[1] == 'd'); frames(2); }
            else if (!strcmp(w, "click")) { w32_mouse_button(atoi(a), 1); frames(4); w32_mouse_button(atoi(a), 0); frames(4); }
            else if (!strcmp(w, "touch")) {   /* touch X Y (0..1000): cursor there, a frame later the click, as TouchView does */
                float x = 0, y = 0; sscanf(line, "%*s %f %f", &x, &y);
                if (w32_touch) { w32_touch(x / 1000, y / 1000); frames(40); }
                else if (w32_menu_cursor) { w32_menu_cursor(x / 1000, y / 1000); frames(4); w32_mouse_button(0, 1); frames(4); w32_mouse_button(0, 0); frames(4); }
            }
            else if (!strcmp(w, "look")) {    /* look DX DY: a finger drag for the camera, in degrees */
                float x = 0, y = 0; sscanf(line, "%*s %f %f", &x, &y);
                if (w32_touch_look) w32_touch_look(x, y);
                frames(1);
            }
            else if (!strcmp(w, "trace")) { w32_trace_req = 1; for (int i = 0; i < 1000 && w32_trace_req; i++) usleep(5000); }
            else if (!strcmp(w, "f")) frames(atoi(a));
            else if (!strcmp(w, "wait")) usleep(atoi(a) * 1000);
            else if (!strcmp(w, "rec")) {   /* rec NAME N: the next N frames as raw RGB in <dir>/NAME.rgb */
                int n = 0; sscanf(line, "%*s %*s %d", &n);
                snprintf(w32_shot_path, sizeof w32_shot_path, "%s/%s.rgb", dir, a);
                unlink(w32_shot_path); w32_rec = n;
                while (w32_rec > 0) usleep(2000);
            }
            else if (!strcmp(w, "shot")) {
                snprintf(w32_shot_path, sizeof w32_shot_path, "%s/%s.ppm", dir, a);
                w32_shot_req = 1;
                for (int i = 0; i < 1000 && w32_shot_req; i++) usleep(5000);
            }
            else if (w[0]) w32_log("devctl: unknown command '%s'", w);      /* a silent typo looks like a negative result (T40) */
        }
        if (f) fclose(f);
        unlink(q);
    }
    return NULL;
}
__attribute__((constructor)) void w32_devctl_start(void) {   /* an Android port calls it again after it has set the environment */
    static int on; const char *dir = getenv("W32_CTL");
    pthread_t t;
    if (!on && dir && *dir && (on = 1) && !pthread_create(&t, NULL, ctl, (void *)dir)) pthread_detach(t);
}
#endif
