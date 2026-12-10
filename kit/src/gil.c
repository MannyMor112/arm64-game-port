/* gil.c - FIFO ticket lifted-code lock with per-thread estack and TLS window swap. */
#define DF_TLS_WIN_HALF 0x800
#define DF_TLS_WIN_LO   (DF_TPOFF_ARENA - DF_TLS_WIN_HALF)
#define DF_TLS_WIN_SZ   (DF_TLS_WIN_HALF + 0x40)
#include "cd_rt.h"
#include <errno.h>
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

struct cd_tstate {
    int held, inited;
    uint64_t rsp, rbx, rbp, r12, r13, r14, r15;
    uint64_t estack_lo, estack_hi;
    unsigned char tls[DF_TLS_WIN_SZ];
};
static __thread struct cd_tstate ts;
static uint32_t g_next, g_serving;
static volatile int g_threads = 1;

#define CD_THREAD_ESTACK_SIZE (1u << 20)

static void alloc_thread_estack(struct cd_tstate *t) {
    long pg = sysconf(_SC_PAGESIZE); if (pg <= 0) pg = 4096;
    size_t sz = CD_THREAD_ESTACK_SIZE + (size_t)pg;
    void *p = mmap(0, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) cd_fatal("thread estack mmap failed");
    mprotect(p, (size_t)pg, PROT_NONE);
    t->estack_lo = (uint64_t)(uintptr_t)p + (uint64_t)pg;
    t->estack_hi = t->estack_lo + CD_THREAD_ESTACK_SIZE;
    t->rsp = (t->estack_hi - 4096) & ~15ull;
    t->rbx = t->rbp = t->r12 = t->r13 = t->r14 = t->r15 = 0;
    memset(t->tls, 0, sizeof t->tls);
    uint64_t tp = DF_TP;
    memcpy(&t->tls[DF_TLS_WIN_HALF], &tp, 8);
    uint64_t can = 0x2f8e6b1d4c3a5900ULL;
    memcpy(&t->tls[DF_TLS_WIN_HALF + 0x28], &can, 8);
}

static void lock_fair(void) {
    uint32_t t = __atomic_fetch_add(&g_next, 1, __ATOMIC_ACQ_REL);
    for (int spin = 0; spin < 200; spin++) {
        if (__atomic_load_n(&g_serving, __ATOMIC_ACQUIRE) == t) return;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    int e = errno;
    for (;;) {
        uint32_t s = __atomic_load_n(&g_serving, __ATOMIC_ACQUIRE);
        if (s == t) { errno = e; return; }
        syscall(SYS_futex, &g_serving, FUTEX_WAIT_PRIVATE, s, 0, 0, 0);
    }
}

static void unlock_fair(void) {
    uint32_t s = __atomic_add_fetch(&g_serving, 1, __ATOMIC_ACQ_REL);
    if (__atomic_load_n(&g_next, __ATOMIC_ACQUIRE) != s) {
        int e = errno;
        syscall(SYS_futex, &g_serving, FUTEX_WAKE_PRIVATE, INT_MAX, 0, 0, 0);
        errno = e;
    }
}

void cd_gil_init_boot_thread(void) {
    if (ts.inited) return;
    lock_fair();
    ts.inited = 1; ts.held = 1;
    ts.estack_lo = cd_estack_lo; ts.estack_hi = cd_estack_hi;
}

int cd_gil_held(void) { return ts.held; }
void cd_gil_thread_estack(uint64_t *lo, uint64_t *hi) { *lo = ts.estack_lo; *hi = ts.estack_hi; }

void cd_gil_enter(void) {
    if (!ts.inited) {
        ts.inited = 1;
        alloc_thread_estack(&ts);
        int n = __atomic_add_fetch(&g_threads, 1, __ATOMIC_SEQ_CST);
        static int trace = -1; if (trace < 0) trace = cd_env_on("RECOMP_GIL_TRACE");
        if (trace) cd_log("gil: thread #%d enters lifted code (own estack %p, %u KiB)", n,
                          (void *)(uintptr_t)ts.estack_lo, CD_THREAD_ESTACK_SIZE >> 10);
    }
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
}
