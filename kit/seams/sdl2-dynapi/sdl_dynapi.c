/* sdl_dynapi.c - SDL_DYNAMIC_API bridge (838 slots) with variadic, va_list, callback, and audio adapters. */
#include "cd_rt.h"
#include "gen/sdl_dynapi_gen.h"
#include "x86va.h"
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void *g_sdl_handle;
static void *g_real_sdl[WZ_SDL_DYNAPI_COUNT];
static int g_dynapi_inited;

void *wz_wrap_real_sdl(const char *name) {
    if (!g_sdl_handle) {
#ifdef __BIONIC__
        g_sdl_handle = dlopen("libSDL2.so", RTLD_NOW | RTLD_GLOBAL);
#else
        g_sdl_handle = dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
#endif
    }
    void *p = g_sdl_handle ? dlsym(g_sdl_handle, name) : 0;
    if (!p) p = cd_dlsym(name);
    return p;
}

void wz_sdl_dynapi_init(void) {
    if (g_dynapi_inited) return;
    g_dynapi_inited = 1;
    int missing = 0;
    for (int i = 0; i < WZ_SDL_DYNAPI_COUNT; i++) {
        if (wz_sdl_meta[i].abi == WZ_SDL_ABI_CUSTOM || wz_sdl_meta[i].abi == WZ_SDL_ABI_RAW) {
            g_real_sdl[i] = wz_sdl_meta[i].get_fn();
        } else {
            g_real_sdl[i] = wz_wrap_real_sdl(wz_sdl_meta[i].name);
            if (!g_real_sdl[i]) missing++;
        }
    }
    if (cd_env_on("RECOMP_IMPTRACE"))
        cd_log("sdl_dynapi: initialized %d slots (%d host-missing optional slots)", WZ_SDL_DYNAPI_COUNT, missing);
}

int wz_sdl_thunk_target(uint32_t slot, void **out_fn, uint8_t *out_keeplock) {
    if (!g_dynapi_inited) wz_sdl_dynapi_init();
    if (slot >= WZ_SDL_DYNAPI_COUNT) return 0;
    if (!g_real_sdl[slot])
        cd_fatal("called SDL_dynapi slot %u (%s) which is not exported by native libSDL2",
                 slot, wz_sdl_meta[slot].name);
    *out_fn = g_real_sdl[slot];
    *out_keeplock = wz_sdl_meta[slot].keeplock;
    return 1;
}

/* ---- SDL_DYNAPI_entry(Uint32 apiver, void *table, Uint32 tablesize) ---- */
CD_X86ENTRY uint64_t __wz_sdl_dynapi_entry(void) {
    uint32_t apiver = (uint32_t)rdi;
    uint64_t *table = (uint64_t *)(uintptr_t)rsi;
    uint32_t tablesize = (uint32_t)rdx;
    if (!g_dynapi_inited) wz_sdl_dynapi_init();
    if (apiver != 1 || !table) { rsp += 8; rax = (uint64_t)-1; return rax; }
    uint32_t slots = tablesize / 8;
    if (slots > WZ_SDL_DYNAPI_COUNT) slots = WZ_SDL_DYNAPI_COUNT;
    for (uint32_t i = 0; i < slots; i++) {
        if (wz_sdl_meta[i].abi == WZ_SDL_ABI_RAW) {
            table[i] = (uint64_t)(uintptr_t)wz_sdl_meta[i].get_fn();
        } else {
            table[i] = WZ_THUNK_SDL_BASE + 16ULL * (uint64_t)i;
        }
    }
    {
        const char *cur = getenv("SDL_DYNAMIC_API");
        if (cur && !strcmp(cur, "libSDL2_wz_dynapi_virtual"))
            unsetenv("SDL_DYNAMIC_API");
    }
    if (cd_env_on("RECOMP_EARLY"))
        cd_log("SDL_DYNAPI_entry filled %u slots with native thunks", slots);
    rsp += 8;
    rax = 0;
    return 0;
}

/* ---- helper formatting with x86 va_list ---- */
static char *fmt_x86_va_alloc(const char *fmt, struct x86_va_list *ap, int *out_len) {
    uint8_t cls[CD_VA_MAX];
    const char *err = 0;
    int n = cd_printf_classes(fmt, cls, CD_VA_MAX, &err);
    if (n < 0) cd_fatal("SDL variadic format translation failed \"%.200s\": %s", fmt, err);
    uint64_t slots[CD_VA_MAX];
    cd_x86va_fetch(ap, cls, n, slots);
    va_list va1, va2;
    cd_native_va(&va1, slots);
    int len = vsnprintf(0, 0, fmt, va1);
    if (len < 0) len = 0;
    void *(*sdl_malloc)(size_t) = (void *(*)(size_t))wz_wrap_real_sdl("SDL_malloc");
    char *buf = (char *)(sdl_malloc ? sdl_malloc((size_t)len + 1) : malloc((size_t)len + 1));
    if (!buf) cd_fatal("out of memory in fmt_x86_va_alloc");
    cd_native_va(&va2, slots);
    vsnprintf(buf, (size_t)len + 1, fmt, va2);
    if (out_len) *out_len = len;
    return buf;
}

#define SDL_RAW_BEGIN(nfixed) uint64_t rsa[22]; struct x86_va_list ap; cd_x86va_from_regs(&ap, rsa, nfixed)
#define SDL_RAW_END(val) do { rsp += 8; rax = (uint64_t)(val); return rax; } while (0)

static CD_X86ENTRY uint64_t raw_SDL_SetError(void) {
    SDL_RAW_BEGIN(1);
    int len = 0;
    char *msg = fmt_x86_va_alloc((const char *)(uintptr_t)rsa[0], &ap, &len);
    int (*real_set)(const char *, ...) = (int (*)(const char *, ...))wz_wrap_real_sdl("SDL_SetError");
    void (*real_free)(void *) = (void (*)(void *))wz_wrap_real_sdl("SDL_free");
    cd_gil_leave();
    int r = real_set ? real_set("%s", msg) : -1;
    cd_gil_enter();
    if (real_free) real_free(msg); else free(msg);
    SDL_RAW_END((int64_t)r);
}

static void emit_sdl_log_prio(int cat, int prio, const char *fmt, struct x86_va_list *ap) {
    char *msg = fmt_x86_va_alloc(fmt, ap, 0);
    void (*real_log)(int, int, const char *, ...) = (void (*)(int, int, const char *, ...))wz_wrap_real_sdl("SDL_LogMessage");
    void (*real_free)(void *) = (void (*)(void *))wz_wrap_real_sdl("SDL_free");
    cd_gil_leave();
    if (real_log) real_log(cat, prio, "%s", msg);
    cd_gil_enter();
    if (real_free) real_free(msg); else free(msg);
}

/* SDL_LOG_CATEGORY_APPLICATION = 0; SDL_LOG_PRIORITY_: VERBOSE=1, DEBUG=2, INFO=3, WARN=4, ERROR=5, CRITICAL=6 */
static CD_X86ENTRY uint64_t raw_SDL_Log(void)         { SDL_RAW_BEGIN(1); emit_sdl_log_prio(0, 3, (const char *)(uintptr_t)rsa[0], &ap); SDL_RAW_END(0); }
static CD_X86ENTRY uint64_t raw_SDL_LogVerbose(void)  { SDL_RAW_BEGIN(2); emit_sdl_log_prio((int)rsa[0], 1, (const char *)(uintptr_t)rsa[1], &ap); SDL_RAW_END(0); }
static CD_X86ENTRY uint64_t raw_SDL_LogDebug(void)    { SDL_RAW_BEGIN(2); emit_sdl_log_prio((int)rsa[0], 2, (const char *)(uintptr_t)rsa[1], &ap); SDL_RAW_END(0); }
static CD_X86ENTRY uint64_t raw_SDL_LogInfo(void)     { SDL_RAW_BEGIN(2); emit_sdl_log_prio((int)rsa[0], 3, (const char *)(uintptr_t)rsa[1], &ap); SDL_RAW_END(0); }
static CD_X86ENTRY uint64_t raw_SDL_LogWarn(void)     { SDL_RAW_BEGIN(2); emit_sdl_log_prio((int)rsa[0], 4, (const char *)(uintptr_t)rsa[1], &ap); SDL_RAW_END(0); }
static CD_X86ENTRY uint64_t raw_SDL_LogError(void)    { SDL_RAW_BEGIN(2); emit_sdl_log_prio((int)rsa[0], 5, (const char *)(uintptr_t)rsa[1], &ap); SDL_RAW_END(0); }
static CD_X86ENTRY uint64_t raw_SDL_LogCritical(void) { SDL_RAW_BEGIN(2); emit_sdl_log_prio((int)rsa[0], 6, (const char *)(uintptr_t)rsa[1], &ap); SDL_RAW_END(0); }
static CD_X86ENTRY uint64_t raw_SDL_LogMessage(void)  { SDL_RAW_BEGIN(3); emit_sdl_log_prio((int)rsa[0], (int)rsa[1], (const char *)(uintptr_t)rsa[2], &ap); SDL_RAW_END(0); }

static CD_X86ENTRY uint64_t raw_SDL_snprintf(void) {
    SDL_RAW_BEGIN(3);
    int r = cd_x86_vsnprintf((char *)(uintptr_t)rsa[0], (size_t)rsa[1], (const char *)(uintptr_t)rsa[2], &ap);
    SDL_RAW_END((int64_t)r);
}
static CD_X86ENTRY uint64_t raw_SDL_sscanf(void) {
    SDL_RAW_BEGIN(2);
    int r = cd_x86_vsscanf((const char *)(uintptr_t)rsa[0], (const char *)(uintptr_t)rsa[1], &ap);
    SDL_RAW_END((int64_t)r);
}
static CD_X86ENTRY uint64_t raw_SDL_asprintf(void) {
    SDL_RAW_BEGIN(2);
    int len = 0;
    char *s = fmt_x86_va_alloc((const char *)(uintptr_t)rsa[1], &ap, &len);
    *(char **)(uintptr_t)rsa[0] = s;
    SDL_RAW_END((int64_t)len);
}

#define DEF_RAW_GETTER(N) void *wz_wrap_##N(void) { return (void *)raw_##N; }
DEF_RAW_GETTER(SDL_SetError)
DEF_RAW_GETTER(SDL_Log)
DEF_RAW_GETTER(SDL_LogVerbose)
DEF_RAW_GETTER(SDL_LogDebug)
DEF_RAW_GETTER(SDL_LogInfo)
DEF_RAW_GETTER(SDL_LogWarn)
DEF_RAW_GETTER(SDL_LogError)
DEF_RAW_GETTER(SDL_LogCritical)
DEF_RAW_GETTER(SDL_LogMessage)
DEF_RAW_GETTER(SDL_snprintf)
DEF_RAW_GETTER(SDL_sscanf)
DEF_RAW_GETTER(SDL_asprintf)

/* ---- va_list custom wrappers (called with native AAPCS64 args via WZ_SDL_ABI_CUSTOM) ---- */
static int wrap_SDL_vsnprintf(char *s, size_t n, const char *fmt, struct x86_va_list *ap) {
    return cd_x86_vsnprintf(s, n, fmt, ap);
}
static int wrap_SDL_vsscanf(const char *s, const char *fmt, struct x86_va_list *ap) {
    return cd_x86_vsscanf(s, fmt, ap);
}
static int wrap_SDL_vasprintf(char **out, const char *fmt, struct x86_va_list *ap) {
    int len = 0;
    *out = fmt_x86_va_alloc(fmt, ap, &len);
    return len;
}
static void wrap_SDL_LogMessageV(int cat, int prio, const char *fmt, struct x86_va_list *ap) {
    uint8_t cls[CD_VA_MAX]; const char *err = 0;
    int n = cd_printf_classes(fmt, cls, CD_VA_MAX, &err);
    if (n < 0) cd_fatal("SDL_LogMessageV format error: %s", err);
    uint64_t slots[CD_VA_MAX];
    cd_x86va_fetch(ap, cls, n, slots);
    va_list va; cd_native_va(&va, slots);
    void (*real)(int, int, const char *, va_list) = (void (*)(int, int, const char *, va_list))wz_wrap_real_sdl("SDL_LogMessageV");
    if (real) real(cat, prio, fmt, va);
}

/* ---- GL proc address bridging ---- */
static void *wrap_SDL_GL_GetProcAddress(const char *proc) { return wz_gl_get_proc_address(proc); }
static int wrap_SDL_GL_LoadLibrary(const char *path) {
    int (*real)(const char *) = (int (*)(const char *))wz_wrap_real_sdl("SDL_GL_LoadLibrary");
    return real ? real(path) : -1;
}

/* ---- Threads, Timers, Audio, Event/Hint/Log/Assertion callbacks, qsort/bsearch ---- */
struct wz_thread_tramp { uint64_t fn; void *data; };
static int sdl_thread_tramp(void *p) {
    struct wz_thread_tramp t = *(struct wz_thread_tramp *)p;
    free(p);
    return (int)(uint32_t)cd_x86_call1(t.fn, (uint64_t)(uintptr_t)t.data);
}
static void *wrap_SDL_CreateThread(uint64_t fn, const char *name, void *data) {
    void *(*real)(int (*)(void *), const char *, void *) = (void *(*)(int (*)(void *), const char *, void *))wz_wrap_real_sdl("SDL_CreateThread");
    if (!real) return 0;
    if (!CD_IN_TEXT(fn)) return real((int (*)(void *))(uintptr_t)fn, name, data);
    struct wz_thread_tramp *t = malloc(sizeof *t);
    t->fn = fn; t->data = data;
    void *th = real(sdl_thread_tramp, name, t);
    if (!th) free(t);
    return th;
}
static void *wrap_SDL_CreateThreadWithStackSize(uint64_t fn, const char *name, size_t stacksize, void *data) {
    void *(*real)(int (*)(void *), const char *, size_t, void *) = (void *(*)(int (*)(void *), const char *, size_t, void *))wz_wrap_real_sdl("SDL_CreateThreadWithStackSize");
    if (!real) return 0;
    if (!CD_IN_TEXT(fn)) return real((int (*)(void *))(uintptr_t)fn, name, stacksize, data);
    struct wz_thread_tramp *t = malloc(sizeof *t);
    t->fn = fn; t->data = data;
    void *th = real(sdl_thread_tramp, name, stacksize, t);
    if (!th) free(t);
    return th;
}

struct wz_audio_spec {
    int freq; uint16_t format; uint8_t channels, silence; uint16_t samples, padding; uint32_t size;
    uint64_t callback; void *userdata;
};
struct wz_audio_tramp { uint64_t fn; void *udata; };
static void sdl_audio_tramp(void *p, uint8_t *stream, int len) {
    struct wz_audio_tramp *t = (struct wz_audio_tramp *)p;
    if (t && t->fn) cd_x86_call3(t->fn, (uint64_t)(uintptr_t)t->udata, (uint64_t)(uintptr_t)stream, (uint64_t)(int64_t)len);
}
static int wrap_SDL_OpenAudio(struct wz_audio_spec *des, struct wz_audio_spec *obt) {
    int (*real)(struct wz_audio_spec *, struct wz_audio_spec *) = (int (*)(struct wz_audio_spec *, struct wz_audio_spec *))wz_wrap_real_sdl("SDL_OpenAudio");
    if (!real) return -1;
    if (!des || !CD_IN_TEXT(des->callback)) return real(des, obt);
    struct wz_audio_spec copy = *des;
    struct wz_audio_tramp *t = malloc(sizeof *t);
    t->fn = des->callback; t->udata = des->userdata;
    copy.callback = (uint64_t)(uintptr_t)sdl_audio_tramp;
    copy.userdata = t;
    return real(&copy, obt);
}
static uint32_t wrap_SDL_OpenAudioDevice(const char *dev, int iscap, const struct wz_audio_spec *des, struct wz_audio_spec *obt, int chg) {
    uint32_t (*real)(const char *, int, const struct wz_audio_spec *, struct wz_audio_spec *, int) =
        (uint32_t (*)(const char *, int, const struct wz_audio_spec *, struct wz_audio_spec *, int))wz_wrap_real_sdl("SDL_OpenAudioDevice");
    if (!real) return 0;
    if (!des || !CD_IN_TEXT(des->callback)) return real(dev, iscap, des, obt, chg);
    struct wz_audio_spec copy = *des;
    struct wz_audio_tramp *t = malloc(sizeof *t);
    t->fn = des->callback; t->udata = des->userdata;
    copy.callback = (uint64_t)(uintptr_t)sdl_audio_tramp;
    copy.userdata = t;
    uint32_t id = real(dev, iscap, &copy, obt, chg);
    if (!id) free(t);
    return id;
}

struct wz_timer_tramp { uint64_t fn; void *udata; };
static uint32_t sdl_timer_tramp(uint32_t interval, void *p) {
    struct wz_timer_tramp *t = (struct wz_timer_tramp *)p;
    return (uint32_t)cd_x86_call2(t->fn, interval, (uint64_t)(uintptr_t)t->udata);
}
static int wrap_SDL_AddTimer(uint32_t interval, uint64_t cb, void *param) {
    int (*real)(uint32_t, uint32_t (*)(uint32_t, void *), void *) =
        (int (*)(uint32_t, uint32_t (*)(uint32_t, void *), void *))wz_wrap_real_sdl("SDL_AddTimer");
    if (!real) return 0;
    if (!CD_IN_TEXT(cb)) return real(interval, (uint32_t (*)(uint32_t, void *))(uintptr_t)cb, param);
    struct wz_timer_tramp *t = malloc(sizeof *t);
    t->fn = cb; t->udata = param;
    int id = real(interval, sdl_timer_tramp, t);
    if (!id) free(t);
    return id;
}

static volatile uint64_t g_ev_filter_fn;
static int sdl_ev_filter_tramp(void *udata, void *ev) {
    uint64_t f = g_ev_filter_fn;
    return f ? (int)(uint32_t)cd_x86_call2(f, (uint64_t)(uintptr_t)udata, (uint64_t)(uintptr_t)ev) : 1;
}
static void wrap_SDL_SetEventFilter(uint64_t fn, void *udata) {
    void (*real)(int (*)(void *, void *), void *) = (void (*)(int (*)(void *, void *), void *))wz_wrap_real_sdl("SDL_SetEventFilter");
    if (!real) return;
    if (!fn || !CD_IN_TEXT(fn)) { g_ev_filter_fn = 0; real((int (*)(void *, void *))(uintptr_t)fn, udata); return; }
    g_ev_filter_fn = fn; real(sdl_ev_filter_tramp, udata);
}
static int wrap_SDL_GetEventFilter(uint64_t *fn, void **udata) {
    int (*real)(void **, void **) = (int (*)(void **, void **))wz_wrap_real_sdl("SDL_GetEventFilter");
    void *rf = 0; int ok = real ? real(&rf, udata) : 0;
    if (fn) *fn = (rf == (void *)sdl_ev_filter_tramp) ? g_ev_filter_fn : (uint64_t)(uintptr_t)rf;
    return ok;
}
static void wrap_SDL_AddEventWatch(uint64_t fn, void *ud) { (void)fn; (void)ud; }
static void wrap_SDL_DelEventWatch(uint64_t fn, void *ud) { (void)fn; (void)ud; }
static void wrap_SDL_FilterEvents(uint64_t fn, void *ud) {
    void (*real)(int (*)(void *, void *), void *) = (void (*)(int (*)(void *, void *), void *))wz_wrap_real_sdl("SDL_FilterEvents");
    if (!real) return;
    if (!CD_IN_TEXT(fn)) { real((int (*)(void *, void *))(uintptr_t)fn, ud); return; }
    uint64_t prev = g_ev_filter_fn; g_ev_filter_fn = fn;
    real(sdl_ev_filter_tramp, ud);
    g_ev_filter_fn = prev;
}

static void wrap_SDL_AddHintCallback(const char *n, uint64_t cb, void *ud) { (void)n; (void)cb; (void)ud; }
static void wrap_SDL_DelHintCallback(const char *n, uint64_t cb, void *ud) { (void)n; (void)cb; (void)ud; }

static volatile uint64_t g_log_fn;
static void sdl_log_tramp(void *ud, int cat, int prio, const char *msg) {
    uint64_t f = g_log_fn;
    if (f) cd_x86_call4(f, (uint64_t)(uintptr_t)ud, (uint64_t)cat, (uint64_t)prio, (uint64_t)(uintptr_t)msg);
}
static void wrap_SDL_LogSetOutputFunction(uint64_t fn, void *ud) {
    void (*real)(void (*)(void *, int, int, const char *), void *) =
        (void (*)(void (*)(void *, int, int, const char *), void *))wz_wrap_real_sdl("SDL_LogSetOutputFunction");
    if (!real) return;
    if (!fn || !CD_IN_TEXT(fn)) { g_log_fn = 0; real((void (*)(void *, int, int, const char *))(uintptr_t)fn, ud); return; }
    g_log_fn = fn; real(sdl_log_tramp, ud);
}
static void wrap_SDL_LogGetOutputFunction(uint64_t *fn, void **ud) {
    void (*real)(void **, void **) = (void (*)(void **, void **))wz_wrap_real_sdl("SDL_LogGetOutputFunction");
    void *rf = 0; if (real) real(&rf, ud);
    if (fn) *fn = (rf == (void *)sdl_log_tramp) ? g_log_fn : (uint64_t)(uintptr_t)rf;
}

static volatile uint64_t g_assert_fn;
static int sdl_assert_tramp(const void *data, void *ud) {
    return g_assert_fn ? (int)(uint32_t)cd_x86_call2(g_assert_fn, (uint64_t)(uintptr_t)data, (uint64_t)(uintptr_t)ud) : 2;
}
static void wrap_SDL_SetAssertionHandler(uint64_t fn, void *ud) {
    void (*real)(int (*)(const void *, void *), void *) = (void (*)(int (*)(const void *, void *), void *))wz_wrap_real_sdl("SDL_SetAssertionHandler");
    if (!real) return;
    if (!fn || !CD_IN_TEXT(fn)) { g_assert_fn = 0; real((int (*)(const void *, void *))(uintptr_t)fn, ud); return; }
    g_assert_fn = fn; real(sdl_assert_tramp, ud);
}
static uint64_t wrap_SDL_GetAssertionHandler(void **ud) {
    void *(*real)(void **) = (void *(*)(void **))wz_wrap_real_sdl("SDL_GetAssertionHandler");
    void *rf = real ? real(ud) : 0;
    return (rf == (void *)sdl_assert_tramp) ? g_assert_fn : (uint64_t)(uintptr_t)rf;
}

static __thread uint64_t g_cmp_stack[16];
static __thread int g_cmp_sp;
static int sdl_cmp_tramp(const void *a, const void *b) {
    uint64_t fn = g_cmp_stack[g_cmp_sp - 1];
    return (int)(uint32_t)cd_x86_call2(fn, (uint64_t)(uintptr_t)a, (uint64_t)(uintptr_t)b);
}
static void wrap_SDL_qsort(void *base, size_t n, size_t sz, uint64_t cmp) {
    if (!CD_IN_TEXT(cmp)) { qsort(base, n, sz, (int (*)(const void *, const void *))(uintptr_t)cmp); return; }
    if (g_cmp_sp >= 16) cd_fatal("SDL_qsort recursion depth > 16");
    g_cmp_stack[g_cmp_sp++] = cmp;
    qsort(base, n, sz, sdl_cmp_tramp);
    g_cmp_sp--;
}
static void *wrap_SDL_bsearch(const void *key, const void *base, size_t n, size_t sz, uint64_t cmp) {
    if (!CD_IN_TEXT(cmp)) return bsearch(key, base, n, sz, (int (*)(const void *, const void *))(uintptr_t)cmp);
    if (g_cmp_sp >= 16) cd_fatal("SDL_bsearch recursion depth > 16");
    g_cmp_stack[g_cmp_sp++] = cmp;
    void *r = bsearch(key, base, n, sz, sdl_cmp_tramp);
    g_cmp_sp--;
    return r;
}

static void wrap_SDL_TLSSet_destructor_unused(void *p) { (void)p; }
static int wrap_SDL_TLSSet(unsigned id, const void *val, uint64_t dtor) {
    int (*real)(unsigned, const void *, void (*)(void *)) =
        (int (*)(unsigned, const void *, void (*)(void *)))wz_wrap_real_sdl("SDL_TLSSet");
    if (!real) return -1;
    (void)wrap_SDL_TLSSet_destructor_unused;
    if (!dtor || !CD_IN_TEXT(dtor)) return real(id, val, (void (*)(void *))(uintptr_t)dtor);
    return real(id, val, 0);
}
static int wrap_SDL_SetWindowHitTest(void *win, uint64_t cb, void *data) { (void)win; (void)cb; (void)data; return -1; }

static char *wrap_SDL_GetPrefPath(const char *org, const char *app) {
    char *(*real)(const char *, const char *) = (char *(*)(const char *, const char *))wz_wrap_real_sdl("SDL_GetPrefPath");
#ifndef __BIONIC__
    if (real) return real(org, app);
#else
    (void)real;
#endif
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    char buf[1024];
    const char *a = (app && *app) ? app : (org && *org ? org : "warzone2100");
    if (xdg && *xdg)
        snprintf(buf, sizeof buf, "%s/%s/", xdg, a);
    else
        snprintf(buf, sizeof buf, "%s/.local/share/%s/", home && *home ? home : ".", a);
    for (char *p = buf + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(buf, 0777); *p = '/'; }
    void *(*sdl_malloc)(size_t) = (void *(*)(size_t))wz_wrap_real_sdl("SDL_malloc");
    size_t n = strlen(buf) + 1;
    char *out = (char *)(sdl_malloc ? sdl_malloc(n) : malloc(n));
    if (out) memcpy(out, buf, n);
    return out;
}

static int wrap_SDL_LinuxSetThreadPriority(int64_t tid, int prio) {
    int (*real)(int64_t, int) = (int (*)(int64_t, int))wz_wrap_real_sdl("SDL_LinuxSetThreadPriority");
    return real ? real(tid, prio) : 0;
}
static int wrap_SDL_LinuxSetThreadPriorityAndPolicy(int64_t tid, int prio, int pol) {
    int (*real)(int64_t, int, int) = (int (*)(int64_t, int, int))wz_wrap_real_sdl("SDL_LinuxSetThreadPriorityAndPolicy");
    return real ? real(tid, prio, pol) : 0;
}

/* ---- Headless offscreen cursor fallback + GL frame verification hook ---- */
#define WZ_DUMMY_CURSOR ((void *)(uintptr_t)0xdeadc001ULL)
static void *wrap_SDL_CreateColorCursor(void *surface, int hot_x, int hot_y) {
    void *(*real)(void *, int, int) = (void *(*)(void *, int, int))wz_wrap_real_sdl("SDL_CreateColorCursor");
    void *c = real ? real(surface, hot_x, hot_y) : 0;
    if (!c && cd_env_on("RECOMP_DUMMY_CURSOR")) return WZ_DUMMY_CURSOR;
    return c;
}
static void wrap_SDL_SetCursor(void *cursor) {
    if (cursor == WZ_DUMMY_CURSOR) return;
    void (*real)(void *) = (void (*)(void *))wz_wrap_real_sdl("SDL_SetCursor");
    if (real) real(cursor);
}
static void wrap_SDL_FreeCursor(void *cursor) {
    if (cursor == WZ_DUMMY_CURSOR) return;
    void (*real)(void *) = (void (*)(void *))wz_wrap_real_sdl("SDL_FreeCursor");
    if (real) real(cursor);
}

static uint64_t g_gl_frame_count;
static void (*p_glGetIntegerv)(unsigned int pname, int *data);
static void (*p_glReadPixels)(int x, int y, int width, int height, unsigned int format, unsigned int type, void *pixels);
static unsigned int (*p_glGetError)(void);

static void (*p_SDL_GL_GetDrawableSize)(void *win, int *w, int *h);

static void *lookup_gl_fn(const char *name) {
    void *(*sdl_gpa)(const char *) = (void *(*)(const char *))wz_wrap_real_sdl("SDL_GL_GetProcAddress");
    void *p = sdl_gpa ? sdl_gpa(name) : 0;
    if (!p) p = dlsym(RTLD_DEFAULT, name);
    return p;
}

static void wrap_SDL_GL_SwapWindow(void *win) {
    void (*real)(void *) = (void (*)(void *))wz_wrap_real_sdl("SDL_GL_SwapWindow");
    const char *dump_dir = getenv("RECOMP_GL_DUMP_DIR");
    const char *quit_s = getenv("RECOMP_GL_QUIT_AFTER");
    long quit_after = (quit_s && *quit_s) ? strtol(quit_s, 0, 10) : 0;

    if ((dump_dir && *dump_dir) || quit_after > 0) {
        uint64_t fnum = g_gl_frame_count++;
        if (!p_SDL_GL_GetDrawableSize)
            p_SDL_GL_GetDrawableSize = (void (*)(void *, int *, int *))wz_wrap_real_sdl("SDL_GL_GetDrawableSize");
        if (!p_glGetIntegerv) p_glGetIntegerv = (void (*)(unsigned int, int *))lookup_gl_fn("glGetIntegerv");
        if (!p_glReadPixels)  p_glReadPixels  = (void (*)(int, int, int, int, unsigned int, unsigned int, void *))lookup_gl_fn("glReadPixels");
        if (!p_glGetError)    p_glGetError    = (unsigned int (*)(void))lookup_gl_fn("glGetError");

        const char *max_s = getenv("RECOMP_GL_DUMP_MAX");
        long max_frames = (max_s && *max_s) ? strtol(max_s, 0, 10) : 16;
        if (p_glReadPixels && (!dump_dir || !*dump_dir || (long)fnum < max_frames)) {
            int w = 0, h = 0;
            if (p_SDL_GL_GetDrawableSize) p_SDL_GL_GetDrawableSize(win, &w, &h);
            if ((w <= 0 || h <= 0) && p_glGetIntegerv) {
                int vp[4] = {0, 0, 0, 0};
                p_glGetIntegerv(0x0BA2u /* GL_VIEWPORT */, vp);
                w = vp[2]; h = vp[3];
            }
            if (w > 0 && h > 0 && w <= 4096 && h <= 4096) {
                size_t rgba_sz = (size_t)w * (size_t)h * 4u;
                uint8_t *rgba = malloc(rgba_sz);
                if (rgba) {
                    p_glReadPixels(0, 0, w, h, 0x1908u /* GL_RGBA */, 0x1401u /* GL_UNSIGNED_BYTE */, rgba);
                    unsigned int err = p_glGetError ? p_glGetError() : 0;
                    uint64_t hash = 14695981039346656037ULL;
                    size_t nonzero = 0;
                    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
                        uint8_t r = rgba[4 * i + 0], g = rgba[4 * i + 1], b = rgba[4 * i + 2];
                        if (r || g || b) nonzero++;
                        hash ^= r; hash *= 1099511628211ULL;
                        hash ^= g; hash *= 1099511628211ULL;
                        hash ^= b; hash *= 1099511628211ULL;
                    }
                    cd_log("FRAME %llu %dx%d hash=0x%016llx nonzero=%zu err=0x%x",
                           (unsigned long long)fnum, w, h, (unsigned long long)hash, nonzero, err);
                    if (dump_dir && *dump_dir && (long)fnum < max_frames) {
                        mkdir(dump_dir, 0777);
                        char path[1024];
                        snprintf(path, sizeof path, "%s/frame_%04llu.ppm", dump_dir, (unsigned long long)fnum);
                        FILE *fp = fopen(path, "wb");
                        if (fp) {
                            fprintf(fp, "P6\n%d %d\n255\n", w, h);
                            uint8_t *row = malloc((size_t)w * 3u);
                            if (row) {
                                for (int y = h - 1; y >= 0; y--) {
                                    const uint8_t *src = rgba + (size_t)y * (size_t)w * 4u;
                                    for (int x = 0; x < w; x++) {
                                        row[3 * x + 0] = src[4 * x + 0];
                                        row[3 * x + 1] = src[4 * x + 1];
                                        row[3 * x + 2] = src[4 * x + 2];
                                    }
                                    fwrite(row, 1, (size_t)w * 3u, fp);
                                }
                                free(row);
                            }
                            fclose(fp);
                        }
                    }
                    free(rgba);
                }
            }
        }
        if (real) real(win);
        if (quit_after > 0 && (long)(fnum + 1) >= quit_after) {
            cd_log("RECOMP_GL_QUIT_AFTER=%ld reached after frame %llu; exiting 0", quit_after, (unsigned long long)fnum);
            fflush(NULL);
            _exit(0);
        }
        return;
    }

    if (real) real(win);
}

#define DEF_CUSTOM_GETTER(N) void *wz_wrap_##N(void) { return (void *)wrap_##N; }
DEF_CUSTOM_GETTER(SDL_vsnprintf)
DEF_CUSTOM_GETTER(SDL_vsscanf)
DEF_CUSTOM_GETTER(SDL_vasprintf)
DEF_CUSTOM_GETTER(SDL_LogMessageV)
DEF_CUSTOM_GETTER(SDL_GL_GetProcAddress)
DEF_CUSTOM_GETTER(SDL_GL_LoadLibrary)
DEF_CUSTOM_GETTER(SDL_CreateThread)
DEF_CUSTOM_GETTER(SDL_CreateThreadWithStackSize)
DEF_CUSTOM_GETTER(SDL_OpenAudio)
DEF_CUSTOM_GETTER(SDL_OpenAudioDevice)
DEF_CUSTOM_GETTER(SDL_AddTimer)
DEF_CUSTOM_GETTER(SDL_SetEventFilter)
DEF_CUSTOM_GETTER(SDL_GetEventFilter)
DEF_CUSTOM_GETTER(SDL_AddEventWatch)
DEF_CUSTOM_GETTER(SDL_DelEventWatch)
DEF_CUSTOM_GETTER(SDL_FilterEvents)
DEF_CUSTOM_GETTER(SDL_AddHintCallback)
DEF_CUSTOM_GETTER(SDL_DelHintCallback)
DEF_CUSTOM_GETTER(SDL_LogSetOutputFunction)
DEF_CUSTOM_GETTER(SDL_LogGetOutputFunction)
DEF_CUSTOM_GETTER(SDL_SetAssertionHandler)
DEF_CUSTOM_GETTER(SDL_GetAssertionHandler)
DEF_CUSTOM_GETTER(SDL_qsort)
DEF_CUSTOM_GETTER(SDL_bsearch)
DEF_CUSTOM_GETTER(SDL_TLSSet)
DEF_CUSTOM_GETTER(SDL_SetWindowHitTest)
DEF_CUSTOM_GETTER(SDL_GetPrefPath)
DEF_CUSTOM_GETTER(SDL_LinuxSetThreadPriority)
DEF_CUSTOM_GETTER(SDL_LinuxSetThreadPriorityAndPolicy)
DEF_CUSTOM_GETTER(SDL_CreateColorCursor)
DEF_CUSTOM_GETTER(SDL_SetCursor)
DEF_CUSTOM_GETTER(SDL_FreeCursor)
DEF_CUSTOM_GETTER(SDL_GL_SwapWindow)
