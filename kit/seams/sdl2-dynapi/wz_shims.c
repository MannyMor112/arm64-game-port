/* wz_shims.c - Warzone 2100 C-library callback/ABI shims (libpng, libcurl, libsqlite3, libphysfs).
 * Uses self-contained C typedefs + cd_dlsym so missing host headers (curl/sqlite3 on OL9) are not required. */
#include "cd_rt.h"
#include <pthread.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct df_override { const char *name; void *fn; };

/* ================================================================ libpng16 ================================================================ */
#define WZ_MAX_PNG 64
struct wz_png_ent {
    void *png_ptr;
    uint64_t read_fn;
    uint64_t write_fn;
    uint64_t flush_fn;
    uint64_t error_fn;
    uint64_t warn_fn;
};
static struct wz_png_ent g_png_tab[WZ_MAX_PNG];
static pthread_mutex_t g_png_lock = PTHREAD_MUTEX_INITIALIZER;

static struct wz_png_ent *png_ent_get(void *png_ptr, int create) {
    struct wz_png_ent *free_slot = 0;
    for (int i = 0; i < WZ_MAX_PNG; i++) {
        if (g_png_tab[i].png_ptr == png_ptr) return &g_png_tab[i];
        if (create && !free_slot && g_png_tab[i].png_ptr == 0) free_slot = &g_png_tab[i];
    }
    if (create && free_slot) { memset(free_slot, 0, sizeof *free_slot); free_slot->png_ptr = png_ptr; }
    return free_slot;
}

static void wz_png_longjmp_abort(jmp_buf buf, int val) {
    (void)buf;
    cd_fatal("libpng invoked longjmp(val=%d) from x86 caller", val);
}

static void wz_png_error_tramp(void *png_ptr, const char *msg) {
    pthread_mutex_lock(&g_png_lock);
    struct wz_png_ent *e = png_ent_get(png_ptr, 0);
    uint64_t fn = e ? e->error_fn : 0;
    pthread_mutex_unlock(&g_png_lock);
    if (fn) cd_x86_call2(fn, (uint64_t)(uintptr_t)png_ptr, (uint64_t)(uintptr_t)msg);
    cd_fatal("libpng error: %s", msg ? msg : "(null)");
}

static void wz_png_warn_tramp(void *png_ptr, const char *msg) {
    pthread_mutex_lock(&g_png_lock);
    struct wz_png_ent *e = png_ent_get(png_ptr, 0);
    uint64_t fn = e ? e->warn_fn : 0;
    pthread_mutex_unlock(&g_png_lock);
    if (fn) cd_x86_call2(fn, (uint64_t)(uintptr_t)png_ptr, (uint64_t)(uintptr_t)msg);
}

static void wz_png_read_tramp(void *png_ptr, uint8_t *data, size_t length) {
    pthread_mutex_lock(&g_png_lock);
    struct wz_png_ent *e = png_ent_get(png_ptr, 0);
    uint64_t fn = e ? e->read_fn : 0;
    pthread_mutex_unlock(&g_png_lock);
    if (!fn) cd_fatal("libpng read callback invoked with missing entry for %p", png_ptr);
    cd_x86_call3(fn, (uint64_t)(uintptr_t)png_ptr, (uint64_t)(uintptr_t)data, (uint64_t)length);
}

static void wz_png_write_tramp(void *png_ptr, uint8_t *data, size_t length) {
    pthread_mutex_lock(&g_png_lock);
    struct wz_png_ent *e = png_ent_get(png_ptr, 0);
    uint64_t fn = e ? e->write_fn : 0;
    pthread_mutex_unlock(&g_png_lock);
    if (!fn) cd_fatal("libpng write callback invoked with missing entry for %p", png_ptr);
    cd_x86_call3(fn, (uint64_t)(uintptr_t)png_ptr, (uint64_t)(uintptr_t)data, (uint64_t)length);
}

static void wz_png_flush_tramp(void *png_ptr) {
    pthread_mutex_lock(&g_png_lock);
    struct wz_png_ent *e = png_ent_get(png_ptr, 0);
    uint64_t fn = e ? e->flush_fn : 0;
    pthread_mutex_unlock(&g_png_lock);
    if (fn) cd_x86_call1(fn, (uint64_t)(uintptr_t)png_ptr);
}

static void *x86_png_create_read_struct(const char *ver, void *err_ptr, uint64_t err_fn, uint64_t warn_fn) {
    void *(*real)(const char *, void *, void *, void *) =
        (void *(*)(const char *, void *, void *, void *))cd_dlsym("png_create_read_struct");
    if (!real) cd_fatal("png_create_read_struct missing");
    void *ne = (!err_fn) ? 0 : (CD_IN_TEXT(err_fn) ? (void *)wz_png_error_tramp : (void *)(uintptr_t)err_fn);
    void *nw = (!warn_fn) ? 0 : (CD_IN_TEXT(warn_fn) ? (void *)wz_png_warn_tramp : (void *)(uintptr_t)warn_fn);
    void *p = real(ver, err_ptr, ne, nw);
    if (p) {
        pthread_mutex_lock(&g_png_lock);
        struct wz_png_ent *e = png_ent_get(p, 1);
        if (!e) { pthread_mutex_unlock(&g_png_lock); cd_fatal("wz_png_tab overflow"); }
        e->error_fn = CD_IN_TEXT(err_fn) ? err_fn : 0;
        e->warn_fn = CD_IN_TEXT(warn_fn) ? warn_fn : 0;
        pthread_mutex_unlock(&g_png_lock);
    }
    return p;
}

static void *x86_png_create_write_struct(const char *ver, void *err_ptr, uint64_t err_fn, uint64_t warn_fn) {
    void *(*real)(const char *, void *, void *, void *) =
        (void *(*)(const char *, void *, void *, void *))cd_dlsym("png_create_write_struct");
    if (!real) cd_fatal("png_create_write_struct missing");
    void *ne = (!err_fn) ? 0 : (CD_IN_TEXT(err_fn) ? (void *)wz_png_error_tramp : (void *)(uintptr_t)err_fn);
    void *nw = (!warn_fn) ? 0 : (CD_IN_TEXT(warn_fn) ? (void *)wz_png_warn_tramp : (void *)(uintptr_t)warn_fn);
    void *p = real(ver, err_ptr, ne, nw);
    if (p) {
        pthread_mutex_lock(&g_png_lock);
        struct wz_png_ent *e = png_ent_get(p, 1);
        if (!e) { pthread_mutex_unlock(&g_png_lock); cd_fatal("wz_png_tab overflow"); }
        e->error_fn = CD_IN_TEXT(err_fn) ? err_fn : 0;
        e->warn_fn = CD_IN_TEXT(warn_fn) ? warn_fn : 0;
        pthread_mutex_unlock(&g_png_lock);
    }
    return p;
}

static void *x86_png_set_longjmp_fn(void *png_ptr, void *longjmp_fn, size_t x86_jmpbuf_sz) {
    static jmp_buf dummy_jb;
    void *(*real)(void *, void *, size_t) =
        (void *(*)(void *, void *, size_t))cd_dlsym("png_set_longjmp_fn");
    (void)longjmp_fn;
    (void)x86_jmpbuf_sz;
    if (!real) return &dummy_jb;
    void *r = real(png_ptr, (void *)wz_png_longjmp_abort, sizeof(jmp_buf));
    return r ? r : &dummy_jb;
}

static void x86_png_set_read_fn(void *png_ptr, void *io_ptr, uint64_t read_fn) {
    void (*real)(void *, void *, void *) = (void (*)(void *, void *, void *))cd_dlsym("png_set_read_fn");
    if (!real) cd_fatal("png_set_read_fn missing");
    void *nr = 0;
    if (read_fn) {
        if (CD_IN_TEXT(read_fn)) {
            pthread_mutex_lock(&g_png_lock);
            struct wz_png_ent *e = png_ent_get(png_ptr, 1);
            if (!e) { pthread_mutex_unlock(&g_png_lock); cd_fatal("wz_png_tab overflow"); }
            e->read_fn = read_fn;
            pthread_mutex_unlock(&g_png_lock);
            nr = (void *)wz_png_read_tramp;
        } else {
            nr = (void *)(uintptr_t)read_fn;
        }
    }
    real(png_ptr, io_ptr, nr);
}

static void x86_png_set_write_fn(void *png_ptr, void *io_ptr, uint64_t write_fn, uint64_t flush_fn) {
    void (*real)(void *, void *, void *, void *) =
        (void (*)(void *, void *, void *, void *))cd_dlsym("png_set_write_fn");
    if (!real) cd_fatal("png_set_write_fn missing");
    void *nw = 0, *nf = 0;
    pthread_mutex_lock(&g_png_lock);
    struct wz_png_ent *e = png_ent_get(png_ptr, 1);
    if (!e) { pthread_mutex_unlock(&g_png_lock); cd_fatal("wz_png_tab overflow"); }
    if (write_fn) {
        if (CD_IN_TEXT(write_fn)) { e->write_fn = write_fn; nw = (void *)wz_png_write_tramp; }
        else nw = (void *)(uintptr_t)write_fn;
    }
    if (flush_fn) {
        if (CD_IN_TEXT(flush_fn)) { e->flush_fn = flush_fn; nf = (void *)wz_png_flush_tramp; }
        else nf = (void *)(uintptr_t)flush_fn;
    }
    pthread_mutex_unlock(&g_png_lock);
    real(png_ptr, io_ptr, nw, nf);
}

static void x86_png_destroy_read_struct(void **png_ptr_ptr, void **info_ptr_ptr, void **end_info_ptr_ptr) {
    void (*real)(void **, void **, void **) =
        (void (*)(void **, void **, void **))cd_dlsym("png_destroy_read_struct");
    void *p = png_ptr_ptr ? *png_ptr_ptr : 0;
    if (real) real(png_ptr_ptr, info_ptr_ptr, end_info_ptr_ptr);
    if (p) {
        pthread_mutex_lock(&g_png_lock);
        struct wz_png_ent *e = png_ent_get(p, 0);
        if (e) memset(e, 0, sizeof *e);
        pthread_mutex_unlock(&g_png_lock);
    }
}

static void x86_png_destroy_write_struct(void **png_ptr_ptr, void **info_ptr_ptr) {
    void (*real)(void **, void **) = (void (*)(void **, void **))cd_dlsym("png_destroy_write_struct");
    void *p = png_ptr_ptr ? *png_ptr_ptr : 0;
    if (real) real(png_ptr_ptr, info_ptr_ptr);
    if (p) {
        pthread_mutex_lock(&g_png_lock);
        struct wz_png_ent *e = png_ent_get(p, 0);
        if (e) memset(e, 0, sizeof *e);
        pthread_mutex_unlock(&g_png_lock);
    }
}

/* ================================================================ libcurl ================================================================ */
#define WZ_CURLOPT_WRITEDATA        10001
#define WZ_CURLOPT_READDATA         10009
#define WZ_CURLOPT_HEADERDATA       10029
#define WZ_CURLOPT_XFERINFODATA     10057
#define WZ_CURLOPT_SOCKOPTDATA      10149
#define WZ_CURLOPT_WRITEFUNCTION    20011
#define WZ_CURLOPT_READFUNCTION     20012
#define WZ_CURLOPT_HEADERFUNCTION   20079
#define WZ_CURLOPT_SOCKOPTFUNCTION  20148
#define WZ_CURLOPT_XFERINFOFUNCTION 20219

#define WZ_MAX_CURL 64
struct wz_curl_ctx {
    void *handle;
    uint64_t write_fn, write_data;
    uint64_t read_fn, read_data;
    uint64_t header_fn, header_data;
    uint64_t sockopt_fn, sockopt_data;
    uint64_t xfer_fn, xfer_data;
};
static struct wz_curl_ctx g_curl_tab[WZ_MAX_CURL];
static pthread_mutex_t g_curl_lock = PTHREAD_MUTEX_INITIALIZER;

static struct wz_curl_ctx *curl_ctx_get(void *h, int create) {
    struct wz_curl_ctx *free_slot = 0;
    for (int i = 0; i < WZ_MAX_CURL; i++) {
        if (g_curl_tab[i].handle == h) return &g_curl_tab[i];
        if (create && !free_slot && g_curl_tab[i].handle == 0) free_slot = &g_curl_tab[i];
    }
    if (create && free_slot) { memset(free_slot, 0, sizeof *free_slot); free_slot->handle = h; }
    return free_slot;
}

static size_t wz_curl_write_tramp(char *ptr, size_t size, size_t nmemb, void *userdata) {
    struct wz_curl_ctx *c = (struct wz_curl_ctx *)userdata;
    return (size_t)cd_x86_call4(c->write_fn, (uint64_t)(uintptr_t)ptr, (uint64_t)size, (uint64_t)nmemb, c->write_data);
}
static size_t wz_curl_read_tramp(char *ptr, size_t size, size_t nmemb, void *userdata) {
    struct wz_curl_ctx *c = (struct wz_curl_ctx *)userdata;
    return (size_t)cd_x86_call4(c->read_fn, (uint64_t)(uintptr_t)ptr, (uint64_t)size, (uint64_t)nmemb, c->read_data);
}
static size_t wz_curl_header_tramp(char *ptr, size_t size, size_t nitems, void *userdata) {
    struct wz_curl_ctx *c = (struct wz_curl_ctx *)userdata;
    return (size_t)cd_x86_call4(c->header_fn, (uint64_t)(uintptr_t)ptr, (uint64_t)size, (uint64_t)nitems, c->header_data);
}
static int wz_curl_sockopt_tramp(void *clientp, int curlfd, int purpose) {
    struct wz_curl_ctx *c = (struct wz_curl_ctx *)clientp;
    return (int)(int32_t)cd_x86_call3(c->sockopt_fn, c->sockopt_data, (uint64_t)(int64_t)curlfd, (uint64_t)(int64_t)purpose);
}
static int wz_curl_xfer_tramp(void *clientp, int64_t dltot, int64_t dlnow, int64_t ultot, int64_t ulnow) {
    struct wz_curl_ctx *c = (struct wz_curl_ctx *)clientp;
    if (!c->xfer_fn) return 0;
    return (int)(int32_t)cd_x86_call7(c->xfer_fn, c->xfer_data, (uint64_t)dltot, (uint64_t)dlnow,
                                      (uint64_t)ultot, (uint64_t)ulnow, 0, 0);
}

static int x86_curl_easy_setopt(void *curl, int option, uint64_t param) {
    int (*real)(void *, int, ...) = (int (*)(void *, int, ...))cd_dlsym("curl_easy_setopt");
    if (!real) cd_fatal("curl_easy_setopt missing");

    struct wz_curl_ctx *ctx = 0;
    uint64_t *fn_slot = 0, *data_slot = 0;
    int fn_opt = 0, data_opt = 0;
    void *tramp = 0;
    int is_data = 0;

    switch (option) {
    case WZ_CURLOPT_WRITEDATA:
        is_data = 1; data_opt = WZ_CURLOPT_WRITEDATA; break;
    case WZ_CURLOPT_READDATA:
        is_data = 1; data_opt = WZ_CURLOPT_READDATA; break;
    case WZ_CURLOPT_HEADERDATA:
        is_data = 1; data_opt = WZ_CURLOPT_HEADERDATA; break;
    case WZ_CURLOPT_SOCKOPTDATA:
        is_data = 1; data_opt = WZ_CURLOPT_SOCKOPTDATA; break;
    case WZ_CURLOPT_XFERINFODATA:
        is_data = 1; data_opt = WZ_CURLOPT_XFERINFODATA; break;
    case WZ_CURLOPT_WRITEFUNCTION:
        fn_opt = WZ_CURLOPT_WRITEFUNCTION; data_opt = WZ_CURLOPT_WRITEDATA; tramp = (void *)wz_curl_write_tramp; break;
    case WZ_CURLOPT_READFUNCTION:
        fn_opt = WZ_CURLOPT_READFUNCTION; data_opt = WZ_CURLOPT_READDATA; tramp = (void *)wz_curl_read_tramp; break;
    case WZ_CURLOPT_HEADERFUNCTION:
        fn_opt = WZ_CURLOPT_HEADERFUNCTION; data_opt = WZ_CURLOPT_HEADERDATA; tramp = (void *)wz_curl_header_tramp; break;
    case WZ_CURLOPT_SOCKOPTFUNCTION:
        fn_opt = WZ_CURLOPT_SOCKOPTFUNCTION; data_opt = WZ_CURLOPT_SOCKOPTDATA; tramp = (void *)wz_curl_sockopt_tramp; break;
    case WZ_CURLOPT_XFERINFOFUNCTION:
        fn_opt = WZ_CURLOPT_XFERINFOFUNCTION; data_opt = WZ_CURLOPT_XFERINFODATA; tramp = (void *)wz_curl_xfer_tramp; break;
    default:
        return real(curl, option, param);
    }

    pthread_mutex_lock(&g_curl_lock);
    ctx = curl_ctx_get(curl, 1);
    if (!ctx) { pthread_mutex_unlock(&g_curl_lock); cd_fatal("wz_curl_tab overflow"); }
    if (option == WZ_CURLOPT_WRITEDATA || option == WZ_CURLOPT_WRITEFUNCTION) {
        fn_slot = &ctx->write_fn; data_slot = &ctx->write_data;
    } else if (option == WZ_CURLOPT_READDATA || option == WZ_CURLOPT_READFUNCTION) {
        fn_slot = &ctx->read_fn; data_slot = &ctx->read_data;
    } else if (option == WZ_CURLOPT_HEADERDATA || option == WZ_CURLOPT_HEADERFUNCTION) {
        fn_slot = &ctx->header_fn; data_slot = &ctx->header_data;
    } else if (option == WZ_CURLOPT_SOCKOPTDATA || option == WZ_CURLOPT_SOCKOPTFUNCTION) {
        fn_slot = &ctx->sockopt_fn; data_slot = &ctx->sockopt_data;
    } else {
        fn_slot = &ctx->xfer_fn; data_slot = &ctx->xfer_data;
    }
    if (is_data) {
        *data_slot = param;
        int active = (*fn_slot != 0);
        pthread_mutex_unlock(&g_curl_lock);
        return active ? 0 : real(curl, data_opt, (void *)(uintptr_t)param);
    }
    if (param && CD_IN_TEXT(param)) {
        *fn_slot = param;
        pthread_mutex_unlock(&g_curl_lock);
        int r1 = real(curl, data_opt, (void *)ctx);
        int r2 = real(curl, fn_opt, tramp);
        return r1 ? r1 : r2;
    }
    *fn_slot = 0;
    uint64_t saved_data = *data_slot;
    pthread_mutex_unlock(&g_curl_lock);
    int r = real(curl, fn_opt, (void *)(uintptr_t)param);
    if (saved_data) real(curl, data_opt, (void *)(uintptr_t)saved_data);
    return r;
}

static void x86_curl_easy_cleanup(void *curl) {
    void (*real)(void *) = (void (*)(void *))cd_dlsym("curl_easy_cleanup");
    if (real) real(curl);
    if (curl) {
        pthread_mutex_lock(&g_curl_lock);
        struct wz_curl_ctx *ctx = curl_ctx_get(curl, 0);
        if (ctx) memset(ctx, 0, sizeof *ctx);
        pthread_mutex_unlock(&g_curl_lock);
    }
}

/* ================================================================ libsqlite3 ================================================================ */
static __thread uint64_t g_sql_exec_cb;
static int wz_sql_exec_tramp(void *arg, int argc, char **argv, char **cols) {
    return (int)(int32_t)cd_x86_call4(g_sql_exec_cb, (uint64_t)(uintptr_t)arg,
                                      (uint64_t)(int64_t)argc, (uint64_t)(uintptr_t)argv, (uint64_t)(uintptr_t)cols);
}
static int x86_sqlite3_exec(void *db, const char *sql, uint64_t cb, void *arg, char **errmsg) {
    int (*real)(void *, const char *, int (*)(void *, int, char **, char **), void *, char **) =
        (int (*)(void *, const char *, int (*)(void *, int, char **, char **), void *, char **))cd_dlsym("sqlite3_exec");
    if (!real) cd_fatal("sqlite3_exec missing");
    if (!cb || !CD_IN_TEXT(cb))
        return real(db, sql, (int (*)(void *, int, char **, char **))(uintptr_t)cb, arg, errmsg);
    uint64_t prev = g_sql_exec_cb;
    g_sql_exec_cb = cb;
    int r = real(db, sql, wz_sql_exec_tramp, arg, errmsg);
    g_sql_exec_cb = prev;
    return r;
}

static void wz_sql_dtor_noop(void *p) { (void)p; }
static int x86_sqlite3_bind_blob(void *stmt, int idx, const void *val, int n, uint64_t dtor) {
    int (*real)(void *, int, const void *, int, void (*)(void *)) =
        (int (*)(void *, int, const void *, int, void (*)(void *)))cd_dlsym("sqlite3_bind_blob");
    if (!real) cd_fatal("sqlite3_bind_blob missing");
    if (dtor == 0 || dtor == ~0ULL || !CD_IN_TEXT(dtor))
        return real(stmt, idx, val, n, (void (*)(void *))(uintptr_t)dtor);
    (void)wz_sql_dtor_noop;
    cd_fatal("sqlite3_bind_blob with x86 custom destructor 0x%llx", (unsigned long long)dtor);
}
static int x86_sqlite3_bind_text(void *stmt, int idx, const char *val, int n, uint64_t dtor) {
    int (*real)(void *, int, const char *, int, void (*)(void *)) =
        (int (*)(void *, int, const char *, int, void (*)(void *)))cd_dlsym("sqlite3_bind_text");
    if (!real) cd_fatal("sqlite3_bind_text missing");
    if (dtor == 0 || dtor == ~0ULL || !CD_IN_TEXT(dtor))
        return real(stmt, idx, val, n, (void (*)(void *))(uintptr_t)dtor);
    cd_fatal("sqlite3_bind_text with x86 custom destructor 0x%llx", (unsigned long long)dtor);
}
static int x86_sqlite3_create_function_v2(void *db, const char *name, int narg, int rep, void *app,
                                          uint64_t xfunc, uint64_t xstep, uint64_t xfinal, uint64_t xdestroy) {
    int (*real)(void *, const char *, int, int, void *, void *, void *, void *, void *) =
        (int (*)(void *, const char *, int, int, void *, void *, void *, void *, void *))cd_dlsym("sqlite3_create_function_v2");
    if (!real) cd_fatal("sqlite3_create_function_v2 missing");
    if (CD_IN_TEXT(xfunc) || CD_IN_TEXT(xstep) || CD_IN_TEXT(xfinal) || CD_IN_TEXT(xdestroy))
        cd_fatal("sqlite3_create_function_v2 called with x86 callbacks (%llx/%llx/%llx/%llx)",
                 (unsigned long long)xfunc, (unsigned long long)xstep,
                 (unsigned long long)xfinal, (unsigned long long)xdestroy);
    return real(db, name, narg, rep, app,
                (void *)(uintptr_t)xfunc, (void *)(uintptr_t)xstep,
                (void *)(uintptr_t)xfinal, (void *)(uintptr_t)xdestroy);
}

/* ================================================================ libphysfs ================================================================ */
struct wz_physfs_io {
    uint32_t version;
    void *opaque;
    int64_t (*read)(struct wz_physfs_io *io, void *buf, uint64_t len);
    int64_t (*write)(struct wz_physfs_io *io, const void *buf, uint64_t len);
    int (*seek)(struct wz_physfs_io *io, uint64_t offset);
    int64_t (*tell)(struct wz_physfs_io *io);
    int64_t (*length)(struct wz_physfs_io *io);
    struct wz_physfs_io *(*duplicate)(struct wz_physfs_io *io);
    int (*flush)(struct wz_physfs_io *io);
    void (*destroy)(struct wz_physfs_io *io);
};

struct wz_physfs_x86_io {
    uint32_t version;
    uint32_t _pad;
    uint64_t opaque;
    uint64_t read, write, seek, tell, length, duplicate, flush, destroy;
};

static struct wz_physfs_io *wrap_x86_physfs_io(struct wz_physfs_x86_io *xio);

static int64_t wz_pio_read(struct wz_physfs_io *io, void *buf, uint64_t len) {
    struct wz_physfs_x86_io *xio = (struct wz_physfs_x86_io *)io->opaque;
    return (int64_t)cd_x86_call3(xio->read, (uint64_t)(uintptr_t)xio, (uint64_t)(uintptr_t)buf, len);
}
static int64_t wz_pio_write(struct wz_physfs_io *io, const void *buf, uint64_t len) {
    struct wz_physfs_x86_io *xio = (struct wz_physfs_x86_io *)io->opaque;
    return (int64_t)cd_x86_call3(xio->write, (uint64_t)(uintptr_t)xio, (uint64_t)(uintptr_t)buf, len);
}
static int wz_pio_seek(struct wz_physfs_io *io, uint64_t offset) {
    struct wz_physfs_x86_io *xio = (struct wz_physfs_x86_io *)io->opaque;
    return (int)(int32_t)cd_x86_call2(xio->seek, (uint64_t)(uintptr_t)xio, offset);
}
static int64_t wz_pio_tell(struct wz_physfs_io *io) {
    struct wz_physfs_x86_io *xio = (struct wz_physfs_x86_io *)io->opaque;
    return (int64_t)cd_x86_call1(xio->tell, (uint64_t)(uintptr_t)xio);
}
static int64_t wz_pio_length(struct wz_physfs_io *io) {
    struct wz_physfs_x86_io *xio = (struct wz_physfs_x86_io *)io->opaque;
    return (int64_t)cd_x86_call1(xio->length, (uint64_t)(uintptr_t)xio);
}
static struct wz_physfs_io *wz_pio_duplicate(struct wz_physfs_io *io) {
    struct wz_physfs_x86_io *xio = (struct wz_physfs_x86_io *)io->opaque;
    struct wz_physfs_x86_io *xdup = (struct wz_physfs_x86_io *)(uintptr_t)cd_x86_call1(xio->duplicate, (uint64_t)(uintptr_t)xio);
    return xdup ? wrap_x86_physfs_io(xdup) : 0;
}
static int wz_pio_flush(struct wz_physfs_io *io) {
    struct wz_physfs_x86_io *xio = (struct wz_physfs_x86_io *)io->opaque;
    return (int)(int32_t)cd_x86_call1(xio->flush, (uint64_t)(uintptr_t)xio);
}
static void wz_pio_destroy(struct wz_physfs_io *io) {
    struct wz_physfs_x86_io *xio = (struct wz_physfs_x86_io *)io->opaque;
    if (xio && xio->destroy) cd_x86_call1(xio->destroy, (uint64_t)(uintptr_t)xio);
    free(io);
}

static struct wz_physfs_io *wrap_x86_physfs_io(struct wz_physfs_x86_io *xio) {
    struct wz_physfs_io *nio = calloc(1, sizeof *nio);
    if (!nio) cd_fatal("out of memory in wrap_x86_physfs_io");
    nio->version   = xio->version;
    nio->opaque    = xio;
    nio->read      = xio->read      ? wz_pio_read      : 0;
    nio->write     = xio->write     ? wz_pio_write     : 0;
    nio->seek      = xio->seek      ? wz_pio_seek      : 0;
    nio->tell      = xio->tell      ? wz_pio_tell      : 0;
    nio->length    = xio->length    ? wz_pio_length    : 0;
    nio->duplicate = xio->duplicate ? wz_pio_duplicate : 0;
    nio->flush     = xio->flush     ? wz_pio_flush     : 0;
    nio->destroy   = wz_pio_destroy;
    return nio;
}

static int x86_PHYSFS_mountIo(struct wz_physfs_x86_io *xio, const char *newDir, const char *mountPoint, int appendToPath) {
    int (*real)(struct wz_physfs_io *, const char *, const char *, int) =
        (int (*)(struct wz_physfs_io *, const char *, const char *, int))cd_dlsym("PHYSFS_mountIo");
    if (!real) cd_fatal("PHYSFS_mountIo missing");
    if (!xio) return real(0, newDir, mountPoint, appendToPath);
    struct wz_physfs_io *nio = wrap_x86_physfs_io(xio);
    int r = real(nio, newDir, mountPoint, appendToPath);
    if (!r) free(nio); /* on failure PhysicsFS does not call destroy(), caller destroys xio */
    return r;
}

/* ================================================================ OpenAL & HarfBuzz ================================================================ */
static void *x86_alcGetProcAddress(void *device, const char *funcname) {
    (void)device;
    if (cd_env_on("RECOMP_IMPTRACE"))
        cd_log("alcGetProcAddress(%s) -> NULL (native OpenAL extension thunk disabled)", funcname ? funcname : "(null)");
    return 0;
}

static int x86_alcIsExtensionPresent(void *device, const char *extname) {
    int (*real)(void *, const char *) = (int (*)(void *, const char *))cd_dlsym("alcIsExtensionPresent");
    if (!real) return 0;
    /* Hide extensions whose entry points require native function pointers via alcGetProcAddress. */
    if (extname && (!strcmp(extname, "ALC_SOFT_HRTF") || !strcmp(extname, "ALC_SOFT_pause_device") ||
                    !strcmp(extname, "ALC_SOFT_output_limiter") || !strcmp(extname, "ALC_EXT_thread_local_context")))
        return 0;
    return real(device, extname);
}

#define WZ_MAX_HB 64
struct wz_hb_ent { void *key; uint64_t destroy_fn; };
static struct wz_hb_ent g_hb_tab[WZ_MAX_HB];
static pthread_mutex_t g_hb_lock = PTHREAD_MUTEX_INITIALIZER;

static void wz_hb_destroy_tramp(void *p) {
    uint64_t fn = 0;
    pthread_mutex_lock(&g_hb_lock);
    for (int i = 0; i < WZ_MAX_HB; i++) {
        if (g_hb_tab[i].key == p) {
            fn = g_hb_tab[i].destroy_fn;
            g_hb_tab[i].key = 0;
            g_hb_tab[i].destroy_fn = 0;
            break;
        }
    }
    pthread_mutex_unlock(&g_hb_lock);
    if (fn) cd_x86_call1(fn, (uint64_t)(uintptr_t)p);
}

static void *x86_hb_ft_font_create(void *ft_face, uint64_t destroy) {
    void *(*real)(void *, void (*)(void *)) = (void *(*)(void *, void (*)(void *)))cd_dlsym("hb_ft_font_create");
    if (!real) cd_fatal("hb_ft_font_create missing");
    if (!destroy || !CD_IN_TEXT(destroy))
        return real(ft_face, (void (*)(void *))(uintptr_t)destroy);
    pthread_mutex_lock(&g_hb_lock);
    int slot = -1;
    for (int i = 0; i < WZ_MAX_HB; i++) {
        if (g_hb_tab[i].key == 0) { slot = i; break; }
    }
    if (slot < 0) { pthread_mutex_unlock(&g_hb_lock); cd_fatal("wz_hb_tab overflow"); }
    g_hb_tab[slot].key = ft_face;
    g_hb_tab[slot].destroy_fn = destroy;
    pthread_mutex_unlock(&g_hb_lock);
    return real(ft_face, wz_hb_destroy_tramp);
}

#ifdef __BIONIC__
/* ================================================================ Android offline libcurl stubs ================================================================ */
struct wz_curl_version_info_data {
    int age;
    const char *version;
    unsigned int version_num;
    const char *host;
    int features;
    const char *ssl_version;
    long ssl_version_num;
    const char *libz_version;
    const char *const *protocols;
    const char *ares;
    int ares_num;
    const char *libidn;
    int iconv_ver_num;
    const char *libssh_version;
    unsigned int brotli_ver_num;
    const char *brotli_version;
    unsigned int nghttp2_ver_num;
    const char *nghttp2_version;
    const char *quic_version;
    const char *cainfo;
    const char *capath;
    unsigned int zstd_ver_num;
    const char *zstd_version;
    const char *hyper_version;
    const char *gsasl_version;
    const char *const *feature_names;
};
struct wz_curl_slist { char *data; struct wz_curl_slist *next; };
static const char *const g_curl_protos[] = {"http", "https", 0};
static const char *const g_curl_feats[] = {0};
static struct wz_curl_version_info_data g_curl_vinfo = {
    .age = 0,
    .version = "7.88.1",
    .version_num = 0x075801,
    .host = "aarch64-unknown-linux-android",
    .features = 0,
    .ssl_version = "none",
    .libz_version = "1.2.13",
    .protocols = g_curl_protos,
    .feature_names = g_curl_feats,
};
static int g_curl_dummy_easy = 1;
static int g_curl_dummy_multi = 1;

static int b_curl_global_init(long flags) { (void)flags; return 0; }
static void b_curl_global_cleanup(void) {}
static int b_curl_global_sslset(int id, const char *name, const void ***avail) {
    (void)id; (void)name; if (avail) *avail = 0; return 0;
}
static const struct wz_curl_version_info_data *b_curl_version_info(int type) { (void)type; return &g_curl_vinfo; }
static void *b_curl_easy_init(void) { return &g_curl_dummy_easy; }
static void b_curl_easy_cleanup(void *c) { (void)c; }
static int b_curl_easy_setopt(void *c, int opt, uint64_t p) { (void)c; (void)opt; (void)p; return 0; }
static int b_curl_easy_getinfo(void *c, int info, void *p) { (void)c; (void)info; if (p) *(uint64_t *)p = 0; return 0; }
static char *b_curl_easy_escape(void *c, const char *s, int len) {
    (void)c;
    if (!s) return 0;
    size_t n = len > 0 ? (size_t)len : strlen(s);
    char *out = malloc(n + 1);
    if (out) { memcpy(out, s, n); out[n] = 0; }
    return out;
}
static void b_curl_free(void *p) { free(p); }
static struct wz_curl_slist *b_curl_slist_append(struct wz_curl_slist *l, const char *s) {
    struct wz_curl_slist *n = calloc(1, sizeof *n);
    if (!n) return l;
    n->data = s ? strdup(s) : 0;
    if (!l) return n;
    struct wz_curl_slist *cur = l;
    while (cur->next) cur = cur->next;
    cur->next = n;
    return l;
}
static void b_curl_slist_free_all(struct wz_curl_slist *l) {
    while (l) { struct wz_curl_slist *nx = l->next; free(l->data); free(l); l = nx; }
}
static void *b_curl_multi_init(void) { return &g_curl_dummy_multi; }
static int b_curl_multi_cleanup(void *m) { (void)m; return 0; }
static int b_curl_multi_add_handle(void *m, void *e) { (void)m; (void)e; return 0; }
static int b_curl_multi_remove_handle(void *m, void *e) { (void)m; (void)e; return 0; }
static int b_curl_multi_perform(void *m, int *running) { (void)m; if (running) *running = 0; return 0; }
static int b_curl_multi_wait(void *m, void *efds, unsigned n, int tmo, int *rfds) {
    (void)m; (void)efds; (void)n; (void)tmo; if (rfds) *rfds = 0; return 0;
}
static void *b_curl_multi_info_read(void *m, int *msgs) { (void)m; if (msgs) *msgs = 0; return 0; }

/* PhysFS >= 3.1 on Android reads argv0 as a PHYSFS_AndroidInit* {JNIEnv*, jobject context}; WZ passes the real
 * argv[0] string ("SDL_app"), whose bytes then get dereferenced (SIGSEGV at 0x7070615f4c4453). NULL makes PhysFS use
 * "/" as base dir; WZ always gets --datadir/--configdir from WZActivity. */
static int b_PHYSFS_init(const char *argv0) {
    (void)argv0;
    int (*real)(const char *) = (int (*)(const char *))cd_dlsym("PHYSFS_init");
    if (!real) cd_fatal("PHYSFS_init missing");
    return real(0);
}
#endif

const struct df_override wz_shim_overrides[] = {
    {"png_create_read_struct", x86_png_create_read_struct},
    {"png_create_write_struct", x86_png_create_write_struct},
    {"png_set_longjmp_fn", x86_png_set_longjmp_fn},
    {"png_set_read_fn", x86_png_set_read_fn},
    {"png_set_write_fn", x86_png_set_write_fn},
    {"png_destroy_read_struct", x86_png_destroy_read_struct},
    {"png_destroy_write_struct", x86_png_destroy_write_struct},
    {"alcGetProcAddress", x86_alcGetProcAddress},
    {"alcIsExtensionPresent", x86_alcIsExtensionPresent},
    {"hb_ft_font_create", x86_hb_ft_font_create},
#ifdef __BIONIC__
    {"PHYSFS_init", b_PHYSFS_init},
    {"curl_global_init", b_curl_global_init},
    {"curl_global_cleanup", b_curl_global_cleanup},
    {"curl_global_sslset", b_curl_global_sslset},
    {"curl_version_info", b_curl_version_info},
    {"curl_easy_init", b_curl_easy_init},
    {"curl_easy_cleanup", b_curl_easy_cleanup},
    {"curl_easy_setopt", b_curl_easy_setopt},
    {"curl_easy_getinfo", b_curl_easy_getinfo},
    {"curl_easy_escape", b_curl_easy_escape},
    {"curl_free", b_curl_free},
    {"curl_slist_append", b_curl_slist_append},
    {"curl_slist_free_all", b_curl_slist_free_all},
    {"curl_multi_init", b_curl_multi_init},
    {"curl_multi_cleanup", b_curl_multi_cleanup},
    {"curl_multi_add_handle", b_curl_multi_add_handle},
    {"curl_multi_remove_handle", b_curl_multi_remove_handle},
    {"curl_multi_perform", b_curl_multi_perform},
    {"curl_multi_wait", b_curl_multi_wait},
    {"curl_multi_info_read", b_curl_multi_info_read},
#else
    {"curl_easy_setopt", x86_curl_easy_setopt},
    {"curl_easy_cleanup", x86_curl_easy_cleanup},
#endif
    {"sqlite3_exec", x86_sqlite3_exec},
    {"sqlite3_bind_blob", x86_sqlite3_bind_blob},
    {"sqlite3_bind_text", x86_sqlite3_bind_text},
    {"sqlite3_create_function_v2", x86_sqlite3_create_function_v2},
    {"PHYSFS_mountIo", x86_PHYSFS_mountIo},
    {0, 0},
};
