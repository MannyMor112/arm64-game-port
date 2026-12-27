#include <pthread.h>
/* imports32.c - import dispatch trampolines and the indirect-target resolver. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <setjmp.h>

#include "w32.h"

extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern uintptr_t w32_thunk_tab[];
#define w32_imports_flat (w32_flat_table())
extern const w32_import *w32_flat_table(void);
extern const int w32_thunk_count;

static int missing_logged[4096];

/* called by the generated per-import thunks: args are read off the guest stack (cdecl), semantics are the
 * shim's; the thunk's caller-pushed return slot is popped here so the estack stays balanced */
int32_t w32_missing_import(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t,
                           int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);

int32_t w32_import_call(int idx) {
    w32_shim_fn f = idx < w32_shim_count ? w32_shim_table[idx] : 0;
    uint32_t sp = esp + 4;
    if (f == (w32_shim_fn)w32_missing_import && idx < 4096 && !missing_logged[idx]) {
        missing_logged[idx] = 1;
        w32_log("UNSHIMMED import #%d %s!%s", idx, w32_imports_flat[idx].dll,
                w32_imports_flat[idx].name ? w32_imports_flat[idx].name : "?");
    }
    int32_t a[16];
    for (int i = 0; i < 16; i++) memcpy(&a[i], (const void *)(uintptr_t)(sp + 4 * i), 4);
    if (!f) {
        if (!missing_logged[idx & 4095]) {
            missing_logged[idx & 4095] = 1;
            w32_log("MISSING import #%d (stub returns 0)", idx);
        }
        eax = 0;
        esp += 4;
        return 0;
    }
    static int trace = -1; static const char *td;
    if (trace < 0) { td = getenv("W32_TRACE_DLL"); trace = getenv("W32_TRACE") != NULL; }
    if (trace) w32_log("import #%d %s!%s ret=%x args=%x,%x,%x", idx, w32_imports_flat[idx].dll,
                                     w32_imports_flat[idx].name ? w32_imports_flat[idx].name : "?", *(uint32_t*)(uintptr_t)esp, a[0], a[1], a[2]);
    { if (td && strstr(w32_imports_flat[idx].dll, td))
        w32_log("IMPORT #%d %s!%s args=%x,%x,%x,%x,%x", idx, w32_imports_flat[idx].dll,
                w32_imports_flat[idx].name ? w32_imports_flat[idx].name : "?", a[0], a[1], a[2], a[3], a[4]); }
    int32_t r = f(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11], a[12], a[13], a[14], a[15]);
    eax = (uint32_t)r;
    if ((uint32_t)r >> 16 == 0x8876u) {        /* a Direct3D error: name the call, a few times each */
        static uint8_t cnt[8192]; int k = idx & 8191;
        if (cnt[k] < 4) { cnt[k]++; w32_log("D3D error %#x from stub #%d (%s) args=%x,%x,%x,%x,%x,%x,%x ret=%x", (uint32_t)r, idx, w32_imports_flat[idx].name ? w32_imports_flat[idx].name : "?", a[0], a[1], a[2], a[3], a[4], a[5], a[6], *(uint32_t *)(uintptr_t)esp); }
    }
    /* stdcall: the callee pops its own arguments; cdecl: caller pops (the lifted caller already does) */
    static int cdecl_mode = -1;
    if (cdecl_mode < 0) cdecl_mode = getenv("W32_CDECL") ? 1 : 0;
    uint32_t before = esp;
    esp += 4 + (cdecl_mode ? 0u : 4u * (uint32_t)(idx < w32_shim_count ? w32_import_arity[idx] : 0));
    if (trace) w32_log("  esp %#x -> %#x (arity %d) rv=%x", before, esp, idx < w32_shim_count ? w32_import_arity[idx] : -1, (uint32_t)r);
    return r;
}

int32_t w32_missing_import(int32_t a0, int32_t a1, int32_t a2, int32_t a3, int32_t a4, int32_t a5,
                           int32_t a6, int32_t a7, int32_t a8, int32_t a9, int32_t a10, int32_t a11,
                           int32_t a12, int32_t a13, int32_t a14, int32_t a15) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;
    (void)a6; (void)a7; (void)a8; (void)a9; (void)a10; (void)a11; (void)a12; (void)a13; (void)a14; (void)a15;
    return 0;
}

/* exported symbol lookup for GetProcAddress across all lifted images */
uint32_t w32_find_export_global(const char *dllfile, const char *name) {
    for (int i = 0; i < w32_image_count; i++) {
        const w32_image *im = &w32_images[i];
        if (dllfile && strcasecmp(im->file, dllfile) != 0) continue;
        for (int k = 0; k < im->export_count; k++) {
            const w32_export *e = &im->exports[k];
            if (e->name && name && strcmp(e->name, name) == 0) return im->base + e->rva;
        }
    }
    return 0;
}

/* GetProcAddress on a shimmed system DLL: resolve a shim by (module, export name) to its guest stub address. */
extern uint32_t w32_find_shim_export(const char *dll, const char *name);
/* A lookup compares names with some thousand rows, and a program may ask for the same export again and again (a C runtime that looks up
 * its thread functions on every call): answers are remembered, misses too. */
uint32_t w32_find_shim_addr(const char *dll, const char *name) {
    static struct { char *key; uint32_t addr; } memo[2048];
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    if (!name) return 0;
    char k[320]; int n = snprintf(k, sizeof k, "%s|%s", dll ? dll : "", name);
    if (n < 0 || n >= (int)sizeof k) return w32_find_shim_export(dll, name);
    uint32_t h = 2166136261u; for (int i = 0; i < n; i++) h = (h ^ (uint8_t)k[i]) * 16777619u;
    pthread_mutex_lock(&mu);
    uint32_t i = h & 2047, r; int free_slot = -1;
    for (int t = 0; t < 16; t++, i = (i + 1) & 2047) { if (!memo[i].key) { free_slot = (int)i; break; } if (!strcmp(memo[i].key, k)) { r = memo[i].addr; pthread_mutex_unlock(&mu); return r; } }
    r = w32_find_shim_export(dll, name);
    if (free_slot >= 0 && (memo[free_slot].key = strdup(k))) memo[free_slot].addr = r;
    pthread_mutex_unlock(&mu);
    return r;
}

/* guest target -> callable i32()*: import stub, lifted function, or the address itself */
int32_t w32_unlifted_entry(void);

extern __thread volatile uint64_t _asm_program_counter;
/* MSVC setjmp/longjmp (guest helpers at 0x4bd61c / 0x4bd5a0): longjmp must unwind both the guest
   stack and the host C stack. The setjmp continuation establishes a host setjmp in its own C frame;
   we key the jmp_buf by the guest frame pointer that the guest setjmp saved. */
typedef struct { uint32_t frame; int used; jmp_buf env; } sj_slot;
#define SJ_SLOTS 4096
static sj_slot sj_slots[SJ_SLOTS];
static int sj_next;

void *w32_setjmp_slot(uint32_t frame) {
    for (int i = 0; i < SJ_SLOTS; i++)
        if (sj_slots[i].used && sj_slots[i].frame == frame)
            return (void *)&sj_slots[i].env;
    int i = -1;
    for (int k = 0; k < SJ_SLOTS; k++) {
        int j = (sj_next + k) % SJ_SLOTS;
        if (!sj_slots[j].used) { i = j; break; }
    }
    if (i < 0) { i = sj_next % SJ_SLOTS; sj_next = (i + 1) % SJ_SLOTS; }
    sj_slots[i].used = 1;
    sj_slots[i].frame = frame;
    return (void *)&sj_slots[i].env;
}

void w32_guest_longjmp(uint32_t frame, uint32_t val) {
    sj_slot *sl = 0;
    for (int i = 0; i < SJ_SLOTS; i++)
        if (sj_slots[i].used && sj_slots[i].frame == frame) { sl = &sj_slots[i]; break; }
    if (!sl) {
        w32_log("guest longjmp to unknown frame %#x (val=%#x)", frame, val);
        for (int i = 0; i < SJ_SLOTS; i++) if (sj_slots[i].used) w32_log("  slot %d frame %#x", i, sj_slots[i].frame);
        w32_fatal("guest longjmp to unknown frame");
    }
    const uint32_t *f = (const uint32_t *)(uintptr_t)frame;
    ebp = f[0];
    ebx = f[1];
    edi = f[2];
    esi = f[3];
    esp = f[4] + 4;
    { extern __thread volatile uint32_t __fs_base; if (__fs_base) *(uint32_t *)(uintptr_t)__fs_base = f[6]; }   /* SEH chain as it was at setjmp */
    uint32_t rv = val < 1 ? 1 : val;
    eax = rv;
    _longjmp(sl->env, (int)rv);
}

static int32_t *resolve_slow(uint32_t target);
/* direct-mapped cache in front of the binary search: guest address in the high half, offset of the function from an anchor in the low half */
int32_t *__ij_resolve(uint32_t target) {
    static uint64_t cache[16384];
    uint64_t *c = &cache[(target ^ target >> 14) & 16383], v = __atomic_load_n(c, __ATOMIC_RELAXED);
    if (v >> 32 == target && target) return (int32_t *)((uintptr_t)&w32_unlifted_entry + (intptr_t)(int32_t)v);
    int32_t *fn = resolve_slow(target);
    intptr_t off = (intptr_t)fn - (intptr_t)&w32_unlifted_entry;
    if (off && off == (int32_t)off) __atomic_store_n(c, (uint64_t)target << 32 | (uint32_t)off, __ATOMIC_RELAXED);
    return fn;
}
static int32_t *resolve_slow(uint32_t target) {
    if (target >= W32_STUB_BASE && target < W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)w32_thunk_count) {
        int k = (int)((target - W32_STUB_BASE) / W32_STUB_STRIDE);
        return (int32_t *)(uintptr_t)w32_thunk_tab[2 * k + 1];
    }
    for (int i = 0; i < w32_image_count; i++) {
        const w32_image *im = &w32_images[i];
        if (!im->lifted || target < im->base || target >= im->base + im->size) continue;
        uint32_t rel = target - im->base;
        int lo = 0, hi = im->lifted_count - 1;
        while (lo <= hi) {
            int mid = (lo + hi) / 2;
            uint32_t m = im->lifted[mid].vma;
            if (m == rel) return (int32_t *)(uintptr_t)im->lifted[mid].fn;
            if (m < rel) lo = mid + 1; else hi = mid - 1;
        }
        /* import jump thunks (`jmp dword ptr [IAT]`) are not lifted functions: the engine passes their
           address as a callback (e.g. qsort), so resolve them to the bound import stub instead of the
           unlifted stub. */
        const uint8_t *code = (const uint8_t *)(uintptr_t)target;
        if (code[0] == 0xFF && code[1] == 0x25) {
            uint32_t slot = 0, bound = 0;
            memcpy(&slot, code + 2, 4);
            memcpy(&bound, (const void *)(uintptr_t)slot, 4);
            int match = 0;
            for (int j = 0; j < im->import_count; j++) {
                if (im->base + im->imports[j].iat != slot) continue;
                if (im->imports[j].arity & 1048576) break;   /* data import cell */
                match = 1;
                break;
            }
            if (match && bound) {
                if (bound >= W32_STUB_BASE &&
                    bound < W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)w32_thunk_count) {
                    int k = (int)((bound - W32_STUB_BASE) / W32_STUB_STRIDE);
                    return (int32_t *)(uintptr_t)w32_thunk_tab[2 * k + 1];
                }
                return __ij_resolve(bound);
            }
        }
    }
    { static int n_unlifted_logged; if (n_unlifted_logged++ < 16)
        w32_log("ij_resolve: %#x (pc=%#llx) is not a lifted function -> unlifted stub", target, (unsigned long long)_asm_program_counter); }
    return (int32_t *)(uintptr_t)&w32_unlifted_entry;
}
