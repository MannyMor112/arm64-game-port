/* col_perf.c - keep the two busy threads (engine main, render) fast on a phone. They take turns, so each looks half idle to the scheduler, which then lowers
 * the clock or parks them on small cores. Two remedies, both harmless where they do not apply: the threads are kept off the smallest cores, and Android
 * (API 33+) is told per frame how long the work took compared with the target (performance hint session). COL_NOPERF=1 leaves everything alone. */
#define _GNU_SOURCE
#include "cd_rt.h"
#include <dlfcn.h>
#include <sched.h>
#include <stdio.h>
#include <stdint.h>
#include <sys/syscall.h>
#include <unistd.h>
static int g_tid[2];
static int off(void) { static int o = -1; if (o < 0) o = cd_env_on("COL_NOPERF"); return o; }
static void big_cores(const char *who) {
    long cap[64], hi = 0, lo = 1 << 30; int n = 0; cpu_set_t s; CPU_ZERO(&s);
    for (; n < 64; n++) { char p[80]; snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpu_capacity", n); FILE *f = fopen(p, "r"); if (!f) break; int k = fscanf(f, "%ld", &cap[n]); fclose(f); if (k != 1) break; if (cap[n] > hi) hi = cap[n]; if (cap[n] < lo) lo = cap[n]; }
    if (n < 2 || lo * 10 > hi * 6) { cd_log("perf: %s thread: %d cores, no small ones found", who, n); return; }
    int m = 0; for (int i = 0; i < n; i++) if (cap[i] * 2 >= hi) { CPU_SET(i, &s); m++; }
    int r = sched_setaffinity(0, sizeof s, &s); cd_log("perf: %s thread on the %d larger of %d cores%s", who, m, n, r ? " refused" : "");
}
void col_perf_thread(int role) {                                /* 0 main, 1 render; called by the thread itself, every frame */
    if (g_tid[role] || off()) return;
    g_tid[role] = (int)syscall(SYS_gettid); big_cores(role ? "render" : "main");
}
void col_perf_frame(double busy) {                              /* render thread: seconds of work in the frame that ends now */
#ifdef __ANDROID__
    static int state; static void *ses; static int (*report)(void *, int64_t);
    if (state < 0 || !g_tid[0] || !g_tid[1] || busy <= 0) return;
    if (!state) {
        state = -1; void *l = dlopen("libandroid.so", RTLD_NOW); if (!l) return;
        void *(*mgr)(void) = (void *(*)(void))dlsym(l, "APerformanceHint_getManager"); void *(*mk)(void *, const int32_t *, size_t, int64_t) = (void *(*)(void *, const int32_t *, size_t, int64_t))dlsym(l, "APerformanceHint_createSession");
        report = (int (*)(void *, int64_t))dlsym(l, "APerformanceHint_reportActualWorkDuration"); void *m = mgr && mk && report ? mgr() : 0;
        int32_t t[2] = {g_tid[0], g_tid[1]}; ses = m ? mk(m, t, 2, 16600000) : 0;
        cd_log("perf: performance hints %s", ses ? "on" : m ? "refused" : "not available"); if (ses) state = 1; else return;
    }
    report(ses, (int64_t)(busy * 1e9));
#else
    (void)busy;
#endif
}
