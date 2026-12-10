/* shims.c - native-ABI ELF import shims + virtual SDL_DYNAMIC_API dlopen/dlsym interception. */
#include "cd_rt.h"
#include <dlfcn.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include "x86va.h"

#define WZ_SDL_DYNAPI_SENTINEL ((void *)(uintptr_t)0xdead5d12ULL)

/* ---- stat ---- */
struct x86_stat {
    uint64_t st_dev, st_ino, st_nlink;
    uint32_t st_mode, st_uid, st_gid; int32_t pad0;
    uint64_t st_rdev; int64_t st_size, st_blksize, st_blocks;
    int64_t st_atime_s, st_atime_ns, st_mtime_s, st_mtime_ns, st_ctime_s, st_ctime_ns;
    int64_t reserved[3];
};
_Static_assert(sizeof(struct x86_stat) == 144, "x86-64 struct stat is 144 bytes");

void cd_stat_to_x86(const struct stat *s, void *out) {
    struct x86_stat x; memset(&x, 0, sizeof x);
    x.st_dev = (uint64_t)s->st_dev; x.st_ino = (uint64_t)s->st_ino; x.st_nlink = (uint64_t)s->st_nlink;
    x.st_mode = (uint32_t)s->st_mode; x.st_uid = (uint32_t)s->st_uid; x.st_gid = (uint32_t)s->st_gid;
    x.st_rdev = (uint64_t)s->st_rdev; x.st_size = (int64_t)s->st_size; x.st_blksize = (int64_t)s->st_blksize;
    x.st_blocks = (int64_t)s->st_blocks;
    x.st_atime_s = (int64_t)s->st_atim.tv_sec; x.st_atime_ns = (int64_t)s->st_atim.tv_nsec;
    x.st_mtime_s = (int64_t)s->st_mtim.tv_sec; x.st_mtime_ns = (int64_t)s->st_mtim.tv_nsec;
    x.st_ctime_s = (int64_t)s->st_ctim.tv_sec; x.st_ctime_ns = (int64_t)s->st_ctim.tv_nsec;
    memcpy(out, &x, sizeof x);
}
static int x86_stat_shim(const char *path, void *x86buf) {
    struct stat s; int r = stat(path, &s); if (r == 0) cd_stat_to_x86(&s, x86buf); return r;
}
static int x86_lstat_shim(const char *path, void *x86buf) {
    struct stat s; int r = lstat(path, &s); if (r == 0) cd_stat_to_x86(&s, x86buf); return r;
}
static int x86_fstat_shim(int fd, void *x86buf) {
    struct stat s; int r = fstat(fd, &s); if (r == 0) cd_stat_to_x86(&s, x86buf); return r;
}
static int x86_fstatat_shim(int dirfd, const char *path, void *x86buf, int flags) {
    struct stat s; int r = fstatat(dirfd, path, &s, flags); if (r == 0) cd_stat_to_x86(&s, x86buf); return r;
}
static int x86_stat64(const char *p, void *b) { return x86_stat_shim(p, b); }
static int x86_lstat64(const char *p, void *b) { return x86_lstat_shim(p, b); }
static int x86_fstat64(int fd, void *b) { return x86_fstat_shim(fd, b); }

/* ---- ctype / errno / stack / assert ---- */
const unsigned short **cd_compat_ctype_b_loc(void);
const int32_t **cd_compat_ctype_tolower_loc(void);
const int32_t **cd_compat_ctype_toupper_loc(void);
#ifndef __BIONIC__
#include <ctype.h>
#endif
static int use_compat_ctype(void) {
#ifdef __BIONIC__
    return 1;
#else
    static int v = -1; if (v < 0) v = cd_env_on("RECOMP_CTYPE_COMPAT"); return v;
#endif
}
static const void *x86___ctype_b_loc(void) {
#ifdef __BIONIC__
    (void)use_compat_ctype();
    return (const void *)cd_compat_ctype_b_loc();
#else
    return use_compat_ctype() ? (const void *)cd_compat_ctype_b_loc() : (const void *)__ctype_b_loc();
#endif
}
static const void *x86___ctype_tolower_loc(void) {
#ifdef __BIONIC__
    return (const void *)cd_compat_ctype_tolower_loc();
#else
    return use_compat_ctype() ? (const void *)cd_compat_ctype_tolower_loc() : (const void *)__ctype_tolower_loc();
#endif
}
static const void *x86___ctype_toupper_loc(void) {
#ifdef __BIONIC__
    return (const void *)cd_compat_ctype_toupper_loc();
#else
    return use_compat_ctype() ? (const void *)cd_compat_ctype_toupper_loc() : (const void *)__ctype_toupper_loc();
#endif
}
static int *x86___errno_location(void) { return &errno; }

static __attribute__((noreturn)) void x86___stack_chk_fail(void) {
    cd_gil_enter();
    uint64_t ra = *(const uint64_t *)(uintptr_t)rsp;
    cd_fatal("*** stack smashing detected *** (__stack_chk_fail from x86 0x%llx, lifted pc 0x%llx)",
             (unsigned long long)ra, (unsigned long long)_asm_program_counter);
}
static __attribute__((noreturn)) void x86___assert_fail(const char *expr, const char *file, unsigned int line, const char *func) {
    cd_fatal("assertion failed: %s:%u: %s: %s", file ? file : "?", line, func ? func : "?", expr ? expr : "?");
}

/* ---- open / ioctl / system / exit ---- */
int cd_xlate_oflags(int f) {
    int out = f & ~(0x10000 | 0x20000 | 0x4000 | 0x8000);
    if (f & 0x10000) out |= O_DIRECTORY;
    if (f & 0x20000) out |= O_NOFOLLOW;
    if (f & 0x4000)  out |= O_DIRECT;
    if (f & 0x8000)  out |= O_LARGEFILE;
    return out;
}
static int x86_open(const char *path, int flags, unsigned mode) { return open(path, cd_xlate_oflags(flags), mode); }
static int x86_open64(const char *path, int flags, unsigned mode) { return open(path, cd_xlate_oflags(flags), mode); }
static int x86_openat(int dfd, const char *path, int flags, unsigned mode) { return openat(dfd, path, cd_xlate_oflags(flags), mode); }
static int x86_ioctl(int fd, unsigned long req, void *arg) { return ioctl(fd, req, arg); }
static int x86_system(const char *cmd) {
    if (!cmd) return 0;
    cd_log("system(\"%s\") refused", cmd);
    errno = ENOSYS;
    return -1;
}
static __attribute__((noreturn)) void x86_exit_shim(int status) { cd_exit(status); }
static __attribute__((noreturn)) void x86__exit_shim(int status) { fflush(NULL); _exit(status); }
static __attribute__((noreturn)) void x86__Exit_shim(int status) { fflush(NULL); _exit(status); }
static __attribute__((noreturn)) void x86_abort_shim(void) {
    cd_log("abort() from x86 pc 0x%llx", (unsigned long long)_asm_program_counter);
    abort();
}

/* ---- va_list forwarding shims (R15) ---- */
int x86___vfprintf_chk(FILE *fp, int flag, const char *fmt, struct x86_va_list *ap);
int x86___vsnprintf_chk(char *s, size_t maxlen, int flag, size_t slen, const char *fmt, struct x86_va_list *ap);
static int x86_vsnprintf(char *s, size_t n, const char *fmt, struct x86_va_list *ap) { return cd_x86_vsnprintf(s, n, fmt, ap); }
static int x86_vsprintf(char *s, const char *fmt, struct x86_va_list *ap) { return cd_x86_vsnprintf(s, (size_t)1 << 30, fmt, ap); }
static int x86_vfprintf(FILE *fp, const char *fmt, struct x86_va_list *ap) { return cd_x86_vfprintf(fp, fmt, ap); }
static int x86___isoc99_vsscanf(const char *str, const char *fmt, struct x86_va_list *ap) { return cd_x86_vsscanf(str, fmt, ap); }

/* ---- syscall (x86-64 numbers -> host aarch64 Linux) ---- */
static long x86_syscall(long nr, long a, long b, long c, long d, long e, long f) {
    switch (nr) {
    case 202: return syscall(SYS_futex, a, b, c, d, e, f);
    case 186: return syscall(SYS_gettid);
    case 318: return syscall(SYS_getrandom, a, b, c);
    case 39:  return syscall(SYS_getpid);
    case 228: return syscall(SYS_clock_gettime, a, b);
    case 24:  return syscall(SYS_sched_yield);
    default:  cd_fatal("syscall(%ld): x86-64 syscall number not translated", nr);
    }
}

/* ---- qsort & scandir (x86 compar/filter callbacks) ---- */
static __thread uint64_t g_qsort_stack[16];
static __thread int g_qsort_sp;
static int x86_qsort_tramp(const void *a, const void *b) {
    uint64_t fn = g_qsort_stack[g_qsort_sp - 1];
    return (int)(int32_t)cd_x86_call2(fn, (uint64_t)(uintptr_t)a, (uint64_t)(uintptr_t)b);
}
static void x86_qsort(void *base, size_t nmemb, size_t size, uint64_t compar) {
    if (!CD_IN_TEXT(compar)) { qsort(base, nmemb, size, (int (*)(const void *, const void *))(uintptr_t)compar); return; }
    if (g_qsort_sp >= 16) cd_fatal("x86_qsort recursion depth > 16");
    g_qsort_stack[g_qsort_sp++] = compar;
    qsort(base, nmemb, size, x86_qsort_tramp);
    g_qsort_sp--;
}

static __thread uint64_t g_scandir_filter;
static __thread uint64_t g_scandir_compar;
static int x86_scandir_filter_tramp(const struct dirent *d) {
    return (int)(int32_t)cd_x86_call1(g_scandir_filter, (uint64_t)(uintptr_t)d);
}
static int x86_scandir_compar_tramp(const struct dirent **a, const struct dirent **b) {
    return (int)(int32_t)cd_x86_call2(g_scandir_compar, (uint64_t)(uintptr_t)a, (uint64_t)(uintptr_t)b);
}
static int x86_scandir(const char *dirp, struct dirent ***namelist, uint64_t filter, uint64_t compar) {
    int (*nf)(const struct dirent *) = 0;
    int (*nc)(const struct dirent **, const struct dirent **) = 0;
    uint64_t prev_f = g_scandir_filter, prev_c = g_scandir_compar;
    if (filter) {
        if (CD_IN_TEXT(filter)) { g_scandir_filter = filter; nf = x86_scandir_filter_tramp; }
        else nf = (int (*)(const struct dirent *))(uintptr_t)filter;
    }
    if (compar) {
        if (CD_IN_TEXT(compar)) { g_scandir_compar = compar; nc = x86_scandir_compar_tramp; }
        else nc = (int (*)(const struct dirent **, const struct dirent **))(uintptr_t)compar;
    }
    int r = scandir(dirp, namelist, nf, nc);
    g_scandir_filter = prev_f;
    g_scandir_compar = prev_c;
    return r;
}

/* ---- signal / sigaction (shadow x86 code handlers; preserve debug.c crash handler) ---- */
#define WZ_MAX_SIG 65
struct wz_sigact_raw { unsigned char bytes[152]; };
static struct wz_sigact_raw g_sig_shadow[WZ_MAX_SIG];
static uint8_t g_sig_has[WZ_MAX_SIG];
static pthread_mutex_t g_sig_lock = PTHREAD_MUTEX_INITIALIZER;

static int is_fatal_debug_sig(int sig) {
    return sig == SIGSEGV || sig == SIGBUS || sig == SIGILL || sig == SIGFPE || sig == SIGTRAP || sig == SIGABRT;
}

static int x86_sigaction(int sig, const void *act, void *oldact) {
    if (sig <= 0 || sig >= WZ_MAX_SIG) { errno = EINVAL; return -1; }
    pthread_mutex_lock(&g_sig_lock);
    if (oldact) {
        if (g_sig_has[sig]) {
            memcpy(oldact, &g_sig_shadow[sig], sizeof(struct wz_sigact_raw));
        } else {
            struct sigaction os;
            memset(&os, 0, sizeof os);
            if (!is_fatal_debug_sig(sig)) sigaction(sig, 0, &os);
            memset(oldact, 0, sizeof(struct wz_sigact_raw));
            uint64_t h = (uint64_t)(uintptr_t)os.sa_handler;
            memcpy(oldact, &h, 8);
        }
    }
    if (act) {
        memcpy(&g_sig_shadow[sig], act, sizeof(struct wz_sigact_raw));
        g_sig_has[sig] = 1;
        uint64_t h = 0;
        memcpy(&h, act, 8);
        if (h == (uint64_t)(uintptr_t)SIG_IGN || h == (uint64_t)(uintptr_t)SIG_DFL) {
            if (!is_fatal_debug_sig(sig) || cd_env_on("RECOMP_NO_FATAL")) {
                struct sigaction sa;
                memset(&sa, 0, sizeof sa);
                sa.sa_handler = (void (*)(int))(uintptr_t)h;
                int r = sigaction(sig, &sa, 0);
                if (r != 0) { pthread_mutex_unlock(&g_sig_lock); return r; }
            }
        }
    }
    pthread_mutex_unlock(&g_sig_lock);
    return 0;
}

static uint64_t x86_signal(int sig, uint64_t handler) {
    if (sig <= 0 || sig >= WZ_MAX_SIG) { errno = EINVAL; return (uint64_t)(uintptr_t)SIG_ERR; }
    struct wz_sigact_raw act, old;
    memset(&act, 0, sizeof act);
    memcpy(&act, &handler, 8);
    if (x86_sigaction(sig, &act, &old) != 0) return (uint64_t)(uintptr_t)SIG_ERR;
    uint64_t prev = 0;
    memcpy(&prev, &old, 8);
    return prev;
}

/* ---- pthread sync & TLS & thread creation (magic+canary heap shadows for x86 struct sizes) ---- */
#define WZ_MTX_MAGIC  0x4d545831u
#define WZ_COND_MAGIC 0x434e4431u
#define WZ_RW_MAGIC   0x52574c31u
#define WZ_SEM_MAGIC  0x53454d31u
#define WZ_ATTR_MAGIC 0x41545231u

struct wz_pt_hdr { uint32_t magic; int32_t kind; uint64_t check; void *real; };
_Static_assert(sizeof(struct wz_pt_hdr) <= 32, "fits inside smallest x86 sync struct (sem_t=32B)");

static pthread_mutex_t g_pt_lock = PTHREAD_MUTEX_INITIALIZER;

static inline int pt_valid(const struct wz_pt_hdr *h, uint32_t magic, const void *obj) {
    return h->magic == magic && h->check == ((uint64_t)magic ^ (uint64_t)(uintptr_t)obj) && h->real != 0;
}
static inline void pt_stamp(struct wz_pt_hdr *h, uint32_t magic, void *obj, void *real, int32_t kind) {
    h->magic = magic; h->kind = kind; h->check = (uint64_t)magic ^ (uint64_t)(uintptr_t)obj; h->real = real;
}
static inline void pt_clear(struct wz_pt_hdr *h) { memset(h, 0, sizeof *h); }

static int x86_pthread_mutexattr_init(int *attr) { *attr = PTHREAD_MUTEX_NORMAL; return 0; }
static int x86_pthread_mutexattr_destroy(int *attr) { (void)attr; return 0; }
static int x86_pthread_mutexattr_settype(int *attr, int kind) { *attr = kind; return 0; }

static int x86_pthread_mutex_init(void *m, const int *attr) {
    int kind = attr ? *attr : PTHREAD_MUTEX_NORMAL;
    pthread_mutex_t *rm = malloc(sizeof *rm);
    if (!rm) return ENOMEM;
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, kind);
    int r = pthread_mutex_init(rm, &a);
    pthread_mutexattr_destroy(&a);
    if (r != 0) { free(rm); return r; }
    pthread_mutex_lock(&g_pt_lock);
    pt_stamp((struct wz_pt_hdr *)m, WZ_MTX_MAGIC, m, rm, kind);
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}

static pthread_mutex_t *native_mutex(void *m) {
    struct wz_pt_hdr *h = (struct wz_pt_hdr *)m;
    pthread_mutex_lock(&g_pt_lock);
    if (!pt_valid(h, WZ_MTX_MAGIC, m)) {
        int xkind = 0;
        memcpy(&xkind, (const char *)m + 16, 4); /* x86-64 __data.__kind */
        int kind = (xkind == 1) ? PTHREAD_MUTEX_RECURSIVE : (xkind == 2 ? PTHREAD_MUTEX_ERRORCHECK : PTHREAD_MUTEX_NORMAL);
        pthread_mutex_t *rm = malloc(sizeof *rm);
        if (!rm) cd_fatal("out of memory allocating native pthread_mutex_t");
        pthread_mutexattr_t a;
        pthread_mutexattr_init(&a);
        pthread_mutexattr_settype(&a, kind);
        pthread_mutex_init(rm, &a);
        pthread_mutexattr_destroy(&a);
        pt_stamp(h, WZ_MTX_MAGIC, m, rm, kind);
    }
    pthread_mutex_t *rm = (pthread_mutex_t *)h->real;
    pthread_mutex_unlock(&g_pt_lock);
    return rm;
}

static int x86_pthread_mutex_destroy(void *m) {
    struct wz_pt_hdr *h = (struct wz_pt_hdr *)m;
    pthread_mutex_lock(&g_pt_lock);
    if (!pt_valid(h, WZ_MTX_MAGIC, m)) { pthread_mutex_unlock(&g_pt_lock); return 0; }
    pthread_mutex_t *rm = (pthread_mutex_t *)h->real;
    pt_clear(h);
    pthread_mutex_unlock(&g_pt_lock);
    int r = pthread_mutex_destroy(rm);
    free(rm);
    return r;
}
static int x86_pthread_mutex_lock(void *m) { return pthread_mutex_lock(native_mutex(m)); }
static int x86_pthread_mutex_trylock(void *m) { return pthread_mutex_trylock(native_mutex(m)); }
static int x86_pthread_mutex_unlock(void *m) { return pthread_mutex_unlock(native_mutex(m)); }

static int x86_pthread_cond_init(void *c, const void *attr) {
    (void)attr;
    pthread_cond_t *rc = malloc(sizeof *rc);
    if (!rc) return ENOMEM;
    int r = pthread_cond_init(rc, 0);
    if (r != 0) { free(rc); return r; }
    pthread_mutex_lock(&g_pt_lock);
    pt_stamp((struct wz_pt_hdr *)c, WZ_COND_MAGIC, c, rc, 0);
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}
static pthread_cond_t *native_cond(void *c) {
    struct wz_pt_hdr *h = (struct wz_pt_hdr *)c;
    pthread_mutex_lock(&g_pt_lock);
    if (!pt_valid(h, WZ_COND_MAGIC, c)) {
        pthread_cond_t *rc = malloc(sizeof *rc);
        if (!rc) cd_fatal("out of memory allocating native pthread_cond_t");
        pthread_cond_init(rc, 0);
        pt_stamp(h, WZ_COND_MAGIC, c, rc, 0);
    }
    pthread_cond_t *rc = (pthread_cond_t *)h->real;
    pthread_mutex_unlock(&g_pt_lock);
    return rc;
}
static int x86_pthread_cond_destroy(void *c) {
    struct wz_pt_hdr *h = (struct wz_pt_hdr *)c;
    pthread_mutex_lock(&g_pt_lock);
    if (!pt_valid(h, WZ_COND_MAGIC, c)) { pthread_mutex_unlock(&g_pt_lock); return 0; }
    pthread_cond_t *rc = (pthread_cond_t *)h->real;
    pt_clear(h);
    pthread_mutex_unlock(&g_pt_lock);
    int r = pthread_cond_destroy(rc);
    free(rc);
    return r;
}
static int x86_pthread_cond_signal(void *c) { return pthread_cond_signal(native_cond(c)); }
static int x86_pthread_cond_broadcast(void *c) { return pthread_cond_broadcast(native_cond(c)); }
static int x86_pthread_cond_wait(void *c, void *m) { return pthread_cond_wait(native_cond(c), native_mutex(m)); }
static int x86_pthread_cond_timedwait(void *c, void *m, const struct timespec *ts) {
    return pthread_cond_timedwait(native_cond(c), native_mutex(m), ts);
}
static int x86_pthread_cond_clockwait(void *c, void *m, clockid_t clk, const struct timespec *ts) {
    static int (*real_cw)(pthread_cond_t *, pthread_mutex_t *, clockid_t, const struct timespec *);
    if (!real_cw) real_cw = (int (*)(pthread_cond_t *, pthread_mutex_t *, clockid_t, const struct timespec *))dlsym(RTLD_DEFAULT, "pthread_cond_clockwait");
    if (real_cw) return real_cw(native_cond(c), native_mutex(m), clk, ts);
    return pthread_cond_timedwait(native_cond(c), native_mutex(m), ts);
}

static int x86_pthread_rwlock_init(void *rw, const void *attr) {
    (void)attr;
    pthread_rwlock_t *rr = malloc(sizeof *rr);
    if (!rr) return ENOMEM;
    int r = pthread_rwlock_init(rr, 0);
    if (r != 0) { free(rr); return r; }
    pthread_mutex_lock(&g_pt_lock);
    pt_stamp((struct wz_pt_hdr *)rw, WZ_RW_MAGIC, rw, rr, 0);
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}
static pthread_rwlock_t *native_rwlock(void *rw) {
    struct wz_pt_hdr *h = (struct wz_pt_hdr *)rw;
    pthread_mutex_lock(&g_pt_lock);
    if (!pt_valid(h, WZ_RW_MAGIC, rw)) {
        pthread_rwlock_t *rr = malloc(sizeof *rr);
        if (!rr) cd_fatal("out of memory allocating native pthread_rwlock_t");
        pthread_rwlock_init(rr, 0);
        pt_stamp(h, WZ_RW_MAGIC, rw, rr, 0);
    }
    pthread_rwlock_t *rr = (pthread_rwlock_t *)h->real;
    pthread_mutex_unlock(&g_pt_lock);
    return rr;
}
static int x86_pthread_rwlock_destroy(void *rw) {
    struct wz_pt_hdr *h = (struct wz_pt_hdr *)rw;
    pthread_mutex_lock(&g_pt_lock);
    if (!pt_valid(h, WZ_RW_MAGIC, rw)) { pthread_mutex_unlock(&g_pt_lock); return 0; }
    pthread_rwlock_t *rr = (pthread_rwlock_t *)h->real;
    pt_clear(h);
    pthread_mutex_unlock(&g_pt_lock);
    int r = pthread_rwlock_destroy(rr);
    free(rr);
    return r;
}
static int x86_pthread_rwlock_rdlock(void *rw) { return pthread_rwlock_rdlock(native_rwlock(rw)); }
static int x86_pthread_rwlock_wrlock(void *rw) { return pthread_rwlock_wrlock(native_rwlock(rw)); }
static int x86_pthread_rwlock_unlock(void *rw) { return pthread_rwlock_unlock(native_rwlock(rw)); }

static int x86_sem_init(void *s, int pshared, unsigned value) {
    sem_t *rs = malloc(sizeof *rs);
    if (!rs) { errno = ENOMEM; return -1; }
    if (sem_init(rs, pshared, value) != 0) { free(rs); return -1; }
    pthread_mutex_lock(&g_pt_lock);
    pt_stamp((struct wz_pt_hdr *)s, WZ_SEM_MAGIC, s, rs, 0);
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}
static sem_t *native_sem(void *s) {
    struct wz_pt_hdr *h = (struct wz_pt_hdr *)s;
    pthread_mutex_lock(&g_pt_lock);
    sem_t *rs = pt_valid(h, WZ_SEM_MAGIC, s) ? (sem_t *)h->real : 0;
    pthread_mutex_unlock(&g_pt_lock);
    if (!rs) cd_fatal("sem_* called on uninitialized sem_t %p", s);
    return rs;
}
static int x86_sem_destroy(void *s) {
    struct wz_pt_hdr *h = (struct wz_pt_hdr *)s;
    pthread_mutex_lock(&g_pt_lock);
    if (!pt_valid(h, WZ_SEM_MAGIC, s)) { pthread_mutex_unlock(&g_pt_lock); return 0; }
    sem_t *rs = (sem_t *)h->real;
    pt_clear(h);
    pthread_mutex_unlock(&g_pt_lock);
    int r = sem_destroy(rs);
    free(rs);
    return r;
}
static int x86_sem_wait(void *s) { return sem_wait(native_sem(s)); }
static int x86_sem_trywait(void *s) { return sem_trywait(native_sem(s)); }
static int x86_sem_timedwait(void *s, const struct timespec *ts) { return sem_timedwait(native_sem(s), ts); }
static int x86_sem_post(void *s) { return sem_post(native_sem(s)); }
static int x86_sem_getvalue(void *s, int *sval) { return sem_getvalue(native_sem(s), sval); }

struct x86_pthread_attr_shadow { uint32_t magic; int32_t detach; size_t stacksize; };
static int x86_pthread_attr_init(void *attr) {
    struct x86_pthread_attr_shadow *a = (struct x86_pthread_attr_shadow *)attr;
    a->magic = WZ_ATTR_MAGIC; a->detach = PTHREAD_CREATE_JOINABLE; a->stacksize = 0;
    return 0;
}
static int x86_pthread_attr_destroy(void *attr) {
    struct x86_pthread_attr_shadow *a = (struct x86_pthread_attr_shadow *)attr;
    a->magic = 0; return 0;
}
static int x86_pthread_attr_setdetachstate(void *attr, int d) {
    ((struct x86_pthread_attr_shadow *)attr)->detach = d; return 0;
}
static int x86_pthread_attr_setstacksize(void *attr, size_t sz) {
    ((struct x86_pthread_attr_shadow *)attr)->stacksize = sz; return 0;
}

struct wz_pt_start_arg { uint64_t fn, arg; };
static void *wz_pthread_tramp(void *p) {
    struct wz_pt_start_arg a = *(struct wz_pt_start_arg *)p;
    free(p);
    return (void *)(uintptr_t)cd_x86_call1(a.fn, a.arg);
}
static int x86_pthread_create(pthread_t *thread, const void *attr, uint64_t start_fn, uint64_t arg) {
    static int cleared_st;
    if (!cleared_st) {
        cleared_st = 1;
        for (unsigned i = 0; i < df_fixups_n; i++) {
            if (df_fixups[i].kind == DF_FIX_COPY && !strcmp(df_fixups[i].sym, "__libc_single_threaded"))
                *(volatile uint8_t *)(uintptr_t)df_fixups[i].addr = 0;
        }
    }
    struct wz_pt_start_arg *sa = malloc(sizeof *sa);
    if (!sa) return ENOMEM;
    sa->fn = start_fn; sa->arg = arg;
    pthread_attr_t ra, *rap = 0;
    if (attr) {
        const struct x86_pthread_attr_shadow *xa = (const struct x86_pthread_attr_shadow *)attr;
        if (xa->magic == WZ_ATTR_MAGIC) {
            pthread_attr_init(&ra);
            pthread_attr_setdetachstate(&ra, xa->detach);
            if (xa->stacksize) pthread_attr_setstacksize(&ra, xa->stacksize);
            rap = &ra;
        }
    }
    int r = pthread_create(thread, rap, wz_pthread_tramp, sa);
    if (rap) pthread_attr_destroy(&ra);
    if (r != 0) free(sa);
    return r;
}

static pthread_mutex_t g_once_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_once_cv   = PTHREAD_COND_INITIALIZER;
static int x86_pthread_once(int *once_control, uint64_t init_routine) {
    pthread_mutex_lock(&g_once_lock);
    while (*once_control == 1)
        pthread_cond_wait(&g_once_cv, &g_once_lock);
    if (*once_control == 0) {
        *once_control = 1;
        pthread_mutex_unlock(&g_once_lock);
        cd_x86_call(init_routine);
        pthread_mutex_lock(&g_once_lock);
        *once_control = 2;
        pthread_cond_broadcast(&g_once_cv);
    }
    pthread_mutex_unlock(&g_once_lock);
    return 0;
}

#define WZ_MAX_TLS_DTORS 64
static uint64_t g_tls_dtor_fn[WZ_MAX_TLS_DTORS];
static int g_tls_dtor_n;
static pthread_mutex_t g_tls_dtor_lock = PTHREAD_MUTEX_INITIALIZER;
#define DEF_TLS_DTOR(I) static void wz_tls_dtor_##I(void *v) { cd_x86_call1(g_tls_dtor_fn[I], (uint64_t)(uintptr_t)v); }
DEF_TLS_DTOR(0)  DEF_TLS_DTOR(1)  DEF_TLS_DTOR(2)  DEF_TLS_DTOR(3)  DEF_TLS_DTOR(4)  DEF_TLS_DTOR(5)  DEF_TLS_DTOR(6)  DEF_TLS_DTOR(7)
DEF_TLS_DTOR(8)  DEF_TLS_DTOR(9)  DEF_TLS_DTOR(10) DEF_TLS_DTOR(11) DEF_TLS_DTOR(12) DEF_TLS_DTOR(13) DEF_TLS_DTOR(14) DEF_TLS_DTOR(15)
DEF_TLS_DTOR(16) DEF_TLS_DTOR(17) DEF_TLS_DTOR(18) DEF_TLS_DTOR(19) DEF_TLS_DTOR(20) DEF_TLS_DTOR(21) DEF_TLS_DTOR(22) DEF_TLS_DTOR(23)
DEF_TLS_DTOR(24) DEF_TLS_DTOR(25) DEF_TLS_DTOR(26) DEF_TLS_DTOR(27) DEF_TLS_DTOR(28) DEF_TLS_DTOR(29) DEF_TLS_DTOR(30) DEF_TLS_DTOR(31)
DEF_TLS_DTOR(32) DEF_TLS_DTOR(33) DEF_TLS_DTOR(34) DEF_TLS_DTOR(35) DEF_TLS_DTOR(36) DEF_TLS_DTOR(37) DEF_TLS_DTOR(38) DEF_TLS_DTOR(39)
DEF_TLS_DTOR(40) DEF_TLS_DTOR(41) DEF_TLS_DTOR(42) DEF_TLS_DTOR(43) DEF_TLS_DTOR(44) DEF_TLS_DTOR(45) DEF_TLS_DTOR(46) DEF_TLS_DTOR(47)
DEF_TLS_DTOR(48) DEF_TLS_DTOR(49) DEF_TLS_DTOR(50) DEF_TLS_DTOR(51) DEF_TLS_DTOR(52) DEF_TLS_DTOR(53) DEF_TLS_DTOR(54) DEF_TLS_DTOR(55)
DEF_TLS_DTOR(56) DEF_TLS_DTOR(57) DEF_TLS_DTOR(58) DEF_TLS_DTOR(59) DEF_TLS_DTOR(60) DEF_TLS_DTOR(61) DEF_TLS_DTOR(62) DEF_TLS_DTOR(63)
static void (*const wz_tls_dtors[WZ_MAX_TLS_DTORS])(void *) = {
    wz_tls_dtor_0,  wz_tls_dtor_1,  wz_tls_dtor_2,  wz_tls_dtor_3,  wz_tls_dtor_4,  wz_tls_dtor_5,  wz_tls_dtor_6,  wz_tls_dtor_7,
    wz_tls_dtor_8,  wz_tls_dtor_9,  wz_tls_dtor_10, wz_tls_dtor_11, wz_tls_dtor_12, wz_tls_dtor_13, wz_tls_dtor_14, wz_tls_dtor_15,
    wz_tls_dtor_16, wz_tls_dtor_17, wz_tls_dtor_18, wz_tls_dtor_19, wz_tls_dtor_20, wz_tls_dtor_21, wz_tls_dtor_22, wz_tls_dtor_23,
    wz_tls_dtor_24, wz_tls_dtor_25, wz_tls_dtor_26, wz_tls_dtor_27, wz_tls_dtor_28, wz_tls_dtor_29, wz_tls_dtor_30, wz_tls_dtor_31,
    wz_tls_dtor_32, wz_tls_dtor_33, wz_tls_dtor_34, wz_tls_dtor_35, wz_tls_dtor_36, wz_tls_dtor_37, wz_tls_dtor_38, wz_tls_dtor_39,
    wz_tls_dtor_40, wz_tls_dtor_41, wz_tls_dtor_42, wz_tls_dtor_43, wz_tls_dtor_44, wz_tls_dtor_45, wz_tls_dtor_46, wz_tls_dtor_47,
    wz_tls_dtor_48, wz_tls_dtor_49, wz_tls_dtor_50, wz_tls_dtor_51, wz_tls_dtor_52, wz_tls_dtor_53, wz_tls_dtor_54, wz_tls_dtor_55,
    wz_tls_dtor_56, wz_tls_dtor_57, wz_tls_dtor_58, wz_tls_dtor_59, wz_tls_dtor_60, wz_tls_dtor_61, wz_tls_dtor_62, wz_tls_dtor_63,
};
static int x86_pthread_key_create(pthread_key_t *key, uint64_t dtor) {
    if (!dtor || !CD_IN_TEXT(dtor)) return pthread_key_create(key, (void (*)(void *))(uintptr_t)dtor);
    pthread_mutex_lock(&g_tls_dtor_lock);
    if (g_tls_dtor_n >= WZ_MAX_TLS_DTORS) {
        pthread_mutex_unlock(&g_tls_dtor_lock);
        cd_fatal("pthread_key_create exceeded %d x86 destructors", WZ_MAX_TLS_DTORS);
    }
    int idx = g_tls_dtor_n++;
    g_tls_dtor_fn[idx] = dtor;
    pthread_mutex_unlock(&g_tls_dtor_lock);
    return pthread_key_create(key, wz_tls_dtors[idx]);
}

struct df_override { const char *name; void *fn; };
const struct df_override df_shim_overrides[] = {
    {"stat", x86_stat_shim}, {"lstat", x86_lstat_shim}, {"fstat", x86_fstat_shim}, {"fstatat", x86_fstatat_shim},
    {"stat64", x86_stat64}, {"lstat64", x86_lstat64}, {"fstat64", x86_fstat64},
    {"__ctype_b_loc", x86___ctype_b_loc}, {"__ctype_tolower_loc", x86___ctype_tolower_loc},
    {"__ctype_toupper_loc", x86___ctype_toupper_loc}, {"__errno_location", x86___errno_location},
    {"__stack_chk_fail", x86___stack_chk_fail}, {"__assert_fail", x86___assert_fail},
    {"open", x86_open}, {"open64", x86_open64}, {"openat", x86_openat}, {"ioctl", x86_ioctl},
    {"system", x86_system}, {"exit", x86_exit_shim}, {"_exit", x86__exit_shim}, {"_Exit", x86__Exit_shim},
    {"abort", x86_abort_shim},
    {"__vsnprintf_chk", x86___vsnprintf_chk}, {"__vfprintf_chk", x86___vfprintf_chk},
    {"vsnprintf", x86_vsnprintf}, {"vsprintf", x86_vsprintf}, {"vfprintf", x86_vfprintf},
    {"__isoc99_vsscanf", x86___isoc99_vsscanf},
    {"syscall", x86_syscall}, {"qsort", x86_qsort}, {"scandir", x86_scandir},
    {"sigaction", x86_sigaction}, {"signal", x86_signal},
    {"pthread_mutexattr_init", x86_pthread_mutexattr_init},
    {"pthread_mutexattr_destroy", x86_pthread_mutexattr_destroy},
    {"pthread_mutexattr_settype", x86_pthread_mutexattr_settype},
    {"pthread_mutex_init", x86_pthread_mutex_init},
    {"pthread_mutex_destroy", x86_pthread_mutex_destroy},
    {"pthread_mutex_lock", x86_pthread_mutex_lock},
    {"pthread_mutex_trylock", x86_pthread_mutex_trylock},
    {"pthread_mutex_unlock", x86_pthread_mutex_unlock},
    {"pthread_cond_init", x86_pthread_cond_init},
    {"pthread_cond_destroy", x86_pthread_cond_destroy},
    {"pthread_cond_signal", x86_pthread_cond_signal},
    {"pthread_cond_broadcast", x86_pthread_cond_broadcast},
    {"pthread_cond_wait", x86_pthread_cond_wait},
    {"pthread_cond_timedwait", x86_pthread_cond_timedwait},
    {"pthread_cond_clockwait", x86_pthread_cond_clockwait},
    {"pthread_rwlock_init", x86_pthread_rwlock_init},
    {"pthread_rwlock_destroy", x86_pthread_rwlock_destroy},
    {"pthread_rwlock_rdlock", x86_pthread_rwlock_rdlock},
    {"pthread_rwlock_wrlock", x86_pthread_rwlock_wrlock},
    {"pthread_rwlock_unlock", x86_pthread_rwlock_unlock},
    {"sem_init", x86_sem_init}, {"sem_destroy", x86_sem_destroy},
    {"sem_wait", x86_sem_wait}, {"sem_trywait", x86_sem_trywait},
    {"sem_timedwait", x86_sem_timedwait}, {"sem_post", x86_sem_post}, {"sem_getvalue", x86_sem_getvalue},
    {"pthread_attr_init", x86_pthread_attr_init},
    {"pthread_attr_destroy", x86_pthread_attr_destroy},
    {"pthread_attr_setdetachstate", x86_pthread_attr_setdetachstate},
    {"pthread_attr_setstacksize", x86_pthread_attr_setstacksize},
    {"pthread_create", x86_pthread_create},
    {"pthread_once", x86_pthread_once},
    {"pthread_key_create", x86_pthread_key_create},
    {0, 0},
};
