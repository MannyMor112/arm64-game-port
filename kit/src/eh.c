/* eh.c - C++ exception context installation unwind (libgcc_s -> interpreter catch landing pad). */
#include "df_rt.h"
#include <setjmp.h>
#include <string.h>

typedef struct wz_eh_frame {
    struct wz_eh_frame *volatile prev;
    volatile uint64_t entry_rsp;
    volatile uint64_t fn_vma;
    volatile uint64_t lp_vma;
    jmp_buf jb;
} wz_eh_frame_t;

static _Thread_local wz_eh_frame_t *g_eh_top;
static uint64_t g_gcc_base;
static int g_eh_trace = -1;

static uint64_t gcc_base(void) {
    if (!g_gcc_base) {
        for (int i = 0; i < df_nimages; i++)
            if (!strcmp(df_images[i].name, "gcc_s")) { g_gcc_base = df_images[i].B; break; }
    }
    return g_gcc_base;
}

int wz_eh_is_install_site(uint64_t pc) {
    uint64_t b = gcc_base();
    if (!b || pc < b) return 0;
    uint64_t off = pc - b;
    return off == 0x1707eULL || off == 0x17255ULL || off == 0x17423ULL || off == 0x17558ULL;
}

__attribute__((noinline)) CD_HIDDEN uint64_t __wz_eh_tramp(uint64_t (*body)(void), uint64_t fn_vma) {
    wz_eh_frame_t f;
    f.prev = g_eh_top;
    f.entry_rsp = rsp;
    f.fn_vma = fn_vma;
    f.lp_vma = 0;
    g_eh_top = &f;
    if (setjmp(f.jb) == 0) {
        uint64_t r = body();
        g_eh_top = f.prev;
        return r;
    }
    uint64_t r = __x86_interp_eh(f.lp_vma, f.entry_rsp);
    g_eh_top = f.prev;
    return r;
}

__attribute__((noreturn)) void wz_eh_install_context(uint64_t lp_vma) {
    if (g_eh_trace < 0) g_eh_trace = cd_env_on("RECOMP_EH_TRACE");
    wz_eh_frame_t *f = g_eh_top;
    while (f && f->entry_rsp < rsp) f = f->prev;
    if (!f) {
        cd_fatal("eh: no enclosing catch frame for landing pad 0x%llx (rsp=0x%llx, pc=0x%llx)",
                 (unsigned long long)lp_vma, (unsigned long long)rsp, (unsigned long long)_asm_program_counter);
    }
    if (g_eh_trace) {
        cd_log("eh: install lp=0x%llx rsp=0x%llx -> frame fn=0x%llx entry_rsp=0x%llx rax=0x%llx rdx=0x%llx",
               (unsigned long long)lp_vma, (unsigned long long)rsp,
               (unsigned long long)f->fn_vma, (unsigned long long)f->entry_rsp,
               (unsigned long long)rax, (unsigned long long)rdx);
    }
    g_eh_top = f;
    f->lp_vma = lp_vma;
    _asm_program_counter = lp_vma;
    longjmp(f->jb, 1);
}

/* ---- AA: x86 _setjmp / __longjmp_chk on top of the same frames (pass_eh wraps every _setjmp caller) ----
 * x86 jmp_buf (opaque to the game): [0]rbx [1]rbp [2..5]r12..r15 [6]rsp after the call [7]return pc
 * [9]native frame of the wrapped caller. longjmp restores them, sets rax = val, and continues the wrapped
 * function in the interpreter from the return pc until it returns (same path as a C++ landing pad). */
void aa_sj_save(uint64_t *env, uint64_t rsp_after, uint64_t pc) {
    env[0] = rbx; env[1] = rbp; env[2] = r12; env[3] = r13; env[4] = r14; env[5] = r15;
    env[6] = rsp_after; env[7] = pc; env[9] = (uint64_t)(uintptr_t)g_eh_top;
    if (!g_eh_top) cd_fatal("setjmp from x86 0x%llx outside a wrapped function (pass_eh sjlj list)", (unsigned long long)pc);
}
__attribute__((noreturn)) void aa_sj_longjmp(const uint64_t *env, uint64_t val) {
    wz_eh_frame_t *want = (wz_eh_frame_t *)(uintptr_t)env[9], *f = g_eh_top;
    while (f && f != want) f = f->prev;
    if (!f) cd_fatal("longjmp: setjmp frame 0x%llx no longer live (pc 0x%llx)", (unsigned long long)env[9], (unsigned long long)env[7]);
    if (g_eh_trace < 0) g_eh_trace = cd_env_on("RECOMP_EH_TRACE");
    if (g_eh_trace) cd_log("longjmp -> pc 0x%llx rsp 0x%llx val %llu", (unsigned long long)env[7], (unsigned long long)env[6], (unsigned long long)val);
    rbx = env[0]; rbp = env[1]; r12 = env[2]; r13 = env[3]; r14 = env[4]; r15 = env[5];
    rsp = env[6]; rax = val ? (uint32_t)val : 1;
    g_eh_top = f; f->lp_vma = env[7]; _asm_program_counter = env[7];
    longjmp(f->jb, 1);
}
