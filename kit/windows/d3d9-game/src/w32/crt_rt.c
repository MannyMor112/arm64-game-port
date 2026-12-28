/* crt_rt.c - support for the MSVC runtime shims: qsort, control word, SEH/C++ throw plumbing. */
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <time.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <string.h>

#include "w32.h"

extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern __thread volatile uint8_t cf;
extern __thread unsigned char __tls_arena[];

int32_t w32_call_guest(int32_t vma, int32_t a, int32_t b);
void w32_path_a(uint32_t gpath, char *out, size_t cap);
void w32_x87_push(double d);
void w32_path_w(uint32_t gpath, char *out, size_t cap);
int32_t w32_sscanf(uint32_t src, uint32_t fmtp, uint32_t ap);
FILE *w32_file(uint32_t g);

/* guest-heap allocation for the MSVC runtime shims: host malloc pointers do not fit in a 32-bit guest slot
 * (and may land inside the PROT_NONE arena). Blocks are really freed (rt32.c, w32_galloc). */
uint32_t w32_guest_alloc(uint32_t n);
uint32_t w32_crt_malloc(uint32_t n) { return w32_galloc(n ? n : 1); }
uint32_t w32_crt_calloc(uint32_t a, uint32_t b) {
    uint64_t n = (uint64_t)a * b;
    if (n > 0x7fffffffu) return 0;
    uint32_t p = w32_crt_malloc((uint32_t)n);
    memset((void *)(uintptr_t)p, 0, n);
    return p;
}
void w32_crt_free(uint32_t p) {
    static int warned;
    if (!w32_gfree(p) && warned++ < 8) w32_log("free(%#x): not a live block", p);
}
uint32_t w32_crt_realloc(uint32_t oldp, uint32_t n) {
    if (!oldp) return w32_crt_malloc(n);
    if (!n) { w32_crt_free(oldp); return 0; }
    uint32_t oldn = w32_gsize(oldp), p = w32_crt_malloc(n);
    if (oldn == ~0u) { w32_log("realloc(%#x): not a live block", oldp); return p; }
    memcpy((void *)(uintptr_t)p, (const void *)(uintptr_t)oldp, oldn < n ? oldn : n);
    w32_crt_free(oldp);
    return p;
}
uint32_t w32_crt_msize(uint32_t p) { return p ? w32_gsize(p) : 0; }
uint32_t w32_crt_strdup(uint32_t gs) {
    if (!gs) return 0;
    const char *s = (const char *)(uintptr_t)gs;
    uint32_t n = (uint32_t)strlen(s) + 1;
    uint32_t p = w32_crt_malloc(n);
    memcpy((void *)(uintptr_t)p, s, n);
    return p;
}

/* ------------------------------------------------------------------ guest FILE handles
 * Host FILE* is 64-bit; the guest sees a 32-bit handle whose storage lives in the guest arena (32 bytes, the
 * MSVC 2010 FILE size: __iob_func()[2] is at +0x40). All stdio shims map the handle through this table. */
#define W32_MAX_FILES 256
static FILE *g_files[W32_MAX_FILES];
static uint32_t g_file_handles[W32_MAX_FILES];
static int g_nfiles;
static uint32_t g_iob_base;

static uint32_t wf_alloc_cell(void) {
    uint32_t c = w32_guest_alloc(32);
    memset((void *)(uintptr_t)c, 0, 32);
    return c;
}
static uint32_t wf_add(FILE *f) {
    if (!f) return 0;
    if (g_nfiles >= W32_MAX_FILES) { fclose(f); return 0; }
    uint32_t c = wf_alloc_cell();
    g_files[g_nfiles] = f;
    g_file_handles[g_nfiles] = c;
    g_nfiles++;
    return c;
}
FILE *w32_file(uint32_t g) {
    if (!g) return NULL;
    for (int i = 0; i < g_nfiles; i++)
        if (g_file_handles[i] == g) return g_files[i];
    return NULL;
}
uint32_t w32_iob_func(void) {
    if (!g_iob_base) {
        g_iob_base = w32_guest_alloc(96);
        memset((void *)(uintptr_t)g_iob_base, 0, 96);
        FILE *stds[3] = { stdin, stdout, stderr };
        for (int i = 0; i < 3; i++) {
            if (g_nfiles < W32_MAX_FILES) {
                g_files[g_nfiles] = stds[i];
                g_file_handles[g_nfiles] = g_iob_base + 32u * (uint32_t)i;
                g_nfiles++;
            }
        }
    }
    return g_iob_base;
}
/* guest paths use backslashes and Windows case; resolve them like CreateFileA does */
static FILE *guest_fopen(uint32_t path, const char *mode) {
    char hp[1024];
    if (path) w32_path_a(path, hp, sizeof hp); else hp[0] = 0;
    const char *p = hp[0] ? hp : (const char *)(uintptr_t)path;
    FILE *f = fopen(p, mode);
    if (!f && hp[0] && p != (const char *)(uintptr_t)path) f = fopen((const char *)(uintptr_t)path, mode);
    if (getenv("HB_FILE_TRACE") && (strstr(p, ".ogg") || strstr(p, ".wav")))
        w32_log("fopen(%s -> %s) = %s", (const char *)(uintptr_t)path, p, f ? "ok" : "FAIL");
    return f;
}
uint32_t w32_fopen(uint32_t path, uint32_t mode) {
    if (!path || !mode) return 0;
    return wf_add(guest_fopen(path, (const char *)(uintptr_t)mode));
}
int32_t w32_fopen_s(uint32_t pfile, uint32_t path, uint32_t mode) {
    if (!pfile) return 22;
    if (!path || !mode) { *(uint32_t *)(uintptr_t)pfile = 0; return 22; }
    FILE *f = guest_fopen(path, (const char *)(uintptr_t)mode);
    if (!f) { *(uint32_t *)(uintptr_t)pfile = 0; return 2; }
    *(uint32_t *)(uintptr_t)pfile = wf_add(f);
    return *(uint32_t *)(uintptr_t)pfile ? 0 : 12;
}
uint32_t w32_fdopen(int32_t fd, uint32_t mode) {
    if (!mode) return 0;
    return wf_add(fdopen(fd, (const char *)(uintptr_t)mode));
}
uint32_t w32_freopen(uint32_t path, uint32_t mode, uint32_t g) {
    FILE *old = w32_file(g);
    if (!old) return 0;
    const char *pm = mode ? (const char *)(uintptr_t)mode : NULL;
    char hp[1024];
    if (path) w32_path_a(path, hp, sizeof hp);
    const char *pp = path ? (hp[0] ? hp : (const char *)(uintptr_t)path) : NULL;
    FILE *nf = freopen(pp, pm, old);
    if (!nf) return 0;
    for (int i = 0; i < g_nfiles; i++)
        if (g_file_handles[i] == g) { g_files[i] = nf; break; }
    return g;
}
int32_t w32_fclose(uint32_t g) {
    for (int i = 0; i < g_nfiles; i++) {
        if (g_file_handles[i] == g) {
            FILE *f = g_files[i];
            g_files[i] = NULL;
            g_file_handles[i] = 0;
            return f ? fclose(f) : -1;
        }
    }
    return -1;
}
int32_t w32_fread(uint32_t buf, int32_t sz, int32_t cnt, uint32_t g) {
    FILE *f = w32_file(g); return f ? (int32_t)fread((void *)(uintptr_t)buf, (size_t)sz, (size_t)cnt, f) : 0;
}
int32_t w32_fwrite(uint32_t buf, int32_t sz, int32_t cnt, uint32_t g) {
    FILE *f = w32_file(g); return f ? (int32_t)fwrite((const void *)(uintptr_t)buf, (size_t)sz, (size_t)cnt, f) : 0;
}
int32_t w32_fseek(uint32_t g, int32_t off, int32_t whence) {
    FILE *f = w32_file(g); return f ? fseek(f, off, whence) : -1;
}
int32_t w32_ftell(uint32_t g) {
    FILE *f = w32_file(g); return f ? (int32_t)ftell(f) : -1;
}
int32_t w32_fflush(uint32_t g) {
    if (!g) return fflush(NULL);
    FILE *f = w32_file(g); return f ? fflush(f) : -1;
}
int32_t w32_feof(uint32_t g) { FILE *f = w32_file(g); return f ? feof(f) : 1; }
int32_t w32_ferror(uint32_t g) { FILE *f = w32_file(g); return f ? ferror(f) : 1; }
void w32_clearerr(uint32_t g) { FILE *f = w32_file(g); if (f) clearerr(f); }
int32_t w32_fgetc(uint32_t g) { FILE *f = w32_file(g); return f ? fgetc(f) : -1; }
int32_t w32_fputc(int32_t c, uint32_t g) { FILE *f = w32_file(g); return f ? fputc(c, f) : -1; }
int32_t w32_ungetc(int32_t c, uint32_t g) { FILE *f = w32_file(g); return f ? ungetc(c, f) : -1; }
uint32_t w32_fgets(uint32_t buf, int32_t n, uint32_t g) {
    FILE *f = w32_file(g); return (f && fgets((char *)(uintptr_t)buf, n, f)) ? buf : 0;
}
int32_t w32_fputs(uint32_t s, uint32_t g) {
    FILE *f = w32_file(g); return (f && s) ? fputs((const char *)(uintptr_t)s, f) : -1;
}
int32_t w32_fileno(uint32_t g) { FILE *f = w32_file(g); return f ? fileno(f) : -1; }
int32_t w32_setvbuf(uint32_t g, uint32_t buf, int32_t mode, int32_t sz) {
    FILE *f = w32_file(g); return f ? setvbuf(f, (char *)(uintptr_t)buf, mode, (size_t)sz) : -1;
}
int32_t w32_setmode(int32_t fd, int32_t mode) { (void)fd; (void)mode; return 0; }

extern __thread volatile uint32_t esp;
uint32_t w32_guest_esp(void) { return esp; }

static int32_t wf_write(uint32_t g, const char *s, int32_t n) {
    FILE *f = w32_file(g);
    if (!f) f = stdout;
    if (n > 0) fwrite(s, 1, (size_t)n, f);
    return n;
}
int32_t w32_printf_g(uint32_t fmt, uint32_t ap) {
    char buf[8192];
    int32_t n = w32_vformat(buf, sizeof buf, (const char *)(uintptr_t)fmt, ap);
    if (n >= (int32_t)sizeof buf) n = (int32_t)sizeof buf - 1;
    if (n > 0) fwrite(buf, 1, (size_t)n, stdout);
    return n;
}
int32_t w32_fprintf_g(uint32_t g, uint32_t fmt, uint32_t ap) {
    char buf[8192];
    int32_t n = w32_vformat(buf, sizeof buf, (const char *)(uintptr_t)fmt, ap);
    if (n >= (int32_t)sizeof buf) n = (int32_t)sizeof buf - 1;
    return wf_write(g, buf, n);
}
int32_t w32_vfprintf_g(uint32_t g, uint32_t fmt, uint32_t ap) {
    char buf[8192];
    int32_t n = w32_vformat(buf, sizeof buf, (const char *)(uintptr_t)fmt, ap);
    if (n >= (int32_t)sizeof buf) n = (int32_t)sizeof buf - 1;
    return wf_write(g, buf, n);
}

/* qsort/bsearch with a guest comparator. Not the host's qsort: it may hand the comparator a copy outside the guest's 4 GiB, and equal
 * elements must end up where MSVC puts them (same median, same cutoff, same scan order). */
static void q_swap(uint32_t a, uint32_t b, uint32_t w) {
    uint8_t *p = (uint8_t *)(uintptr_t)a, *q = (uint8_t *)(uintptr_t)b;
    if (a != b) while (w--) { uint8_t t = *p; *p++ = *q; *q++ = t; }
}
#define QC(a, b) w32_call_guest(cmp, (int32_t)(a), (int32_t)(b))
int32_t w32_qsort(uint32_t base, uint32_t n, uint32_t w, int32_t cmp) {
    struct { uint32_t lo, hi; } st[34];
    int sp = 0;
    if (n < 2 || !w) return 0;
    uint32_t lo = base, hi = base + (n - 1) * w;
    for (;;) {
        uint32_t cnt = (hi - lo) / w + 1;
        if (cnt <= 8) {
            for (; hi > lo; hi -= w) {
                uint32_t max = lo;
                for (uint32_t p = lo + w; p <= hi; p += w) if (QC(p, max) > 0) max = p;
                q_swap(max, hi, w);
            }
        } else {
            uint32_t mid = lo + cnt / 2 * w, l = lo, h = hi;
            if (QC(lo, mid) > 0) q_swap(lo, mid, w);
            if (QC(lo, hi) > 0) q_swap(lo, hi, w);
            if (QC(mid, hi) > 0) q_swap(mid, hi, w);
            for (;;) {
                if (mid > l) do l += w; while (l < mid && QC(l, mid) <= 0);
                if (mid <= l) do l += w; while (l <= hi && QC(l, mid) <= 0);
                do h -= w; while (h > mid && QC(h, mid) > 0);
                if (h < l) break;
                q_swap(l, h, w);
                if (mid == h) mid = l;
            }
            h += w;
            if (mid < h) do h -= w; while (h > mid && !QC(h, mid));
            if (mid >= h) do h -= w; while (h > lo && !QC(h, mid));
            if ((int32_t)(h - lo) >= (int32_t)(hi - l)) {
                if (lo < h) { st[sp].lo = lo; st[sp++].hi = h; }
                if (l < hi) { lo = l; continue; }
            } else {
                if (l < hi) { st[sp].lo = l; st[sp++].hi = hi; }
                if (lo < h) { hi = h; continue; }
            }
        }
        if (!sp) return 0;
        lo = st[--sp].lo; hi = st[sp].hi;
    }
}
uint32_t w32_bsearch(uint32_t key, uint32_t base, uint32_t n, uint32_t w, int32_t cmp) {
    while (n) {
        uint32_t mid = base + n / 2 * w;
        int32_t r = QC(key, mid);
        if (!r) return mid;
        if (r > 0) { base = mid + w; n -= n / 2 + 1; } else n /= 2;
    }
    return 0;
}
#undef QC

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

int32_t w32_initterm_e(uint32_t start, uint32_t end) {
    for (uint32_t p = start; p < end; p += 4) {
        uint32_t fn = *(uint32_t *)(uintptr_t)p;
        if (fn) {
            int32_t r = w32_call_guest((int32_t)fn, 0, 0);
            if (r) return r;
        }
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

/* thread start helper used by _beginthreadex: returns a real thread HANDLE (kind 23) like Windows */
int32_t w32_thread_start(int32_t start, int32_t arg, int32_t tid_out);
int32_t w32_beginthreadex(int32_t sec, int32_t stack, int32_t start, int32_t arg, int32_t flags, int32_t th) {
    (void)sec; (void)stack; (void)flags;
    return w32_thread_start(start, arg, th);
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

/* argv/argc for the CRT; extra arguments come from FC3_ARGS (e.g. FC3_ARGS="-skipintro") */
int32_t w32_argc_global = 0;
int32_t w32_argv_global;
static uint32_t arg0_g, argv_g, n_args_g;
static char cmdstr_g[2048];

/* argv lives in guest memory: a host pointer does not fit in 32 bits (bionic binaries sit at 0xa4xxxxxx) */
static void argv_init(void) {
    if (argv_g) return;
    const char *extra = getenv("FC3_ARGS");
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "\"FarCry3.exe\"%s%s", (extra && *extra) ? " " : "", extra ? extra : "");
    snprintf(cmdstr_g, sizeof cmdstr_g, "%s", tmp);
    arg0_g = w32_guest_alloc(32);
    strcpy((char *)(uintptr_t)arg0_g, "FarCry3.exe");
    int argc = 1;
    uint32_t argp[64];
    argp[0] = arg0_g;
    if (extra && *extra) {
        char copy[1024];
        snprintf(copy, sizeof copy, "%s", extra);
        char *save = NULL;
        for (char *t = strtok_r(copy, " \t", &save); t && argc < 64; t = strtok_r(NULL, " \t", &save)) {
            uint32_t g = w32_guest_alloc((uint32_t)strlen(t) + 1);
            strcpy((char *)(uintptr_t)g, t);
            argp[argc++] = g;
        }
    }
    argv_g = w32_guest_alloc((uint32_t)(argc + 1) * 4);
    for (int i = 0; i < argc; i++) *(uint32_t *)(uintptr_t)(argv_g + 4 * i) = argp[i];
    *(uint32_t *)(uintptr_t)(argv_g + 4 * argc) = 0;
    n_args_g = (uint32_t)argc;
    w32_argc_global = argc;
    w32_argv_global = (int32_t)argv_g;
}



int32_t w32_getmainargs(int32_t parc, int32_t parv, int32_t penv, int32_t wild, int32_t si) {
    (void)wild; (void)si; (void)penv;
    argv_init();
    if (parc) *(uint32_t *)(uintptr_t)(uint32_t)parc = n_args_g;
    if (parv) *(uint32_t *)(uintptr_t)(uint32_t)parv = argv_g;
    return 0;
}

/* initial value for an imported data cell (argv pointers, command line) */
uint32_t w32_data_init(const char *name) {
    if (!name) return 0;
    argv_init();
    if (!strcmp(name, "__p___argv") || !strcmp(name, "__argv")) return argv_g;
    if (!strcmp(name, "__p___argc") || !strcmp(name, "__argc")) return (uint32_t)w32_argc_global;
    if (!strcmp(name, "_acmdln")) {
        if (!cmdstr_g[0]) argv_init();
        uint32_t g = w32_guest_alloc((uint32_t)strlen(cmdstr_g) + 1);
        strcpy((char *)(uintptr_t)g, cmdstr_g);
        return g;
    }
    if (!strcmp(name, "_pgmptr")) return arg0_g;
    return 0;
}

int32_t w32_amsg_exit(int32_t code) { w32_log("_amsg_exit(%d) pc=%#llx", code, (unsigned long long)0); return code; }

/* MSVC _errno() returns a pointer to a per-thread int; bionic has no __errno_location, so keep our own cell */
static _Thread_local uint32_t errno_cell_addr;
int32_t *w32_errno_cell(void) {
    if (!errno_cell_addr) errno_cell_addr = w32_guest_alloc(16);
    return (int32_t *)(uintptr_t)errno_cell_addr;
}

/* aligned allocations (MSVC _aligned_malloc family) */
uint32_t w32_crt_aligned_malloc(uint32_t size, uint32_t align) {
    if (!align || (align & (align - 1))) align = 16;
    if (align < 16) align = 16;
    uint32_t raw = w32_galloc(size + align + 8);
    uint32_t p = (raw + 8 + align - 1) & ~(align - 1);
    *(uint32_t *)(uintptr_t)(p - 8) = raw;
    *(uint32_t *)(uintptr_t)(p - 4) = size;
    return p;
}
void w32_crt_aligned_free(uint32_t p) { if (p) w32_gfree(*(const uint32_t *)(uintptr_t)(p - 8)); }
uint32_t w32_crt_aligned_msize(uint32_t p) { return p ? *(const uint32_t *)(uintptr_t)(p - 4) : 0; }
uint32_t w32_crt_aligned_realloc(uint32_t p, uint32_t size, uint32_t align) {
    uint32_t n = w32_crt_aligned_malloc(size, align);
    if (p) {
        uint32_t old = w32_crt_aligned_msize(p);
        uint32_t cp = old < size ? old : size;
        if (cp) memcpy((void *)(uintptr_t)n, (const void *)(uintptr_t)p, cp);
        w32_crt_aligned_free(p);
    }
    return n;
}
uint32_t w32_crt_recalloc(uint32_t p, uint32_t num, uint32_t size) {
    uint32_t total = num * size;
    uint32_t old = p ? w32_gsize(p) : 0;       /* before the realloc: it frees p */
    if (old == ~0u) old = 0;
    uint32_t n = w32_crt_realloc(p, total);
    if (total > old) memset((void *)(uintptr_t)(n + old), 0, total - old);
    return n;
}

/* MSVC _splitpath */
static void sp_copy(char *dst, const char *src, size_t n) {
    if (dst) { memcpy(dst, src, n); dst[n] = 0; }
}
void w32_splitpath(uint32_t path, uint32_t drive, uint32_t dir, uint32_t fname, uint32_t ext) {
    const char *s = path ? (const char *)(uintptr_t)path : "";
    const char *p = s;
    if (p[0] && p[1] == ':') { sp_copy((char *)(uintptr_t)drive, p, 2); p += 2; }
    else sp_copy((char *)(uintptr_t)drive, p, 0);
    const char *last_slash = NULL, *last_dot = NULL;
    for (const char *q = p; *q; q++) {
        if (*q == '\\' || *q == '/') { last_slash = q; last_dot = NULL; }
        else if (*q == '.') last_dot = q;
    }
    const char *name = last_slash ? last_slash + 1 : p;
    const char *dend = last_slash ? last_slash + 1 : p;
    sp_copy((char *)(uintptr_t)dir, p, (size_t)(dend - p));
    if (last_dot && last_dot >= name) {
        sp_copy((char *)(uintptr_t)fname, name, (size_t)(last_dot - name));
        sp_copy((char *)(uintptr_t)ext, last_dot, strlen(last_dot));
    } else {
        sp_copy((char *)(uintptr_t)fname, name, strlen(name));
        sp_copy((char *)(uintptr_t)ext, name, 0);
    }
}

int32_t w32_itoa(int32_t val, uint32_t buf, int32_t radix) {
    if (!buf) return 0;
    char tmp[40]; int n = 0;
    uint32_t u = (uint32_t)val;
    int neg = 0;
    if (radix == 10 && val < 0) { neg = 1; u = (uint32_t)(-val); }
    if (radix < 2 || radix > 36) radix = 10;
    do { uint32_t d = u % (uint32_t)radix; tmp[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); u /= (uint32_t)radix; } while (u);
    char *out = (char *)(uintptr_t)buf; int o = 0;
    if (neg) out[o++] = '-';
    while (n) out[o++] = tmp[--n];
    out[o] = 0;
    return (int32_t)buf;
}
int32_t w32_itoa_s(int32_t val, uint32_t buf, int32_t size, int32_t radix) {
    if (!buf || size <= 0) return 22;
    char tmp[48];
    uint32_t u = (uint32_t)val; int neg = 0;
    if (radix == 10 && val < 0) { neg = 1; u = (uint32_t)(-val); }
    if (radix < 2 || radix > 36) radix = 10;
    int n = 0;
    do { uint32_t d = u % (uint32_t)radix; tmp[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); u /= (uint32_t)radix; } while (u);
    if (n + neg + 1 > size) return 34;
    char *out = (char *)(uintptr_t)buf; int o = 0;
    if (neg) out[o++] = '-';
    while (n) out[o++] = tmp[--n];
    out[o] = 0;
    return 0;
}

/* MSVC 64-bit time helpers: time_t is 64-bit; struct tm is 9 ints (36 bytes) matching glibc's prefix */
static uint32_t wf_tm_copy_out(struct tm *t) {
    uint32_t g = w32_guest_alloc(36);
    int32_t *p = (int32_t *)(uintptr_t)g;
    p[0] = t->tm_sec; p[1] = t->tm_min; p[2] = t->tm_hour; p[3] = t->tm_mday;
    p[4] = t->tm_mon; p[5] = t->tm_year; p[6] = t->tm_wday; p[7] = t->tm_yday; p[8] = t->tm_isdst;
    return g;
}
int32_t w32_time64(uint32_t out) {
    time_t t = time(NULL);
    if (out) { *(uint32_t *)(uintptr_t)out = (uint32_t)t; *(uint32_t *)(uintptr_t)(out + 4) = (uint32_t)((uint64_t)t >> 32); }
    edx = (uint32_t)((uint64_t)t >> 32);
    return (int32_t)(uint32_t)t;
}
uint32_t w32_localtime64(uint32_t tp) {
    if (!tp) return 0;
    uint64_t v = *(const uint32_t *)(uintptr_t)tp;
    v |= (uint64_t)*(const uint32_t *)(uintptr_t)(tp + 4) << 32;
    time_t t = (time_t)v;
    struct tm tmv;
    localtime_r(&t, &tmv);
    return wf_tm_copy_out(&tmv);
}
uint32_t w32_gmtime64(uint32_t tp) {
    if (!tp) return 0;
    uint64_t v = *(const uint32_t *)(uintptr_t)tp;
    v |= (uint64_t)*(const uint32_t *)(uintptr_t)(tp + 4) << 32;
    time_t t = (time_t)v;
    struct tm tmv;
    gmtime_r(&t, &tmv);
    return wf_tm_copy_out(&tmv);
}
int32_t w32_mktime64(uint32_t gtm, int utc) {
    if (!gtm) return -1;
    int32_t *p = (int32_t *)(uintptr_t)gtm;
    struct tm tmv; memset(&tmv, 0, sizeof tmv);
    tmv.tm_sec = p[0]; tmv.tm_min = p[1]; tmv.tm_hour = p[2]; tmv.tm_mday = p[3];
    tmv.tm_mon = p[4]; tmv.tm_year = p[5]; tmv.tm_wday = p[6]; tmv.tm_yday = p[7]; tmv.tm_isdst = p[8];
    time_t t = utc ? timegm(&tmv) : mktime(&tmv);
    p[6] = tmv.tm_wday; p[7] = tmv.tm_yday; p[8] = tmv.tm_isdst;
    return (int32_t)t;
}

int32_t w32_isfinite_g(int32_t lo, int32_t hi) {
    double d = w32_dbl_at(lo, hi);
    return isfinite(d) ? 1 : 0;
}
int32_t w32_isnan_g(int32_t lo, int32_t hi) {
    double d = w32_dbl_at(lo, hi);
    return isnan(d) ? 1 : 0;
}
uint32_t w32_strtok(uint32_t str, uint32_t delim) {
    static _Thread_local char *save;
    char *s = str ? (char *)(uintptr_t)str : save;
    if (!s) return 0;
    const char *d = delim ? (const char *)(uintptr_t)delim : "";
    while (*s && strchr(d, *s)) s++;
    if (!*s) { save = NULL; return 0; }
    char *tok = s;
    while (*s && !strchr(d, *s)) s++;
    if (*s) { *s++ = 0; save = s; } else save = NULL;
    return (uint32_t)(uintptr_t)tok;
}
uint32_t w32_crt_getenv(uint32_t namep) {
    if (!namep) return 0;
    const char *name = (const char *)(uintptr_t)namep;
    const char *v = getenv(name);
    char tmp[512];
    if (!v) {
        if (!strcmp(name, "USERPROFILE") || !strcmp(name, "HOMEPATH")) v = getenv("HOME");
        else if (!strcmp(name, "APPDATA")) { snprintf(tmp, sizeof tmp, "%s/.config", getenv("HOME") ? getenv("HOME") : "/tmp"); v = tmp; }
        else if (!strcmp(name, "LOCALAPPDATA")) { snprintf(tmp, sizeof tmp, "%s/.local/share", getenv("HOME") ? getenv("HOME") : "/tmp"); v = tmp; }
        else if (!strcmp(name, "TEMP") || !strcmp(name, "TMP")) v = "/tmp";
        else if (!strcmp(name, "USERNAME") || !strcmp(name, "USER")) v = "Player";
        else if (!strcmp(name, "COMPUTERNAME")) v = "FC3DEV";
        else if (!strcmp(name, "OS")) v = "Windows_NT";
    }
    if (!v) return 0;
    uint32_t n = (uint32_t)strlen(v) + 1;
    uint32_t p = w32_guest_alloc(n);
    memcpy((void *)(uintptr_t)p, v, n);
    return p;
}
/* MSVCRT struct lconv (10 char* followed by 8 chars = 48 bytes on i386) in guest memory */
uint32_t w32_localeconv(void) {
    static uint32_t buf;
    if (!buf) {
        buf = w32_guest_alloc(64);
        memset((void *)(uintptr_t)buf, 0, 64);
        const char *dot = "."; const char *empty = "";
        uint32_t pd = w32_guest_alloc(4); memcpy((void *)(uintptr_t)pd, dot, 2);
        uint32_t pe = w32_guest_alloc(2); memcpy((void *)(uintptr_t)pe, empty, 1);
        uint32_t *w = (uint32_t *)(uintptr_t)buf;
        w[0] = pd; w[1] = pe; w[2] = pe; w[3] = pe; w[4] = pe;
        w[5] = pe; w[6] = pe; w[7] = pe; w[8] = pe; w[9] = pe;
        char *c = (char *)(uintptr_t)(buf + 40);
        c[0] = 127; c[1] = 127;
        for (int i = 2; i < 8; i++) c[i] = 127;
    }
    return buf;
}
/* MSVCRT __sys_nerr() returns a pointer to the error-count cell */
uint32_t w32_crt_sys_nerr(void) {
    static _Thread_local uint32_t cell;
    if (!cell) {
        cell = w32_guest_alloc(16);
        *(int32_t *)(uintptr_t)cell = 140;
    }
    return cell;
}
/* MSVCRT strerror returns a pointer into CRT-managed memory, not a host/libc pointer */
static __thread int32_t w32_strerror_buf;
int32_t w32_crt_strerror(int32_t err) {
    if (!w32_strerror_buf) w32_strerror_buf = (int32_t)w32_guest_alloc(256);
    const char *s = strerror((int)err);
    if (!s) s = "Unknown error";
    snprintf((char *)(uintptr_t)w32_strerror_buf, 256, "%s", s);
    return w32_strerror_buf;
}
uint32_t w32_mbsnbcpy(uint32_t dst, uint32_t src, uint32_t n) {
    if (!dst) return 0;
    char *d = (char *)(uintptr_t)dst;
    const char *s = src ? (const char *)(uintptr_t)src : "";
    uint32_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return dst;
}
int32_t w32_memicmp(uint32_t a, uint32_t b, int32_t n) {
    const unsigned char *x = (const unsigned char *)(uintptr_t)a, *y = (const unsigned char *)(uintptr_t)b;
    for (int32_t i = 0; i < n; i++) {
        int cx = tolower(x[i]), cy = tolower(y[i]);
        if (cx != cy) return cx - cy;
    }
    return 0;
}

/* ------------------------------------------------------------------ Windows i386 sprintf/vsnprintf
 * MSVC's va_list on x86 is a char* into the 4-byte-packed argument area. Host vsnprintf cannot consume
 * that layout (and pointers are 32-bit guest addresses), so walk the format here and delegate one conversion
 * at a time to the host formatter. */
static uint32_t win_rd32(uint32_t a) { uint32_t v = 0; memcpy(&v, (const void *)(uintptr_t)a, 4); return v; }
static uint64_t win_rd64(uint32_t a) { uint64_t v = 0; memcpy(&v, (const void *)(uintptr_t)a, 8); return v; }

static int win_utf8_put(char *o, int n, uint32_t cp) {
    if (cp < 0x80) { if (n < 1) return 0; o[0] = (char)cp; return 1; }
    if (cp < 0x800) { if (n < 2) return 0; o[0] = (char)(0xC0 | (cp >> 6)); o[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) { if (n < 3) return 0; o[0] = (char)(0xE0 | (cp >> 12)); o[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); o[2] = (char)(0x80 | (cp & 0x3F)); return 3; }
    if (n < 4) return 0;
    o[0] = (char)(0xF0 | (cp >> 18)); o[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    o[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); o[3] = (char)(0x80 | (cp & 0x3F)); return 4;
}
/* convert NUL-terminated UTF-16LE at guest address g to a malloc'd UTF-8 string (caller frees) */
static char *win_u16_to_u8(uint32_t g) {
    if (!g) return NULL;
    const uint16_t *w = (const uint16_t *)(uintptr_t)g;
    size_t n = 0;
    while (n < (1u << 20) && w[n]) n++;
    char *out = (char *)malloc(n * 3 + 2);
    if (!out) return NULL;
    size_t i = 0; int o = 0;
    while (i < n) {
        uint32_t cp = w[i++];
        if (cp >= 0xD800 && cp <= 0xDBFF && i < n && w[i] >= 0xDC00 && w[i] <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (w[i++] - 0xDC00);
        }
        o += win_utf8_put(out + o, 4, cp);
    }
    out[o] = 0;
    return out;
}

static int32_t vformat_raw(char *out, uint32_t cap, const char *fmt, uint32_t ap) {
    if (!fmt) return 0;
    const char *f = fmt;
    uint32_t p = ap;
    size_t pos = 0, fill = 0;
    char dummy[1];
    for (;;) {
        unsigned char ch = (unsigned char)*f;
        if (!ch) break;
        if (ch != '%') {
            if (cap > 0 && pos < (size_t)cap - 1) out[fill++] = (char)ch;
            pos++; f++; continue;
        }
        if (f[1] == '%') {
            if (cap > 0 && pos < (size_t)cap - 1) out[fill++] = '%';
            pos++; f += 2; continue;
        }
        const char *start = f++;
        char flags[12]; int nflags = 0;
        while (*f && strchr("-+ #0", *f) && nflags < 10) flags[nflags++] = *f++;
        flags[nflags] = 0;
        int has_w = 0; long width = 0;
        if (*f == '*') {
            width = (int32_t)win_rd32(p); p += 4; f++;
            if (width < 0) { width = -width; if (nflags < 10) { flags[nflags++] = '-'; flags[nflags] = 0; } }
            has_w = 1;
        } else if (*f >= '0' && *f <= '9') {
            has_w = 1; width = 0;
            while (*f >= '0' && *f <= '9') { width = width * 10 + (*f - '0'); f++; if (width > 1000000) width = 1000000; }
        }
        int has_p = 0; long prec = 0;
        if (*f == '.') {
            f++; has_p = 1;
            if (*f == '*') {
                prec = (int32_t)win_rd32(p); p += 4; f++;
                if (prec < 0) { has_p = 0; prec = 0; }
            } else {
                while (*f >= '0' && *f <= '9') { prec = prec * 10 + (*f - '0'); f++; if (prec > 1000000) prec = 1000000; }
            }
        }
        /* length modifiers */
        int is64 = 0, is_long = 0, hh = 0, h = 0;
        if (f[0] == 'I' && f[1] == '6' && f[2] == '4') { is64 = 1; f += 3; }
        else if (f[0] == 'I' && f[1] == '3' && f[2] == '2') { f += 3; }
        else if (f[0] == 'I') { f++; }
        else if (f[0] == 'l' && f[1] == 'l') { is64 = 1; f += 2; }
        else if (f[0] == 'l') { is_long = 1; f++; }
        else if (f[0] == 'h' && f[1] == 'h') { hh = 1; f += 2; }
        else if (f[0] == 'h') { h = 1; f++; }
        else if (f[0] == 'L' || f[0] == 'w' || f[0] == 'z' || f[0] == 'j' || f[0] == 't') { f++; }
        char conv = *f ? *f++ : 0;
        if (!conv) break;
        /* rebuild a host spec */
        char spec[80]; int si = 0;
        spec[si++] = '%';
        for (int i = 0; i < nflags; i++) spec[si++] = flags[i];
        if (has_w) si += snprintf(spec + si, sizeof spec - si, "%ld", width);
        if (has_p) si += snprintf(spec + si, sizeof spec - si, ".%ld", prec);
        char hconv = conv;
#define SPEC_LEN(T) do { const char *L = (T); while (*L) spec[si++] = *L++; } while (0)
#define EMIT_VAL(val, fmtstr) do { \
            size_t rem = (cap > 0 && fill < (size_t)cap) ? (size_t)cap - fill : 0; \
            char *dst = rem ? out + fill : dummy; \
            int _n = snprintf(dst, rem, (fmtstr), (val)); \
            if (_n > 0) { pos += (size_t)_n; if (rem) { size_t add = (size_t)_n < rem - 1 ? (size_t)_n : rem - 1; fill += add; } } \
        } while (0)
        if (hconv == 'd' || hconv == 'i') {
            if (is64) { SPEC_LEN("ll"); spec[si] = hconv; spec[si+1] = 0; int64_t v = (int64_t)win_rd64(p); p += 8; EMIT_VAL(v, spec); }
            else { if (hh) SPEC_LEN("hh"); else if (h) SPEC_LEN("h"); spec[si] = hconv; spec[si+1] = 0; int32_t v = (int32_t)win_rd32(p); p += 4; EMIT_VAL(v, spec); }
            continue;
        }
        if (hconv == 'u' || hconv == 'o' || hconv == 'x' || hconv == 'X') {
            if (is64) { SPEC_LEN("ll"); spec[si] = hconv; spec[si+1] = 0; uint64_t v = win_rd64(p); p += 8; EMIT_VAL(v, spec); }
            else { if (hh) SPEC_LEN("hh"); else if (h) SPEC_LEN("h"); spec[si] = hconv; spec[si+1] = 0; uint32_t v = win_rd32(p); p += 4; EMIT_VAL(v, spec); }
            continue;
        }
        if (hconv == 'f' || hconv == 'F' || hconv == 'e' || hconv == 'E' || hconv == 'g' || hconv == 'G' ||
            hconv == 'a' || hconv == 'A') {
            spec[si] = hconv; spec[si+1] = 0; double v; uint64_t bits = win_rd64(p); p += 8; memcpy(&v, &bits, 8);
            EMIT_VAL(v, spec); continue;
        }
        if (hconv == 'c') {
            uint32_t v = win_rd32(p); p += 4;
            if (is_long || conv == 'C') {
                uint32_t cp = v & 0xFFFF;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    uint32_t lo = win_rd32(p) & 0xFFFF; p += 4;
                    if (lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                char u8[8]; int ul = win_utf8_put(u8, 8, cp); u8[ul] = 0;
                spec[si] = 's'; spec[si+1] = 0; EMIT_VAL(u8, spec);
            } else {
                spec[si] = 'c'; spec[si+1] = 0; EMIT_VAL((int)v, spec);
            }
            continue;
        }
        if (hconv == 's') {
            uint32_t v = win_rd32(p); p += 4;
            if (is_long || conv == 'S') {
                char *u8 = win_u16_to_u8(v);
                spec[si] = 's'; spec[si+1] = 0;
                if (u8) { EMIT_VAL(u8, spec); free(u8); }
                else { EMIT_VAL("(null)", spec); }
            } else {
                spec[si] = 's'; spec[si+1] = 0;
                EMIT_VAL(v ? (const char *)(uintptr_t)(uint32_t)v : "(null)", spec);
            }
            continue;
        }
        if (hconv == 'p') {
            uint32_t v = win_rd32(p); p += 4;
            si = 0; spec[si++] = '%';
            for (int i = 0; i < nflags; i++) spec[si++] = flags[i];
            if (has_w) si += snprintf(spec + si, sizeof spec - si, "%ld", width);
            else { spec[si++] = '0'; spec[si++] = '8'; }
            spec[si++] = 'X'; spec[si] = 0;
            EMIT_VAL((unsigned)v, spec); continue;
        }
        if (hconv == 'n') {
            uint32_t v = win_rd32(p); p += 4;
            if (v) { uint32_t nv = (uint32_t)pos; memcpy((void *)(uintptr_t)(uint32_t)v, &nv, 4); }
            continue;
        }
        /* unknown: copy the literal conversion text, consume one slot */
        (void)win_rd32(p); p += 4;
        for (const char *q = start; q < f; q++) {
            if (cap > 0 && pos < (size_t)cap - 1) out[fill++] = *q;
            pos++;
        }
#undef SPEC_LEN
#undef EMIT_VAL
    }
    if (cap > 0) out[pos < (size_t)cap ? pos : (size_t)cap - 1] = 0;
    return (int32_t)pos;
}

/* Games append with sprintf(buf, "%s%s", buf, more), and MSVC's printf writes in the same order as it reads, so that is fine there.
 * Format into a buffer of our own first. */
static int32_t vformat_tmp(const char *fmt, uint32_t ap, char *tmp, uint32_t cap, char **r) {
    int32_t n = vformat_raw(tmp, cap, fmt, ap);
    *r = tmp;
    if (n >= (int32_t)cap && (*r = malloc((size_t)n + 1))) vformat_raw(*r, (uint32_t)n + 1, fmt, ap);
    else if (!*r) { *r = tmp; n = (int32_t)cap - 1; }
    return n;
}
int32_t w32_vformat(char *out, uint32_t cap, const char *fmt, uint32_t ap) {
    char tmp[2048], *r;
    if (!out || !cap) return vformat_raw(NULL, 0, fmt, ap);
    int32_t n = vformat_tmp(fmt, ap, tmp, sizeof tmp, &r), k = (uint32_t)n < cap ? n : (int32_t)cap - 1;
    memcpy(out, r, (size_t)k); out[k] = 0;
    if (r != tmp) free(r);
    return n;
}
/* _snprintf, _vsnprintf (and vsnprintf before the UCRT): no terminator when the text fills the buffer, -1 when it does not fit */
int32_t w32_vsnformat(char *out, uint32_t cap, const char *fmt, uint32_t ap) {
    char tmp[2048], *r;
    if (!out || !cap) return out ? -1 : vformat_raw(NULL, 0, fmt, ap);
    int32_t n = vformat_tmp(fmt, ap, tmp, sizeof tmp, &r);
    memcpy(out, r, (uint32_t)n < cap ? (size_t)n + 1 : cap);
    if (r != tmp) free(r);
    return (uint32_t)n <= cap ? n : -1;
}

/* thiscall helper: MSVC passes `this` in ecx */
int32_t w32_container_base12_ctor(void) {
    uint32_t self = ecx;
    if (self) *(uint32_t *)(uintptr_t)self = 0;   /* _Myproxy = NULL */
    return (int32_t)self;
}

/* ------------------------------------------------------------------ setjmp/longjmp of a CRT that is a shim
 * lift_pe.py starts a continuation function after every call to an imported _setjmp3. That function takes a host setjmp in its own C
 * frame, keyed by the guest env pointer, so _setjmp3 only has to fill the guest env the way MSVC does; w32_guest_longjmp reads it back. */
extern __thread volatile uint32_t __fs_base;
void w32_guest_longjmp(uint32_t env, uint32_t val);
int32_t w32_setjmp3(uint32_t env, int32_t count) {
    uint32_t *f = (uint32_t *)(uintptr_t)env;
    (void)count;
    f[0] = ebp; f[1] = ebx; f[2] = edi; f[3] = esi;
    f[4] = esp;                                      /* still at the return slot; longjmp continues at esp + 4 */
    f[5] = *(uint32_t *)(uintptr_t)esp;
    f[6] = __fs_base ? *(uint32_t *)(uintptr_t)__fs_base : 0xFFFFFFFFu;
    f[7] = 0xFFFFFFFFu; f[8] = 0x56433230u; f[9] = 0;     /* try level, 'VC20', no unwind function */
    return 0;
}
int32_t w32_longjmp(uint32_t env, int32_t val) { w32_guest_longjmp(env, (uint32_t)val); return 0; }

/* ------------------------------------------------------------------ filesystem (_stat64 family, paths) */
static void stat_common(uint32_t out, const char *hp, int is64) {
    struct stat st;
    int rc = stat(hp, &st);
    if (rc != 0) { *w32_errno_cell() = errno ? errno : 2; }
    if (!out) return;
    uint8_t *p = (uint8_t *)(uintptr_t)out;
    memset(p, 0, 56);
    if (rc != 0) return;
    *(uint32_t *)(p + 0) = (uint32_t)st.st_dev;
    *(uint16_t *)(p + 4) = (uint16_t)st.st_ino;
    uint16_t mode = 0;
    if (S_ISDIR(st.st_mode)) mode |= 0x10 | 0x40000000u; /* _S_IFDIR */
    else mode |= 0x8000;                                  /* _S_IFREG */
    if (st.st_mode & S_IRUSR) mode |= 0x100;
    if (st.st_mode & S_IWUSR) mode |= 0x80;
    if (st.st_mode & S_IXUSR) mode |= 0x40;
    if (st.st_mode & S_IRGRP) mode |= 0x20;
    if (st.st_mode & S_IWGRP) mode |= 0x10;
    if (st.st_mode & S_IXGRP) mode |= 0x08;
    if (st.st_mode & S_IROTH) mode |= 0x04;
    if (st.st_mode & S_IWOTH) mode |= 0x02;
    if (st.st_mode & S_IXOTH) mode |= 0x01;
    *(uint16_t *)(p + 6) = mode;
    *(int16_t *)(p + 8) = (int16_t)st.st_nlink;
    *(int16_t *)(p + 10) = 0;
    *(int16_t *)(p + 12) = 0;
    *(uint32_t *)(p + 16) = (uint32_t)st.st_rdev;
    if (is64) *(int64_t *)(p + 24) = (int64_t)st.st_size;
    else *(int32_t *)(p + 24) = (int32_t)st.st_size;
    *(int64_t *)(p + 32) = (int64_t)st.st_atime;
    *(int64_t *)(p + 40) = (int64_t)st.st_mtime;
    *(int64_t *)(p + 48) = (int64_t)st.st_ctime;
}
int32_t w32_stat64_rc(uint32_t path, uint32_t out);
int32_t w32_stat64i32(uint32_t path, uint32_t out) {
    char hp[1024];
    struct stat st;
    if (!path) return -1;
    w32_path_a(path, hp, sizeof hp);
    if (stat(hp, &st) != 0) { *w32_errno_cell() = errno ? errno : 2; return -1; }
    stat_common(out, hp, 0);
    return 0;
}
int32_t w32_fscanf_g(uint32_t g, uint32_t fmt, uint32_t ap) {
    FILE *f = w32_file(g);
    if (!f) return -1;
    char buf[4096];
    if (!fgets(buf, sizeof buf, f)) return -1;
    return w32_sscanf((uint32_t)(uintptr_t)buf, fmt, ap);
}
static uint32_t w32_c_locale_str;
uint32_t w32_setlocale(int32_t cat, uint32_t loc) {
    (void)cat; (void)loc;
    if (!w32_c_locale_str) { w32_c_locale_str = w32_guest_alloc(4); memcpy((void *)(uintptr_t)w32_c_locale_str, "C", 2); }
    return w32_c_locale_str;
}
int32_t w32_stat64_rc(uint32_t path, uint32_t out) {
    char hp[1024];
    struct stat st;
    if (!path) return -1;
    w32_path_a(path, hp, sizeof hp);
    if (stat(hp, &st) != 0) { *w32_errno_cell() = errno ? errno : 2; return -1; }
    stat_common(out, hp, 1);
    return 0;
}
int32_t w32_fs_remove(uint32_t path) {
    char hp[1024];
    if (!path) return -1;
    w32_path_a(path, hp, sizeof hp);
    return remove(hp);
}
int32_t w32_fs_rename(uint32_t a, uint32_t b) {
    char ha[1024], hb[1024];
    if (!a || !b) return -1;
    w32_path_a(a, ha, sizeof ha);
    w32_path_a(b, hb, sizeof hb);
    return rename(ha, hb) == 0 ? 0 : -1;
}
int32_t w32_fs_mkdir(uint32_t path) {
    char hp[1024];
    if (!path) return -1;
    w32_path_a(path, hp, sizeof hp);
    return mkdir(hp, 0755) == 0 ? 0 : -1;
}
int32_t w32_fs_chmod(uint32_t path, int32_t mode) {
    char hp[1024];
    (void)mode;
    if (!path) return -1;
    w32_path_a(path, hp, sizeof hp);
    (void)hp;
    return 0;
}
uint32_t w32_getcwd(uint32_t buf, int32_t size) {
    uint32_t n = size > 0 ? (uint32_t)size : 260;
    if (!buf) buf = w32_crt_malloc(n);
    if (!buf) return 0;
    const char *dir = "C:\\" W32_GAME_DIR;          /* the guest's own folder: never the host path */
    if (strlen(dir) + 1 > n) { *w32_errno_cell() = ERANGE; return 0; }
    strcpy((char *)(uintptr_t)buf, dir);
    return buf;
}

/* ------------------------------------------------------------------ 64-bit strtol/atoi */
static void set_edx_hi(uint64_t v) { edx = (uint32_t)(v >> 32); }
int32_t w32_strtol32(uint32_t s, uint32_t endp, int32_t base) {
    const char *str = s ? (const char *)(uintptr_t)s : "";
    char *e = NULL;
    long v = strtol(str, &e, (int)base);
    if (endp) *(uint32_t *)(uintptr_t)endp = e ? (uint32_t)((uintptr_t)e) : s;
    return (int32_t)v;
}
int32_t w32_strtoul32(uint32_t s, uint32_t endp, int32_t base) {
    const char *str = s ? (const char *)(uintptr_t)s : "";
    char *e = NULL;
    unsigned long v = strtoul(str, &e, (int)base);
    if (endp) *(uint32_t *)(uintptr_t)endp = e ? (uint32_t)((uintptr_t)e) : s;
    return (int32_t)(uint32_t)v;
}
int32_t w32_strtoi64(uint32_t s, uint32_t endp, int32_t base) {
    const char *str = s ? (const char *)(uintptr_t)s : "";
    char *e = NULL;
    long long v = strtoll(str, &e, (int)base);
    if (endp) *(uint32_t *)(uintptr_t)endp = e ? (uint32_t)((uintptr_t)e) : s;
    set_edx_hi((uint64_t)v);
    return (int32_t)(uint32_t)v;
}
int32_t w32_strtoui64(uint32_t s, uint32_t endp, int32_t base) {
    const char *str = s ? (const char *)(uintptr_t)s : "";
    char *e = NULL;
    unsigned long long v = strtoull(str, &e, (int)base);
    if (endp) *(uint32_t *)(uintptr_t)endp = e ? (uint32_t)((uintptr_t)e) : s;
    set_edx_hi((uint64_t)v);
    return (int32_t)(uint32_t)v;
}
int32_t w32_atoi64(uint32_t s) {
    const char *str = s ? (const char *)(uintptr_t)s : "";
    long long v = strtoll(str, NULL, 10);
    set_edx_hi((uint64_t)v);
    return (int32_t)(uint32_t)v;
}
int32_t w32_strtod_g(uint32_t s, uint32_t endp) {
    const char *str = s ? (const char *)(uintptr_t)s : "";
    char *e = NULL;
    double d = strtod(str, &e);
    if (endp) *(uint32_t *)(uintptr_t)endp = e ? (uint32_t)((uintptr_t)e) : s;
    w32_x87_push(d);
    return 0;
}
int32_t w32_atof_g(uint32_t s) {
    const char *str = s ? (const char *)(uintptr_t)s : "";
    w32_x87_push(atof(str));
    return 0;
}
int32_t w32_difftime64(int32_t alo, int32_t ahi, int32_t blo, int32_t bhi) {
    int64_t a = ((int64_t)(uint32_t)ahi << 32) | (uint32_t)alo;
    int64_t b = ((int64_t)(uint32_t)bhi << 32) | (uint32_t)blo;
    double d = difftime((time_t)a, (time_t)b);
    w32_x87_push(d);
    return 0;
}

/* ------------------------------------------------------------------ UTF-16 wide string helpers */
int32_t w32_wcsstr(uint32_t hs, uint32_t nd) {
    const uint16_t *h = hs ? (const uint16_t *)(uintptr_t)hs : (const uint16_t *)"";
    const uint16_t *n = nd ? (const uint16_t *)(uintptr_t)nd : (const uint16_t *)"";
    if (!*n) return hs;
    for (; *h; h++) {
        const uint16_t *a = h, *b = n;
        while (*a && *b && *a == *b) { a++; b++; }
        if (!*b) return (int32_t)(uint32_t)((uintptr_t)h);
    }
    return 0;
}
uint32_t w32_wcsncpy(uint32_t dst, uint32_t src, uint32_t n) {
    uint16_t *d = dst ? (uint16_t *)(uintptr_t)dst : NULL;
    const uint16_t *s = src ? (const uint16_t *)(uintptr_t)src : (const uint16_t *)"";
    if (!d) return 0;
    uint32_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return dst;
}
uint32_t w32_wcscspn(uint32_t s, uint32_t rej) {
    const uint16_t *a = s ? (const uint16_t *)(uintptr_t)s : (const uint16_t *)"";
    const uint16_t *r = rej ? (const uint16_t *)(uintptr_t)rej : (const uint16_t *)"";
    uint32_t n = 0;
    for (; a[n]; n++) {
        int hit = 0;
        for (const uint16_t *q = r; *q; q++) if (*q == a[n]) { hit = 1; break; }
        if (hit) break;
    }
    return n;
}
int32_t w32_towlower(int32_t c) { if (c >= 'A' && c <= 'Z') return c + 32; return c; }
int32_t w32_towupper(int32_t c) { if (c >= 'a' && c <= 'z') return c - 32; return c; }

/* ------------------------------------------------------------------ sscanf over guest stack varargs */
static uint32_t ssf_next(uint32_t *ap) { uint32_t v = win_rd32(*ap); *ap += 4; return v; }
int32_t w32_sscanf(uint32_t src, uint32_t fmtp, uint32_t ap) {
    const char *s = src ? (const char *)(uintptr_t)src : "";
    const char *f = fmtp ? (const char *)(uintptr_t)fmtp : "";
    if (!f) return 0;
    int assigned = 0;
    while (*f) {
        if (isspace((unsigned char)*f)) { while (isspace((unsigned char)*s)) s++; while (isspace((unsigned char)*f)) f++; continue; }
        if (*f != '%') { if (*s != *f) break; s++; f++; continue; }
        f++;
        if (*f == '%') { if (*s != '%') break; s++; f++; continue; }
        int suppress = 0;
        if (*f == '*') { suppress = 1; f++; }
        int width = 0;
        while (*f >= '0' && *f <= '9') { width = width * 10 + (*f - '0'); f++; }
        int is64 = 0, is_long = 0, hh = 0, h = 0;
        if (*f == 'I' && f[1] == '6' && f[2] == '4') { is64 = 1; f += 3; }
        else if (*f == 'I' && f[1] == '3' && f[2] == '2') { f += 3; }
        else if (*f == 'l' && f[1] == 'l') { is64 = 1; f += 2; }
        else if (*f == 'l') { is_long = 1; f++; }
        else if (*f == 'h' && f[1] == 'h') { hh = 1; f += 2; }
        else if (*f == 'h') { h = 1; f++; }
        else if (*f == 'L') { f++; }
        char c = *f ? *f++ : 0;
        if (!c) break;
        if (c == 'n') {
            if (!suppress) { uint32_t p = ssf_next(&ap); if (p) *(int32_t *)(uintptr_t)p = (int32_t)(s - (const char *)(uintptr_t)src); }
            continue;
        }
        if (c != 'c' && c != '[') while (isspace((unsigned char)*s)) s++;
        if (c == 'd' || c == 'i' || c == 'u' || c == 'x' || c == 'X' || c == 'o') {
            int base = (c == 'd' || c == 'u') ? 10 : (c == 'i') ? 0 : (c == 'o') ? 8 : 16;
            char *e = NULL;
            unsigned long long v = strtoull(s, &e, base);
            if (e == s) break;
            s = e;
            if (!suppress) {
                assigned++;
                uint32_t p = ssf_next(&ap);
                if (p) {
                    if (is64) { *(uint32_t *)(uintptr_t)p = (uint32_t)v; *(uint32_t *)(uintptr_t)(p + 4) = (uint32_t)(v >> 32); }
                    else if (hh) *(uint8_t *)(uintptr_t)p = (uint8_t)v;
                    else if (h) *(uint16_t *)(uintptr_t)p = (uint16_t)v;
                    else *(uint32_t *)(uintptr_t)p = (uint32_t)v;
                }
            }
            continue;
        }
        if (c == 'f' || c == 'F' || c == 'e' || c == 'E' || c == 'g' || c == 'G') {
            char *e = NULL;
            double v = strtod(s, &e);
            if (e == s) break;
            s = e;
            if (!suppress) {
                assigned++;
                uint32_t p = ssf_next(&ap);
                if (p) {
                    if (is_long || is64) { memcpy((void *)(uintptr_t)p, &v, 8); }
                    else { float fv = (float)v; memcpy((void *)(uintptr_t)p, &fv, 4); }
                }
            }
            continue;
        }
        if (c == 's') {
            int n = 0;
            int lim = width ? width : 0x7fffffff;
            uint32_t p = suppress ? 0 : ssf_next(&ap);
            while (*s && !isspace((unsigned char)*s) && n < lim) { if (p) ((char *)(uintptr_t)p)[n] = *s; s++; n++; }
            if (n == 0 && !*s) break;
            if (p) ((char *)(uintptr_t)p)[n] = 0;
            if (!suppress) assigned++;
            continue;
        }
        if (c == 'c') {
            int n = width ? width : 1;
            uint32_t p = suppress ? 0 : ssf_next(&ap);
            int k = 0;
            for (; k < n && *s; k++) { if (p) ((char *)(uintptr_t)p)[k] = *s; s++; }
            if (k < n) break;
            if (!suppress) assigned++;
            continue;
        }
        if (c == '[') {
            int neg = 0;
            if (*f == '^') { neg = 1; f++; }
            const char *set = f;
            if (*f == ']') f++;
            while (*f && *f != ']') f++;
            size_t sl = (size_t)(f - set);
            if (*f == ']') f++;
            uint32_t p = suppress ? 0 : ssf_next(&ap);
            int n = 0, lim = width ? width : 0x7fffffff;
            while (*s && n < lim) {
                int hit = 0;
                for (size_t i = 0; i < sl; i++) if (*s == set[i]) { hit = 1; break; }
                if (neg) hit = !hit;
                if (!hit) break;
                if (p) ((char *)(uintptr_t)p)[n] = *s;
                s++; n++;
            }
            if (n == 0) break;
            if (p) ((char *)(uintptr_t)p)[n] = 0;
            if (!suppress) assigned++;
            continue;
        }
        break;
    }
    return assigned;
}
