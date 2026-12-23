/* gil.c - lifted-code lock (barging, with a guaranteed turn after a grace time), per-thread estack and TLS window swap. */
/* the part of the TLS arena that is swapped at every lock change: the images' static TLS block below TP (16 bytes in all) and nothing above it
 * (self pointer and canary are the same constants for every thread). It used to be 2 KB, copied twice per native call. */
#define DF_TLS_WIN_SZ   64
#define DF_TLS_WIN_LO   (DF_TPOFF_ARENA - DF_TLS_WIN_SZ)
#include "cd_rt.h"
#include <errno.h>
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

struct cd_tstate {
    int held, inited;
    volatile sig_atomic_t nosusp, pend;
    uint64_t rsp, rbx, rbp, r12, r13, r14, r15;
    uint64_t estack_lo, estack_hi;
    void *map; size_t map_sz;
    unsigned char tls[DF_TLS_WIN_SZ];
};
static __thread struct cd_tstate ts;
/* registry: GC root scanning (mono_bridge.c) walks every live emulated stack while the world is stopped */
#define MAX_TS 1024
static struct cd_tstate *volatile g_reg[MAX_TS];
static pthread_key_t g_exit_key; static pthread_once_t g_exit_once = PTHREAD_ONCE_INIT;
static void ts_exit(void *v) {
    uintptr_t n = (uintptr_t)v;
    if (n < 4) { pthread_setspecific(g_exit_key, (void *)(n + 1)); return; }   /* let lifted TLS destructors run first */
    for (int i = 0; i < MAX_TS; i++) if (g_reg[i] == &ts) __atomic_store_n(&g_reg[i], 0, __ATOMIC_SEQ_CST);
    if (ts.map) munmap(ts.map, ts.map_sz);
    memset(&ts, 0, sizeof ts);
}
static void mk_exit_key(void) { pthread_key_create(&g_exit_key, ts_exit); }
static void ts_register(int own) {
    for (int i = 0; ; i++) {
        if (i == MAX_TS) cd_fatal("more than %d threads run lifted code", MAX_TS);
        struct cd_tstate *z = 0;
        if (__atomic_compare_exchange_n(&g_reg[i], &z, &ts, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) break;
    }
    if (own) { pthread_once(&g_exit_once, mk_exit_key); pthread_setspecific(g_exit_key, (void *)1); }
}
void cd_gil_foreach_estack(void (*fn)(void *lo, void *hi)) {
    for (int i = 0; i < MAX_TS; i++) {
        struct cd_tstate *t = g_reg[i];
        if (!t || !t->estack_hi) continue;
        uint64_t lo = (t->held ? rsp : t->rsp) - 256;          /* red zone + a push in flight */
        if (lo < t->estack_lo || lo > t->estack_hi) lo = t->rsp - 256;   /* held flag flips before/after the bank swap */
        if (lo < t->estack_lo || lo > t->estack_hi) lo = t->estack_lo;
        fn((void *)(uintptr_t)(lo & ~7ull), (void *)(uintptr_t)t->estack_hi);
        fn(&t->rbx, &t->r15 + 1);
    }
}
void cd_gil_get_cs(uint64_t cs[7]) { cs[0] = ts.rsp; cs[1] = ts.rbx; cs[2] = ts.rbp; cs[3] = ts.r12; cs[4] = ts.r13; cs[5] = ts.r14; cs[6] = ts.r15; }
void cd_gil_set_cs(const uint64_t cs[7]) { ts.rsp = cs[0]; ts.rbx = cs[1]; ts.rbp = cs[2]; ts.r12 = cs[3]; ts.r13 = cs[4]; ts.r14 = cs[5]; ts.r15 = cs[6]; }
static volatile int g_threads = 1;

#define CD_THREAD_ESTACK_SIZE (1u << 20)

static void alloc_thread_estack(struct cd_tstate *t) {
    long pg = sysconf(_SC_PAGESIZE); if (pg <= 0) pg = 4096;
    size_t sz = CD_THREAD_ESTACK_SIZE + (size_t)pg;
    void *p = mmap(0, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) cd_fatal("thread estack mmap failed");
    mprotect(p, (size_t)pg, PROT_NONE);
    t->map = p; t->map_sz = sz;
    t->estack_lo = (uint64_t)(uintptr_t)p + (uint64_t)pg;
    t->estack_hi = t->estack_lo + CD_THREAD_ESTACK_SIZE;
    t->rsp = (t->estack_hi - 4096) & ~15ull;
    t->rbx = t->rbp = t->r12 = t->r13 = t->r14 = t->r15 = 0;
    memset(t->tls, 0, sizeof t->tls);
}

/* Lock. A strict FIFO makes every short native call of one thread (a loader thread calls Mono millions of times) a hand-over to a
 * sleeping thread and back: on the phone that wake-up costs far more than the call. So the lock can be retaken at once ("barging");
 * a waiter that got nothing for g_grace ns queues with a ticket, and while tickets are out only their owners may take the lock.
 * Env: COL_LOCK_GRACE_US (0 = strict FIFO), COL_LOCK_WAKE_US (test: extra delay after each sleep, imitates slow core wake-ups). */
static uint32_t g_lk, g_waiters, g_seq, g_sleepers, g_woken, g_tnext, g_tserv;
#define NSLOT 256
static struct { uint32_t v; char pad[60]; } g_slot[NSLOT] __attribute__((aligned(64)));
static int64_t g_grace = 500000; static int g_spin = 40, g_wake_us;
static struct { uint64_t n, cont, slept, starved; int64_t wait_ns; } g_ls;   /* guarded by the lock */
static int64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec; }
static void lock_conf(void) {
    const char *e = getenv("COL_LOCK_GRACE_US"); if (e) g_grace = atoll(e) * 1000;
    if ((e = getenv("COL_LOCK_WAKE_US"))) g_wake_us = atoi(e);
    if (sysconf(_SC_NPROCESSORS_ONLN) >= 6) g_spin = 400;
}
static inline void relax(void) {
#if defined(__aarch64__)
    __asm__ volatile("isb");                /* some 10-40 ns; `yield` is a no-op on these cores */
#endif
}
static inline int tickets_out(void) { return __atomic_load_n(&g_tnext, __ATOMIC_SEQ_CST) != __atomic_load_n(&g_tserv, __ATOMIC_SEQ_CST); }
static inline int take(void) { uint32_t z = 0; return !__atomic_load_n(&g_lk, __ATOMIC_RELAXED) && __atomic_compare_exchange_n(&g_lk, &z, 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED); }
static void nap(uint32_t *w, uint32_t v, long ns) {
    struct timespec t = {0, ns}; syscall(SYS_futex, w, FUTEX_WAIT_PRIVATE, v, &t, 0, 0);
    if (g_wake_us) { struct timespec d = {0, g_wake_us * 1000L}; nanosleep(&d, 0); }
}
static __attribute__((noinline)) void lock_slow(void) {
    int e = errno, naps = 0, starved = 0; int64_t t0 = now_ns();
    __atomic_add_fetch(&g_waiters, 1, __ATOMIC_SEQ_CST);
    while (g_grace) {
        for (int i = 0; i < g_spin; i++) { if (!tickets_out() && take()) goto got; relax(); }
        if (now_ns() - t0 > g_grace) break;
        uint32_t q = __atomic_load_n(&g_seq, __ATOMIC_SEQ_CST);
        __atomic_add_fetch(&g_sleepers, 1, __ATOMIC_SEQ_CST);
        if (!tickets_out() && take()) { __atomic_sub_fetch(&g_sleepers, 1, __ATOMIC_SEQ_CST); goto got; }
        nap(&g_seq, q, 500000); naps++;
        __atomic_sub_fetch(&g_sleepers, 1, __ATOMIC_SEQ_CST);
        __atomic_store_n(&g_woken, 0, __ATOMIC_SEQ_CST);
    }
    starved = 1;
    uint32_t t = __atomic_fetch_add(&g_tnext, 1, __ATOMIC_SEQ_CST);
    for (;;) {
        uint32_t *w = &g_slot[t % NSLOT].v, v = __atomic_load_n(w, __ATOMIC_SEQ_CST);
        for (int i = 0; i < g_spin; i++) {
            if (__atomic_load_n(&g_tserv, __ATOMIC_SEQ_CST) == t && take()) { __atomic_add_fetch(&g_tserv, 1, __ATOMIC_SEQ_CST); goto got; }
            relax();
        }
        nap(w, v, 2000000); naps++;         /* the time limit only bounds a missed wake-up */
    }
got:
    __atomic_sub_fetch(&g_waiters, 1, __ATOMIC_SEQ_CST);
    g_ls.cont++; g_ls.slept += (unsigned)naps; g_ls.starved += (unsigned)starved; g_ls.wait_ns += now_ns() - t0; errno = e;
}
static inline void lock_fair(void) {
    if (tickets_out() || !take()) lock_slow();
    g_ls.n++;
}
void cd_gil_stats(char *b, size_t n) {
    static uint64_t p[5]; uint64_t c[5] = {g_ls.n, g_ls.cont, g_ls.slept, g_ls.starved, (uint64_t)g_ls.wait_ns};
    snprintf(b, n, "lock: %llu taken, %llu waited, %llu sleeps, %llu queued, %.2f s waiting in all", (unsigned long long)(c[0] - p[0]), (unsigned long long)(c[1] - p[1]),
             (unsigned long long)(c[2] - p[2]), (unsigned long long)(c[3] - p[3]), (double)(c[4] - p[4]) * 1e-9);
    memcpy(p, c, sizeof p);
}

/* Stop-the-world (Boehm suspends threads with a signal): a thread that holds the lock or a FIFO ticket must not be suspended, or
 * every x86 GC callback and every engine worker that runs while the world is stopped deadlocks behind it. The suspend signal is
 * remembered and raised again when the thread has released the lock; the collector waits for that acknowledgement. */
static struct sigaction g_susp_old; static int g_susp_sig;
static void susp_handler(int sig, siginfo_t *si, void *uc) {
    if (ts.nosusp) { ts.pend = 1; return; }
    g_susp_old.sa_sigaction(sig, si, uc);
}
void cd_gil_defer_suspend(int sig) {
    if (sigaction(sig, 0, &g_susp_old) || !(g_susp_old.sa_flags & SA_SIGINFO)) cd_fatal("GC suspend signal %d has no handler", sig);
    struct sigaction sa = g_susp_old; sa.sa_sigaction = susp_handler; g_susp_sig = sig;
    if (sigaction(sig, &sa, 0)) cd_fatal("cannot hook the GC suspend signal");
}
static inline void susp_allow(void) {
    ts.nosusp = 0; __atomic_signal_fence(__ATOMIC_SEQ_CST);
    if (ts.pend) { ts.pend = 0; int e = errno; pthread_kill(pthread_self(), g_susp_sig); errno = e; }
}

static inline void unlock_fair(void) {
    __atomic_store_n(&g_lk, 0, __ATOMIC_SEQ_CST);
    if (!__atomic_load_n(&g_waiters, __ATOMIC_SEQ_CST)) return;
    int e = errno;
    if (tickets_out()) {
        uint32_t *w = &g_slot[__atomic_load_n(&g_tserv, __ATOMIC_SEQ_CST) % NSLOT].v;
        __atomic_add_fetch(w, 1, __ATOMIC_SEQ_CST); syscall(SYS_futex, w, FUTEX_WAKE_PRIVATE, INT_MAX, 0, 0, 0);
    } else if (__atomic_load_n(&g_sleepers, __ATOMIC_SEQ_CST) && !__atomic_exchange_n(&g_woken, 1, __ATOMIC_SEQ_CST)) {   /* one on its way is enough */
        __atomic_add_fetch(&g_seq, 1, __ATOMIC_SEQ_CST); syscall(SYS_futex, &g_seq, FUTEX_WAKE_PRIVATE, 1, 0, 0, 0);
    }
    errno = e;
}

extern const long df_static_tls_size;
void cd_gil_init_boot_thread(void) {
    if (ts.inited) return;
    if (df_static_tls_size > DF_TLS_WIN_SZ) cd_fatal("static TLS (%ld bytes) larger than the swapped window", df_static_tls_size);
    lock_conf(); ts.nosusp = 1;
    lock_fair();
    ts.inited = 1; ts.held = 1;
    ts.estack_lo = cd_estack_lo; ts.estack_hi = cd_estack_hi;
    ts_register(0);
}

int cd_gil_held(void) { return ts.held; }
void cd_gil_thread_estack(uint64_t *lo, uint64_t *hi) { *lo = ts.estack_lo; *hi = ts.estack_hi; }

void cd_gil_enter(void) {
    if (!ts.inited) {
        ts.inited = 1;
        alloc_thread_estack(&ts);
        ts_register(1);
        int n = __atomic_add_fetch(&g_threads, 1, __ATOMIC_SEQ_CST);
        static int trace = -1; if (trace < 0) trace = cd_env_on("RECOMP_GIL_TRACE");
        if (trace) cd_log("gil: thread #%d enters lifted code (own estack %p, %u KiB)", n,
                          (void *)(uintptr_t)ts.estack_lo, CD_THREAD_ESTACK_SIZE >> 10);
    }
    ts.nosusp = 1; __atomic_signal_fence(__ATOMIC_SEQ_CST);
    lock_fair();
    ts.held = 1;
    rsp = ts.rsp; rbx = ts.rbx; rbp = ts.rbp;
    r12 = ts.r12; r13 = ts.r13; r14 = ts.r14; r15 = ts.r15;
    memcpy(&__tls_arena[DF_TLS_WIN_LO], ts.tls, DF_TLS_WIN_SZ);
}

void cd_gil_leave(void) {
    memcpy(ts.tls, &__tls_arena[DF_TLS_WIN_LO], DF_TLS_WIN_SZ);
    ts.rsp = rsp; ts.rbx = rbx; ts.rbp = rbp;
    ts.r12 = r12; ts.r13 = r13; ts.r14 = r14; ts.r15 = r15;
    ts.held = 0;
    unlock_fair();
    susp_allow();
}

/* A thread that polls through keep-lock imports (clock_gettime, malloc, ...) or spins on `pause` would starve every other
 * lifted thread for as long as it does so, and for ever if it waits for one of them. Give waiters their turn. */
int cd_gil_contended(void) { return __atomic_load_n(&g_waiters, __ATOMIC_RELAXED) != 0; }
/* a polling thread must not win the lock straight back: leave it free until someone took it (or for a few microseconds) */
static void give_turn(void) {
    cd_gil_leave();
    for (int i = 0; i < 100 && !__atomic_load_n(&g_lk, __ATOMIC_RELAXED) && cd_gil_contended(); i++) relax();
    if (!__atomic_load_n(&g_lk, __ATOMIC_RELAXED)) sched_yield();
    cd_gil_enter();
}
void cd_gil_yield_native(void) {           /* native_thunk.S, after a keep-lock call: caller-saved x86 registers are dead here */
    static uint32_t n;                     /* guarded by the lock */
    if (!cd_gil_contended() || ++n % 16) return;
    give_turn();
}
void cdi_pause(void) {                     /* mid-function: every register and flag is live */
    if (!cd_gil_contended()) { sched_yield(); return; }
    uint64_t g[9] = {rax, rcx, rdx, rsi, rdi, r8, r9, r10, r11}; unsigned char f[8] = {cf, af, pf, az, zf, sf, of, df};
    unsigned char x[16][16]; uint8_t *const xr[16] = {xmm0, xmm1, xmm2, xmm3, xmm4, xmm5, xmm6, xmm7, xmm8, xmm9, xmm10, xmm11, xmm12, xmm13, xmm14, xmm15};
    for (int i = 0; i < 16; i++) memcpy(x[i], xr[i], 16);
    give_turn();
    rax = g[0]; rcx = g[1]; rdx = g[2]; rsi = g[3]; rdi = g[4]; r8 = g[5]; r9 = g[6]; r10 = g[7]; r11 = g[8];
    cf = f[0]; af = f[1]; pf = f[2]; az = f[3]; zf = f[4]; sf = f[5]; of = f[6]; df = f[7];
    for (int i = 0; i < 16; i++) memcpy(xr[i], x[i], 16);
}
