/* util32.c - shared helpers for the Win32 shims: guest<->host strings, paths, handle tables, logging. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "w32.h"

extern volatile uint32_t eax, esp, ebp, edi, esi, ecx, edx, ebx;
extern unsigned char __tls_arena[];

static char game_dir[1024] = ".";

void w32_set_gamedir(const char *d) { snprintf(game_dir, sizeof game_dir, "%s", d); }

const char *w32_gamedir(void) { return game_dir; }

/* ---- wide strings: UTF-16LE in guest memory -> UTF-8 in host memory (replace invalid with '?') ---- */
static uint32_t rd16(uint32_t addr) { return *(const uint16_t *)(uintptr_t)addr; }

uint32_t w32_w2u_buf(uint32_t wsrc, char *dst, uint32_t dstcap) {
    uint32_t i = 0;
    if (!wsrc) { if (dstcap) dst[0] = 0; return 0; }
    for (; dstcap && i + 1 < dstcap; i++) {
        uint32_t ch = rd16(wsrc + 2 * i);
        if (ch == 0) break;
        /* BMP only; surrogate pairs become '?' */
        if (ch < 0x80) dst[i] = (char)ch;
        else if (ch < 0x800) { dst[i] = (char)(0xC0 | (ch >> 6));
            if (i + 2 < dstcap) { dst[++i] = (char)(0x80 | (ch & 0x3F)); } }
        else { dst[i] = (char)(0xE0 | (ch >> 12));
            if (i + 3 < dstcap) { dst[++i] = (char)(0x80 | ((ch >> 6) & 0x3F));
                                  dst[++i] = (char)(0x80 | (ch & 0x3F)); } }
    }
    if (dstcap) dst[i < dstcap ? i : dstcap - 1] = 0;
    return i;
}

uint32_t w32_u2w_buf(const char *src, uint32_t wdst, uint32_t wcap) {
    uint32_t i = 0, o = 0;
    while (src[i] && o + 1 < wcap) {
        unsigned char c = (unsigned char)src[i];
        uint32_t cp;
        if (c < 0x80) { cp = c; i++; }
        else if ((c & 0xE0) == 0xC0 && src[i + 1]) { cp = ((c & 0x1F) << 6) | (src[i + 1] & 0x3F); i += 2; }
        else if ((c & 0xF0) == 0xE0 && src[i + 1] && src[i + 2]) {
            cp = ((c & 0x0F) << 12) | ((src[i + 1] & 0x3F) << 6) | (src[i + 2] & 0x3F); i += 3; }
        else { cp = '?'; i++; }
        *(uint16_t *)(uintptr_t)(wdst + 2 * o++) = (uint16_t)cp;
    }
    if (wcap) *(uint16_t *)(uintptr_t)(wdst + 2 * o) = 0;
    return o;
}

/* guest ANSI string -> host buffer */
void w32_a2u(uint32_t asrc, char *dst, size_t cap) {
    if (!asrc) { if (cap) dst[0] = 0; return; }
    snprintf(dst, cap, "%s", (const char *)(uintptr_t)asrc);
}

/* guest path (ANSI or wide) -> host path relative to the game dir; accepts either separator */
void w32_path_a(uint32_t gpath, char *out, size_t cap) {
    char tmp[1024];
    w32_a2u(gpath, tmp, sizeof tmp);
    for (char *p = tmp; *p; p++) if (*p == '\\') *p = '/';
    if (tmp[0] == '/' && tmp[1] && tmp[2] == ':' && (tmp[1] >= 'A' && tmp[1] <= 'Z'))
        snprintf(out, cap, "%s", tmp);              /* absolute drive path: keep as-is */
    else if (tmp[0] == '/')
        snprintf(out, cap, "%s", tmp);
    else
        snprintf(out, cap, "%s/%s", game_dir, tmp);
}

void w32_path_w(uint32_t gpath, char *out, size_t cap) {
    char tmp[1024];
    w32_w2u_buf(gpath, tmp, sizeof tmp);
    for (char *p = tmp; *p; p++) if (*p == '\\') *p = '/';
    if (tmp[0] == '/')
        snprintf(out, cap, "%s", tmp);
    else
        snprintf(out, cap, "%s/%s", game_dir, tmp);
}

/* ---- handle table: guest handle values are indices + 0x100 ---- */
#define HT_MAX 512
static void *ht_obj[HT_MAX];
static int ht_kind[HT_MAX];
static int ht_next = 0x100;

int w32_ht_add(void *obj, int kind) {
    for (int i = 0; i < HT_MAX; i++) {
        if (!ht_obj[i]) {
            ht_obj[i] = obj;
            ht_kind[i] = kind;
            return i + 0x100;
        }
    }
    w32_fatal("handle table full");
}

void *w32_ht_get(uint32_t h) {
    int i = (int)h - 0x100;
    if (i < 0 || i >= HT_MAX) return NULL;
    return ht_obj[i];
}

int w32_ht_kind(uint32_t h) {
    int i = (int)h - 0x100;
    if (i < 0 || i >= HT_MAX) return 0;
    return ht_kind[i];
}

void w32_ht_del(uint32_t h) {
    int i = (int)h - 0x100;
    if (i >= 0 && i < HT_MAX) { ht_obj[i] = NULL; ht_kind[i] = 0; }
}

/* guest memory helpers */
uint32_t w32_cstr_len(uint32_t a) { return a ? (uint32_t)strlen((const char *)(uintptr_t)a) : 0; }

uint32_t w32_dup_guest(const char *s) {
    uint32_t n = (uint32_t)strlen(s) + 1;
    uint32_t p = w32_guest_alloc(n);
    memcpy((void *)(uintptr_t)p, s, n);
    return p;
}
