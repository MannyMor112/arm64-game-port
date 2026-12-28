/* guest_jmp.c - MSVC setjmp/longjmp of lifted code, and coroutines built from them.
 *
 * longjmp must unwind the guest stack and the host C stack. After every _setjmp3 the lifter starts a continuation function that takes a host
 * setjmp in its own C frame (w32_setjmp_slot). The slot is found again by what the guest's jmp_buf says - stack pointer and return address -
 * not by where the buffer is: games copy jmp_bufs, and a buffer filled by an earlier call of the same frame is as good as the newest one.
 *
 * Coroutines: a scheduler does setjmp, loads esp with a private stack and calls the script there; yield and resume are longjmps between the
 * two stacks. A lifted function's C frame lives on the host stack, so each such guest stack needs a host stack too. `costack VA NEXT` in
 * scripts/guest_patches.txt marks the instruction that loads esp; w32_co_start then continues at NEXT on a host stack of its own. A longjmp to
 * a frame on another host stack switches there first. A guest stack that is started again gets its old host stack, from the top. */
#include <pthread.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>
#include "w32.h"
extern __thread volatile uint32_t eax, ebx, edi, esi, esp, ebp, __fs_base;
int32_t *__ij_resolve(uint32_t target);

typedef struct co { void *sp; uint8_t *stack; uint32_t guest_sp, entry; struct co *next; } co;
typedef struct { uint32_t esp, ret, used; co *on; jmp_buf env; } sj_slot;
#define SJ_SLOTS 4096
#define CO_STACK (1u << 20)
static __thread sj_slot *slots;                 /* a guest stack belongs to one thread, so do its frames */
static __thread co main_co, *cur, *cos;
static __thread sj_slot *pending; static __thread int pending_val;
static __thread uint32_t stamp;

/* MSVC jmp_buf: ebp, ebx, edi, esi, esp, eip, SEH registration, try level, 'VC20', unwind function, data */
static sj_slot *find(uint32_t buf, int make) {
    const uint32_t *f = (const uint32_t *)(uintptr_t)buf;
    uint32_t h = (f[4] >> 2) * 2654435761u ^ f[5] * 40503u;
    sj_slot *old = NULL;
    if (!slots) slots = calloc(SJ_SLOTS, sizeof *slots);
    for (int i = 0; i < 64; i++) {
        sj_slot *s = &slots[(h + (uint32_t)i) & (SJ_SLOTS - 1)];
        if (s->used && s->esp == f[4] && s->ret == f[5]) return s;
        if (!s->used && !make) return NULL;
        if (!s->used) { old = s; break; }
        if (!old || (int32_t)(s->used - old->used) < 0) old = s;      /* the least recently used of the window makes room */
    }
    if (!make) return NULL;
    old->esp = f[4]; old->ret = f[5];
    return old;
}
void *w32_setjmp_slot(uint32_t buf) {
    if (!cur) cur = &main_co;
    sj_slot *s = find(buf, 1);
    if (!++stamp) stamp = 1;
    s->used = stamp; s->on = cur;
    return (void *)&s->env;
}

/* save the callee-saved registers and the stack pointer to *old, continue at `new` */
void w32_ctx_switch(void **old, void *new);
#if defined(__aarch64__)
__asm__(".text\n.p2align 2\n.global w32_ctx_switch\n.hidden w32_ctx_switch\n.type w32_ctx_switch,%function\nw32_ctx_switch:\n"
        "  sub sp, sp, #160\n  stp d8, d9, [sp]\n  stp d10, d11, [sp, #16]\n  stp d12, d13, [sp, #32]\n  stp d14, d15, [sp, #48]\n"
        "  stp x19, x20, [sp, #64]\n  stp x21, x22, [sp, #80]\n  stp x23, x24, [sp, #96]\n  stp x25, x26, [sp, #112]\n"
        "  stp x27, x28, [sp, #128]\n  stp x29, x30, [sp, #144]\n  mov x2, sp\n  str x2, [x0]\n  mov sp, x1\n"
        "  ldp d8, d9, [sp]\n  ldp d10, d11, [sp, #16]\n  ldp d12, d13, [sp, #32]\n  ldp d14, d15, [sp, #48]\n"
        "  ldp x19, x20, [sp, #64]\n  ldp x21, x22, [sp, #80]\n  ldp x23, x24, [sp, #96]\n  ldp x25, x26, [sp, #112]\n"
        "  ldp x27, x28, [sp, #128]\n  ldp x29, x30, [sp, #144]\n  add sp, sp, #160\n  ret\n.size w32_ctx_switch, .-w32_ctx_switch\n");
static void *first_frame(uint8_t *top, void (*fn)(void)) { uint64_t *s = (uint64_t *)top - 20; for (int i = 0; i < 20; i++) s[i] = 0; s[19] = (uint64_t)(uintptr_t)fn; return s; }
#elif defined(__x86_64__)
__asm__(".text\n.global w32_ctx_switch\n.hidden w32_ctx_switch\n.type w32_ctx_switch,@function\nw32_ctx_switch:\n"
        "  pushq %rbp\n  pushq %rbx\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n  movq %rsp, (%rdi)\n  movq %rsi, %rsp\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbx\n  popq %rbp\n  ret\n.size w32_ctx_switch, .-w32_ctx_switch\n");
static void *first_frame(uint8_t *top, void (*fn)(void)) { uint64_t *s = (uint64_t *)top - 8; for (int i = 0; i < 8; i++) s[i] = 0; s[6] = (uint64_t)(uintptr_t)fn; return s; }
#endif

static void switch_to(co *to) {
    co *me = cur;
    cur = to;
    w32_ctx_switch(&me->sp, to->sp);
    sj_slot *s = pending; pending = NULL;                       /* back here only because of a longjmp to a frame on this stack */
    if (!s) w32_fatal("coroutine resumed without a longjmp");
    _longjmp(s->env, pending_val);
}
void w32_guest_longjmp(uint32_t buf, uint32_t val) {
    sj_slot *s = find(buf, 0);
    const uint32_t *f = (const uint32_t *)(uintptr_t)buf;
    if (!s) { void w32_stack_codes(int); w32_log("longjmp(%#x, %u): no setjmp seen for esp %#x, return address %#x", buf, val, f[4], f[5]); w32_stack_codes(400); w32_fatal("longjmp to unknown frame"); }
    ebp = f[0]; ebx = f[1]; edi = f[2]; esi = f[3]; esp = f[4] + 4;
    if (__fs_base) *(uint32_t *)(uintptr_t)__fs_base = f[6];   /* SEH chain as it was at setjmp */
    int rv = val ? (int)val : 1;
    eax = (uint32_t)rv;
    if (s->on != cur) { pending = s; pending_val = rv; switch_to(s->on); }
    _longjmp(s->env, rv);
}
static void co_main(void) {
    ((int32_t (*)(void))__ij_resolve(cur->entry))();
    w32_fatal("coroutine %#x returned from its first function", cur->entry);
}
void w32_co_start(uint32_t entry) {
    static int n;
    if (!cur) cur = &main_co;
    co *c = cos;
    while (c && c->guest_sp != esp) c = c->next;
    if (!c) {
        c = calloc(1, sizeof *c);
        c->stack = mmap(NULL, CO_STACK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (c->stack == MAP_FAILED) w32_fatal("no memory for a coroutine stack");
        mprotect(c->stack, 4096, PROT_NONE);
        c->guest_sp = esp; c->next = cos; cos = c;
        if (n++ < 3 || !(n & 63)) w32_log("coroutine %d: guest stack %#x, entry %#x", n, esp, entry);
    }
    if (c == cur) w32_fatal("coroutine %#x starts itself", entry);
    c->entry = entry;
    c->sp = first_frame(c->stack + CO_STACK, co_main);
    switch_to(c);
}
