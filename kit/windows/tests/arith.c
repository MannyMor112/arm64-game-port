#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif
/* arith.c - differential semantics test: every check writes out[i]; the harness compares against the same
 * source built for x86-64 and run natively (qemu). Covers flags/carry chains, shifts, mul/div, cmp/setcc,
 * byte/word memory access, rep string ops, x87 float/double math, indirect calls and a jump table.
 * Build: clang --target=i686-pc-windows-msvc -O1 -mno-sse  (x87 path on purpose) */
EXPORT volatile int out[32];
EXPORT volatile double dout[4];
EXPORT volatile float fout[4];

static int addc(int a, int b) { return a + b; }

static int sum_to(int n) { int s = 0; for (int i = 0; i <= n; i++) s += i; return s; }

static int sw(int i) {
    switch (i) {
    case 0: return 11; case 1: return 22; case 2: return 33; case 3: return 44;
    case 4: return 55; case 5: return 66; default: return -1;
    }
}

static int (*fp)(int) = sw;

static int byte_ops(const unsigned char *p, int n) {
    int s = 0;
    for (int i = 0; i < n; i++) s = (s << 1) ^ p[i];
    return s & 0xFFFF;
}

static void copy_bytes(char *d, const char *s, int n) {
    for (int i = 0; i < n; i++) d[i] = s[i];
}

void _start(void) {
    unsigned int a = 0x12345678u, b = 0x9ABCDEF0u;
    out[0] = addc(7, 35);
    out[1] = sum_to(100);
    out[2] = sw(3);
    out[3] = fp(5);
    out[4] = (int)(a ^ b);
    out[5] = (int)(a & b);
    out[6] = (int)(a | 0x0F0F0F0Fu);
    out[7] = (int)(a << 5) ^ (int)(b >> 3);
    out[8] = (int)((unsigned)a >> 7);
    out[9] = (int)((int)a >> 7);           /* sar */
    out[10] = (int)(a / 37u);
    out[11] = (int)(a % 37u);
    out[12] = (int)((int)a / 37);
    out[13] = (int)((int)a % 37);
    out[14] = (int)((long long)a * 1234567 >> 13);
    out[15] = (a > b) ? 1 : 0;
    out[16] = (a < b) ? 1 : 0;
    out[17] = (a == 0x12345678u) ? 1 : 0;
    out[18] = (int)(a * 3u);
    out[19] = byte_ops((const unsigned char *)"the quick brown fox", 19);
    out[20] = (int)(unsigned char)a + (int)(unsigned char)(a >> 8) + (int)(unsigned short)(a >> 16);
    out[21] = (int)(-a);
    out[22] = (int)(~a);
    out[23] = sum_to(0) + sum_to(1) + sum_to(2);
    char buf[24];
    copy_bytes(buf, "abcdefghijklmnopqrstuvw", 24);
    out[24] = buf[0] + buf[23];
    out[25] = (int)((a & 0xFF) * (b & 0xFF));      /* byte imul */
    out[26] = (int)((short)a * (short)b);          /* 16-bit imul with sign extension */
    int x = 0;
    for (int i = 0; i < 8; i++) x = (x * 31 + i) ^ (x >> 3);
    out[27] = x;
    /* x87 / float math */
    double dd = 3.0;
    for (int i = 0; i < 6; i++) dd = dd * 1.5 + 0.25;
    dout[0] = dd;
    dout[1] = dd / 7.0;
    float ff = 2.5f;
    ff = ff * ff + 1.0f;
    fout[0] = ff;
    fout[1] = ff / 3.0f;
    out[28] = (int)(dd * 100.0);
    out[29] = (int)(ff * 100.0f);
    out[30] = sum_to(9) ^ out[19];
    out[31] = 0x5A5A5A5A;
    return;
}
