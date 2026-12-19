/* shlwapi.c - the path helpers the engine uses (ANSI and wide). */
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>

#include "w32.h"

uint32_t w32_w2u_buf(uint32_t wsrc, char *dst, uint32_t cap);
#define w32_w2u w32_w2u_buf
uint32_t w32_u2w_buf(const char *src, uint32_t wdst, uint32_t wcap);
void w32_path_w(uint32_t g, char *out, size_t cap);
void w32_path_a(uint32_t g, char *out, size_t cap);

/* collapse . and .. and duplicate separators, in place, both separators accepted */
static void canon(char *p) {
    char out[1024];
    int o = 0, i = 0;
    while (p[i]) {
        if ((p[i] == '\\' || p[i] == '/')) {
            if (o && out[o - 1] != '/') out[o++] = '/';
            i++;
            continue;
        }
        int seg = i;
        while (p[i] && p[i] != '\\' && p[i] != '/') i++;
        int n = i - seg;
        if (n == 1 && p[seg] == '.') continue;
        if (n == 2 && p[seg] == '.' && p[seg + 1] == '.') {
            while (o > 0 && out[o - 1] != '/') o--;
            if (o > 0) o--;
            continue;
        }
        if (o + n + 2 >= (int)sizeof out) break;
        memcpy(out + o, p + seg, (size_t)n);
        o += n;
        out[o++] = '/';
    }
    out[o] = 0;
    memcpy(p, out, (size_t)o + 1);
}

int32_t PathCanonicalizeA(int32_t dst, int32_t src) {
    char a[1024];
    w32_path_a((uint32_t)src, a, sizeof a);
    canon(a);
    for (char *q = a; *q; q++) if (*q == '/') *q = '\\';
    size_t n = strlen(a);
    memcpy((void *)(uintptr_t)dst, a, n + 1);
    return 1;
}
int32_t PathCanonicalizeW(int32_t dst, int32_t src) {
    char a[1024];
    w32_path_w((uint32_t)src, a, sizeof a);
    canon(a);
    for (char *q = a; *q; q++) if (*q == '/') *q = '\\';
    w32_u2w_buf(a, (uint32_t)dst, 512);
    return 1;
}
int32_t PathCombineW(int32_t dst, int32_t dir, int32_t file) {
    char a[1024], b[1024];
    if (dir) w32_w2u((uint32_t)dir, a, sizeof a); else a[0] = 0;
    if (file) w32_w2u((uint32_t)file, b, sizeof b); else b[0] = 0;
    if (a[0] && a[strlen(a) - 1] != '\\' && b[0] && b[0] != '\\') strncat(a, "\\", sizeof a - strlen(a) - 1);
    strncat(a, b, sizeof a - strlen(a) - 1);
    canon(a);
    for (char *q = a; *q; q++) if (*q == '/') *q = '\\';
    w32_u2w_buf(a, (uint32_t)dst, 512);
    return (int32_t)dst;
}
int32_t PathRemoveFileSpecW(int32_t p) {
    char a[1024];
    w32_w2u((uint32_t)p, a, sizeof a);
    char *s = strrchr(a, '\\');
    if (!s) s = strrchr(a, '/');
    if (s) *s = 0;
    w32_u2w_buf(a, (uint32_t)p, 512);
    return 1;
}
int32_t PathFindFileNameW(int32_t p) {
    char a[1024];
    w32_w2u((uint32_t)p, a, sizeof a);
    char *s = strrchr(a, '\\');
    if (!s) s = strrchr(a, '/');
    w32_u2w_buf(s ? s + 1 : a, (uint32_t)p, 512);
    return (int32_t)p;
}
int32_t PathAppendW(int32_t dst, int32_t more) { return PathCombineW(dst, dst, more); }
int32_t PathFileExistsA(int32_t p) {
    char a[1024];
    struct stat st;
    w32_path_a((uint32_t)p, a, sizeof a);
    return stat(a, &st) == 0;
}
