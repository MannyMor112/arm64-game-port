/* col_x11.c - minimal Xlib for the SDL2 that is linked statically into UnityPlayer.so (one display, one game window).
 *
 * SDL dlopen()s libX11.so.6 and dlsym()s its entry points; col_dlopen/col_dlsym (mono_bridge.c) hand out these functions
 * when COL_FAKEX=1 (always on Android). Optional extension libraries (Xrandr, Xi, Xcursor, Xss, Xinerama, Xxf86vm) are
 * reported missing, SDL then uses core X only. X structures have the LP64 Xlib layout on both sides.
 * Input comes from col_x11_inject() (Android UI thread, or COL_INPUT_SCRIPT on Linux). The Vulkan surface is made by
 * vk_host.c from col_x11_native_window(). Keycodes are evdev+8 so that SDL recognises its "xfree86 2" table. */
#define _GNU_SOURCE
#include "cd_rt.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/Xatom.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>
#include "col_x11.h"

#define ROOT 0x101
#define FIRST_WIN 0x200
#define NWIN 64
static struct { int used, x, y, w, h, mapped; long mask; } g_wins[NWIN];
static Window g_main;                       /* last mapped top-level window: gets the input */
static Screen g_screen; static Visual g_visual; static Display *g_dpy; static Depth g_depth;
static int g_sw = 1280, g_sh = 720, g_px, g_py; static unsigned g_btn; static char g_keys[32];
static Window g_focus = ROOT;
static pthread_mutex_t g_lk = PTHREAD_MUTEX_INITIALIZER;

#define QN 4096
static XEvent g_q[QN]; static int g_qn; static unsigned long g_serial = 1;
static void push(XEvent *e) {
    pthread_mutex_lock(&g_lk);
    e->xany.serial = g_serial++; e->xany.display = g_dpy;
    if (e->type == MotionNotify && g_qn && g_q[g_qn - 1].type == MotionNotify) g_q[g_qn - 1] = *e;
    else if (g_qn < QN) g_q[g_qn++] = *e;
    pthread_mutex_unlock(&g_lk);
}
static void drop(int i) { memmove(&g_q[i], &g_q[i + 1], sizeof g_q[0] * (size_t)(g_qn - i - 1)); g_qn--; }
static Time now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (Time)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
static int wi(Window w) { long i = (long)w - FIRST_WIN; return i >= 0 && i < NWIN && g_wins[i].used ? (int)i : -1; }

/* ---- keyboard: US evdev layout, keycode = evdev code + 8 ---- */
static const struct { unsigned char kc; unsigned short ks, sh; } KM[] = {
    {9, XK_Escape, 0}, {10, '1', '!'}, {11, '2', '@'}, {12, '3', '#'}, {13, '4', '$'}, {14, '5', '%'}, {15, '6', '^'}, {16, '7', '&'},
    {17, '8', '*'}, {18, '9', '('}, {19, '0', ')'}, {20, '-', '_'}, {21, '=', '+'}, {22, XK_BackSpace, 0}, {23, XK_Tab, 0},
    {24, 'q', 'Q'}, {25, 'w', 'W'}, {26, 'e', 'E'}, {27, 'r', 'R'}, {28, 't', 'T'}, {29, 'y', 'Y'}, {30, 'u', 'U'}, {31, 'i', 'I'},
    {32, 'o', 'O'}, {33, 'p', 'P'}, {34, '[', '{'}, {35, ']', '}'}, {36, XK_Return, 0}, {37, XK_Control_L, 0}, {38, 'a', 'A'},
    {39, 's', 'S'}, {40, 'd', 'D'}, {41, 'f', 'F'}, {42, 'g', 'G'}, {43, 'h', 'H'}, {44, 'j', 'J'}, {45, 'k', 'K'}, {46, 'l', 'L'},
    {47, ';', ':'}, {48, '\'', '"'}, {49, '`', '~'}, {50, XK_Shift_L, 0}, {51, '\\', '|'}, {52, 'z', 'Z'}, {53, 'x', 'X'},
    {54, 'c', 'C'}, {55, 'v', 'V'}, {56, 'b', 'B'}, {57, 'n', 'N'}, {58, 'm', 'M'}, {59, ',', '<'}, {60, '.', '>'}, {61, '/', '?'},
    {62, XK_Shift_R, 0}, {64, XK_Alt_L, 0}, {65, ' ', ' '}, {66, XK_Caps_Lock, 0}, {67, XK_F1, 0}, {68, XK_F2, 0}, {69, XK_F3, 0},
    {70, XK_F4, 0}, {71, XK_F5, 0}, {72, XK_F6, 0}, {73, XK_F7, 0}, {74, XK_F8, 0}, {75, XK_F9, 0}, {76, XK_F10, 0}, {95, XK_F11, 0},
    {96, XK_F12, 0}, {104, XK_KP_Enter, 0}, {105, XK_Control_R, 0}, {108, XK_Alt_R, 0}, {110, XK_Home, 0}, {111, XK_Up, 0},
    {112, XK_Prior, 0}, {113, XK_Left, 0}, {114, XK_Right, 0}, {115, XK_End, 0}, {116, XK_Down, 0}, {117, XK_Next, 0},
    {118, XK_Insert, 0}, {119, XK_Delete, 0}, {127, XK_Pause, 0},
};
static KeySym ks_of(unsigned kc, int shift) {
    for (unsigned i = 0; i < sizeof KM / sizeof KM[0]; i++) if (KM[i].kc == kc) return shift && KM[i].sh ? KM[i].sh : KM[i].ks;
    return NoSymbol;
}
static unsigned kc_of(KeySym ks, int *shift) {
    for (unsigned i = 0; i < sizeof KM / sizeof KM[0]; i++) {
        if (KM[i].ks == ks) { if (shift) *shift = 0; return KM[i].kc; }
        if (KM[i].sh && KM[i].sh == ks) { if (shift) *shift = 1; return KM[i].kc; }
    }
    return 0;
}
static unsigned mods(void) { return ((g_keys[50 >> 3] >> (50 & 7)) & 1 ? ShiftMask : 0) | ((g_keys[37 >> 3] >> (37 & 7)) & 1 ? ControlMask : 0) | g_btn; }

/* ---- injected input, any thread. Coordinates are window pixels ---- */
static void key(unsigned kc, int down) {
    XEvent e; memset(&e, 0, sizeof e); e.type = down ? KeyPress : KeyRelease;
    e.xkey.window = g_main; e.xkey.root = ROOT; e.xkey.time = now_ms(); e.xkey.x = e.xkey.x_root = g_px; e.xkey.y = e.xkey.y_root = g_py;
    e.xkey.state = mods(); e.xkey.keycode = kc; e.xkey.same_screen = True;
    if (down) g_keys[kc >> 3] |= (char)(1 << (kc & 7)); else g_keys[kc >> 3] &= (char)~(1 << (kc & 7));
    push(&e);
}
static void motion(int x, int y) {
    g_px = x < 0 ? 0 : x >= g_sw ? g_sw - 1 : x; g_py = y < 0 ? 0 : y >= g_sh ? g_sh - 1 : y;
    XEvent e; memset(&e, 0, sizeof e); e.type = MotionNotify; e.xmotion.window = g_main; e.xmotion.root = ROOT; e.xmotion.time = now_ms();
    e.xmotion.x = e.xmotion.x_root = g_px; e.xmotion.y = e.xmotion.y_root = g_py; e.xmotion.state = mods(); e.xmotion.same_screen = True;
    push(&e);
}
static void button(unsigned b, int down) {
    XEvent e; memset(&e, 0, sizeof e); e.type = down ? ButtonPress : ButtonRelease; e.xbutton.window = g_main; e.xbutton.root = ROOT;
    e.xbutton.time = now_ms(); e.xbutton.x = e.xbutton.x_root = g_px; e.xbutton.y = e.xbutton.y_root = g_py; e.xbutton.state = mods();
    e.xbutton.button = b; e.xbutton.same_screen = True;
    if (b <= 5) { unsigned m = Button1Mask << (b - 1); g_btn = down ? g_btn | m : g_btn & ~m; }
    push(&e);
}
void col_x11_inject(int type, int a, int b) {
    if (!g_main) return;
    switch (type) {
    case COLX_KEY: { int sh = 0; unsigned kc = kc_of((KeySym)a, &sh); if (!kc) return;
        if (sh && b) key(50, 1); key(kc, b); if (sh && !b) key(50, 0); break; }
    case COLX_BUTTON: button((unsigned)a, b); break;
    case COLX_MOVE: motion(a, b); break;
    case COLX_WHEEL: button(a > 0 ? 4 : 5, 1); button(a > 0 ? 4 : 5, 0); break;
    case COLX_FOCUS: { XEvent e; memset(&e, 0, sizeof e); e.type = a ? FocusIn : FocusOut; e.xfocus.window = g_main; e.xfocus.mode = NotifyNormal;
        e.xfocus.detail = NotifyNonlinear; g_focus = a ? g_main : ROOT; push(&e); break; }
    case COLX_CLOSE: { XEvent e; memset(&e, 0, sizeof e); e.type = ClientMessage; e.xclient.window = g_main; e.xclient.format = 32;
        e.xclient.message_type = col_x11_atom("WM_PROTOCOLS"); e.xclient.data.l[0] = (long)col_x11_atom("WM_DELETE_WINDOW"); push(&e); break; }
    }
}
void col_x11_set_size(int w, int h) { if (w > 0 && h > 0) { g_sw = w; g_sh = h; } }
void col_x11_get_size(int *w, int *h) { *w = g_sw; *h = g_sh; }

static int cmd_of(const char *c) { return !strcmp(c, "key") ? COLX_KEY : !strcmp(c, "btn") ? COLX_BUTTON : !strcmp(c, "move") ? COLX_MOVE : !strcmp(c, "wheel") ? COLX_WHEEL : COLX_FOCUS; }
/* COL_INPUT_FILE=path: "cmd a b" lines appended while the game runs (scripts/input.sh) */
void col_probe_now(void);
static void live_input(void) {
    static FILE *f; static int init;
    if (!init) { init = 1; const char *e = getenv("COL_INPUT_FILE"); if (e && !(f = fopen(e, "a+"))) cd_log("COL_INPUT_FILE: cannot open %s", e); if (f) rewind(f); }
    if (!f) return;
    char l[128], c[16]; int a, b, d;
    while (fgets(l, sizeof l, f)) if (a = b = d = 0, sscanf(l, "%15[a-z] %i %i %i", c, &a, &b, &d) >= 2) { cd_log("input: %s %d %d", c, a, b); if (!strcmp(c, "probe")) col_probe_now();
        else if (!strcmp(c, "counts")) { void cd_native_counts(int), col_cb_counts(int); cd_native_counts(a); col_cb_counts(a); }
        else if (c[0] == 't' && (!strcmp(c, "tdown") || !strcmp(c, "tmove") || !strcmp(c, "tup"))) col_touch(c[1] == 'd' ? 0 : c[1] == 'm' ? 1 : 2, a, b, d);
        else if (!strcmp(c, "tplace")) col_touch_place();
        else if (!strcmp(c, "tcancel")) col_touch_cancel();
        else if (!strcmp(c, "frames")) { unsigned col_vk_frames(void); cd_log("frames: %u", col_vk_frames()); }
        else if (!strcmp(c, "pmip")) { void col_pmip(void); col_pmip(); }
        else if (!strcmp(c, "uidump")) { extern int col_ui_dump; col_ui_dump = 1; }
        else if (!strcmp(c, "nodraw")) { void col_vk_nodraw(int); col_vk_nodraw(a); }
#ifndef __ANDROID__
        else if (!strcmp(c, "lose")) { void col_vk_host_lose(int); col_vk_host_lose(a); }
#endif
        else col_x11_inject(cmd_of(c), a, b); }
    clearerr(f);
}
/* COL_INPUT_SCRIPT="ms:cmd:a:b,..." (ms since the first event poll) cmd = key|btn|move|wheel|focus */
static void script(void) {
    live_input(); col_touch_tick();
    static char *s; static int init; static Time t0;
    if (!init) { init = 1; const char *e = getenv("COL_INPUT_SCRIPT"); s = e ? strdup(e) : NULL; t0 = now_ms(); }
    while (s && *s) {
        long t; char c[16] = ""; int a = 0, b = 0;
        if (sscanf(s, "%ld:%15[a-z]:%i:%i", &t, c, &a, &b) < 2) { cd_log("COL_INPUT_SCRIPT: cannot parse '%s'", s); s = NULL; return; }
        if ((long)(now_ms() - t0) < t) return;
        int ty = cmd_of(c);
        cd_log("input script %ld ms: %s %d %d", t, c, a, b); col_x11_inject(ty, a, b);
        s = strchr(s, ','); if (s) s++;
    }
}

/* ---- atoms and properties ---- */
#define NATOM 1024
static char *g_atom[NATOM]; static int g_natom;
Atom col_x11_atom(const char *n) {
    static const char *pre[] = {0, "PRIMARY", "SECONDARY", "ARC", "ATOM", "BITMAP", "CARDINAL"};
    pthread_mutex_lock(&g_lk);
    if (!g_natom) { for (int i = 1; i < 7; i++) g_atom[i] = strdup(pre[i]); g_atom[31] = strdup("STRING"); g_atom[33] = strdup("WINDOW"); g_natom = 100; }
    Atom r = 0;
    for (int i = 1; i < g_natom && !r; i++) if (g_atom[i] && !strcmp(g_atom[i], n)) r = (Atom)i;
    if (!r && g_natom < NATOM) { g_atom[g_natom] = strdup(n); r = (Atom)g_natom++; }
    pthread_mutex_unlock(&g_lk); return r;
}
static Atom f_XInternAtom(Display *d, const char *n, Bool only) { (void)d; (void)only; return col_x11_atom(n); }
static int f_XInternAtoms(Display *d, char **n, int c, Bool only, Atom *r) { (void)d; (void)only; for (int i = 0; i < c; i++) r[i] = col_x11_atom(n[i]); return 1; }
static char *f_XGetAtomName(Display *d, Atom a) { (void)d; return strdup(a < (Atom)g_natom && g_atom[a] ? g_atom[a] : ""); }
#define NPROP 256
static struct { Window w; Atom p, type; int fmt; unsigned long n; void *data; } g_prop[NPROP];
static size_t esz(int fmt) { return fmt == 32 ? sizeof(long) : (size_t)fmt / 8; }
static void prop_event(Window w, Atom p, int st) { XEvent e; memset(&e, 0, sizeof e); e.type = PropertyNotify; e.xproperty.window = w; e.xproperty.atom = p; e.xproperty.time = now_ms(); e.xproperty.state = st; push(&e); }
static int f_XChangeProperty(Display *d, Window w, Atom p, Atom t, int fmt, int mode, const unsigned char *data, int n) {
    (void)d; int f = -1; if (n < 0) return 0;
    for (int i = 0; i < NPROP; i++) { if (g_prop[i].data && g_prop[i].w == w && g_prop[i].p == p) { f = i; break; } if (!g_prop[i].data && f < 0) f = i; }
    if (f < 0) return 0;
    size_t z = esz(fmt), old = mode == PropModeReplace || !g_prop[f].data || g_prop[f].fmt != fmt ? 0 : g_prop[f].n;
    char *b = calloc(1, (old + (size_t)n) * z + 8);
    if (mode == PropModePrepend) { memcpy(b, data, (size_t)n * z); if (old) memcpy(b + (size_t)n * z, g_prop[f].data, old * z); }
    else { if (old) memcpy(b, g_prop[f].data, old * z); if (n) memcpy(b + old * z, data, (size_t)n * z); }
    free(g_prop[f].data); g_prop[f].w = w; g_prop[f].p = p; g_prop[f].type = t; g_prop[f].fmt = fmt; g_prop[f].n = old + (size_t)n; g_prop[f].data = b;
    prop_event(w, p, PropertyNewValue); return 1;
}
static int f_XDeleteProperty(Display *d, Window w, Atom p) {
    (void)d; for (int i = 0; i < NPROP; i++) if (g_prop[i].data && g_prop[i].w == w && g_prop[i].p == p) { free(g_prop[i].data); g_prop[i].data = NULL; prop_event(w, p, PropertyDelete); }
    return 1;
}
static int f_XGetWindowProperty(Display *d, Window w, Atom p, long off, long len, Bool del, Atom req, Atom *t, int *fmt, unsigned long *n, unsigned long *after, unsigned char **out) {
    *t = None; *fmt = 0; *n = 0; *after = 0; *out = NULL;
    for (int i = 0; i < NPROP; i++) if (g_prop[i].data && g_prop[i].w == w && g_prop[i].p == p) {
        *t = g_prop[i].type; *fmt = g_prop[i].fmt;
        if (req != AnyPropertyType && req != g_prop[i].type) { *after = g_prop[i].n * (unsigned long)g_prop[i].fmt / 8; return Success; }
        unsigned long from = (unsigned long)off * 32 / (unsigned)g_prop[i].fmt, mx = (unsigned long)len * 32 / (unsigned)g_prop[i].fmt, k = g_prop[i].n > from ? g_prop[i].n - from : 0;
        if (k > mx) { *after = (k - mx) * (unsigned)g_prop[i].fmt / 8; k = mx; }
        size_t z = esz(g_prop[i].fmt); *out = calloc(1, k * z + 8); memcpy(*out, (char *)g_prop[i].data + from * z, k * z); *n = k;
        if (del && !*after) f_XDeleteProperty(d, w, p);
        return Success;
    }
    return Success;
}

/* ---- display, visuals ---- */
static void wm_init(Display *d);
static Display *f_XOpenDisplay(const char *n) {
    (void)n; if (g_dpy) return g_dpy;
    col_x11_host_open(&g_sw, &g_sh);
    _XPrivDisplay d = calloc(1, 4096);
    g_visual.visualid = 0x21; g_visual.class = TrueColor; g_visual.red_mask = 0xff0000; g_visual.green_mask = 0xff00; g_visual.blue_mask = 0xff;
    g_visual.bits_per_rgb = 8; g_visual.map_entries = 256; g_depth.depth = 24; g_depth.nvisuals = 1; g_depth.visuals = &g_visual;
    g_screen.display = (Display *)d; g_screen.root = ROOT; g_screen.width = g_sw; g_screen.height = g_sh; g_screen.mwidth = g_sw / 6 + 1; g_screen.mheight = g_sh / 6 + 1;
    g_screen.ndepths = 1; g_screen.depths = &g_depth; g_screen.root_depth = 24; g_screen.root_visual = &g_visual; g_screen.white_pixel = 0xffffff; g_screen.cmap = 0x20;
    d->fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK); d->proto_major_version = 11; d->vendor = (char *)"The X.Org Foundation"; d->release = 12101000; d->nscreens = 1; d->screens = &g_screen;
    d->display_name = (char *)":0"; d->min_keycode = 8; d->max_keycode = 255; d->byte_order = 0; d->bitmap_unit = 32; d->bitmap_pad = 32; d->max_request_size = 65535;
    g_dpy = (Display *)d; wm_init(g_dpy); cd_log("x11: display %dx%d", g_sw, g_sh);
    return g_dpy;
}
static int f_XInitThreads(void) { return 1; }
static char *f_XDisplayName(const char *n) { return (char *)(n && *n ? n : ":0"); }
static char *f_XDisplayString(Display *d) { (void)d; return (char *)":0"; }
static XVisualInfo *mkvi(XVisualInfo *v) {
    memset(v, 0, sizeof *v); v->visual = &g_visual; v->visualid = 0x21; v->depth = 24; v->class = TrueColor; v->red_mask = 0xff0000; v->green_mask = 0xff00;
    v->blue_mask = 0xff; v->colormap_size = 256; v->bits_per_rgb = 8; return v;
}
static XVisualInfo *f_XGetVisualInfo(Display *d, long m, XVisualInfo *t, int *n) {
    (void)d; if (((m & VisualIDMask) && t->visualid != 0x21) || ((m & VisualDepthMask) && t->depth != 24) || ((m & VisualClassMask) && t->class != TrueColor)) { *n = 0; return NULL; }
    *n = 1; return mkvi(malloc(sizeof(XVisualInfo)));
}
static Status f_XMatchVisualInfo(Display *d, int s, int depth, int cls, XVisualInfo *v) { (void)d; (void)s; if (depth != 24 || cls != TrueColor) return 0; mkvi(v); return 1; }
static VisualID f_XVisualIDFromVisual(Visual *v) { return v ? v->visualid : 0; }
static XPixmapFormatValues *f_XListPixmapFormats(Display *d, int *n) { (void)d; XPixmapFormatValues *p = calloc(2, sizeof *p); p[0].depth = 24; p[0].bits_per_pixel = 32; p[0].scanline_pad = 32; p[1].depth = 1; p[1].bits_per_pixel = 1; p[1].scanline_pad = 32; *n = 2; return p; }
static int f_XFree(void *p) { free(p); return 1; }

/* ---- windows ---- */
static void configure(Window w) {
    int i = wi(w); if (i < 0) return; XEvent e; memset(&e, 0, sizeof e); e.type = ConfigureNotify; e.xconfigure.event = e.xconfigure.window = w;
    e.xconfigure.x = g_wins[i].x; e.xconfigure.y = g_wins[i].y; e.xconfigure.width = g_wins[i].w; e.xconfigure.height = g_wins[i].h; push(&e);
}
static Window f_XCreateWindow(Display *d, Window parent, int x, int y, unsigned w, unsigned h, unsigned bw, int depth, unsigned cls, Visual *v, unsigned long vm, XSetWindowAttributes *a) {
    (void)d; (void)parent; (void)x; (void)y; (void)bw; (void)depth; (void)cls; (void)v;
    for (int i = 0; i < NWIN; i++) if (!g_wins[i].used) {
        g_wins[i].used = 1; g_wins[i].x = g_wins[i].y = 0; g_wins[i].w = (int)w; g_wins[i].h = (int)h; g_wins[i].mapped = 0; g_wins[i].mask = a && (vm & CWEventMask) ? a->event_mask : 0;
        cd_log("x11: window %#x %ux%u", FIRST_WIN + i, w, h); return (Window)(FIRST_WIN + i);
    }
    return 0;
}
static void wm_apply(Display *d, Window w);
static int f_XMapWindow(Display *d, Window w) {
    int i = wi(w); if (i < 0) return 0;
    if (g_wins[i].mapped) return 1;
    g_wins[i].mapped = 1; g_main = w; g_focus = w; XEvent e;
    memset(&e, 0, sizeof e); e.type = MapNotify; e.xmap.event = e.xmap.window = w; push(&e);
    configure(w); wm_apply(d, w);
    memset(&e, 0, sizeof e); e.type = VisibilityNotify; e.xvisibility.window = w; push(&e);
    memset(&e, 0, sizeof e); e.type = Expose; e.xexpose.window = w; e.xexpose.width = g_wins[i].w; e.xexpose.height = g_wins[i].h; push(&e);
    memset(&e, 0, sizeof e); e.type = EnterNotify; e.xcrossing.window = w; e.xcrossing.root = ROOT; e.xcrossing.time = now_ms(); e.xcrossing.x = g_px; e.xcrossing.y = g_py; e.xcrossing.mode = NotifyNormal; e.xcrossing.detail = NotifyNonlinear; e.xcrossing.same_screen = True; e.xcrossing.focus = True; push(&e);
    col_x11_inject(COLX_FOCUS, 1, 0); cd_log("x11: window %#lx mapped", (long)w); return 1;
}
static int f_XWithdrawWindow(Display *d, Window w, int s) { (void)d; (void)s; int i = wi(w); if (i < 0) return 0; if (g_wins[i].mapped) { g_wins[i].mapped = 0; XEvent e; memset(&e, 0, sizeof e); e.type = UnmapNotify; e.xunmap.event = e.xunmap.window = w; push(&e); } return 1; }
static int f_XDestroyWindow(Display *d, Window w) { f_XWithdrawWindow(d, w, 0); int i = wi(w); if (i >= 0) g_wins[i].used = 0; if (g_main == w) g_main = 0; return 1; }
static int f_XResizeWindow(Display *d, Window w, unsigned ww, unsigned h) { (void)d; int i = wi(w); if (i < 0) return 0; g_wins[i].w = (int)ww; g_wins[i].h = (int)h; configure(w); return 1; }
static int f_XMoveWindow(Display *d, Window w, int x, int y) { (void)d; (void)x; (void)y; configure(w); return 1; }
static Status f_XGetWindowAttributes(Display *d, Window w, XWindowAttributes *a) {
    (void)d; int i = wi(w); memset(a, 0, sizeof *a); a->width = i < 0 ? g_sw : g_wins[i].w; a->height = i < 0 ? g_sh : g_wins[i].h; a->depth = 24; a->visual = &g_visual; a->root = ROOT;
    a->class = InputOutput; a->colormap = 0x20; a->map_state = i < 0 || g_wins[i].mapped ? IsViewable : IsUnmapped; a->screen = &g_screen; if (i >= 0) a->your_event_mask = g_wins[i].mask; return 1;
}
static int f_XSelectInput(Display *d, Window w, long m) { (void)d; int i = wi(w); if (i >= 0) g_wins[i].mask = m; return 1; }
static Bool f_XTranslateCoordinates(Display *d, Window s, Window t, int x, int y, int *dx, int *dy, Window *c) { (void)d; (void)s; (void)t; *dx = x; *dy = y; if (c) *c = None; return True; }
static Status f_XQueryTree(Display *d, Window w, Window *r, Window *p, Window **c, unsigned *n) { (void)d; (void)w; *r = ROOT; *p = ROOT; *c = NULL; *n = 0; return 1; }
static Bool f_XQueryPointer(Display *d, Window w, Window *r, Window *c, int *rx, int *ry, int *wx, int *wy, unsigned *m) { (void)d; (void)w; *r = ROOT; *c = g_main; *rx = *wx = g_px; *ry = *wy = g_py; *m = mods(); return True; }
static int f_XWarpPointer(Display *d, Window s, Window t, int sx, int sy, unsigned sw, unsigned sh, int x, int y) { (void)d; (void)s; (void)sx; (void)sy; (void)sw; (void)sh; if (t == None) { x += g_px; y += g_py; } motion(x, y); return 1; }
static int f_XGetInputFocus(Display *d, Window *w, int *rv) { (void)d; *w = g_focus; *rv = RevertToParent; return 1; }
static int f_XQueryKeymap(Display *d, char *k) { (void)d; memcpy(k, g_keys, 32); return 1; }
static Status f_XGetWMNormalHints(Display *d, Window w, XSizeHints *h, long *s) { (void)d; (void)w; memset(h, 0, sizeof *h); *s = 0; return 1; }
static Status f_one(void) { return 1; }

/* ---- a minimal EWMH window manager: without _NET_SUPPORTING_WM_CHECK SDL takes its legacy (override-redirect) full-screen path ---- */
#define WMWIN 0x300
static void wm_init(Display *d) {
    long w = WMWIN; Atom a = col_x11_atom("_NET_SUPPORTING_WM_CHECK");
    f_XChangeProperty(d, ROOT, a, 33, 32, PropModeReplace, (unsigned char *)&w, 1); f_XChangeProperty(d, WMWIN, a, 33, 32, PropModeReplace, (unsigned char *)&w, 1);
}
static void wm_apply(Display *d, Window w) {      /* full screen = the whole display */
    Atom t, fs = col_x11_atom("_NET_WM_STATE_FULLSCREEN"); int f, i = wi(w); unsigned long n, r; unsigned char *b;
    if (i < 0) return;
    f_XGetWindowProperty(d, w, col_x11_atom("_NET_WM_STATE"), 0, 64, False, 4, &t, &f, &n, &r, &b);
    for (unsigned long k = 0; b && k < n; k++) if (((Atom *)(void *)b)[k] == fs && (g_wins[i].w != g_sw || g_wins[i].h != g_sh)) { g_wins[i].w = g_sw; g_wins[i].h = g_sh; configure(w); }
    free(b);
}
static void wm_state(Display *d, XClientMessageEvent *m) {
    Atom t, cur[32], p = col_x11_atom("_NET_WM_STATE"); int f, c = 0; unsigned long n, r; unsigned char *b;
    f_XGetWindowProperty(d, m->window, p, 0, 32, False, 4, &t, &f, &n, &r, &b);
    for (unsigned long k = 0; b && k < n && c < 28; k++) cur[c++] = ((Atom *)(void *)b)[k];
    free(b);
    for (int q = 1; q <= 2; q++) {
        Atom x = (Atom)m->data.l[q]; int at = -1; if (!x) continue;
        for (int k = 0; k < c; k++) if (cur[k] == x) at = k;
        if (at < 0 && m->data.l[0]) cur[c++] = x; else if (at >= 0 && m->data.l[0] != 1) cur[at] = cur[--c];
    }
    f_XChangeProperty(d, m->window, p, 4, 32, PropModeReplace, (unsigned char *)cur, c); wm_apply(d, m->window);
}

/* ---- events ---- */
static int f_XPending(Display *d) { (void)d; script(); return g_qn; }
static int f_XEventsQueued(Display *d, int m) { (void)m; return f_XPending(d); }
static int f_XNextEvent(Display *d, XEvent *e) {
    for (;;) { f_XPending(d); pthread_mutex_lock(&g_lk); if (g_qn) { *e = g_q[0]; drop(0); pthread_mutex_unlock(&g_lk); return 0; } pthread_mutex_unlock(&g_lk); usleep(2000); }
}
static int f_XPeekEvent(Display *d, XEvent *e) { for (;;) { f_XPending(d); if (g_qn) { *e = g_q[0]; return 0; } usleep(2000); } }
typedef Bool (*pred)(Display *, XEvent *, XPointer);
static Bool f_XCheckIfEvent(Display *d, XEvent *e, pred p, XPointer a) {
    f_XPending(d);
    for (int i = 0; i < g_qn; i++) { XEvent t = g_q[i]; if (p(d, &t, a)) { pthread_mutex_lock(&g_lk); *e = t; drop(i); pthread_mutex_unlock(&g_lk); return True; } }   /* only one consumer thread; producers append */
    return False;
}
static int f_XIfEvent(Display *d, XEvent *e, pred p, XPointer a) { while (!f_XCheckIfEvent(d, e, p, a)) usleep(2000); return 0; }
static Bool f_XCheckTypedWindowEvent(Display *d, Window w, int ty, XEvent *e) { (void)d; for (int i = 0; i < g_qn; i++) if (g_q[i].type == ty && g_q[i].xany.window == w) { pthread_mutex_lock(&g_lk); *e = g_q[i]; drop(i); pthread_mutex_unlock(&g_lk); return True; } return False; }
static Status f_XSendEvent(Display *d, Window w, Bool pr, long m, XEvent *e) { (void)pr; (void)m; if (w == ROOT && e->type == ClientMessage && e->xclient.message_type == col_x11_atom("_NET_WM_STATE")) wm_state(d, &e->xclient); if (wi(w) >= 0) { XEvent t = *e; t.xany.send_event = True; push(&t); } return 1; }

/* ---- keyboard ---- */
static KeySym f_XKeycodeToKeysym(Display *d, unsigned kc, int idx) { (void)d; return ks_of(kc & 255, idx); }
static KeySym f_XkbKeycodeToKeysym(Display *d, unsigned kc, int group, int level) { (void)d; (void)group; return ks_of(kc & 255, level); }
static unsigned f_XKeysymToKeycode(Display *d, KeySym k) { (void)d; return kc_of(k, NULL); }
static KeySym f_XLookupKeysym(XKeyEvent *e, int i) { return ks_of(e->keycode, i); }
static int f_XDisplayKeycodes(Display *d, int *a, int *b) { (void)d; *a = 8; *b = 255; return 1; }
static int f_XLookupString(XKeyEvent *e, char *b, int n, KeySym *ks, void *st) {
    (void)st; KeySym k = ks_of(e->keycode, e->state & ShiftMask ? 1 : 0); if (ks) *ks = k;
    int c = k >= 32 && k < 127 ? (int)k : k == XK_Return ? '\r' : k == XK_BackSpace ? 8 : k == XK_Tab ? 9 : k == XK_Escape ? 27 : k == XK_Delete ? 127 : 0;
    if (!c || n < 1) return 0;
    b[0] = (char)c; if (n > 1) b[1] = 0; return 1;
}
static char *f_XKeysymToString(KeySym k) { static __thread char b[2]; if (k > 32 && k < 127) { b[0] = (char)k; b[1] = 0; return b; } return NULL; }
static XModifierKeymap *f_XGetModifierMapping(Display *d) { (void)d; XModifierKeymap *m = calloc(1, sizeof *m); m->max_keypermod = 1; m->modifiermap = calloc(8, 1); m->modifiermap[0] = 50; m->modifiermap[2] = 37; m->modifiermap[3] = 64; return m; }
static int f_XFreeModifiermap(XModifierKeymap *m) { free(m->modifiermap); free(m); return 1; }
static int f_XGetErrorText(Display *d, int c, char *b, int n) { (void)d; if (n > 0) snprintf(b, (size_t)n, "X error %d", c); return 0; }
static int f_XGetErrorDatabaseText(Display *d, const char *n, const char *m, const char *def, char *b, int l) { (void)d; (void)n; (void)m; if (l > 0) snprintf(b, (size_t)l, "%s", def ? def : ""); return 0; }

/* ---- hints, text, cursors ---- */
static void *f_XAllocSizeHints(void) { return calloc(1, sizeof(XSizeHints)); }
static void *f_XAllocWMHints(void) { return calloc(1, sizeof(XWMHints)); }
static void *f_XAllocClassHint(void) { return calloc(1, sizeof(XClassHint)); }
static Status f_XStringListToTextProperty(char **l, int n, XTextProperty *t) { t->value = (unsigned char *)strdup(n > 0 ? l[0] : ""); t->encoding = XA_STRING; t->format = 8; t->nitems = strlen((char *)t->value); return 1; }
static int f_XTextListToTextProperty(Display *d, char **l, int n, int style, XTextProperty *t) { (void)d; (void)style; f_XStringListToTextProperty(l, n, t); return Success; }
static XID f_newid(void) { static XID id = 0x4000; return ++id; }
static char *f_XSetLocaleModifiers(const char *m) { (void)m; return (char *)""; }
static Colormap f_XCreateColormap(Display *d, Window w, Visual *v, int a) { (void)d; (void)w; (void)v; (void)a; return 0x20; }
static Status f_XGetGeometry(Display *d, Drawable w, Window *r, int *x, int *y, unsigned *ww, unsigned *h, unsigned *bw, unsigned *dep) { (void)d; int i = wi(w); *r = ROOT; *x = *y = 0; *ww = (unsigned)(i < 0 ? g_sw : g_wins[i].w); *h = (unsigned)(i < 0 ? g_sh : g_wins[i].h); *bw = 0; *dep = 24; return 1; }

#define F(n) {#n, (void *)f_##n}
#define A(n, f) {#n, (void *)f}
static const struct { const char *n; void *f; } T[] = {
    F(XInternAtom), F(XInternAtoms), F(XGetAtomName), F(XChangeProperty), F(XDeleteProperty), F(XGetWindowProperty), F(XOpenDisplay), F(XInitThreads),
    F(XDisplayName), F(XDisplayString), F(XGetVisualInfo), F(XMatchVisualInfo), F(XVisualIDFromVisual), F(XListPixmapFormats), F(XFree), F(XCreateWindow),
    F(XMapWindow), A(XMapRaised, f_XMapWindow), F(XWithdrawWindow), F(XDestroyWindow), F(XResizeWindow), F(XMoveWindow), F(XGetWindowAttributes), F(XSelectInput),
    F(XTranslateCoordinates), F(XQueryTree), F(XQueryPointer), F(XWarpPointer), F(XGetInputFocus), F(XQueryKeymap), F(XGetWMNormalHints), F(XPending), F(XEventsQueued),
    F(XNextEvent), F(XPeekEvent), F(XCheckIfEvent), F(XIfEvent), F(XCheckTypedWindowEvent), F(XSendEvent), F(XKeycodeToKeysym), F(XkbKeycodeToKeysym), F(XKeysymToKeycode),
    F(XLookupKeysym), F(XDisplayKeycodes), F(XLookupString), F(XKeysymToString), F(XGetModifierMapping), F(XFreeModifiermap), F(XGetErrorText), F(XGetErrorDatabaseText),
    F(XAllocSizeHints), F(XAllocWMHints), F(XAllocClassHint), F(XStringListToTextProperty), A(XmbTextListToTextProperty, f_XTextListToTextProperty),
    A(Xutf8TextListToTextProperty, f_XTextListToTextProperty), F(XSetLocaleModifiers), F(XCreateColormap), F(XGetGeometry),
    A(XCreatePixmapCursor, f_newid), A(XCreateFontCursor, f_newid), A(XCreateBitmapFromData, f_newid), A(XCreatePixmap, f_newid), A(XSetWMProtocols, f_one),
    A(XSync, f_one), A(XFlush, f_one), A(XDefineCursor, f_one), A(XSetInputFocus, f_one), A(XRaiseWindow, f_one),
};
/* The engine creates its window with SDL_WINDOW_OPENGL before it picks Vulkan, and SDL then insists on libGL. A GLX that only
 * answers the visual question satisfies it; every context request fails, so Vulkan is the only device that can come up. */
static int glx_query(Display *d, int *a, int *b) { (void)d; if (a) *a = 0; if (b) *b = 0; return 1; }
static XVisualInfo *glx_visual(Display *d, int s, int *at) { (void)d; (void)s; (void)at; return mkvi(malloc(sizeof(XVisualInfo))); }
static const char *glx_exts(Display *d, int s) { (void)d; (void)s; return ""; }
static long glx_none(void) { return 0; }
void *col_glx_sym(const char *n) {
    if (!strcmp(n, "glXQueryExtension")) return (void *)glx_query;
    if (!strcmp(n, "glXChooseVisual")) return (void *)glx_visual;
    if (!strcmp(n, "glXQueryExtensionsString")) return (void *)glx_exts;
    if (!strcmp(n, "glXGetProcAddressARB") || !strcmp(n, "glXGetProcAddress")) return (void *)col_glx_sym;
    if (!strcmp(n, "glXQueryDrawable") || !strcmp(n, "glXCreateContext") || !strcmp(n, "glXDestroyContext") ||
        !strcmp(n, "glXMakeCurrent") || !strcmp(n, "glXSwapBuffers")) return (void *)glx_none;
    return NULL;
}
static long stub0(void) { return 0; }
void *col_x11_sym(const char *n) {
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) if (!strcmp(T[i].n, n)) return T[i].f;
    if (cd_env_on("COL_DLTRACE")) cd_log("x11: %s -> returns 0", n);
    return n[0] == 'X' || (n[0] == '_' && n[1] == 'X') ? (void *)stub0 : NULL;
}
int col_x11_lib(const char *path) {   /* 1 = ours, -1 = pretend missing, 0 = not an X library */
    const char *b = strrchr(path, '/'); b = b ? b + 1 : path;
    if (!strncmp(b, "libX11.so", 9) || !strncmp(b, "libXext.so", 10)) return 1;
    if (!strncmp(b, "libX", 4) || !strncmp(b, "libwayland", 10) || !strncmp(b, "libxkb", 6)) return -1;
    return 0;
}
