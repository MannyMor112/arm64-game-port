/* crt_rt.c - support for the MSVC runtime shims: qsort callback bridge, control word, SEH/C++ throw plumbing. */
#include <math.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string.h>

#include "w32.h"

extern volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern volatile uint8_t cf;
extern unsigned char __tls_arena[];

/* lifted address of the guest comparator, set around each qsort/bsearch call */
static int32_t guest_cmp;
int32_t w32_call_guest(int32_t vma, int32_t a, int32_t b);

int32_t w32_qsort_cb(int32_t a, int32_t b) { return w32_call_guest(guest_cmp, a, b); }

static uint32_t crt_cw = 0x027F;
int32_t w32_controlfp(void) { return (int32_t)crt_cw; }
int32_t w32_controlfp_s(uint32_t cur, uint32_t nw, uint32_t mask) {
    if (cur) *(uint32_t *)(uintptr_t)cur = crt_cw;
    crt_cw = (crt_cw & ~mask) | (nw & mask);
    return 0;
}

/* _onexit/_initterm */
int32_t w32_initterm(uint32_t start, uint32_t end) {
    for (uint32_t p = start; p < end; p += 4) {
        uint32_t fn = *(uint32_t *)(uintptr_t)p;
        if (fn) w32_call_guest((int32_t)fn, 0, 0);
    }
    return 0;
}

static int32_t exit_fns[64];
static int n_exit;
int32_t w32_onexit(uint32_t fn) {
    if (n_exit < 64) exit_fns[n_exit++] = (int32_t)fn;
    return (int32_t)fn;
}

static int32_t lock_owner[64];
void w32_lock(uint32_t idx) { if (idx < 64) lock_owner[idx]++; }
void w32_unlock(uint32_t idx) { if (idx < 64 && lock_owner[idx]) lock_owner[idx]--; }

void w32_invoke_watson(void) { w32_log("_invoke_watson (fatal CRT error)"); }
void w32_terminate(void) { w32_log("std::terminate"); }
void w32_wassert(uint32_t msg, uint32_t file, uint32_t line, uint32_t fn) {
    w32_log("ASSERT: %s (%s:%u) %s", (const char *)(uintptr_t)msg, (const char *)(uintptr_t)file, line,
            (const char *)(uintptr_t)fn);
}

/* C++ exceptions: a minimal SEH-shaped throw. The catch side is __CxxFrameHandler3 installed per function by the
 * CRT; without full SEH we unwind to the most recent setjmp-like frame (see eh32.c). */
extern void w32_unwind_throw(uint32_t code, void *info) __attribute__((noreturn));
void w32_throw(uint32_t info, uint32_t throw_info) { w32_unwind_throw(info, (void *)(uintptr_t)throw_info); }

/* thread start helper used by _beginthreadex */
typedef struct { uint32_t start, arg, handle; } crt_thread;
static uint32_t crt_thread_tramp(void *p) {
    crt_thread *t = p;
    w32_call_guest((int32_t)t->start, (int32_t)t->arg, 0);
    return 0;
}

int32_t w32_beginthreadex(int32_t sec, int32_t stack, int32_t start, int32_t arg, int32_t flags, int32_t th) {
    (void)sec; (void)stack; (void)flags;
    crt_thread *t = malloc(sizeof *t);
    t->start = (uint32_t)start;
    t->arg = (uint32_t)arg;
    pthread_t tid;
    if (pthread_create(&tid, NULL, (void *(*)(void *))crt_thread_tramp, t) != 0) { free(t); return 0; }
    if (th) *(uint32_t *)(uintptr_t)th = (uint32_t)(uintptr_t)tid;
    return (int32_t)(uintptr_t)tid;
}

/* double-returning libm entry points are taken as function pointers by the guest; these dummies have the right
 * shape for the x87 return convention only approximately - the guest calls them through the resolver, which
 * needs a real function. */
double w32_sin_dummy(double x) { return sin(x); }
double w32_cos_dummy(double x) { return cos(x); }
double w32_tan_dummy(double x) { return tan(x); }
double w32_asin_dummy(double x) { return asin(x); }
double w32_acos_dummy(double x) { return acos(x); }
double w32_atan_dummy(double x) { return atan(x); }
double w32_atan2_dummy(double y, double x) { return atan2(y, x); }
double w32_pow_dummy(double x, double y) { return pow(x, y); }
double w32_log_dummy(double x) { return log(x); }
double w32_fmod_dummy(double x, double y) { return fmod(x, y); }
double w32_floor_dummy(double x) { return floor(x); }
double w32_ceil_dummy(double x) { return ceil(x); }
double w32_sqrt_dummy(double x) { return sqrt(x); }
double w32_modf_dummy(double x, double *ip) { return modf(x, ip); }
double w32_atof(const char *s) { return atof(s); }
double w32_strtod(const char *s, char **e) { return strtod(s, e); }
int32_t w32_gcvt(double v, int nd, char *buf) { snprintf(buf, 64, "%.*g", nd, v); return (int)(uintptr_t)buf; }

int32_t w32_cxxframehandler3(int32_t a, int32_t b, int32_t c, int32_t d) {
    (void)a; (void)b; (void)c; (void)d;
    return 1;                     /* EXCEPTION_EXECUTE_HANDLER: no SEH unwinding yet */
}

/* 64-bit doubles arrive in an aligned two-word slot on i386 (a0=low, a1=high) */
double w32_dbl_at(int32_t lo, int32_t hi) {
    uint64_t u = ((uint64_t)(uint32_t)hi << 32) | (uint32_t)lo;
    double d;
    memcpy(&d, &u, 8);
    return d;
}

int32_t w32_memcpy_s(uint32_t dst, uint32_t dsz, uint32_t src, uint32_t n) {
    if (!dst) return 22;
    if (n > dsz) return 34;
    memcpy((void *)(uintptr_t)dst, (const void *)(uintptr_t)src, n);
    return 0;
}

/* argv/argc for the CRT: one dummy argument, as the game parses nothing from it */
int32_t w32_argc_global = 1;
int32_t w32_argv_global;
static uint32_t arg0_g, argv_g;

/* argv lives in guest memory: a host pointer does not fit in 32 bits (bionic binaries sit at 0xa4xxxxxx) */
static void argv_init(void) {
    if (argv_g) return;
    arg0_g = w32_guest_alloc(32);
    strcpy((char *)(uintptr_t)arg0_g, "FarCry3.exe");
    argv_g = w32_guest_alloc(16);
    *(uint32_t *)(uintptr_t)argv_g = arg0_g;
    *(uint32_t *)(uintptr_t)(argv_g + 4) = 0;
    w32_argv_global = (int32_t)argv_g;
}



int32_t w32_getmainargs(int32_t parc, int32_t parv, int32_t penv, int32_t wild, int32_t si) {
    (void)wild; (void)si; (void)penv;
    argv_init();
    if (parc) *(uint32_t *)(uintptr_t)parc = 1;
    if (parv) *(uint32_t *)(uintptr_t)parv = argv_g;
    return 0;
}

/* initial value for an imported data cell (argv pointers, command line) */
uint32_t w32_data_init(const char *name) {
    if (!name) return 0;
    argv_init();
    if (!strcmp(name, "__p___argv") || !strcmp(name, "__argv")) return argv_g;
    if (!strcmp(name, "__p___argc") || !strcmp(name, "__argc")) return 1;
    if (!strcmp(name, "_acmdln") || !strcmp(name, "_pgmptr")) return arg0_g;
    return 0;
}

int32_t w32_amsg_exit(int32_t code) { w32_log("_amsg_exit(%d) pc=%#llx", code, (unsigned long long)0); return code; }

/* MSVC _errno() returns a pointer to a per-thread int; bionic has no __errno_location, so keep our own cell */
static _Thread_local uint32_t errno_cell_addr;
int32_t *w32_errno_cell(void) {
    if (!errno_cell_addr) errno_cell_addr = w32_guest_alloc(16);
    return (int32_t *)(uintptr_t)errno_cell_addr;
}
