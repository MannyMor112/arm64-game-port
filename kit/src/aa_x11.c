/* aa_x11.c - Xlib / XF86VidMode / GLX for the lifted Alien Arena 7.71.3 binary, implemented natively on SDL2.
 *
 * The shipped x86-64 binary talks to X11 directly (gl_glx.c: XOpenDisplay, XCreateWindow, XNextEvent,
 * XWarpPointer, ...) and dlopens libGL.so.1 for glX* + GL 1.x/2.x entry points. Here:
 *   - X structures are the real LP64 Xlib layouts (vendored headers in src/x11inc; LP64 x86-64 == AArch64), so
 *     the lifted code's macro accesses (DefaultScreen, RootWindow, XEvent fields) read what we write.
 *   - one SDL window + GLES2 context; desktop GL is translated by gl4es (initialised on first glXMakeCurrent).
 *   - SDL / injected touch input is turned into X events in XPending(); XWarpPointer queues a MotionNotify at
 *     the warp target like a real server (the game's HandleEvents keeps a static last position).
 *   - grab state (XGrabPointer = in game, XUngrabPointer = menus) is exported for the Android touch layer.
 * Consumer read: upstream source/unix/gl_glx.c (rule 17), never compiled.
 */
#define _GNU_SOURCE
#ifndef AA_X86REF
#include "cd_rt.h"
#endif
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/Xatom.h>
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int aa_desktop_gl(void);
#ifdef AA_X86REF
int aa_desktop_gl(void) { return 1; }
/* x86 reference build (src/x86ref): the SHIPPED x86 binary + this file compiled for x86-64, desktop GL from Mesa */
#define gl4es_GetProcAddress(n) SDL_GL_GetProcAddress(n)
static void set_getprocaddress(void *(*p)(const char *)) { (void)p; }
static void initialize_gl4es(void) {}
#else
/* gl4es (build/gl4es-host or -android: libgl4es.so) */
void set_getprocaddress(void *(*new_proc_address)(const char *));
void initialize_gl4es(void);
void *gl4es_GetProcAddress(const char *name);
#endif

#define AA_ROOT_WIN 0x101
#define AA_GAME_WIN 0x200

static Display *g_dpy;
static Screen g_screen;
static Visual g_visual;
static XVisualInfo g_vinfo;
static SDL_Window *g_win;
static SDL_GLContext g_ctx;
static int g_gl4es_done;
int aa_win_w = 640, aa_win_h = 480;          /* GL drawable size (what the game renders into) */
static volatile int g_view_w, g_view_h;       /* Android touch view size (injected) */
volatile int aa_grabbed;                      /* 1 = in game (relative look), 0 = menus (absolute cursor) */
static int g_px, g_py;                        /* virtual pointer position in drawable pixels */
static Atom g_wm_delete;
static int g_want_samples;

/* ---- event queue (lifted thread consumes; SDL pump + Android UI thread produce) ---- */
#define QN 1024
static XEvent g_q[QN];
static int g_qh, g_qt;
static pthread_mutex_t g_qlock = PTHREAD_MUTEX_INITIALIZER;
static void q_push(const XEvent *e) {
    pthread_mutex_lock(&g_qlock);
    int n = (g_qt + 1) % QN;
    if (n != g_qh) { g_q[g_qt] = *e; g_qt = n; }
    pthread_mutex_unlock(&g_qlock);
}
static int q_pop(XEvent *e) {
    pthread_mutex_lock(&g_qlock);
    int ok = g_qh != g_qt;
    if (ok) { *e = g_q[g_qh]; g_qh = (g_qh + 1) % QN; }
    pthread_mutex_unlock(&g_qlock);
    return ok;
}
static int q_len(void) {
    pthread_mutex_lock(&g_qlock);
    int n = (g_qt - g_qh + QN) % QN;
    pthread_mutex_unlock(&g_qlock);
    return n;
}

/* keycodes we hand out are indices into this table of keysyms */
static KeySym g_code_ks[256];
static int code_for_keysym(KeySym ks) {
    for (int i = 8; i < 256; i++) if (g_code_ks[i] == ks) return i;
    for (int i = 8; i < 256; i++) if (!g_code_ks[i]) { g_code_ks[i] = ks; return i; }
    return 8;
}
static Time now_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (Time)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}
static void push_key(KeySym ks, int down) {
    XEvent e; memset(&e, 0, sizeof e);
    e.xkey.type = down ? KeyPress : KeyRelease;
    e.xkey.display = g_dpy; e.xkey.window = AA_GAME_WIN; e.xkey.root = AA_ROOT_WIN;
    e.xkey.time = now_ms(); e.xkey.keycode = (unsigned)code_for_keysym(ks); e.xkey.same_screen = True;
    q_push(&e);
}
static void push_motion(int x, int y) {
    XEvent e; memset(&e, 0, sizeof e);
    e.xmotion.type = MotionNotify; e.xmotion.display = g_dpy; e.xmotion.window = AA_GAME_WIN;
    e.xmotion.root = AA_ROOT_WIN; e.xmotion.time = now_ms(); e.xmotion.x = x; e.xmotion.y = y;
    e.xmotion.x_root = x; e.xmotion.y_root = y; e.xmotion.same_screen = True;
    q_push(&e);
}
static void push_button(int b, int down) {
    XEvent e; memset(&e, 0, sizeof e);
    e.xbutton.type = down ? ButtonPress : ButtonRelease; e.xbutton.display = g_dpy; e.xbutton.window = AA_GAME_WIN;
    e.xbutton.root = AA_ROOT_WIN; e.xbutton.time = now_ms(); e.xbutton.button = (unsigned)b;
    e.xbutton.x = g_px; e.xbutton.y = g_py; e.xbutton.same_screen = True;
    q_push(&e);
}
static void push_configure(void) {
    XEvent e; memset(&e, 0, sizeof e);
    e.xconfigure.type = ConfigureNotify; e.xconfigure.display = g_dpy; e.xconfigure.event = AA_GAME_WIN;
    e.xconfigure.window = AA_GAME_WIN; e.xconfigure.width = aa_win_w; e.xconfigure.height = aa_win_h;
    q_push(&e);
}

/* ---- injected input (Android touch layer, any thread) ---- */
static pthread_mutex_t g_inj_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_inj_dx, g_inj_dy;
void aa_inject(int type, int a, int b) {
    switch (type) {
    case 0: push_key((KeySym)a, b); break;                         /* key: X keysym, down */
    case 1: push_button(a, b); break;                              /* button 1..7, down */
    case 2: pthread_mutex_lock(&g_inj_lock); g_inj_dx += a; g_inj_dy += b; pthread_mutex_unlock(&g_inj_lock); break;
    case 3: {                                                      /* absolute pointer, view pixels */
        int vw = g_view_w > 0 ? g_view_w : aa_win_w, vh = g_view_h > 0 ? g_view_h : aa_win_h;
        g_px = (int)((long)a * aa_win_w / vw); g_py = (int)((long)b * aa_win_h / vh);
        push_motion(g_px, g_py); break;
    }
    case 4: g_view_w = a; g_view_h = b; break;                     /* view size */
    }
}

static KeySym sdl_to_keysym(SDL_Keycode k) {
    if (k >= 32 && k < 127) return (KeySym)k;                       /* ASCII keysyms equal the character */
    switch (k) {
    case SDLK_RETURN: return XK_Return; case SDLK_ESCAPE: return XK_Escape; case SDLK_BACKSPACE: return XK_BackSpace;
    case SDLK_TAB: return XK_Tab; case SDLK_UP: return XK_Up; case SDLK_DOWN: return XK_Down; case SDLK_LEFT: return XK_Left;
    case SDLK_RIGHT: return XK_Right; case SDLK_LSHIFT: return XK_Shift_L; case SDLK_RSHIFT: return XK_Shift_R;
    case SDLK_LCTRL: return XK_Control_L; case SDLK_RCTRL: return XK_Control_R; case SDLK_LALT: return XK_Alt_L;
    case SDLK_RALT: return XK_Alt_R; case SDLK_DELETE: return XK_Delete; case SDLK_INSERT: return XK_Insert;
    case SDLK_HOME: return XK_Home; case SDLK_END: return XK_End; case SDLK_PAGEUP: return XK_Page_Up;
    case SDLK_PAGEDOWN: return XK_Page_Down; case SDLK_PAUSE: return XK_Pause; case SDLK_AC_BACK: return XK_Escape;
    default: break;
    }
    if (k >= SDLK_F1 && k <= SDLK_F12) return XK_F1 + (k - SDLK_F1);
    return 0;
}

/* The game writes config.cfg only in CL_Shutdown (a clean Quit). Android apps are swiped away or killed in the background,
 * which lost every in-game option. Call the game's own CL_WriteConfiguration when the app leaves the foreground: this event
 * arrives on the game thread inside XPending, i.e. between frames. */
#define AA_CL_WRITECONFIGURATION (0x2000000000ULL + 0x30f70)
static void save_config(void) {
    cd_x86_call(AA_CL_WRITECONFIGURATION);
    cd_log("app to background: config saved");
}

static void pump_sdl(void) {
    if (!g_win) return;
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
        case SDL_KEYDOWN: case SDL_KEYUP: {
            KeySym ks = sdl_to_keysym(ev.key.keysym.sym);
            if (ks && !ev.key.repeat) push_key(ks, ev.type == SDL_KEYDOWN);
            break;
        }
        case SDL_TEXTINPUT: {                 /* Android soft keyboard: characters without key events */
            for (const unsigned char *p = (const unsigned char *)ev.text.text; *p; p++)
                if (*p >= 32 && *p < 127) { push_key(*p, 1); push_key(*p, 0); }
            break;
        }
        case SDL_MOUSEMOTION:
            if (ev.motion.which == SDL_TOUCH_MOUSEID) break;
            if (aa_grabbed) { g_px += ev.motion.xrel; g_py += ev.motion.yrel; }
            else { g_px = ev.motion.x; g_py = ev.motion.y; }
            push_motion(g_px, g_py);
            break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
            if (ev.button.which == SDL_TOUCH_MOUSEID) break;
            push_button(ev.button.button == SDL_BUTTON_MIDDLE ? 2 : ev.button.button == SDL_BUTTON_RIGHT ? 3 :
                        ev.button.button == SDL_BUTTON_LEFT ? 1 : ev.button.button + 4, ev.type == SDL_MOUSEBUTTONDOWN);
            break;
        case SDL_MOUSEWHEEL:
            if (ev.wheel.y) { int b = ev.wheel.y > 0 ? 4 : 5; push_button(b, 1); push_button(b, 0); }
            break;
        case SDL_WINDOWEVENT:
            if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                int w, h; SDL_GL_GetDrawableSize(g_win, &w, &h);
                if (w > 0 && h > 0 && (w != aa_win_w || h != aa_win_h)) { aa_win_w = w; aa_win_h = h; push_configure(); }
            }
            break;
        case SDL_APP_WILLENTERBACKGROUND: save_config(); break;
        case SDL_QUIT: {
            XEvent e; memset(&e, 0, sizeof e);
            e.xclient.type = ClientMessage; e.xclient.display = g_dpy; e.xclient.window = AA_GAME_WIN;
            e.xclient.format = 32; e.xclient.data.l[0] = (long)g_wm_delete;
            q_push(&e);
            break;
        }
        default: break;
        }
    }
    int dx, dy;
    pthread_mutex_lock(&g_inj_lock); dx = g_inj_dx; dy = g_inj_dy; g_inj_dx = g_inj_dy = 0; pthread_mutex_unlock(&g_inj_lock);
    if (dx || dy) { g_px += dx; g_py += dy; push_motion(g_px, g_py); }
}

/* ---- scripted input for host tests: RECOMP_INPUT_SCRIPT="frame:cmd[,frame:cmd...]" cmd = key:<ks>:<0|1> |
 *      btn:<b>:<0|1> | move:<dx>:<dy> | abs:<x>:<y> | bg:0:0 (app to background)  (frames counted in glXSwapBuffers) ---- */
static long g_frame;
long aa_frame_no(void) { return g_frame; }
static void scripted_input(void) {
    static const char *s; static int init;
    if (!init) { init = 1; s = getenv("RECOMP_INPUT_SCRIPT"); }
    while (s && *s) {
        long f = strtol(s, (char **)&s, 10);
        if (f > g_frame) { /* rewind to the start of this item */
            while (s > getenv("RECOMP_INPUT_SCRIPT") && s[-1] != ',') s--;
            return;
        }
        char cmd[16] = {0}; long a = 0, b = 0;
        if (*s == ':') s++;
        int n = 0; while (*s && *s != ':' && n < 15) cmd[n++] = *s++;
        if (*s == ':') { s++; a = strtol(s, (char **)&s, 0); }
        if (*s == ':') { s++; b = strtol(s, (char **)&s, 0); }
        if (*s == ',') s++;
        if (!strcmp(cmd, "key")) aa_inject(0, (int)a, (int)b);
        else if (!strcmp(cmd, "btn")) aa_inject(1, (int)a, (int)b);
        else if (!strcmp(cmd, "move")) aa_inject(2, (int)a, (int)b);
        else if (!strcmp(cmd, "abs")) { g_px = (int)a; g_py = (int)b; push_motion(g_px, g_py); }
        else if (!strcmp(cmd, "bg")) { SDL_Event ev; memset(&ev, 0, sizeof ev); ev.type = SDL_APP_WILLENTERBACKGROUND; SDL_PushEvent(&ev); }
        cd_log("input-script frame %ld: %s %ld %ld", g_frame, cmd, a, b);
    }
}

/* ================= Xlib ================= */
static Display *x_XOpenDisplay(const char *name) {
    (void)name;
    if (g_dpy) return g_dpy;
    if (!SDL_WasInit(SDL_INIT_VIDEO) && SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        cd_log("XOpenDisplay: SDL_Init(VIDEO) failed: %s", SDL_GetError());
        return NULL;
    }
    SDL_DisplayMode dm;
    int sw = 1920, sh = 1080;
    if (SDL_GetDesktopDisplayMode(0, &dm) == 0 && dm.w > 0) { sw = dm.w; sh = dm.h; }
    _XPrivDisplay d = calloc(1, sizeof *d);
    memset(&g_visual, 0, sizeof g_visual);
    g_visual.visualid = 0x21; g_visual.class = TrueColor; g_visual.red_mask = 0xff0000; g_visual.green_mask = 0xff00;
    g_visual.blue_mask = 0xff; g_visual.bits_per_rgb = 8; g_visual.map_entries = 256;
    memset(&g_screen, 0, sizeof g_screen);
    g_screen.display = (Display *)d; g_screen.root = AA_ROOT_WIN; g_screen.width = sw; g_screen.height = sh;
    g_screen.mwidth = sw / 4; g_screen.mheight = sh / 4; g_screen.root_depth = 24; g_screen.root_visual = &g_visual;
    g_screen.white_pixel = 0xffffff; g_screen.black_pixel = 0; g_screen.cmap = 0x20;
    d->fd = -1; d->proto_major_version = 11; d->vendor = (char *)"recomp-sdl"; d->default_screen = 0; d->nscreens = 1;
    d->screens = &g_screen; d->display_name = (char *)":0";
    g_dpy = (Display *)d;
    cd_log("XOpenDisplay: SDL video driver %s, desktop %dx%d", SDL_GetCurrentVideoDriver(), sw, sh);
    return g_dpy;
}
static int x_XCloseDisplay(Display *d) { (void)d; return 0; }
static int x_XPending(Display *d) { (void)d; pump_sdl(); return q_len(); }
static int x_XNextEvent(Display *d, XEvent *e) {
    (void)d;
    while (!q_pop(e)) { pump_sdl(); if (q_len() == 0) SDL_Delay(5); }
    return 0;
}
static Bool x_XCheckTypedEvent(Display *d, int type, XEvent *e) { (void)d; (void)type; (void)e; return False; }
static int x_XLookupString(XKeyEvent *ev, char *buf, int n, KeySym *ks, void *st) {
    (void)st;
    KeySym k = (ev->keycode < 256) ? g_code_ks[ev->keycode] : 0;
    if (ks) *ks = k;
    if (k >= 32 && k < 127 && n > 0) { buf[0] = (char)k; if (n > 1) buf[1] = 0; return 1; }
    if (k == XK_Return && n > 0) { buf[0] = '\r'; return 1; }
    if (k == XK_Escape && n > 0) { buf[0] = 27; return 1; }
    if (n > 0) buf[0] = 0;
    return 0;
}
static int win_flags(void) {
#ifdef __ANDROID__
    return SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_SHOWN;
#else
    return SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN;
#endif
}
static Window x_XCreateWindow(Display *d, Window parent, int x, int y, unsigned w, unsigned h, unsigned bw, int depth,
                              unsigned cls, Visual *v, unsigned long mask, XSetWindowAttributes *a) {
    (void)d; (void)parent; (void)x; (void)y; (void)bw; (void)depth; (void)cls; (void)v; (void)mask; (void)a;
    if (g_win) { SDL_DestroyWindow(g_win); g_win = NULL; }
#ifdef AA_X86REF
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#else
    if (aa_desktop_gl()) {   /* diagnostics (host only): Mesa desktop GL instead of gl4es */
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    } else {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    }
#endif
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8); SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8); SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24); SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    if (g_want_samples > 1 && !getenv("RECOMP_NO_MSAA")) {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1); SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);
    }
    g_win = SDL_CreateWindow("Alien Arena", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, (int)w, (int)h, win_flags());
    if (!g_win && g_want_samples > 1) {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0); SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
        g_win = SDL_CreateWindow("Alien Arena", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, (int)w, (int)h, win_flags());
    }
    if (!g_win) cd_fatal("XCreateWindow: SDL_CreateWindow(%ux%u) failed: %s", w, h, SDL_GetError());
    aa_win_w = (int)w; aa_win_h = (int)h;
    cd_log("XCreateWindow %ux%u -> SDL window", w, h);
    return AA_GAME_WIN;
}
static int x_XMapWindow(Display *d, Window w) {
    (void)d; (void)w;
    /* report the real drawable size (fullscreen on Android) as the first ConfigureNotify */
    if (g_win) { int dw, dh; SDL_GL_GetDrawableSize(g_win, &dw, &dh); if (dw > 0) { aa_win_w = dw; aa_win_h = dh; } }
    push_configure();
    return 0;
}
static int x_XDestroyWindow(Display *d, Window w) { (void)d; (void)w; if (g_win) { SDL_DestroyWindow(g_win); g_win = NULL; } return 0; }
static int x_XGrabPointer(Display *d, Window w, Bool oe, unsigned em, int pm, int km, Window cw, Cursor c, Time t) {
    (void)d; (void)w; (void)oe; (void)em; (void)pm; (void)km; (void)cw; (void)c; (void)t;
    if (!aa_grabbed) cd_log("grab: in game (relative look)");
    aa_grabbed = 1;
#ifndef __ANDROID__
    if (!getenv("RECOMP_NO_RELMOUSE")) SDL_SetRelativeMouseMode(SDL_TRUE);
#endif
    return GrabSuccess;
}
static int x_XUngrabPointer(Display *d, Time t) {
    (void)d; (void)t;
    if (aa_grabbed) cd_log("grab: released (menus)");
    aa_grabbed = 0;
#ifndef __ANDROID__
    SDL_SetRelativeMouseMode(SDL_FALSE);
#endif
    return 0;
}
static int x_XWarpPointer(Display *d, Window sw, Window dw, int sx, int sy, unsigned swd, unsigned sh, int x, int y) {
    (void)d; (void)sw; (void)dw; (void)sx; (void)sy; (void)swd; (void)sh;
    g_px = x; g_py = y;
    push_motion(x, y);                  /* a real X server reports the warp as motion */
    return 0;
}
static Atom x_XInternAtom(Display *d, const char *name, Bool only) {
    (void)d; (void)only;
    static char *names[64]; static int n;
    for (int i = 0; i < n; i++) if (!strcmp(names[i], name)) return (Atom)(100 + i);
    if (n < 64) names[n] = strdup(name);
    Atom a = (Atom)(100 + n++);
    if (!strcmp(name, "WM_DELETE_WINDOW")) g_wm_delete = a;
    return a;
}
static int x_zero(void) { return 0; }
static int x_one(void) { return 1; }
static int x_XFree(void *p) { free(p); return 1; }
static XSizeHints *x_XAllocSizeHints(void) { return calloc(1, sizeof(XSizeHints)); }
static XClassHint *x_XAllocClassHint(void) { return calloc(1, sizeof(XClassHint)); }
static Pixmap x_XCreatePixmap(void) { return 0x300; }
static GC x_XCreateGC(void) { return (GC)calloc(1, 256); }
static int x_XFreeGC(Display *d, GC gc) { (void)d; free(gc); return 0; }
static Cursor x_XCreatePixmapCursor(void) { return 0x301; }
static Colormap x_XCreateColormap(void) { return 0x302; }
static int x_XStoreName(Display *d, Window w, const char *n) { (void)d; (void)w; if (g_win && n) SDL_SetWindowTitle(g_win, n); return 0; }
static void *x_XSetErrorHandler(void *h) { (void)h; return NULL; }
static int x_XGetErrorText(Display *d, int code, char *buf, int n) { (void)d; if (n > 0) snprintf(buf, (size_t)n, "X error %d", code); return 0; }
static int x_XGetWindowProperty(Display *d, Window w, Atom p, long o, long l, Bool del, Atom t, Atom *at, int *af,
                                unsigned long *ni, unsigned long *ba, unsigned char **pr) {
    (void)d; (void)w; (void)p; (void)o; (void)l; (void)del; (void)t;
    if (at) *at = None; if (af) *af = 0; if (ni) *ni = 0; if (ba) *ba = 0; if (pr) *pr = NULL;
    return 1;
}
/* XF86VidMode: not available -> the game stays in a window of the requested size (fullscreen on Android) */
static Bool x_XF86VidModeQueryVersion(Display *d, int *ma, int *mi) { (void)d; if (ma) *ma = 0; if (mi) *mi = 0; return False; }
static Bool x_XF86VidModeGetAllModeLines(Display *d, int s, int *n, void ***m) { (void)d; (void)s; if (n) *n = 0; if (m) *m = NULL; return False; }

/* ================= GLX ================= */
static XVisualInfo *g_glXChooseVisual(Display *d, int screen, int *attr) {
    (void)d; (void)screen;
    for (int *a = attr; a && *a; a++) {
        if (*a == 100001 /* GLX_SAMPLES_ARB */ || *a == 100000 /* GLX_SAMPLE_BUFFERS_ARB */) {
            if (*a == 100001) g_want_samples = a[1];
            a++;
        } else if (*a == 8 || *a == 12 || *a == 13 || *a == 9 || *a == 10 || *a == 11 || *a == 14 || *a == 2 || *a == 3) a++;
    }
    memset(&g_vinfo, 0, sizeof g_vinfo);
    g_vinfo.visual = &g_visual; g_vinfo.visualid = 0x21; g_vinfo.screen = 0; g_vinfo.depth = 24; g_vinfo.class = TrueColor;
    g_vinfo.red_mask = 0xff0000; g_vinfo.green_mask = 0xff00; g_vinfo.blue_mask = 0xff; g_vinfo.colormap_size = 256;
    g_vinfo.bits_per_rgb = 8;
    XVisualInfo *r = malloc(sizeof *r); *r = g_vinfo;     /* the game XFree()s nothing here, but be safe */
    return r;
}
static void *gl_gpa_for_gl4es(const char *n) { return SDL_GL_GetProcAddress(n); }
#define GLP(n) (aa_desktop_gl() ? SDL_GL_GetProcAddress(n) : gl4es_GetProcAddress(n))
static void dump_gl_info(void);
static void *g_glXCreateContext(Display *d, XVisualInfo *v, void *share, Bool direct) {
    (void)d; (void)v; (void)share; (void)direct;
    if (!g_win) cd_fatal("glXCreateContext before XCreateWindow");
    if (g_ctx) return g_ctx;
    g_ctx = SDL_GL_CreateContext(g_win);
    if (!g_ctx) cd_fatal("glXCreateContext: SDL_GL_CreateContext failed: %s", SDL_GetError());
    SDL_GL_MakeCurrent(g_win, g_ctx);
    if (!g_gl4es_done && !aa_desktop_gl()) {
        set_getprocaddress(gl_gpa_for_gl4es);
        initialize_gl4es();
        g_gl4es_done = 1;
        /* gl4es probes the hardware with its own EGL context and releases it; SDL still believes ours is current
           and would skip the next MakeCurrent, so force a real re-bind */
        SDL_GL_MakeCurrent(g_win, NULL);
        if (SDL_GL_MakeCurrent(g_win, g_ctx) != 0) cd_fatal("re-bind after gl4es init failed: %s", SDL_GetError());
    }
    const char *si = getenv("RECOMP_SWAP_INTERVAL");
    SDL_GL_SetSwapInterval(si ? atoi(si) : 1);
    dump_gl_info();
    return g_ctx;
}
static Bool g_glXMakeCurrent(Display *d, XID dr, void *ctx) {
    (void)d; (void)dr;
    if (!g_win || !ctx) return True;
    return SDL_GL_MakeCurrent(g_win, (SDL_GLContext)ctx) == 0;
}
static void g_glXDestroyContext(Display *d, void *ctx) {
    (void)d;
    if (ctx && ctx == g_ctx) { SDL_GL_DeleteContext(g_ctx); g_ctx = NULL; }
}
static void g_glXCopyContext(void) {}
static Bool g_glXQueryExtension(Display *d, int *e, int *v) { (void)d; if (e) *e = 0; if (v) *v = 0; return True; }
static Bool g_glXQueryVersion(Display *d, int *ma, int *mi) { (void)d; if (ma) *ma = 1; if (mi) *mi = 4; return True; }
static const char *g_glXQueryExtensionsString(void) { return "GLX_ARB_get_proc_address GLX_ARB_multisample"; }
#ifdef AA_X86REF
static void *g_glXGetProcAddress(const char *name) { return SDL_GL_GetProcAddress(name); }
#else
void *aa_gl_proc(const char *name);     /* gl_thunks.c: x86-callable thunk for a gl4es entry point */
static void *g_glXGetProcAddress(const char *name) { return aa_gl_proc(name); }
#endif

typedef unsigned (*glGetError_t)(void);
typedef const unsigned char *(*glGetString_t)(unsigned);
typedef void (*glReadPixels_t)(int, int, int, int, unsigned, unsigned, void *);
static void dump_gl_info(void) {
    glGetString_t gs = (glGetString_t)GLP("glGetString");
    int dw = 0, dh = 0; SDL_GL_GetDrawableSize(g_win, &dw, &dh);
    int dep = 0, st = 0, ms = 0; SDL_GL_GetAttribute(SDL_GL_DEPTH_SIZE, &dep); SDL_GL_GetAttribute(SDL_GL_STENCIL_SIZE, &st);
    SDL_GL_GetAttribute(SDL_GL_MULTISAMPLESAMPLES, &ms);
    cd_log("GL context: drawable %dx%d depth %d stencil %d msaa %d", dw, dh, dep, st, ms);
    if (gs) cd_log("GL (gl4es): vendor=%s renderer=%s version=%s", gs(0x1F00), gs(0x1F01), gs(0x1F02));
    glGetString_t es = (glGetString_t)SDL_GL_GetProcAddress("glGetString");
    typedef void (*giv_t)(unsigned, int *);
    giv_t giv = (giv_t)SDL_GL_GetProcAddress("glGetIntegerv");
    if (es && giv) {
        int vu = 0, fu = 0, va = 0, vv = 0;
        giv(0x8DFB, &vu); giv(0x8DFD, &fu); giv(0x8869, &va); giv(0x8DFC, &vv);
        cd_log("native GLES: %s | %s | %s | max vertex uniform vectors %d, fragment %d, attribs %d, varyings %d",
               es(0x1F00), es(0x1F01), es(0x1F02), vu, fu, va, vv);
    }
}

static void dump_frame(void) {
    static const char *dir; static int every = -1; static long quit_after = -2;
    if (every < 0) {
        dir = getenv("RECOMP_GL_DUMP_DIR");
        const char *e = getenv("RECOMP_GL_DUMP_EVERY"); every = e ? atoi(e) : 1; if (every < 1) every = 1;
        const char *q = getenv("RECOMP_GL_QUIT_AFTER"); quit_after = q ? atol(q) : -1;
        if (dir) mkdir(dir, 0755);
    }
    if (dir && g_frame % every == 0) {
        glReadPixels_t rp = (glReadPixels_t)GLP("glReadPixels");
        glGetError_t ge = (glGetError_t)GLP("glGetError");
        int w = aa_win_w, h = aa_win_h;
        unsigned char *px = malloc((size_t)w * h * 4);
        if (rp && px) {
            rp(0, 0, w, h, 0x1908 /*GL_RGBA*/, 0x1401 /*GL_UNSIGNED_BYTE*/, px);
            char path[512]; snprintf(path, sizeof path, "%s/frame_%05ld.ppm", dir, g_frame);
            FILE *f = fopen(path, "wb");
            if (f) {
                fprintf(f, "P6\n%d %d\n255\n", w, h);
                for (int y = h - 1; y >= 0; y--)
                    for (int x = 0; x < w; x++) fwrite(px + ((size_t)y * w + x) * 4, 1, 3, f);
                fclose(f);
            }
            cd_log("frame %ld dumped (%dx%d) glerr=0x%x", g_frame, w, h, ge ? ge() : 0);
            if (cd_env_on("RECOMP_GL_STATEDUMP")) {
                typedef void (*gfv_t)(unsigned, float *); typedef unsigned char (*ie_t)(unsigned);
                gfv_t gf = (gfv_t)GLP("glGetFloatv"); ie_t ie = (ie_t)GLP("glIsEnabled");
                float c[4] = {0}, st = 0, en = 0, de = 0, mo = 0;
                if (gf) { gf(0x0B66, c); gf(0x0B63, &st); gf(0x0B64, &en); gf(0x0B62, &de); gf(0x0B65, &mo); }
                cd_log("  fog enabled=%d color=(%g %g %g %g) start=%g end=%g density=%g mode=0x%x", ie ? ie(0x0B60) : -1,
                       c[0], c[1], c[2], c[3], st, en, de, (unsigned)mo);
            }
        }
        free(px);
    }
    if (quit_after >= 0 && g_frame >= quit_after) {
        cd_log("RECOMP_GL_QUIT_AFTER reached at frame %ld", g_frame);
        fflush(NULL);
        _exit(0);
    }
}
static void g_glXSwapBuffers(Display *d, XID dr) {
    (void)d; (void)dr;
    dump_frame();
    if (g_win) SDL_GL_SwapWindow(g_win);
    g_frame++;
    scripted_input();
    static Uint32 t0; static long f0;
    Uint32 t = SDL_GetTicks();
    if (!t0) t0 = t;
    if (t - t0 >= 10000) { cd_log("fps %.1f (frames %ld)", (g_frame - f0) * 1000.0 / (t - t0), g_frame); t0 = t; f0 = g_frame; }
}

struct df_override { const char *name; void *fn; };
const struct df_override aa_x11_overrides[] = {
    {"XOpenDisplay", x_XOpenDisplay}, {"XCloseDisplay", x_XCloseDisplay}, {"XPending", x_XPending},
    {"XNextEvent", x_XNextEvent}, {"XCheckTypedEvent", x_XCheckTypedEvent}, {"XLookupString", x_XLookupString},
    {"XCreateWindow", x_XCreateWindow}, {"XMapWindow", x_XMapWindow}, {"XDestroyWindow", x_XDestroyWindow},
    {"XGrabPointer", x_XGrabPointer}, {"XUngrabPointer", x_XUngrabPointer}, {"XWarpPointer", x_XWarpPointer},
    {"XGrabKeyboard", x_zero}, {"XUngrabKeyboard", x_zero}, {"XInternAtom", x_XInternAtom},
    {"XFree", x_XFree}, {"XAllocSizeHints", x_XAllocSizeHints}, {"XAllocClassHint", x_XAllocClassHint},
    {"XCreatePixmap", x_XCreatePixmap}, {"XCreateGC", x_XCreateGC}, {"XFreeGC", x_XFreeGC},
    {"XFillRectangle", x_zero}, {"XFreePixmap", x_zero}, {"XCreatePixmapCursor", x_XCreatePixmapCursor},
    {"XDefineCursor", x_zero}, {"XCreateColormap", x_XCreateColormap}, {"XStoreName", x_XStoreName},
    {"XSetClassHint", x_zero}, {"XSetWMProperties", x_zero}, {"XSetWMProtocols", x_one},
    {"XChangeProperty", x_zero}, {"XDeleteProperty", x_zero}, {"XConvertSelection", x_zero},
    {"XGetWindowProperty", x_XGetWindowProperty}, {"XMoveWindow", x_zero}, {"XRaiseWindow", x_zero},
    {"XFlush", x_zero}, {"XSync", x_zero}, {"XSetErrorHandler", x_XSetErrorHandler}, {"XGetErrorText", x_XGetErrorText},
    {"XF86VidModeQueryVersion", x_XF86VidModeQueryVersion}, {"XF86VidModeGetAllModeLines", x_XF86VidModeGetAllModeLines},
    {"XF86VidModeSwitchToMode", x_zero}, {"XF86VidModeSetViewPort", x_zero},
    {0, 0},
};
/* glX* names the game dlsyms from its libGL handle */
const struct df_override aa_glx_overrides[] = {
    {"glXChooseVisual", g_glXChooseVisual}, {"glXCreateContext", g_glXCreateContext},
    {"glXMakeCurrent", g_glXMakeCurrent}, {"glXDestroyContext", g_glXDestroyContext},
    {"glXCopyContext", g_glXCopyContext}, {"glXSwapBuffers", g_glXSwapBuffers},
    {"glXGetProcAddress", g_glXGetProcAddress}, {"glXGetProcAddressARB", g_glXGetProcAddress},
    {"glXQueryExtension", g_glXQueryExtension}, {"glXQueryVersion", g_glXQueryVersion},
    {"glXQueryExtensionsString", g_glXQueryExtensionsString},
    {0, 0},
};
