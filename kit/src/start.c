/* start.c - estack, TLS, native->lifted calls, x86 atexit registry, and __libc_start_main emulation. */
#include "df_rt.h"
#ifdef __BIONIC__
void SDL_SetMainReady(void);
#endif
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

uint64_t cd_estack_lo, cd_estack_hi;
static int g_rt_done;

static void estack_init(void) {
    if (cd_estack_lo) return;
    long pg = sysconf(_SC_PAGESIZE); if (pg <= 0) pg = 4096;
    size_t sz = CD_ESTACK_SIZE + (size_t)pg;
    void *p = mmap(0, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) cd_fatal("estack mmap failed");
    mprotect(p, (size_t)pg, PROT_NONE);
    cd_estack_lo = (uint64_t)(uintptr_t)p + (uint64_t)pg;
    cd_estack_hi = cd_estack_lo + CD_ESTACK_SIZE;
    rsp = (cd_estack_hi - 4096) & ~15ull;
}

void df_tls_thread_init(unsigned char *arena) {
    uint64_t *tp = (uint64_t *)(uintptr_t)DF_TP;
    (void)arena;
    tp[0] = DF_TP;
    tp[0x28 / 8] = 0x2f8e6b1d4c3a5900ULL;
}

void cd_runtime_init(void) {
    if (g_rt_done) return;
    g_rt_done = 1;
    cd_redirect_log();
    cd_image_load();
    cd_install_fatal_handler();
    cd_imports_init();
#ifdef __BIONIC__
    SDL_SetMainReady();
#endif
    estack_init();
    memset(__tls_arena, 0, sizeof __tls_arena);
    df_tls_thread_init(0);
    cd_gil_init_boot_thread();
}

static int g_strict = -1;
static uint64_t x86_call_locked(uint64_t vma) {
    uint64_t (*f)(void) = (uint64_t (*)(void))__ij_resolve(vma);
    uint64_t before = rsp;
    rsp -= 8;
    *(uint64_t *)(uintptr_t)rsp = CD_RET_SENTINEL;
    uint64_t r = f();
    if (rsp != before) {
        if (g_strict < 0) g_strict = cd_env_on("RECOMP_STRICT_ESTACK");
        cd_log("estack imbalance after native->x86 call of 0x%llx: rsp moved by %lld (expected 0)",
               (unsigned long long)vma, (long long)(rsp - before));
        if (g_strict) cd_fatal("estack imbalance (RECOMP_STRICT_ESTACK)");
        rsp = before;
    }
    return r;
}

uint64_t cd_x86_call(uint64_t vma) {
    int held = cd_gil_held();
    if (!held) cd_gil_enter();
    uint64_t r = x86_call_locked(vma);
    if (!held) cd_gil_leave();
    return r;
}

uint64_t cd_x86_call1(uint64_t vma, uint64_t a0) {
    int held = cd_gil_held();
    if (!held) cd_gil_enter();
    rdi = a0;
    uint64_t r = x86_call_locked(vma);
    if (!held) cd_gil_leave();
    return r;
}

uint64_t cd_x86_call2(uint64_t vma, uint64_t a0, uint64_t a1) {
    int held = cd_gil_held();
    if (!held) cd_gil_enter();
    rdi = a0; rsi = a1;
    uint64_t r = x86_call_locked(vma);
    if (!held) cd_gil_leave();
    return r;
}

uint64_t cd_x86_call3(uint64_t vma, uint64_t a0, uint64_t a1, uint64_t a2) {
    int held = cd_gil_held();
    if (!held) cd_gil_enter();
    rdi = a0; rsi = a1; rdx = a2;
    uint64_t r = x86_call_locked(vma);
    if (!held) cd_gil_leave();
    return r;
}

uint64_t cd_x86_call4(uint64_t vma, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    int held = cd_gil_held();
    if (!held) cd_gil_enter();
    rdi = a0; rsi = a1; rdx = a2; rcx = a3;
    uint64_t r = x86_call_locked(vma);
    if (!held) cd_gil_leave();
    return r;
}

uint64_t cd_x86_call7(uint64_t vma, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                      uint64_t a4, uint64_t a5, uint64_t a6) {
    int held = cd_gil_held();
    if (!held) cd_gil_enter();
    rdi = a0; rsi = a1; rdx = a2; rcx = a3; r8 = a4; r9 = a5;
    rsp -= 8;
    *(uint64_t *)(uintptr_t)rsp = a6;
    uint64_t r = x86_call_locked(vma);
    rsp += 8;
    if (!held) cd_gil_leave();
    return r;
}

/* ---- x86 atexit registry ---- */
struct df_atexit { uint64_t fn, arg; int cxa; };
static struct df_atexit *g_atexit;
static int g_natexit, g_capatexit;

void df_register_atexit(uint64_t fn, uint64_t arg, int cxa) {
    if (g_natexit == g_capatexit) {
        g_capatexit = g_capatexit ? 2 * g_capatexit : 256;
        g_atexit = realloc(g_atexit, (size_t)g_capatexit * sizeof *g_atexit);
        if (!g_atexit) cd_fatal("out of memory (atexit registry)");
    }
    g_atexit[g_natexit++] = (struct df_atexit){fn, arg, cxa};
}

void df_run_x86_atexit(void) {
    while (g_natexit > 0) {
        struct df_atexit a = g_atexit[--g_natexit];
        if (a.cxa) cd_x86_call3(a.fn, a.arg, 0, 0);
        else cd_x86_call(a.fn);
    }
}

int cd_exit_without_destructors;
__attribute__((noreturn)) void cd_exit(int status) {
    if (!cd_env_on("RECOMP_SKIP_ATEXIT")) df_run_x86_atexit();
    if (cd_exit_without_destructors) { fflush(NULL); _exit(status); }
    exit(status);
}

static uint64_t g_argc, g_argv, g_envp;

static void run_image_init(const struct df_image *m) {
    if (m->dt_init) cd_x86_call3(m->B + m->dt_init, g_argc, g_argv, g_envp);
    if (m->dt_init_array) {
        const uint64_t *ia = (const uint64_t *)(uintptr_t)(m->B + m->dt_init_array);
        for (unsigned i = 0; i < m->dt_init_arraysz / 8; i++)
            if (ia[i] && ia[i] != ~0ull) cd_x86_call3(ia[i], g_argc, g_argv, g_envp);
    }
}

static void run_x86_init(void) {
    if (cd_env_on("RECOMP_NO_INIT")) return;
    int early = cd_env_on("RECOMP_EARLY");
    for (int i = df_nimages - 1; i >= 0; i--) {
        if (early) { cd_raw_str("[early] init of image "); cd_raw_str(df_images[i].name); cd_raw_str("\n"); }
        run_image_init(&df_images[i]);
    }
}

__attribute__((noreturn)) static void libc_start_main_emul(uint64_t main_vma, uint64_t argc, uint64_t argv) {
    g_argc = argc; g_argv = argv; g_envp = argv + 8 * (argc + 1);
    run_x86_init();
    if (cd_env_on("RECOMP_EARLY")) cd_raw_str("[early] calling x86 main\n");
    uint64_t r = cd_x86_call3(main_vma, g_argc, g_argv, g_envp);
    cd_exit((int)(uint32_t)r);
}

CD_X86ENTRY uint64_t __x86raw___libc_start_main(void) {
    uint64_t m = rdi, argc = rsi, argv = rdx;
    rsp += 8;
    libc_start_main_emul(m, argc, argv);
}

int cd_run_x86_start(int argc, char **argv, char **envp) {
    cd_runtime_init();
    int envc = 0; while (envp && envp[envc]) envc++;
    uint64_t need = 8ull * (uint64_t)(1 + argc + 1 + envc + 1 + 4);
    uint64_t sp = (rsp - need) & ~15ull;
    uint64_t *w = (uint64_t *)(uintptr_t)sp;
    int k = 0;
    w[k++] = (uint64_t)argc;
    for (int i = 0; i < argc; i++) w[k++] = (uint64_t)(uintptr_t)argv[i];
    w[k++] = 0;
    for (int i = 0; i < envc; i++) w[k++] = (uint64_t)(uintptr_t)envp[i];
    w[k++] = 0;
    w[k++] = 6; w[k++] = (uint64_t)sysconf(_SC_PAGESIZE);
    w[k++] = 0; w[k++] = 0;
    rsp = sp;
    rdx = 0;
    uint64_t (*start)(void) = (uint64_t (*)(void))__ij_resolve(DF_ENTRY);
    start();
    cd_fatal("x86 _start returned");
}
