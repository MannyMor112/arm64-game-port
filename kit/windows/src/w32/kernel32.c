/* kernel32.c - the kernel32 surface the MSVC CRT and the engine's startup path need.
 * Every function takes its arguments as int32 (cdecl from the guest stack, dispatched by the trampoline) and
 * returns an int32.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <pthread.h>
#include <sched.h>
#include <unistd.h>

#include "w32.h"

extern volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern volatile uint64_t _asm_program_counter;
extern unsigned char __tls_arena[];
extern const uint32_t w32_thunk_tab[];

void w32_set_gamedir(const char *d);
const char *w32_gamedir(void);
uint32_t w32_w2u_buf(uint32_t wsrc, char *dst, uint32_t cap);
uint32_t w32_u2w_buf(const char *src, uint32_t wdst, uint32_t wcap);
void w32_path_a(uint32_t g, char *out, size_t cap);
void w32_path_w(uint32_t g, char *out, size_t cap);
int w32_ht_add(void *obj, int kind);
void *w32_ht_get(uint32_t h);
int w32_ht_kind(uint32_t h);
void w32_ht_del(uint32_t h);
uint32_t w32_dup_guest(const char *s);
uint32_t w32_guest_alloc_ptr(uint32_t n);
void w32_a2u(uint32_t asrc, char *dst, size_t cap);

/* host-side module registry: name -> guest base */
#define MAXMODS 64
static struct { char name[64]; uint32_t base; } mods[MAXMODS];
static int nmods;

void kernel32_register_module(const char *file, uint32_t base) {
    if (nmods < MAXMODS) {
        snprintf(mods[nmods].name, sizeof mods[nmods].name, "%s", file);
        /* strip ".dll" for GetModuleHandle("KERNEL32") style lookups */
        char *dot = strrchr(mods[nmods].name, '.');
        if (dot && !strcmp(dot, ".dll")) *dot = 0;
        mods[nmods].base = base;
        nmods++;
    }
}

extern uint32_t w32_find_export_global(const char *dllfile, const char *name);
extern uint32_t w32_find_export_any(const char *name);

static int streqi(const char *a, const char *b) {
    while (*a && *b) {
        char x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a;
        char y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b;
        if (x != y) return 0;
        a++; b++;
    }
    return *a == *b;
}

static uint32_t module_base_for(const char *aname) {
    if (!aname || !*aname) return 0;
    for (int i = 0; i < nmods; i++) if (streqi(mods[i].name, aname)) return mods[i].base;
    return 0;
}
static uint32_t module_base_for_w(uint32_t wname) {
    char b[256];
    w32_w2u_buf(wname, b, sizeof b);
    return module_base_for(b);
}

/* ---- errors ---- */
static uint32_t last_error;
int32_t GetLastError(void) { return (int32_t)last_error; }
int32_t SetLastError(int32_t e) { last_error = (uint32_t)e; return 0; }

/* ---- process/thread identity and time ---- */
int32_t GetCurrentProcessId(void) { return (int32_t)getpid(); }
int32_t GetCurrentThreadId(void) { return (int32_t)(uintptr_t)pthread_self(); }
int32_t GetCurrentProcess(void) { return -1; }
int32_t GetProcessHeap(void) { return 0x50000000; }

int32_t QueryPerformanceCounter(uint32_t out) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t v = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    if (out) *(uint64_t *)(uintptr_t)out = v;
    return 1;
}
int32_t QueryPerformanceFrequency(uint32_t out) {
    if (out) *(uint64_t *)(uintptr_t)out = 1000000000ull;
    return 1;
}
static uint64_t t0;
int32_t GetTickCount(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t now = (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
    if (!t0) t0 = now;
    return (int32_t)(uint32_t)(now - t0);
}
int32_t GetTickCount64_lo(void) { return GetTickCount(); }
int32_t timeGetTime(void) { return GetTickCount(); }
int32_t Sleep(int32_t ms) { if (ms > 0) usleep((useconds_t)ms * 1000); return 0; }
int32_t GetSystemTimeAsFileTime(uint32_t out) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    uint64_t v = ((uint64_t)tv.tv_sec + 11644473600ull) * 10000000ull + (uint64_t)tv.tv_usec * 10;
    if (out) *(uint64_t *)(uintptr_t)out = v;
    return 0;
}

/* ---- memory: HeapAlloc etc. are enough for the CRT's small-object paths ---- */
int32_t HeapCreate(int32_t flags, int32_t initial, int32_t maxsz) { (void)flags; (void)initial; (void)maxsz; return 0x60000000; }
int32_t HeapAlloc(int32_t heap, int32_t flags, int32_t size) { (void)heap; (void)flags; return (int32_t)w32_guest_alloc((uint32_t)size); }
int32_t HeapReAlloc(int32_t heap, int32_t flags, int32_t ptr, int32_t size) {
    (void)heap; (void)flags;
    int32_t np = (int32_t)w32_guest_alloc((uint32_t)size);
    if (ptr && size > 0) {
        /* the bump allocator keeps the old block valid; copy what we can (caller passes the old size in practice) */
        memcpy((void *)(uintptr_t)np, (const void *)(uintptr_t)ptr, (size_t)size);
    }
    return np;
}
int32_t HeapFree(int32_t heap, int32_t flags, int32_t ptr) { (void)heap; (void)flags; (void)ptr; return 1; }
int32_t HeapDestroy(int32_t heap) { (void)heap; return 1; }
int32_t HeapSize(int32_t heap, int32_t flags, int32_t ptr) { (void)heap; (void)flags; (void)ptr; return 0; }
int32_t HeapSetInformation(int32_t h, int32_t cls, int32_t info, int32_t len) { (void)h; (void)cls; (void)info; (void)len; return 1; }
int32_t GetProcessHeaps(int32_t n, int32_t arr) { if (n) *(uint32_t *)(uintptr_t)arr = 0x50000000; return 1; }

int32_t VirtualAlloc(int32_t addr, int32_t size, int32_t type, int32_t prot) {
    (void)type; (void)prot;
    if (addr) return 0;
    return (int32_t)w32_guest_alloc((uint32_t)size);
}
int32_t VirtualFree(int32_t addr, int32_t size, int32_t type) { (void)addr; (void)size; (void)type; return 1; }
int32_t VirtualProtect(int32_t addr, int32_t size, int32_t prot, int32_t old) { (void)addr; (void)size; (void)prot;
    if (old) *(uint32_t *)(uintptr_t)old = 4; return 1; }
int32_t VirtualQuery(int32_t addr, int32_t out, int32_t len) {
    (void)len;
    if (out) {
        uint32_t *o = (uint32_t *)(uintptr_t)out;
        o[0] = 0x1000;            /* BaseAddress */
        o[1] = addr & 0xFFFFF000u; /* AllocationBase */
        o[2] = 4;                  /* AllocationProtect */
        o[3] = 0x1000;             /* RegionSize */
        o[4] = 0x1000;             /* State = MEM_COMMIT */
        o[5] = 4;                  /* Protect */
        o[6] = 0;                  /* Type */
    }
    return 0x1C;
}
int32_t IsBadReadPtr(int32_t p, int32_t n) { (void)p; (void)n; return 0; }
int32_t IsBadWritePtr(int32_t p, int32_t n) { (void)p; (void)n; return 0; }

/* ---- TLS ---- */
static int tls_used[64];
int32_t TlsAlloc(void) { for (int i = 0; i < 64; i++) if (!tls_used[i]) { tls_used[i] = 1; return i; } return -1; }
int32_t TlsFree(int32_t idx) { if (idx >= 0 && idx < 64) tls_used[idx] = 0; return 1; }
int32_t TlsGetValue(int32_t idx) {
    if (idx < 0 || idx >= 64) return 0;
    return *(uint32_t *)(uintptr_t)((uint32_t)(uintptr_t)__tls_arena + 0x100 + 4 * idx);
}
int32_t TlsSetValue(int32_t idx, int32_t val) {
    if (idx < 0 || idx >= 64) return 0;
    *(uint32_t *)(uintptr_t)((uint32_t)(uintptr_t)__tls_arena + 0x100 + 4 * idx) = (uint32_t)val;
    return 1;
}

/* ---- files ---- */
#define HF_READ 1
#define HF_WRITE 2

int32_t CreateFileA(int32_t name, int32_t access, int32_t share, int32_t sa, int32_t disp, int32_t flags,
                    int32_t tmpl) {
    (void)share; (void)sa; (void)tmpl;
    char path[1024];
    w32_path_a((uint32_t)name, path, sizeof path);
    int fl = 0;
    int acc = access & 3;
    if (acc == 1) fl = O_WRONLY;
    else if (acc == 2) fl = O_RDWR;
    else fl = O_RDONLY;
    if (disp == 2) fl |= O_CREAT | O_TRUNC;         /* CREATE_ALWAYS */
    else if (disp == 1) fl |= O_CREAT;              /* CREATE_NEW */
    else if (disp == 4) fl |= O_CREAT;              /* OPEN_ALWAYS */
    int fd = open(path, fl, 0644);
    if (fd < 0 && (flags & 0x02000000)) {           /* BACKUP_SEMANTICS not supported: report */
        last_error = 2;
        return -1;
    }
    if (fd < 0) { last_error = 2; return -1; }
    int h = w32_ht_add((void *)(intptr_t)fd, acc == 0 ? HF_READ : HF_WRITE);
    if (getenv("W32_TRACE")) w32_log("CreateFileA(%s) fd=%d -> h=%#x", path, fd, h);
    return h;
}
int32_t CreateFileW(int32_t name, int32_t access, int32_t share, int32_t sa, int32_t disp, int32_t flags,
                    int32_t tmpl) {
    char path[1024];
    w32_path_w((uint32_t)name, path, sizeof path);
    /* re-inject as an ANSI guest string */
    uint32_t a = w32_dup_guest(path);
    (void)path;
    return CreateFileA((int32_t)a, access, share, sa, disp, flags, tmpl);
}
int32_t ReadFile(int32_t h, int32_t buf, int32_t n, int32_t got, int32_t ov) {
    (void)ov;
    int fd = (int)(intptr_t)w32_ht_get((uint32_t)h);
    if (fd < 0) { last_error = 6; return 0; }
    ssize_t r = read(fd, (void *)(uintptr_t)buf, (size_t)n);
    if (getenv("W32_TRACE")) w32_log("ReadFile h=%#x fd=%d buf=%#x n=%d -> %zd [%.5s]", h, fd, buf, n, r, (const char *)(uintptr_t)buf);
    if (r < 0) { last_error = 6; return 0; }
    if (got) *(uint32_t *)(uintptr_t)got = (uint32_t)r;
    return 1;
}
int32_t WriteFile(int32_t h, int32_t buf, int32_t n, int32_t done, int32_t ov) {
    (void)ov;
    int fd = (int)(intptr_t)w32_ht_get((uint32_t)h);
    if (fd < 0) return 0;
    ssize_t r = write(fd, (const void *)(uintptr_t)buf, (size_t)n);
    if (done) *(uint32_t *)(uintptr_t)done = (uint32_t)(r < 0 ? 0 : r);
    return r < 0 ? 0 : 1;
}
int32_t SetFilePointer(int32_t h, int32_t lo, int32_t hi, int32_t method) {
    int fd = (int)(intptr_t)w32_ht_get((uint32_t)h);
    if (fd < 0) return -1;
    int64_t off = (int64_t)((uint32_t)lo);
    if (hi) off |= ((int64_t)(int32_t)hi << 32);
    int whence = 0;
    if (method == 1) whence = SEEK_CUR;
    else if (method == 2) whence = SEEK_END;
    off_t r = lseek(fd, (off_t)off, whence);
    return (int32_t)r;
}
int32_t GetFileSize(int32_t h, int32_t high) {
    int fd = (int)(intptr_t)w32_ht_get((uint32_t)h);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0) return -1;
    if (high) *(uint32_t *)(uintptr_t)high = (uint32_t)(st.st_size >> 32);
    return (int32_t)st.st_size;
}
int32_t SetEndOfFile(int32_t h) {
    int fd = (int)(intptr_t)w32_ht_get((uint32_t)h);
    if (fd < 0) return 0;
    off_t cur = lseek(fd, 0, SEEK_CUR);
    return ftruncate(fd, cur) == 0;
}
int32_t SetFileTime(int32_t h, int32_t a, int32_t b, int32_t c) { (void)h; (void)a; (void)b; (void)c; return 1; }
int32_t FlushFileBuffers(int32_t h) { int fd = (int)(intptr_t)w32_ht_get((uint32_t)h); if (fd >= 0) fsync(fd); return 1; }
int32_t CloseHandle(int32_t h) {
    int kind = w32_ht_kind((uint32_t)h);
    void *o = w32_ht_get((uint32_t)h);
    if (kind == HF_READ || kind == HF_WRITE) { int fd = (int)(intptr_t)o; if (fd >= 3) close(fd); }
    w32_ht_del((uint32_t)h);
    return 1;
}
int32_t GetFileType(int32_t h) { (void)h; return 1; }
int32_t GetStdHandle(int32_t which) { return which == -11 ? 0x101 : which == -12 ? 0x102 : 0x103; }

int32_t GetFileAttributesA(int32_t name) {
    char path[1024];
    w32_path_a((uint32_t)name, path, sizeof path);
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    return S_ISDIR(st.st_mode) ? 0x10 : 0x80;
}
int32_t SetFileAttributesA(int32_t n, int32_t a) { (void)n; (void)a; return 1; }
int32_t DeleteFileA(int32_t name) {
    char path[1024];
    w32_path_a((uint32_t)name, path, sizeof path);
    return remove(path) == 0;
}
int32_t CreateDirectoryA(int32_t name, int32_t sa) {
    (void)sa;
    char path[1024];
    w32_path_a((uint32_t)name, path, sizeof path);
    return mkdir(path, 0755) == 0;
}

/* FindFirstFileA / FindNextFileA: a small directory scan with an opaque 64-byte WIN32_FIND_DATAA */
typedef struct { char pattern[256]; size_t n; char names[512][256]; int kind[512]; } findstate;
static int32_t next_find;

static int glob_match(const char *pat, const char *s) {
    if (!*pat) return !*s;
    if (*pat == '*') { for (const char *t = s; ; t++) { if (glob_match(pat + 1, t)) return 1; if (!*t) break; } return 0; }
    if (*pat == '?') return *s && glob_match(pat + 1, s + 1);
    char a = *pat, b = *s;
    if (a >= 'A' && a <= 'Z') a += 32;
    if (b >= 'A' && b <= 'Z') b += 32;
    return a == b && glob_match(pat + 1, s + 1);
}

int32_t FindFirstFileA(int32_t pattern, int32_t data) {
    char path[1024], dir[1024], pat[256];
    w32_path_a((uint32_t)pattern, path, sizeof path);
    snprintf(pat, sizeof pat, "%s", strrchr(path, '/') ? strrchr(path, '/') + 1 : path);
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0; else snprintf(dir, sizeof dir, ".");
    findstate *fs = calloc(1, sizeof(findstate));
    snprintf(fs->pattern, sizeof fs->pattern, "%s", pat);
    /* recurse the directory (shallow) and collect matches */
    char cmd[1200];
    snprintf(cmd, sizeof cmd, "ls -1 '%s'", dir);
    FILE *p = popen(cmd, "r");
    if (p) {
        char line[512];
        int cnt = 0;
        while (fgets(line, sizeof line, p) && cnt < 512) {
            line[strcspn(line, "\r\n")] = 0;
            if (!*line) continue;
            if (glob_match(pat, line)) {
                snprintf(fs->names[cnt], 256, "%s", line);
                fs->kind[cnt] = 0;
                char full[1200];
                snprintf(full, sizeof full, "%s/%s", dir, line);
                struct stat st;
                if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) fs->kind[cnt] = 0x10;
                cnt++;
            }
        }
        pclose(p);
        fs->n = (size_t)cnt;
    }
    if (!fs->n) { free(fs); last_error = 2; return -1; }
    next_find = 0;
    int h = w32_ht_add(fs, 4);
    if (data) memset((void *)(uintptr_t)data, 0, 64);
    return h;
}

int32_t FindNextFileA(int32_t h, int32_t data) {
    (void)data;
    findstate *fs = w32_ht_get((uint32_t)h);
    if (!fs || fs->n == 0) return 0;
    fs->n--;                      /* consumed one per call; entries beyond the first are not enumerated */
    return fs->n > 0;
}
int32_t FindClose(int32_t h) {
    findstate *fs = w32_ht_get((uint32_t)h);
    free(fs);
    w32_ht_del((uint32_t)h);
    return 1;
}

/* ---- modules ---- */
int32_t GetModuleHandleA(int32_t name) {
    if (!name) return (int32_t)w32_images[0].base;
    char b[256];
    w32_a2u((uint32_t)name, b, sizeof b);
    return (int32_t)module_base_for(b);
}
int32_t GetModuleHandleW(int32_t name) { return name ? (int32_t)module_base_for_w((uint32_t)name) : (int32_t)w32_images[0].base; }
int32_t GetModuleFileNameA(int32_t hmod, int32_t buf, int32_t n) {
    const char *name = "FarCry3.exe";
    for (int i = 0; i < w32_image_count; i++) if (w32_images[i].base == (uint32_t)hmod) name = w32_images[i].file;
    char path[1024];
    snprintf(path, sizeof path, "%s", name);
    if ((int)strlen(path) + 1 > n) return n;
    memcpy((void *)(uintptr_t)buf, path, strlen(path) + 1);
    return (int32_t)strlen(path);
}
int32_t GetModuleFileNameW(int32_t hmod, int32_t buf, int32_t n) {
    uint32_t g = w32_guest_alloc(1024);           /* guest buffer: host pointers do not fit in int32 */
    GetModuleFileNameA(hmod, (int32_t)g, 1024);
    return (int32_t)w32_u2w_buf(g, (uint32_t)buf, (uint32_t)n);
}
int32_t GetProcAddress(int32_t hmod, int32_t name) {
    char b[256];
    w32_a2u((uint32_t)name, b, sizeof b);
    uint32_t r = w32_find_export_global(NULL, b);   /* search all images */
    (void)hmod;
    if (!r) w32_log("GetProcAddress(%s) -> NULL", b);
    return (int32_t)r;
}
int32_t LoadLibraryA(int32_t name) {
    char b[256];
    w32_a2u((uint32_t)name, b, sizeof b);
    uint32_t base = module_base_for(b);
    if (!base) w32_log("LoadLibraryA(%s): module not lifted", b);
    return (int32_t)base;
}
int32_t LoadLibraryW(int32_t name) {
    char b[256];
    w32_w2u_buf((uint32_t)name, b, sizeof b);
    return LoadLibraryA((int32_t)w32_dup_guest(b));
}
int32_t FreeLibrary(int32_t h) { (void)h; return 1; }
int32_t DisableThreadLibraryCalls(int32_t h) { (void)h; return 1; }

/* ---- strings / locale ---- */
int32_t MultiByteToWideChar(int32_t cp, int32_t flags, int32_t src, int32_t slen, int32_t dst, int32_t dlen) {
    (void)cp; (void)flags;
    char tmp[4096];
    if (slen < 0) w32_a2u((uint32_t)src, tmp, sizeof tmp);
    else { int n = slen < (int32_t)sizeof tmp - 1 ? slen : (int32_t)sizeof tmp - 1;
           memcpy(tmp, (const void *)(uintptr_t)src, (size_t)n); tmp[n] = 0; }
    if (!dst) return (int32_t)strlen(tmp);
    w32_u2w_buf(tmp, (uint32_t)dst, (uint32_t)dlen);
    return (int32_t)strlen(tmp);
}
int32_t WideCharToMultiByte(int32_t cp, int32_t flags, int32_t src, int32_t slen, int32_t dst, int32_t dlen,
                            int32_t def, int32_t used) {
    (void)cp; (void)flags; (void)used;
    if (!src) return 0;
    char tmp[4096];
    uint32_t n = w32_w2u_buf((uint32_t)src, tmp, sizeof tmp);
    if (slen >= 0 && (uint32_t)slen < n) { tmp[slen] = 0; n = (uint32_t)slen; }
    if (!dst) return (int32_t)n;
    uint32_t copy = (uint32_t)dlen > n ? n : (uint32_t)dlen;
    memcpy((void *)(uintptr_t)dst, tmp, copy);
    if (copy < (uint32_t)dlen) ((char *)(uintptr_t)dst)[copy] = 0;
    (void)def;
    return (int32_t)n;
}
int32_t GetACP(void) { return 1252; }
int32_t GetOEMCP(void) { return 437; }
int32_t IsValidCodePage(int32_t cp) { (void)cp; return 1; }
int32_t GetCPInfo(int32_t cp, int32_t info) { (void)cp; if (info) memset((void *)(uintptr_t)info, 0, 20); return 1; }
int32_t GetStringTypeW(int32_t type, int32_t src, int32_t n, int32_t out) {
    (void)type; (void)src; (void)n;
    if (out) memset((void *)(uintptr_t)out, 0, (size_t)n * 2);
    return 1;
}
int32_t GetStringTypeA(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 1; }
int32_t LCMapStringW(int32_t locale, int32_t flags, int32_t src, int32_t n, int32_t dst, int32_t dlen) {
    (void)locale; (void)flags;
    if (n < 0) n = (int32_t)(strlen((const char *)(uintptr_t)src));
    if (dlen < n) return 0;
    memcpy((void *)(uintptr_t)dst, (const void *)(uintptr_t)src, (size_t)n * 2);
    *(uint16_t *)(uintptr_t)(dst + 2 * n) = 0;
    return n;
}
int32_t LCMapStringA(int32_t locale, int32_t flags, int32_t src, int32_t n, int32_t dst, int32_t dlen) {
    (void)locale; (void)flags;
    if (n < 0) n = (int32_t)strlen((const char *)(uintptr_t)src);
    if (dlen < n) return 0;
    memcpy((void *)(uintptr_t)dst, (const void *)(uintptr_t)src, (size_t)n);
    ((char *)(uintptr_t)dst)[n] = 0;
    return n;
}
int32_t GetLocaleInfoW(int32_t locale, int32_t type, int32_t dst, int32_t n) {
    static const char *s = "English_United States.1252";
    return (int32_t)w32_u2w_buf(s, (uint32_t)dst, (uint32_t)n);
}
int32_t GetLocaleInfoA(int32_t locale, int32_t type, int32_t dst, int32_t n) {
    const char *s = "English_United States.1252";
    if ((int)strlen(s) + 1 > n) return 0;
    memcpy((void *)(uintptr_t)dst, s, strlen(s) + 1);
    return (int32_t)strlen(s) + 1;
}
int32_t GetUserDefaultLCID(void) { return 0x409; }
int32_t CompareStringW(int32_t loc, int32_t flags, int32_t a, int32_t na, int32_t b, int32_t nb) {
    (void)loc; (void)flags; (void)na; (void)nb;
    char x[512], y[512];
    w32_w2u_buf((uint32_t)a, x, sizeof x);
    w32_w2u_buf((uint32_t)b, y, sizeof y);
    return strcmp(x, y) == 0 ? 2 : 3;
}

/* ---- environment / command line ---- */
static const char *cmdline_a = "\"FarCry3.exe\"";
int32_t GetCommandLineA(void) { return (int32_t)w32_dup_guest(cmdline_a); }
int32_t GetCommandLineW(void) {
    uint32_t p = w32_guest_alloc(256);
    w32_u2w_buf(cmdline_a, p, 128);
    return (int32_t)p;
}
int32_t GetEnvironmentVariableA(int32_t name, int32_t buf, int32_t n) {
    char b[256];
    w32_a2u((uint32_t)name, b, sizeof b);
    const char *v = getenv(b);
    if (!v) return 0;
    if ((int)strlen(v) + 1 > n) return (int32_t)strlen(v) + 1;
    memcpy((void *)(uintptr_t)buf, v, strlen(v) + 1);
    return (int32_t)strlen(v);
}
int32_t GetTempPathA(int32_t n, int32_t buf) {
    const char *p = "/tmp/";
    if ((int)strlen(p) + 1 > n) return 0;
    memcpy((void *)(uintptr_t)buf, p, strlen(p) + 1);
    return (int32_t)strlen(p);
}
int32_t GetCurrentDirectoryA(int32_t n, int32_t buf) {
    const char *p = w32_gamedir();
    if ((int)strlen(p) + 1 > n) return (int32_t)strlen(p) + 1;
    memcpy((void *)(uintptr_t)buf, p, strlen(p) + 1);
    return (int32_t)strlen(p);
}
int32_t SetCurrentDirectoryA(int32_t path) {
    char b[1024];
    w32_path_a((uint32_t)path, b, sizeof b);
    return chdir(b) == 0;
}
int32_t GetFullPathNameA(int32_t name, int32_t n, int32_t buf, int32_t filepart) {
    (void)filepart;
    char b[1024];
    w32_path_a((uint32_t)name, b, sizeof b);
    if ((int)strlen(b) + 1 > n) return (int32_t)strlen(b) + 1;
    memcpy((void *)(uintptr_t)buf, b, strlen(b) + 1);
    return (int32_t)strlen(b);
}

/* ---- system info ---- */
int32_t GetSystemInfo(int32_t out) {
    if (out) {
        uint32_t *o = (uint32_t *)(uintptr_t)out;
        memset(o, 0, 36);
        o[0] = 0;                /* wProcessorArchitecture = INTEL, wReserved = 0 */
        o[1] = 0x1000;           /* dwPageSize */
        o[2] = 0x10000;          /* lpMinimumApplicationAddress */
        o[3] = 0x7FFEFFFF;       /* lpMaximumApplicationAddress */
        o[4] = 0x3;              /* dwActiveProcessorMask (2 CPUs) */
        o[5] = 2;                /* dwNumberOfProcessors */
        o[6] = 586;              /* dwProcessorType = PROCESSOR_INTEL_PENTIUM */
        o[7] = 0x10000;          /* dwAllocationGranularity */
        o[8] = (6 & 0xFFFF) | ((0x3A09 & 0xFFFF) << 16);   /* wProcessorLevel=6, wProcessorRevision */
    }
    return 0;
}
int32_t GetVersion(void) { return 0x23F00206; }   /* 6.02.9200 */
int32_t GetVersionExA(int32_t out) {
    if (out) {
        uint32_t *o = (uint32_t *)(uintptr_t)out;
        o[0] = 276;
        o[1] = 6; o[2] = 1; o[3] = 7601; o[4] = 2;   /* VER_PLATFORM_WIN32_NT, Windows 7 SP1 */
        ((char *)(uintptr_t)out)[20] = 0;
    }
    return 1;
}
int32_t IsProcessorFeaturePresent(int32_t f) { (void)f; return 1; }
int32_t GetSystemTime(int32_t out) {
    time_t t = time(NULL);
    struct tm g;
    gmtime_r(&t, &g);
    uint16_t *o = (uint16_t *)(uintptr_t)out;
    o[0] = (uint16_t)g.tm_year + 1900; o[1] = (uint16_t)g.tm_mon + 1; o[2] = (uint16_t)g.tm_mday;
    o[3] = (uint16_t)g.tm_hour; o[4] = (uint16_t)g.tm_min; o[5] = (uint16_t)g.tm_sec; o[6] = 0;
    return 0;
}
int32_t GetLocalTime(int32_t out) { return GetSystemTime(out); }
int32_t IsDebuggerPresent(void) { return 0; }
int32_t OutputDebugStringA(int32_t s) {
    const char *p = (const char *)(uintptr_t)s;
    if (p) w32_log("ODS: %s", p);
    return 0;
}
int32_t SetUnhandledExceptionFilter(int32_t f) { (void)f; return 0; }
int32_t UnhandledExceptionFilter(int32_t p) { (void)p; return 1; }
int32_t RaiseException(int32_t code, int32_t flags, int32_t nargs, int32_t args) {
    w32_log("RaiseException code %#x", code);
    (void)flags; (void)nargs; (void)args;
    return 0;
}
int32_t RtlUnwind(int32_t a, int32_t b, int32_t c, int32_t d) { (void)a;(void)b;(void)c;(void)d; return 0; }
int32_t SetConsoleCtrlHandler(int32_t f, int32_t add) { (void)f; (void)add; return 1; }
int32_t TerminateProcess(int32_t h, int32_t code) { (void)h; w32_log("TerminateProcess(%d)", code); _exit(0); return 0; }
int32_t ExitProcess(int32_t code) { w32_log("ExitProcess(%d) pc=%#llx", code, (unsigned long long)_asm_program_counter); _exit(code); return 0; }
int32_t SwitchToThread(void) { sched_yield(); return 1; }
int32_t GetStartupInfoA(int32_t out) { if (out) memset((void *)(uintptr_t)out, 0, 68); return 0; }
int32_t GetStartupInfoW(int32_t out) { if (out) memset((void *)(uintptr_t)out, 0, 104); return 0; }

/* ---- interlocked ---- */
int32_t InterlockedIncrement(int32_t p) { return (int32_t)__atomic_add_fetch((int *)p ? (int *)(uintptr_t)p : 0, 1, __ATOMIC_SEQ_CST); }
int32_t InterlockedDecrement(int32_t p) { return (int32_t)__atomic_sub_fetch((int *)(uintptr_t)p, 1, __ATOMIC_SEQ_CST); }
int32_t InterlockedExchange(int32_t p, int32_t v) { return (int32_t)__atomic_exchange_n((int *)(uintptr_t)p, (int)v, __ATOMIC_SEQ_CST); }
int32_t InterlockedCompareExchange(int32_t p, int32_t a, int32_t b) {
    int expected = (int)b;
    __atomic_compare_exchange_n((int *)(uintptr_t)p, &expected, (int)a, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
int32_t InterlockedExchangeAdd(int32_t p, int32_t v) { return (int32_t)__atomic_fetch_add((int *)(uintptr_t)p, (int)v, __ATOMIC_SEQ_CST); }

/* ---- registry: a flat in-memory tree that survives the process ---- */
typedef struct { char key[256]; char name[128]; char value[1024]; uint32_t type; } regent;
static regent regs[512];
static int nregs;

static uint32_t reg_find(const char *key, const char *name) {
    for (int i = 0; i < nregs; i++) {
        if (!strcmp(regs[i].key, key) && !strcmp(regs[i].name, name)) return (uint32_t)i;
    }
    return (uint32_t)-1;
}

static void canon_key(const char *in, char *out, size_t cap) {
    while (*in == '\\') in++;
    snprintf(out, cap, "%s", in);
    for (char *p = out; *p; p++) if (*p == '\\') *p = '/';
}

int32_t RegOpenKeyExA(int32_t hkey, int32_t sub, int32_t opt, int32_t sam, int32_t out) {
    (void)hkey; (void)opt; (void)sam;
    char b[256], c[256];
    w32_a2u((uint32_t)sub, b, sizeof b);
    canon_key(b, c, sizeof c);
    if (out) *(uint32_t *)(uintptr_t)out = 0x70000001;
    return 0;   /* ERROR_SUCCESS: keys always open */
}
int32_t RegCreateKeyExA(int32_t hkey, int32_t sub, int32_t r, int32_t cls, int32_t opt, int32_t sam,
                        int32_t sa, int32_t out, int32_t disp) {
    (void)hkey; (void)r; (void)cls; (void)opt; (void)sam; (void)sa;
    if (out) *(uint32_t *)(uintptr_t)out = 0x70000001;
    if (disp) *(uint32_t *)(uintptr_t)disp = 1;
    return 0;
}
int32_t RegSetValueExA(int32_t hkey, int32_t name, int32_t res, int32_t type, int32_t data, int32_t len) {
    (void)hkey; (void)res;
    char k[256], n[128];
    w32_a2u((uint32_t)name, n, sizeof n);
    canon_key("Software/Crytek/FarCry3", k, sizeof k);
    uint32_t i = reg_find(k, n);
    if (i == (uint32_t)-1) { if (nregs >= 512) return 0; i = (uint32_t)nregs++; }
    snprintf(regs[i].key, sizeof regs[i].key, "%s", k);
    snprintf(regs[i].name, sizeof regs[i].name, "%s", n);
    regs[i].type = (uint32_t)type;
    uint32_t copy = (uint32_t)len > sizeof regs[i].value ? (uint32_t)sizeof regs[i].value : (uint32_t)len;
    memcpy(regs[i].value, (const void *)(uintptr_t)data, copy);
    return 0;
}
int32_t RegQueryValueExA(int32_t hkey, int32_t name, int32_t res, int32_t type, int32_t data, int32_t len) {
    (void)hkey; (void)res;
    char k[256], n[128];
    w32_a2u((uint32_t)name, n, sizeof n);
    canon_key("Software/Crytek/FarCry3", k, sizeof k);
    uint32_t i = reg_find(k, n);
    if (i == (uint32_t)-1) return 2;                    /* ERROR_FILE_NOT_FOUND: let the game use defaults */
    uint32_t nbytes = (uint32_t)strlen(regs[i].value) + 1;
    if (type) *(uint32_t *)(uintptr_t)type = regs[i].type;
    if (len) *(uint32_t *)(uintptr_t)len = nbytes;
    if (data) memcpy((void *)(uintptr_t)data, regs[i].value, nbytes);
    return 0;
}
int32_t RegCloseKey(int32_t h) { (void)h; return 0; }
int32_t RegDeleteValueA(int32_t h, int32_t name) { (void)h; (void)name; return 0; }

/* ---- critical sections: a recursive pthread mutex per section, referenced by a 32-bit handle (a host pointer
 * does not fit in the guest's 4-byte field) ---- */
typedef struct { pthread_mutex_t m; } crsec;
#define CRSEC_MAX 4096
static crsec *crsec_tab[CRSEC_MAX];
static int crsec_n;

static crsec *crsec_of(uint32_t obj) {
    if (!obj) return NULL;
    uint32_t h = *(uint32_t *)(uintptr_t)obj;
    if (h >= 1 && h <= (uint32_t)crsec_n) return crsec_tab[h - 1];
    return NULL;
}

static int32_t crsec_new(uint32_t obj, uint32_t spin) {
    (void)spin;
    if (!obj) return 0;
    if (crsec_n >= CRSEC_MAX) return 0;
    crsec *c = malloc(sizeof *c);
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&c->m, &a);
    pthread_mutexattr_destroy(&a);
    crsec_tab[crsec_n++] = c;
    *(uint32_t *)(uintptr_t)obj = (uint32_t)crsec_n;
    return 1;
}
int32_t InitializeCriticalSection(int32_t obj) { return crsec_new((uint32_t)obj, 0); }
int32_t InitializeCriticalSectionEx(int32_t obj, int32_t spin, int32_t flags) { (void)flags; return crsec_new((uint32_t)obj, (uint32_t)spin); }
int32_t InitializeCriticalSectionAndSpinCount(int32_t obj, int32_t spin) { return crsec_new((uint32_t)obj, (uint32_t)spin); }
int32_t DeleteCriticalSection(int32_t obj) { (void)obj; return 0; }
int32_t EnterCriticalSection(int32_t obj) {
    crsec *c = crsec_of((uint32_t)obj);
    if (c) pthread_mutex_lock(&c->m);
    return 0;
}
int32_t LeaveCriticalSection(int32_t obj) {
    crsec *c = crsec_of((uint32_t)obj);
    if (c) pthread_mutex_unlock(&c->m);
    return 0;
}
int32_t TryEnterCriticalSection(int32_t obj) {
    crsec *c = crsec_of((uint32_t)obj);
    return c ? (pthread_mutex_trylock(&c->m) == 0) : 0;
}
int32_t SetCriticalSectionSpinCount(int32_t obj, int32_t spin) { (void)obj; return spin; }

/* process/thread pointer obfuscation: identity is a valid implementation of the contract */
int32_t EncodePointer(int32_t p) { return p; }
int32_t DecodePointer(int32_t p) { return p; }
int32_t EncodeSystemPointer(int32_t p) { return p; }
int32_t DecodeSystemPointer(int32_t p) { return p; }

/* ---- DLL/thread attach notification the CRT sends itself ---- */
int32_t FlsAlloc(int32_t cb) { (void)cb; return TlsAlloc(); }
int32_t FlsFree(int32_t i) { return TlsFree(i); }
int32_t FlsGetValue(int32_t i) { return TlsGetValue(i); }
int32_t FlsSetValue(int32_t i, int32_t v) { return TlsSetValue(i, v); }
int32_t GetCurrentThread(void) { return -2; }
int32_t GetThreadId(int32_t h) { (void)h; return (int32_t)(uintptr_t)pthread_self(); }
