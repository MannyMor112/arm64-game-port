/* hamster_extra.c - Win32 gaps, DirectSound stub, BASS audio stub and eSellerate stub for Hamsterball. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "w32.h"
#include "d9_slots.h"

extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern const int w32_extra_base;
uint32_t w32_guest_alloc(uint32_t n);
void w32_a2u(uint32_t asrc, char *dst, size_t cap);
void w32_path_a(uint32_t g, char *out, size_t cap);
int w32_ht_add(void *obj, int kind);
void *w32_ht_get(uint32_t h);
int w32_ht_kind(uint32_t h);
void w32_ht_del(uint32_t h);
uint32_t w32_dup_guest(const char *s);
int32_t RegOpenKeyExA(int32_t, int32_t, int32_t, int32_t, int32_t);
int32_t RegCreateKeyExA(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);
int32_t RegSetValueExA(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);
int32_t RegQueryValueExA(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t);
int32_t RegCloseKey(int32_t);

static uint32_t stub_for(int slot) {
    return W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)(w32_extra_base + slot);
}

/* ---- kernel32 gaps ---- */
int32_t GetWindowsDirectoryA(int32_t buf, int32_t size) {
    const char *s = "C:\\Windows";
    int n = (int)strlen(s);
    if (buf && size > 0) {
        int copy = n < size - 1 ? n : size - 1;
        memcpy((void *)(uintptr_t)(uint32_t)buf, s, (size_t)copy);
        ((char *)(uintptr_t)(uint32_t)buf)[copy] = 0;
    }
    return n;
}
int32_t FreeResource(int32_t h) { (void)h; return 0; }
static uint32_t g_error_mode;
int32_t SetErrorMode(int32_t mode) {
    uint32_t old = g_error_mode;
    g_error_mode = (uint32_t)mode;
    return (int32_t)old;
}
int32_t HeapValidate(int32_t heap, int32_t flags, int32_t mem) { (void)heap;(void)flags;(void)mem; return 1; }
int32_t IsBadCodePtr(int32_t p) { return p ? 0 : 1; }

/* file mappings */
typedef struct { uint32_t data, size; } fmap;
#define HT_FMAP 40
int32_t CreateFileMappingA(int32_t hFile, int32_t sa, int32_t prot, int32_t hi, int32_t lo, int32_t name) {
    (void)sa; (void)prot; (void)hi; (void)name;
    uint64_t want = (uint64_t)(uint32_t)lo;
    int fd = -1;
    if ((uint32_t)hFile != 0xFFFFFFFFu) fd = (int)(intptr_t)w32_ht_get((uint32_t)hFile);
    uint64_t fsz = 0;
    if (fd >= 0) {
        struct stat st;
        if (fstat(fd, &st) == 0) fsz = (uint64_t)st.st_size;
    }
    uint64_t sz = want ? want : fsz;
    if (sz > 0x20000000ull) sz = 0x20000000ull;
    if (sz == 0) sz = 1;
    uint32_t p = w32_guest_alloc((uint32_t)sz);
    if (fd >= 0) {
        off_t old = lseek(fd, 0, SEEK_CUR);
        lseek(fd, 0, SEEK_SET);
        size_t got = 0;
        while (got < (size_t)sz) {
            ssize_t r = read(fd, (void *)(uintptr_t)(p + got), (size_t)sz - got);
            if (r <= 0) break;
            got += (size_t)r;
        }
        lseek(fd, old, SEEK_SET);
    }
    fmap *m = malloc(sizeof *m);
    m->data = p; m->size = (uint32_t)sz;
    return w32_ht_add(m, HT_FMAP);
}
int32_t MapViewOfFile(int32_t hmap, int32_t access, int32_t offhi, int32_t offlo, int32_t bytes) {
    (void)access;
    if (w32_ht_kind((uint32_t)hmap) != HT_FMAP) return 0;
    fmap *m = w32_ht_get((uint32_t)hmap);
    uint64_t off = ((uint64_t)(uint32_t)offhi << 32) | (uint32_t)offlo;
    if (off >= m->size) return 0;
    uint32_t avail = m->size - (uint32_t)off;
    uint32_t n = bytes ? (uint32_t)bytes : avail;
    if (n > avail) n = avail;
    (void)n;
    return (int32_t)(m->data + (uint32_t)off);
}
int32_t UnmapViewOfFile(int32_t p) { (void)p; return 1; }

/* ---- user32 gaps ---- */
int32_t MessageBeep(int32_t type) { (void)type; return 1; }
int32_t AdjustWindowRect(int32_t rect, int32_t style, int32_t menu) {
    (void)rect;(void)style;(void)menu;
    return 1;
}
int32_t WindowFromPoint(int32_t pt) { (void)pt; return 1; }
int32_t InvalidateRect(int32_t hwnd, int32_t rect, int32_t erase) { (void)hwnd;(void)rect;(void)erase; return 1; }
int32_t EnableWindow(int32_t hwnd, int32_t enable) { (void)hwnd;(void)enable; return 1; }
int32_t GetDlgCtrlID(int32_t hwnd) { (void)hwnd; return 100; }
int32_t EndPaint(int32_t hwnd, int32_t ps) { (void)hwnd;(void)ps; return 1; }
int32_t DrawTextA(int32_t hdc, int32_t text, int32_t count, int32_t rect, int32_t fmt) {
    (void)hdc;(void)text;(void)count;(void)rect;(void)fmt;
    return 16;
}
int32_t FillRect(int32_t hdc, int32_t rect, int32_t brush) { (void)hdc;(void)rect;(void)brush; return 1; }
int32_t BeginPaint(int32_t hwnd, int32_t ps) {
    (void)hwnd;
    if (ps) {
        memset((void *)(uintptr_t)(uint32_t)ps, 0, 64);
        *(uint32_t *)(uintptr_t)(uint32_t)(ps + 0) = 1;                 /* hdc */
        *(uint32_t *)(uintptr_t)(uint32_t)(ps + 4) = 0;                 /* fErase */
        *(uint32_t *)(uintptr_t)(uint32_t)(ps + 8) = 0;
        *(uint32_t *)(uintptr_t)(uint32_t)(ps + 12) = 0;
        *(uint32_t *)(uintptr_t)(uint32_t)(ps + 16) = 1280;
        *(uint32_t *)(uintptr_t)(uint32_t)(ps + 20) = 720;
    }
    return 1;
}
int32_t GetSysColorBrush(int32_t idx) { return 0x800 + idx; }

/* ---- gdi32 gaps ---- */
int32_t SetTextColor(int32_t hdc, int32_t color) { (void)hdc; (void)color; return 0; }
int32_t SetBkColor(int32_t hdc, int32_t color) { (void)hdc; (void)color; return 0xFFFFFF; }

/* ---- advapi32 gaps ---- */
int32_t RegOpenKeyA(int32_t hkey, int32_t sub, int32_t out) {
    return RegOpenKeyExA(hkey, sub, 0, 0x20019, out);
}
int32_t RegCreateKeyA(int32_t hkey, int32_t sub, int32_t out) {
    return RegCreateKeyExA(hkey, sub, 0, 0, 0, 0x20019, 0, out, 0);
}

/* RegSetValueExA is in kernel32 too (same implementation); advapi32 import resolves to that symbol. */

/* ---- ole32 ---- */
static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
int32_t CLSIDFromString(int32_t str, int32_t clsid) {
    if (!str || !clsid) return -2147024809; /* E_INVALIDARG */
    const char *s = (const char *)(uintptr_t)(uint32_t)str;
    uint8_t b[16];
    int pos = 0;
    while (*s == '{' || *s == ' ' || *s == '-') s++;
    /* accept either ANSI or already wide? caller passes LPCOLESTR (wide) on Windows but many games pass char */
    uint8_t *o = (uint8_t *)(uintptr_t)(uint32_t)clsid;
    memset(o, 0, 16);
    /* try ANSI format xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx */
    unsigned v; int n;
    if (sscanf(s, "%8x-%4x-%4x-", &v, &v, &v) == 3) {
        const char *p = s;
        int idx = 0;
        while (*p && idx < 16) {
            if (*p == '-') { p++; continue; }
            int h = hexval(p[0]), l = hexval(p[1]);
            if (h < 0 || l < 0) break;
            /* byte order: first 3 groups little-endian */
            int group = idx / 2;
            uint8_t byte = (uint8_t)((h << 4) | l);
            int dst;
            if (idx < 8) dst = (idx / 2) ^ 3;
            else if (idx < 12) dst = 4 + ((idx - 8) / 2 ? 1 : 0);
            else dst = 8 + (idx - 12) / 2;
            if (group == 0) dst = 3 - (idx / 2);
            else if (group == 1) dst = 5 - ((idx - 8) / 2);
            else if (group == 2) dst = 7 - ((idx - 12) / 2);
            else if (group == 3) dst = 8 + ((idx - 16) / 2);
            else dst = 10 + ((idx - 20) / 2);
            if (dst >= 0 && dst < 16) o[dst] = byte;
            idx += 2; p += 2;
            if (*p == '-') p++;
        }
        (void)pos; (void)n;
        return 0;
    }
    return -2147024809;
}

/* ---- ws2_32 gaps ---- */
int32_t WSACancelAsyncRequest(int32_t h) { (void)h; return 0; }
int32_t WSAAsyncGetHostByName(int32_t hwnd, int32_t msg, int32_t name, int32_t buf, int32_t buflen) {
    (void)hwnd; (void)msg; (void)name;
    if (buf && buflen >= 16) {
        uint8_t *p = (uint8_t *)(uintptr_t)buf;
        memset(p, 0, (size_t)buflen);
        /* HOSTENT: char* h_name; char** h_aliases; short h_addrtype; short h_length; char** h_addr_list */
        uint32_t nm = buf + 16;
        strcpy((char *)(uintptr_t)nm, "localhost");
        *(uint32_t *)(p + 0) = nm;
        *(uint32_t *)(p + 4) = 0;
        *(uint16_t *)(p + 8) = 2;
        *(uint16_t *)(p + 10) = 4;
        uint32_t al = buf + 32;
        *(uint32_t *)(p + 12) = al;
        *(uint32_t *)(uintptr_t)al = 0x0100007F; /* 127.0.0.1 in network order */
        uint32_t al2 = buf + 36;
        *(uint32_t *)(uintptr_t)al2 = 0;
        *(uint32_t *)(uintptr_t)(al + 4) = al2;
    }
    return 0x7100;
}

/* ---- BASS 1.x audio stubs ---- */
static uint32_t bass_music_handle = 0x42410001u;
int32_t BASS_Init(int32_t device, int32_t freq, int32_t flags, int32_t win, int32_t clsid) {
    (void)device;(void)freq;(void)flags;(void)win;(void)clsid;
    w32_log("BASS_Init(dev=%d freq=%d flags=%#x)", device, freq, flags);
    return 1; /* BOOL TRUE */
}
int32_t BASS_Free(void) { return 1; }
int32_t BASS_Start(void) { return 1; }
int32_t BASS_Stop(void) { return 1; }
int32_t BASS_SetConfig(int32_t option, int32_t value) { (void)option; (void)value; return 1; }
int32_t BASS_ErrorGetCode(void) { return 0; }
int32_t BASS_MusicLoad(int32_t mem, int32_t file, int32_t offset, int32_t length, int32_t flags, int32_t freq) {
    (void)mem; (void)offset; (void)length; (void)flags; (void)freq;
    char path[512] = "(null)";
    if (file) w32_a2u((uint32_t)file, path, sizeof path);
    w32_log("BASS_MusicLoad(%s, flags=%#x) -> %#x", path, flags, bass_music_handle);
    return (int32_t)bass_music_handle;
}
int32_t BASS_MusicPlayEx(int32_t handle, int32_t pos, int32_t flags, int32_t reset) {
    (void)handle; (void)pos; (void)flags; (void)reset; return 1;
}
int32_t BASS_ChannelSetAttributes(int32_t handle, int32_t freq, int32_t volume, int32_t pan) {
    (void)handle; (void)freq; (void)volume; (void)pan; return 1;
}
int32_t BASS_ChannelStop(int32_t handle) { (void)handle; return 1; }

/* ---- eSellerate stub ---- */
int32_t MVESD_Entry2(int32_t arg) {
    uint32_t cmd = arg ? *(const uint32_t *)(uintptr_t)arg : 0;
    if (getenv("W32_TRACE")) w32_log("MVESD_Entry2(%#x: cmd=%#x)", arg, cmd);
    return 0;
}
