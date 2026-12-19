/* helpers32.c - intrinsics called by the lifted IR: flags, division, strings, x87, SIMD, resolver, IAT.
 *
 * Calling convention note: the lifted code calls these as ordinary C functions (i32/i128 args); they are also
 * the functions the import trampolines use, so everything here must be reentrant and lock-free.
 */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "w32.h"

typedef float   f4 __attribute__((vector_size(16)));
typedef double  d2 __attribute__((vector_size(16)));
typedef int32_t i4 __attribute__((vector_size(16)));
typedef __int128 i128;

extern volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern volatile uint8_t cf, af, pf, zf, sf, of, df;
typedef int32_t i32;
extern volatile uint64_t _asm_program_counter;

/* ------------------------------------------------------------------ flags */
uint32_t w32_parity(uint32_t b) {
    uint32_t v = b & 0xFF, c = 0;
    while (v) { c ^= v & 1; v >>= 1; }
    return !(c & 1);
}

int w32_shift_cf(uint32_t a, uint32_t c, uint32_t kind) {
    if (!c || c > 31) return 0;
    (void)kind;
    return (a >> (c - 1)) & 1;
}

uint32_t w32_rotate(uint32_t a, uint32_t c, uint32_t kind) {
    c &= 31;
    if (!c) return a;
    switch (kind) {
    case 1: return (a << c) | (a >> (32 - c));
    case 2: return (a >> c) | (a << (32 - c));
    case 3: { uint64_t w = ((uint64_t)(cf & 1) << 32) | a; w = ((w << c) | (w >> (33 - c))) & 0x1FFFFFFFFull;
              cf = (w >> 32) & 1; return (uint32_t)w; }
    default: { uint64_t w = ((uint64_t)(cf & 1) << 32) | a; w = ((w >> c) | (w << (33 - c))) & 0x1FFFFFFFFull;
               cf = (w >> 32) & 1; return (uint32_t)w; }
    }
}

uint32_t w32_imul_lo(int32_t a, int32_t b) { return (uint32_t)((int64_t)a * (int64_t)b); }
uint32_t w32_imul_hi(int32_t a, int32_t b) { return (uint32_t)(((int64_t)a * (int64_t)b) >> 32); }
uint32_t w32_mul_hi(uint32_t a, uint32_t b) { return (uint32_t)(((uint64_t)a * (uint64_t)b) >> 32); }

uint32_t w32_idiv_quot(int32_t hi, uint32_t lo, int32_t d) {
    int64_t n = ((int64_t)hi << 32) | lo;
    if (!d) w32_fatal("idiv by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint32_t)(n / d);
}
uint32_t w32_idiv_rem(int32_t hi, uint32_t lo, int32_t d) {
    int64_t n = ((int64_t)hi << 32) | lo;
    if (!d) w32_fatal("idiv by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint32_t)(n % d);
}
uint32_t w32_div_quot(uint32_t hi, uint32_t lo, uint32_t d) {
    uint64_t n = ((uint64_t)hi << 32) | lo;
    if (!d) w32_fatal("div by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint32_t)(n / d);
}
uint32_t w32_div_rem(uint32_t hi, uint32_t lo, uint32_t d) {
    uint64_t n = ((uint64_t)hi << 32) | lo;
    if (!d) w32_fatal("div by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint32_t)(n % d);
}

uint32_t w32_shld(uint32_t a, uint32_t b, uint32_t c) { c &= 31; return c ? (a << c) | (b >> (32 - c)) : a; }
uint32_t w32_shrd(uint32_t a, uint32_t b, uint32_t c) { c &= 31; return c ? (a >> c) | (b << (32 - c)) : a; }

uint32_t w32_bitop(uint32_t a, uint32_t idx, uint32_t kind) {
    uint32_t m = 1u << (idx & 31);
    switch (kind) {
    case 1: return a | m;
    case 2: return a & ~m;
    case 3: return a ^ m;
    default: return a;
    }
}
int w32_bit(uint32_t a, uint32_t idx) { return (a >> (idx & 31)) & 1; }
uint32_t w32_bsf(uint32_t a) { return a ? (uint32_t)__builtin_ctz(a) : 0; }
uint32_t w32_bsr(uint32_t a) { return a ? 31u - (uint32_t)__builtin_clz(a) : 0; }
uint32_t w32_bswap(uint32_t a) { return __builtin_bswap32(a); }
int32_t w32_sext8(uint32_t a) { return (int8_t)a; }
int32_t w32_sext16(uint32_t a) { return (int16_t)a; }
int32_t w32_sext16_shift(uint32_t a) { return ((int16_t)a < 0) ? (int32_t)0xFFFF : 0; }
uint32_t w32_lahf(void) {
    return ((sf & 1) << 7) | ((zf & 1) << 6) | ((af & 1) << 4) | ((pf & 1) << 2) | 2 | (cf & 1);
}
void w32_sahf(uint32_t v) {
    sf = (v >> 7) & 1; zf = (v >> 6) & 1; af = (v >> 4) & 1; pf = (v >> 2) & 1; cf = v & 1;
}
void w32_enter(uint32_t size, uint32_t level) {
    (void)level;
    esp -= 4;
    *(uint32_t *)(uintptr_t)esp = ebp;
    ebp = esp;
    esp -= size;
}
void w32_cpuid(uint32_t leaf, uint32_t sub) {
    (void)sub;
    switch (leaf) {
    case 0: eax = 0xB; ebx = 0x756E6547; edx = 0x49656E69; ecx = 0x6C65746E; break;
    case 1: eax = 0x000306A9; ebx = 0x00100800; ecx = 0x0098E3BD; edx = 0xBFEBFBFF; break;
    case 7: eax = sub; ebx = 0; ecx = 0; edx = 0; break;
    default: eax = ebx = ecx = edx = 0;
    }
}
static uint64_t rdtsc_now(void) { uint64_t t; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(t)); return t; }
uint32_t w32_rdtsc_lo(void) { return (uint32_t)rdtsc_now(); }
uint32_t w32_rdtsc_hi(void) { return (uint32_t)(rdtsc_now() >> 32); }

static int undef_count;
void w32_undef(uint32_t pc, uint32_t op) {
    if (undef_count++ < 64) w32_log("UNDEF insn pc=%#x opcode=%#x", pc, op);
}
void w32_int(uint32_t pc, uint32_t n) {
    if (n == 3) return;
    w32_log("INT %u at %#x (ignored)", n, pc);
}
void w32_hlt(uint32_t pc) { w32_log("HLT at %#x", pc); }

/* ------------------------------------------------------------------ string ops */
void w32_string(uint32_t kind, uint32_t size, uint32_t rep) {
    uint32_t n = rep ? ecx : 1;
    int32_t d = (df & 1) ? -(int32_t)size : (int32_t)size;
    switch (kind) {
    case 1:
        memmove((void *)(uintptr_t)edi, (const void *)(uintptr_t)esi, (size_t)size * (rep ? n : 1));
        edi += d * (int32_t)n; esi += d * (int32_t)n;
        break;
    case 2:
        for (uint32_t i = 0; i < n; i++, edi += d) memcpy((void *)(uintptr_t)edi, (const void *)&eax, size);
        break;
    case 3:
        for (uint32_t i = 0; i < n; i++, esi += d) memcpy((void *)&eax, (const void *)(uintptr_t)esi, size);
        break;
    case 4: {
        uint32_t acc = (size == 1) ? (eax & 0xFF) : eax;
        for (uint32_t i = 0; i < n; i++, edi += d) {
            uint32_t v = 0;
            memcpy(&v, (void *)(uintptr_t)edi, size);
            uint32_t r = acc - v;
            zf = (r == 0); cf = acc < v; sf = (int32_t)r < 0;
            if (rep == 1 && !zf) break;
            if (rep == 2 && zf) break;
        }
        break; }
    case 5:
        for (uint32_t i = 0; i < n; i++, esi += d, edi += d) {
            uint32_t a = 0, b = 0;
            memcpy(&a, (void *)(uintptr_t)esi, size);
            memcpy(&b, (void *)(uintptr_t)edi, size);
            uint32_t r = a - b;
            zf = (r == 0); cf = a < b; sf = (int32_t)r < 0;
            if (rep == 1 && !zf) break;
            if (rep == 2 && zf) break;
        }
        break;
    }
    if (rep) ecx = 0;
}

/* ------------------------------------------------------------------ x87 */
extern volatile long double st0, st1, st2, st3, st4, st5, st6, st7;
extern volatile uint8_t fptop, fpu_cw;
extern volatile uint16_t fpu_sw;
static volatile long double *const ST[8] = {&st0, &st1, &st2, &st3, &st4, &st5, &st6, &st7};
#define T(i) ST[(fptop + (i)) & 7]

static long double src_flt(uint32_t size, uint32_t a) {
    const void *p = (const void *)(uintptr_t)a;
    switch (size) {
    case 4: return *(const float *)p;
    case 8: return *(const double *)p;
    case 10: return *(const long double *)p;
    default: return 0.0L;
    }
}
static long double src_int(uint32_t size, uint32_t a) {
    const void *p = (const void *)(uintptr_t)a;
    switch (size) {
    case 2: return (long double)(*(const int16_t *)p);
    case 4: return (long double)(*(const int32_t *)p);
    case 8: return (long double)(*(const int64_t *)p);
    default: return 0.0L;
    }
}
static void st_flt(uint32_t size, uint32_t a, long double v) {
    if (size == 4) *(float *)(uintptr_t)a = (float)v;
    else if (size == 10) *(long double *)(uintptr_t)a = v;
    else *(double *)(uintptr_t)a = (double)v;
}
static void st_int(uint32_t size, uint32_t a, long double v) {
    if (size == 2) *(int16_t *)(uintptr_t)a = (int16_t)v;
    else if (size == 8) *(int64_t *)(uintptr_t)a = (int64_t)v;
    else *(int32_t *)(uintptr_t)a = (int32_t)v;
}
static void set_cc(long double x, long double y) {          /* x = st0-ish, y = operand */
    uint16_t s = (uint16_t)(fpu_sw & ~0x4500);
    if (x != x || y != y) s |= 0x0100;
    else if (x > y) s |= 0x0100;
    else if (x < y) s |= 0x4100;
    else s |= 0x4000;
    fpu_sw = s;
    cf = (x < y); zf = (x == y); pf = (x != x || y != y);
}

/* kind table (mirrors the lifter's w32_fpu kinds); a0/a1 are memory operands or register numbers */
void w32_fpu(uint32_t k, uint32_t a0, uint32_t sz) {
    switch (k) {
    case 1: fptop = (fptop - 1) & 7; *ST[fptop] = src_flt(sz, a0); break;        /* fld */
    case 2: fptop = (fptop - 1) & 7; *ST[fptop] = src_int(sz, a0); break;        /* fild */
    case 3: st_flt(sz ? sz : 4, a0, *T(0)); break;                                /* fst */
    case 4: st_flt(sz ? sz : 4, a0, *T(0)); fptop = (fptop + 1) & 7; break;       /* fstp */
    case 5: st_int(sz ? sz : 4, a0, *T(0)); break;                                /* fist */
    case 6: case 81: st_int(sz ? sz : 4, a0, *T(0)); fptop = (fptop + 1) & 7; break;
    case 91: *T(0) += src_int(sz ? sz : 4, a0); break;
    case 92: *T(0) *= src_int(sz ? sz : 4, a0); break;
    case 93: set_cc(*T(0), src_int(sz ? sz : 4, a0)); break;
    case 94: *T(0) -= src_int(sz ? sz : 4, a0); break;
    case 95: *T(0) /= src_int(sz ? sz : 4, a0); break;
    case 7: *T(0) += src_flt(sz ? sz : 4, a0); break;                             /* fadd */
    case 8: *T(1) += *T(0); fptop = (fptop + 1) & 7; break;                        /* faddp */
    case 9: *T(0) -= src_flt(sz ? sz : 4, a0); break;
    case 10: *T(1) = *T(0) - *T(1); fptop = (fptop + 1) & 7; break;
    case 11: *T(0) = src_flt(sz ? sz : 4, a0) - *T(0); break;
    case 12: { long double t = *T(0); *T(1) = t - *T(1); fptop = (fptop + 1) & 7; break; }
    case 13: *T(0) *= src_flt(sz ? sz : 4, a0); break;
    case 14: *T(1) *= *T(0); fptop = (fptop + 1) & 7; break;
    case 15: *T(0) /= src_flt(sz ? sz : 4, a0); break;
    case 16: *T(1) = *T(0) * *T(1); fptop = (fptop + 1) & 7; break;
    case 17: *T(0) = src_flt(sz ? sz : 4, a0) / *T(0); break;
    case 18: { long double t = *T(0); *T(1) = *T(1) / t; fptop = (fptop + 1) & 7; break; }
    case 19: case 22: set_cc(*T(0), src_flt(sz ? sz : 4, a0)); break;
    case 20: case 23: set_cc(*T(0), src_flt(sz ? sz : 4, a0)); fptop = (fptop + 1) & 7; break;
    case 21: case 24: fptop = (fptop + 2) & 7; break;
    case 25: case 27: set_cc(*T(0), *T(1)); break;
    case 26: case 28: set_cc(*T(0), *T(1)); fptop = (fptop + 1) & 7; break;
    case 29: fpu_cw = *(const uint16_t *)(uintptr_t)a0; break;
    case 30: case 31: case 32: case 33: *(uint16_t *)(uintptr_t)a0 = (k == 30 || k == 31) ? fpu_cw : fpu_sw; break;
    case 35: *T(0) = -*T(0); break;
    case 36: *T(0) = fabsl(*T(0)); break;
    case 37: *T(0) = sqrtl(*T(0)); break;
    case 38: *T(0) = sinl(*T(0)); break;
    case 39: *T(0) = cosl(*T(0)); break;
    case 40: { long double x = *T(0); *T(0) = tanl(x); fptop = (fptop - 1) & 7; *T(0) = 1.0L; break; }
    case 41: *T(1) = atan2l(*T(1), *T(0)); fptop = (fptop + 1) & 7; break;
    case 42: { uint32_t i = a0 & 7; long double t = *T(0); *T(0) = *T(i); *T(i) = t; break; }
    case 43: fptop = (fptop - 1) & 7; *T(0) = 1.0L; break;
    case 44: fptop = (fptop - 1) & 7; *T(0) = 0.0L; break;
    case 45: fptop = (fptop - 1) & 7; *T(0) = 3.14159265358979323846L; break;
    case 46: fptop = (fptop - 1) & 7; *T(0) = 1.4426950408889634L; break;
    case 47: fptop = (fptop - 1) & 7; *T(0) = 3.321928094887362L; break;
    case 48: fptop = (fptop - 1) & 7; *T(0) = 0.3010299956639812L; break;
    case 49: fptop = (fptop - 1) & 7; *T(0) = 0.6931471805599453L; break;
    case 50: *T(0) = roundl(*T(0)); break;
    case 51: *T(0) = ldexpl(*T(0), (int)*T(1)); break;
    case 52: { long double x = *T(0); int e = 0; frexpl(x, &e);
               *T(0) = (long double)e; fptop = (fptop - 1) & 7; *T(0) = x; break; }
    case 53: case 54: *T(0) = fmodl(*T(0), *T(1)); break;
    case 55: *T(0) = exp2l(*T(0)) - 1.0L; break;
    case 56: *T(1) = *T(1) * log2l(*T(0)); fptop = (fptop + 1) & 7; break;
    case 57: *T(1) = *T(1) * log2l(*T(0) + 1.0L); fptop = (fptop + 1) & 7; break;
    case 58: case 59: fptop = 0; fpu_cw = 0x37F & 0xFF; fpu_sw = 0; break;
    case 60: case 61: fpu_sw = 0; break;
    case 67: case 68: case 69: case 70: case 71: case 72: case 73: case 74: {
        int cond[8] = {cf, zf, (cf && zf), pf, !cf, !zf, !(cf && zf), !pf};
        if (cond[k - 67]) *T(0) = *T(1);
        break; }
    case 75: fptop = (fptop + 1) & 7; break;
    case 76: fptop = (fptop - 1) & 7; break;
    case 65: break;
    default: if (undef_count++ < 32) w32_log("fpu kind %u unhandled", k); break;
    }
}

/* stack-to-stack x87 forms: st(i) operands (kinds match the lifter's table) */
void w32_fpu_reg(uint32_t k, uint32_t i) {
    i &= 7;
    switch (k) {
    case 1: fptop = (fptop - 1) & 7; *T(0) = *T(i + 1); break;            /* fld st(i) */
    case 3: case 4: *T(i) = *T(0); if (k == 4) fptop = (fptop + 1) & 7; break;
    case 7: *T(0) += *T(i); break;                                        /* fadd st0, sti */
    case 8: *T(i) += *T(0); fptop = (fptop + 1) & 7; break;               /* faddp sti, st0 */
    case 9: *T(0) -= *T(i); break;
    case 10: *T(i) = *T(0) - *T(i); fptop = (fptop + 1) & 7; break;
    case 11: *T(0) = *T(i) - *T(0); break;
    case 12: { long double t = *T(0); *T(i) = t - *T(i); fptop = (fptop + 1) & 7; break; }
    case 13: *T(0) *= *T(i); break;
    case 14: *T(i) *= *T(0); fptop = (fptop + 1) & 7; break;
    case 15: *T(0) /= *T(i); break;
    case 16: *T(i) *= *T(0); fptop = (fptop + 1) & 7; break;
    case 17: *T(0) = *T(i) / *T(0); break;
    case 18: { long double t = *T(0); *T(i) = *T(i) / t; fptop = (fptop + 1) & 7; break; }
    case 19: case 22: set_cc(*T(0), *T(i)); break;
    case 20: case 23: set_cc(*T(0), *T(i)); fptop = (fptop + 1) & 7; break;
    case 25: case 27: set_cc(*T(0), *T(i)); break;
    case 26: case 28: set_cc(*T(0), *T(i)); fptop = (fptop + 1) & 7; break;
    case 42: { long double t = *T(0); *T(0) = *T(i); *T(i) = t; break; }  /* fxch st(i) */
    case 64: fptop = (fptop + 1) & 7; break;                              /* ffree */
    default: if (undef_count++ < 32) w32_log("fpu_reg kind %u st(%u) unhandled", k, i); break;
    }
}

/* ------------------------------------------------------------------ SIMD (values travel as i128) */
static inline f4 asf4(i128 v) { f4 r; memcpy(&r, &v, 16); return r; }
static inline d2 asd2(i128 v) { d2 r; memcpy(&r, &v, 16); return r; }
static inline i4 asi4(i128 v) { i4 r; memcpy(&r, &v, 16); return r; }
static inline i128 fromf4(f4 v) { i128 r; memcpy(&r, &v, 16); return r; }
static inline i128 fromd2(d2 v) { i128 r; memcpy(&r, &v, 16); return r; }
static inline i128 fromi4(i4 v) { i128 r; memcpy(&r, &v, 16); return r; }

i128 cdi_addps(i128 a, i128 b) { return fromf4(asf4(a) + asf4(b)); }
i128 cdi_subps(i128 a, i128 b) { return fromf4(asf4(a) - asf4(b)); }
i128 cdi_mulps(i128 a, i128 b) { return fromf4(asf4(a) * asf4(b)); }
i128 cdi_divps(i128 a, i128 b) { return fromf4(asf4(a) / asf4(b)); }
i128 cdi_minps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r; for (int i = 0; i < 4; i++) r[i] = x[i] < y[i] ? x[i] : y[i]; return fromf4(r); }
i128 cdi_maxps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r; for (int i = 0; i < 4; i++) r[i] = x[i] > y[i] ? x[i] : y[i]; return fromf4(r); }
i128 cdi_sqrtps(i128 a) { f4 x = asf4(a), r; for (int i = 0; i < 4; i++) r[i] = sqrtf(x[i]); return fromf4(r); }
i128 cdi_rcpps(i128 a) { f4 x = asf4(a), r; for (int i = 0; i < 4; i++) r[i] = 1.0f / x[i]; return fromf4(r); }
i128 cdi_rsqrtps(i128 a) { f4 x = asf4(a), r; for (int i = 0; i < 4; i++) r[i] = 1.0f / sqrtf(x[i]); return fromf4(r); }
i128 cdi_andps(i128 a, i128 b) { return fromi4(asi4(a) & asi4(b)); }
i128 cdi_andnps(i128 a, i128 b) { return fromi4((~asi4(a)) & asi4(b)); }
i128 cdi_orps(i128 a, i128 b) { return fromi4(asi4(a) | asi4(b)); }
i128 cdi_xorps(i128 a, i128 b) { return fromi4(asi4(a) ^ asi4(b)); }

i128 cdi_addss(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b); x[0] += y[0]; return fromf4(x); }
i128 cdi_subss(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b); x[0] -= y[0]; return fromf4(x); }
i128 cdi_mulss(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b); x[0] *= y[0]; return fromf4(x); }
i128 cdi_divss(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b); x[0] /= y[0]; return fromf4(x); }
i128 cdi_minss(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b); x[0] = x[0] < y[0] ? x[0] : y[0]; return fromf4(x); }
i128 cdi_maxss(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b); x[0] = x[0] > y[0] ? x[0] : y[0]; return fromf4(x); }
i128 cdi_sqrtss(i128 a) { f4 x = asf4(a); x[0] = sqrtf(x[0]); return fromf4(x); }

i128 cdi_addsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] += y[0]; return fromd2(x); }
i128 cdi_subsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] -= y[0]; return fromd2(x); }
i128 cdi_mulsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] *= y[0]; return fromd2(x); }
i128 cdi_divsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] /= y[0]; return fromd2(x); }
i128 cdi_minsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] = x[0] < y[0] ? x[0] : y[0]; return fromd2(x); }
i128 cdi_maxsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] = x[0] > y[0] ? x[0] : y[0]; return fromd2(x); }
i128 cdi_sqrtsd(i128 a) { d2 x = asd2(a); x[0] = sqrt(x[0]); return fromd2(x); }

static i128 cmpps(i128 a, i128 b, int pred) {
    f4 x = asf4(a), y = asf4(b), r;
    for (int i = 0; i < 4; i++) {
        int t = pred == 0 ? (x[i] == y[i]) : pred == 1 ? (x[i] < y[i]) : pred == 2 ? (x[i] <= y[i]) :
                pred == 4 ? (x[i] != y[i]) : 0;
        r[i] = t ? __builtin_nanf("") : 0.0f;
        r[i] = t ? -1.0f : 0.0f;
    }
    return fromf4(r);
}
i128 cdi_cmpltps(i128 a, i128 b) { return cmpps(a, b, 1); }
i128 cdi_cmpleps(i128 a, i128 b) { return cmpps(a, b, 2); }
i128 cdi_cmpneps(i128 a, i128 b) { return cmpps(a, b, 4); }
i128 cdi_cmpltss(i128 a, i128 b) { return cmpps(a, b, 1); }
i128 cdi_cmpless(i128 a, i128 b) { return cmpps(a, b, 2); }
i128 cdi_cmpneqss(i128 a, i128 b) { return cmpps(a, b, 4); }

i128 cdi_cvtsi2ss_32(i128 dst, i128 s) { f4 d = asf4(dst); d[0] = (float)(int32_t)s; return fromf4(d); }
i128 cdi_cvtsi2sd_32(i128 dst, i128 s) { d2 d = asd2(dst); d[0] = (double)(int32_t)s; return fromd2(d); }
i128 cdi_cvttss2si(i128 a) { i128 r = (int32_t)asf4(a)[0]; return r; }
i128 cdi_cvtss2si(i128 a) { i128 r = (int32_t)lrintf(asf4(a)[0]); return r; }
i128 cdi_cvttsd2si(i128 a) { i128 r = (int32_t)asd2(a)[0]; return r; }
i128 cdi_cvtsd2si(i128 a) { i128 r = (int32_t)lrint(asd2(a)[0]); return r; }
i128 cdi_cvtps2dq(i128 a) { f4 x = asf4(a); i4 r; for (int i = 0; i < 4; i++) r[i] = (int32_t)lrintf(x[i]); return fromi4(r); }
i128 cdi_cvttps2dq(i128 a) { f4 x = asf4(a); i4 r; for (int i = 0; i < 4; i++) r[i] = (int32_t)x[i]; return fromi4(r); }
i128 cdi_cvtdq2ps(i128 a) { i4 x = asi4(a); f4 r; for (int i = 0; i < 4; i++) r[i] = (float)x[i]; return fromf4(r); }
i128 cdi_cvtps2pd(i128 a) { f4 x = asf4(a); d2 r = {x[0], x[1]}; return fromd2(r); }
i128 cdi_cvtpd2ps(i128 a) { d2 x = asd2(a); f4 r = {(float)x[0], (float)x[1], 0, 0}; return fromf4(r); }
i128 cdi_cvtdq2pd(i128 a) { i4 x = asi4(a); d2 r = {(double)x[0], (double)x[1]}; return fromd2(r); }
i128 cdi_cvtss2sd(i128 a) { f4 x = asf4(a); d2 r = {x[0], 0}; return fromd2(r); }
i128 cdi_cvtsd2ss(i128 a) { d2 x = asd2(a); f4 r = {(float)x[0], 0, 0, 0}; return fromf4(r); }
i128 cdi_unpcklps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r = {x[0], y[0], x[1], y[1]}; return fromf4(r); }
i128 cdi_unpckhps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r = {x[2], y[2], x[3], y[3]}; return fromf4(r); }
i128 cdi_unpcklpd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b), r = {x[0], y[0]}; return fromd2(r); }
i128 cdi_unpckhpd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b), r = {x[1], y[1]}; return fromd2(r); }
i128 cdi_shufps(i128 a, i128 b) { (void)b; return a; }          /* immediate operand handled by the caller */
i128 cdi_paddd(i128 a, i128 b) { return fromi4(asi4(a) + asi4(b)); }
i128 cdi_psubd(i128 a, i128 b) { return fromi4(asi4(a) - asi4(b)); }
i128 cdi_pmuludq(i128 a, i128 b) { return fromi4(asi4(a) * asi4(b)); }
i128 cdi_pcmpeqd(i128 a, i128 b) { return fromi4(asi4(a) == asi4(b)); }
i128 cdi_pcmpgtd(i128 a, i128 b) { return fromi4(asi4(a) > asi4(b)); }
i128 cdi_pand(i128 a, i128 b) { return fromi4(asi4(a) & asi4(b)); }
i128 cdi_pandn(i128 a, i128 b) { return fromi4((~asi4(a)) & asi4(b)); }
i128 cdi_por(i128 a, i128 b) { return fromi4(asi4(a) | asi4(b)); }
i128 cdi_pxor(i128 a, i128 b) { return fromi4(asi4(a) ^ asi4(b)); }


/* ---- float compares, MMX/SSE misc, port IO, cmpxchg8b ---- */
i128 cdi_comis(i128 a, i128 b, int32_t is_d) {
    int r = 0;
    if (is_d) { double x = asd2(a)[0], y = asd2(b)[0];
        if (x != x || y != y) r = 2; else if (x < y) r = 4; else if (x == y) r = 1; }
    else { float x = asf4(a)[0], y = asf4(b)[0];
        if (x != x || y != y) r = 2; else if (x < y) r = 4; else if (x == y) r = 1; }
    return r;
}
i128 cdi_movmskps(i128 a) { f4 x = asf4(a); return ((x[0] < 0) | ((x[1] < 0) << 1) | ((x[2] < 0) << 2) | ((x[3] < 0) << 3)); }
i128 cdi_movhlps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r = {x[2], x[3], y[0], y[1]}; return fromf4(r); }
i128 cdi_movlhps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r = {x[0], x[1], y[2], y[3]}; return fromf4(r); }
i128 cdi_cmpeqps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r; for (int i = 0; i < 4; i++) r[i] = x[i] == y[i] ? -1.0f : 0.0f; return fromf4(r); }
i128 cdi_cmpltsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b), r; for (int i = 0; i < 2; i++) r[i] = x[i] < y[i] ? -1.0 : 0.0; return fromd2(r); }
i128 cdi_cmpneqsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b), r; for (int i = 0; i < 2; i++) r[i] = (x[i] != y[i]) ? -1.0 : 0.0; return fromd2(r); }


uint32_t w32_in(uint32_t port) { (void)port; return 0xFFFFFFFFu; }
void w32_out(uint32_t port, uint32_t v) { (void)port; (void)v; }
void w32_cmpxchg8b(uint32_t addr) {
    uint64_t *p = (uint64_t *)(uintptr_t)addr;
    uint64_t expect = ((uint64_t)edx << 32) | eax;
    if (*p == expect) { *p = ((uint64_t)ecx << 32) | ebx; cf = 1; }
    else { eax = (uint32_t)*p; edx = (uint32_t)(*p >> 32); cf = 0; }
}

i128 cdi_cmpeqss(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b); x[0] = (x[0] == y[0]) ? -1.0f : 0.0f; return fromf4(x); }
i128 cdi_rsqrtss(i128 a, i128 b) { f4 x = asf4(a); (void)b; x[0] = 1.0f / sqrtf(x[0]); return fromf4(x); }
i128 cdi_psrlw(i128 a, i128 b) { i4 x = asi4(a), n = asi4(b); for (int i = 0; i < 4; i++) { x[i] = (uint32_t)x[i] >> (n[i] & 15); x[i] &= 0xFFFF | (x[i] & 0xFFFF0000); } return fromi4(x); }
i128 cdi_psrld(i128 a, i128 b) { i4 x = asi4(a), n = asi4(b); for (int i = 0; i < 4; i++) x[i] = (uint32_t)x[i] >> (n[i] & 31); return fromi4(x); }
i128 cdi_psrlq(i128 a, i128 b) { i4 x = asi4(a); int n = asi4(b)[0] & 63; for (int i = 0; i < 2; i++) x[i] = (int32_t)(((uint64_t)(uint32_t)x[i * 2 + 1] << 32 | (uint32_t)x[i * 2]) >> n); return fromi4(x); }
i128 cdi_psllw(i128 a, i128 b) { i4 x = asi4(a), n = asi4(b); for (int i = 0; i < 4; i++) x[i] = (int16_t)((uint16_t)x[i] << (n[i] & 15)); return fromi4(x); }
i128 cdi_pslld(i128 a, i128 b) { i4 x = asi4(a), n = asi4(b); for (int i = 0; i < 4; i++) x[i] = (int32_t)((uint32_t)x[i] << (n[i] & 31)); return fromi4(x); }
i128 cdi_psllq(i128 a, i128 b) { i4 x = asi4(a); int n = asi4(b)[0] & 63; for (int i = 0; i < 2; i++) { uint64_t v = ((uint64_t)(uint32_t)x[i * 2 + 1] << 32 | (uint32_t)x[i * 2]) << n; x[i * 2] = (int32_t)v; x[i * 2 + 1] = (int32_t)(v >> 32); } return fromi4(x); }
i128 cdi_pslldq(i128 a, i128 b) { int n = asi4(b)[0] & 15; uint64_t lo = (uint64_t)(uint32_t)asi4(a)[0] | ((uint64_t)(uint32_t)asi4(a)[1] << 32);
    uint64_t hi = (uint64_t)(uint32_t)asi4(a)[2] | ((uint64_t)(uint32_t)asi4(a)[3] << 32);
    lo <<= n * 8; if (n > 8) { lo = 0; hi <<= (n - 8) * 8; } else if (n) hi = (hi << (n * 8)) | (lo >> 0);
    i4 r = {(int32_t)lo, (int32_t)(lo >> 32), (int32_t)hi, (int32_t)(hi >> 32)}; return fromi4(r); }
i128 cdi_psrldq(i128 a, i128 b) { int n = asi4(b)[0] & 15; uint64_t lo = (uint64_t)(uint32_t)asi4(a)[0] | ((uint64_t)(uint32_t)asi4(a)[1] << 32);
    uint64_t hi = (uint64_t)(uint32_t)asi4(a)[2] | ((uint64_t)(uint32_t)asi4(a)[3] << 32);
    hi >>= n * 8; if (n > 8) { hi = 0; lo >>= (n - 8) * 8; } else if (n) lo = (lo >> (n * 8)) | (hi << (64 - n * 8));
    i4 r = {(int32_t)lo, (int32_t)(lo >> 32), (int32_t)hi, (int32_t)(hi >> 32)}; return fromi4(r); }
i128 cdi_pmulhw(i128 a, i128 b) { i4 x = asi4(a), y = asi4(b), r; for (int i = 0; i < 4; i++) r[i] = (int32_t)(((int32_t)(int16_t)x[i] * (int32_t)(int16_t)y[i]) >> 16); return fromi4(r); }
i128 cdi_punpcklwd(i128 a, i128 b) { i4 x = asi4(a), y = asi4(b), r; for (int i = 0; i < 2; i++) { r[i * 2] = x[i]; r[i * 2 + 1] = y[i]; } return fromi4(r); }
i128 cdi_punpckhwd(i128 a, i128 b) { i4 x = asi4(a), y = asi4(b), r; for (int i = 0; i < 2; i++) { r[i * 2] = x[i + 2]; r[i * 2 + 1] = y[i + 2]; } return fromi4(r); }
i128 cdi_packssdw(i128 a, i128 b) { i4 x = asi4(a), y = asi4(b), r; for (int i = 0; i < 2; i++) { r[i] = x[i] > 32767 ? 32767 : (x[i] < -32768 ? -32768 : x[i]); r[i + 2] = y[i] > 32767 ? 32767 : (y[i] < -32768 ? -32768 : y[i]); } return fromi4(r); }
i128 cdi_pshufb(i128 a, i128 b) { i4 x = asi4(a); unsigned char m[16]; memcpy(m, &b, 16); unsigned char s[16], o[16];
    memcpy(s, &x, 16); for (int i = 0; i < 16; i++) o[i] = (m[i] & 0x80) ? 0 : s[m[i] & 15]; memcpy(&x, o, 16); return fromi4(x); }
i128 cdi_pshuflw(i128 a, i128 b) { (void)b; return a; }
i128 cdi_pshufhw(i128 a, i128 b) { (void)b; return a; }
i128 cdi_pshufd(i128 a, i128 b) { (void)b; return a; }
uint32_t w32_daa(uint32_t v) { (void)v; return 0; }
uint32_t w32_das(uint32_t v) { (void)v; return 0; }
