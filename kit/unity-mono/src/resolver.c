/* resolver.c - indirect-transfer resolver for lifted images and native (ARM64) pointers. */
#include "df_rt.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct ij_ent { uint64_t vma; void *fn; };
extern const struct ij_ent __ij_table[] CD_HIDDEN;
extern const struct ij_ent __ij_table_end[] CD_HIDDEN;
extern void *const __df_impv_table[] CD_HIDDEN;
extern const char __start_cd_x86entry[] CD_HIDDEN;
extern const char __stop_cd_x86entry[] CD_HIDDEN;

uint64_t g_native_tgt CD_HIDDEN; int g_native_k CD_HIDDEN = -1;      /* native_thunk.S: -1 = release the lock around the call, -2 = keep it */
static uint64_t g_interp_vma;
static int g_trace = -1;

int cd_is_x86entry(uint64_t a) {
    return a >= (uint64_t)(uintptr_t)__start_cd_x86entry && a < (uint64_t)(uintptr_t)__stop_cd_x86entry;
}

static void *table_find(uint64_t v) {
    /* Direct-mapped cache of table indices in front of the binary search. An entry is only a hint: it is checked against
     * the table itself, so it needs no lock and cannot go stale (the table is constant). */
    static uint32_t cache[1u << 14];
    size_t n = (size_t)(__ij_table_end - __ij_table);
    uint32_t *slot = &cache[(v * 0x9E3779B97F4A7C15ull) >> 50];
    size_t c = __atomic_load_n(slot, __ATOMIC_RELAXED);
    if (c < n && __ij_table[c].vma == v) return __ij_table[c].fn;
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t m = (lo + hi) / 2;
        if (__ij_table[m].vma < v) lo = m + 1;
        else hi = m;
    }
    if (lo == n || __ij_table[lo].vma != v) return 0;
    __atomic_store_n(slot, (uint32_t)lo, __ATOMIC_RELAXED);
    return __ij_table[lo].fn;
}

void *__ij_lookup(uint64_t vma) {
    void *f = table_find(vma);
    if (f) return f;
    if (df_in_impv(vma) && (vma & 15) == 0) {
        void *e = __df_impv_table[(vma - df_impv_base) >> 4];
        if (!e) cd_fatal("call through a native DATA import (IMPV 0x%llx)", (unsigned long long)vma);
        return e;
    }
    return 0;
}

CD_X86ENTRY uint64_t __cd_interp_tramp(void) {
    uint64_t v = g_interp_vma;
    return __x86_interp(v);
}

/* Native functions that only do a little work of their own and never wait keep the lifted-code lock: giving it away and taking it back costs
 * more than they do. Registered by name where the lifted code gets the pointer (col_dlsym, vkGet*ProcAddr). */
#define NATN 4096
static struct nat { uint64_t fn, n; const char *name; int keep; } g_nat[NATN];
static int g_count = -1;
static struct nat *nat_slot(uint64_t fn) {
    unsigned h = (unsigned)((fn * 0x9E3779B97F4A7C15ull) >> 52);
    for (int i = 0; i < NATN && g_nat[h].fn && g_nat[h].fn != fn; i++) h = (h + 1) % NATN;
    return !g_nat[h].fn || g_nat[h].fn == fn ? &g_nat[h] : 0;
}
void cd_native_reg(void *fn, const char *name, int keep) {             /* called with the lock held (dlsym and friends are lifted code's calls) */
    struct nat *e = nat_slot((uint64_t)(uintptr_t)fn); static int off = -1; if (off < 0) off = cd_env_on("COL_KEEP_OFF");
    if (e && fn) { e->name = strdup(name); e->keep = keep && !off; __atomic_store_n(&e->fn, (uint64_t)(uintptr_t)fn, __ATOMIC_RELEASE); }
}
struct ictr { uint64_t vma, n; };
static struct ictr g_ip[1024];
static int cmp_n(const void *a, const void *b) { const struct nat *x = a, *y = b; return x->n < y->n ? 1 : x->n > y->n ? -1 : 0; }
static int cmp_i(const void *a, const void *b) { const struct ictr *x = a, *y = b; return x->n < y->n ? 1 : x->n > y->n ? -1 : 0; }
void cd_native_counts(int reset) {                                      /* measuring aid: COL_NCOUNT=1, input "counts 0 0" */
    static struct nat t[NATN]; memcpy(t, g_nat, sizeof t); qsort(t, NATN, sizeof *t, cmp_n);
    for (int i = 0; i < 45 && t[i].n && !reset; i++) { Dl_info d; cd_log("native %9llu %s %s", (unsigned long long)t[i].n, t[i].keep ? "keep" : "free", t[i].name ? t[i].name : dladdr((void *)(uintptr_t)t[i].fn, &d) && d.dli_sname ? d.dli_sname : "?"); }
    static struct ictr u[1024]; memcpy(u, g_ip, sizeof u); qsort(u, 1024, sizeof *u, cmp_i);
    for (int i = 0; i < 20 && u[i].n && !reset; i++) cd_log("interp %9llu 0x%llx", (unsigned long long)u[i].n, (unsigned long long)u[i].vma);
    for (int i = 0; i < NATN; i++) g_nat[i].n = 0;
    memset(g_ip, 0, sizeof g_ip);
}

void cd_interp_count(uint64_t vma) {
    if (g_count < 0) g_count = cd_env_on("COL_NCOUNT");
    if (g_count) for (unsigned h = (unsigned)(vma >> 1) & 1023, i = 0; i < 1024; i++, h = (h + 1) & 1023) if (!g_ip[h].vma || g_ip[h].vma == vma) { g_ip[h].vma = vma; g_ip[h].n++; break; }
}

/* direct-mapped cache of transfer targets (only touched under the lifted-code lock); k != 0: a native function */
#define IJC_BITS 15
static struct { uint64_t vma; void *fn; int k; struct nat *e; } g_ijc[1u << IJC_BITS];
void *__ij_resolve(uint64_t vma) {
    __typeof__(&g_ijc[0]) c = &g_ijc[((vma >> 1) ^ (vma >> 16)) & ((1u << IJC_BITS) - 1)];
    if (__builtin_expect(c->vma == vma && vma, 1)) {
        if (c->k) { g_native_tgt = vma; g_native_k = c->k; if (c->e) c->e->n++; }
        return c->fn;
    }
    void *f = __ij_lookup(vma);
    if (f) { c->vma = vma; c->fn = f; c->k = 0; return f; }
    if (cd_is_x86entry(vma)) return (void *)(uintptr_t)vma;
    if (g_trace < 0) g_trace = cd_env_on("RECOMP_IJTRACE");
    if (g_count < 0) g_count = cd_env_on("COL_NCOUNT");
    if (df_in_text(vma)) {
        if (g_trace) {
            uint64_t o;
            const char *n = df_addr_name(vma, &o);
            cd_log("ij_resolve: no lifted entry for %s+0x%llx, interpreting (last lifted pc 0x%llx)",
                   n, (unsigned long long)o, (unsigned long long)_asm_program_counter);
        }
        g_interp_vma = vma;
        return (void *)__cd_interp_tramp;
    }
    if (vma == 0)
        cd_fatal("indirect call/jmp to NULL from lifted pc 0x%llx", (unsigned long long)_asm_program_counter);
    if (df_image_of(vma) >= 0 || df_in_impv(vma))
        cd_fatal("indirect transfer into x86 non-code address 0x%llx (lifted pc 0x%llx)",
                 (unsigned long long)vma, (unsigned long long)_asm_program_counter);
    if (g_trace)
        cd_log("ij_resolve: native pointer 0x%llx -> x86_native_thunk", (unsigned long long)vma);
    struct nat *e = nat_slot(vma);
    if (g_count && e && !e->fn) e->fn = vma;
    c->vma = vma; c->fn = (void *)x86_native_thunk; c->k = g_native_k = e && e->fn == vma && e->keep ? -2 : -1; c->e = g_count ? e : 0;
    if (c->e) e->n++;
    g_native_tgt = vma;
    return (void *)x86_native_thunk;
}

uint64_t __ij_resolve_call(uint64_t vma) {
    uint64_t (*f)(void) = (uint64_t (*)(void))__ij_resolve(vma);
    return f();
}
