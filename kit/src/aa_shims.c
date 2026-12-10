/* aa_shims.c - Alien Arena specific import shims.
 *  - dlopen/dlsym/dlclose/dlerror: virtual libGL (gl4es) / libopenal handles (gl_thunks.c)
 *  - libjpeg: the game installs its own jpeg_source_mgr (x86 callbacks crjpg_*, plus jpeg_resync_to_restart taken
 *    from its import slot = an IMPV address). Before each native jpeg_* call we swap those pointers for native
 *    trampolines that call back into lifted code (R-class: native library calling x86 function pointers).
 *  - curl: offline stubs (no HTTP map/server-list downloads in this port)
 *  - sysconf: glibc _SC_* numbers -> host numbers (they differ on bionic)
 */
#include "cd_rt.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct df_override { const char *name; void *fn; };
void *aa_x86_dlopen(const char *path, int flags);
void *aa_x86_dlsym(void *h, const char *sym);
int aa_x86_dlclose(void *h);
const char *aa_x86_dlerror(void);

/* ---- libjpeg source manager ---- */
struct aa_jpeg_src {                 /* struct jpeg_source_mgr (identical LP64 layout) */
    const uint8_t *next_input_byte;
    size_t bytes_in_buffer;
    uint64_t init_source, fill_input_buffer, skip_input_data, resync_to_restart, term_source;
};
#define JSRC_OFF 40                  /* offsetof(struct jpeg_decompress_struct, src) = err, mem, progress, client_data, is_decompressor+global_state(8) */
struct jsrc_map { void *src; uint64_t x86[5]; };
static struct jsrc_map g_jsrc[16];
static pthread_mutex_t g_jlock = PTHREAD_MUTEX_INITIALIZER;
static struct jsrc_map *jsrc_find(void *src) {
    for (int i = 0; i < 16; i++) if (g_jsrc[i].src == src) return &g_jsrc[i];
    return 0;
}
static struct aa_jpeg_src *cinfo_src(void *cinfo) { return *(struct aa_jpeg_src **)((char *)cinfo + JSRC_OFF); }
static uint64_t jx(void *cinfo, int k) {
    pthread_mutex_lock(&g_jlock);
    struct jsrc_map *m = jsrc_find(cinfo_src(cinfo));
    uint64_t f = m ? m->x86[k] : 0;
    pthread_mutex_unlock(&g_jlock);
    if (!f) cd_fatal("jpeg: no x86 callback %d for src %p", k, (void *)cinfo_src(cinfo));
    return f;
}
static void jt_init(void *c) { cd_x86_call1(jx(c, 0), (uint64_t)(uintptr_t)c); }
static int jt_fill(void *c) { return (int)cd_x86_call1(jx(c, 1), (uint64_t)(uintptr_t)c); }
static void jt_skip(void *c, long n) { cd_x86_call2(jx(c, 2), (uint64_t)(uintptr_t)c, (uint64_t)n); }
static int jt_resync(void *c, int desired) { return (int)cd_x86_call2(jx(c, 3), (uint64_t)(uintptr_t)c, (uint64_t)(int64_t)desired); }
static void jt_term(void *c) { cd_x86_call1(jx(c, 4), (uint64_t)(uintptr_t)c); }
static void *const g_jtramp[5] = {(void *)jt_init, (void *)jt_fill, (void *)jt_skip, (void *)jt_resync, (void *)jt_term};

/* an import slot address (IMPV) -> the native function behind it */
static uint64_t impv_native(uint64_t v) {
    if (df_in_impv(v) && (v & 15) == 0) {
        int k = (int)((v - df_impv_base) >> 4);
        if (k >= 0 && k < df_import_n && __cd_import_ptrs[k]) return (uint64_t)(uintptr_t)__cd_import_ptrs[k];
    }
    return v;
}
static void fix_src(void *cinfo) {
    struct aa_jpeg_src *s = cinfo ? cinfo_src(cinfo) : 0;
    if (!s) return;
    uint64_t *f = &s->init_source;
    pthread_mutex_lock(&g_jlock);
    struct jsrc_map *m = jsrc_find(s);
    for (int k = 0; k < 5; k++) {
        uint64_t v = f[k];
        if (!v || v == (uint64_t)(uintptr_t)g_jtramp[k]) continue;
        if (CD_IN_TEXT(v)) {
            if (!m) { m = jsrc_find(0); if (!m) { memset(g_jsrc, 0, sizeof g_jsrc); m = &g_jsrc[0]; } m->src = s; }
            m->x86[k] = v; f[k] = (uint64_t)(uintptr_t)g_jtramp[k];
        } else {
            f[k] = impv_native(v);
        }
    }
    pthread_mutex_unlock(&g_jlock);
}
#define JREAL(name, ret, ...) static ret (*r_##name)(__VA_ARGS__); if (!r_##name) { r_##name = (ret (*)(__VA_ARGS__))cd_dlsym(#name); if (!r_##name) cd_fatal("libjpeg: %s missing", #name); }
static int x_jpeg_read_header(void *c, int req) { JREAL(jpeg_read_header, int, void *, int); fix_src(c); return r_jpeg_read_header(c, req); }
static int x_jpeg_start_decompress(void *c) { JREAL(jpeg_start_decompress, int, void *); fix_src(c); return r_jpeg_start_decompress(c); }
static unsigned x_jpeg_read_scanlines(void *c, void *rows, unsigned n) { JREAL(jpeg_read_scanlines, unsigned, void *, void *, unsigned); fix_src(c); return r_jpeg_read_scanlines(c, rows, n); }
static int x_jpeg_finish_decompress(void *c) { JREAL(jpeg_finish_decompress, int, void *); fix_src(c); return r_jpeg_finish_decompress(c); }
static void x_jpeg_destroy_decompress(void *c) {
    JREAL(jpeg_destroy_decompress, void, void *);
    struct aa_jpeg_src *s = c ? cinfo_src(c) : 0;
    fix_src(c);
    r_jpeg_destroy_decompress(c);
    pthread_mutex_lock(&g_jlock);
    struct jsrc_map *m = s ? jsrc_find(s) : 0;
    if (m) memset(m, 0, sizeof *m);
    pthread_mutex_unlock(&g_jlock);
}

/* ---- curl: offline ---- */
static int g_curl_easy = 1, g_curl_multi = 1;
static void *c_easy_init(void) { return &g_curl_easy; }
static void c_void(void *p) { (void)p; }
static int c_zero(void) { return 0; }
/* CURLINFO_RESPONSE_CODE (0x200002) -> 404: the game's CL_HttpDownloadThink then fails the HTTP source and falls back
 * (next host, then UDP from the server) instead of waiting forever like with status 0 */
static int c_getinfo(void *c, int info, void *p) { (void)c; if (p) *(uint64_t *)p = (info == 0x200002) ? 404 : 0; return 0; }
static void *c_multi_init(void) { return &g_curl_multi; }
static int c_multi_perform(void *m, int *running) { (void)m; if (running) *running = 0; return 0; }
static void *c_multi_info_read(void *m, int *msgs) { (void)m; if (msgs) *msgs = 0; return 0; }
static int c_easy_perform(void *c) { (void)c; return 7; /* CURLE_COULDNT_CONNECT */ }

/* ---- sysconf ---- */
static long x_sysconf(int name) {
    switch (name) {
    case 30: return sysconf(_SC_PAGESIZE);          /* glibc _SC_PAGESIZE */
    case 83: return sysconf(_SC_NPROCESSORS_CONF);
    case 84: return sysconf(_SC_NPROCESSORS_ONLN);
    case 2:  return sysconf(_SC_CLK_TCK);
    case 4:  return sysconf(_SC_OPEN_MAX);
    case 85: return sysconf(_SC_PHYS_PAGES);
    default: cd_log("sysconf(%d) (glibc numbering) not mapped -> -1", name); return -1;
    }
}

/* ---- glibc / libstdc++ entry points bionic + libc++ do not have ---- */
static long x_fdelt_chk(long d) {            /* glibc fortify helper behind FD_SET/FD_ISSET: index of the fd_mask word */
    if (d < 0 || d >= 1024) cd_fatal("__fdelt_chk: fd %ld out of range (buffer overflow detected)", d);
    return d / 64;
}
/* glibc __fread_chk(ptr, ptrlen, size, n, FILE*) vs bionic __fread_chk(buf, size, count, FILE*, buf_size): same name,
 * different argument order -> the generic import lookup bound bionic's and passed n as the FILE* (SIGSEGV in fread) */
static size_t x_fread_chk(void *ptr, size_t ptrlen, size_t size, size_t n, FILE *fp) {
    if (size && n > ptrlen / size) cd_fatal("__fread_chk: %zu x %zu bytes into a %zu-byte buffer", n, size, ptrlen);
    return fread(ptr, size, n, fp);
}
static __attribute__((noreturn)) void x_throw_length_error(const char *what) { cd_fatal("std::__throw_length_error(%s)", what ? what : ""); }

/* diagnostics: RECOMP_FAKE_TIME=<secs> makes time() constant, so srand(time(NULL)) and therefore spawn points repeat */
#include <time.h>
static time_t x_time(time_t *t) {
    static long fake = -2; if (fake == -2) { const char *e = getenv("RECOMP_FAKE_TIME"); fake = e ? atol(e) : -1; }
    time_t v = fake >= 0 ? (time_t)fake : time(NULL);
    if (t) *t = v; return v;
}

/* the game freopen()s stdout/stderr to /dev/null when they are not a terminal (sys_unix.c); with the runtime log file
 * (RECOMP_LOG_FILE, always set in the app) its console output is the main device diagnostic, so report a terminal */
static int x_isatty(int fd) {
    if ((fd == 1 || fd == 2) && getenv("RECOMP_LOG_FILE")) return 1;
    return isatty(fd);
}

const struct df_override wz_shim_overrides[] = {
    {"time", x_time}, {"isatty", x_isatty},
    {"__fdelt_chk", x_fdelt_chk}, {"__fread_chk", x_fread_chk}, {"_ZSt20__throw_length_errorPKc", x_throw_length_error},
    {"dlopen", aa_x86_dlopen}, {"dlsym", aa_x86_dlsym}, {"dlclose", aa_x86_dlclose}, {"dlerror", aa_x86_dlerror},
    {"jpeg_read_header", x_jpeg_read_header}, {"jpeg_start_decompress", x_jpeg_start_decompress},
    {"jpeg_read_scanlines", x_jpeg_read_scanlines}, {"jpeg_finish_decompress", x_jpeg_finish_decompress},
    {"jpeg_destroy_decompress", x_jpeg_destroy_decompress},
    {"curl_easy_init", c_easy_init}, {"curl_easy_cleanup", c_void}, {"curl_easy_reset", c_void},
    {"curl_easy_setopt", c_zero}, {"curl_easy_getinfo", c_getinfo}, {"curl_easy_perform", c_easy_perform},
    {"curl_multi_init", c_multi_init}, {"curl_multi_cleanup", c_zero}, {"curl_multi_add_handle", c_zero},
    {"curl_multi_remove_handle", c_zero}, {"curl_multi_perform", c_multi_perform},
    {"curl_multi_info_read", c_multi_info_read},
    {"sysconf", x_sysconf},
    {0, 0},
};
