/* vk_host.c - Vulkan window-system glue for the built-in Xlib (col_x11.c).
 *
 * UnityPlayer (Linux) knows VK_KHR_xlib_surface only. Android: the extension name is translated both ways and
 * vkCreateXlibSurfaceKHR becomes vkCreateAndroidSurfaceKHR on the activity's ANativeWindow. Linux: a real X window on
 * $DISPLAY (real libX11), so the output can be screenshotted.
 * Android drivers differ from desktop ones in the swapchain: compositeAlpha is usually INHERIT only and
 * currentTransform follows the panel, so both are corrected at vkCreateSwapchainKHR. */
#define _GNU_SOURCE
#include "cd_rt.h"
#ifdef __ANDROID__
#define VK_USE_PLATFORM_ANDROID_KHR
#include <android/native_window.h>
#else
#include <dlfcn.h>
#endif
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "col_x11.h"

#ifdef __ANDROID__
#define NATIVE_EXT "VK_KHR_android_surface"
static ANativeWindow *volatile g_win; static volatile int g_gen;       /* g_gen: which window; a new one after every absence */
void col_set_native_window(void *w) {
    static void *last; static int gone = 1;
    if (!w) { g_win = 0; gone = 1; cd_log("window gone"); return; }
    col_x11_set_size(ANativeWindow_getWidth(w), ANativeWindow_getHeight(w));
    if (!gone && w == last) { ANativeWindow_release(w); return; }
    last = w; gone = 0; g_win = w; __atomic_add_fetch(&g_gen, 1, __ATOMIC_SEQ_CST); cd_log("window %d", g_gen);
}
static int win_ok(void) { return g_win != 0; }
void col_x11_host_open(int *w, int *h) {
    const char *ca = getenv("COL_ARGS");
    if ((ca && strstr(ca, "-nographics")) || getenv("COL_FAKEWIN")) { *w = 1280; *h = 720; return; }   /* emulated tests: no surface */
    for (int i = 0; !g_win && i < 3000; i++) usleep(10000);
    if (!g_win) cd_fatal("no ANativeWindow after 30 s");
    *w = ANativeWindow_getWidth(g_win); *h = ANativeWindow_getHeight(g_win);
}
static VkResult mk_surface(PFN_vkGetInstanceProcAddr gipa, VkInstance i, VkSurfaceKHR *s) {
    PFN_vkCreateAndroidSurfaceKHR f = (PFN_vkCreateAndroidSurfaceKHR)gipa(i, "vkCreateAndroidSurfaceKHR");
    VkAndroidSurfaceCreateInfoKHR ci = {VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, 0, 0, g_win};
    return f ? f(i, &ci, 0, s) : VK_ERROR_EXTENSION_NOT_PRESENT;
}
#else
#define NATIVE_EXT "VK_KHR_xlib_surface"
static void *g_rd; static volatile unsigned long g_rw; static volatile int g_gen = 1;
static int win_ok(void) { return g_rw != 0; }
void col_set_native_window(void *w) { (void)w; }
void col_x11_host_open(int *w, int *h) {
    const char *e = getenv("COL_WINSIZE"); if (e) sscanf(e, "%dx%d", w, h);
    void *x = dlopen("libX11.so.6", RTLD_NOW);
    if (!x) { cd_log("x11 host: no libX11"); return; }
    void *(*od)(const char *) = (void *(*)(const char *))dlsym(x, "XOpenDisplay"); unsigned long (*root)(void *) = (unsigned long (*)(void *))dlsym(x, "XDefaultRootWindow");
    unsigned long (*cw)(void *, unsigned long, int, int, unsigned, unsigned, unsigned, unsigned long, unsigned long) = (unsigned long (*)(void *, unsigned long, int, int, unsigned, unsigned, unsigned, unsigned long, unsigned long))dlsym(x, "XCreateSimpleWindow");
    int (*mw)(void *, unsigned long) = (int (*)(void *, unsigned long))dlsym(x, "XMapWindow"); int (*sy)(void *, int) = (int (*)(void *, int))dlsym(x, "XSync"); int (*it)(void) = (int (*)(void))dlsym(x, "XInitThreads");
    static int ww, wh; ww = *w; wh = *h;
    if (g_rd) { g_rw = cw(g_rd, root(g_rd), 0, 0, (unsigned)ww, (unsigned)wh, 0, 0, 0); mw(g_rd, g_rw); sy(g_rd, 0); __atomic_add_fetch(&g_gen, 1, __ATOMIC_SEQ_CST); return; }
    it(); g_rd = od(0); if (!g_rd) { cd_log("x11 host: cannot open $DISPLAY"); return; }
    g_rw = cw(g_rd, root(g_rd), 0, 0, (unsigned)*w, (unsigned)*h, 0, 0, 0); mw(g_rd, g_rw); sy(g_rd, 0);
}
/* test: what Android does when the user leaves the app. The window is destroyed and a new one appears after ms */
#include <pthread.h>
static int xerr(void *d, void *e) { (void)d; (void)e; return 0; }
static void *lose_thr(void *a) {
    void *x = dlopen("libX11.so.6", RTLD_NOW); int (*dw)(void *, unsigned long) = (int (*)(void *, unsigned long))dlsym(x, "XDestroyWindow"); int (*sy)(void *, int) = (int (*)(void *, int))dlsym(x, "XSync");
    ((void *(*)(void *))dlsym(x, "XSetErrorHandler"))((void *)xerr);
    unsigned long w = g_rw; cd_log("window gone"); g_rw = 0; dw(g_rd, w); sy(g_rd, 0);
    usleep((useconds_t)(long)a * 1000); int ww, wh; col_x11_get_size(&ww, &wh); col_x11_host_open(&ww, &wh); cd_log("window %d", g_gen); return 0;
}
void col_vk_host_lose(int ms) { pthread_t t; if (g_rd && !pthread_create(&t, 0, lose_thr, (void *)(long)ms)) pthread_detach(t); }
typedef struct { VkStructureType sType; const void *pNext; VkFlags flags; void *dpy; unsigned long window; } XlibCI;
static VkResult mk_surface(PFN_vkGetInstanceProcAddr gipa, VkInstance i, VkSurfaceKHR *s) {
    VkResult (*f)(VkInstance, const XlibCI *, const void *, VkSurfaceKHR *) = (VkResult (*)(VkInstance, const XlibCI *, const void *, VkSurfaceKHR *))gipa(i, "vkCreateXlibSurfaceKHR");
    XlibCI ci = {VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR, 0, 0, g_rd, g_rw};
    return f && g_rd ? f(i, &ci, 0, s) : VK_ERROR_EXTENSION_NOT_PRESENT;
}
#endif

static PFN_vkGetInstanceProcAddr g_gipa; static VkInstance g_inst; static VkPhysicalDevice g_pd;
static PFN_vkEnumerateInstanceExtensionProperties r_enum; static PFN_vkCreateInstance r_ci; static PFN_vkCreateSwapchainKHR r_sc;
static PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR r_caps; static PFN_vkCreateDevice r_cd;

static VkResult h_enum(const char *layer, uint32_t *n, VkExtensionProperties *p) {
    VkResult r = r_enum(layer, n, p);
    if (p) for (uint32_t i = 0; i < *n; i++) if (!strcmp(p[i].extensionName, NATIVE_EXT)) strcpy(p[i].extensionName, "VK_KHR_xlib_surface");
    return r;
}
static VkResult h_ci(const VkInstanceCreateInfo *c, const void *a, VkInstance *out) {
    VkInstanceCreateInfo k = *c; const char **e = calloc(k.enabledExtensionCount + 1, sizeof *e);
    for (uint32_t i = 0; i < k.enabledExtensionCount; i++) { e[i] = strcmp(k.ppEnabledExtensionNames[i], "VK_KHR_xlib_surface") ? k.ppEnabledExtensionNames[i] : NATIVE_EXT; cd_log("vk instance ext %s", e[i]); }
    k.ppEnabledExtensionNames = e; (void)a;
    VkResult r = r_ci(&k, 0, out); if (!r) g_inst = *out;
    cd_log("vkCreateInstance -> %d", r); free(e); return r;
}
/* The engine keeps one surface for ever; Android takes the window away whenever the user leaves the app. The engine's handle stands for
 * g_cur, which is replaced on a new window. Rendering waits while there is none, then sees OUT_OF_DATE and rebuilds its swapchain. */
static VkSurfaceKHR g_eng, g_cur; static int g_cur_gen, g_sc_gen;
int col_host_paused(void) { return !win_ok(); }
static void win_wait(void) { if (win_ok()) return; cd_log("rendering paused: no window"); while (!win_ok()) usleep(20000); cd_log("rendering resumed"); }
static VkResult h_xlib(VkInstance i, const void *ci, const void *a, VkSurfaceKHR *s) {
    (void)ci; (void)a; win_wait(); int g = g_gen; VkResult r = mk_surface(g_gipa, i, s); cd_log("vk surface -> %d", r);
    if (!r) { g_eng = g_cur = *s; g_cur_gen = g; }
    return r;
}
static VkSurfaceKHR surf(VkSurfaceKHR s) {
    if (s != g_eng || !s) return s;
    win_wait(); int g = g_gen;
    if (g != g_cur_gen) {                    /* the old one is not destroyed: its swapchain still exists */
        VkSurfaceKHR n = 0; VkResult r = mk_surface(g_gipa, g_inst, &n); cd_log("vk surface for window %d -> %d", g, r);
        if (!r) { g_cur = n; g_cur_gen = g; }
    }
    return g_cur;
}
static PFN_vkGetPhysicalDeviceSurfaceSupportKHR r_ssup; static PFN_vkGetPhysicalDeviceSurfaceFormatsKHR r_sfmt;
static PFN_vkGetPhysicalDeviceSurfacePresentModesKHR r_smod; static PFN_vkDestroySurfaceKHR r_sdes;
static VkResult h_ssup(VkPhysicalDevice d, uint32_t q, VkSurfaceKHR s, VkBool32 *b) { return r_ssup(d, q, surf(s), b); }
static VkResult h_sfmt(VkPhysicalDevice d, VkSurfaceKHR s, uint32_t *n, VkSurfaceFormatKHR *f) { return r_sfmt(d, surf(s), n, f); }
static VkResult h_smod(VkPhysicalDevice d, VkSurfaceKHR s, uint32_t *n, VkPresentModeKHR *m) { return r_smod(d, surf(s), n, m); }
static void h_sdes(VkInstance i, VkSurfaceKHR s, const void *a) { (void)a; if (s && s == g_eng) { s = g_cur; g_eng = g_cur = 0; } r_sdes(i, s, 0); }
static VkBool32 h_xpres(VkPhysicalDevice d, uint32_t q, void *dpy, unsigned long v) { (void)d; (void)q; (void)dpy; (void)v; return VK_TRUE; }
static VkResult h_cd(VkPhysicalDevice pd, const VkDeviceCreateInfo *c, const void *a, VkDevice *out) { 
    (void)a; g_pd = pd; for (uint32_t i = 0; i < c->enabledExtensionCount; i++) cd_log("vk device ext %s", c->ppEnabledExtensionNames[i]);
    VkResult r = r_cd(pd, c, 0, out); cd_log("vkCreateDevice -> %d", r); return r;
}
/* once: which GPU and driver, and the limits that decide whether desktop (BC) textures and shaders can be used directly */
static PFN_vkEnumeratePhysicalDevices r_epd;
static VkResult h_epd(VkInstance in, uint32_t *n, VkPhysicalDevice *p) {
    VkResult r = r_epd(in, n, p); static int once;
    if (!p) { cd_log("vkEnumeratePhysicalDevices -> %d, %u devices", r, *n); return r; }
    PFN_vkGetPhysicalDeviceProperties gp = (PFN_vkGetPhysicalDeviceProperties)g_gipa(in, "vkGetPhysicalDeviceProperties");
    PFN_vkGetPhysicalDeviceFeatures gf = (PFN_vkGetPhysicalDeviceFeatures)g_gipa(in, "vkGetPhysicalDeviceFeatures");
    if (r >= 0 && gp && gf && !once++) for (uint32_t i = 0; i < *n; i++) {
        VkPhysicalDeviceProperties q; VkPhysicalDeviceFeatures f; gp(p[i], &q); gf(p[i], &f);
        cd_log("vk gpu %u: %s api %u.%u.%u driver %#x type %d; BC %u ASTC %u geometry %u tessellation %u clipDistance %u", i, q.deviceName, VK_API_VERSION_MAJOR(q.apiVersion),
            VK_API_VERSION_MINOR(q.apiVersion), VK_API_VERSION_PATCH(q.apiVersion), q.driverVersion, q.deviceType, f.textureCompressionBC, f.textureCompressionASTC_LDR,
            f.geometryShader, f.tessellationShader, f.shaderClipDistance);
    }
    return r;
}
static VkResult h_caps(VkPhysicalDevice pd, VkSurfaceKHR s, VkSurfaceCapabilitiesKHR *c) {
    VkResult r = r_caps(pd, surf(s), c);
    if (!r) {
        if (c->currentTransform & (VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR | VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR)) {
            int w, h; col_x11_get_size(&w, &h);          /* extent in the panel's orientation: report the window's */
            if ((c->currentExtent.width < c->currentExtent.height) != (w < h)) { uint32_t t = c->currentExtent.width; c->currentExtent.width = c->currentExtent.height; c->currentExtent.height = t; }
        }
        c->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR; c->supportedCompositeAlpha |= VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    }
    return r;
}
static VkResult h_sc(VkDevice d, const VkSwapchainCreateInfoKHR *c, const void *a, VkSwapchainKHR *out) {
    VkSwapchainCreateInfoKHR k = *c; VkSurfaceCapabilitiesKHR cap; (void)a;
    k.surface = surf(k.surface); int g = g_cur_gen; if (g != g_sc_gen) k.oldSwapchain = 0;      /* belongs to the previous surface */
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR f = r_caps ? r_caps : (PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)g_gipa(g_inst, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    if (g_pd && f && !f(g_pd, k.surface, &cap)) {
        if (!(cap.supportedCompositeAlpha & k.compositeAlpha)) k.compositeAlpha = (VkCompositeAlphaFlagBitsKHR)(cap.supportedCompositeAlpha & -cap.supportedCompositeAlpha);
        if (cap.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) k.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
        if (k.minImageCount < cap.minImageCount) k.minImageCount = cap.minImageCount;
    }
#ifdef __ANDROID__      /* the engine asks for MAILBOX: frames nobody sees, taken from the loading threads and the battery */
    k.presentMode = VK_PRESENT_MODE_FIFO_KHR;
#endif
    VkResult r = r_sc(d, &k, 0, out); if (!r) g_sc_gen = g;
    cd_log("vkCreateSwapchainKHR %ux%u fmt %d images %u mode %d alpha %#x -> %d", k.imageExtent.width, k.imageExtent.height, k.imageFormat, k.minImageCount, k.presentMode, k.compositeAlpha, r);
    return r;
}
/* frame statistics in the log, every 10 s: a stream of repeated shader modules or pipelines would mean a broken cache key in the engine */
#include <time.h>
static PFN_vkCreateShaderModule r_sm; static PFN_vkCreateGraphicsPipelines r_gp; static PFN_vkQueuePresentKHR r_qp;
static struct { unsigned sm, dup, gp, fr; double gp_s; } g_st; static uint64_t g_seen[1 << 16];
static double g_tacq, g_tpres, g_tfence, g_worst; static unsigned g_slow;      /* seconds blocked on the GPU/display; slowest frame; frames over 50 ms */
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
static VkResult h_sm(VkDevice d, const VkShaderModuleCreateInfo *c, const void *a, VkShaderModule *out) {
    uint64_t h = 1469598103934665603ull ^ c->codeSize; (void)a;
    for (size_t i = 0; i < c->codeSize / 4; i++) h = (h ^ c->pCode[i]) * 1099511628211ull;
    uint64_t *e = &g_seen[(h >> 20) & 0xffff];
    __atomic_add_fetch(&g_st.sm, 1, __ATOMIC_RELAXED); if (__atomic_exchange_n(e, h, __ATOMIC_RELAXED) == h) __atomic_add_fetch(&g_st.dup, 1, __ATOMIC_RELAXED);
    return r_sm(d, c, 0, out);
}
static VkResult h_gp(VkDevice d, VkPipelineCache pc, uint32_t n, const VkGraphicsPipelineCreateInfo *c, const void *a, VkPipeline *out) {
    (void)a; double t = now_s(); VkResult r = r_gp(d, pc, n, c, 0, out); __atomic_add_fetch(&g_st.gp, n, __ATOMIC_RELAXED); g_st.gp_s += now_s() - t;
    if (r) { static int k; if (k++ < 20) cd_log("vkCreateGraphicsPipelines -> %d", r); }
    return r;
}
/* The engine draws on without a command buffer when acquire fails (null handle in vkCmdSetViewport), so acquire never does: a frame that has
 * no window goes to image 0 of the dead swapchain, and present reports OUT_OF_DATE, which the engine handles by rebuilding. */
static PFN_vkAcquireNextImageKHR r_acq; static VkQueue g_q; static int g_faked;
static VkResult empty_submit(uint32_t nw, const VkSemaphore *w, VkSemaphore sig, VkFence f) {
    static PFN_vkQueueSubmit qs; if (!qs) qs = (PFN_vkQueueSubmit)g_gipa(g_inst, "vkQueueSubmit");
    VkPipelineStageFlags st[8]; for (int i = 0; i < 8; i++) st[i] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, 0, nw > 8 ? 8 : nw, w, st, 0, 0, sig ? 1u : 0u, &sig};
    return qs(g_q, 1, &si, f);
}
static PFN_vkWaitForFences r_wf;
static VkResult h_wf(VkDevice d, uint32_t n, const VkFence *f, VkBool32 all, uint64_t t) { double a = now_s(); VkResult r = r_wf(d, n, f, all, t); g_tfence += now_s() - a; return r; }
/* measuring aid (COL_NODRAW=1 installs it, input "nodraw 1 0" switches it): a software renderer does not hide the CPU cost */
static volatile int g_nodraw; void col_vk_nodraw(int on) { g_nodraw = on; }
static PFN_vkQueueSubmit r_qs;                                  /* submits keep their semaphores and fences but lose their commands */
static VkResult h_qs(VkQueue q, uint32_t n, const VkSubmitInfo *si, VkFence f) {
    if (!g_nodraw || n > 16) return r_qs(q, n, si, f);
    VkSubmitInfo k[16]; for (uint32_t i = 0; i < n; i++) { k[i] = si[i]; k[i].commandBufferCount = 0; }
    return r_qs(q, n, k, f);
}
/* CPU use per thread, every 10 s, from a thread of its own: shows on a phone whether a frame waits for the CPU or for the GPU */
#include <dirent.h>
#include <pthread.h>
static void *cpu_thr(void *z) {
    static struct { int tid; long t; } o[512]; (void)z; double t0 = now_s(); long hz = sysconf(_SC_CLK_TCK);
    for (;;) {
        sleep(10); struct { char n[24]; long d; } top[7]; memset(top, 0, sizeof top); long all = 0;
        DIR *d = opendir("/proc/self/task"); if (!d) return 0;
        for (struct dirent *e; (e = readdir(d));) {
            int tid = atoi(e->d_name); if (!tid) continue;
            char p[64], b[512]; snprintf(p, sizeof p, "/proc/self/task/%d/stat", tid); FILE *f = fopen(p, "r"); if (!f) continue;
            size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0; char *l = strchr(b, '('), *r = strrchr(b, ')'); long u = 0, s = 0; if (!l || !r) continue;
            sscanf(r + 1, " %*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %ld %ld", &u, &s); u += s;
            int k = tid % 512, j = 0; while (o[k].tid && o[k].tid != tid && j++ < 512) k = (k + 1) % 512;
            long dt = u - (o[k].tid == tid ? o[k].t : 0); o[k].tid = tid; o[k].t = u; all += dt;
            for (int i = 0; i < 7; i++) if (dt > top[i].d) { memmove(top + i + 1, top + i, sizeof *top * (size_t)(6 - i)); *r = 0; snprintf(top[i].n, sizeof top[i].n, "%s", l + 1); top[i].d = dt; break; }
        }
        closedir(d); double t = now_s(), c = 100.0 / hz / (t - t0); t0 = t; char m[300]; int n = snprintf(m, sizeof m, "cpu: %.0f%% in all;", all * c);
        for (int i = 0; i < 7 && top[i].d; i++) n += snprintf(m + n, sizeof m - (size_t)n, " %s %.0f%%", top[i].n, top[i].d * c);
        cd_log("%s", m);
    }
}
static VkResult h_acq(VkDevice d, VkSwapchainKHR s, uint64_t t, VkSemaphore sem, VkFence f, uint32_t *i) {
    static VkResult last; VkResult r = VK_ERROR_SURFACE_LOST_KHR; win_wait();
    if (g_nodraw && g_q) { *i = 0; g_faked = 1; return empty_submit(0, 0, sem, f); }
    double ta = now_s(); if (g_sc_gen == g_gen) r = r_acq(d, s, t, sem, f, i);
    g_tacq += now_s() - ta;
    if (r != last) { last = r; cd_log("vkAcquireNextImageKHR -> %d", r); }
    if (r == VK_ERROR_SURFACE_LOST_KHR || r == VK_ERROR_OUT_OF_DATE_KHR) {
        if (!g_q) return r;
        *i = 0; g_faked = 1; r = empty_submit(0, 0, sem, f); cd_log("frame without a window (%d)", r);
    }
#ifdef __ANDROID__
    if (r == VK_SUBOPTIMAL_KHR) r = VK_SUCCESS;
#endif
    return r;
}
void col_perf_thread(int role); void col_perf_frame(double busy);
static unsigned g_frames; unsigned col_vk_frames(void) { return g_frames; }
static VkResult h_qp(VkQueue q, const VkPresentInfoKHR *pi) {
    g_frames++;
    static double t0, tl; double t = now_s(); g_st.fr++; if (!t0) { t0 = tl = t; pthread_t th; if (!pthread_create(&th, 0, cpu_thr, 0)) pthread_detach(th); }
    if (t - tl > g_worst) g_worst = t - tl;
    static double w0; double w = g_tfence + g_tacq + g_tpres; col_perf_thread(1); col_perf_frame(t - tl - (w - w0)); w0 = w;
    if (t - tl > 0.05) g_slow++;
    tl = t;
    if (t - t0 >= 10) {
        cd_log("vk: %.1f fps, %u shader modules (%u repeated), %u pipelines in %.1f s", g_st.fr / (t - t0), g_st.sm, g_st.dup, g_st.gp, g_st.gp_s);
        cd_log("frame: %.1f ms mean, %.0f ms worst, %u over 50 ms; per frame waiting: fence %.1f acquire %.1f present %.1f ms", (t - t0) * 1e3 / g_st.fr, g_worst * 1e3, g_slow,
            g_tfence * 1e3 / g_st.fr, g_tacq * 1e3 / g_st.fr, g_tpres * 1e3 / g_st.fr);
        g_worst = g_tfence = g_tacq = g_tpres = w0 = 0; g_slow = 0;
        char b[200]; void cd_gil_stats(char *, size_t); cd_gil_stats(b, sizeof b); cd_log("%s", b);
        memset(&g_st, 0, sizeof g_st); t0 = t;
    }
    g_q = q; static VkResult last; static int first; VkResult r;
    if (g_faked || !win_ok() || g_sc_gen != g_gen) { g_faked = 0; empty_submit(pi->waitSemaphoreCount, pi->pWaitSemaphores, 0, 0); r = g_nodraw ? VK_SUCCESS : VK_ERROR_SURFACE_LOST_KHR; }
    else { double a = now_s(); r = r_qp(q, pi); g_tpres += now_s() - a; }
    if (r != last || !first) { first = 1; last = r; cd_log("vkQueuePresentKHR -> %d", r); }
    if (r == VK_ERROR_SURFACE_LOST_KHR) { r = VK_ERROR_OUT_OF_DATE_KHR; if (pi->pResults) for (uint32_t i = 0; i < pi->swapchainCount; i++) pi->pResults[i] = r; }
#ifdef __ANDROID__      /* rotated panel + identity preTransform: SUBOPTIMAL on every frame, which would rebuild the swapchain endlessly */
    if (r == VK_SUBOPTIMAL_KHR) r = VK_SUCCESS;
    if (pi->pResults) for (uint32_t i = 0; i < pi->swapchainCount; i++) if (pi->pResults[i] == VK_SUBOPTIMAL_KHR) pi->pResults[i] = VK_SUCCESS;
#endif
    return r;
}
void *col_vk_host_wrap(const char *n, void *p, void *inst) {
    (void)inst;
    if (!strcmp(n, "vkGetInstanceProcAddr")) g_gipa = (PFN_vkGetInstanceProcAddr)p;
    if (!strcmp(n, "vkCreateXlibSurfaceKHR")) return (void *)h_xlib;
    if (!strcmp(n, "vkGetPhysicalDeviceXlibPresentationSupportKHR")) return (void *)h_xpres;
    if (!p) return 0;
#define H(name, r, h) if (!strcmp(n, #name)) { if (p != (void *)h) r = (PFN_##name)p; return (void *)h; }
    H(vkEnumerateInstanceExtensionProperties, r_enum, h_enum) H(vkCreateInstance, r_ci, h_ci) H(vkCreateSwapchainKHR, r_sc, h_sc)
    H(vkGetPhysicalDeviceSurfaceCapabilitiesKHR, r_caps, h_caps) H(vkCreateDevice, r_cd, h_cd) H(vkEnumeratePhysicalDevices, r_epd, h_epd)
    H(vkGetPhysicalDeviceSurfaceSupportKHR, r_ssup, h_ssup) H(vkGetPhysicalDeviceSurfaceFormatsKHR, r_sfmt, h_sfmt)
    H(vkGetPhysicalDeviceSurfacePresentModesKHR, r_smod, h_smod) H(vkDestroySurfaceKHR, r_sdes, h_sdes)
    H(vkCreateShaderModule, r_sm, h_sm) H(vkCreateGraphicsPipelines, r_gp, h_gp) H(vkQueuePresentKHR, r_qp, h_qp) H(vkAcquireNextImageKHR, r_acq, h_acq)
    H(vkWaitForFences, r_wf, h_wf)
    static int nd = -1; if (nd < 0) nd = cd_env_on("COL_NODRAW");
    if (nd) { H(vkQueueSubmit, r_qs, h_qs) }
    return p;
}
