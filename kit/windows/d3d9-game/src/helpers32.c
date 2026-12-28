/* helpers32.c - intrinsics called by the lifted IR: flags, division, strings, x87, SIMD, resolver, IAT.
 *
 * Calling convention note: the lifted code calls these as ordinary C functions (i32/i128 args); they are also
 * the functions the import trampolines use, so everything here must be reentrant and lock-free.
 */
#ifdef __ANDROID__
#include <sys/system_properties.h>
#include <time.h>
#endif
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "w32.h"

typedef float   f4 __attribute__((vector_size(16)));
typedef double  d2 __attribute__((vector_size(16)));
typedef int32_t i4 __attribute__((vector_size(16)));
typedef int64_t i64;
typedef __int128 i128;

extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern __thread volatile uint8_t cf, af, pf, zf, sf, of, df;
typedef int32_t i32;
extern __thread volatile uint64_t _asm_program_counter;

/* ------------------------------------------------------------------ flags */
uint32_t w32_parity(uint32_t b) { b ^= b >> 4; return 0x9669u >> (b & 15) & 1; }

uint32_t w32_shift(uint32_t a, uint32_t c, uint32_t kind, uint32_t bits) {
    if (!bits || bits > 32) bits = 32;
    uint32_t mask = bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u);
    a &= mask;
    c &= 31;
    if (!c) return a;
    uint32_t r;
    if (kind == 0) {                      /* shl/sal */
        cf = (c <= bits) ? ((a >> (bits - c)) & 1u) : 0;
        r = (c >= bits) ? 0 : ((a << c) & mask);
        if (c == 1) of = ((r >> (bits - 1)) & 1u) ^ cf;
    } else if (kind == 1) {               /* shr */
        cf = (c <= bits) ? ((a >> (c - 1)) & 1u) : 0;
        r = (c >= bits) ? 0 : (a >> c);
        if (c == 1) of = (a >> (bits - 1)) & 1u;
    } else {                              /* sar */
        int32_t sa = (int32_t)a;
        if (bits < 32) sa = (int32_t)(a << (32 - bits)) >> (32 - bits);
        cf = (c <= bits) ? (((uint32_t)sa >> (c - 1)) & 1u) : ((uint32_t)sa >> 31);
        r = (c >= bits) ? ((sa < 0) ? mask : 0) : (uint32_t)(sa >> c);
        if (c == 1) of = 0;
    }
    r &= mask;
    zf = (r == 0);
    sf = (r >> (bits - 1)) & 1u;
    pf = (uint8_t)w32_parity(r);
    return r;
}

uint32_t w32_rotate(uint32_t a, uint32_t c, uint32_t kind, uint32_t bits) {
    if (!bits || bits > 32) bits = 32;
    uint32_t mask = bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u);
    a &= mask;
    c &= 31;
    if (!c) return a;
    if (kind == 1) {                      /* rol */
        uint32_t n = c % bits;
        uint32_t r = n ? (((a << n) | (a >> (bits - n))) & mask) : a;
        cf = r & 1u;
        if (c == 1) of = ((r >> (bits - 1)) & 1u) ^ (cf & 1u);
        return r;
    } else if (kind == 2) {               /* ror */
        uint32_t n = c % bits;
        uint32_t r = n ? (((a >> n) | (a << (bits - n))) & mask) : a;
        cf = (r >> (bits - 1)) & 1u;
        if (c == 1) of = ((r >> (bits - 1)) & 1u) ^ ((r >> (bits - 2)) & 1u);
        return r;
    } else if (kind == 3) {               /* rcl */
        uint32_t cnt = c % (bits + 1);
        uint64_t w = ((uint64_t)(cf & 1) << bits) | a;
        uint64_t wm = (bits == 32) ? 0x1FFFFFFFFull : ((1ull << (bits + 1)) - 1ull);
        for (uint32_t i = 0; i < cnt; i++) w = ((w << 1) | (w >> bits)) & wm;
        cf = (w >> bits) & 1u;
        uint32_t r = (uint32_t)w & mask;
        if (c == 1) of = ((r >> (bits - 1)) & 1u) ^ (cf & 1u);
        return r;
    } else {                              /* rcr */
        uint32_t cnt = c % (bits + 1);
        uint64_t w = ((uint64_t)(cf & 1) << bits) | a;
        for (uint32_t i = 0; i < cnt; i++) w = (w >> 1) | ((w & 1) << bits);
        cf = (w >> bits) & 1u;
        uint32_t r = (uint32_t)w & mask;
        if (c == 1) of = ((r >> (bits - 1)) & 1u) ^ ((r >> (bits - 2)) & 1u);
        return r;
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
uint32_t w32_idiv8_quot(int32_t ax, int32_t d) {
    int16_t n = (int16_t)ax; int8_t dd = (int8_t)d;
    if (!dd) w32_fatal("idiv8 by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint8_t)(n / dd);
}
uint32_t w32_idiv8_rem(int32_t ax, int32_t d) {
    int16_t n = (int16_t)ax; int8_t dd = (int8_t)d;
    if (!dd) w32_fatal("idiv8 by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint8_t)(n % dd);
}
uint32_t w32_div8_quot(int32_t ax, int32_t d) {
    uint16_t n = (uint16_t)ax; uint8_t dd = (uint8_t)d;
    if (!dd) w32_fatal("div8 by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint8_t)(n / dd);
}
uint32_t w32_div8_rem(int32_t ax, int32_t d) {
    uint16_t n = (uint16_t)ax; uint8_t dd = (uint8_t)d;
    if (!dd) w32_fatal("div8 by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint8_t)(n % dd);
}
uint32_t w32_idiv16_quot(int32_t dx, int32_t ax, int32_t d) {
    int32_t n = (int32_t)(((uint32_t)(uint16_t)dx << 16) | (uint16_t)ax);
    int16_t dd = (int16_t)d;
    if (!dd) w32_fatal("idiv16 by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint16_t)(n / dd);
}
uint32_t w32_idiv16_rem(int32_t dx, int32_t ax, int32_t d) {
    int32_t n = (int32_t)(((uint32_t)(uint16_t)dx << 16) | (uint16_t)ax);
    int16_t dd = (int16_t)d;
    if (!dd) w32_fatal("idiv16 by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint16_t)(n % dd);
}
uint32_t w32_div16_quot(int32_t dx, int32_t ax, int32_t d) {
    uint32_t n = ((uint32_t)(uint16_t)dx << 16) | (uint16_t)ax;
    uint16_t dd = (uint16_t)d;
    if (!dd) w32_fatal("div16 by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint16_t)(n / dd);
}
uint32_t w32_div16_rem(int32_t dx, int32_t ax, int32_t d) {
    uint32_t n = ((uint32_t)(uint16_t)dx << 16) | (uint16_t)ax;
    uint16_t dd = (uint16_t)d;
    if (!dd) w32_fatal("div16 by zero at pc %#llx", (unsigned long long)_asm_program_counter);
    return (uint16_t)(n % dd);
}

uint32_t w32_shld(uint32_t a, uint32_t b, uint32_t c) {
    c &= 31;
    if (!c) return a;
    uint32_t r = (a << c) | (b >> (32 - c));
    cf = (a >> (32 - c)) & 1u;
    zf = (r == 0); sf = (r >> 31) & 1u; pf = (uint8_t)w32_parity(r);
    if (c == 1) of = ((r >> 31) ^ (a >> 31)) & 1u;
    return r;
}
uint32_t w32_shrd(uint32_t a, uint32_t b, uint32_t c) {
    c &= 31;
    if (!c) return a;
    uint32_t r = (a >> c) | (b << (32 - c));
    cf = (a >> (c - 1)) & 1u;
    zf = (r == 0); sf = (r >> 31) & 1u; pf = (uint8_t)w32_parity(r);
    if (c == 1) of = ((r >> 31) ^ (a >> 31)) & 1u;
    return r;
}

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
static uint32_t id_flag;
uint32_t w32_pack_flags(void) {
    return ((cf & 1) << 0) | 2u | ((pf & 1) << 2) | ((af & 1) << 4) | ((zf & 1) << 6) |
           ((sf & 1) << 7) | (1u << 9) | ((df & 1) << 10) | ((of & 1) << 11) |
           (id_flag & 0x247000u);
}
void w32_unpack_flags(uint32_t v) {
    cf = v & 1; pf = (v >> 2) & 1; af = (v >> 4) & 1; zf = (v >> 6) & 1;
    sf = (v >> 7) & 1; df = (v >> 10) & 1; of = (v >> 11) & 1;
    id_flag = v & 0x247000u;
}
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
/* a 2.4 GHz time stamp counter: the ARM counter runs at 19-25 MHz and games time and rate the CPU with rdtsc */
static uint64_t rdtsc_now(void) {
#ifdef __x86_64__   /* host debugging build */
    return __builtin_ia32_rdtsc();
#else
    static uint64_t mul; uint64_t t;
#ifdef __ANDROID__
    /* an Android emulator on a PC translates ARM64 code but not the timer registers (SIGILL) */
    static int pc = -1;
    if (pc < 0) { char abi[PROP_VALUE_MAX] = ""; __system_property_get("ro.product.cpu.abi", abi); pc = !strncmp(abi, "x86", 3); }
    if (pc) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 2400000000ull + (uint64_t)ts.tv_nsec * 12 / 5; }
#endif
    if (!mul) { uint64_t f; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); mul = 2400000000ull / (f ? f : 25000000); if (!mul) mul = 1; }
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(t)); return t * mul;
#endif
}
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
static void str_cmp_flags(uint32_t a, uint32_t b, uint32_t size) {
    unsigned sh = 32 - 8 * size;
    uint32_t x = a << sh, y = b << sh, r = x - y;      /* compare in the top bits so CF/SF/OF are width-correct */
    zf = r == 0; cf = x < y; sf = r >> 31; of = ((x ^ y) & (x ^ r)) >> 31;
    pf = (uint8_t)w32_parity((a - b) & 0xFF);
}
#define STR_G(a) ((void *)(uintptr_t)(a))
/* rep: 0 none, 1 rep/repe, 2 repne. ECX counts down per element and keeps its value on early exit. */
void w32_string(uint32_t kind, uint32_t size, uint32_t rep) {
    uint32_t n = rep ? ecx : 1, s = esi, d = edi;
    int32_t st = (df & 1) ? -(int32_t)size : (int32_t)size;
    if (!n) return;
    uint64_t bytes = (uint64_t)size * n;
    switch (kind) {
    case 1:                                             /* movs */
        if (st > 0 && (d <= s || (uint64_t)d >= (uint64_t)s + bytes)) memmove(STR_G(d), STR_G(s), bytes);
        else if (st < 0 && (d >= s || (uint64_t)d + bytes <= s))
            memmove(STR_G(d - (uint32_t)(bytes - size)), STR_G(s - (uint32_t)(bytes - size)), bytes);
        else for (uint32_t i = 0, a = s, b = d; i < n; i++, a += st, b += st) {
            uint32_t v = 0; memcpy(&v, STR_G(a), size); memcpy(STR_G(b), &v, size);   /* overlap propagates */
        }
        esi = s + (uint32_t)st * n; edi = d + (uint32_t)st * n; if (rep) ecx = 0;
        break;
    case 2: {                                           /* stos */
        uint32_t v = eax, lo = st > 0 ? d : d - (uint32_t)(bytes - size);
        if (size == 1 || !v) memset(STR_G(lo), (int)(v & 0xFF), bytes);
        else for (uint32_t i = 0; i < n; i++) memcpy(STR_G(lo + i * size), &v, size);
        edi = d + (uint32_t)st * n; if (rep) ecx = 0;
        break; }
    case 3: {                                           /* lods */
        uint32_t v = eax;
        memcpy(&v, STR_G(s + (uint32_t)st * (n - 1)), size);
        eax = v; esi = s + (uint32_t)st * n; if (rep) ecx = 0;
        break; }
    case 4: case 5: {                                   /* scas / cmps */
        uint32_t a = eax, b = 0, left = n;
        while (left) {
            if (kind == 5) { a = 0; memcpy(&a, STR_G(s), size); s += (uint32_t)st; }
            b = 0; memcpy(&b, STR_G(d), size); d += (uint32_t)st;
            left--;
            int eq = size == 1 ? (uint8_t)a == (uint8_t)b : size == 2 ? (uint16_t)a == (uint16_t)b : a == b;
            if ((rep == 1 && !eq) || (rep == 2 && eq)) break;
        }
        str_cmp_flags(a, b, size);
        if (kind == 5) esi = s;
        edi = d; if (rep) ecx = left;
        break; }
    }
}

/* ------------------------------------------------------------------ x87 */
extern __thread volatile double w32_st[8];       /* the common operations are inlined, see src/inline/cpu_inline.c */
extern __thread volatile uint8_t fptop;
extern __thread volatile uint16_t fpu_cw, fpu_sw;
#define st_ptr(i) (&w32_st[(i) & 7])
#define T(i) (st_ptr((fptop + (i)) & 7))
/* x87 status word: condition bits C0-C3 tracked in fpu_sw, TOP always reflects fptop */
static uint16_t fpu_status(void) {
    return (uint16_t)((fpu_sw & ~0x3800u) | ((uint16_t)(fptop & 7) << 11));
}

/* 80-bit x87 memory format <-> the host's binary128 long double */
static long double ld_from80(const void *p) {
    uint64_t m; uint16_t e; memcpy(&m, p, 8); memcpy(&e, (const char *)p + 8, 2);
    int x = e & 0x7FFF; long double v;
    if (x == 0x7FFF) v = (m << 1) ? __builtin_nanl("") : __builtin_infl();
    else v = m ? ldexpl((long double)m, (x ? x : 1) - 16383 - 63) : 0.0L;
    return (e & 0x8000) ? -v : v;
}
static void ld_to80(void *p, long double v) {
    uint16_t e = signbit(v) ? 0x8000 : 0; uint64_t m = 0;
    if (v != v) { e |= 0x7FFF; m = 0xC000000000000000ull; }
    else if (__builtin_isinf(v)) { e |= 0x7FFF; m = 0x8000000000000000ull; }
    else if (v != 0) {
        int x; long double f = frexpl(fabsl(v), &x);
        long double r = rintl(ldexpl(f, 64));
        if (r >= 18446744073709551616.0L) { r = 9223372036854775808.0L; x++; }
        if (x + 16382 > 0) { m = (uint64_t)r; e |= (uint16_t)(x + 16382); }
    }
    memcpy(p, &m, 8); memcpy((char *)p + 8, &e, 2);
}
/* round to integer as the control word's RC field says */
static long double x87_round(long double v) {
    switch (fpu_cw >> 10 & 3) {
    case 0: return rintl(v);  case 1: return floorl(v);  case 2: return ceill(v);  default: return truncl(v);
    }
}
static long double src_flt(uint32_t size, uint32_t a) {
    const void *p = (const void *)(uintptr_t)a;
    switch (size) {
    case 4: return *(const float *)p;
    case 8: return *(const double *)p;
    case 10: return ld_from80(p);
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
    else if (size == 10) ld_to80((void *)(uintptr_t)a, v);
    else *(double *)(uintptr_t)a = (double)v;
}
static void st_int(uint32_t size, uint32_t a, long double v, int trunc_) {
    v = trunc_ ? truncl(v) : x87_round(v);              /* out of range or NaN stores the integer indefinite value */
    if (size == 2) *(int16_t *)(uintptr_t)a = v >= -32768.0L && v <= 32767.0L ? (int16_t)v : INT16_MIN;
    else if (size == 8) *(int64_t *)(uintptr_t)a = v >= -9223372036854775808.0L && v < 9223372036854775808.0L ? (int64_t)v : INT64_MIN;
    else *(int32_t *)(uintptr_t)a = v >= -2147483648.0L && v <= 2147483647.0L ? (int32_t)v : INT32_MIN;
}
/* FCOM family: condition codes only; EFLAGS are untouched (code tests them after fnstsw/sahf) */
static void set_cc(long double x, long double y) {
    uint16_t s = (uint16_t)(fpu_sw & ~0x4700);
    if (x != x || y != y) s |= 0x4500;
    else if (x < y) s |= 0x0100;
    else if (x == y) s |= 0x4000;
    fpu_sw = s;
}
/* FCOMI family: EFLAGS only */
static void set_fl(long double x, long double y) {
    int unord = x != x || y != y;
    cf = unord || x < y; zf = unord || x == y; pf = unord; of = sf = af = 0;
}
static void x87_prem(int nearest) {
    long double a = *T(0), b = *T(1); int q = 0;
    fpu_sw &= (uint16_t)~0x4700;
    if (nearest) *T(0) = remquol(a, b, &q);
    else { long double r = fmodl(a, b); long double k = truncl((a - r) / b); q = (int)fmodl(fabsl(rintl(k)), 8.0L); *T(0) = r; }
    if (q < 0) q = -q;
    fpu_sw |= (uint16_t)((q & 4 ? 0x100 : 0) | (q & 2 ? 0x4000 : 0) | (q & 1 ? 0x200 : 0));
}
static void x87_xam(void) {
    long double v = *T(0); uint16_t s = (uint16_t)(fpu_sw & ~0x4700);
    if (signbit(v)) s |= 0x200;
    s |= v != v ? 0x100 : __builtin_isinf(v) ? 0x500 : v == 0 ? 0x4000 : 0x400;
    fpu_sw = s;
}
static long double bcd_load(const uint8_t *p) {
    long double v = 0; for (int i = 8; i >= 0; i--) v = v * 100 + (p[i] >> 4) * 10 + (p[i] & 15);
    return p[9] & 0x80 ? -v : v;
}
static void bcd_store(uint8_t *p, long double v) {
    long double r = x87_round(v); uint64_t n = (uint64_t)fabsl(r);
    for (int i = 0; i < 9; i++, n /= 100) p[i] = (uint8_t)((n % 100 / 10) << 4 | n % 10);
    p[9] = signbit(v) ? 0x80 : 0;
}

/* kind table (mirrors the lifter's w32_fpu kinds); a0/a1 are memory operands or register numbers */
void w32_fpu_slow(uint32_t k, uint32_t a0, uint32_t sz) {
    switch (k) {
    case 1: fptop = (fptop - 1) & 7; *st_ptr(fptop) = src_flt(sz, a0); break;        /* fld */
    case 2: fptop = (fptop - 1) & 7; *st_ptr(fptop) = src_int(sz, a0); break;        /* fild */
    case 3: st_flt(sz ? sz : 4, a0, *T(0)); break;                                /* fst */
    case 4: st_flt(sz ? sz : 4, a0, *T(0)); fptop = (fptop + 1) & 7; break;       /* fstp */
    case 5: st_int(sz ? sz : 4, a0, *T(0), 0); break;                                /* fist */
    case 6: case 81: st_int(sz ? sz : 4, a0, *T(0), k == 81); fptop = (fptop + 1) & 7; break;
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
    case 21: case 24: set_cc(*T(0), *T(1)); fptop = (fptop + 2) & 7; break;
    case 25: case 27: set_fl(*T(0), *T(1)); break;
    case 26: case 28: set_fl(*T(0), *T(1)); fptop = (fptop + 1) & 7; break;
    case 29: fpu_cw = *(const uint16_t *)(uintptr_t)a0; break;
    case 30: case 31: *(uint16_t *)(uintptr_t)a0 = fpu_cw; break;
    /* fnstsw ax is encoded as the register form with no memory operand -> a0 == 0: write AX, preserve upper half */
    case 32: case 33:
        if (!a0) eax = (eax & 0xFFFF0000u) | (uint32_t)fpu_status();
        else *(uint16_t *)(uintptr_t)a0 = fpu_status();
        break;
    case 34: eax = (eax & 0xFFFF0000u) | (uint32_t)fpu_status(); break;
    case 35: *T(0) = -*T(0); break;
    case 36: *T(0) = fabsl(*T(0)); break;
    case 37: *T(0) = sqrtl(*T(0)); break;
    case 38: *T(0) = sin(*T(0)); break;
    case 39: *T(0) = cos(*T(0)); break;
    case 40: { long double x = *T(0); *T(0) = tan((double)x); fptop = (fptop - 1) & 7; *T(0) = 1.0L; break; }
    case 41: *T(1) = atan2(*T(1), *T(0)); fptop = (fptop + 1) & 7; break;
    case 42: { uint32_t i = a0 & 7; long double t = *T(0); *T(0) = *T(i); *T(i) = t; break; }
    case 43: fptop = (fptop - 1) & 7; *T(0) = 1.0L; break;
    case 44: fptop = (fptop - 1) & 7; *T(0) = 0.0L; break;
    case 45: fptop = (fptop - 1) & 7; *T(0) = 3.14159265358979323846L; break;
    case 46: fptop = (fptop - 1) & 7; *T(0) = 1.4426950408889634L; break;
    case 47: fptop = (fptop - 1) & 7; *T(0) = 3.321928094887362L; break;
    case 48: fptop = (fptop - 1) & 7; *T(0) = 0.3010299956639812L; break;
    case 49: fptop = (fptop - 1) & 7; *T(0) = 0.6931471805599453L; break;
    case 50: *T(0) = x87_round(*T(0)); break;
    case 51: *T(0) = ldexpl(*T(0), (int)*T(1)); break;
    case 52: { long double x = *T(0); int e = 0; frexpl(x, &e);
               *T(0) = (long double)e; fptop = (fptop - 1) & 7; *T(0) = x; break; }
    case 53: x87_prem(0); break;
    case 54: x87_prem(1); break;
    case 83: set_cc(*T(0), 0.0L); break;                                          /* ftst */
    case 84: x87_xam(); break;
    case 96: set_cc(*T(0), src_int(sz ? sz : 4, a0)); fptop = (fptop + 1) & 7; break;   /* ficomp */
    case 97: *T(0) = src_int(sz ? sz : 4, a0) - *T(0); break;                     /* fisubr */
    case 98: *T(0) = src_int(sz ? sz : 4, a0) / *T(0); break;                     /* fidivr */
    case 99: { long double v = bcd_load((const uint8_t *)(uintptr_t)a0); fptop = (fptop - 1) & 7; *T(0) = v; break; }
    case 100: bcd_store((uint8_t *)(uintptr_t)a0, *T(0)); fptop = (fptop + 1) & 7; break;
    case 55: *T(0) = exp2l(*T(0)) - 1.0L; break;
    case 56: *T(1) = *T(1) * log2l(*T(0)); fptop = (fptop + 1) & 7; break;
    case 57: *T(1) = *T(1) * log2l(*T(0) + 1.0L); fptop = (fptop + 1) & 7; break;
    case 58: case 59: fptop = 0; fpu_cw = 0x037F; fpu_sw = 0; break;
    case 60: case 61: fpu_sw = 0; break;
    case 86: { long double x = *T(0); double sv = sin((double)x), cv = cos((double)x); *T(0) = sv; fptop = (fptop - 1) & 7; *T(0) = cv; break; }
    case 67: case 68: case 69: case 70: case 71: case 72: case 73: case 74: {
        int cond[8] = {cf, zf, (cf || zf), pf, !cf, !zf, !(cf || zf), !pf};
        if (cond[k - 67]) *T(0) = *T(1);
        break; }
    case 75: fptop = (fptop + 1) & 7; break;
    case 76: fptop = (fptop - 1) & 7; break;
    case 77: { const uint8_t *p = (const uint8_t *)(uintptr_t)a0; /* fldenv (32-bit protected mode) */
               uint16_t cw, sw; memcpy(&cw, p + 0, 2); memcpy(&sw, p + 4, 2);
               fpu_cw = cw; fpu_sw = (uint16_t)(sw & 0x4500); fptop = (uint8_t)((sw >> 11) & 7); break; }
    case 78: { uint8_t *p = (uint8_t *)(uintptr_t)a0; memset(p, 0, 28); /* fnstenv */
               uint16_t cw = fpu_cw, sw = fpu_status(), tw = 0xFFFF;
               memcpy(p + 0, &cw, 2); memcpy(p + 4, &sw, 2); memcpy(p + 8, &tw, 2); break; }
    case 79: { uint8_t *p = (uint8_t *)(uintptr_t)a0; memset(p, 0, 108); /* fnsave */
               uint16_t cw = fpu_cw, sw = fpu_status(), tw = 0xFFFF;
               memcpy(p + 0, &cw, 2); memcpy(p + 4, &sw, 2); memcpy(p + 8, &tw, 2); break; }
    case 80: { const uint8_t *p = (const uint8_t *)(uintptr_t)a0; /* frstor */
               uint16_t cw, sw; memcpy(&cw, p + 0, 2); memcpy(&sw, p + 4, 2);
               fpu_cw = cw; fpu_sw = (uint16_t)(sw & 0x4500); fptop = (uint8_t)((sw >> 11) & 7); break; }
    case 65: break;
    default: if (undef_count++ < 32) w32_log("fpu kind %u unhandled", k); break;
    }
}

/* ------------------------------------------------------------------ MSVCR100 libm conventions
 * The CRT's internal helpers do not use ordinary cdecl: the __libm_sse2_* family takes/returns doubles or
 * floats in xmm0/xmm1 (SSE2 scalar), _CI* take operands on the x87 stack and leave the result on it, and
 * floor/ceil/modf/etc. are cdecl with the return value on the x87 stack. */
extern __thread i128 xmm0, xmm1;
static double xmm_getd(i128 v) { uint64_t u = (uint64_t)v; double d; memcpy(&d, &u, 8); return d; }
static void xmm_putd(double d) { uint64_t u; memcpy(&u, &d, 8); xmm0 = (i128)u; }
static float xmm_getf(i128 v) { uint32_t u = (uint32_t)v; float f; memcpy(&f, &u, 4); return f; }
static void xmm_putf(float f) { uint32_t u; memcpy(&u, &f, 4); xmm0 = (i128)u; }

int32_t w32_ldiv(int32_t n, int32_t d) {
    if (!d) { edx = 0; return 0; }
    edx = (uint32_t)(n % d);
    return n / d;
}

int32_t w32_libm_sse(uint32_t op) {
    double a = xmm_getd(xmm0), b = xmm_getd(xmm1);
    float fa = xmm_getf(xmm0), fb = xmm_getf(xmm1);
    switch (op) {
    case 0: xmm_putd(pow(a, b)); break;
    case 1: xmm_putd(sin(a)); break;
    case 2: xmm_putd(cos(a)); break;
    case 3: xmm_putd(tan(a)); break;
    case 4: xmm_putd(log(a)); break;
    case 5: xmm_putd(log10(a)); break;
    case 6: xmm_putd(atan(a)); break;
    case 7: xmm_putd(atan2(a, b)); break;
    case 8: xmm_putd(acos(a)); break;
    case 9: xmm_putd(asin(a)); break;
    case 10: xmm_putd(exp(a)); break;
    case 11: xmm_putf(sinf(fa)); break;
    case 12: xmm_putf(cosf(fa)); break;
    case 13: xmm_putf(tanf(fa)); break;
    case 14: xmm_putf((float)pow((double)fa, (double)fb)); break;
    case 15: xmm_putf(logf(fa)); break;
    case 16: xmm_putf(log10f(fa)); break;
    case 17: xmm_putf(atanf(fa)); break;
    case 18: xmm_putf(acosf(fa)); break;
    case 19: xmm_putf(asinf(fa)); break;
    case 20: xmm_putf(expf(fa)); break;
    default: w32_log("libm sse op %u unhandled", op); break;
    }
    return 0;
}

int32_t w32_libm_x87(uint32_t op) {
    long double x = *T(1), y = *T(0);
    switch (op) {
    case 0: *T(0) = asinl(y); break;
    case 1: *T(0) = acosl(y); break;
    case 2: *T(0) = atanl(y); break;
    case 6: *T(0) = sinl(y); break;
    case 7: *T(0) = cosl(y); break;
    case 8: *T(0) = tanl(y); break;
    case 9: *T(0) = logl(y); break;
    case 10: *T(0) = log10l(y); break;
    case 11: *T(0) = expl(y); break;
    case 12: *T(0) = sqrtl(y); break;
    case 13: *T(0) = coshl(y); break;
    case 14: *T(0) = sinhl(y); break;
    case 15: *T(0) = tanhl(y); break;
    case 3: fptop = (fptop + 1) & 7; *T(0) = atan2l(x, y); break;
    case 4: fptop = (fptop + 1) & 7; *T(0) = fmodl(x, y); break;
    case 5: fptop = (fptop + 1) & 7; *T(0) = powl(x, y); break;
    default: w32_log("libm x87 op %u unhandled", op); break;
    }
    return 0;
}

static double bits_d(int32_t lo, int32_t hi) {
    uint64_t u = ((uint64_t)(uint32_t)hi << 32) | (uint32_t)lo;
    double d; memcpy(&d, &u, 8); return d;
}
int32_t w32_libm_stk(uint32_t op, int32_t lo, int32_t hi, int32_t p, int32_t p2) {
    double d = bits_d(lo, hi);
    fptop = (fptop - 1) & 7;
    switch (op) {
    case 0: *T(0) = floorl((long double)d); break;
    case 1: *T(0) = ceill((long double)d); break;
    case 2: *T(0) = sqrtl((long double)d); break;
    case 3: *T(0) = fabsl((long double)d); break;
    case 4: { /* modf(x, *ip): fractional part returned, integer part stored */
        long double ip = 0, fr = modfl((long double)d, &ip);
        if (p) *(double *)(uintptr_t)p = (double)ip;
        *T(0) = fr; break;
    }
    case 5: *T(0) = sinl((long double)d); break;
    case 6: *T(0) = cosl((long double)d); break;
    case 7: *T(0) = powl((long double)d, (long double)bits_d(p, p2)); break;
    case 8: { /* frexp(x, *exp) */
        int e = 0; long double m = frexpl((long double)d, &e);
        if (p) *(int32_t *)(uintptr_t)p = (int32_t)e;
        *T(0) = m; break;
    }
    case 9: *T(0) = ldexpl((long double)d, (int)p); break;   /* ldexp(x, exp) */
    case 10: *T(0) = tanl((long double)d); break;
    case 11: *T(0) = atan2l((long double)d, (long double)bits_d(p, p2)); break;
    default: w32_log("libm stk op %u unhandled", op); break;
    }
    return 0;
}
void w32_x87_push(double d) { fptop = (fptop - 1) & 7; *T(0) = (long double)d; }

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
i128 cdi_sqrtss(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b); x[0] = sqrtf(y[0]); return fromf4(x); }

i128 cdi_addsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] += y[0]; return fromd2(x); }
i128 cdi_subsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] -= y[0]; return fromd2(x); }
i128 cdi_mulsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] *= y[0]; return fromd2(x); }
i128 cdi_divsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] /= y[0]; return fromd2(x); }
i128 cdi_minsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] = x[0] < y[0] ? x[0] : y[0]; return fromd2(x); }
i128 cdi_maxsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] = x[0] > y[0] ? x[0] : y[0]; return fromd2(x); }
i128 cdi_sqrtsd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b); x[0] = sqrt(y[0]); return fromd2(x); }

static i128 cmpss(i128 a, i128 b, int pred);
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
i128 cdi_cmpltss(i128 a, i128 b) { return cmpss(a, b, 1); }
i128 cdi_cmpless(i128 a, i128 b) { return cmpss(a, b, 2); }
i128 cdi_cmpneqss(i128 a, i128 b) { return cmpss(a, b, 4); }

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
i128 cdi_cvttps2pi(i64 a) { float xf[2]; memcpy(xf, &a, 8); i4 r = {(int32_t)xf[0], (int32_t)xf[1], 0, 0}; return fromi4(r); }
i128 cdi_cvtps2pi(i64 a) { float xf[2]; memcpy(xf, &a, 8); i4 r = {(int32_t)lrintf(xf[0]), (int32_t)lrintf(xf[1]), 0, 0}; return fromi4(r); }
i128 cdi_cvtpi2ps(i128 dst, i64 a) { int32_t s[2]; memcpy(s, &a, 8); f4 d = asf4(dst); d[0] = (float)s[0]; d[1] = (float)s[1]; return fromf4(d); }
i128 cdi_cvtss2sd(i128 a, i128 b) { d2 d = asd2(a); f4 s = asf4(b); d[0] = (double)s[0]; return fromd2(d); }
i128 cdi_cvtsd2ss(i128 a, i128 b) { f4 x = asf4(a); d2 y = asd2(b); x[0] = (float)y[0]; return fromf4(x); }
i128 cdi_unpcklps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r = {x[0], y[0], x[1], y[1]}; return fromf4(r); }
i128 cdi_unpckhps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r = {x[2], y[2], x[3], y[3]}; return fromf4(r); }
i128 cdi_unpcklpd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b), r = {x[0], y[0]}; return fromd2(r); }
i128 cdi_unpckhpd(i128 a, i128 b) { d2 x = asd2(a), y = asd2(b), r = {x[1], y[1]}; return fromd2(r); }
i128 cdi_shufps(i128 a, i128 b) { (void)b; return a; }          /* immediate operand handled by the caller */
i128 cdi_shufps_imm(i128 a, i128 b, int32_t imm) {
    i4 x = asi4(a), y = asi4(b), r;
    r[0] = x[imm & 3]; r[1] = x[(imm >> 2) & 3]; r[2] = y[(imm >> 4) & 3]; r[3] = y[(imm >> 6) & 3];
    return fromi4(r);
}
i128 cdi_shufpd_imm(i128 a, i128 b, int32_t imm) { d2 x = asd2(a), y = asd2(b), r = {x[imm & 1], y[(imm >> 1) & 1]}; return fromd2(r); }
i128 cdi_pshufd_imm(i128 src, int32_t imm) {
    i4 x = asi4(src), r; for (int i = 0; i < 4; i++) r[i] = x[(imm >> (2 * i)) & 3]; return fromi4(r);
}
i128 cdi_pshufw_imm(i64 src, int32_t imm) {
    uint16_t x[4], w[4]; memcpy(x, &src, 8);
    for (int i = 0; i < 4; i++) w[i] = x[(imm >> (2 * i)) & 3];
    i4 r = {0, 0, 0, 0}; memcpy(&r, w, 8); return fromi4(r);
}
i128 cdi_pshuflw_imm(i128 src, int32_t imm) {
    uint16_t x[8], r[8]; memcpy(x, &src, 16); memcpy(r, x, 16);
    for (int i = 0; i < 4; i++) r[i] = x[(imm >> (2 * i)) & 3];
    i128 o; memcpy(&o, r, 16); return o;
}
i128 cdi_pshufhw_imm(i128 src, int32_t imm) {
    uint16_t x[8], r[8]; memcpy(x, &src, 16); memcpy(r, x, 16);
    for (int i = 0; i < 4; i++) r[4 + i] = x[4 + ((imm >> (2 * i)) & 3)];
    i128 o; memcpy(&o, r, 16); return o;
}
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
        if (x != x || y != y) r = 7; else if (x < y) r = 4; else if (x == y) r = 1; }
    else { float x = asf4(a)[0], y = asf4(b)[0];
        if (x != x || y != y) r = 7; else if (x < y) r = 4; else if (x == y) r = 1; }
    return r;
}
i128 cdi_movmskps(i128 a) { i4 x = asi4(a); return (((uint32_t)x[0] >> 31) & 1) | ((((uint32_t)x[1] >> 31) & 1) << 1) | ((((uint32_t)x[2] >> 31) & 1) << 2) | ((((uint32_t)x[3] >> 31) & 1) << 3); }
i128 cdi_movmskpd(i128 a) { i4 x = asi4(a); return (((uint32_t)x[1] >> 31) & 1) | ((((uint32_t)x[3] >> 31) & 1) << 1); }
i128 cdi_movhlps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r = {y[2], y[3], x[2], x[3]}; return fromf4(r); }
i128 cdi_movlhps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r = {x[0], x[1], y[0], y[1]}; return fromf4(r); }
i128 cdi_cmpeqps(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b), r; for (int i = 0; i < 4; i++) r[i] = x[i] == y[i] ? -1.0f : 0.0f; return fromf4(r); }
static i128 cmpsd(i128 a, i128 b, int pred) {
    d2 x = asd2(a), y = asd2(b); double s = x[0], t = y[0];
    int r = pred == 0 ? (s == t) : pred == 1 ? (s < t) : pred == 2 ? (s <= t) : pred == 4 ? (s != t) : 0;
    i4 v = asi4(a); uint64_t m = r ? 0xFFFFFFFFFFFFFFFFull : 0;
    uint64_t hi = ((uint64_t)(uint32_t)v[3] << 32) | (uint32_t)v[2];
    i4 o = {(int32_t)m, (int32_t)(m >> 32), (int32_t)hi, (int32_t)(hi >> 32)}; return fromi4(o);
}
i128 cdi_cmpltsd(i128 a, i128 b) { return cmpsd(a, b, 1); }
i128 cdi_cmpneqsd(i128 a, i128 b) { return cmpsd(a, b, 4); }


uint32_t w32_in(uint32_t port) { (void)port; return 0xFFFFFFFFu; }
void w32_out(uint32_t port, uint32_t v) { (void)port; (void)v; }
void w32_cmpxchg8b(uint32_t addr) {
    uint64_t *p = (uint64_t *)(uintptr_t)addr;
    uint64_t expect = ((uint64_t)edx << 32) | eax;
    uint64_t desired = ((uint64_t)ecx << 32) | ebx;
    if (__atomic_compare_exchange_n(p, &expect, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        zf = 1;                             /* CMPXCHG8B defines ZF only (CF/PF/AF/SF/OF unaffected) */
    } else {
        eax = (uint32_t)expect;             /* expect was refreshed with the actual memory value */
        edx = (uint32_t)(expect >> 32);
        zf = 0;
    }
}

static i128 cmpss(i128 a, i128 b, int pred) {
    f4 x = asf4(a), y = asf4(b); float s = x[0], t = y[0];
    int r = pred == 0 ? (s == t) : pred == 1 ? (s < t) : pred == 2 ? (s <= t) : pred == 4 ? (s != t) : 0;
    x[0] = r ? -1.0f : 0.0f; return fromf4(x);
}
i128 cdi_cmpeqss(i128 a, i128 b) { return cmpss(a, b, 0); }
i128 cdi_rcpss(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b); x[0] = 1.0f / y[0]; return fromf4(x); }
i128 cdi_rsqrtss(i128 a, i128 b) { f4 x = asf4(a), y = asf4(b); x[0] = 1.0f / sqrtf(y[0]); return fromf4(x); }
i128 cdi_psrlw(i128 a, i128 b) { i4 x = asi4(a), n = asi4(b); for (int i = 0; i < 4; i++) { x[i] = (uint32_t)x[i] >> (n[i] & 15); x[i] &= 0xFFFF | (x[i] & 0xFFFF0000); } return fromi4(x); }
i128 cdi_psrld(i128 a, i128 b) { i4 x = asi4(a), n = asi4(b); for (int i = 0; i < 4; i++) x[i] = (uint32_t)x[i] >> (n[i] & 31); return fromi4(x); }
i128 cdi_psrlq(i128 a, i128 b) { i4 x = asi4(a); int n = asi4(b)[0] & 63; for (int i = 0; i < 2; i++) x[i] = (int32_t)(((uint64_t)(uint32_t)x[i * 2 + 1] << 32 | (uint32_t)x[i * 2]) >> n); return fromi4(x); }
i128 cdi_psllw(i128 a, i128 b) { i4 x = asi4(a), n = asi4(b); for (int i = 0; i < 4; i++) x[i] = (int16_t)((uint16_t)x[i] << (n[i] & 15)); return fromi4(x); }
i128 cdi_pslld(i128 a, i128 b) { i4 x = asi4(a), n = asi4(b); for (int i = 0; i < 4; i++) x[i] = (int32_t)((uint32_t)x[i] << (n[i] & 31)); return fromi4(x); }
i128 cdi_psllq(i128 a, i128 b) { i4 x = asi4(a); int n = asi4(b)[0] & 63; for (int i = 0; i < 2; i++) { uint64_t v = ((uint64_t)(uint32_t)x[i * 2 + 1] << 32 | (uint32_t)x[i * 2]) << n; x[i * 2] = (int32_t)v; x[i * 2 + 1] = (int32_t)(v >> 32); } return fromi4(x); }
i128 cdi_pslldq(i128 a, i128 b) {
    int n = asi4(b)[0] & 15; i4 x = asi4(a);
    uint64_t lo = (uint64_t)(uint32_t)x[0] | ((uint64_t)(uint32_t)x[1] << 32);
    uint64_t hi = (uint64_t)(uint32_t)x[2] | ((uint64_t)(uint32_t)x[3] << 32);
    uint64_t nlo = 0, nhi = 0;
    if (n < 8) { nlo = lo << (n * 8); nhi = (hi << (n * 8)) | (n ? (lo >> (64 - n * 8)) : 0); }
    else if (n < 16) { nlo = 0; nhi = lo << ((n - 8) * 8); }
    i4 r = {(int32_t)nlo, (int32_t)(nlo >> 32), (int32_t)nhi, (int32_t)(nhi >> 32)}; return fromi4(r);
}
i128 cdi_psrldq(i128 a, i128 b) {
    int n = asi4(b)[0] & 15; i4 x = asi4(a);
    uint64_t lo = (uint64_t)(uint32_t)x[0] | ((uint64_t)(uint32_t)x[1] << 32);
    uint64_t hi = (uint64_t)(uint32_t)x[2] | ((uint64_t)(uint32_t)x[3] << 32);
    uint64_t nlo = 0, nhi = 0;
    if (n < 8) { nhi = hi >> (n * 8); nlo = (lo >> (n * 8)) | (n ? (hi << (64 - n * 8)) : 0); }
    else if (n < 16) { nhi = 0; nlo = hi >> ((n - 8) * 8); }
    i4 r = {(int32_t)nlo, (int32_t)(nlo >> 32), (int32_t)nhi, (int32_t)(nhi >> 32)}; return fromi4(r);
}
i128 cdi_pmulhw(i128 a, i128 b) { i4 x = asi4(a), y = asi4(b), r; for (int i = 0; i < 4; i++) r[i] = (int32_t)(((int32_t)(int16_t)x[i] * (int32_t)(int16_t)y[i]) >> 16); return fromi4(r); }
i128 cdi_punpcklwd(i128 a, i128 b) { uint16_t x[8], y[8], r[8]; memcpy(x, &a, 16); memcpy(y, &b, 16); for (int i = 0; i < 4; i++) { r[i * 2] = x[i]; r[i * 2 + 1] = y[i]; } i128 o; memcpy(&o, r, 16); return o; }
i128 cdi_punpckhwd(i128 a, i128 b) { uint16_t x[8], y[8], r[8]; memcpy(x, &a, 16); memcpy(y, &b, 16); for (int i = 0; i < 4; i++) { r[i * 2] = x[i + 4]; r[i * 2 + 1] = y[i + 4]; } i128 o; memcpy(&o, r, 16); return o; }
i128 cdi_punpcklbw(i128 a, i128 b) { uint8_t x[16], y[16], r[16]; memcpy(x, &a, 16); memcpy(y, &b, 16); for (int i = 0; i < 8; i++) { r[i * 2] = x[i]; r[i * 2 + 1] = y[i]; } i128 o; memcpy(&o, r, 16); return o; }
i128 cdi_psubsb(i128 a, i128 b) { int8_t x[16], y[16], r[16]; memcpy(x, &a, 16); memcpy(y, &b, 16); for (int i = 0; i < 16; i++) { int d = x[i] - y[i]; r[i] = (int8_t)(d > 127 ? 127 : (d < -128 ? -128 : d)); } i128 o; memcpy(&o, r, 16); return o; }
i128 cdi_psrad(i128 a, i128 b) { i4 x = asi4(a), n = asi4(b), r; for (int i = 0; i < 4; i++) r[i] = x[i] >> (n[i] & 31); return fromi4(r); }
i128 cdi_packssdw(i128 a, i128 b) { i4 x = asi4(a), y = asi4(b); int16_t r[8]; for (int i = 0; i < 4; i++) { r[i] = (int16_t)(x[i] > 32767 ? 32767 : (x[i] < -32768 ? -32768 : x[i])); r[i + 4] = (int16_t)(y[i] > 32767 ? 32767 : (y[i] < -32768 ? -32768 : y[i])); } i128 o; memcpy(&o, r, 16); return o; }
i128 cdi_pshufb(i128 a, i128 b) { i4 x = asi4(a); unsigned char m[16]; memcpy(m, &b, 16); unsigned char s[16], o[16];
    memcpy(s, &x, 16); for (int i = 0; i < 16; i++) o[i] = (m[i] & 0x80) ? 0 : s[m[i] & 15]; memcpy(&x, o, 16); return fromi4(x); }
i128 cdi_pshuflw(i128 a, i128 b) { (void)b; return a; }
i128 cdi_pshufhw(i128 a, i128 b) { (void)b; return a; }
i128 cdi_pshufd(i128 a, i128 b) { (void)b; return a; }
uint32_t w32_daa(uint32_t v) { (void)v; return 0; }
uint32_t w32_das(uint32_t v) { (void)v; return 0; }

/* ---- SSE2 packed double and 3DNow!/MMX helpers used by Hamsterball ---- */
i128 cdi_addpd(i128 a, i128 b) { return fromd2(asd2(a) + asd2(b)); }
i128 cdi_subpd(i128 a, i128 b) { return fromd2(asd2(a) - asd2(b)); }
i128 cdi_mulpd(i128 a, i128 b) { return fromd2(asd2(a) * asd2(b)); }
i128 cdi_divpd(i128 a, i128 b) { return fromd2(asd2(a) / asd2(b)); }

typedef struct { float v[2]; } f2t;
typedef struct { int32_t v[2]; } i2t;
typedef struct { int16_t v[4]; } s4t;
typedef struct { uint16_t v[4]; } u4t;
typedef struct { int16_t v[8]; } s8t;
typedef struct { uint8_t v[16]; } u8t;
static f2t bf2(i64 x) { f2t r; memcpy(&r, &x, 8); return r; }
static i64 f2b(f2t x) { i64 r; memcpy(&r, &x, 8); return r; }
static i2t i2b(i64 x) { i2t r; memcpy(&r, &x, 8); return r; }
static i64 i2p(i2t x) { i64 r; memcpy(&r, &x, 8); return r; }
static f2t f2l(i128 x) { f2t r; uint64_t u = (uint64_t)x; memcpy(&r, &u, 8); return r; }

static i64 pfbin64(i64 a, i64 b, int op) {
    f2t x = bf2(a), y = bf2(b), r;
    for (int i = 0; i < 2; i++) {
        switch (op) {
        case 0: r.v[i] = x.v[i] * y.v[i]; break;
        case 1: r.v[i] = x.v[i] + y.v[i]; break;
        case 2: r.v[i] = x.v[i] - y.v[i]; break;
        case 3: r.v[i] = y.v[i] - x.v[i]; break;
        case 4: r.v[i] = x.v[i] > y.v[i] ? x.v[i] : y.v[i]; break;
        case 5: r.v[i] = x.v[i] < y.v[i] ? x.v[i] : y.v[i]; break;
        default: r.v[i] = 0;
        }
    }
    if (op == 6) { r.v[0] = x.v[0] + x.v[1]; r.v[1] = y.v[0] + y.v[1]; }
    else if (op == 7) { r.v[0] = x.v[0] - x.v[1]; r.v[1] = y.v[0] - y.v[1]; }
    else if (op == 8) { r.v[0] = x.v[0] - x.v[1]; r.v[1] = y.v[0] + y.v[1]; }
    else if (op == 9) { for (int i = 0; i < 2; i++) r.v[i] = 2.0f - x.v[i] * y.v[i]; }
    else if (op == 10) { for (int i = 0; i < 2; i++) r.v[i] = (3.0f - x.v[i] * y.v[i]) * 0.5f; }
    return f2b(r);
}
i64 cdi_pfmul(i64 a, i64 b) { return pfbin64(a, b, 0); }
i64 cdi_pfadd(i64 a, i64 b) { return pfbin64(a, b, 1); }
i64 cdi_pfsub(i64 a, i64 b) { return pfbin64(a, b, 2); }
i64 cdi_pfsubr(i64 a, i64 b) { return pfbin64(a, b, 3); }
i64 cdi_pfmax(i64 a, i64 b) { return pfbin64(a, b, 4); }
i64 cdi_pfmin(i64 a, i64 b) { return pfbin64(a, b, 5); }
i64 cdi_pfacc(i64 a, i64 b) { return pfbin64(a, b, 6); }
i64 cdi_pfnacc(i64 a, i64 b) { return pfbin64(a, b, 7); }
i64 cdi_pfpnacc(i64 a, i64 b) { return pfbin64(a, b, 8); }
i64 cdi_pfrcpit1(i64 a, i64 b) { return pfbin64(a, b, 9); }
i64 cdi_pfrcpit2(i64 a, i64 b) { return pfbin64(a, b, 0); }
i64 cdi_pfrsqit1(i64 a, i64 b) { return pfbin64(a, b, 10); }
static i64 pfcmp64(i64 a, i64 b, int op) {
    f2t x = bf2(a), y = bf2(b); i2t r;
    for (int i = 0; i < 2; i++) {
        int t = op == 0 ? (x.v[i] == y.v[i]) : op == 1 ? (x.v[i] >= y.v[i]) : (x.v[i] > y.v[i]);
        r.v[i] = t ? -1 : 0;
    }
    return i2p(r);
}
i64 cdi_pfcmpeq(i64 a, i64 b) { return pfcmp64(a, b, 0); }
i64 cdi_pfcmpge(i64 a, i64 b) { return pfcmp64(a, b, 1); }
i64 cdi_pfcmpgt(i64 a, i64 b) { return pfcmp64(a, b, 2); }
i64 cdi_pswapd(i64 a) { i2t x = i2b(a), r = {{x.v[1], x.v[0]}}; return i2p(r); }
i64 cdi_pfrcp(i64 a) { f2t x = bf2(a), r; float v = 1.0f / x.v[0]; r.v[0] = r.v[1] = v; return f2b(r); }
i64 cdi_pfrsqrt(i64 a) { f2t x = bf2(a), r; float v = 1.0f / sqrtf(x.v[0]); r.v[0] = r.v[1] = v; return f2b(r); }
i64 cdi_pi2fd(i64 a) { i2t x = i2b(a); f2t r; for (int i = 0; i < 2; i++) r.v[i] = (float)x.v[i]; return f2b(r); }
i64 cdi_pf2id(i64 a) { f2t x = bf2(a); i2t r; for (int i = 0; i < 2; i++) r.v[i] = (int32_t)x.v[i]; return i2p(r); }

/* 3DNow! operates on MMX (i64) registers in Hamsterball. */

/* packed integer helpers (operate on all 128 bits; MMX callers pass the low 64 zero-extended) */
static i128 pack_bin128(i128 a, i128 b, int kind) {
    u8t x, y, o; memcpy(&x, &a, 16); memcpy(&y, &b, 16);
    s4t *sx = (s4t *)&x, *sy = (s4t *)&y;
    if (kind == 0) { /* pmullw */
        u4t *ux = (u4t *)&x, *uy = (u4t *)&y, *uo = (u4t *)&o;
        for (int i = 0; i < 4; i++) uo->v[i] = (uint16_t)(ux->v[i] * uy->v[i]);
        if (sizeof(s4t) == 8) {}
        /* upper 64 bits (words 4..7) */
        uint16_t *u16x = (uint16_t *)&x, *u16y = (uint16_t *)&y, *u16o = (uint16_t *)&o;
        for (int i = 4; i < 8; i++) u16o[i] = (uint16_t)(u16x[i] * u16y[i]);
    } else if (kind == 1) { /* pmaddwd */
        int16_t *sx16 = (int16_t *)&x, *sy16 = (int16_t *)&y; int32_t *o32 = (int32_t *)&o;
        for (int i = 0; i < 4; i++) o32[i] = (int32_t)sx16[2*i] * sy16[2*i] + (int32_t)sx16[2*i+1] * sy16[2*i+1];
    } else if (kind == 2) { /* psubsw */
        int16_t *sx16 = (int16_t *)&x, *sy16 = (int16_t *)&y, *so16 = (int16_t *)&o;
        for (int i = 0; i < 8; i++) { int d = sx16[i] - sy16[i]; so16[i] = (int16_t)(d > 32767 ? 32767 : (d < -32768 ? -32768 : d)); }
    } else if (kind == 3) { /* pmaxsw */
        int16_t *sx16 = (int16_t *)&x, *sy16 = (int16_t *)&y, *so16 = (int16_t *)&o;
        for (int i = 0; i < 8; i++) so16[i] = sx16[i] > sy16[i] ? sx16[i] : sy16[i];
    } else if (kind == 4) { /* punpckldq */
        int32_t *sx32 = (int32_t *)&x, *sy32 = (int32_t *)&y, *so32 = (int32_t *)&o;
        so32[0] = sx32[0]; so32[1] = sy32[0]; so32[2] = sx32[1]; so32[3] = sy32[1];
    } else if (kind == 5) { /* punpckhdq */
        int32_t *sx32 = (int32_t *)&x, *sy32 = (int32_t *)&y, *so32 = (int32_t *)&o;
        so32[0] = sx32[2]; so32[1] = sy32[2]; so32[2] = sx32[3]; so32[3] = sy32[3];
    } else if (kind == 6) { /* packuswb */
        int16_t *sx16 = (int16_t *)&x, *sy16 = (int16_t *)&y;
        for (int i = 0; i < 8; i++) {
            int v = sx16[i]; o.v[i] = (uint8_t)(v > 255 ? 255 : (v < 0 ? 0 : v));
            v = sy16[i]; o.v[8 + i] = (uint8_t)(v > 255 ? 255 : (v < 0 ? 0 : v));
        }
    } else if (kind == 7) { /* psubq */
        uint64_t alo = (uint64_t)a, blo = (uint64_t)b;
        uint64_t ahi = (uint64_t)(a >> 64), bhi = (uint64_t)(b >> 64);
        uint64_t rlo = alo - blo, rhi = ahi - bhi;
        i128 r = (i128)(uint64_t)rlo | ((i128)rhi << 64);
        return r;
    }
    (void)sx; (void)sy;
    i128 r; memcpy(&r, &o, 16); return r;
}
i128 cdi_pmullw_x(i128 a, i128 b) { return pack_bin128(a, b, 0); }
i128 cdi_pmaddwd_x(i128 a, i128 b) { return pack_bin128(a, b, 1); }
i128 cdi_psubsw_x(i128 a, i128 b) { return pack_bin128(a, b, 2); }
i128 cdi_pmaxsw_x(i128 a, i128 b) { return pack_bin128(a, b, 3); }
i128 cdi_punpckldq_x(i128 a, i128 b) { return pack_bin128(a, b, 4); }
i128 cdi_punpckhdq_x(i128 a, i128 b) { return pack_bin128(a, b, 5); }
i128 cdi_packuswb_x(i128 a, i128 b) { return pack_bin128(a, b, 6); }
i128 cdi_psubq_x(i128 a, i128 b) { return pack_bin128(a, b, 7); }
#define PI64(nm) i64 cdi_##nm(i64 a, i64 b) { i128 r = cdi_##nm##_x((i128)(uint64_t)a, (i128)(uint64_t)b); return (i64)(uint64_t)r; }
PI64(pmullw) PI64(pmaddwd) PI64(psubsw) PI64(punpckldq) PI64(punpckhdq) PI64(packuswb) PI64(pmaxsw) PI64(psubq)
/* i128 wrappers for 3DNow helpers (used only if a 3DNow op has an XMM destination). */
#define PF128X(nm) i128 cdi_##nm##_x(i128 a, i128 b) { return (i128)(uint64_t)cdi_##nm((i64)(uint64_t)a, (i64)(uint64_t)b); }
PF128X(pfmul) PF128X(pfadd) PF128X(pfsub) PF128X(pfsubr) PF128X(pfacc) PF128X(pfnacc) PF128X(pfpnacc)
PF128X(pfrcpit1) PF128X(pfrcpit2) PF128X(pfrsqit1) PF128X(pfcmpeq) PF128X(pfcmpge) PF128X(pfcmpgt)
PF128X(pfmax) PF128X(pfmin)
#define PF128U(nm) i128 cdi_##nm##_x(i128 a) { return (i128)(uint64_t)cdi_##nm((i64)(uint64_t)a); }
PF128U(pswapd) PF128U(pfrcp) PF128U(pfrsqrt) PF128U(pi2fd) PF128U(pf2id)

int32_t cdi_pextrw(i128 a, int32_t idx) {
    uint16_t w[8]; memcpy(w, &a, 16); return (int32_t)w[idx & 7];
}
int32_t cdi_pmovmskb(i128 a, int32_t nbytes) {
    uint8_t b[16]; memcpy(b, &a, 16); uint32_t r = 0;
    for (int i = 0; i < nbytes && i < 16; i++) if (b[i] & 0x80) r |= 1u << i;
    return (int32_t)r;
}
i128 cdi_pinsrw(i128 a, int32_t val, int32_t idx) {
    uint16_t w[8]; memcpy(w, &a, 16); w[idx & 7] = (uint16_t)val;
    i128 r; memcpy(&r, w, 16); return r;
}

/* ---- packed integer ops, width-correct for both MMX (n=8 bytes) and XMM (n=16) ---- */
#define PI_SAT(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
#define PI_LANES(T, EXPR) do { T x[16 / sizeof(T)], y[16 / sizeof(T)], o[16 / sizeof(T)] = {0}; \
    memcpy(x, &a, 16); memcpy(y, &b, 16); \
    for (unsigned i = 0; i < n / sizeof(T); i++) o[i] = (T)(EXPR); \
    i128 r; memcpy(&r, o, 16); return r; } while (0)
#define PI_OP(nm, T, EXPR) i128 cdi_n_##nm(i128 a, i128 b, uint32_t n) { PI_LANES(T, EXPR); }
PI_OP(paddb, uint8_t, x[i] + y[i])      PI_OP(psubb, uint8_t, x[i] - y[i])
PI_OP(paddw, uint16_t, x[i] + y[i])     PI_OP(psubw, uint16_t, x[i] - y[i])
PI_OP(paddd, uint32_t, x[i] + y[i])     PI_OP(psubd, uint32_t, x[i] - y[i])
PI_OP(paddq, uint64_t, x[i] + y[i])     PI_OP(psubq, uint64_t, x[i] - y[i])
PI_OP(paddsb, int8_t, PI_SAT(x[i] + y[i], -128, 127))     PI_OP(psubsb, int8_t, PI_SAT(x[i] - y[i], -128, 127))
PI_OP(paddsw, int16_t, PI_SAT(x[i] + y[i], -32768, 32767)) PI_OP(psubsw, int16_t, PI_SAT(x[i] - y[i], -32768, 32767))
PI_OP(paddusb, uint8_t, PI_SAT(x[i] + y[i], 0, 255))      PI_OP(psubusb, uint8_t, PI_SAT(x[i] - y[i], 0, 255))
PI_OP(paddusw, uint16_t, PI_SAT(x[i] + y[i], 0, 65535))   PI_OP(psubusw, uint16_t, PI_SAT(x[i] - y[i], 0, 65535))
PI_OP(pmullw, uint16_t, (uint32_t)x[i] * y[i])            PI_OP(pmulhw, int16_t, ((int32_t)x[i] * y[i]) >> 16)
PI_OP(pmulhuw, uint16_t, ((uint32_t)x[i] * y[i]) >> 16)   PI_OP(pmuludq, uint64_t, (x[i] & 0xffffffffu) * (y[i] & 0xffffffffu))
PI_OP(pavgb, uint8_t, (x[i] + y[i] + 1) >> 1)             PI_OP(pavgw, uint16_t, ((uint32_t)x[i] + y[i] + 1) >> 1)
PI_OP(pminub, uint8_t, x[i] < y[i] ? x[i] : y[i])         PI_OP(pmaxub, uint8_t, x[i] > y[i] ? x[i] : y[i])
PI_OP(pminsw, int16_t, x[i] < y[i] ? x[i] : y[i])         PI_OP(pmaxsw, int16_t, x[i] > y[i] ? x[i] : y[i])
PI_OP(pcmpeqb, uint8_t, x[i] == y[i] ? -1 : 0)            PI_OP(pcmpgtb, int8_t, x[i] > y[i] ? -1 : 0)
PI_OP(pcmpeqw, uint16_t, x[i] == y[i] ? -1 : 0)           PI_OP(pcmpgtw, int16_t, x[i] > y[i] ? -1 : 0)
PI_OP(pcmpeqd, uint32_t, x[i] == y[i] ? -1 : 0)           PI_OP(pcmpgtd, int32_t, x[i] > y[i] ? -1 : 0)
i128 cdi_n_pmaddwd(i128 a, i128 b, uint32_t n) {
    int16_t x[8], y[8]; int32_t o[4] = {0}; memcpy(x, &a, 16); memcpy(y, &b, 16);
    for (unsigned i = 0; i < n / 4; i++)
        o[i] = (int32_t)((uint32_t)(x[2*i] * y[2*i]) + (uint32_t)(x[2*i+1] * y[2*i+1]));
    i128 r; memcpy(&r, o, 16); return r;
}
i128 cdi_n_psadbw(i128 a, i128 b, uint32_t n) {
    uint8_t x[16], y[16]; uint64_t o[2] = {0}; memcpy(x, &a, 16); memcpy(y, &b, 16);
    for (unsigned i = 0; i < n; i++) o[i / 8] += x[i] > y[i] ? x[i] - y[i] : y[i] - x[i];
    i128 r; memcpy(&r, o, 16); return r;
}
/* shifts: the count is the low 64 bits of the second operand (or the immediate), oversize counts saturate */
#define PI_SHIFT(nm, T, BITS, EXPR, OVER) i128 cdi_n_##nm(i128 a, i128 b, uint32_t n) { \
    uint64_t cnt = (uint64_t)b; T x[16 / sizeof(T)], o[16 / sizeof(T)] = {0}; memcpy(x, &a, 16); \
    unsigned c = cnt >= BITS ? BITS : (unsigned)cnt; \
    for (unsigned i = 0; i < n / sizeof(T); i++) o[i] = c >= BITS ? (T)(OVER) : (T)(EXPR); \
    i128 r; memcpy(&r, o, 16); return r; }
PI_SHIFT(psllw, uint16_t, 16, x[i] << c, 0)  PI_SHIFT(psrlw, uint16_t, 16, x[i] >> c, 0)
PI_SHIFT(pslld, uint32_t, 32, x[i] << c, 0)  PI_SHIFT(psrld, uint32_t, 32, x[i] >> c, 0)
PI_SHIFT(psllq, uint64_t, 64, x[i] << c, 0)  PI_SHIFT(psrlq, uint64_t, 64, x[i] >> c, 0)
PI_SHIFT(psraw, int16_t, 16, x[i] >> c, x[i] >> 15)  PI_SHIFT(psrad, int32_t, 32, x[i] >> c, x[i] >> 31)
i128 cdi_n_pslldq(i128 a, i128 b, uint32_t n) { (void)n; unsigned c = (unsigned)b & 255; return c > 15 ? 0 : (i128)((unsigned __int128)a << (8 * c)); }
i128 cdi_n_psrldq(i128 a, i128 b, uint32_t n) { (void)n; unsigned c = (unsigned)b & 255; return c > 15 ? 0 : (i128)((unsigned __int128)a >> (8 * c)); }
#define PI_UNPCK(nm, T, HIGH) i128 cdi_n_##nm(i128 a, i128 b, uint32_t n) { \
    T x[16 / sizeof(T)], y[16 / sizeof(T)], o[16 / sizeof(T)] = {0}; memcpy(x, &a, 16); memcpy(y, &b, 16); \
    unsigned h = n / sizeof(T) / 2; \
    for (unsigned i = 0; i < h; i++) { o[2*i] = x[i + (HIGH ? h : 0)]; o[2*i+1] = y[i + (HIGH ? h : 0)]; } \
    i128 r; memcpy(&r, o, 16); return r; }
PI_UNPCK(punpcklbw, uint8_t, 0)  PI_UNPCK(punpckhbw, uint8_t, 1)
PI_UNPCK(punpcklwd, uint16_t, 0) PI_UNPCK(punpckhwd, uint16_t, 1)
PI_UNPCK(punpckldq, uint32_t, 0) PI_UNPCK(punpckhdq, uint32_t, 1)
PI_UNPCK(punpcklqdq, uint64_t, 0) PI_UNPCK(punpckhqdq, uint64_t, 1)
#define PI_PACK(nm, S, D, LO, HI) i128 cdi_n_##nm(i128 a, i128 b, uint32_t n) { \
    S x[16 / sizeof(S)], y[16 / sizeof(S)]; D o[16 / sizeof(D)] = {0}; memcpy(x, &a, 16); memcpy(y, &b, 16); \
    unsigned h = n / sizeof(S); \
    for (unsigned i = 0; i < h; i++) { o[i] = (D)PI_SAT(x[i], LO, HI); o[h + i] = (D)PI_SAT(y[i], LO, HI); } \
    i128 r; memcpy(&r, o, 16); return r; }
PI_PACK(packsswb, int16_t, int8_t, -128, 127)  PI_PACK(packuswb, int16_t, uint8_t, 0, 255)
PI_PACK(packssdw, int32_t, int16_t, -32768, 32767)

/* ---- compare predicates: pred = eq lt le unord neq nlt nle ord; kind = 0 ps, 1 ss, 2 pd, 3 sd ---- */
#define FC_PRED(x, y) ((pred & 3) == 0 ? (x) == (y) : (pred & 3) == 1 ? (x) < (y) : (pred & 3) == 2 ? (x) <= (y) : ((x) != (x) || (y) != (y)))
i128 cdi_fcmp(i128 a, i128 b, uint32_t pred, uint32_t kind) {
    int neg = pred >> 2 & 1;
    if (kind < 2) {
        float x[4], y[4]; uint32_t o[4]; memcpy(x, &a, 16); memcpy(y, &b, 16); memcpy(o, &a, 16);
        for (int i = 0; i < (kind ? 1 : 4); i++) o[i] = (FC_PRED(x[i], y[i])) != neg ? 0xFFFFFFFFu : 0;
        i128 r; memcpy(&r, o, 16); return r;
    }
    double x[2], y[2]; uint64_t o[2]; memcpy(x, &a, 16); memcpy(y, &b, 16); memcpy(o, &a, 16);
    for (int i = 0; i < (kind == 3 ? 1 : 2); i++) o[i] = (FC_PRED(x[i], y[i])) != neg ? ~0ull : 0;
    i128 r; memcpy(&r, o, 16); return r;
}
/* scalar float -> int32: nearest-even or truncating, out of range/NaN gives 0x80000000 */
int32_t cdi_f2i(i128 a, uint32_t dbl, uint32_t tr) {
    double v; if (dbl) memcpy(&v, &a, 8); else { float f; memcpy(&f, &a, 4); v = f; }
    v = tr ? trunc(v) : rint(v);
    return v >= -2147483648.0 && v <= 2147483647.0 ? (int32_t)v : INT32_MIN;
}
