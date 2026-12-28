/* crt_more.c - more MSVC runtime functions (run 12, MSVCR90): bodies for the names in gen_crt.py. */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "w32.h"
#define S(a) ((char *)(uintptr_t)(uint32_t)(a))
uint32_t w32_w2u_buf(uint32_t wsrc, char *dst, uint32_t dstcap);

uint32_t w32_crt_cell(int i) {                 /* _fmode, _commode: zeroed guest words */
    static uint32_t g;
    if (!g) { g = w32_guest_alloc(16); memset(S(g), 0, 16); }
    return g + 4u * (uint32_t)i;
}
int32_t w32_ltoa(int32_t v, uint32_t buf, int32_t radix) {
    char t[40]; int n = 0; char *o = S(buf);
    uint32_t u = v < 0 && radix == 10 ? 0u - (uint32_t)v : (uint32_t)v;
    if (radix < 2 || radix > 36) { *o = 0; return (int32_t)buf; }
    do t[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[u % (uint32_t)radix]; while (u /= (uint32_t)radix);
    if (v < 0 && radix == 10) *o++ = '-';
    while (n) *o++ = t[--n];
    *o = 0; return (int32_t)buf;
}
int32_t w32_makepath(uint32_t out, uint32_t drive, uint32_t dir, uint32_t name, uint32_t ext) {
    char t[520]; int n = 0; t[0] = 0;
    if (drive && *S(drive)) n = snprintf(t, 4, "%c:", *S(drive));
    if (dir && *S(dir)) { n += snprintf(t + n, 256, "%s", S(dir)); n = (int)strlen(t); if (t[n - 1] != '\\' && t[n - 1] != '/') { t[n++] = '\\'; t[n] = 0; } }
    if (name) { snprintf(t + n, 128, "%s", S(name)); n = (int)strlen(t); }
    if (ext && *S(ext)) snprintf(t + n, 64, "%s%s", *S(ext) == '.' ? "" : ".", S(ext));
    strcpy(S(out), t); return 0;
}
int32_t w32_strcase(uint32_t s, int up) { for (char *p = S(s); *p; p++) *p = (char)(up ? toupper((unsigned char)*p) : tolower((unsigned char)*p)); return (int32_t)s; }
int32_t w32_strrev(uint32_t s) {
    char *a = S(s), *b = a + strlen(a);
    while (a < --b) { char c = *a; *a++ = *b; *b = c; }
    return (int32_t)s;
}
int32_t w32_strftime(uint32_t out, uint32_t cap, uint32_t fmt, uint32_t gtm) {      /* the first nine ints of struct tm agree */
    struct tm t; memset(&t, 0, sizeof t); memcpy(&t, S(gtm), 36);
    char f[256]; int n = 0;
    for (const char *p = S(fmt); *p && n < 253; p++) { f[n++] = *p; if (*p == '%' && p[1] == '#') p++; }      /* '#' is a Microsoft flag */
    f[n] = 0; return (int32_t)strftime(S(out), cap, f, &t);
}
int32_t w32_tmpnam(uint32_t out) {
    static uint32_t g; static unsigned k;
    if (!out) { if (!g) g = w32_guest_alloc(32); out = g; }
    snprintf(S(out), 20, "\\s%x.", 0x1000u + k++); return (int32_t)out;
}
/* wide printf: the format goes through the ANSI formatter with the meaning of %s and %S exchanged */
int32_t w32_vsnwprintf(uint32_t out, uint32_t cap, uint32_t fmt, uint32_t ap) {
    char f[1024], w[1100], r[4096]; int n = 0;
    w32_w2u_buf(fmt, f, sizeof f);
    for (const char *p = f; *p && n < 1090; p++) {
        w[n++] = *p; if (*p != '%') continue;
        if (p[1] == '%') { w[n++] = *++p; continue; }
        while (p[1] && strchr("-+ #0123456789.*", p[1]) && n < 1085) w[n++] = *++p;
        if (p[1] == 'h' && (p[2] == 's' || p[2] == 'c')) { w[n++] = p[2]; p += 2; }
        else if (p[1] == 's' || p[1] == 'c') { w[n++] = 'l'; w[n++] = *++p; }
        else if (p[1] == 'S' || p[1] == 'C') { w[n++] = (char)tolower(*++p); }
    }
    w[n] = 0;
    n = w32_vformat(r, sizeof r, w, ap);
    if (n < 0) return -1;
    uint16_t *o = (uint16_t *)(uintptr_t)out; uint32_t i = 0;
    for (; i < cap && i < (uint32_t)n && i < sizeof r - 1; i++) o[i] = (unsigned char)r[i];
    if (i < cap) { o[i] = 0; return n; }
    return (uint32_t)n == cap ? n : -1;
}
