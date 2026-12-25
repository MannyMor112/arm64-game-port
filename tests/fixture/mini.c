/* Test program for the lift pipeline (tests/run_e2e.py). Written for this repository, MIT.
 * Built twice: for x86-64 (then lifted back to ARM64) and natively as the reference. Every t_* takes two u64 and returns
 * one; the comment names the defect classes (references/bugs/) the case would catch. */
typedef unsigned long long u64; typedef long long i64; typedef unsigned u32; typedef int i32; typedef signed char i8;
#define X __attribute__((visibility("default"), noinline))
#define N __attribute__((noinline))

static u64 state = 7;
static u64 buf[8];
static const i8 bytes[] = {-1, 2, -128, 127, 0, 55, -7, 1};

X u64 t_div(u64 a, u64 b) {                                 /* L25: signed 32/64-bit division, negative divisor */
    i32 x = (i32)a, y = (i32)b | 1; i64 p = (i64)a >> 1, q = (i64)b | 1;
    return (u64)(p / q) * 31 + (u64)(p % q) + (u32)((x >> 1) / y) * 7ull + (u32)((x >> 1) % y);
}
X u64 t_sext(u64 a, u64 b) {                                /* L17: movsx to 32 bits must clear the upper half */
    u64 r, w; const i8 *p = &bytes[a & 7];
#ifdef __x86_64__                                           /* spelled out: a compiler would pick movsbq here */
    __asm__("movsbl (%1), %k0" : "=r"(r) : "r"(p)); __asm__("movswl %w1, %k0" : "=r"(w) : "r"(b));
#else
    r = (u32)(i32)*p; w = (u32)(i32)(short)b;
#endif
    return r + (w << 3);
}
X u64 t_switch(u64 a, u64 b) {                              /* L12, L35: position-independent jump table */
    switch (a % 11) {
    case 0: return b + 3;       case 1: return b * 5;       case 2: return b ^ 0x55;    case 3: return b >> 3;
    case 4: return ~b;          case 5: return b << 7;      case 6: return state + b;   case 7: return b - 99;
    case 9: return b | 0xf0f0;  default: return b % 1000;
    }
}
N static u64 f_add(u64 a, u64 b) { return a + b * 3; }
N static u64 f_mix(u64 a, u64 b) { return (a ^ b) * 0x9E3779B97F4A7C15ull; }
N static u64 f_shr(u64 a, u64 b) { return a >> (b & 63); }
static u64 (*const volatile table[])(u64, u64) = {f_add, f_mix, f_shr, t_switch};     /* also: RELATIVE relocations */
X u64 t_indirect(u64 a, u64 b) { return table[a & 3](b, a) + 1; }                     /* L10: call through the resolver */
X u64 t_tailind(u64 a, u64 b) { return table[b & 3](a, b); }                          /* L11: indirect tail jump */
N static u64 many(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h) { return a + 2*b + 3*c + 4*d + 5*e + 6*f + 7*g + 8*h; }
X u64 t_stack(u64 a, u64 b) { return many(a, b, a ^ b, a + 1, b + 2, a * b, a - b, b >> 1); }   /* L1, L6: stack arguments */
#ifdef __x86_64__                                           /* in assembly: clang turns this shape into a call */
u64 many2(u64, u64, u64, u64, u64, u64, u64, u64) __attribute__((visibility("hidden")));
__asm__(".text\n.type many2,@function\nmany2:\n.cfi_startproc\ntestq %rsi,%rsi\nje many\nincq %rdi\njmp many\n.cfi_endproc\n.size many2,.-many2\n");
#else
N static u64 many2(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h) { return many(a + (b != 0), b, c, d, e, f, g, h); }
#endif
X u64 t_tail(u64 a, u64 b) { return many2(b, a, 3, 4, 5, 6, a + b, a ^ b) + 1; }      /* L3, L4: jmp and jcc to a function, stack arguments passed on */
X u64 t_rec(u64 a, u64 b) { a %= 18; return a < 2 ? a + (b & 1) : t_rec(a - 1, b) + t_rec(a - 2, b); }
X u64 t_copy(u64 a, u64 b) {                                /* L24: rsi after rep movs */
    u64 src[8]; for (int i = 0; i < 8; i++) src[i] = a * (u64)(i + 1) + b;
    const u64 *s = src; u64 *d = buf; u64 n = 8;
#ifdef __x86_64__
    __asm__ volatile("rep movsq" : "+S"(s), "+D"(d), "+c"(n) : : "memory");
#else
    while (n) { *d++ = *s++; n--; }
#endif
    return (u64)(s - src) * 1000 + (u64)(d - buf) + buf[3] + buf[7];
}
X u64 t_flags(u64 a, u64 b) {                               /* signed/unsigned compares, carries */
    u64 lo = a + b, c = lo < a; i64 x = (i64)a, y = (i64)b;
    return c + (x < y) * 2ull + (x <= -y) * 4ull + (a > b) * 8ull + ((i32)a < (i32)b) * 16ull + ((i8)a >= (i8)b) * 32ull;
}
X u64 t_mul(u64 a, u64 b) { unsigned __int128 p = (unsigned __int128)a * b; return (u64)(p >> 64) ^ (u64)p; }
X u64 t_state(u64 a, u64 b) { state = state * 6364136223846793005ull + (a ^ b); return state; }
