/* packed.c - MMX and SSE2 integer operations as vector code that is inlined into the lifted code (scripts/lifted_cc.sh). n is the width
 * in bytes, a constant at each call, so one of the two halves of each function folds away. The plain C versions in helpers32.c stay as the
 * reference: tests/packed_test.sh compares the two. Films and software mixers spend most of their time here (W95).
 * Compiled for ARM64 whatever the target is: only there clang passes __int128 the way the lifted IR does. So no target intrinsics. */
#include <stdint.h>
#include <string.h>
typedef __int128 i128;
#define F(nm) __attribute__((always_inline)) i128 cdi_n_##nm(i128 a, i128 b, uint32_t n)
#define VEC(T, B) typedef T __attribute__((vector_size(B)))
#define IN(B) V x, y; memcpy(&x, &a, B); memcpy(&y, &b, B)
#define OUT(v, B) do { __typeof__(v) o_ = (v); unsigned __int128 r_ = 0; _Static_assert(sizeof o_ == B, "width"); memcpy(&r_, &o_, B); return (i128)r_; } while (0)

/* lane by lane, same width */
#define OP(nm, T, EXPR) F(nm) { \
    if (n == 8) { VEC(T, 8) V; IN(8); OUT((V)(EXPR), 8); } \
    VEC(T, 16) V; IN(16); OUT((V)(EXPR), 16); }
#define MIN __builtin_elementwise_min
#define MAX __builtin_elementwise_max
OP(paddb, uint8_t, x + y)     OP(psubb, uint8_t, x - y)     OP(paddw, uint16_t, x + y)    OP(psubw, uint16_t, x - y)
OP(paddd, uint32_t, x + y)    OP(psubd, uint32_t, x - y)    OP(paddq, uint64_t, x + y)    OP(psubq, uint64_t, x - y)
OP(paddsb, int8_t, __builtin_elementwise_add_sat(x, y))     OP(psubsb, int8_t, __builtin_elementwise_sub_sat(x, y))
OP(paddsw, int16_t, __builtin_elementwise_add_sat(x, y))    OP(psubsw, int16_t, __builtin_elementwise_sub_sat(x, y))
OP(paddusb, uint8_t, __builtin_elementwise_add_sat(x, y))   OP(psubusb, uint8_t, __builtin_elementwise_sub_sat(x, y))
OP(paddusw, uint16_t, __builtin_elementwise_add_sat(x, y))  OP(psubusw, uint16_t, __builtin_elementwise_sub_sat(x, y))
OP(pmullw, uint16_t, x * y)   OP(pmuludq, uint64_t, (x & 0xffffffffu) * (y & 0xffffffffu))
OP(pminub, uint8_t, MIN(x, y))  OP(pmaxub, uint8_t, MAX(x, y))  OP(pminsw, int16_t, MIN(x, y))  OP(pmaxsw, int16_t, MAX(x, y))
OP(pcmpeqb, uint8_t, x == y)  OP(pcmpgtb, int8_t, x > y)    OP(pcmpeqw, uint16_t, x == y) OP(pcmpgtw, int16_t, x > y)
OP(pcmpeqd, uint32_t, x == y) OP(pcmpgtd, int32_t, x > y)

/* through lanes of twice the width */
#define WIDE(nm, T, D, EXPR) F(nm) { \
    if (n == 8) { VEC(T, 8) V; VEC(D, 16) W; IN(8); W p = __builtin_convertvector(x, W), q = __builtin_convertvector(y, W); OUT(__builtin_convertvector(EXPR, V), 8); } \
    VEC(T, 16) V; VEC(D, 32) W; IN(16); W p = __builtin_convertvector(x, W), q = __builtin_convertvector(y, W); OUT(__builtin_convertvector(EXPR, V), 16); }
WIDE(pmulhw, int16_t, int32_t, (p * q) >> 16)            WIDE(pmulhuw, uint16_t, uint32_t, (p * q) >> 16)
WIDE(pavgb, uint8_t, uint16_t, (p + q + 1) >> 1)         WIDE(pavgw, uint16_t, uint32_t, (p + q + 1) >> 1)
F(pmaddwd) {
    if (n == 8) {
        VEC(int16_t, 8) V; VEC(int32_t, 16) W; VEC(uint32_t, 16) U; VEC(uint32_t, 8) H; IN(8);
        U p = (U)(__builtin_convertvector(x, W) * __builtin_convertvector(y, W));
        H e = __builtin_shufflevector(p, p, 0, 2), o = __builtin_shufflevector(p, p, 1, 3); OUT(e + o, 8);
    }
    VEC(int16_t, 16) V; VEC(int32_t, 32) W; VEC(uint32_t, 32) U; VEC(uint32_t, 16) H; IN(16);
    U p = (U)(__builtin_convertvector(x, W) * __builtin_convertvector(y, W));
    H e = __builtin_shufflevector(p, p, 0, 2, 4, 6), o = __builtin_shufflevector(p, p, 1, 3, 5, 7); OUT(e + o, 16);
}
/* shifts: the count is the low 64 bits of the second operand or the immediate; a count beyond the lane gives zeros or copies of the sign */
#define SHIFT(nm, T, BITS, EXPR, OVER) F(nm) { \
    uint64_t m = (uint64_t)b; int over = m >= BITS; T c = over ? BITS - 1 : (T)m; \
    if (n == 8) { VEC(T, 8) V; V x; memcpy(&x, &a, 8); OUT(over ? (V)(OVER) : (V)(EXPR), 8); } \
    VEC(T, 16) V; V x; memcpy(&x, &a, 16); OUT(over ? (V)(OVER) : (V)(EXPR), 16); }
SHIFT(psllw, uint16_t, 16, x << c, x ^ x)  SHIFT(psrlw, uint16_t, 16, x >> c, x ^ x)  SHIFT(psraw, int16_t, 16, x >> c, x >> c)
SHIFT(pslld, uint32_t, 32, x << c, x ^ x)  SHIFT(psrld, uint32_t, 32, x >> c, x ^ x)  SHIFT(psrad, int32_t, 32, x >> c, x >> c)
SHIFT(psllq, uint64_t, 64, x << c, x ^ x)  SHIFT(psrlq, uint64_t, 64, x >> c, x ^ x)
/* interleave the low or high halves */
#define SH(v, w, l) SH_(v, w, UN l)
#define UN(...) __VA_ARGS__
#define SH_(v, w, ...) __builtin_shufflevector(v, w, __VA_ARGS__)
#define UNPCK(nm, T, L8, L16) F(nm) { \
    if (n == 8) { VEC(T, 8) V; IN(8); OUT(SH(x, y, L8), 8); } \
    VEC(T, 16) V; IN(16); OUT(SH(x, y, L16), 16); }
UNPCK(punpcklbw, uint8_t, (0, 8, 1, 9, 2, 10, 3, 11), (0, 16, 1, 17, 2, 18, 3, 19, 4, 20, 5, 21, 6, 22, 7, 23))
UNPCK(punpckhbw, uint8_t, (4, 12, 5, 13, 6, 14, 7, 15), (8, 24, 9, 25, 10, 26, 11, 27, 12, 28, 13, 29, 14, 30, 15, 31))
UNPCK(punpcklwd, uint16_t, (0, 4, 1, 5), (0, 8, 1, 9, 2, 10, 3, 11))
UNPCK(punpckhwd, uint16_t, (2, 6, 3, 7), (4, 12, 5, 13, 6, 14, 7, 15))
UNPCK(punpckldq, uint32_t, (0, 2), (0, 4, 1, 5))
UNPCK(punpckhdq, uint32_t, (1, 3), (2, 6, 3, 7))
/* narrow both operands with saturation */
#define PACK(nm, S, D, LO, HI, L8, L16) F(nm) { \
    if (n == 8) { VEC(S, 8) V; VEC(D, 4) H; IN(8); V lo = (V){} + (S)LO, hi = (V){} + (S)HI; \
        H p = __builtin_convertvector(MIN(MAX(x, lo), hi), H), q = __builtin_convertvector(MIN(MAX(y, lo), hi), H); OUT(SH(p, q, L8), 8); } \
    VEC(S, 16) V; VEC(D, 8) H; IN(16); V lo = (V){} + (S)LO, hi = (V){} + (S)HI; \
    H p = __builtin_convertvector(MIN(MAX(x, lo), hi), H), q = __builtin_convertvector(MIN(MAX(y, lo), hi), H); OUT(SH(p, q, L16), 16); }
PACK(packsswb, int16_t, int8_t, -128, 127, (0, 1, 2, 3, 4, 5, 6, 7), (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15))
PACK(packuswb, int16_t, uint8_t, 0, 255, (0, 1, 2, 3, 4, 5, 6, 7), (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15))
PACK(packssdw, int32_t, int16_t, -32768, 32767, (0, 1, 2, 3), (0, 1, 2, 3, 4, 5, 6, 7))
/* whole registers */
#define BITS(nm, EXPR) __attribute__((always_inline)) i128 cdi_##nm(i128 a, i128 b) { return EXPR; }
BITS(pand, a & b)  BITS(pandn, ~a & b)  BITS(por, a | b)  BITS(pxor, a ^ b)  BITS(andps, a & b)  BITS(andnps, ~a & b)  BITS(orps, a | b)  BITS(xorps, a ^ b)
