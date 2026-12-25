/* fiber.c - Win32 fibers (ConvertThreadToFiber / CreateFiber / SwitchToFiber) backed by host ucontexts.
 *
 * Lifted code runs as native C calls on the host stack (guest call depth mirrors host stack depth), and the
 * i386 architectural state lives in the thread-local register bank.  A fiber therefore needs its own host
 * stack (ucontext) AND its own guest estack AND a snapshot of the register bank; the TEB/TLS (fs, __tls_arena)
 * stays per-thread like on Windows.  SwitchToFiber is called from lifted code through an import thunk, so the
 * shim saves the caller's bank, swapcontext()s, and restores its bank when resumed.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#if !defined(__ANDROID__)
#include <ucontext.h>
#else
/* Bionic has no ucontext functions; use a minimal aarch64 context switch below. */
#endif
#include <unistd.h>

#include "w32.h"

extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern __thread volatile uint32_t eflags, __fs_base, __gs_base, __tls_tp;
extern __thread volatile uint8_t cf, af, pf, zf, sf, tf, df, of;
extern __thread volatile uint8_t flag_if __asm__("if");
extern __thread volatile uint8_t fptop;
extern __thread volatile uint16_t fpu_cw, fpu_sw;
extern __thread volatile uint64_t _asm_program_counter;
extern __thread volatile __int128 xmm0, xmm1, xmm2, xmm3, xmm4, xmm5, xmm6, xmm7;
extern __thread volatile __int128 mm0, mm1, mm2, mm3, mm4, mm5, mm6, mm7;
extern __thread double w32_st[8]; extern __thread int64_t w32_sti[8];

uint32_t w32_guest_alloc(uint32_t n);
int32_t w32_call_guest(int32_t vma, int32_t a, int32_t b);

typedef struct {
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, eflags;
    uint32_t fs_base, gs_base, tls_tp;
    uint8_t cf, af, pf, zf, sf, tf, df, of, iflag, fptop;
    uint16_t fpu_cw, fpu_sw;
    uint64_t pc;
    __int128 xmm[8], mm[8];
    double st[8]; int64_t sti[8];
} w32_bank;

typedef struct w32_fiber {
    uint32_t handle;
    uint32_t start, param;
    uint32_t guest_sp;
    int done;
#if defined(__ANDROID__)
    void *sp;
#else
    ucontext_t ctx;
#endif
    void *hstack;
    w32_bank bank;
    struct w32_fiber *creator;
    struct w32_fiber *next;
} w32_fiber;

static pthread_mutex_t fb_lock = PTHREAD_MUTEX_INITIALIZER;
static w32_fiber *fb_list;
static __thread w32_fiber *cur_fb;
static __thread w32_fiber *main_fb;

static void save_bank(w32_fiber *fb) {
    w32_bank *b = &fb->bank;
    b->eax = eax; b->ecx = ecx; b->edx = edx; b->ebx = ebx;
    b->esp = esp; b->ebp = ebp; b->esi = esi; b->edi = edi;
    b->eflags = eflags; b->fs_base = __fs_base; b->gs_base = __gs_base; b->tls_tp = __tls_tp;
    b->cf = cf; b->af = af; b->pf = pf; b->zf = zf; b->sf = sf; b->tf = tf; b->df = df; b->of = of;
    b->iflag = flag_if; b->fptop = fptop; b->fpu_cw = fpu_cw; b->fpu_sw = fpu_sw;
    b->pc = _asm_program_counter;
    b->xmm[0] = xmm0; b->xmm[1] = xmm1; b->xmm[2] = xmm2; b->xmm[3] = xmm3;
    b->xmm[4] = xmm4; b->xmm[5] = xmm5; b->xmm[6] = xmm6; b->xmm[7] = xmm7;
    b->mm[0] = mm0; b->mm[1] = mm1; b->mm[2] = mm2; b->mm[3] = mm3;
    b->mm[4] = mm4; b->mm[5] = mm5; b->mm[6] = mm6; b->mm[7] = mm7;
    memcpy(b->st, w32_st, sizeof b->st); memcpy(b->sti, w32_sti, sizeof b->sti);
}

static void load_bank(w32_fiber *fb) {
    w32_bank *b = &fb->bank;
    eax = b->eax; ecx = b->ecx; edx = b->edx; ebx = b->ebx;
    esp = b->esp; ebp = b->ebp; esi = b->esi; edi = b->edi;
    eflags = b->eflags; __fs_base = b->fs_base; __gs_base = b->gs_base; __tls_tp = b->tls_tp;
    cf = b->cf; af = b->af; pf = b->pf; zf = b->zf; sf = b->sf; tf = b->tf; df = b->df; of = b->of;
    flag_if = b->iflag; fptop = b->fptop; fpu_cw = b->fpu_cw; fpu_sw = b->fpu_sw;
    _asm_program_counter = b->pc;
    xmm0 = b->xmm[0]; xmm1 = b->xmm[1]; xmm2 = b->xmm[2]; xmm3 = b->xmm[3];
    xmm4 = b->xmm[4]; xmm5 = b->xmm[5]; xmm6 = b->xmm[6]; xmm7 = b->xmm[7];
    mm0 = b->mm[0]; mm1 = b->mm[1]; mm2 = b->mm[2]; mm3 = b->mm[3];
    mm4 = b->mm[4]; mm5 = b->mm[5]; mm6 = b->mm[6]; mm7 = b->mm[7];
    memcpy(w32_st, b->st, sizeof b->st); memcpy(w32_sti, b->sti, sizeof b->sti);
}

static w32_fiber *fb_find(uint32_t handle) {
    pthread_mutex_lock(&fb_lock);
    w32_fiber *f = fb_list;
    while (f && f->handle != handle) f = f->next;
    pthread_mutex_unlock(&fb_lock);
    return f;
}

static uint32_t fb_register(w32_fiber *f) {
    f->handle = w32_guest_alloc(16);
    if (f->handle) memset((void *)(uintptr_t)f->handle, 0, 16);
    pthread_mutex_lock(&fb_lock);
    f->next = fb_list; fb_list = f;
    pthread_mutex_unlock(&fb_lock);
    return f->handle;
}

static w32_fiber *ensure_current(void) {
    if (cur_fb) return cur_fb;
    w32_fiber *f = calloc(1, sizeof *f);
    cur_fb = f; main_fb = f;
    save_bank(f);
    fb_register(f);
    return f;
}

static void fiber_tramp(void);
#if defined(__ANDROID__)
extern void w32_fiber_switch(void **old_sp, void *new_sp);
__asm__(
    ".text\n"
    ".global w32_fiber_switch\n"
    ".type w32_fiber_switch,%function\n"
    "w32_fiber_switch:\n"
    "  stp d8, d9, [sp, #-16]!\n"
    "  stp d10, d11, [sp, #-16]!\n"
    "  stp d12, d13, [sp, #-16]!\n"
    "  stp d14, d15, [sp, #-16]!\n"
    "  stp x19, x20, [sp, #-16]!\n"
    "  stp x21, x22, [sp, #-16]!\n"
    "  stp x23, x24, [sp, #-16]!\n"
    "  stp x25, x26, [sp, #-16]!\n"
    "  stp x27, x28, [sp, #-16]!\n"
    "  stp x29, x30, [sp, #-16]!\n"
    "  mov x2, sp\n"
    "  str x2, [x0]\n"
    "  mov sp, x1\n"
    "  ldp x29, x30, [sp], #16\n"
    "  ldp x27, x28, [sp], #16\n"
    "  ldp x25, x26, [sp], #16\n"
    "  ldp x23, x24, [sp], #16\n"
    "  ldp x21, x22, [sp], #16\n"
    "  ldp x19, x20, [sp], #16\n"
    "  ldp d14, d15, [sp], #16\n"
    "  ldp d12, d13, [sp], #16\n"
    "  ldp d10, d11, [sp], #16\n"
    "  ldp d8, d9, [sp], #16\n"
    "  ret\n"
    ".size w32_fiber_switch, .-w32_fiber_switch\n"
);
static void fiber_ctx_init(w32_fiber *f, void *hstack) {
    uintptr_t top = ((uintptr_t)hstack + (1u << 20)) & ~(uintptr_t)15;
    uint64_t *st = (uint64_t *)(top - 10 * 16);
    for (int i = 0; i < 20; i++) st[i] = 0;
    st[1] = (uint64_t)(uintptr_t)fiber_tramp;   /* x30: ldp x29,x30 then ret */
    f->sp = st;
}
static void fiber_ctx_swap(void **old_sp, void *new_sp) { w32_fiber_switch(old_sp, new_sp); }
#else
static void fiber_ctx_init(w32_fiber *f, void *hstack) {
    getcontext(&f->ctx);
    f->ctx.uc_stack.ss_sp = hstack;
    f->ctx.uc_stack.ss_size = 1u << 20;
    f->ctx.uc_link = NULL;
    makecontext(&f->ctx, fiber_tramp, 0);
}
static void fiber_ctx_swap(ucontext_t *old_ctx, ucontext_t *new_ctx) { swapcontext(old_ctx, new_ctx); }
#endif

static void fiber_tramp(void) {
    w32_fiber *fb = cur_fb;
    load_bank(fb);
    w32_call_guest((int32_t)fb->start, (int32_t)fb->param, 0);
    fb->done = 1;
    w32_fiber *to = fb->creator ? fb->creator : main_fb;
    if (to && to != fb) {
        save_bank(fb);
        cur_fb = to;
#if defined(__ANDROID__)
        fiber_ctx_swap(&fb->sp, to->sp);
#else
        swapcontext(&fb->ctx, &to->ctx);
#endif
    }
    for (;;) pause();
}

int32_t ConvertThreadToFiber(int32_t param) {
    (void)param;
    w32_fiber *f = ensure_current();
    return (int32_t)f->handle;
}
int32_t ConvertFiberToThread(void) { return 1; }

int32_t CreateFiber(int32_t size, int32_t start, int32_t param) {
    w32_fiber *f = calloc(1, sizeof *f);
    if (!f) return 0;
    f->start = (uint32_t)start; f->param = (uint32_t)param;
    uint32_t ssz = (uint32_t)size;
    if (ssz < 0x40000u) ssz = 0x40000u;
    uint32_t base = w32_guest_alloc(ssz);
    f->guest_sp = base + ssz - 64;
    f->creator = ensure_current();
    /* start with the thread's TEB/TLS state, zeroed general registers, fresh x87 control word */
    f->bank.fs_base = __fs_base; f->bank.gs_base = __gs_base; f->bank.tls_tp = __tls_tp;
    f->bank.esp = f->guest_sp; f->bank.ebp = f->guest_sp;
    f->bank.fpu_cw = 0x37F; f->bank.fptop = 0;
    void *hstack = mmap(NULL, 1u << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (hstack == MAP_FAILED) { free(f); return 0; }
    f->hstack = hstack;
    fiber_ctx_init(f, hstack);
    return (int32_t)fb_register(f);
}

int32_t DeleteFiber(int32_t h) {
    w32_fiber *f = fb_find((uint32_t)h);
    if (f) f->done = 1;
    return 0;
}

int32_t SwitchToFiber(int32_t h) {
    w32_fiber *cur = ensure_current();
    w32_fiber *tgt = fb_find((uint32_t)h);
    if (!tgt || tgt == cur) return 0;
    save_bank(cur);
    cur_fb = tgt;
#if defined(__ANDROID__)
    fiber_ctx_swap(&cur->sp, tgt->sp);
#else
    swapcontext(&cur->ctx, &tgt->ctx);
#endif
    /* resumed: whoever switched back set cur_fb = cur and their bank is live in the TLS blocks */
    load_bank(cur);
    return 0;
}
