/* df_rt.h - shared declarations of the Warzone 2100 / Spike recompilation runtime. */
#pragma once
#define _GNU_SOURCE
#include <stdint.h>
#include <stddef.h>
#include "gen/link_gen.h"

#define CD_RET_SENTINEL 0xCBCB0000CBCB0000ULL
#define CD_HIDDEN   __attribute__((visibility("hidden")))
#define CD_X86ENTRY __attribute__((section("cd_x86entry"), used, noinline, visibility("hidden")))

#define WZ_THUNK_BASE 0x2400000000ULL
#define WZ_THUNK_END  0x2500000000ULL

/* ---- image table (generated: src/gen/link_gen.c) ---- */
struct df_seg { uint64_t vaddr, memsz; uint32_t flags; };
struct df_image {
    const char *name;
    uint64_t B, lo, hi_file, hi_mem;
    int nsegs;
    struct df_seg segs[8];
    uint64_t relro_lo, relro_hi;
    uint64_t dt_init, dt_init_array; uint64_t dt_init_arraysz;
    uint64_t dt_fini, dt_fini_array; uint64_t dt_fini_arraysz;
    long tls_off; uint64_t tls_memsz; int tls_module;
};
struct df_embed_blob { const unsigned char *data, *end; };
extern const int df_nimages;
extern const struct df_image df_images[];
#define DF_FIX_DLSYM 1
#define DF_FIX_COPY  2
struct df_fixup { int image; uint64_t addr; int kind; const char *sym; long addend; uint64_t size; };
extern const unsigned df_fixups_n;
extern const struct df_fixup df_fixups[];
extern const long df_static_tls_size;
extern const uint64_t df_impv_base;
extern const int df_import_n;
extern const char *const df_import_names[];
extern const unsigned char df_import_is_func[];
extern void *__cd_import_ptrs[];

int df_image_of(uint64_t a);
int df_in_text(uint64_t a);
int df_in_impv(uint64_t a);
static inline int wz_in_thunk(uint64_t a) {
    return a >= WZ_THUNK_BASE && a < WZ_THUNK_END && (a & 15ULL) == 0;
}
const char *df_addr_name(uint64_t a, uint64_t *off);

/* ---- register bank (src/globals.ll) ---- */
extern uint64_t rax, rbx, rcx, rdx, rsi, rdi, rsp, rbp;
extern uint64_t r8, r9, r10, r11, r12, r13, r14, r15;
extern uint8_t cf, af, pf, az, zf, sf, of, df, tf;
extern uint8_t xmm0[16], xmm1[16], xmm2[16], xmm3[16], xmm4[16], xmm5[16], xmm6[16], xmm7[16];
extern uint8_t xmm8[16], xmm9[16], xmm10[16], xmm11[16], xmm12[16], xmm13[16], xmm14[16], xmm15[16];
extern unsigned char __tls_arena[65536];
extern volatile uint64_t _asm_program_counter;
#define DF_TP ((uint64_t)(uintptr_t)&__tls_arena[DF_TPOFF_ARENA])

/* ---- loader (loader.c) ---- */
int  cd_image_load(void);
int  cd_image_loaded(void);

/* ---- imports / dynapi / gl thunks ---- */
void cd_imports_init(void);
void *cd_dlsym(const char *name);
void wz_sdl_dynapi_init(void);
void *wz_resolve_thunk(uint64_t vma);
void *wz_gl_get_proc_address(const char *name);
int wz_sdl_thunk_target(uint32_t slot, void **out_fn, uint8_t *out_keeplock);
void *wz_wrap_real_sdl(const char *name);

/* ---- resolver (resolver.c + native_thunk.S) ---- */
void *__ij_resolve(uint64_t vma);
void *__ij_lookup(uint64_t vma);
uint64_t __ij_resolve_call(uint64_t vma);
int  cd_is_x86entry(uint64_t addr);
extern uint64_t g_native_tgt;
extern void *g_thunk_fn;
extern void *g_thunk_mix;
uint64_t x86_native_thunk(void);
uint64_t x86_thunk_unlock(void);
uint64_t x86_thunk_keeplock(void);
uint64_t x86_thunk_raw_gl_mix(void);
uint64_t __cd_interp_tramp(void);
uint64_t __x86_interp(uint64_t vma);
uint64_t __x86_interp_eh(uint64_t vma, uint64_t stop_rsp);
uint64_t __wz_eh_tramp(uint64_t (*body)(void), uint64_t fn_vma) CD_HIDDEN;
int wz_eh_is_install_site(uint64_t pc);
__attribute__((noreturn)) void wz_eh_install_context(uint64_t lp_vma);

/* ---- start / estack (start.c) ---- */
#define CD_ESTACK_SIZE (16u << 20)
extern uint64_t cd_estack_lo, cd_estack_hi;
void cd_runtime_init(void);
void df_tls_thread_init(unsigned char *arena);
uint64_t cd_x86_call(uint64_t vma);
uint64_t cd_x86_call1(uint64_t vma, uint64_t a0);
uint64_t cd_x86_call2(uint64_t vma, uint64_t a0, uint64_t a1);
uint64_t cd_x86_call3(uint64_t vma, uint64_t a0, uint64_t a1, uint64_t a2);
uint64_t cd_x86_call4(uint64_t vma, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);
uint64_t cd_x86_call7(uint64_t vma, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                      uint64_t a4, uint64_t a5, uint64_t a6);
int  cd_run_x86_start(int argc, char **argv, char **envp);
extern int cd_exit_without_destructors;
__attribute__((noreturn)) void cd_exit(int status);
void df_run_x86_atexit(void);

/* ---- lifted-code lock (gil.c) ---- */
void cd_gil_init_boot_thread(void);
int  cd_gil_held(void);
void cd_gil_enter(void);
void cd_gil_leave(void);

/* ---- debug (debug.c) ---- */
void cd_raw_write(const char *s, size_t n);
void cd_raw_str(const char *s);
void cd_raw_hex(const char *tag, uint64_t v);
int  cd_env_on(const char *name);
void cd_log(const char *fmt, ...);
void cd_dump_x86_state(const char *why);
void cd_install_fatal_handler(void);
void cd_redirect_log(void);
__attribute__((noreturn)) void cd_fatal(const char *fmt, ...);
