/* rt32.c - w32 runtime core: 32-bit guest address space, multi-image PE mapping, import binding, estack.
 *
 * Every guest pointer is a real 32-bit value: images are mapped at their build-time load base (< 4 GiB), the
 * estack and the guest heap live inside the reserved arena, and shims only ever hand out arena addresses.
 */
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <pthread.h>
#include <setjmp.h>

#include "w32.h"

extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, __fs_base, __gs_base;
extern __thread volatile uint8_t fptop; extern __thread volatile uint16_t fpu_cw, fpu_sw;
extern __thread volatile uint8_t cf, af, pf, zf, sf, of, df;
extern __thread volatile uint64_t _asm_program_counter;
extern uintptr_t w32_thunk_tab[];
extern const uint32_t w32_report_out_rva, w32_report_dout_rva, w32_report_fout_rva;

static size_t arena_size = 0x50000000ull;   /* default 0x20000000..0x70000000 (stub window starts at 0x70000000) */
static uint32_t arena_base = W32_ARENA_BASE;
static uint32_t heap_top_dyn;
static uint32_t heap_start_dyn, heap_used_before;
static unsigned heap_logged_mb;
static __thread uint32_t estack_top_dyn;
static const char *gamedir;

int32_t f_entry(void);
void w32_set_gamedir(const char *d);
void kernel32_register_module(const char *file, uint32_t base);
uint32_t w32_data_init(const char *name);

int w32_verbose = 1;

void w32_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    flockfile(stderr);
    fputs("[w32] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    funlockfile(stderr);
    va_end(ap);
}

void w32_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    flockfile(stderr);
    fputs("[w32 FATAL] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    funlockfile(stderr);
    va_end(ap);
    fflush(stderr);
    _exit(3);
}

/* ------------------------------------------------------------------ arena / heap */
typedef struct { uint64_t lo, hi; } w32_iv;
static int iv_cmp(const void *a, const void *b) {
    const w32_iv *x = a, *y = b;
    return x->lo < y->lo ? -1 : x->lo > y->lo ? 1 : 0;
}
/* Read the host's own mappings so the guest arena can be placed in a free low-4 GiB gap (Android already has
 * ART's region space at 0x12c00000..0x52c00000 and boot images near 0x6f000000..0x72000000). */
static int read_maps(w32_iv *out, int max) {
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return 0;
    char line[512];
    int n = 0;
    while (n < max && fgets(line, sizeof line, f)) {
        unsigned long long a, b;
        if (sscanf(line, "%llx-%llx", &a, &b) == 2 && b > a) { out[n].lo = a; out[n].hi = b; n++; }
    }
    fclose(f);
    return n;
}
static int range_is_free(const w32_iv *maps, int nmaps, uint64_t lo, uint64_t hi) {
    for (int i = 0; i < nmaps; i++) if (maps[i].lo < hi && lo < maps[i].hi) return 0;
    for (int i = 0; i < w32_image_count; i++) {
        uint64_t ib = w32_images[i].base, ie = ib + w32_images[i].size;
        if (ib < hi && lo < ie) return 0;
    }
    return 1;
}
/* More heap regions, used one after another when the first is full: every free gap of 32 MB or more below 2 GiB. Which gaps exist
 * differs between Android versions: one phone had 0x01f00000..0x12b00000 free, the same phone on Android 17 has ART on 0x02000000..0x48200000
 * and only 0x75dbc000..0x80000000 left. The stub window (W32_STUB_BASE) and the pseudo module bases (0x7B......) are only numbers, but
 * a block there could be mistaken for one of them. */
#define MORE_MAX 4
static struct { uint32_t lo, size; } more[MORE_MAX]; static int n_more, cur_more = -1;
static uint32_t cur_floor;
static void reserve_gap(uint64_t lo, uint64_t hi) {
    lo = (lo + 0x1FFFFF) & ~0xFFFFFull; hi = hi > 0x100000 ? (hi - 0x80000) & ~0xFFFFFull : 0;
    if (hi < lo + (32u << 20) || n_more == MORE_MAX) return;
    void *p = mmap((void *)(uintptr_t)lo, hi - lo, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED || (uintptr_t)p != lo) { if (p != MAP_FAILED) munmap(p, hi - lo); return; }
    more[n_more].lo = (uint32_t)lo; more[n_more++].size = (uint32_t)(hi - lo);
    w32_log("heap region %d: %#llx..%#llx (%u MB)", n_more + 1, (unsigned long long)lo, (unsigned long long)hi, (unsigned)((hi - lo) >> 20));
}
/* Direct3D resource copies above 2 GiB: the guest only writes them through Lock pointers, so they do not have to use up its own
 * address space. First fit in 16 KiB pages; freed pages go back to the system and read as zero again. */
#define RES_PAGE 0x4000u
static uint32_t res_base, res_pages, res_hint, res_live; static uint32_t *res_len; static uint8_t *res_used;
static pthread_mutex_t res_lock = PTHREAD_MUTEX_INITIALIZER;
static void find_regions(void) {
    static w32_iv m[8192]; int n = read_maps(m, 8000);
    for (int i = 0; i < w32_image_count && n < 8190; i++, n++) { m[n].lo = w32_images[i].base & ~0xFFFFull; m[n].hi = w32_images[i].base + (uint64_t)w32_images[i].size + 0x10000; }
    m[n].lo = W32_STUB_BASE; m[n++].hi = W32_STUB_BASE + 0x200000u;
    m[n].lo = 0x7B000000u; m[n++].hi = 0x7C000000u;
    qsort(m, n, sizeof m[0], iv_cmp);
    uint64_t cur = 0x100000, rlo = 0, rsz = 0;
    for (int i = 0; i <= n && cur < 0x7FFF0000ull; i++) {
        uint64_t a = i < n && m[i].lo < 0x7FFF0000ull ? m[i].lo : 0x7FFF0000ull;
        if (a > cur && arena_size < 0x40000000u) reserve_gap(cur, a);
        if (i < n && m[i].hi > cur) cur = m[i].hi;
    }
    cur = 0x80100000ull;
    for (int i = 0; i <= n && cur < 0xF0000000ull; i++) {
        uint64_t a = i < n && m[i].lo < 0xF0000000ull ? m[i].lo : 0xF0000000ull;
        if (a > cur && a - cur > rsz) { rlo = cur; rsz = a - cur; }
        if (i < n && m[i].hi > cur) cur = m[i].hi;
    }
    rlo = (rlo + 0x1FFFFF) & ~0xFFFFFull; rsz = rsz > 0x300000 ? (rsz - 0x200000) & ~0xFFFFFull : 0;
    if (rsz > 0x40000000u) { rlo += (rsz - 0x40000000u) & ~0xFFFFFull; rsz = 0x40000000u; }      /* leave the rest: ART puts large objects below 4 GiB */
    else rsz = rsz / 4 * 3 & ~0xFFFFFull;
    if (rsz < 64u << 20 || getenv("W32_NO_HIGH")) return;
    void *p = mmap((void *)(uintptr_t)rlo, rsz, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED || (uintptr_t)p != rlo) { if (p != MAP_FAILED) munmap(p, rsz); return; }
    res_base = (uint32_t)rlo; res_pages = (uint32_t)(rsz / RES_PAGE);
    res_len = calloc(res_pages, sizeof *res_len); res_used = calloc(res_pages, 1);
    w32_log("graphics copies: %#x..%#llx (%u MB)", res_base, (unsigned long long)(rlo + rsz), (unsigned)(rsz >> 20));
}
uint32_t w32_res_alloc(uint32_t n) {        /* zeroed */
    uint32_t need = (n + RES_PAGE - 1) / RES_PAGE, a = 0;
    if (n >= RES_PAGE && res_pages && need <= res_pages) {
        pthread_mutex_lock(&res_lock);
        for (uint32_t i = res_hint, run = 0, first = 1; i < res_pages; i++) {
            if (res_used[i]) { run = 0; continue; }
            if (first) { res_hint = i; first = 0; }
            if (++run < need) continue;
            i -= need - 1; a = res_base + i * RES_PAGE;
            if (mprotect((void *)(uintptr_t)a, (size_t)need * RES_PAGE, PROT_READ | PROT_WRITE)) { a = 0; break; }
            memset(res_used + i, 1, need); res_len[i] = need; res_live += need; break;
        }
        pthread_mutex_unlock(&res_lock);
        if (a) return a;
    }
    a = w32_galloc(n ? n : 4); memset((void *)(uintptr_t)a, 0, n ? n : 4);
    return a;
}
void w32_res_free(uint32_t a) {
    if (!res_pages || a < res_base || a - res_base >= res_pages * RES_PAGE) { w32_gfree(a); return; }
    uint32_t i = (a - res_base) / RES_PAGE;
    pthread_mutex_lock(&res_lock);
    uint32_t k = res_len[i];
    if (k) {
        madvise((void *)(uintptr_t)a, (size_t)k * RES_PAGE, MADV_DONTNEED); mprotect((void *)(uintptr_t)a, (size_t)k * RES_PAGE, PROT_NONE);
        memset(res_used + i, 0, k); res_len[i] = 0; res_live -= k; if (i < res_hint) res_hint = i;
    }
    pthread_mutex_unlock(&res_lock);
}
unsigned w32_res_mb(void) { return res_live / (0x100000u / RES_PAGE); }
/* W32_FAKE_MAPS=lo-hi,lo-hi (hex): occupy ranges first, to run a host build in the memory layout of a phone */
static void fake_maps(void) {
    const char *e = getenv("W32_FAKE_MAPS"); unsigned long long a, b; int k;
    while (e && sscanf(e, "%llx-%llx%n", &a, &b, &k) == 2) {
        if (mmap((void *)(uintptr_t)a, b - a, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0) == MAP_FAILED) w32_log("fake map %llx: %s", a, strerror(errno));
        e += k; if (*e == ',') e++;
    }
}
void *w32_map_arena(void) {
    static w32_iv maps[8192];
    fake_maps();
    int nmaps = read_maps(maps, 8192);
    uint32_t base = 0, span = 0;
    void *p = MAP_FAILED;
    if (range_is_free(maps, nmaps, W32_ARENA_BASE, (uint64_t)W32_ARENA_BASE + arena_size)) {
        base = W32_ARENA_BASE; span = (uint32_t)arena_size;
        p = mmap((void *)(uintptr_t)base, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (p != MAP_FAILED && (uintptr_t)p != base) { munmap(p, span); p = MAP_FAILED; }
    }
    if (p == MAP_FAILED) {
        /* collect occupied intervals below the stub window, including the images that will be mapped next */
        static w32_iv occ[16384];
        int n = 0;
        for (int i = 0; i < nmaps && n < 16000; i++)
            if (maps[i].lo < 0x70000000ull) { occ[n].lo = maps[i].lo; occ[n].hi = maps[i].hi > 0x70000000ull ? 0x70000000ull : maps[i].hi; n++; }
        for (int i = 0; i < w32_image_count && n < 16384; i++) {
            uint64_t ib = w32_images[i].base, ie = ib + w32_images[i].size;
            if (ib < 0x70000000ull) { occ[n].lo = ib; occ[n].hi = ie > 0x70000000ull ? 0x70000000ull : ie; n++; }
        }
        qsort(occ, n, sizeof occ[0], iv_cmp);
        /* merge overlapping intervals and find the largest free gap in [0x10000, 0x70000000) */
        uint64_t cur = 0x10000, best_lo = 0, best_sz = 0;
        for (int i = 0; i <= n; i++) {
            uint64_t lo = i < n ? occ[i].lo : 0x70000000ull;
            uint64_t hi = i < n ? occ[i].hi : 0x70000000ull;
            if (lo > 0x70000000ull) lo = 0x70000000ull;
            if (lo > cur) {
                uint64_t sz = lo - cur;
                if (sz > best_sz) { best_sz = sz; best_lo = cur; }
            }
            if (hi > cur) cur = hi;
            if (cur >= 0x70000000ull) break;
        }
        if (best_sz >= 0x04000000ull) {
            best_lo = (best_lo + 0xFFF) & ~0xFFFull;
            uint64_t best_hi = best_lo + (best_sz & ~0xFFFull);
            best_sz = best_hi - best_lo;
            base = (uint32_t)best_lo; span = (uint32_t)best_sz;
            p = mmap((void *)(uintptr_t)base, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
            if (p != MAP_FAILED && (uintptr_t)p != base) { munmap(p, span); p = MAP_FAILED; }
        }
    }
    if (p == MAP_FAILED || (uintptr_t)p != base)
        w32_fatal("arena reservation failed (classic %#x or low gap; %s)", (unsigned)W32_ARENA_BASE, strerror(errno));
    arena_base = base; arena_size = span;
    heap_top_dyn = arena_base + (uint32_t)arena_size - 0x1000;
    heap_start_dyn = heap_top_dyn;
    w32_log("arena %#x..%#x (%u MB, %d host maps)", arena_base, arena_base + (uint32_t)arena_size,
            (unsigned)(arena_size >> 20), nmaps);
    cur_floor = arena_base + 0x01000000u;      /* the main guest stack lies at the bottom of the first region (w32_estack_init, 8 MB) */
    find_regions();
    return p;
}

static int in_more(uint32_t a) { for (int i = 0; i < n_more; i++) if (a - more[i].lo < more[i].size) return 1; return res_pages && a >= res_base && a - res_base < res_pages * RES_PAGE; }
int w32_in_arena(uint32_t a) { return (a >= arena_base && a < arena_base + (uint32_t)arena_size) || in_more(a); }

static pthread_mutex_t g_alloc_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t guest_alloc_common(uint32_t n, uint32_t align) {
    if (n > 0x48000000u) w32_fatal("guest alloc %u too large", n);
    if (align < 16) align = 16;
    pthread_mutex_lock(&g_alloc_lock);
    uint32_t aligned = (n + 15) & ~15u;
    if (align > 16) aligned = (n + align - 1) & ~(align - 1);
    uint32_t base = (heap_top_dyn - aligned) & ~(align - 1);
    while (heap_top_dyn <= cur_floor || heap_top_dyn - cur_floor < aligned + align + 0x10000u) {
        if (cur_more + 1 >= n_more) w32_fatal("guest heap exhausted (%u bytes requested, %u MB used in %d regions)", n, (heap_used_before + heap_start_dyn - heap_top_dyn) >> 20, n_more + 1);
        heap_used_before += heap_start_dyn - heap_top_dyn; cur_more++;
        w32_log("heap: region %d full, going on in the next one", cur_more + 1);
        cur_floor = more[cur_more].lo;
        heap_top_dyn = heap_start_dyn = more[cur_more].lo + more[cur_more].size - 0x1000; heap_logged_mb = 0;
        base = (heap_top_dyn - aligned) & ~(align - 1);
    }
    uint32_t pbase = base & ~0xFFFu, pend = (base + aligned + 0xFFFu) & ~0xFFFu;
    if (mprotect((void *)(uintptr_t)pbase, pend - pbase, PROT_READ | PROT_WRITE) != 0)
        w32_fatal("heap mprotect at %#x failed (%s)", base, strerror(errno));
    heap_top_dyn = base;
    unsigned used_mb = (heap_start_dyn - heap_top_dyn) >> 20;
    if (used_mb >= heap_logged_mb + 64) {
        heap_logged_mb = used_mb & ~63u;
        w32_log("heap: %u MB used (%u MB arena), top %#x", used_mb,
                (unsigned)(arena_size >> 20), heap_top_dyn);
    }
    pthread_mutex_unlock(&g_alloc_lock);
    return base;
}
uint32_t w32_guest_alloc(uint32_t n) { return guest_alloc_common(n, 16); }
uint32_t w32_guest_alloc_aligned(uint32_t n, uint32_t align) { return guest_alloc_common(n, align); }

/* ---- freeable guest blocks: size classes (eight per doubling) with free lists over the bump arena; the sizes
 * live in a host-side hash table so a stray guest write cannot corrupt them ---- */
typedef struct { uint32_t addr, size, cls; } gblock;      /* addr 0 = empty, size ~0 = deleted */
static gblock *g_blk; static uint32_t g_blk_cap, g_blk_used;
static struct { uint32_t *v; uint32_t n, cap; } g_free[256];
static pthread_mutex_t g_blk_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_live_bytes;
static unsigned size_class(uint32_t n, uint32_t *rounded) {
    if (n < 16) n = 16;
    if (n <= 128) { *rounded = (n + 15) & ~15u; return *rounded / 16; }     /* 1..8 */
    unsigned lg = 31 - (unsigned)__builtin_clz(n - 1);      /* 2^lg < n <= 2^(lg+1) */
    uint32_t step = 1u << (lg - 3), k = (n - (1u << lg) + step - 1) / step;     /* k = 1..8 */
    *rounded = (1u << lg) + k * step;
    return 8 + (lg - 7) * 8 + k;
}
static gblock *blk_find(uint32_t a) {
    if (!g_blk_cap) return NULL;
    for (uint32_t i = (a >> 4) * 2654435761u; ; i++) {
        gblock *b = &g_blk[i & (g_blk_cap - 1)];
        if (!b->addr) return NULL;
        if (b->addr == a && b->size != ~0u) return b;
    }
}
static void blk_put(uint32_t a, uint32_t size, uint32_t cls) {
    if (g_blk_used * 4 >= g_blk_cap * 3) {
        gblock *old = g_blk; uint32_t oc = g_blk_cap, live = 0;
        for (uint32_t i = 0; i < oc; i++) live += old[i].addr && old[i].size != ~0u;
        g_blk_cap = 1u << 16; while (g_blk_cap < live * 3) g_blk_cap *= 2;
        g_blk = calloc(g_blk_cap, sizeof *g_blk); g_blk_used = 0;
        for (uint32_t i = 0; i < oc; i++) if (old[i].addr && old[i].size != ~0u) blk_put(old[i].addr, old[i].size, old[i].cls);
        free(old);
    }
    uint32_t i = (a >> 4) * 2654435761u;
    while (g_blk[i & (g_blk_cap - 1)].addr) i++;
    g_blk[i & (g_blk_cap - 1)] = (gblock){a, size, cls}; g_blk_used++;
}
uint32_t w32_galloc(uint32_t n) {
    uint32_t r; unsigned c = size_class(n, &r);
    pthread_mutex_lock(&g_blk_lock);
    uint32_t a = 0;
    unsigned k = c, end = c + (r >= 0x10000 ? 6u : 2u);      /* big blocks may use a slightly larger one */
    while (k < end && k < 255 && !g_free[k].n) k++;
    if (k < end && g_free[k].n) a = g_free[k].v[--g_free[k].n];
    else { a = w32_guest_alloc(r); k = c; }
    blk_put(a, n, k);
    g_live_bytes += n;
    pthread_mutex_unlock(&g_blk_lock);
    return a;
}
uint32_t w32_gsize(uint32_t a) {
    pthread_mutex_lock(&g_blk_lock);
    gblock *b = blk_find(a); uint32_t n = b ? b->size : ~0u;
    pthread_mutex_unlock(&g_blk_lock);
    return n;
}
int w32_gfree(uint32_t a) {
    if (!a) return 1;
    pthread_mutex_lock(&g_blk_lock);
    gblock *b = blk_find(a);
    if (b) {
        uint32_t c = b->cls;
        g_live_bytes -= b->size; b->size = ~0u;
        if (g_free[c].n == g_free[c].cap) g_free[c].v = realloc(g_free[c].v, (g_free[c].cap = g_free[c].cap ? g_free[c].cap * 2 : 64) * 4);
        g_free[c].v[g_free[c].n++] = a;
    }
    pthread_mutex_unlock(&g_blk_lock);
    return b != NULL;
}
void w32_heap_stats(unsigned *live_mb, unsigned *arena_mb) { *live_mb = (unsigned)(g_live_bytes >> 20); *arena_mb = (heap_used_before + heap_start_dyn - heap_top_dyn) >> 20; }

/* per-thread guest execution context: a fresh estack, TEB and fpu state on the calling host thread's TLS bank */
static uint32_t idle_ctx[64]; static int n_idle_ctx;   /* guest stacks of finished threads, for reuse */
static __thread uint32_t my_ctx;
void w32_thread_setup(void) {
    const uint32_t sz = 2u << 20;
    pthread_mutex_lock(&g_alloc_lock);
    uint32_t base = n_idle_ctx ? idle_ctx[--n_idle_ctx] : 0;
    pthread_mutex_unlock(&g_alloc_lock);
    if (!base) base = w32_guest_alloc_aligned(sz + 0x1000, 0x1000);   /* stack, then the TEB */
    my_ctx = base;
    esp = base + sz - 64;
    ebp = esp;
    estack_top_dyn = base + sz;
    uint32_t teb = base + sz;
    memset((void *)(uintptr_t)teb, 0, 0x1000);
    *(uint32_t *)(uintptr_t)teb = 0xFFFFFFFFu;
    *(uint32_t *)(uintptr_t)(teb + 0x18) = teb;
    __fs_base = teb;
    fpu_cw = 0x37F; fpu_sw = 0; fptop = 0;
}
extern int w32_d3d_mt; void w32_d3d_yield(int now);
void w32_thread_teardown(void) {
    if (w32_d3d_mt) w32_d3d_yield(1);
    if (!my_ctx) return;
    pthread_mutex_lock(&g_alloc_lock);
    if (n_idle_ctx < 64) idle_ctx[n_idle_ctx++] = my_ctx;
    pthread_mutex_unlock(&g_alloc_lock);
    my_ctx = 0;
}

/* ------------------------------------------------------------------ images */
static int base_used(uint32_t base, uint32_t size) {
    for (int i = 0; i < w32_image_count; i++) {
        const w32_image *im = &w32_images[i];
        if (base < im->base + im->size && im->base < base + size) return 1;
    }
    return 0;
}

/* Windows file names have no case: an Android download may have stored PSYCHONAUTS.EXE as psychonauts.exe (W91) */
static int open_image(const char *dir, const char *file, char *path, size_t cap) {
    snprintf(path, cap, "%s/%s", dir, file);
    int fd = open(path, O_RDONLY);
    DIR *d = fd < 0 ? opendir(dir) : NULL;
    for (struct dirent *e; d && fd < 0 && (e = readdir(d)); )
        if (!strcasecmp(e->d_name, file)) { snprintf(path, cap, "%s/%s", dir, e->d_name); fd = open(path, O_RDONLY); }
    if (d) closedir(d);
    return fd;
}

static void map_one(const w32_image *im) {
    uint32_t base = im->base;
    size_t span = ((size_t)im->size + 0xFFF) & ~0xFFFull;
    if (base_used(base ^ 0x1000, 0))  /* self-collision check ignores im itself, handled by caller */
        (void)span;
    void *p = mmap((void *)(uintptr_t)base, span, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) {
        /* never MAP_FIXED over it: in an Android app these are ART's own mappings (Java heap, boot image) */
        FILE *mf = fopen("/proc/self/maps", "r"); char ml[512];
        while (mf && fgets(ml, sizeof ml, mf)) { unsigned long long lo = strtoull(ml, NULL, 16); if (lo >= 1ull << 32) break; fprintf(stderr, "[w32] low map %s", ml); }
        w32_fatal("image %s: %#x..%#x is taken (%s); lift it for a free range (scripts/images.txt)", im->id, base, (unsigned)(base + span), strerror(errno));
    }
    char path[1024];
    int fd = open_image(gamedir, im->file, path, sizeof path);
    if (fd < 0) { char sub[1024]; snprintf(sub, sizeof sub, "%s/bin32", gamedir); fd = open_image(sub, im->file, path, sizeof path); }
    if (fd < 0) w32_fatal("open %s: %s", path, strerror(errno));
    uint8_t *img = (uint8_t *)(uintptr_t)base;
    long total = 0;
    if (pread(fd, img, im->sections[0].rva, 0) < 0) w32_fatal("pread %s headers: %s", im->id, strerror(errno));     /* Windows maps them too: FindResource reads them */
    for (int i = 0; i < im->section_count; i++) {
        const w32_section *s = &im->sections[i];
        if (s->raw_size && s->raw_ptr) {
            ssize_t got = pread(fd, img + s->rva, s->raw_size, (off_t)s->raw_ptr);
            if (got < 0) w32_fatal("pread %s section %d: %s", im->id, i, strerror(errno));
            total += got;
        }
    }
    close(fd);
    if (base != im->pref_base && im->reloc_size) {
        uint32_t delta = base - im->pref_base;
        uint32_t pos = im->reloc_rva, end = im->reloc_rva + im->reloc_size;
        int n = 0;
        while (pos + 8 <= end) {
            uint32_t page, bsz;
            memcpy(&page, img + pos, 4);
            memcpy(&bsz, img + pos + 4, 4);
            if (bsz < 8 || pos + bsz > end) break;
            for (uint32_t j = pos + 8; j + 2 <= pos + bsz; j += 2) {
                uint16_t ent;
                memcpy(&ent, img + j, 2);
                if ((ent >> 12) != 3) continue;
                uint32_t loc = page + (ent & 0xFFF);
                if (loc + 4 <= im->size) {
                    uint32_t v;
                    memcpy(&v, img + loc, 4);
                    v += delta;
                    memcpy(img + loc, &v, 4);
                    n++;
                }
            }
            pos += bsz;
        }
        w32_log("relocated %s: %d entries, delta %+#x", im->id, n, delta);
    }
    w32_log("image %-4s %-24s base %#x, %ld bytes, entry %#x, %d imports, %d exports, %d lifted fns",
            im->id, im->file, base, total, base + im->entry_rva, im->import_count, im->export_count,
            im->lifted_count);
}

static uint32_t find_export(const char *dll, const char *name, uint32_t ordinal, const char **found_in) {
    for (int i = 0; i < w32_image_count; i++) {
        const w32_image *im = &w32_images[i];
        if (strcasecmp(im->file, dll) != 0) {
            /* also match "msvcr100.dll" vs stored name without path */
            continue;
        }
        for (int k = 0; k < im->export_count; k++) {
            const w32_export *e = &im->exports[k];
            if (name ? (e->name && strcmp(e->name, name) == 0) : (e->ordinal == ordinal)) {
                if (found_in) *found_in = im->id;
                return im->base + e->rva;
            }
        }
    }
    return 0;
}

static int imported_by_image, imported_by_shim, imported_missing;

static void bind_imports(void) {
    int k = 0;
    for (int i = 0; i < w32_image_count; i++) {
        const w32_image *im = &w32_images[i];
        uint8_t *img = (uint8_t *)(uintptr_t)im->base;
        for (int j = 0; j < im->import_count; j++, k++) {
            const w32_import *in = &im->imports[j];
            uint32_t slot = in->iat;
            const char *where = 0;
            uint32_t target = find_export(in->dll, in->name, in->ordinal, &where);
            uint32_t stub = W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)k;
            if (!target && (in->arity & 1048576)) {   /* data import: hand out a guest cell with its initial value */
                uint32_t cell = w32_guest_alloc(16);
                uint32_t init = w32_data_init(in->name);
                memset((void *)(uintptr_t)cell, 0, 16);
                memcpy((void *)(uintptr_t)cell, &init, 4);
                if (in->name && !strcmp(in->name, "_HUGE")) {
                    double huge = 1.0e300;           /* MSVCRT double _HUGE */
                    memcpy((void *)(uintptr_t)cell, &huge, 8);
                } else if (in->name && !strcmp(in->name, "?_BADOFF@std@@3_JB")) {
                    uint64_t bad = ~(uint64_t)0;     /* std::_BADOFF = -1 (streamoff) */
                    memcpy((void *)(uintptr_t)cell, &bad, 8);
                }
                if (w32_verbose > 1) w32_log("data import cell %#x = %s!%s", cell, in->dll, in->name ? in->name : "?");
                memcpy(img + slot, &cell, 4);
                imported_by_shim++;
                continue;
            }
            if (target) {
                memcpy(img + slot, &target, 4);
                imported_by_image++;
                continue;
            }
            /* a shim exists when the generated table entry is not the generic missing stub */
            if (w32_shim_table[k] && !strstr(in->dll, "\x01nonexistent")) {
                /* shims are marked by w32_shims.py; the table entry tells us whether one was bound */
            }
            if (w32_shim_table[k]) {
                imported_by_shim++;
                memcpy(img + slot, &stub, 4);
            } else {
                imported_missing++;
                memcpy(img + slot, &stub, 4);
            }
        }
    }
    w32_log("imports: %d bound to lifted images, %d to shims, %d missing", imported_by_image, imported_by_shim,
            imported_missing);
}

/* sections holding IAT slots stay writable (the loader and late patches write there) */
static int sect_is_iat(const w32_image *im, const w32_section *s) {
    for (int j = 0; j < im->import_count; j++) {
        uint32_t a = im->imports[j].iat;
        if (a >= s->rva && a < s->rva + s->vsize + 8) return 1;
    }
    return 0;
}

static void protect_images(void) {
    for (int i = 0; i < w32_image_count; i++) {
        const w32_image *im = &w32_images[i];
        uint8_t *img = (uint8_t *)(uintptr_t)im->base;
        for (int j = 0; j < im->section_count; j++) {
            const w32_section *s = &im->sections[j];
            if (!s->vsize) continue;
            int prot = s->prot ? s->prot : (PROT_READ | PROT_WRITE);
            if (sect_is_iat(im, s)) prot |= PROT_WRITE;
            uint32_t start = s->rva & ~0xFFFu;
            uint32_t end = (s->rva + s->vsize + 0xFFF) & ~0xFFFu;
            if (mprotect(img + start, end - start, prot) != 0)
                w32_log("mprotect(%s,%#x) failed: %s", im->id, start, strerror(errno));
        }
    }
}

static void map_images(void) {
    for (int i = 0; i < w32_image_count; i++) map_one(&w32_images[i]);
    bind_imports();
    protect_images();
    for (int i = 0; i < w32_image_count; i++) kernel32_register_module(w32_images[i].file, w32_images[i].base);
}

/* ------------------------------------------------------------------ estack */
static uint32_t estack_top;

uint32_t w32_estack_init(uint32_t bytes) {
    uint32_t base = arena_base;   /* bottom of the arena; the guest heap grows down from its top */
    if (mprotect((void *)(uintptr_t)base, bytes, PROT_READ | PROT_WRITE) != 0)
        w32_fatal("estack mprotect at %#x failed (%s)", base, strerror(errno));
    estack_top = base + bytes - 64;
    estack_top_dyn = base + bytes;
    return estack_top;
}

/* ------------------------------------------------------------------ diagnostics */
/* every word on the guest stack that points into an image: and follows a call instruction */
void w32_stack_codes(int words) {
    w32_log("  estack chain (return addresses, deepest last):");
    uint32_t sp = esp, top = estack_top_dyn ? estack_top_dyn : (arena_base + 0x800000u);
    if (top < sp || top - sp > 0x400000u) top = sp + 0x200;
    for (int i = 0; i < words && sp + 4 <= top; i++, sp += 4) {
        uint32_t v = *(uint32_t *)(uintptr_t)sp;
        int code = 0;
        for (int k = 0; k < w32_image_count && !code; k++) code = v >= w32_images[k].base + 0x1000 && v < w32_images[k].base + w32_images[k].size;
        if (code) { const uint8_t *q = (const uint8_t *)(uintptr_t)v; code = q[-5] == 0xE8 || q[-2] == 0xFF || q[-3] == 0xFF || q[-6] == 0xFF; }     /* after a call */
        if (code)
            w32_log("    [esp+%3d] %#x", i * 4, v);
    }
}
static void segv_handler(int sig, siginfo_t *si, void *uc) {
    /* where in the host binary: `addr2line -fe game <offset>` or nm; the guest pc is only the last one a function recorded */
    extern const char __ehdr_start[] __attribute__((visibility("hidden")));
#if defined(__aarch64__)
    uintptr_t hpc = ((ucontext_t *)uc)->uc_mcontext.pc, hlr = ((ucontext_t *)uc)->uc_mcontext.regs[30];
#elif defined(__x86_64__)
    uintptr_t hpc = (uintptr_t)((ucontext_t *)uc)->uc_mcontext.gregs[16 /*REG_RIP*/], hlr = 0;
#else
    uintptr_t hpc = 0, hlr = 0;
#endif
    w32_log("host pc game+%#lx, return address game+%#lx", (unsigned long)(hpc - (uintptr_t)__ehdr_start), (unsigned long)(hlr - (uintptr_t)__ehdr_start));
    w32_log("signal %d at host %p, guest pc %#llx, esp %#x", sig, si->si_addr,
            (unsigned long long)_asm_program_counter, esp);
    w32_log("  eax %#x ebx %#x ecx %#x edx %#x esi %#x edi %#x ebp %#x", eax, ebx, ecx, edx, esi, edi, ebp);
    if (ebp >= 0x10000u && ebp < 0x80000000u) {
        uint32_t *fp = (uint32_t *)(uintptr_t)ebp;
        w32_log("  [ebp]=%#x [ebp+4]=%#x [ebp+8]=%#x [ebp+12]=%#x", fp[0], fp[1], fp[2], fp[3]);
    }
    { uint32_t b = (esp - 0x90) & ~3u; w32_log("  stack dump from %#x:", b);
      for (int i = 0; i < 0x120/4; i++) { uint32_t v = *(uint32_t *)(uintptr_t)(b + i*4); if (*(uint32_t *)(uintptr_t)(b+i*4)) w32_log("    %#x: %#x", b+i*4, v); } }
    w32_stack_codes(400);
    fflush(stderr);
    _exit(4);
}

static volatile int watchdog_hits;
static void alarm_handler(int sig) {
    (void)sig;
    watchdog_hits++;
    w32_log("watchdog: guest pc %#llx, esp %#x", (unsigned long long)_asm_program_counter, esp);
    if (watchdog_hits >= 3) _exit(0);
    alarm(1);
}

int w32_run(const char *gamedir_in, int watchdog_seconds) {
    { const char *v = getenv("W32_VERBOSE"); if (v) w32_verbose = atoi(v); }
    gamedir = gamedir_in;
    w32_set_gamedir(gamedir_in);
    struct sigaction sa = {0};
    sa.sa_sigaction = segv_handler;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL);
    if (watchdog_seconds > 0) {
        struct sigaction al = {0};
        al.sa_handler = alarm_handler;
        sigaction(SIGALRM, &al, NULL);
    }
    w32_thunks_init();
    w32_map_arena();
    map_images();
    /* TEB: fs:[0] = -1 (end of the SEH chain), fs:[0x18] = self */
    {
        uint32_t teb = w32_guest_alloc(0x1000);
        *(uint32_t *)(uintptr_t)teb = 0xFFFFFFFFu;
        *(uint32_t *)(uintptr_t)(teb + 0x18) = teb;
        __fs_base = teb;
    }
    esp = w32_estack_init(8u << 20);
    ebp = esp;
    w32_log("estack top %#x, %d images, entry from %s", esp, w32_image_count, w32_images[0].id);
    for (int i = 1; i < w32_image_count; i++) {
        /* only the exe's static dependencies are attached here; LoadLibrary attaches the rest */
        if (i == 1) w32_attach_deps(0);
    }
    if (watchdog_seconds > 0) alarm(watchdog_seconds);
    { __attribute__((weak)) void w32_cgtest(void); if (w32_cgtest) w32_cgtest(); }       /* a project's own self test */
    int32_t r = f_entry();
    if (watchdog_seconds > 0) alarm(0);
    w32_log("entry returned %d", r);
    if (w32_report_out_rva) {
        const int *o = (const int *)(uintptr_t)(w32_images[0].base + w32_report_out_rva);
        for (int i = 0; i < 32; i++) printf("out[%d]=%d\n", i, o[i]);
        const double *d = (const double *)(uintptr_t)(w32_images[0].base + w32_report_dout_rva);
        for (int i = 0; i < 4; i++) printf("dout[%d]=%.17g\n", i, d[i]);
        const float *fl = (const float *)(uintptr_t)(w32_images[0].base + w32_report_fout_rva);
        for (int i = 0; i < 4; i++) printf("fout[%d]=%.9g\n", i, (double)fl[i]);
    }
    return 0;
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    int wd = argc > 2 ? atoi(argv[2]) : 5;
    return w32_run(dir, wd);
}

/* ------------------------------------------------------------------ C++ throw: unwind to the newest C frame */
static __thread jmp_buf *throw_env;
void w32_throw_frame(jmp_buf *env) { throw_env = env; }
void w32_unwind_throw(uint32_t code, void *info) {
    if (throw_env) longjmp(*throw_env, 1);
    w32_fatal("C++ exception %#x with no handler", code);
    (void)info;
}

/* ------------------------------------------------------------------ guest callbacks from shims */
int32_t *__ij_resolve(uint32_t target);

int32_t w32_call_guest(int32_t vma, int32_t a, int32_t b) {
    /* a native shim invoking guest code (callback, _initterm, thread start) must preserve the guest caller's
     * callee-saved registers (ebx/esi/edi/ebp): lifted guest routines freely clobber the whole bank. */
    uint32_t sp = esp;
    uint32_t sv_bx = ebx, sv_si = esi, sv_di = edi, sv_bp = ebp;
    uint32_t nsp = (sp - 12) & ~3u;
    *(uint32_t *)(uintptr_t)(nsp) = 0xCBCB0000u;
    *(uint32_t *)(uintptr_t)(nsp + 4) = (uint32_t)a;
    *(uint32_t *)(uintptr_t)(nsp + 8) = (uint32_t)b;
    esp = nsp;
    int32_t *fp = __ij_resolve((uint32_t)vma);
    ((int32_t (*)(void))fp)();
    esp = sp;
    ebx = sv_bx; esi = sv_si; edi = sv_di; ebp = sv_bp;
    return (int32_t)eax;
}

int32_t w32_call_guest3(int32_t vma, int32_t a, int32_t b, int32_t c) {
    uint32_t sp = esp;
    uint32_t sv_bx = ebx, sv_si = esi, sv_di = edi, sv_bp = ebp;
    uint32_t nsp = (sp - 16) & ~3u;
    *(uint32_t *)(uintptr_t)(nsp) = 0xCBCB0000u;
    *(uint32_t *)(uintptr_t)(nsp + 4) = (uint32_t)a;
    *(uint32_t *)(uintptr_t)(nsp + 8) = (uint32_t)b;
    *(uint32_t *)(uintptr_t)(nsp + 12) = (uint32_t)c;
    esp = nsp;
    int32_t *fp = __ij_resolve((uint32_t)vma);
    ((int32_t (*)(void))fp)();
    esp = sp;
    ebx = sv_bx; esi = sv_si; edi = sv_di; ebp = sv_bp;
    return (int32_t)eax;
}

int32_t w32_call_guest4(int32_t vma, int32_t a, int32_t b, int32_t c, int32_t d) {
    uint32_t sp = esp, sv_bx = ebx, sv_si = esi, sv_di = edi, sv_bp = ebp, nsp = (sp - 20) & ~3u;
    uint32_t *f = (uint32_t *)(uintptr_t)nsp;
    f[0] = 0xCBCB0000u; f[1] = (uint32_t)a; f[2] = (uint32_t)b; f[3] = (uint32_t)c; f[4] = (uint32_t)d;
    esp = nsp;
    ((int32_t (*)(void))__ij_resolve((uint32_t)vma))();
    esp = sp; ebx = sv_bx; esi = sv_si; edi = sv_di; ebp = sv_bp;
    return (int32_t)eax;
}

static uint64_t image_entry_done;
/* DLL_PROCESS_ATTACH in dependency order: every lifted image that `idx` imports from comes first */
void w32_attach_deps(int idx) {
    const w32_image *im = &w32_images[idx];
    const char *last = "";
    for (int j = 0; j < im->import_count; j++) {
        if (!strcasecmp(im->imports[j].dll, last)) continue;
        last = im->imports[j].dll;
        for (int i = 0; i < w32_image_count; i++)
            if (i != idx && !strcasecmp(w32_images[i].file, last)) { w32_call_image_entry(w32_images[i].base, 1); break; }
    }
}
int32_t w32_call_image_entry(uint32_t base, uint32_t reason) {
    for (int i = 0; i < w32_image_count && i < 64; i++) {
        const w32_image *im = &w32_images[i];
        if (im->base != base || !im->lifted) continue;
        if (reason == 1 && (image_entry_done & (1ull << i))) return 1;
        if (reason == 1) { image_entry_done |= 1ull << i; w32_attach_deps(i); }
        w32_log("DllMain %s entry %#x reason %u", im->id, base + im->entry_rva, reason);
        int32_t r = w32_call_guest3((int32_t)(base + im->entry_rva), (int32_t)base, (int32_t)reason, 0);
        w32_log("DllMain %s -> %d", im->id, r);
        return r;
    }
    return 1;
}

static int unlifted_seen[256];
int32_t w32_unlifted(uint32_t vma) {
    uint32_t k = vma & 255;
    if (!unlifted_seen[k]) {
        unlifted_seen[k] = 1;
        w32_log("UNLIFTED function called: %#x (stub returns 0)", vma);
    }
    return 0;
}

/* called through a function pointer for a VMA that was never lifted */
int32_t w32_unlifted_entry(void) { int32_t r = w32_unlifted((uint32_t)_asm_program_counter); esp += 4; return r; }

/* called for a target that is declared but was never lifted: the caller pushed a return slot for it, so pop it
 * (otherwise the estack leaks 4 bytes per call and the caller's epilogue reads the return address as ebp) */
int32_t w32_unlifted_call(uint32_t vma) {
    int32_t r = w32_unlifted(vma);
    esp += 4;
    return r;
}
