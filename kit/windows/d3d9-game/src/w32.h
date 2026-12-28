/* w32.h - shared types for the i386 (PE) guest runtime. */
#ifndef W32_H
#define W32_H
#include <stddef.h>
#include <stdint.h>

#define W32_ARENA_BASE 0x20000000u
#define W32_STUB_BASE 0x70000000u        /* guest addresses of import stubs: STUB_BASE + 16*k */
#define W32_STUB_STRIDE 16u
#define W32_IMAGE_ZONE 0x30000000u       /* displaced images (DLL base collisions) go here, 8 MiB apart */
#define W32_IMAGE_SLOT 0x00800000u

/* the game sees itself installed in C:\\<this> */
#ifndef W32_GAME_DIR
#define W32_GAME_DIR "GAME"
#endif

typedef struct {
    uint32_t rva, vsize, raw_ptr, raw_size;
    int prot;
} w32_section;

typedef struct {
    const char *dll, *name;             /* name is NULL for ordinal imports */
    uint32_t iat, ordinal;
    int arity;                          /* stack arguments the callee must pop (stdcall) or 0 (cdecl) */
} w32_import;

typedef struct {
    const char *name;
    uint32_t rva, ordinal;
} w32_export;

typedef struct {
    uint32_t vma;
    int32_t (*fn)(void);
} w32_lifted_entry;

typedef struct {
    const char *id;                     /* short id: exe, crt, cpp ... */
    const char *file;                   /* lower-case file name, matched against import DLL names */
    uint32_t pref_base, base, size, reloc_rva, reloc_size, entry_rva;
    const w32_section *sections;
    int section_count;
    const w32_import *imports;
    int import_count;
    const w32_export *exports;
    int export_count;
    const w32_lifted_entry *lifted;
    int lifted_count;
    const uint32_t *tls_callbacks;
    int tls_count;
    int32_t (*entry_fn)(void);
} w32_image;

extern const w32_image w32_images[];
extern const int w32_image_count;

void w32_log(const char *fmt, ...);
void w32_fatal(const char *fmt, ...);
void *w32_map_arena(void);
int w32_in_arena(uint32_t a);
uint32_t w32_guest_alloc(uint32_t n);
uint32_t w32_guest_alloc_aligned(uint32_t n, uint32_t align);
void w32_thread_setup(void);
uint32_t w32_estack_init(uint32_t bytes);
uint32_t w32_galloc(uint32_t n);      /* freeable guest memory, contents undefined */
int w32_gfree(uint32_t a);
uint32_t w32_res_alloc(uint32_t n);   /* zeroed storage of a Direct3D resource, above 2 GiB when there is room */
void w32_res_free(uint32_t a);
unsigned w32_res_mb(void);
uint32_t w32_gsize(uint32_t a);       /* ~0 if not a live block */
void w32_heap_stats(unsigned *live_mb, unsigned *arena_mb);
int32_t w32_call_guest(int32_t vma, int32_t a, int32_t b);
int32_t w32_call_guest3(int32_t vma, int32_t a, int32_t b, int32_t c);
int32_t w32_call_guest4(int32_t vma, int32_t a, int32_t b, int32_t c, int32_t d);
void w32_attach_deps(int idx);
int32_t w32_call_image_entry(uint32_t base, uint32_t reason);
int w32_run(const char *exe, int watchdog_seconds);
extern int w32_verbose;

typedef int32_t (*w32_shim_fn)(int32_t a0, int32_t a1, int32_t a2, int32_t a3, int32_t a4, int32_t a5,
                               int32_t a6, int32_t a7, int32_t a8, int32_t a9, int32_t a10, int32_t a11,
                               int32_t a12, int32_t a13, int32_t a14, int32_t a15);
extern w32_shim_fn w32_shim_table[];
extern const int16_t w32_import_arity[];
void w32_thunks_init(void);   /* words to pop per import (stdcall) */
extern const int w32_shim_count;
int32_t w32_missing_import(int32_t a0, int32_t a1, int32_t a2, int32_t a3, int32_t a4, int32_t a5,
                           int32_t a6, int32_t a7, int32_t a8, int32_t a9, int32_t a10, int32_t a11,
                           int32_t a12, int32_t a13, int32_t a14, int32_t a15);

/* Windows i386 varargs formatter: reads 4-byte stack slots starting at guest pointer ap */
int32_t w32_vformat(char *out, uint32_t cap, const char *fmt, uint32_t ap);

#endif
