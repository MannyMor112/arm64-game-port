/* imports.c - native targets for ELF imports + dead static-SDL2 backend auto-stubs + keeplock table. */
#include "df_rt.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const needed_libs[] = {
#ifdef __BIONIC__
    "libSDL2.so", "libgl4es.so", "libvorbisfile.so", "libfreetype.so", "libjpeg.so", "libz.so", "libc++_shared.so",
    "libm.so", "libc.so",
#else
    "libSDL2-2.0.so.0", "libgl4es.so", "libvorbisfile.so.3", "libfreetype.so.6", "libjpeg.so.62", "libz.so.1",
    "libstdc++.so.6", "libm.so.6", "libc.so.6",
#endif
};
#define NLIBS (sizeof needed_libs / sizeof needed_libs[0])
static void *lib_handles[NLIBS];
static char lib_errors[NLIBS][192];
static int libs_tried;

void *cd_dlsym(const char *name) {
    void *p = dlsym(RTLD_NEXT, name);
    if (p) return p;
    p = dlsym(RTLD_DEFAULT, name);
    if (p) return p;
    if (!libs_tried) {
        libs_tried = 1;
        for (unsigned i = 0; i < NLIBS; i++) {
            lib_handles[i] = dlopen(needed_libs[i], RTLD_NOW | RTLD_GLOBAL);
            if (!lib_handles[i]) {
                const char *e = dlerror();
                snprintf(lib_errors[i], sizeof lib_errors[i], "%s", e ? e : "unknown error");
            }
        }
    }
    for (unsigned i = 0; i < NLIBS; i++)
        if (lib_handles[i] && (p = dlsym(lib_handles[i], name))) return p;
    return 0;
}

struct df_override { const char *name; void *fn; };
extern const struct df_override df_shim_overrides[];
extern const struct df_override df_bionic_overrides[];
extern const struct df_override wz_shim_overrides[];
extern const struct df_override aa_x11_overrides[];

static void *find_override(const char *n) {
    const struct df_override *tabs[4] = {aa_x11_overrides, wz_shim_overrides, df_bionic_overrides, df_shim_overrides};
    for (int t = 0; t < 4; t++)
        for (const struct df_override *o = tabs[t]; o->name; o++)
            if (!strcmp(o->name, n)) return o->fn;
    return 0;
}

static __attribute__((noreturn)) void wz_dead_sdl_backend_stub(void) {
    cd_fatal("reached an unimplemented X11/backend import");
}

static int is_dead_sdl_backend_sym(const char *n) {
    static const char *const prefs[] = {
        "X", "_X", "wl_", "libdecor_", "snd_", "pa_", "src_",
        "drm", "gbm_", "xkb_", "dbus_", "udev_",
        0
    };
    for (const char *const *p = prefs; *p; p++) {
        size_t L = strlen(*p);
        if (!strncmp(n, *p, L)) return 1;
    }
    return 0;
}

static const char *const keeplock_names[] = {
    "free", "malloc", "calloc", "realloc", "aligned_alloc",
    "memcpy", "memmove", "memset", "memcmp", "memchr", "strlen", "strcmp", "strncmp", "strchr", "strrchr", "strstr",
    "strspn", "strpbrk", "strcpy", "strncpy", "strcat", "stpcpy", "strcoll",
    "wmemcpy", "wmemmove", "wmemset", "wmemcmp", "wmemchr", "wcslen", "wcscmp",
    "__memcpy_chk", "__memmove_chk", "__memset_chk", "__wmemcpy_chk", "__wmemmove_chk", "__wmemset_chk",
    "__strcpy_chk", "__strcat_chk", "__stpcpy_chk",
    "__errno_location", "__ctype_b_loc", "__ctype_toupper_loc", "__ctype_tolower_loc", "tolower", "isspace",
    "pthread_getspecific", "pthread_self",
    "sqrt", "sqrtf", "sin", "cos", "tan", "sincos", "atan2", "acos", "asin", "pow", "exp", "log", "log2", "log10",
    "log10f", "fmod", "fmodf", "frexp", "lroundf", "rand",
    "clock_gettime", "gettimeofday", "time",
    0,
};
unsigned char __cd_import_keeplock[4096];

static int g_imports_done;
void cd_imports_init(void) {
    if (g_imports_done) return;
    g_imports_done = 1;
    int trace = cd_env_on("RECOMP_IMPTRACE"), unresolved = 0, dead_stubs = 0;
    for (int k = 0; k < df_import_n; k++) {
        if (!df_import_is_func[k]) continue;
        const char *n = df_import_names[k];
        void *p = find_override(n);
        if (!p) p = cd_dlsym(n);
        if (!p && is_dead_sdl_backend_sym(n)) {
            p = (void *)wz_dead_sdl_backend_stub;
            dead_stubs++;
        }
        __cd_import_ptrs[k] = p;
        if (!p) {
            unresolved++;
            if (trace) cd_log("import %s unresolved (fatal if called)", n);
        }
    }
    if (df_import_n > (int)sizeof __cd_import_keeplock) cd_fatal("imports: keeplock table too small");
    const char *kl = getenv("RECOMP_GIL_KEEP");
    int nkeep = 0;
    if (!kl || strcmp(kl, "0")) {
        for (int k = 0; k < df_import_n; k++) {
            for (const char *const *q = keeplock_names; *q; q++) {
                if (df_import_is_func[k] && __cd_import_ptrs[k] && !strcmp(*q, df_import_names[k])) {
                    __cd_import_keeplock[k] = 1;
                    nkeep++;
                    break;
                }
            }
        }
    }
    if (trace) cd_log("imports: %d entries, %d dead-SDL stubs, %d unresolved, %d keep the lock",
                      df_import_n, dead_stubs, unresolved, nkeep);
}

__attribute__((noreturn)) void __cd_import_missing(int k) {
    for (unsigned i = 0; i < NLIBS; i++)
        if (lib_errors[i][0]) cd_log("dlopen %s failed: %s", needed_libs[i], lib_errors[i]);
    if (k >= 0 && k < df_import_n)
        cd_fatal("called import '%s' (k=%d) but no native implementation was found", df_import_names[k], k);
    cd_fatal("native thunk called with NULL target");
}

int cd_calltrace_on;
static const char *g_trace_list;
static int trace_match(int k) {
    if (!g_trace_list || !strcmp(g_trace_list, "1")) return 1;
    const char *n = df_import_names[k]; size_t L = strlen(n);
    for (const char *p = g_trace_list; p && *p; ) {
        const char *e = strchr(p, ',');
        size_t m = e ? (size_t)(e - p) : strlen(p);
        if (m == L && !strncmp(p, n, L)) return 1;
        p = e ? e + 1 : 0;
    }
    return 0;
}
void cd_calltrace_enter(int k, const uint64_t *a) {
    if (k < 0 || k >= df_import_n || !trace_match(k)) return;
    const char *n = df_import_names[k];
    cd_log("call %s(0x%llx, 0x%llx, 0x%llx, 0x%llx)", n,
           (unsigned long long)a[0], (unsigned long long)a[1],
           (unsigned long long)a[2], (unsigned long long)a[3]);
}
void cd_calltrace_leave(int k, uint64_t r) {
    if (k < 0 || k >= df_import_n || !trace_match(k)) return;
    cd_log("  ret %s = 0x%llx", df_import_names[k], (unsigned long long)r);
}
__attribute__((constructor(102))) static void calltrace_init(void) {
    const char *e = getenv("RECOMP_CALLTRACE");
    if (e && *e && strcmp(e, "0")) { cd_calltrace_on = 1; g_trace_list = e; }
}
