/* util32.c - shared helpers for the Win32 shims: guest<->host strings, paths, handle tables, logging. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <dirent.h>
#include <pthread.h>

#include "w32.h"

extern __thread volatile uint32_t eax, esp, ebp, edi, esi, ecx, edx, ebx;
extern __thread unsigned char __tls_arena[];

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

/* Windows file lookups are case-insensitive; resolve each existing component with readdir on a miss. */
static void ci_resolve(char *path) {
    if (!path[0] || access(path, F_OK) == 0) return;
    char out[1024];
    size_t o = 0;
    const char *p = path;
    if (*p == '/') { out[o++] = '/'; p++; }
    while (*p) {
        const char *slash = strchr(p, '/');
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if (len == 0) { p++; continue; }
        if (len > 200) len = 200;
        char comp[256];
        memcpy(comp, p, len); comp[len] = 0;
        size_t before = o;
        if (o && out[o - 1] != '/') out[o++] = '/';
        if (o + len >= sizeof out) break;
        memcpy(out + o, comp, len); out[o + len] = 0;
        if (access(out, F_OK) != 0) {
            /* scan the parent directory for a case-insensitive match */
            char parent[1024];
            size_t pl = before ? before : (out[0] == '/' ? 1 : 0);
            memcpy(parent, out, pl); parent[pl] = 0;
            DIR *d = opendir(parent[0] ? parent : ".");
            struct dirent *de;
            while (d && (de = readdir(d))) {
                if ((de->d_type == DT_DIR || de->d_type == DT_REG || de->d_type == DT_LNK || de->d_type == DT_UNKNOWN)
                    && !strcasecmp(de->d_name, comp)) {
                    snprintf(out + o, sizeof out - o, "%s", de->d_name);
                    break;
                }
            }
            if (d) closedir(d);
        }
        o += strlen(out + o);
        p += len;
        while (*p == '/') p++;
        if (*p) { out[o++] = '/'; out[o] = 0; }
    }
    if (o) snprintf(path, 1024, "%s", out);
}

/* guest path (ANSI or wide) -> host path relative to the game dir; accepts either separator */
static void win_to_host(char *tmp, char *out, size_t cap) {
    const char *p = tmp;
    const char *gd = game_dir;
    while (*gd == '/') gd++;          /* game_dir without leading slash, e.g. "data/game" */
    if (p[0] && p[1] == ':' && (p[2] == '/' || p[2] == 0)) {
        int had_slash = (p[2] == '/');
        p += had_slash ? 3 : 2;
        const size_t gn = sizeof W32_GAME_DIR - 1;
        if (!strncasecmp(p, W32_GAME_DIR, gn) && (p[gn] == '/' || p[gn] == 0)) p += p[gn] ? gn + 1 : gn;   /* the fixed install folder */
        else if (*gd && (!strncasecmp(p, gd, strlen(gd)) && (p[strlen(gd)] == '/' || p[strlen(gd)] == 0))) {
            /* "C:\\dir\\..." -> host absolute "/dir/..." */
            snprintf(out, cap, "/%s", p);
            return;
        }
        snprintf(out, cap, "%s/%s", game_dir, p);
    } else if (tmp[0] == '/') {
        snprintf(out, cap, "%s", tmp);
    } else if (*gd && !strncmp(tmp, gd, strlen(gd)) && (tmp[strlen(gd)] == '/' || tmp[strlen(gd)] == 0)) {
        /* relative guest path that already starts with the host game dir ("data/game/...") */
        snprintf(out, cap, "/%s", tmp);
    } else {
        snprintf(out, cap, "%s/%s", game_dir, tmp);
    }
}

void w32_path_a(uint32_t gpath, char *out, size_t cap) {
    char tmp[1024];
    w32_a2u(gpath, tmp, sizeof tmp);
    for (char *p = tmp; *p; p++) if (*p == '\\') *p = '/';
    win_to_host(tmp, out, cap);
    if (cap >= 1024) ci_resolve(out);
    else { char r[1024]; snprintf(r, sizeof r, "%s", out); ci_resolve(r); snprintf(out, cap, "%s", r); }
}

void w32_path_w(uint32_t gpath, char *out, size_t cap) {
    char tmp[1024];
    w32_w2u_buf(gpath, tmp, sizeof tmp);
    for (char *p = tmp; *p; p++) if (*p == '\\') *p = '/';
    win_to_host(tmp, out, cap);
    if (cap >= 1024) ci_resolve(out);
    else { char r[1024]; snprintf(r, sizeof r, "%s", out); ci_resolve(r); snprintf(out, cap, "%s", r); }
}

/* ---- handle table: guest handle values are indices + 0x100 ---- */
#define HT_MAX 512
static void *ht_obj[HT_MAX];
static int ht_kind[HT_MAX];
static int ht_next = 0x100;

static pthread_mutex_t ht_lock = PTHREAD_MUTEX_INITIALIZER;

int w32_ht_add(void *obj, int kind) {
    pthread_mutex_lock(&ht_lock);
    for (int i = 0; i < HT_MAX; i++) {
        if (!ht_obj[i]) {
            ht_obj[i] = obj;
            ht_kind[i] = kind;
            pthread_mutex_unlock(&ht_lock);
            return i + 0x100;
        }
    }
    pthread_mutex_unlock(&ht_lock);
    w32_fatal("handle table full");
}

void *w32_ht_get(uint32_t h) {
    int i = (int)h - 0x100;
    if (i < 0 || i >= HT_MAX) return NULL;
    pthread_mutex_lock(&ht_lock);
    void *o = ht_obj[i];
    pthread_mutex_unlock(&ht_lock);
    return o;
}

int w32_ht_kind(uint32_t h) {
    int i = (int)h - 0x100;
    if (i < 0 || i >= HT_MAX) return 0;
    pthread_mutex_lock(&ht_lock);
    int k = ht_kind[i];
    pthread_mutex_unlock(&ht_lock);
    return k;
}

void w32_ht_del(uint32_t h) {
    int i = (int)h - 0x100;
    if (i >= 0 && i < HT_MAX) {
        pthread_mutex_lock(&ht_lock);
        ht_obj[i] = NULL; ht_kind[i] = 0;
        pthread_mutex_unlock(&ht_lock);
    }
}

/* guest memory helpers */
uint32_t w32_cstr_len(uint32_t a) { return a ? (uint32_t)strlen((const char *)(uintptr_t)a) : 0; }

uint32_t w32_dup_guest(const char *s) {
    uint32_t n = (uint32_t)strlen(s) + 1;
    uint32_t p = w32_guest_alloc(n);
    memcpy((void *)(uintptr_t)p, s, n);
    return p;
}
