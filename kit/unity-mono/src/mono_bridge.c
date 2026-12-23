/* mono_bridge.c - lifted UnityPlayer <-> native ARM64 Mono.
 * UnityPlayer dlopen()s libmonobdwgc-2.0.so and dlsym()s 284 mono_* names. The shipped x86 Mono is a JIT that emits x86, so
 * the native ARM64 build of the same Unity fork is served instead (shipped managed assemblies unchanged). Calls into Mono go
 * through the generic native thunk; every function pointer handed TO Mono must become a native->x86 callback thunk. */
#include "cd_rt.h"
#include "col_x11.h"
#include "x86va.h"
#include <dlfcn.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *col_x86_thunk(uint64_t vma, const char *name);
void cd_gil_foreach_estack(void (*fn)(void *lo, void *hi));
static void *g_mono;
static int g_trace = -1;

#ifndef COL_MONO_DIR
#define COL_MONO_DIR "."
#endif
static const char *mono_dir(void) {
    static const char *d;
    if (!d) { d = getenv("COLONISTS_MONO_DIR"); if (!d || !*d) d = COL_MONO_DIR; }
    return d;
}
static void *real(const char *n) {
    void *p = dlsym(g_mono, n);
    if (!p) cd_fatal("native Mono lacks %s", n);
    return p;
}
#define REAL(name) ({ static void *p_; if (!p_) p_ = real(#name); p_; })
#define TH(a, nm) ((long)(uintptr_t)col_x86_thunk((uint64_t)(a), nm))

/* wrappers for functions that receive callbacks: bit i of MASK = argument i is a function pointer */
typedef long (*fn6)(long, long, long, long, long, long);
#define CBW(name, MASK) static long w_##name(long a, long b, long c, long d, long e, long f) { \
    if ((MASK) & 1) a = TH(a, #name);  if ((MASK) & 2) b = TH(b, #name);  if ((MASK) & 4) c = TH(c, #name); \
    if ((MASK) & 8) d = TH(d, #name);  if ((MASK) & 16) e = TH(e, #name); \
    return ((fn6)REAL(name))(a, b, c, d, e, f); }
CBW(mono_assembly_foreach, 1)
CBW(mono_profiler_install, 2)
CBW(mono_profiler_install_gc, 3)
CBW(mono_profiler_set_coverage_filter_callback, 2)
CBW(mono_profiler_get_coverage_data, 4)
CBW(mono_profiler_get_all_coverage_data, 2)
CBW(mono_set_find_plugin_callback, 1)
CBW(mono_trace_set_log_handler, 1)
CBW(mono_unity_assembly_mempool_chunk_foreach, 2)
CBW(mono_unity_domain_mempool_chunk_foreach, 2)
CBW(mono_unity_image_set_mempool_chunk_foreach, 1)
CBW(mono_unity_root_domain_mempool_chunk_foreach, 1)
CBW(mono_unity_gc_handles_foreach_get_target, 1)
CBW(mono_unity_gc_heap_foreach, 1)
CBW(mono_unity_class_for_each, 1)
CBW(mono_unity_liveness_allocate_struct, 4 | 16)
CBW(mono_unity_type_get_name_full_chunked, 2)
CBW(mono_stack_walk, 1)
CBW(mono_stack_walk_no_il, 1)

void *col_ui_icall(void *mono, const char *name, void *p);      /* col_ui.c: UI size on small screens */
static void w_mono_add_internal_call(const char *name, uint64_t fn) {
    ((void (*)(const char *, void *))REAL(mono_add_internal_call))(name, col_ui_icall(g_mono, name, col_x86_thunk(fn, name)));
}

/* dl fallback: symbols returned by lifted code may be x86 entry points -> thunk them */
static uint64_t g_fb_sym;
static void *fb_symbol(void *h, const char *name, char **err, void *user) {
    uint64_t r = cd_x86_call4(g_fb_sym, (uint64_t)(uintptr_t)h, (uint64_t)(uintptr_t)name, (uint64_t)(uintptr_t)err, (uint64_t)(uintptr_t)user);
    return col_x86_thunk(r, name);
}
static void *w_mono_dl_fallback_register(uint64_t load, uint64_t sym, uint64_t cls, void *user) {
    g_fb_sym = sym;
    return ((void *(*)(void *, void *, void *, void *))REAL(mono_dl_fallback_register))(
        col_x86_thunk(load, "dl_load"), sym ? (void *)fb_symbol : 0, col_x86_thunk(cls, "dl_close"), user);
}

/* vprintf hook: Mono passes an AAPCS64 va_list; format natively, hand the lifted hook ("%s", x86 va_list{text}) */
static uint64_t g_vprintf;
static int mono_vprintf(const char *fmt, va_list ap) {
    char *s = 0;
    int n = vasprintf(&s, fmt, ap);
    if (n < 0) return n;
    if (g_vprintf) {
        uint64_t slot[2] = {(uint64_t)(uintptr_t)s, 0};
        struct x86_va_list v = {48, 176, (uint64_t)(uintptr_t)slot, 0};
        cd_x86_call2(g_vprintf, (uint64_t)(uintptr_t)"%s", (uint64_t)(uintptr_t)&v);
    } else fputs(s, stderr);
    free(s);
    return n;
}
static void w_mono_unity_set_vprintf_func(uint64_t fn) {
    g_vprintf = fn;
    ((void (*)(void *))REAL(mono_unity_set_vprintf_func))((void *)mono_vprintf);
}

/* unitytls interface: struct of constants + x86 function pointers -> copy with thunks (managed code calls them) */
static void w_mono_unity_install_unitytls_interface(const uint64_t *t) {
    static uint64_t copy[128];
    if (t) {
        int n = 0;
        for (int i = 0; i < 128 && CD_IN_IMAGE(&t[i]); i++) {
            copy[i] = CD_IN_TEXT(t[i]) ? (uint64_t)(uintptr_t)col_x86_thunk(t[i], "unitytls") : t[i];
            n += copy[i] != t[i];
        }
        if (g_trace) cd_log("unitytls: %d function pointers thunked", n);
    }
    ((void (*)(const void *))REAL(mono_unity_install_unitytls_interface))(t ? copy : 0);
}

/* ---- GC: Boehm scans native stacks only; managed pointers held by lifted code live on the emulated x86 stacks and in the
 * register bank, so push those as conservative roots during mark. ---- */
static void (*g_prev_roots)(void);
static void (*g_push_stack)(void *, void *);
static void push_range(void *lo, void *hi) { if (lo < hi) g_push_stack(lo, hi); }
static void col_push_roots(void) {
    uint64_t *const regs[] = {&rax, &rbx, &rcx, &rdx, &rsi, &rdi, &rbp, &r8, &r9, &r10, &r11, &r12, &r13, &r14, &r15};
    for (unsigned i = 0; i < sizeof regs / sizeof *regs; i++) push_range(regs[i], regs[i] + 1);
    uint8_t *const xm[] = {xmm0, xmm1, xmm2, xmm3, xmm4, xmm5, xmm6, xmm7, xmm8, xmm9, xmm10, xmm11, xmm12, xmm13, xmm14, xmm15};
    for (unsigned i = 0; i < 16; i++) push_range(xm[i], xm[i] + 16);
    cd_gil_foreach_estack(push_range);
    if (g_prev_roots) g_prev_roots();
}
void cd_gil_defer_suspend(int sig);
static void *w_mono_jit_init_version(const char *dom, const char *ver) {
    void *d = ((void *(*)(const char *, const char *))REAL(mono_jit_init_version))(dom, ver);
    g_push_stack = (void (*)(void *, void *))dlsym(g_mono, "GC_push_all_stack");
    void *(*get)(void) = (void *(*)(void))dlsym(g_mono, "GC_get_push_other_roots");
    void (*set)(void (*)(void)) = (void (*)(void (*)(void)))dlsym(g_mono, "GC_set_push_other_roots");
    if (!g_push_stack || !get || !set) cd_fatal("native Mono: GC root hooks not exported");
    g_prev_roots = (void (*)(void))get();
    set(col_push_roots);
    int (*sig)(void) = (int (*)(void))dlsym(g_mono, "GC_get_suspend_signal");
    if (!sig) cd_fatal("native Mono: GC_get_suspend_signal not exported");
    cd_gil_defer_suspend(sig());
    cd_log("mono: native ARM64 runtime up (domain %p); x86 stacks registered as GC roots", d);
    return d;
}

#define W(n) {#n, (void *)w_##n}
static const struct { const char *name; void *fn; } wraps[] = {
    W(mono_assembly_foreach), W(mono_profiler_install), W(mono_profiler_install_gc), W(mono_profiler_set_coverage_filter_callback),
    W(mono_profiler_get_coverage_data), W(mono_profiler_get_all_coverage_data), W(mono_set_find_plugin_callback),
    W(mono_trace_set_log_handler), W(mono_unity_assembly_mempool_chunk_foreach), W(mono_unity_domain_mempool_chunk_foreach),
    W(mono_unity_image_set_mempool_chunk_foreach), W(mono_unity_root_domain_mempool_chunk_foreach),
    W(mono_unity_gc_handles_foreach_get_target), W(mono_unity_gc_heap_foreach), W(mono_unity_class_for_each),
    W(mono_unity_liveness_allocate_struct), W(mono_unity_type_get_name_full_chunked), W(mono_stack_walk), W(mono_stack_walk_no_il),
    W(mono_add_internal_call), W(mono_dl_fallback_register), W(mono_unity_set_vprintf_func),
    W(mono_unity_install_unitytls_interface), W(mono_jit_init_version),
};

/* ---- other dlopen()ed libraries (X11, Vulkan, D-Bus, ALSA, GL): same generic ABI, but these take x86 callbacks ---- */
#define XCB(name, MASK) static fn6 r_##name; static long x_##name(long a, long b, long c, long d, long e, long f) { \
    if ((MASK) & 1) a = TH(a, #name);  if ((MASK) & 2) b = TH(b, #name);  if ((MASK) & 4) c = TH(c, #name); \
    if ((MASK) & 8) d = TH(d, #name);  return r_##name(a, b, c, d, e, f); }
XCB(XSetErrorHandler, 1) XCB(XSetIOErrorHandler, 1) XCB(XIfEvent, 4) XCB(XCheckIfEvent, 4) XCB(XPeekIfEvent, 4)
XCB(XSetAfterFunction, 2) XCB(dbus_connection_add_filter, 2 | 8) 
XCB(glDebugMessageCallback, 1) XCB(glDebugMessageCallbackARB, 1) XCB(glDebugMessageCallbackKHR, 1) XCB(glDebugMessageCallbackAMD, 1)
/* variadic log handler: silenced instead of translated */
static fn6 r_snd_lib_error_set_handler;
static void alsa_quiet(const char *f, int l, const char *fn, int e, const char *fmt, ...) { (void)f; (void)l; (void)fn; (void)e; (void)fmt; }
static long x_snd_lib_error_set_handler(long a) { return r_snd_lib_error_set_handler(a ? (long)(uintptr_t)alsa_quiet : 0, 0, 0, 0, 0, 0); }

/* Vulkan: the only x86 pointers that can reach the driver are VkAllocationCallbacks (always the LAST pointer argument of
 * create/destroy calls) and debug callbacks. Device type spoof: Unity refuses VK_PHYSICAL_DEVICE_TYPE_CPU (lavapipe). */
static void *(*r_vkGetInstanceProcAddr)(void *, const char *);
static void *(*r_vkGetDeviceProcAddr)(void *, const char *);
static void (*r_vkGetPhysicalDeviceProperties)(void *, uint32_t *);
static void (*r_vkGetPhysicalDeviceProperties2)(void *, void *);
static void x_vkGetPhysicalDeviceProperties(void *pd, uint32_t *p) {
    r_vkGetPhysicalDeviceProperties(pd, p);
    if (p[4] == 4 && cd_env_on("COL_VK_ALLOW_CPU")) p[4] = 2;      /* deviceType: CPU -> DISCRETE_GPU */
}
static void x_vkGetPhysicalDeviceProperties2(void *pd, void *p2) {
    r_vkGetPhysicalDeviceProperties2(pd, p2);
    uint32_t *p = (uint32_t *)((char *)p2 + 16);
    if (p[4] == 4 && cd_env_on("COL_VK_ALLOW_CPU")) p[4] = 2;
}
static void *vk_wrap(const char *n, void *p);
void cd_native_reg(void *fn, const char *name, int keep);
/* short functions that never wait, never run managed code and never start a collection */
static int keeps(const char *n) {
    static const char *const l[] = {"mono_gc_wbarrier_set_field", "mono_gc_wbarrier_set_arrayref", "mono_gc_is_incremental", "mono_gc_get_max_time_slice_ns", "mono_gc_set_max_time_slice_ns",
        "mono_method_get_class", "mono_class_is_valuetype", "mono_object_get_class", "mono_class_is_subclass_of", "mono_class_get_parent", "mono_signature_get_param_count", "mono_signature_is_instance",
        "mono_domain_get", "mono_gchandle_get_target", "mono_object_unbox", "mono_array_length", "mono_array_addr_with_size", "mono_string_length", "mono_string_chars", "mono_class_get_image",
        "vkGetFenceStatus", "vkUpdateDescriptorSets", "vkUpdateDescriptorSetWithTemplateKHR", "vkUpdateDescriptorSetWithTemplate", "vkGetPhysicalDeviceMemoryProperties2KHR",
        "vkEndCommandBuffer", "vkBeginCommandBuffer", 0};
    if (!strncmp(n, "vkCmd", 5)) return 1;
    for (int i = 0; l[i]; i++) if (!strcmp(n, l[i])) return 1;
    return 0;
}
static void *x_vkGetInstanceProcAddr(void *i, const char *n) { void *p = vk_wrap(n, r_vkGetInstanceProcAddr(i, n)); cd_native_reg(p, n, keeps(n)); return p; }
static void *x_vkGetDeviceProcAddr(void *d, const char *n) { void *p = vk_wrap(n, r_vkGetDeviceProcAddr(d, n)); cd_native_reg(p, n, keeps(n)); return p; }
static int fakex(void) {
#ifdef __ANDROID__
    return 1;
#else
    static int v = -1; if (v < 0) v = cd_env_on("COL_FAKEX"); return v;
#endif
}
static void *vk_wrap(const char *n, void *p) {
    if (fakex()) p = col_vk_host_wrap(n, p, 0);
    if (!p) return 0;
#define VKW(f) if (!strcmp(n, #f)) { r_##f = (__typeof__(r_##f))p; return (void *)x_##f; }
    VKW(vkGetInstanceProcAddr) VKW(vkGetDeviceProcAddr) VKW(vkGetPhysicalDeviceProperties) VKW(vkGetPhysicalDeviceProperties2)
    if (!strcmp(n, "vkGetPhysicalDeviceProperties2KHR")) { r_vkGetPhysicalDeviceProperties2 = (__typeof__(r_vkGetPhysicalDeviceProperties2))p; return (void *)x_vkGetPhysicalDeviceProperties2; }
    return p;
}

void col_probe(void *mono);
void col_probe_now(void) { col_probe(g_mono); }
void col_pmip(void) {                     /* measuring aid: names for the JIT addresses in the file $COL_PMIP -> $COL_PMIP.out (scripts/perf_top.py) */
    const char *e = getenv("COL_PMIP"); char l[64], o[1024]; char *(*pm)(void *) = (char *(*)(void *))dlsym(g_mono, "mono_pmip"); if (!e || !pm) return;
    snprintf(o, sizeof o, "%s.tmp", e); FILE *f = fopen(e, "r"), *g = fopen(o, "w"); if (!f || !g) return;
    while (fgets(l, sizeof l, f)) { uint64_t a = strtoull(l, 0, 16); char *s = pm((void *)(uintptr_t)a); fprintf(g, "%llx %s\n", (unsigned long long)a, s ? s : "?"); }
    fclose(f); fclose(g); char d[1024]; snprintf(d, sizeof d, "%s.out", e); rename(o, d); cd_log("pmip done");
}
static int ends_with(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && !strcmp(s + a - b, suf);
}
void *col_alsa_sym(const char *n);
void *col_glx_sym(const char *n);
void *col_udev_sym(const char *n);
static int g_alsa, g_glx, g_udev; static int g_xlib;              /* its address is the handle of the built-in Xlib */
/* Mono's own dlopen()s (P/Invoke through the shipped dllmap: $mono_libdir/libmono-native.so is the x86 file, libc.so.6 does
 * not exist on Android): native replacements by base name. Runs on native Mono code, never touches x86 state. */
static void *dlfb_load(const char *name, int flags, char **err, void *user) {
    (void)flags; (void)err; (void)user;
    if (!name) return 0;
    const char *base = strrchr(name, '/'); base = base ? base + 1 : name;
    char buf[1024]; void *h = 0;
    if (!strcmp(base, "libmono-native.so") || !strcmp(base, "libMonoPosixHelper.so")) {
        snprintf(buf, sizeof buf, "%s/%s", mono_dir(), base);
        h = dlopen(buf, RTLD_NOW);
        if (!h) cd_log("mono dl fallback: %s: %s", buf, dlerror());
    }
#ifdef __ANDROID__
    else if (!strcmp(base, "libc.so.6") || !strcmp(base, "libc")) h = dlopen("libc.so", RTLD_NOW);
#endif
    if (cd_env_on("COL_DLTRACE")) cd_log("mono dl fallback %s -> %p", name, h);
    return h;
}
static void *dlfb_sym(void *h, const char *name, char **err, void *user) { (void)err; (void)user; return dlsym(h, name); }
static void *dlfb_close(void *h, void *user) { (void)h; (void)user; return 0; }

void *col_dlopen(const char *path, int flags) {
    if (g_trace < 0) g_trace = cd_env_on("COL_DLTRACE");
    void *h = 0;
    if (path) {
        const char *base = strrchr(path, '/');
        base = base ? base + 1 : path;
        if (ends_with(base, "libmonobdwgc-2.0.so") || ends_with(base, "libmono-native.so") || ends_with(base, "libMonoPosixHelper.so")) {
            char buf[1024];
#ifdef __ANDROID__      /* libmono-native.so has DT_NEEDED libmonoboehm-2.0.so: one copy under that name */
            const char *nb = ends_with(base, "libmonobdwgc-2.0.so") ? "libmonoboehm-2.0.so" : base;
#else
            const char *nb = base;
#endif
            snprintf(buf, sizeof buf, "%s/%s", mono_dir(), nb);
            h = dlopen(buf, flags | RTLD_GLOBAL);
            if (!h) cd_fatal("cannot load native Mono %s: %s", buf, dlerror());
            if (ends_with(base, "libmonobdwgc-2.0.so") && g_mono != h) {
                g_mono = h;
                void *(*reg)(void *, void *, void *, void *) = (void *(*)(void *, void *, void *, void *))dlsym(h, "mono_dl_fallback_register");
                if (reg) reg((void *)dlfb_load, (void *)dlfb_sym, (void *)dlfb_close, 0);
            }
            if (g_trace) cd_log("dlopen %s -> native %s", path, buf);
            return h;
        }
        if (!strncmp(base, "libasound.so", 12) && (fakex() || getenv("COL_PCM_OUT"))) { if (g_trace) cd_log("dlopen %s -> built-in ALSA", path); return &g_alsa; }
        if (!strncmp(base, "libdbus-1", 9) || !strncmp(base, "libibus", 7)) { if (g_trace) cd_log("dlopen %s -> reported missing", path); return 0; }   /* SDL passes x86 va_lists to it; only screensaver/IME use */
        if (fakex() && !strncmp(base, "libudev.so", 10)) { if (g_trace) cd_log("dlopen %s -> built-in, no devices", path); return &g_udev; }
        if (fakex() && !strncmp(base, "libGL.so", 8)) { if (g_trace) cd_log("dlopen %s -> built-in GLX (visuals only)", path); return &g_glx; }
        if (fakex() && (!strncmp(base, "libGL", 5) || !strncmp(base, "libEGL", 6) || !strncmp(base, "libOpenGL", 9))) return 0;
        if (!strncmp(base, "libpulse", 8) && (fakex() || getenv("COL_PCM_OUT"))) return 0;
        int x = fakex() ? col_x11_lib(path) : 0;
        if (x) { if (g_trace) cd_log("dlopen %s -> %s", path, x > 0 ? "built-in Xlib" : "reported missing"); return x > 0 ? (void *)&g_xlib : 0; }
    }
#ifdef __ANDROID__      /* no soname versions there: the engine and SDL ask for libvulkan.so.1 */
    if (path && ends_with(path, "libvulkan.so.1")) path = "libvulkan.so";
#endif
    h = dlopen(path, flags);
#ifdef __ANDROID__
    if (!h) cd_log("dlopen %s failed: %s", path ? path : "(self)", dlerror());
#endif
    if (g_trace) cd_log("dlopen %s -> %p", path ? path : "(self)", h);
    return h;
}
void *col_dlsym(void *handle, const char *sym) {
    if (handle && handle == g_mono)
        for (unsigned i = 0; i < sizeof wraps / sizeof *wraps; i++)
            if (!strcmp(wraps[i].name, sym)) return wraps[i].fn;
    void *p = handle == &g_xlib ? col_x11_sym(sym) : handle == &g_alsa ? col_alsa_sym(sym) : handle == &g_glx ? col_glx_sym(sym) : handle == &g_udev ? col_udev_sym(sym) : dlsym(handle, sym);
    if (p && handle != g_mono) {
#define XW(f) if (!strcmp(sym, #f)) { r_##f = (fn6)p; p = (void *)x_##f; }
        XW(XSetErrorHandler) XW(XSetIOErrorHandler) XW(XIfEvent) XW(XCheckIfEvent) XW(XPeekIfEvent) XW(XSetAfterFunction)
        XW(dbus_connection_add_filter) XW(glDebugMessageCallback) XW(glDebugMessageCallbackARB) XW(glDebugMessageCallbackKHR)
        XW(glDebugMessageCallbackAMD) XW(snd_lib_error_set_handler)
        if (!strncmp(sym, "vk", 2)) p = vk_wrap(sym, p);
    }
    cd_native_reg(p, sym, keeps(sym));
    if (g_trace > 0 && handle != g_mono) cd_log("dlsym %s -> %p", sym, p);
    return p;
}
int col_dlclose(void *handle) { return handle == g_mono || handle == (void *)&g_xlib || handle == (void *)&g_alsa || handle == (void *)&g_glx || handle == (void *)&g_udev ? 0 : dlclose(handle); }
