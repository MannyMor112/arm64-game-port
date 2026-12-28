/* sysdet_shims.c - Windows API surface used by systemdetection.dll (and its CRT): console/env/crypto/GL probes. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "w32.h"

uint32_t w32_guest_alloc(uint32_t n);
int32_t w32_ht_add(void *obj, int kind);
void w32_a2u(uint32_t asrc, char *dst, size_t cap);
uint32_t w32_u2w_buf(const char *src, uint32_t wdst, uint32_t wcap);
uint32_t w32_w2u_buf(uint32_t wsrc, char *dst, uint32_t cap);
uint32_t w32_dup_guest(const char *s);

/* ---- kernel32: console / env / version / memory ---- */
int32_t w32_event_create_hostname(const char *name, int32_t manual, int32_t init, int *existed);
int32_t CreateEventW(int32_t sa, int32_t manual, int32_t init, int32_t name) {
    (void)sa;
    char nm[256];
    if (name) w32_w2u_buf((uint32_t)name, nm, sizeof nm); else nm[0] = 0;
    return w32_event_create_hostname(nm, manual, init, NULL);
}
int32_t EnumSystemLocalesA(int32_t proc, int32_t flags) {
    (void)flags;
    if (proc) {
        uint32_t s = w32_dup_guest("0409");
        w32_call_guest(proc, (int32_t)s, 0);
    }
    return 1;
}
int32_t FreeEnvironmentStringsA(int32_t p) { (void)p; return 1; }
int32_t FreeEnvironmentStringsW(int32_t p) { (void)p; return 1; }
int32_t GetConsoleCP(void) { return 437; }
int32_t GetConsoleOutputCP(void) { return 437; }
int32_t GetConsoleMode(int32_t h, int32_t out) {
    (void)h; (void)out;
    return 0;   /* not a console: CRT takes the WriteFile path */
}
static uint32_t empty_env_a, empty_env_w;
int32_t GetEnvironmentStrings(void) {
    if (!empty_env_a) { empty_env_a = w32_guest_alloc(16); memset((void *)(uintptr_t)empty_env_a, 0, 16); }
    return (int32_t)empty_env_a;
}
int32_t GetEnvironmentStringsW(void) {
    if (!empty_env_w) { empty_env_w = w32_guest_alloc(16); memset((void *)(uintptr_t)empty_env_w, 0, 16); }
    return (int32_t)empty_env_w;
}
int32_t GetEnvironmentVariableW(int32_t name, int32_t buf, int32_t n) {
    char nm[256], val[1024];
    w32_w2u_buf((uint32_t)name, nm, sizeof nm);
    const char *v = getenv(nm);
    if (!v) return 0;
    w32_u2w_buf(v, (uint32_t)buf, (uint32_t)n);
    return (int32_t)strlen(v);
}
int32_t GetVersionExW(int32_t out) {
    if (out) {
        uint32_t *o = (uint32_t *)(uintptr_t)(uint32_t)out;
        uint32_t cap = o[0];
        memset((void *)(uintptr_t)(uint32_t)out, 0, cap < 276 ? cap : 276);
        o[0] = 276;
        o[1] = 6; o[2] = 1; o[3] = 7601; o[4] = 2;
    }
    return 1;
}
int32_t GlobalMemoryStatusEx(int32_t out) {
    if (out) {
        uint32_t *o = (uint32_t *)(uintptr_t)(uint32_t)out;
        memset(o, 0, 64);
        o[0] = 64;
        o[1] = 25;   /* dwMemoryLoad */
        uint64_t total = 8ull << 30, avail = 6ull << 30;
        uint64_t pf_tot = 12ull << 30, pf_av = 9ull << 30;
        uint64_t va_tot = 2ull << 30, va_av = 0x60000000ull;
        memcpy((char *)o + 8, &total, 8);
        memcpy((char *)o + 16, &avail, 8);
        memcpy((char *)o + 24, &pf_tot, 8);
        memcpy((char *)o + 32, &pf_av, 8);
        memcpy((char *)o + 40, &va_tot, 8);
        memcpy((char *)o + 48, &va_av, 8);
    }
    return 1;
}
int32_t IsValidLocale(int32_t lcid, int32_t flags) { (void)lcid; (void)flags; return 1; }
int32_t IsWow64Process(int32_t h, int32_t out) { (void)h; if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0; return 1; }
int32_t SetHandleCount(int32_t n) { return n; }
int32_t SetStdHandle(int32_t which, int32_t h) { (void)which; (void)h; return 1; }
int32_t WriteConsoleA(int32_t h, int32_t buf, int32_t n, int32_t written, int32_t reserved) {
    (void)reserved;
    int fd = (h == 0x101) ? 1 : 2;
    if (buf && n > 0) { ssize_t r = write(fd, (const void *)(uintptr_t)(uint32_t)buf, (size_t)n); (void)r; }
    if (written) *(uint32_t *)(uintptr_t)(uint32_t)written = (uint32_t)n;
    return 1;
}
int32_t WriteConsoleW(int32_t h, int32_t buf, int32_t n, int32_t written, int32_t reserved) {
    (void)reserved;
    if (buf && n > 0) {
        char tmp[2048];
        uint32_t bytes = (uint32_t)n * 2, copy = bytes < sizeof tmp - 2 ? bytes : (uint32_t)sizeof tmp - 2;
        memcpy(tmp, (const void *)(uintptr_t)(uint32_t)buf, copy);
        char utf[3072];
        uint32_t k = 0;
        for (uint32_t i = 0; i + 1 < copy && k + 1 < sizeof utf; i += 2) {
            uint16_t c = (uint16_t)((uint8_t)tmp[i] | ((uint8_t)tmp[i + 1] << 8));
            utf[k++] = (c < 0x80) ? (char)c : '?';
        }
        int fd = (h == 0x101) ? 1 : 2;
        ssize_t r = write(fd, utf, k); (void)r;
    }
    if (written) *(uint32_t *)(uintptr_t)(uint32_t)written = (uint32_t)n;
    return 1;
}
int32_t lstrlenA(int32_t s) { return s ? (int32_t)strlen((const char *)(uintptr_t)(uint32_t)s) : 0; }

/* ---- user32 ---- */
int32_t DefWindowProcW(int32_t h, int32_t m, int32_t w, int32_t l) { (void)h;(void)m;(void)w;(void)l; return 0; }
int32_t LoadStringA(int32_t hinst, int32_t id, int32_t buf, int32_t n) {
    if (!buf || n <= 0) return 0;
    char *o = (char *)(uintptr_t)(uint32_t)buf; int32_t FindResourceA(int32_t, int32_t, int32_t);
    uint32_t p = (uint32_t)FindResourceA(hinst, ((id & 0xFFFF) >> 4) + 1, 6);       /* RT_STRING: blocks of 16 counted UTF-16 strings */
    o[0] = 0;
    if (!p) return 0;
    const uint16_t *s = (const uint16_t *)(uintptr_t)p;
    for (int i = id & 15; i; i--) s += 1 + s[0];
    int k = 0;
    for (; k < s[0] && k < n - 1; k++) o[k] = s[1 + k] < 256 ? (char)s[1 + k] : '?';
    o[k] = 0;
    return k;
}
int32_t RegisterClassW(int32_t cls) { (void)cls; return 1; }
int32_t UnregisterClassW(int32_t name, int32_t hinst) { (void)name; (void)hinst; return 1; }

/* ---- gdi32 ---- */
int32_t ChoosePixelFormat(int32_t hdc, int32_t pfd) { (void)hdc; (void)pfd; return 1; }
int32_t SetPixelFormat(int32_t hdc, int32_t fmt, int32_t pfd) { (void)hdc; (void)fmt; (void)pfd; return 1; }

/* ---- opengl32 probes ---- */
static uint32_t glstr_vendor, glstr_renderer, glstr_version, glstr_ext;
static uint32_t gl_dup(const char *s) {
    uint32_t p = w32_guest_alloc((uint32_t)strlen(s) + 1);
    memcpy((void *)(uintptr_t)p, s, strlen(s) + 1);
    return p;
}
int32_t glGetString(int32_t name) {
    if (!glstr_vendor) {
        glstr_vendor = gl_dup("NVIDIA Corporation");
        glstr_renderer = gl_dup("GeForce GTX 660/PCIe/SSE2");
        glstr_version = gl_dup("4.5.0 NVIDIA 391.35");
        glstr_ext = gl_dup("GL_ARB_multitexture GL_ARB_texture_compression GL_ARB_vertex_buffer_object "
                           "GL_EXT_texture_filter_anisotropic GL_ARB_shader_objects GL_ARB_vertex_shader "
                           "GL_ARB_fragment_shader");
    }
    switch (name & 0xFFFF) {
    case 0x1F00: return (int32_t)glstr_vendor;
    case 0x1F01: return (int32_t)glstr_renderer;
    case 0x1F02: return (int32_t)glstr_version;
    case 0x1F03: return (int32_t)glstr_ext;
    default: return 0;
    }
}
int32_t wglCreateContext(int32_t hdc) { (void)hdc; return 0x4001; }
int32_t wglDeleteContext(int32_t hglrc) { (void)hglrc; return 1; }
int32_t wglMakeCurrent(int32_t hdc, int32_t hglrc) { (void)hdc; (void)hglrc; return 1; }

/* ---- advapi32 crypto (passthrough) ---- */
int32_t CryptAcquireContextW(int32_t phProv, int32_t cont, int32_t prov, int32_t type, int32_t flags) {
    (void)cont; (void)prov; (void)type; (void)flags;
    if (phProv) *(uint32_t *)(uintptr_t)(uint32_t)phProv = 0x2001;   /* guest-visible fake handle? see w32_ht */
    return 1;
}
int32_t CryptReleaseContext(int32_t prov, int32_t flags) { (void)prov; (void)flags; return 1; }
int32_t CryptGenKey(int32_t prov, int32_t alg, int32_t flags, int32_t phKey) {
    (void)prov; (void)alg; (void)flags;
    if (phKey) *(uint32_t *)(uintptr_t)(uint32_t)phKey = 0x3001;
    return 1;
}
int32_t CryptDestroyKey(int32_t key) { (void)key; return 1; }
int32_t CryptEncrypt(int32_t key, int32_t hash, int32_t final, int32_t flags, int32_t data, int32_t len, int32_t buflen) {
    (void)key; (void)hash; (void)final; (void)flags; (void)data; (void)buflen;
    return 1;
}
int32_t CryptDecrypt(int32_t key, int32_t hash, int32_t final, int32_t flags, int32_t data, int32_t len) {
    (void)key; (void)hash; (void)final; (void)flags; (void)data; (void)len;
    return 1;
}
