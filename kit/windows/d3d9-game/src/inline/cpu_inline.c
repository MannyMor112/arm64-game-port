/* cpu_inline.c - x87 and parity operations that are inlined into the lifted code (scripts/lifted_cc.sh links the bitcode
 * into every chunk). The operation number k and the register number are constants at each call, so the switches fold away.
 * The x87 stack holds doubles: the MSVC runtime runs the FPU at 53 bits. Rare operations go to w32_fpu_slow in helpers32.c. */
#include <stdint.h>
#include <string.h>
#define I __attribute__((always_inline)) 
#define TLS extern __thread __attribute__((visibility("hidden")))
TLS double w32_st[8];
TLS int64_t w32_sti[8];               /* the integer behind a value loaded by fild qword: a double cannot hold all 64 bits */
TLS uint8_t fptop, cf, zf, pf, af, sf, of;
TLS uint16_t fpu_cw, fpu_sw;
TLS uint32_t eax;
extern __attribute__((visibility("hidden"))) void w32_fpu_slow(uint32_t k, uint32_t a, uint32_t size);

#define ST(i) w32_st[(uint8_t)(fptop + (i)) & 7]
#define PUSH() (fptop = (uint8_t)(fptop - 1) & 7)
#define POP(n) (fptop = (uint8_t)(fptop + (n)) & 7)

static I double rflt(uint32_t size, uint32_t a) {
    if (size == 8) { double d; memcpy(&d, (void *)(uintptr_t)a, 8); return d; }
    float f; memcpy(&f, (void *)(uintptr_t)a, 4); return f;
}
static I double rint_(uint32_t size, uint32_t a) {
    if (size == 2) { int16_t v; memcpy(&v, (void *)(uintptr_t)a, 2); return v; }
    if (size == 8) { int64_t v; memcpy(&v, (void *)(uintptr_t)a, 8); return (double)v; }
    int32_t v; memcpy(&v, (void *)(uintptr_t)a, 4); return v;
}
static I void wflt(uint32_t size, uint32_t a, double v) {
    if (size == 8) memcpy((void *)(uintptr_t)a, &v, 8);
    else { float f = (float)v; memcpy((void *)(uintptr_t)a, &f, 4); }
}
static I void wint(uint32_t size, uint32_t a, int chop) {
    double v = ST(0), r;
    if (chop) r = __builtin_trunc(v);
    else switch (fpu_cw >> 10 & 3) {
        case 0: r = __builtin_roundeven(v); break;
        case 1: r = __builtin_floor(v); break;
        case 2: r = __builtin_ceil(v); break;
        default: r = __builtin_trunc(v);
    }
    /* out of range or NaN stores the integer indefinite value */
    if (size == 2) { int16_t i = r >= -32768.0 && r <= 32767.0 ? (int16_t)r : INT16_MIN; memcpy((void *)(uintptr_t)a, &i, 2); }
    else if (size == 8) {
        int64_t i = r >= -9223372036854775808.0 && r < 9223372036854775808.0 ? (int64_t)r : INT64_MIN, s = w32_sti[fptop & 7];
        if ((double)s == v) i = s;
        memcpy((void *)(uintptr_t)a, &i, 8);
    } else { int32_t i = r >= -2147483648.0 && r <= 2147483647.0 ? (int32_t)r : INT32_MIN; memcpy((void *)(uintptr_t)a, &i, 4); }
}
static I void cc(double x, double y) {              /* FCOM family: condition codes only */
    fpu_sw = (uint16_t)((fpu_sw & ~0x4700u) | (x < y ? 0x0100u : x == y ? 0x4000u : x > y ? 0u : 0x4500u));
}
static I void fl(double x, double y) {              /* FCOMI family: EFLAGS only */
    int u = __builtin_isunordered(x, y);
    cf = u | (x < y); zf = u | (x == y); pf = u; of = sf = af = 0;
}
static I uint16_t status(void) { return (uint16_t)((fpu_sw & ~0x3800u) | (uint32_t)(fptop & 7) << 11); }
static I int cond(uint32_t k) {
    switch (k) {
    case 67: return cf;  case 68: return zf;  case 69: return cf | zf;  case 70: return pf;
    case 71: return !cf; case 72: return !zf; case 73: return !(cf | zf); default: return !pf;
    }
}

I void w32_fpu(uint32_t k, uint32_t a, uint32_t size) {
    uint32_t s = size ? size : 4;
    if (size == 10 && k != 99 && k != 100) { w32_fpu_slow(k, a, size); return; }
    switch (k) {
    case 1: { double v = rflt(size, a); PUSH(); ST(0) = v; break; }
    case 2: { double v = rint_(size, a);
              if (size == 8) { int64_t i; memcpy(&i, (void *)(uintptr_t)a, 8); w32_sti[(uint8_t)(fptop - 1) & 7] = i; }
              PUSH(); ST(0) = v; break; }
    case 3: wflt(s, a, ST(0)); break;
    case 4: wflt(s, a, ST(0)); POP(1); break;
    case 5: wint(s, a, 0); break;
    case 6: wint(s, a, 0); POP(1); break;
    case 81: wint(s, a, 1); POP(1); break;
    case 7: ST(0) += rflt(s, a); break;
    case 9: ST(0) -= rflt(s, a); break;
    case 11: ST(0) = rflt(s, a) - ST(0); break;
    case 13: ST(0) *= rflt(s, a); break;
    case 15: ST(0) /= rflt(s, a); break;
    case 17: ST(0) = rflt(s, a) / ST(0); break;
    case 91: ST(0) += rint_(s, a); break;
    case 92: ST(0) *= rint_(s, a); break;
    case 94: ST(0) -= rint_(s, a); break;
    case 95: ST(0) /= rint_(s, a); break;
    case 97: ST(0) = rint_(s, a) - ST(0); break;
    case 98: ST(0) = rint_(s, a) / ST(0); break;
    case 93: cc(ST(0), rint_(s, a)); break;
    case 96: cc(ST(0), rint_(s, a)); POP(1); break;
    case 19: case 22: cc(ST(0), rflt(s, a)); break;
    case 20: case 23: cc(ST(0), rflt(s, a)); POP(1); break;
    case 21: case 24: cc(ST(0), ST(1)); POP(2); break;
    case 83: cc(ST(0), 0.0); break;
    case 29: { uint16_t v; memcpy(&v, (void *)(uintptr_t)a, 2); fpu_cw = v; break; }
    case 30: case 31: { uint16_t v = fpu_cw; memcpy((void *)(uintptr_t)a, &v, 2); break; }
    case 34: eax = (eax & 0xFFFF0000u) | status(); break;
    case 35: ST(0) = -ST(0); break;
    case 36: ST(0) = __builtin_fabs(ST(0)); break;
    case 37: ST(0) = __builtin_sqrt(ST(0)); break;
    case 43: PUSH(); ST(0) = 1.0; break;
    case 44: PUSH(); ST(0) = 0.0; break;
    case 45: PUSH(); ST(0) = 3.14159265358979323846; break;
    case 65: case 66: break;
    default: w32_fpu_slow(k, a, size);
    }
}

I void w32_fpu_reg(uint32_t k, uint32_t i) {
    double t;
    switch (k) {
    case 1: t = ST(i); { int64_t v = w32_sti[(uint8_t)(fptop + i) & 7]; PUSH(); w32_sti[fptop & 7] = v; } ST(0) = t; break;
    case 3: ST(i) = ST(0); break;
    case 4: ST(i) = ST(0); w32_sti[(uint8_t)(fptop + i) & 7] = w32_sti[fptop & 7]; POP(1); break;
    case 7: ST(0) += ST(i); break;
    case 8: ST(i) += ST(0); POP(1); break;
    case 9: ST(0) -= ST(i); break;
    case 10: ST(i) -= ST(0); POP(1); break;
    case 11: ST(0) = ST(i) - ST(0); break;
    case 12: ST(i) = ST(0) - ST(i); POP(1); break;
    case 13: ST(0) *= ST(i); break;
    case 14: ST(i) *= ST(0); POP(1); break;
    case 15: ST(0) /= ST(i); break;
    case 16: ST(i) /= ST(0); POP(1); break;
    case 17: ST(0) = ST(i) / ST(0); break;
    case 18: ST(i) = ST(0) / ST(i); POP(1); break;
    case 19: case 22: cc(ST(0), ST(i)); break;
    case 20: case 23: cc(ST(0), ST(i)); POP(1); break;
    case 25: case 27: fl(ST(0), ST(i)); break;
    case 26: case 28: fl(ST(0), ST(i)); POP(1); break;
    case 42: t = ST(0); { uint8_t a = fptop & 7, b = (uint8_t)(fptop + i) & 7; int64_t v = w32_sti[a]; w32_sti[a] = w32_sti[b]; w32_sti[b] = v; }
             ST(0) = ST(i); ST(i) = t; break;
    case 101: ST(i) += ST(0); break;
    case 102: ST(i) *= ST(0); break;
    case 103: ST(i) -= ST(0); break;
    case 104: ST(i) = ST(0) - ST(i); break;
    case 105: ST(i) /= ST(0); break;
    case 106: ST(i) = ST(0) / ST(i); break;
    case 67: case 68: case 69: case 70: case 71: case 72: case 73: case 74: if (cond(k)) ST(0) = ST(i); break;
    default: break;
    }
}

I uint32_t w32_parity(uint32_t b) { b ^= b >> 4; return 0x9669u >> (b & 15) & 1; }

/* shift with the caller's own copies of the flags (scripts/flag_local.py): kind 0 shl, 1 shr, 2 sar; a count of 0 changes nothing */
I uint32_t w32_shift_l(uint32_t a, uint32_t c, uint32_t kind, uint32_t bits, uint8_t *cf_, uint8_t *pf_, uint8_t *zf_, uint8_t *sf_, uint8_t *of_) {
    if (!bits || bits > 32) bits = 32;
    uint32_t mask = bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u), r;
    a &= mask; c &= 31;
    if (!c) return a;
    if (kind == 0) {
        *cf_ = c <= bits ? (a >> (bits - c)) & 1u : 0; r = c >= bits ? 0 : (a << c) & mask;
        if (c == 1) *of_ = ((r >> (bits - 1)) & 1u) ^ *cf_;
    } else if (kind == 1) {
        *cf_ = c <= bits ? (a >> (c - 1)) & 1u : 0; r = c >= bits ? 0 : a >> c;
        if (c == 1) *of_ = (a >> (bits - 1)) & 1u;
    } else {
        int32_t sa = (int32_t)(a << (32 - bits)) >> (32 - bits);
        *cf_ = ((uint32_t)sa >> (c - 1)) & 1u; r = (uint32_t)(sa >> c);
        if (c == 1) *of_ = 0;
    }
    r &= mask; *zf_ = r == 0; *sf_ = (r >> (bits - 1)) & 1u; *pf_ = (uint8_t)w32_parity(r);
    return r;
}
