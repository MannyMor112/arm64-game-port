/* kernel32_extra.c - remaining kernel32 surface: PE resources, global memory, sync/threads, file/time helpers. */
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "w32.h"

extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern __thread volatile uint64_t _asm_program_counter;

uint32_t w32_w2u_buf(uint32_t wsrc, char *dst, uint32_t cap);
uint32_t w32_u2w_buf(const char *src, uint32_t wdst, uint32_t wcap);
void w32_path_a(uint32_t g, char *out, size_t cap);
void w32_path_w(uint32_t g, char *out, size_t cap);
uint32_t w32_dup_guest(const char *s);
uint32_t w32_guest_alloc(uint32_t n);
void w32_a2u(uint32_t asrc, char *dst, size_t cap);
int w32_ht_add(void *obj, int kind);
void *w32_ht_get(uint32_t h);
int w32_ht_kind(uint32_t h);
void w32_ht_del(uint32_t h);
int32_t w32_call_guest(int32_t vma, int32_t a, int32_t b);
int32_t SetLastError(int32_t e);
int32_t GetFileAttributesA(int32_t name);
int32_t FindFirstFileA(int32_t pattern, int32_t data);
int32_t FindNextFileA(int32_t h, int32_t data);

/* ---- PE resources: FindResource/SizeofResource/LoadResource/LockResource return the raw bytes in mapped image ---- */
typedef struct { uint32_t ptr, size; } res_ent;
static res_ent res_tab[256];
static int nres;

static const w32_image *img_for_handle(uint32_t h) {
    for (int i = 0; i < w32_image_count; i++) {
        const w32_image *im = &w32_images[i];
        if (!h) { h = w32_images[0].base; }
        if (im->base == h) return im;
    }
    /* accept an address inside an image */
    for (int i = 0; i < w32_image_count; i++) {
        const w32_image *im = &w32_images[i];
        if (h >= im->base && h < im->base + im->size) return im;
    }
    return NULL;
}

static int res_name_matches(uint32_t field, uint32_t query, int *err) {
    *err = 0;
    if (field & 0x80000000u) {
        if (query <= 0xFFFFu) return 0;
        const char *q = (const char *)(uintptr_t)query;
        /* resource name string is UTF-16LE after a WORD length */
        uint32_t o = field & 0x7FFFFFFFu; /* caller passes absolute? no: caller passes directory-relative; handled below */
        (void)o; (void)q;
        return 1; /* fixed up by caller */
    }
    return (query == field);
}

/* real matcher using directory base */
static int res_match(uint32_t base, uint32_t field, uint32_t query) {
    if (field & 0x80000000u) {
        if (query <= 0xFFFFu) return 0;
        const uint8_t *p = (const uint8_t *)(uintptr_t)(base + (field & 0x7FFFFFFFu));
        uint16_t n = *(const uint16_t *)p;
        const char *q = (const char *)(uintptr_t)query;
        size_t qn = strlen(q);
        if (qn != n) return 0;
        for (int i = 0; i < n; i++) {
            char c = (char)*(const uint16_t *)(p + 2 + 2 * i);
            if (q[i] >= 'A' && q[i] <= 'Z') c = (char)((q[i] | 0x20));
            char qc = q[i] >= 'A' && q[i] <= 'Z' ? (char)(q[i] | 0x20) : q[i];
            if ((q[i] | 0x20) != (c | 0x20)) return 0;
        }
        return 1;
    }
    return query == (field & 0xFFFFu);
}

static uint32_t rsrc_find_dir(uint32_t rsrc_base, uint32_t dir_off, uint32_t query) {
    const uint8_t *dir = (const uint8_t *)(uintptr_t)(rsrc_base + dir_off);
    uint16_t named = *(const uint16_t *)(dir + 12);
    uint16_t ids = *(const uint16_t *)(dir + 14);
    int total = named + ids;
    for (int i = 0; i < total; i++) {
        const uint8_t *e = dir + 16 + 8 * i;
        uint32_t namef = *(const uint32_t *)e;
        uint32_t off = *(const uint32_t *)(e + 4);
        if (res_match(rsrc_base, namef, query)) return off;
    }
    return 0xFFFFFFFFu;
}

int32_t FindResourceA(int32_t hmod, int32_t name, int32_t type) {
    const w32_image *im = img_for_handle((uint32_t)hmod);
    if (!im) { im = &w32_images[0]; }
    uint32_t base = im->base;
    const uint8_t *dos = (const uint8_t *)(uintptr_t)base;
    if (dos[0] != 'M' || dos[1] != 'Z') return 0;
    uint32_t nt = *(const uint32_t *)(dos + 0x3c);
    uint32_t opt = base + nt + 0x18;
    uint32_t opt_magic = *(const uint16_t *)(uintptr_t)opt;
    if (opt_magic != 0x10b) return 0;
    uint32_t dd = opt + 96 + 2 * 8;             /* DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE] */
    uint32_t rsrc_rva = *(const uint32_t *)(uintptr_t)dd;
    uint32_t rsrc_size = *(const uint32_t *)(uintptr_t)(dd + 4);
    if (!rsrc_rva || !rsrc_size) return 0;
    uint32_t rb = base + rsrc_rva;
    uint32_t off = rsrc_find_dir(rb, 0, (uint32_t)type);
    if (off == 0xFFFFFFFFu) return 0;
    if (!(off & 0x80000000u)) return 0;
    off = rsrc_find_dir(rb, off & 0x7FFFFFFFu, (uint32_t)name);
    if (off == 0xFFFFFFFFu) return 0;
    if (!(off & 0x80000000u)) return 0;
    /* language directory: take first entry */
    const uint8_t *ldir = (const uint8_t *)(uintptr_t)(rb + (off & 0x7FFFFFFFu));
    uint16_t nent = *(const uint16_t *)(ldir + 12) + *(const uint16_t *)(ldir + 14);
    if (!nent) return 0;
    uint32_t doff = *(const uint32_t *)(ldir + 16 + 4);
    if (doff & 0x80000000u) return 0;
    const uint8_t *de = (const uint8_t *)(uintptr_t)(rb + doff);
    uint32_t drva = *(const uint32_t *)de;
    uint32_t dsize = *(const uint32_t *)(de + 4);
    uint32_t ptr = base + drva;
    for (int i = 0; i < nres; i++) if (res_tab[i].ptr == ptr) { return (int32_t)ptr; }
    if (nres < 256) { res_tab[nres].ptr = ptr; res_tab[nres].size = dsize; nres++; }
    if (getenv("W32_TRACE")) w32_log("FindResourceA(hmod=%#x, name=%#x, type=%#x) -> %#x size %u", hmod, name, type, ptr, dsize);
    return (int32_t)ptr;
}
int32_t SizeofResource(int32_t hmod, int32_t hres) {
    (void)hmod;
    for (int i = 0; i < nres; i++) if (res_tab[i].ptr == (uint32_t)hres) return (int32_t)res_tab[i].size;
    return 0;
}
int32_t LoadResource(int32_t hmod, int32_t hres) { (void)hmod; return hres; }
int32_t LockResource(int32_t hres) { return hres; }

/* ---- global memory handles: the handle is the guest address of the block ---- */
int32_t GlobalAlloc(int32_t flags, int32_t size) {
    (void)flags;
    if (size <= 0) size = 1;
    uint32_t p = w32_galloc((uint32_t)size);
    if (flags & 0x40) memset((void *)(uintptr_t)p, 0, (size_t)size);
    return (int32_t)p;
}
int32_t GlobalLock(int32_t h) { return h; }
int32_t GlobalUnlock(int32_t h) { (void)h; return 0; }
int32_t GlobalFree(int32_t h) { w32_gfree((uint32_t)h); return 0; }

/* ---- sync objects and threads ---- */
/* Real (host pthread backed) events, mutexes, semaphores and thread waits.  The engine starts a worker pool
 * and routinely blocks main-thread startup on events that the workers signal, so no-op stubs deadlock or race. */
typedef struct {
    int kind;                      /* 20 event, 21 mutex, 22 semaphore */
    pthread_mutex_t m;
    pthread_cond_t cv;
    int manual, signaled;          /* event */
    unsigned pulses; int waiters, release;   /* PulseEvent wakes only the threads waiting now */
    int count, maxcount;           /* semaphore */
    pthread_t owner;
    int recursion, owned;          /* mutex */
} wobj;

typedef struct {
    pthread_t tid;
    uint32_t start, arg;
    int done;
    int32_t exit_code;
    pthread_mutex_t m;
    pthread_cond_t cv;
    int suspend;                   /* honoured by the thread itself: at start, on self-suspend and in waits */
} wthread;
static __thread wthread *self_thread;
static void suspend_point(void) {
    wthread *t = self_thread;
    if (!t || !t->suspend) return;
    pthread_mutex_lock(&t->m);
    while (t->suspend) pthread_cond_wait(&t->cv, &t->m);
    pthread_mutex_unlock(&t->m);
}

#define MAX_NAMED_ITEMS 64
static struct { char name[256]; uint32_t handle; } named_items[MAX_NAMED_ITEMS];
static int nnamed_items;

static void named_lower(const char *in, char *buf, size_t cap) {
    if (!in) { if (cap) buf[0] = 0; return; }
    snprintf(buf, cap, "%s", in);
    for (char *q = buf; *q; q++) if (*q >= 'A' && *q <= 'Z') *q += 32;
}
static uint32_t named_item_find(const char *nm) {
    if (!nm || !*nm) return 0;
    for (int i = 0; i < nnamed_items; i++)
        if (!strcmp(named_items[i].name, nm)) return named_items[i].handle;
    return 0;
}
static void named_item_register(const char *nm, uint32_t h) {
    if (!nm || !*nm || nnamed_items >= MAX_NAMED_ITEMS) return;
    snprintf(named_items[nnamed_items].name, sizeof named_items[nnamed_items].name, "%s", nm);
    named_items[nnamed_items].handle = h;
    nnamed_items++;
}

static wobj *wobj_new(int kind) {
    wobj *o = calloc(1, sizeof *o);
    if (!o) return NULL;
    o->kind = kind;
    pthread_mutex_init(&o->m, NULL);
    pthread_cond_init(&o->cv, NULL);
    return o;
}

static void wait_deadline(struct timespec *ts, int32_t ms) {
    clock_gettime(CLOCK_REALTIME, ts);
    int64_t ns = (int64_t)ts->tv_nsec + (int64_t)((uint32_t)ms % 1000) * 1000000ll;
    ts->tv_sec += (uint32_t)ms / 1000 + (time_t)(ns / 1000000000ll);
    ts->tv_nsec = (long)(ns % 1000000000ll);
}
/* returns 1 on timeout */
static int wobj_wait_until(wobj *o, int32_t ms, const struct timespec *ts) {
    if (ms == -1) { pthread_cond_wait(&o->cv, &o->m); return 0; }
    return pthread_cond_timedwait(&o->cv, &o->m, ts) == ETIMEDOUT;
}

static int32_t wobj_wait(wobj *o, int32_t ms) {
    const int32_t WAIT_TIMEOUT = 0x102;
    struct timespec ts = {0};
    if (ms > 0 || ms < -1) wait_deadline(&ts, ms);
#define wobj_timedwait(O, MS) wobj_wait_until(O, MS, &ts)
    pthread_mutex_lock(&o->m);
    if (o->kind == 20) {
        unsigned seen = o->pulses;
        while (!o->signaled) {
            if (ms == 0) { pthread_mutex_unlock(&o->m); return WAIT_TIMEOUT; }
            o->waiters++;
            int late = wobj_timedwait(o, ms);
            o->waiters--;
            if (o->pulses != seen && o->release > 0) { o->release--; pthread_mutex_unlock(&o->m); return 0; }
            if (late && !o->signaled) { pthread_mutex_unlock(&o->m); return WAIT_TIMEOUT; }
        }
        if (!o->manual) o->signaled = 0;
        pthread_mutex_unlock(&o->m);
        return 0;
    }
    if (o->kind == 21) {
        pthread_t me = pthread_self();
        while (o->owned && !pthread_equal(o->owner, me)) {
            if (ms == 0) { pthread_mutex_unlock(&o->m); return WAIT_TIMEOUT; }
            if (wobj_timedwait(o, ms)) { pthread_mutex_unlock(&o->m); return WAIT_TIMEOUT; }
        }
        o->owned = 1; o->owner = me; o->recursion++;
        pthread_mutex_unlock(&o->m);
        return 0;
    }
    if (o->kind == 22) {
        while (o->count <= 0) {
            if (ms == 0) { pthread_mutex_unlock(&o->m); return WAIT_TIMEOUT; }
            if (wobj_timedwait(o, ms)) { pthread_mutex_unlock(&o->m); return WAIT_TIMEOUT; }
        }
        o->count--;
        pthread_mutex_unlock(&o->m);
        return 0;
    }
    pthread_mutex_unlock(&o->m);
    return 0;
}

/* Shared by CreateEventA (ANSI name) and CreateEventW (converted wide name). */
int32_t w32_event_create_hostname(const char *name, int32_t manual, int32_t init, int *existed) {
    char lower[256];
    named_lower(name, lower, sizeof lower);
    uint32_t h = lower[0] ? named_item_find(lower) : 0;
    if (h) { if (existed) *existed = 1; return (int32_t)h; }
    wobj *o = wobj_new(20);
    if (!o) return 0;
    o->manual = manual != 0;
    o->signaled = init != 0;
    h = (uint32_t)w32_ht_add(o, 20);
    named_item_register(lower, h);
    if (existed) *existed = 0;
    w32_log("CreateEvent(name=\"%s\", manual=%d, init=%d) -> h=%#x", name ? name : "", manual, init, h);
    return (int32_t)h;
}
int32_t w32_event_create_guest(int32_t gname, int32_t manual, int32_t init, int *existed) {
    char nm[256];
    if (gname) w32_a2u((uint32_t)gname, nm, sizeof nm); else nm[0] = 0;
    return w32_event_create_hostname(nm, manual, init, existed);
}

static int sync_pc_on(void) { static int v = -1; if (v < 0) { const char *e = getenv("FC3_SYNCPC"); v = e ? atoi(e) : 0; } return v; }
static int32_t force_set_handle(void) { static int v = -2; if (v == -2) { const char *e = getenv("FC3_FORCE_SET"); v = e ? (int32_t)strtoul(e, 0, 0) : -1; } return v; }
int32_t CreateEventA(int32_t sa, int32_t manual, int32_t init, int32_t name) {
    (void)sa;
    int existed = 0;
    int32_t h = w32_event_create_guest(name, manual, init, &existed);
    SetLastError(existed ? 183 : 0);
    if (sync_pc_on()) w32_log("CreateEventA(m=%d i=%d) -> h=%#x pc=%#llx tid=%lu", manual, init, h, (unsigned long long)_asm_program_counter, (unsigned long)pthread_self());
    return h;
}
int32_t SetEvent(int32_t h) {
    if (w32_ht_kind((uint32_t)h) == 20) {
        wobj *o = w32_ht_get((uint32_t)h);
        if (o) {
            pthread_mutex_lock(&o->m);
            o->signaled = 1;
            pthread_cond_broadcast(&o->cv);
            pthread_mutex_unlock(&o->m);
            if (w32_verbose > 1) w32_log("SetEvent(h=%#x)", h);
            if (sync_pc_on()) w32_log("SetEvent(h=%#x) pc=%#llx tid=%lu", h, (unsigned long long)_asm_program_counter, (unsigned long)pthread_self());
        }
    }
    return 1;
}
int32_t ResetEvent(int32_t h) {
    if (w32_ht_kind((uint32_t)h) == 20) {
        wobj *o = w32_ht_get((uint32_t)h);
        if (o) {
            pthread_mutex_lock(&o->m);
            o->signaled = 0;
            pthread_mutex_unlock(&o->m);
        }
    }
    return 1;
}
int32_t PulseEvent(int32_t h) {
    if (w32_ht_kind((uint32_t)h) == 20) {
        wobj *o = w32_ht_get((uint32_t)h);
        if (o) {
            pthread_mutex_lock(&o->m);
            o->signaled = 0;
            if (o->waiters) { o->pulses++; o->release = o->manual ? o->waiters : 1; pthread_cond_broadcast(&o->cv); }
            pthread_mutex_unlock(&o->m);
        }
    }
    return 1;
}
int32_t WaitForSingleObject(int32_t h, int32_t ms) {
    suspend_point();
    int kind = w32_ht_kind((uint32_t)h);
    if (kind == 20 || kind == 21 || kind == 22) {
        wobj *o = w32_ht_get((uint32_t)h);
        if (!o) return 0;
        if (ms != 0 && w32_verbose > 1) w32_log("WaitForSingleObject(h=%#x kind=%d ms=%d)", h, kind, ms);
        if (sync_pc_on() && ms != 0) w32_log("WaitForSingleObject(h=%#x ms=%d) pc=%#llx tid=%lu", h, ms, (unsigned long long)_asm_program_counter, (unsigned long)pthread_self());
        if (kind == 20 && force_set_handle() == h) {
            pthread_mutex_lock(&o->m); o->signaled = 1; pthread_cond_broadcast(&o->cv); pthread_mutex_unlock(&o->m);
            if (sync_pc_on()) w32_log("FORCE_SET(h=%#x)", h);
        }
        int32_t wr = wobj_wait(o, ms);
        if (ms != 0 && w32_verbose > 1) w32_log("WaitForSingleObject(h=%#x) -> %#x", h, wr);
        return wr;
    }
    if (kind == 23) {
        wthread *t = w32_ht_get((uint32_t)h);
        if (!t) return 0;
        pthread_mutex_lock(&t->m);
        if (t->done) { pthread_mutex_unlock(&t->m); return 0; }
        if (ms == 0) { pthread_mutex_unlock(&t->m); return 0x102; }
        if (ms == -1) {
            w32_log("WaitForSingleObject(thread h=%#x start=%#x arg=%#x) blocking", h, t->start, t->arg);
            while (!t->done) pthread_cond_wait(&t->cv, &t->m);
            w32_log("WaitForSingleObject(thread h=%#x start=%#x) done", h, t->start);
            pthread_mutex_unlock(&t->m);
            return 0;
        }
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        int64_t ns = (int64_t)ts.tv_nsec + (int64_t)(ms % 1000) * 1000000ll;
        ts.tv_sec += ms / 1000 + (time_t)(ns / 1000000000ll);
        ts.tv_nsec = (long)(ns % 1000000000ll);
        while (!t->done) {
            if (pthread_cond_timedwait(&t->cv, &t->m, &ts) == ETIMEDOUT) break;
        }
        int done = t->done;
        pthread_mutex_unlock(&t->m);
        return done ? 0 : 0x102;
    }
    return 0; /* non-waitable pseudo handles: treated as signaled */
}
int32_t WaitForMultipleObjects(int32_t n, int32_t hs, int32_t waitall, int32_t ms) {
    if (n <= 0) return 0x102;
    for (;;) {
        int all = 1;
        for (int i = 0; i < n; i++) {
            uint32_t h = *(const uint32_t *)(uintptr_t)(uint32_t)(hs + 4 * i);
            int32_t r = WaitForSingleObject((int32_t)h, 0);
            if (r == 0) {
                if (!waitall) return i;
            } else all = 0;
        }
        if (waitall && all) return 0;
        if (ms == 0) return 0x102;
        usleep(1000);
        if (ms > 0) { ms--; if (ms == 0) return 0x102; }
    }
}
/* named kernel objects (mutexes/events/semaphores): Windows semantics are that Open* returns NULL when the
 * object does not exist; only Create* creates it.  The engine uses OpenMutexA to enforce single-instance. */
int32_t CreateMutexA(int32_t sa, int32_t owner, int32_t name) {
    (void)sa;
    char nm[256];
    if (name) w32_a2u((uint32_t)name, nm, sizeof nm); else nm[0] = 0;
    char lower[256]; named_lower(nm, lower, sizeof lower);
    uint32_t h = lower[0] ? named_item_find(lower) : 0;
    int existed = h != 0;
    if (!h) {
        wobj *o = wobj_new(21);
        if (!o) return 0;
        if (owner) { o->owned = 1; o->owner = pthread_self(); o->recursion = 1; }
        h = (uint32_t)w32_ht_add(o, 21);
        named_item_register(lower, h);
    }
    SetLastError(existed ? 183 : 0);   /* ERROR_ALREADY_EXISTS */
    return (int32_t)h;
}
int32_t OpenMutexA(int32_t access, int32_t inherit, int32_t name) {
    (void)access; (void)inherit;
    char nm[256], lower[256];
    if (name) w32_a2u((uint32_t)name, nm, sizeof nm); else nm[0] = 0;
    named_lower(nm, lower, sizeof lower);
    uint32_t h = named_item_find(lower);
    if (!h) SetLastError(2);           /* ERROR_FILE_NOT_FOUND */
    return (int32_t)h;
}
int32_t ReleaseMutex(int32_t h) {
    if (w32_ht_kind((uint32_t)h) != 21) return 0;
    wobj *o = w32_ht_get((uint32_t)h);
    if (!o) return 0;
    pthread_mutex_lock(&o->m);
    int ok = 0;
    if (o->owned && pthread_equal(o->owner, pthread_self())) {
        if (--o->recursion <= 0) { o->owned = 0; o->recursion = 0; pthread_cond_broadcast(&o->cv); }
        ok = 1;
    }
    pthread_mutex_unlock(&o->m);
    return ok;
}
int32_t CreateSemaphoreA(int32_t sa, int32_t init, int32_t maxc, int32_t name) {
    (void)sa;
    char nm[256];
    if (name) w32_a2u((uint32_t)name, nm, sizeof nm); else nm[0] = 0;
    char lower[256]; named_lower(nm, lower, sizeof lower);
    uint32_t h = lower[0] ? named_item_find(lower) : 0;
    int existed = h != 0;
    if (!h) {
        wobj *o = wobj_new(22);
        if (!o) return 0;
        o->count = init; o->maxcount = maxc;
        h = (uint32_t)w32_ht_add(o, 22);
        named_item_register(lower, h);
    }
    SetLastError(existed ? 183 : 0);
    return (int32_t)h;
}
int32_t ReleaseSemaphore(int32_t h, int32_t count, int32_t prev) {
    if (w32_ht_kind((uint32_t)h) != 22) return 0;
    wobj *o = w32_ht_get((uint32_t)h);
    if (!o) return 0;
    pthread_mutex_lock(&o->m);
    if (prev) *(uint32_t *)(uintptr_t)(uint32_t)prev = (uint32_t)o->count;
    o->count += count;
    if (o->maxcount && o->count > o->maxcount) o->count = o->maxcount;
    pthread_cond_broadcast(&o->cv);
    pthread_mutex_unlock(&o->m);
    return 1;
}

void w32_thread_teardown(void);
static void *wthread_tramp(void *p) {
    wthread *t = p;
    w32_thread_setup();
    self_thread = t;
    suspend_point();
    int32_t r = w32_call_guest((int32_t)t->start, (int32_t)t->arg, 0);
    w32_thread_teardown();
    pthread_mutex_lock(&t->m);
    t->exit_code = r;
    t->done = 1;
    pthread_cond_broadcast(&t->cv);
    pthread_mutex_unlock(&t->m);
    return NULL;
}

static __thread int start_suspended;
int32_t w32_thread_start(int32_t start, int32_t arg, int32_t tid_out) {
    wthread *t = calloc(1, sizeof *t);
    if (!t) return 0;
    t->suspend = start_suspended;
    t->start = (uint32_t)start; t->arg = (uint32_t)arg;
    pthread_mutex_init(&t->m, NULL);
    pthread_cond_init(&t->cv, NULL);
    if (pthread_create(&t->tid, NULL, wthread_tramp, t) != 0) { free(t); return 0; }
    if (tid_out) *(uint32_t *)(uintptr_t)(uint32_t)tid_out = (uint32_t)(uintptr_t)t->tid;
    int32_t hh = w32_ht_add(t, 23);
    w32_log("CreateThread(start=%#x, arg=%#x) -> h=%#x pc=%#llx", start, arg, hh, (unsigned long long)_asm_program_counter);
    return hh;
}
int32_t CreateThread(int32_t sa, int32_t stack, int32_t start, int32_t arg, int32_t flags, int32_t tid_out) {
    (void)sa; (void)stack;
    start_suspended = (flags & 4) != 0;
    int32_t h = w32_thread_start(start, arg, tid_out);
    start_suspended = 0;
    return h;
}
int32_t ExitThread(int32_t code) {
    wthread *t = self_thread;
    if (t) { pthread_mutex_lock(&t->m); t->exit_code = code; t->done = 1; pthread_cond_broadcast(&t->cv); pthread_mutex_unlock(&t->m); }
    w32_thread_teardown();
    pthread_exit(NULL); return 0;
}
int32_t GetExitCodeThread(int32_t h, int32_t out) {
    if (w32_ht_kind((uint32_t)h) == 23) {
        wthread *t = w32_ht_get((uint32_t)h);
        if (t) {
            pthread_mutex_lock(&t->m);
            uint32_t v = t->done ? (uint32_t)t->exit_code : 259u;
            pthread_mutex_unlock(&t->m);
            if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = v;
            return 1;
        }
    }
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0;
    return 1;
}
int32_t OpenThread(int32_t access, int32_t inherit, int32_t tid) { (void)access;(void)inherit;(void)tid; return w32_ht_add((void *)(uintptr_t)4, 23); }
int32_t GetThreadContext(int32_t h, int32_t ctx) { (void)h;(void)ctx; return 1; }
int32_t SetThreadContext(int32_t h, int32_t ctx) { (void)h;(void)ctx; return 1; }
int32_t SuspendThread(int32_t h) {
    wthread *t = w32_ht_kind((uint32_t)h) == 23 ? w32_ht_get((uint32_t)h) : self_thread;
    if (!t || (uintptr_t)t < 4096) return -1;
    pthread_mutex_lock(&t->m); int prev = t->suspend++; pthread_mutex_unlock(&t->m);
    if (t == self_thread) suspend_point();
    return prev;
}
int32_t ResumeThread(int32_t h) {
    wthread *t = w32_ht_kind((uint32_t)h) == 23 ? w32_ht_get((uint32_t)h) : NULL;
    if (!t || (uintptr_t)t < 4096) return -1;
    pthread_mutex_lock(&t->m); int prev = t->suspend; if (prev) t->suspend--;
    pthread_cond_broadcast(&t->cv); pthread_mutex_unlock(&t->m);
    return prev;
}
int32_t SetProcessAffinityMask(int32_t h, int32_t mask) { (void)h;(void)mask; return 1; }
int32_t GetProcessAffinityMask(int32_t h, int32_t proc, int32_t sys) {
    (void)h;
    if (proc) *(uint32_t *)(uintptr_t)(uint32_t)proc = 3;
    if (sys) *(uint32_t *)(uintptr_t)(uint32_t)sys = 3;
    return 1;
}
int32_t SetThreadAffinityMask(int32_t h, int32_t mask) { (void)h;(void)mask; return 1; }
int32_t SetThreadPriority(int32_t h, int32_t p) { (void)h;(void)p; return 1; }
int32_t SetThreadPriorityBoost(int32_t h, int32_t d) { (void)h;(void)d; return 1; }
int32_t SetThreadIdealProcessor(int32_t h, int32_t p) { (void)h;(void)p; return 0; }

/* ---- files: wide and extra ---- */
/* GetModuleHandleExA(flags, name, out): FROM_ADDRESS(4) resolves an address inside an image */
int32_t GetModuleHandleExA(int32_t flags, int32_t name, int32_t out) {
    uint32_t base = 0;
    if (!name && !(flags & 4)) base = w32_images[0].base;
    else if (flags & 4) {
        for (int i = 0; i < w32_image_count; i++) {
            const w32_image *im = &w32_images[i];
            if ((uint32_t)name >= im->base && (uint32_t)name < im->base + im->size) { base = im->base; break; }
        }
    } else {
        char b[256]; w32_a2u((uint32_t)name, b, sizeof b);
        for (int i = 0; i < w32_image_count; i++) {
            if (!strcasecmp(w32_images[i].file, b) ||
                (!strncasecmp(w32_images[i].file, b, strlen(b)) && strlen(b) > 0)) { base = w32_images[i].base; break; }
        }
    }
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = base;
    if (getenv("W32_TRACE")) w32_log("GetModuleHandleExA(flags=%#x, name=%#x) -> %#x", flags, name, base);
    return base != 0;
}
int32_t GetFileAttributesW(int32_t name) {
    char path[1024];
    w32_path_w((uint32_t)name, path, sizeof path);
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    return S_ISDIR(st.st_mode) ? 0x10 : 0x80;
}
int32_t SetFileAttributesW(int32_t n, int32_t a) {
    char path[1024]; w32_path_w((uint32_t)n, path, sizeof path);
    (void)a;
    return chmod(path, 0644) == 0;
}
int32_t DeleteFileW(int32_t name) {
    char path[1024]; w32_path_w((uint32_t)name, path, sizeof path);
    return remove(path) == 0;
}
int32_t CreateDirectoryW(int32_t name, int32_t sa) {
    (void)sa;
    char path[1024]; w32_path_w((uint32_t)name, path, sizeof path);
    return mkdir(path, 0755) == 0;
}
int32_t RemoveDirectoryA(int32_t name) {
    char path[1024]; w32_path_a((uint32_t)name, path, sizeof path);
    return rmdir(path) == 0;
}
int32_t RemoveDirectoryW(int32_t name) {
    char path[1024]; w32_path_w((uint32_t)name, path, sizeof path);
    return rmdir(path) == 0;
}
int32_t MoveFileA(int32_t oldn, int32_t newn) {
    char a[1024], b[1024]; w32_path_a((uint32_t)oldn, a, sizeof a); w32_path_a((uint32_t)newn, b, sizeof b);
    return rename(a, b) == 0;
}
int32_t MoveFileW(int32_t oldn, int32_t newn) {
    char a[1024], b[1024]; w32_path_w((uint32_t)oldn, a, sizeof a); w32_path_w((uint32_t)newn, b, sizeof b);
    return rename(a, b) == 0;
}
int32_t CopyFileA(int32_t oldn, int32_t newn, int32_t fail) {
    (void)fail;
    char a[1024], b[1024]; w32_path_a((uint32_t)oldn, a, sizeof a); w32_path_a((uint32_t)newn, b, sizeof b);
    FILE *fi = fopen(a, "rb"); if (!fi) return 0;
    FILE *fo = fopen(b, "wb"); if (!fo) { fclose(fi); return 0; }
    char buf[4096]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, fi)) > 0) fwrite(buf, 1, n, fo);
    fclose(fi); fclose(fo); return 1;
}
int32_t CopyFileW(int32_t oldn, int32_t newn, int32_t fail) {
    (void)fail;
    char a[1024], b[1024]; w32_path_w((uint32_t)oldn, a, sizeof a); w32_path_w((uint32_t)newn, b, sizeof b);
    FILE *fi = fopen(a, "rb"); if (!fi) return 0;
    FILE *fo = fopen(b, "wb"); if (!fo) { fclose(fi); return 0; }
    char buf[4096]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, fi)) > 0) fwrite(buf, 1, n, fo);
    fclose(fi); fclose(fo); return 1;
}
int32_t GetFileSizeEx(int32_t h, int32_t out) {
    int fd = (int)(intptr_t)w32_ht_get((uint32_t)h);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) return 0;
    if (out) *(uint64_t *)(uintptr_t)(uint32_t)out = (uint64_t)st.st_size;
    return 1;
}
int32_t SetFilePointerEx(int32_t h, int32_t lo, int32_t hi, int32_t out, int32_t method) {
    int fd = (int)(intptr_t)w32_ht_get((uint32_t)h);
    if (fd < 0) return 0;
    int64_t off = (int64_t)((uint32_t)lo) | ((int64_t)(uint32_t)hi << 32);
    int whence = method == 1 ? SEEK_CUR : method == 2 ? SEEK_END : SEEK_SET;
    off_t r = lseek(fd, (off_t)off, whence);
    if (r == (off_t)-1) return 0;
    if (out) *(uint64_t *)(uintptr_t)(uint32_t)out = (uint64_t)r;
    return 1;
}
static void put_time(uint32_t out, struct timespec t) {
    uint64_t v = 116444736000000000ull + (uint64_t)t.tv_sec * 10000000ull + (uint64_t)t.tv_nsec / 100; if (out) memcpy((void *)(uintptr_t)out, &v, 8);
}
int32_t GetFileTime(int32_t h, int32_t ct, int32_t at, int32_t wt) {
    int fd = (int)(intptr_t)w32_ht_get((uint32_t)h); struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) return 0;
    put_time((uint32_t)ct, st.st_mtim); put_time((uint32_t)at, st.st_atim); put_time((uint32_t)wt, st.st_mtim);
    return 1;
}
int32_t GetFileInformationByHandle(int32_t h, int32_t out) {
    int fd = (int)(intptr_t)w32_ht_get((uint32_t)h);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) return 0;
    if (out) {
        uint32_t *o = (uint32_t *)(uintptr_t)(uint32_t)out;
        memset(o, 0, 52);
        o[0] = 0x80; put_time((uint32_t)out + 4, st.st_mtim); put_time((uint32_t)out + 12, st.st_atim); put_time((uint32_t)out + 20, st.st_mtim);
        o[8] = (uint32_t)(st.st_size >> 32); o[9] = (uint32_t)st.st_size;
        o[10] = 1; o[11] = 1;
    }
    return 1;
}
int32_t GetFileAttributesExW(int32_t name, int32_t level, int32_t out) {
    (void)level;
    char path[1024]; w32_path_w((uint32_t)name, path, sizeof path);
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    if (out) {
        uint32_t *o = (uint32_t *)(uintptr_t)(uint32_t)out;
        memset(o, 0, 36);
        o[0] = S_ISDIR(st.st_mode) ? 0x10 : 0x80;
        o[7] = (uint32_t)(st.st_size >> 32); o[8] = (uint32_t)st.st_size;
    }
    return 1;
}
int32_t FindFirstFileW(int32_t pattern, int32_t data) {
    char p[1024]; w32_path_w((uint32_t)pattern, p, sizeof p);
    uint32_t ag = w32_dup_guest(p);
    int32_t h = FindFirstFileA((int32_t)ag, data);
    return h;
}
int32_t FindNextFileW(int32_t h, int32_t data) { return FindNextFileA(h, data); }

int32_t GetPrivateProfileStringW(int32_t app, int32_t key, int32_t def, int32_t buf, int32_t n, int32_t file) {
    (void)app; (void)key; (void)file;
    char d[1024] = "";
    if (def) w32_w2u_buf((uint32_t)def, d, sizeof d);
    return (int32_t)w32_u2w_buf(d, (uint32_t)buf, (uint32_t)n);
}

int32_t GetLogicalDriveStringsA(int32_t n, int32_t buf) {
    const char *s = "C:\\\0\0";
    if (n < 6) return 0;
    memcpy((void *)(uintptr_t)(uint32_t)buf, s, 6);
    return 4;
}
int32_t GetDiskFreeSpaceExA(int32_t dir, int32_t avail, int32_t total, int32_t freeb) {
    (void)dir;
    uint64_t v = 24ull << 30;
    if (avail) *(uint64_t *)(uintptr_t)(uint32_t)avail = v;
    if (total) *(uint64_t *)(uintptr_t)(uint32_t)total = v;
    if (freeb) *(uint64_t *)(uintptr_t)(uint32_t)freeb = v;
    return 1;
}
int32_t GetSystemPowerStatus(int32_t out) {
    if (out) {
        uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)out;
        memset(p, 0, 12);
        p[0] = 1;          /* ACLineStatus: online */
        p[1] = 0x80;       /* BatteryFlag: no system battery */
        p[2] = 255;        /* BatteryLifePercent: unknown */
    }
    return 1;
}
int32_t w32_old_SleepEx(int32_t ms, int32_t alert) { (void)alert; if (ms > 0) usleep((useconds_t)ms * 1000); return 0; }
int32_t ExpandEnvironmentStringsA(int32_t src, int32_t dst, int32_t n) {
    char b[1024]; w32_a2u((uint32_t)src, b, sizeof b);
    size_t l = strlen(b) + 1;
    if ((size_t)n >= l) memcpy((void *)(uintptr_t)(uint32_t)dst, b, l);
    return (int32_t)l;
}
int32_t GlobalMemoryStatus(int32_t out) {
    if (out) {
        uint32_t *o = (uint32_t *)(uintptr_t)(uint32_t)out;
        memset(o, 0, 32);
        o[0] = 32; o[1] = 50; o[2] = 0x80000000u; o[3] = 0x40000000u;
        o[4] = 0x80000000u; o[5] = 0x40000000u; o[6] = 0x80000000u; o[7] = 0x40000000u;
    }
    return 0;
}
int32_t FlushConsoleInputBuffer(int32_t h) { (void)h; return 1; }
int32_t SetEnvironmentVariableW(int32_t name, int32_t val) { (void)name; (void)val; return 1; }
int32_t GetTimeZoneInformation(int32_t out) { if (out) memset((void *)(uintptr_t)(uint32_t)out, 0, 172); return 0; }
int32_t GetComputerNameExA(int32_t fmt, int32_t buf, int32_t size) {
    (void)fmt;
    const char *n = "FC3-ARM64";
    uint32_t l = (uint32_t)strlen(n) + 1;
    if (buf && size) { uint32_t cp = *(uint32_t *)(uintptr_t)(uint32_t)size; if (cp >= l) memcpy((void *)(uintptr_t)(uint32_t)buf, n, l); }
    if (size) *(uint32_t *)(uintptr_t)(uint32_t)size = l;
    return 1;
}
int32_t LocalFree(int32_t h) { w32_gfree((uint32_t)h); return 0; }
int32_t lstrlenW(int32_t s) {
    int n = 0;
    if (s) while (*(const uint16_t *)(uintptr_t)(uint32_t)(s + 2 * n)) n++;
    return n;
}
int32_t DebugBreak(void) { return 0; }

/* FILETIME is 100ns since 1601; SYSTEMTIME is 16 bytes */
static void filetime_to_systemtime(uint64_t ft, uint16_t *o) {
    uint64_t secs = ft / 10000000ull;
    if (secs < 11644473600ull) secs = 0; else secs -= 11644473600ull;
    time_t t = (time_t)secs;
    struct tm g; gmtime_r(&t, &g);
    o[0] = (uint16_t)(g.tm_year + 1900); o[1] = (uint16_t)(g.tm_mon + 1); o[2] = (uint16_t)g.tm_wday;
    o[3] = (uint16_t)g.tm_mday; o[4] = (uint16_t)g.tm_hour; o[5] = (uint16_t)g.tm_min;
    o[6] = (uint16_t)g.tm_sec; o[7] = 0;
}
int32_t FileTimeToLocalFileTime(int32_t in, int32_t out) {
    if (in && out) *(uint64_t *)(uintptr_t)(uint32_t)out = *(const uint64_t *)(uintptr_t)(uint32_t)in;
    return 1;
}
int32_t FileTimeToSystemTime(int32_t in, int32_t out) {
    if (in && out) filetime_to_systemtime(*(const uint64_t *)(uintptr_t)(uint32_t)in, (uint16_t *)(uintptr_t)(uint32_t)out);
    return 1;
}
int32_t SystemTimeToFileTime(int32_t in, int32_t out) {
    if (in && out) {
        const uint16_t *s = (const uint16_t *)(uintptr_t)(uint32_t)in;
        struct tm g; memset(&g, 0, sizeof g);
        g.tm_year = s[0] - 1900; g.tm_mon = s[1] - 1; g.tm_mday = s[3]; g.tm_hour = s[4]; g.tm_min = s[5]; g.tm_sec = s[6];
        time_t t = timegm(&g);
        *(uint64_t *)(uintptr_t)(uint32_t)out = ((uint64_t)t + 11644473600ull) * 10000000ull;
    }
    return 1;
}
int32_t DeviceIoControl(int32_t h, int32_t code, int32_t inb, int32_t insz, int32_t outb, int32_t outsz, int32_t ret, int32_t ov) {
    (void)h;(void)code;(void)inb;(void)insz;(void)outb;(void)outsz;(void)ov;
    if (ret) *(uint32_t *)(uintptr_t)(uint32_t)ret = 0;
    return 1;
}
int32_t ReadDirectoryChangesW(int32_t h, int32_t buf, int32_t n, int32_t sub, int32_t filter, int32_t ret, int32_t ov, int32_t routine) {
    (void)h;(void)buf;(void)n;(void)sub;(void)filter;(void)ov;(void)routine;
    if (ret) *(uint32_t *)(uintptr_t)(uint32_t)ret = 0;
    return 0;
}
int32_t CreateNamedPipeA(int32_t name, int32_t om, int32_t pm, int32_t mi, int32_t osz, int32_t isz, int32_t to, int32_t sa) {
    (void)name;(void)om;(void)pm;(void)mi;(void)osz;(void)isz;(void)to;(void)sa;
    return w32_ht_add((void *)(uintptr_t)5, 25);
}
int32_t ConnectNamedPipe(int32_t h, int32_t ov) { (void)h;(void)ov; return 1; }
int32_t DisconnectNamedPipe(int32_t h) { (void)h; return 1; }
int32_t PeekNamedPipe(int32_t h, int32_t buf, int32_t n, int32_t got, int32_t avail, int32_t remain) {
    (void)h;(void)buf;(void)n;(void)remain;
    if (got) *(uint32_t *)(uintptr_t)(uint32_t)got = 0;
    if (avail) *(uint32_t *)(uintptr_t)(uint32_t)avail = 0;
    return 1;
}
int32_t GetNamedPipeHandleStateA(int32_t h, int32_t state, int32_t inst, int32_t mc, int32_t cd, int32_t user, int32_t n) {
    (void)h;(void)inst;(void)mc;(void)cd;(void)user;(void)n;
    if (state) *(uint32_t *)(uintptr_t)(uint32_t)state = 0;
    return 1;
}
int32_t SetNamedPipeHandleState(int32_t h, int32_t mode, int32_t mc, int32_t cd) { (void)h;(void)mode;(void)mc;(void)cd; return 1; }
int32_t GetUserDefaultLangID(void) { return 0x0409; }

int32_t FormatMessageA(int32_t flags, int32_t src, int32_t msgid, int32_t lang, int32_t buf, int32_t n, int32_t args) {
    (void)src; (void)lang; (void)args;
    const char *t = "Windows error";
    if (!(flags & 0x1000)) { /* FORMAT_MESSAGE_ALLOCATE_BUFFER: caller passes char ** */
        uint32_t p = w32_guest_alloc(32);
        snprintf((char *)(uintptr_t)p, 32, "error %u", (unsigned)msgid);
        if (buf) *(uint32_t *)(uintptr_t)(uint32_t)buf = p;
        return (int32_t)strlen((char *)(uintptr_t)p) + 1;
    }
    if (buf && n > 0) snprintf((char *)(uintptr_t)(uint32_t)buf, (size_t)n, "%s", t);
    return (int32_t)strlen(t) + 1;
}
int32_t DuplicateHandle(int32_t srcproc, int32_t srch, int32_t dstproc, int32_t out, int32_t access,
                        int32_t inherit, int32_t opts) {
    (void)srcproc; (void)dstproc; (void)access; (void)inherit; (void)opts;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = (uint32_t)srch;
    return 1;
}
