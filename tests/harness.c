/* Minimal host for lifted code (tests/run_e2e.py): maps the x86 image, runs each t_* on the emulated stack and compares
 * it with the native build of the same source. Generated beside it: cases.inc (CASE), table.inc (ENT), relocs.inc (REL), stubs.inc (STUB: PLT stub -> the lifted function it binds to). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
typedef uint64_t u64;
extern u64 rax, rdi, rsi, rsp, rbx, rbp, r12, r13, r14, r15;
#define CASE(n, vma) u64 n(u64, u64);
#define ENT(vma) u64 function_##vma(void);
#include "cases.inc"
#include "table.inc"
#undef CASE
#undef ENT
struct ent { u64 vma; u64 (*fn)(void); };
#define ENT(vma) {0x##vma##ull, function_##vma},
static const struct ent table[] = {
#include "table.inc"
};
static int resolved;
void *__ij_resolve(u64 v) {
    resolved++;
    for (size_t i = 0; i < sizeof table / sizeof *table; i++) if (table[i].vma == v) return (void *)table[i].fn;
    fprintf(stderr, "no lifted function at %#llx\n", (unsigned long long)v); exit(3);
}
u64 __x86_interp(u64 v) { fprintf(stderr, "interpreter needed at %#llx\n", (unsigned long long)v); exit(3); }

#define STUB(stub, fn) u64 unknown_##stub(void) { return function_##fn(); }
#include "stubs.inc"
/* the kit's runtime (src/intrinsics.ll) provides this one */
void rep_movsq(u64 *d, const u64 *s, u64 n) __asm__("cdx.rep_movsq_memcpy.void.i8p.i8p.i64");
void rep_movsq(u64 *d, const u64 *s, u64 n) { while (n--) *d++ = *s++; }

static u64 lifted(u64 vma, u64 a, u64 b) {
    u64 top = rsp, keep[6] = {rbx = 11, rbp = 12, r12 = 13, r13 = 14, r14 = 15, r15 = 16};
    rdi = a; rsi = b; rsp -= 8; *(u64 *)rsp = 0xdead;
    ((u64 (*)(void))__ij_resolve(vma))();
    u64 now[6] = {rbx, rbp, r12, r13, r14, r15};
    if (rsp != top || memcmp(now, keep, sizeof keep)) { fprintf(stderr, "stack or callee-saved registers not restored\n"); exit(4); }
    return rax;
}
int main(int argc, char **argv) {
    (void)argc;
    FILE *f = fopen(argv[1], "rb"); static unsigned char img[1 << 20]; size_t n = fread(img, 1, sizeof img, f); fclose(f);
    if (mmap((void *)IMAGE_BASE, 1 << 20, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void *)IMAGE_BASE) return 5;
    memcpy((void *)IMAGE_BASE, img, n);
#define REL(at, val) *(u64 *)(IMAGE_BASE + at) = IMAGE_BASE + val;
#include "relocs.inc"
    static unsigned char stack[1 << 18]; rsp = ((u64)(stack + sizeof stack - 4096)) & ~15ull;
    static const u64 v[] = {0, 1, 2, 3, 7, 10, 63, 255, 256, 32768, 0x7fffffff, 0x80000000, 0xffffffff, 0x123456789abcdefull,
                            0x7fffffffffffffffull, 0x8000000000000000ull, ~0ull, ~0ull - 6};
    int bad = 0, runs = 0; const int m = sizeof v / sizeof *v;
#define CASE(name, vma) for (int i = 0, fails = 0; i < m; i++) for (int j = 0; j < m; j++, runs++) { \
        u64 want = name(v[i], v[j]), got = lifted(IMAGE_BASE + vma, v[i], v[j]); \
        if (want != got) { bad++; if (fails++ < 3) printf("FAIL %s(%#llx, %#llx) = %#llx, want %#llx\n", #name, (unsigned long long)v[i], (unsigned long long)v[j], (unsigned long long)got, (unsigned long long)want); } }
#include "cases.inc"
    printf("%d runs, %d wrong, %d resolver calls\n", runs, bad, resolved);
    return bad != 0;
}
