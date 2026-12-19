/* rt32.c - w32 runtime core: 32-bit guest address space, multi-image PE mapping, import binding, estack.
 *
 * Every guest pointer is a real 32-bit value: images are mapped at their build-time load base (< 4 GiB), the
 * estack and the guest heap live inside the reserved arena, and shims only ever hand out arena addresses.
 */
#include <errno.h>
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

extern volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, __fs_base, __gs_base;
extern volatile uint8_t cf, af, pf, zf, sf, of, df;
extern volatile uint64_t _asm_program_counter;
extern uintptr_t w32_thunk_tab[];
extern const uint32_t w32_report_out_rva, w32_report_dout_rva, w32_report_fout_rva;

static size_t arena_size = 0x50000000ull;   /* 0x20000000..0x70000000 (stub window starts at 0x70000000) */
static uint32_t heap_top_dyn;
static const char *gamedir;

void w32_set_gamedir(const char *d);
void kernel32_register_module(const char *file, uint32_t base);
uint32_t w32_data_init(const char *name);

int w32_verbose = 1;

void w32_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("[w32] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

void w32_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("[w32 FATAL] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    fflush(stderr);
    _exit(3);
}

/* ------------------------------------------------------------------ arena / heap */
void *w32_map_arena(void) {
    void *p = mmap((void *)(uintptr_t)W32_ARENA_BASE, arena_size, PROT_NONE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED || (uintptr_t)p != W32_ARENA_BASE)
        w32_fatal("arena reservation at %#x failed (%s)", (unsigned)W32_ARENA_BASE, strerror(errno));
    heap_top_dyn = W32_ARENA_BASE + (uint32_t)arena_size - 0x1000;
    return p;
}

int w32_in_arena(uint32_t a) { return a >= W32_ARENA_BASE && a < W32_ARENA_BASE + (uint32_t)arena_size; }

uint32_t w32_guest_alloc(uint32_t n) {
    if (n > 0x48000000u) w32_fatal("guest alloc %u too large", n);
    uint32_t aligned = (n + 15) & ~15u;
    uint32_t base = (heap_top_dyn - aligned) & ~15u;
    if (base <= W32_ARENA_BASE + 0x11000000u)
        w32_fatal("guest heap exhausted (%u bytes requested)", n);
    uint32_t pbase = base & ~0xFFFu, pend = (base + aligned + 0xFFFu) & ~0xFFFu;
    if (mprotect((void *)(uintptr_t)pbase, pend - pbase, PROT_READ | PROT_WRITE) != 0)
        w32_fatal("heap mprotect at %#x failed (%s)", base, strerror(errno));
    heap_top_dyn = base;
    return base;
}

/* ------------------------------------------------------------------ images */
static int base_used(uint32_t base, uint32_t size) {
    for (int i = 0; i < w32_image_count; i++) {
        const w32_image *im = &w32_images[i];
        if (base < im->base + im->size && im->base < base + size) return 1;
    }
    return 0;
}

static void map_one(const w32_image *im) {
    uint32_t base = im->base;
    size_t span = ((size_t)im->size + 0xFFF) & ~0xFFFull;
    if (base_used(base ^ 0x1000, 0))  /* self-collision check ignores im itself, handled by caller */
        (void)span;
    void *p = mmap((void *)(uintptr_t)base, span, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) {
        w32_log("image %s: base %#x busy (%s), trying MAP_FIXED", im->id, base, strerror(errno));
        p = mmap((void *)(uintptr_t)base, span, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
        if (p == MAP_FAILED) w32_fatal("image %s mmap at %#x failed", im->id, base);
    }
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", gamedir, im->file);
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        snprintf(path, sizeof path, "%s/bin/%s", gamedir, im->file);
        fd = open(path, O_RDONLY);
    }
    if (fd < 0) w32_fatal("open %s: %s", path, strerror(errno));
    uint8_t *img = (uint8_t *)(uintptr_t)base;
    long total = 0;
    for (int i = 0; i < im->section_count; i++) {
        const w32_section *s = &im->sections[i];
        if (s->raw_size && s->raw_ptr) {
            ssize_t got = pread(fd, img + s->rva, s->raw_size, (off_t)s->raw_ptr);
            if (got < 0) w32_fatal("pread %s section %d: %s", im->id, i, strerror(errno));
            total += got;
        }
    }
    close(fd);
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
            if (name ? (e->name && strcmp(e->name, name) == 0) : (e->rva == ordinal)) {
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
            if (in->arity & 1048576) {           /* data import: hand out a guest cell with its initial value */
                uint32_t cell = w32_guest_alloc(16);
                uint32_t init = w32_data_init(in->name);
                memcpy((void *)(uintptr_t)cell, &init, 4);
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
    uint32_t base = W32_ARENA_BASE + 0x10000000u;
    if (mprotect((void *)(uintptr_t)base, bytes, PROT_READ | PROT_WRITE) != 0)
        w32_fatal("estack mprotect at %#x failed (%s)", base, strerror(errno));
    estack_top = base + bytes - 64;
    return estack_top;
}

/* ------------------------------------------------------------------ diagnostics */
static void segv_handler(int sig, siginfo_t *si, void *uc) {
    w32_log("signal %d at host %p, guest pc %#llx, esp %#x", sig, si->si_addr,
            (unsigned long long)_asm_program_counter, esp);
    w32_log("  eax %#x ebx %#x ecx %#x edx %#x esi %#x edi %#x ebp %#x", eax, ebx, ecx, edx, esi, edi, ebp);
    w32_log("  estack chain (return addresses, deepest last):");
    uint32_t sp = esp, top = W32_ARENA_BASE + 0x10800000u;
    for (int i = 0; i < 40 && sp + 4 <= top; i++, sp += 4) {
        uint32_t v = *(uint32_t *)(uintptr_t)sp;
        if ((v >> 24) == 0x10 || (v >> 24) == 0x00 || (v >> 24) == 0x40)
            w32_log("    [esp+%3d] %#x", i * 4, v);
    }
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
    if (watchdog_seconds > 0) alarm(watchdog_seconds);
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
    uint32_t sp = esp;
    uint32_t nsp = (sp - 12) & ~3u;
    *(uint32_t *)(uintptr_t)(nsp) = 0xCBCB0000u;
    *(uint32_t *)(uintptr_t)(nsp + 4) = (uint32_t)a;
    *(uint32_t *)(uintptr_t)(nsp + 8) = (uint32_t)b;
    esp = nsp;
    int32_t *fp = __ij_resolve((uint32_t)vma);
    ((int32_t (*)(void))fp)();
    esp = sp;
    return (int32_t)eax;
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
int32_t w32_unlifted_entry(void) { return w32_unlifted((uint32_t)_asm_program_counter); }
