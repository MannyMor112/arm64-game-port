/* col_cb.c - native (ARM64) -> lifted x86 callbacks with a generic signature.
 * Valid for every signature whose arguments are integers/pointers/floats with <= 8 FP arguments (audited for all UnityEngine
 * internal calls by scripts/scan_icalls.py: no by-value structs, no >8 FP). AAPCS64 integer args 7,8 are x6,x7, the rest are
 * 8-byte stack slots; SysV passes args 7.. on the stack in the same order.
 * Mono unwinds managed exceptions straight over our frames (mono_raise_exception never returns), so per-thread state is kept
 * in a side stack keyed by the native sp and dead entries are dropped at the next callback. */
#include "cd_rt.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

struct col_cb { uint64_t vma; const char *name; uint64_t n; };
struct cb_args { uint64_t x[8]; uint64_t d[8]; };
void col_cb_common(void) CD_HIDDEN;
uint64_t cd_x86_call_locked(uint64_t vma);
void cd_gil_get_cs(uint64_t cs[7]);
void cd_gil_set_cs(const uint64_t cs[7]);
void *wz_eh_get_top(void);
void wz_eh_set_top(void *);

#define CB_DEPTH 512
struct cb_frame { uintptr_t sp; uint64_t cs[7]; void *eh; };
static __thread struct cb_frame *cb_st;
static __thread int cb_n;

int col_cb_trace = -1;

CD_HIDDEN void col_cb_dispatch(struct cb_args *a, const uint64_t *stk, const struct col_cb *cb) {
    if (col_cb_trace < 0) col_cb_trace = cd_env_on("COL_CBTRACE");
    int held = cd_gil_held();
    if (!cb_st) cb_st = calloc(CB_DEPTH, sizeof *cb_st);
    if (!held) {
        int dropped = 0;
        while (cb_n > 0 && cb_st[cb_n - 1].sp <= (uintptr_t)stk) { cb_n--; dropped = 1; }
        if (dropped) { cd_gil_set_cs(cb_st[cb_n].cs); wz_eh_set_top(cb_st[cb_n].eh); }
        cd_gil_enter();
    }
    if (cb_n >= CB_DEPTH) cd_fatal("callback nesting > %d", CB_DEPTH);
    struct cb_frame *f = &cb_st[cb_n++];
    int depth = cb_n;
    f->sp = (uintptr_t)stk; f->eh = wz_eh_get_top();
    f->cs[0] = rsp; f->cs[1] = rbx; f->cs[2] = rbp; f->cs[3] = r12; f->cs[4] = r13; f->cs[5] = r14; f->cs[6] = r15;
    if (col_cb_trace) cd_log("cb> %s 0x%llx(%llx,%llx,%llx,%llx)", cb->name ? cb->name : "?", (unsigned long long)cb->vma,
        (unsigned long long)a->x[0], (unsigned long long)a->x[1], (unsigned long long)a->x[2], (unsigned long long)a->x[3]);
    ((struct col_cb *)cb)->n++;            /* under the lock */
    uint64_t sp0 = rsp;
    uint64_t sp = ((sp0 - 128) & ~15ull) - 8 * 16;
    uint64_t *w = (uint64_t *)(uintptr_t)sp;
    w[0] = a->x[6]; w[1] = a->x[7];
    for (int i = 0; i < 14; i++) w[2 + i] = stk[i];
    rsp = sp;
    rdi = a->x[0]; rsi = a->x[1]; rdx = a->x[2]; rcx = a->x[3]; r8 = a->x[4]; r9 = a->x[5]; rax = 8;
    uint8_t *const xm[8] = {xmm0, xmm1, xmm2, xmm3, xmm4, xmm5, xmm6, xmm7};
    for (int i = 0; i < 8; i++) { memcpy(xm[i], &a->d[i], 8); memset(xm[i] + 8, 0, 8); }
    a->x[0] = cd_x86_call_locked(cb->vma);
    a->x[0] = rax; a->x[1] = rdx;
    memcpy(&a->d[0], xmm0, 8); memcpy(&a->d[1], xmm1, 8);
    rsp = sp0;
    cb_n = depth - 1;
    if (col_cb_trace) cd_log("cb< %s = %llx", cb->name ? cb->name : "?", (unsigned long long)a->x[0]);
    if (!held) cd_gil_leave();
}

/* ---- thunk allocation: 32-byte records {ldr x16,#16; ldr x17,#20; br x17; nop; .quad cb; .quad common} ---- */
struct thunk { uint32_t code[4]; uint64_t cb, common; };
#define NPER 2048
static struct thunk *g_page; static struct col_cb *g_cbs; static int g_used = NPER, g_ncbp; static struct col_cb *g_cbp[32];
#define HN 65536
static struct { uint64_t vma; void *th; } g_h[HN];
static pthread_mutex_t g_lk = PTHREAD_MUTEX_INITIALIZER;

void *col_x86_thunk(uint64_t vma, const char *name) {
    if (df_in_impv(vma)) return __cd_import_ptrs[(vma - df_impv_base) >> 4];
    if (!vma || !CD_IN_TEXT(vma)) return (void *)(uintptr_t)vma;
    pthread_mutex_lock(&g_lk);
    unsigned h = (unsigned)((vma * 0x9E3779B97F4A7C15ull) >> 48);
    while (g_h[h].vma && g_h[h].vma != vma) h = (h + 1) & (HN - 1);
    if (!g_h[h].vma) {
        if (g_used == NPER) {
            /* RWX anonymous mapping: same requirement as the Mono JIT itself */
            g_page = mmap(0, NPER * sizeof *g_page, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (g_page == MAP_FAILED) cd_fatal("callback thunk mmap failed");
            g_cbs = calloc(NPER, sizeof *g_cbs); g_used = 0; if (g_ncbp < 32) g_cbp[g_ncbp++] = g_cbs;
        }
        struct thunk *t = &g_page[g_used]; struct col_cb *c = &g_cbs[g_used++];
        c->vma = vma; c->name = name ? strdup(name) : 0;
        t->code[0] = 0x58000090;    /* ldr x16, .+16 */
        t->code[1] = 0x580000b1;    /* ldr x17, .+20 */
        t->code[2] = 0xd61f0220;    /* br x17 */
        t->code[3] = 0xd503201f;
        t->cb = (uint64_t)(uintptr_t)c; t->common = (uint64_t)(uintptr_t)col_cb_common;
        __builtin___clear_cache((char *)t, (char *)(t + 1));
        g_h[h].vma = vma; g_h[h].th = t;
    }
    void *r = g_h[h].th;
    pthread_mutex_unlock(&g_lk);
    return r;
}

void col_cb_counts(int reset) {                /* measuring aid: how often Mono called which engine function */
    uint64_t all = 0; static struct col_cb *top[41]; int nt = 0;
    for (int p = 0; p < g_ncbp; p++) for (int i = 0; i < NPER; i++) {
        struct col_cb *c = &g_cbp[p][i]; if (!c->n) continue;
        all += c->n; int k = nt < 40 ? nt++ : 40;
        for (; k > 0 && top[k - 1]->n < c->n; k--) top[k] = top[k - 1];
        top[k] = c;
    }
    cd_log("callbacks: %llu", (unsigned long long)all);
    for (int i = 0; i < nt && !reset; i++) cd_log("callback %9llu %s 0x%llx", (unsigned long long)top[i]->n, top[i]->name ? top[i]->name : "?", (unsigned long long)top[i]->vma);
    for (int p = 0; p < g_ncbp; p++) for (int i = 0; i < NPER; i++) g_cbp[p][i].n = 0;
}
