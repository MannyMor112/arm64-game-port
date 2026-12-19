/* imports32.c - import dispatch trampolines and the indirect-target resolver. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "w32.h"

extern volatile uint32_t eax, esp;
extern uintptr_t w32_thunk_tab[];
#define w32_imports_flat (w32_flat_table())
extern const w32_import *w32_flat_table(void);
extern const int w32_thunk_count;

static int missing_logged[4096];

/* called by the generated per-import thunks: args are read off the guest stack (cdecl), semantics are the
 * shim's; the thunk's caller-pushed return slot is popped here so the estack stays balanced */
int32_t w32_import_call(int idx) {
    w32_shim_fn f = idx < w32_shim_count ? w32_shim_table[idx] : 0;
    uint32_t sp = esp + 4;
    int32_t a[12];
    for (int i = 0; i < 12; i++) memcpy(&a[i], (const void *)(uintptr_t)(sp + 4 * i), 4);
    if (!f) {
        if (!missing_logged[idx & 4095]) {
            missing_logged[idx & 4095] = 1;
            w32_log("MISSING import #%d (stub returns 0)", idx);
        }
        eax = 0;
        esp += 4;
        return 0;
    }
    if (getenv("W32_TRACE")) w32_log("import #%d %s!%s args=%x,%x,%x", idx, w32_imports_flat[idx].dll,
                                     w32_imports_flat[idx].name ? w32_imports_flat[idx].name : "?", a[0], a[1], a[2]);
    int32_t r = f(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11]);
    eax = (uint32_t)r;
    /* stdcall: the callee pops its own arguments; cdecl: caller pops (the lifted caller already does) */
    static int cdecl_mode = -1;
    if (cdecl_mode < 0) cdecl_mode = getenv("W32_CDECL") ? 1 : 0;
    uint32_t before = esp;
    esp += 4 + (cdecl_mode ? 0u : 4u * (uint32_t)(idx < w32_shim_count ? w32_import_arity[idx] : 0));
    if (getenv("W32_TRACE")) w32_log("  esp %#x -> %#x (arity %d)", before, esp, idx < w32_shim_count ? w32_import_arity[idx] : -1);
    return r;
}

void w32_missing_import(int32_t a0, int32_t a1, int32_t a2, int32_t a3, int32_t a4, int32_t a5, int32_t a6,
                        int32_t a7, int32_t a8, int32_t a9, int32_t a10, int32_t a11) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;
    (void)a6; (void)a7; (void)a8; (void)a9; (void)a10; (void)a11;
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

/* guest target -> callable i32()*: import stub, lifted function, or the address itself */
int32_t w32_unlifted_entry(void);

extern volatile uint64_t _asm_program_counter;
int32_t *__ij_resolve(uint32_t target) {
    if (target == 0x10002a25u || target == 0x10002a2bu || target == 0x10002a36u
        || (w32_verbose > 1 && ((_asm_program_counter >> 20) == 0x100e2)))
        w32_log("ij_resolve %#x from pc %#llx", target, (unsigned long long)_asm_program_counter);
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
    }
    if (w32_verbose > 1) w32_log("ij_resolve: %#x is not a lifted function -> unlifted stub", target);
    return (int32_t *)(uintptr_t)&w32_unlifted_entry;
}
