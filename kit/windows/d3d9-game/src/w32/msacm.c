/* msacm.c - Audio Compression Manager: MS-ADPCM (format tag 2) to 16-bit PCM, the only codec games of 2000-2005 ask Windows for. */
#include <stdlib.h>
#include <string.h>
#include "../w32.h"
#define P32(a) (*(uint32_t *)(uintptr_t)(uint32_t)(a))
#define P16(a) (*(uint16_t *)(uintptr_t)(uint32_t)(a))
enum { ACMERR_NOTPOSSIBLE = 512, MMSYSERR_INVALHANDLE = 5, MMSYSERR_INVALPARAM = 11 };
typedef struct { int used, ch, align, spb, nco; int16_t co[32][2]; } Stream;
static Stream st[64];
#define BASE 0x41434d00u
static Stream *of(int32_t h) { uint32_t i = (uint32_t)h - BASE; return i < 64 && st[i].used ? &st[i] : NULL; }

/* decode one block of n bytes; returns the PCM frames written (at most `room`) */
int w32_msadpcm_block(const uint8_t *p, int n, int ch, int spb, const int16_t (*co)[2], int nco, int16_t *out, int room) {
    static const int adapt[16] = {230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230};
    int c1[2], c2[2], d[2], s1[2], s2[2];
    if (n < 7 * ch || room < 2) return 0;
    for (int c = 0; c < ch; c++) {
        int k = p[c]; if (k >= nco) k = 0;
        c1[c] = co[k][0]; c2[c] = co[k][1];
        d[c] = (int16_t)(p[ch + 2 * c] | p[ch + 2 * c + 1] << 8);
        s1[c] = (int16_t)(p[3 * ch + 2 * c] | p[3 * ch + 2 * c + 1] << 8);
        s2[c] = (int16_t)(p[5 * ch + 2 * c] | p[5 * ch + 2 * c + 1] << 8);
        out[c] = (int16_t)s2[c]; out[ch + c] = (int16_t)s1[c];
    }
    int fr = 2 + (n - 7 * ch) * 2 / ch; if (fr > spb) fr = spb; if (fr > room) fr = room;
    p += 7 * ch;
    for (int i = 0, total = (fr - 2) * ch; i < total; i++) {
        int c = ch == 2 ? i & 1 : 0, nib = i & 1 ? p[i >> 1] & 15 : p[i >> 1] >> 4, sn = nib > 7 ? nib - 16 : nib;
        int v = ((s1[c] * c1[c] + s2[c] * c2[c]) >> 8) + sn * d[c];     /* arithmetic shift, not a division */
        v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        out[2 * ch + i] = (int16_t)v; s2[c] = s1[c]; s1[c] = v;
        d[c] = adapt[nib] * d[c] >> 8; if (d[c] < 16) d[c] = 16;
    }
    return fr;
}
static int supported(int32_t src) { return src && P16(src) == 2 && (P16(src + 2) == 1 || P16(src + 2) == 2) && P16(src + 14) == 4 && P16(src + 12) >= 7 * P16(src + 2); }

int32_t acmFormatSuggest(int32_t had, int32_t src, int32_t dst, int32_t cb, int32_t flags) {
    (void)had;
    if (!supported(src) || !dst || cb < 16) return ACMERR_NOTPOSSIBLE;
    if ((flags & 0x10000 && P16(dst) != 1) || (flags & 0x20000 && P16(dst + 2) != P16(src + 2)) || (flags & 0x40000 && P32(dst + 4) != P32(src + 4)) ||
        (flags & 0x80000 && P16(dst + 14) != 16)) return ACMERR_NOTPOSSIBLE;
    uint32_t ch = P16(src + 2), r = P32(src + 4);
    P16(dst) = 1; P16(dst + 2) = (uint16_t)ch; P32(dst + 4) = r; P32(dst + 8) = r * ch * 2; P16(dst + 12) = (uint16_t)(ch * 2); P16(dst + 14) = 16;
    if (cb >= 18) P16(dst + 16) = 0;
    return 0;
}
int32_t acmStreamOpen(int32_t out, int32_t had, int32_t src, int32_t dst, int32_t filt, int32_t cb, int32_t inst, int32_t flags) {
    (void)had; (void)filt; (void)cb; (void)inst;
    if (out) P32(out) = 0;
    if (!supported(src) || !dst || P16(dst) != 1 || P16(dst + 14) != 16 || P16(dst + 2) != P16(src + 2) || P32(dst + 4) != P32(src + 4)) {
        w32_log("acmStreamOpen: format tag %#x to %#x not supported", src ? P16(src) : 0, dst ? P16(dst) : 0); return ACMERR_NOTPOSSIBLE; }
    if (flags & 1) return 0;                        /* query only */
    if (!out) return MMSYSERR_INVALPARAM;
    static const int16_t std[7][2] = {{256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232}};
    for (int i = 0; i < 64; i++) if (!__atomic_exchange_n(&st[i].used, 1, __ATOMIC_ACQ_REL)) {
        Stream *s = &st[i]; s->ch = P16(src + 2); s->align = P16(src + 12);
        int full = (s->align - 7 * s->ch) * 2 / s->ch + 2, ext = P16(src + 16);
        s->spb = ext >= 4 && P16(src + 18) >= 2 && P16(src + 18) <= full ? P16(src + 18) : full;
        s->nco = ext >= 4 ? P16(src + 20) : 0;
        if (s->nco < 1 || s->nco > 32 || ext < 4 + 4 * s->nco) { s->nco = 7; memcpy(s->co, std, sizeof std); }
        else memcpy(s->co, (void *)(uintptr_t)(uint32_t)(src + 22), (size_t)s->nco * 4);
        P32(out) = BASE + (uint32_t)i; return 0;
    }
    return 7;                                       /* MMSYSERR_NOMEM */
}
int32_t acmStreamClose(int32_t h, int32_t fl) { (void)fl; Stream *s = of(h); if (!s) return MMSYSERR_INVALHANDLE; __atomic_store_n(&s->used, 0, __ATOMIC_RELEASE); return 0; }
int32_t acmStreamSize(int32_t h, int32_t in, int32_t out, int32_t fl) {
    Stream *s = of(h); if (!s) return MMSYSERR_INVALHANDLE; if (!out) return MMSYSERR_INVALPARAM;
    uint32_t bs = (uint32_t)s->spb * (uint32_t)s->ch * 2, n = (uint32_t)in;
    uint32_t r = (fl & 15) == 0 ? (n + (uint32_t)s->align - 1) / (uint32_t)s->align * bs : n / bs * (uint32_t)s->align;
    P32(out) = r; return r ? 0 : ACMERR_NOTPOSSIBLE;
}
int32_t acmStreamPrepareHeader(int32_t h, int32_t hdr, int32_t fl) { (void)fl; if (!of(h)) return MMSYSERR_INVALHANDLE; P32(hdr + 4) |= 0x20000; return 0; }
int32_t acmStreamUnprepareHeader(int32_t h, int32_t hdr, int32_t fl) { (void)fl; if (!of(h)) return MMSYSERR_INVALHANDLE; P32(hdr + 4) &= ~0x20000u; return 0; }
int32_t acmStreamConvert(int32_t h, int32_t hdr, int32_t fl) {
    Stream *s = of(h); if (!s) return MMSYSERR_INVALHANDLE;
    const uint8_t *src = (void *)(uintptr_t)P32(hdr + 12); int16_t *dst = (void *)(uintptr_t)P32(hdr + 28);
    uint32_t n = P32(hdr + 16), room = P32(hdr + 32) / (2u * (uint32_t)s->ch), used = 0, fr = 0;
    while (used < n) {
        uint32_t b = n - used; if (b > (uint32_t)s->align) b = (uint32_t)s->align;
        if (b < (uint32_t)s->align && (fl & 4)) break;              /* BLOCKALIGN: whole blocks only, the rest comes again */
        if (b == (uint32_t)s->align && room - fr < (uint32_t)s->spb && fr) break;
        int k = w32_msadpcm_block(src + used, (int)b, s->ch, s->spb, (const int16_t (*)[2])s->co, s->nco, dst + fr * (uint32_t)s->ch, (int)(room - fr));
        used += b; if (!k) break; fr += (uint32_t)k;
    }
    P32(hdr + 20) = used; P32(hdr + 36) = fr * 2u * (uint32_t)s->ch; P32(hdr + 4) |= 0x10000;
    return 0;
}
