#include <sys/syscall.h>
#include <sys/time.h>
#include <dirent.h>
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

extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
extern __thread volatile uint64_t _asm_program_counter;
extern __thread unsigned char __tls_arena[];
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
    char b[128];
    snprintf(b, sizeof b, "%s", aname);
    char *slash = strrchr(b, '\\');
    const char *nm = slash ? slash + 1 : b;
    char tmp[128];
    snprintf(tmp, sizeof tmp, "%s", nm);
    char *dot = strrchr(tmp, '.');
    if (dot && !strcmp(dot, ".dll")) *dot = 0;
    for (int i = 0; i < nmods; i++) if (streqi(mods[i].name, tmp) || streqi(mods[i].name, nm)) return mods[i].base;
    /* pseudo-module supplied entirely by native shims: give it a stable non-zero base so GetModuleHandle /
     * LoadLibrary succeed and GetProcAddress can match shims by module name */
    if (nmods < MAXMODS) {
        snprintf(mods[nmods].name, sizeof mods[nmods].name, "%s", tmp);
        mods[nmods].base = 0x7B000000u + (uint32_t)nmods * 0x10000u;
        if (getenv("W32_TRACE")) w32_log("shim module %s -> base %#x", tmp, mods[nmods].base);
        nmods++;
        return mods[nmods - 1].base;
    }
    return 0;
}
static const char *module_name_for_base(uint32_t base) {
    if (!base) return 0;
    for (int i = 0; i < w32_image_count; i++) if (w32_images[i].base == base) return w32_images[i].file;
    for (int i = 0; i < nmods; i++) if (mods[i].base == base) return mods[i].name;
    return 0;
}
static uint32_t module_base_for_w(uint32_t wname) {
    char b[256];
    w32_w2u_buf(wname, b, sizeof b);
    return module_base_for(b);
}

/* ---- errors ---- */
static __thread uint32_t last_error;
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
int32_t Sleep(int32_t ms) { if (ms > 0) usleep((useconds_t)ms * 1000); else sched_yield(); return 0; }
int32_t GetSystemTimeAsFileTime(uint32_t out) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    uint64_t v = ((uint64_t)tv.tv_sec + 11644473600ull) * 10000000ull + (uint64_t)tv.tv_usec * 10;
    if (out) *(uint64_t *)(uintptr_t)out = v;
    return 0;
}

/* ---- memory: HeapAlloc etc. are enough for the CRT's small-object paths ---- */
int32_t HeapCreate(int32_t flags, int32_t initial, int32_t maxsz) { (void)flags; (void)initial; (void)maxsz; return 0x60000000; }
int32_t HeapFree(int32_t heap, int32_t flags, int32_t ptr);
int32_t HeapAlloc(int32_t heap, int32_t flags, int32_t size) {
    (void)heap;
    uint32_t p = w32_galloc((uint32_t)size);
    if (flags & 8) memset((void *)(uintptr_t)p, 0, (uint32_t)size);
    return (int32_t)p;
}
int32_t HeapReAlloc(int32_t heap, int32_t flags, int32_t ptr, int32_t size) {
    uint32_t old = w32_gsize((uint32_t)ptr), n = (uint32_t)size;
    if (!ptr || old == ~0u) return 0;
    if (flags & 0x10) return n <= old ? ptr : 0;        /* HEAP_REALLOC_IN_PLACE_ONLY */
    uint32_t np = w32_galloc(n);
    memcpy((void *)(uintptr_t)np, (const void *)(uintptr_t)(uint32_t)ptr, n < old ? n : old);
    if ((flags & 8) && n > old) memset((void *)(uintptr_t)(np + old), 0, n - old);
    HeapFree(heap, 0, ptr);
    return (int32_t)np;
}
int32_t HeapFree(int32_t heap, int32_t flags, int32_t ptr) {
    (void)heap; (void)flags;
    if (w32_gfree((uint32_t)ptr)) return 1;
    static int warned; if (warned++ < 8) w32_log("HeapFree(%#x): not a live block", ptr);
    return 0;
}
int32_t HeapDestroy(int32_t heap) { (void)heap; return 1; }
int32_t HeapSize(int32_t heap, int32_t flags, int32_t ptr) { (void)heap; (void)flags; return (int32_t)w32_gsize((uint32_t)ptr); }
int32_t HeapSetInformation(int32_t h, int32_t cls, int32_t info, int32_t len) { (void)h; (void)cls; (void)info; (void)len; return 1; }
int32_t GetProcessHeaps(int32_t n, int32_t arr) { if (n) *(uint32_t *)(uintptr_t)(uint32_t)arr = 0x50000000; return 1; }

/* VirtualAlloc/VirtualQuery/VirtualFree are used heavily by the MSVC CRT heap and by FC3's own allocator
 * (reserve a region, commit pages inside it, query the MBI to release region by region).  Track every
 * reservation so VirtualQuery reports the real BaseAddress/AllocationBase/RegionSize (Windows rounds
 * reservations to the 64 KiB allocation granularity). */
#define MAX_VREGIONS 4096
typedef struct { uint32_t base, size; uint32_t state; uint32_t prot; uint32_t type; } vregion;
static vregion vregions[MAX_VREGIONS];
static pthread_mutex_t vregion_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t vreg_round(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }
int32_t VirtualAlloc(int32_t addr_in, int32_t size_in, int32_t type, int32_t prot) {
    uint32_t addr = (uint32_t)addr_in, size = (uint32_t)size_in;
    uint32_t kind = (uint32_t)type & 0xFFFFu;
    if (addr) {
        /* commit (or reserve) inside a zero-based reservation: our arena pages are always mapped RW */
        if (!w32_in_arena(addr & ~0xFFFu)) return 0;
        return (int32_t)(addr & ~0xFFFu);
    }
    if (!size) return 0;
    int reserve = (kind & 0x2000u) != 0;
    uint32_t gran = reserve ? 0x10000u : 0x1000u;
    uint32_t rsize = vreg_round(size, gran);
    pthread_mutex_lock(&vregion_lock);
    int slot = -1, best = -1;       /* reuse a released region of up to twice the size */
    for (int i = 0; i < MAX_VREGIONS; i++) {
        vregion *v = &vregions[i];
        if (v->base && v->state == 0x10000 && v->size >= rsize && v->size / 2 <= rsize && (best < 0 || v->size < vregions[best].size)) best = i;
        if (!v->base && slot < 0) slot = i;
    }
    uint32_t base;
    if (best >= 0) { slot = best; base = vregions[best].base; rsize = vregions[best].size; memset((void *)(uintptr_t)base, 0, rsize); }
    else base = w32_guest_alloc_aligned(rsize, 0x10000u);
    if (slot >= 0) {
        vregions[slot].base = base; vregions[slot].size = rsize;
        vregions[slot].state = 0x1000; vregions[slot].prot = (uint32_t)prot; vregions[slot].type = 0x20000;
    }
    pthread_mutex_unlock(&vregion_lock);
    return (int32_t)base;
}
int32_t VirtualFree(int32_t addr_in, int32_t size_in, int32_t type) {
    uint32_t addr = (uint32_t)addr_in, kind = (uint32_t)type & 0xFFFFu;
    (void)size_in;
    if (kind & 0x8000u) {            /* MEM_RELEASE */
        pthread_mutex_lock(&vregion_lock);
        for (int i = 0; i < MAX_VREGIONS; i++) {
            if (vregions[i].base == addr) { vregions[i].state = 0x10000; break; }      /* MEM_FREE */
        }
        pthread_mutex_unlock(&vregion_lock);
    }
    return 1;                        /* MEM_DECOMMIT: pages stay mapped and committed here */
}
int32_t VirtualProtect(int32_t addr, int32_t size, int32_t prot, int32_t old) {
    (void)addr; (void)size; (void)prot;
    if (old) *(uint32_t *)(uintptr_t)(uint32_t)old = 4;
    return 1;
}
int32_t VirtualQuery(int32_t addr_in, int32_t out, int32_t len) {
    (void)len;
    uint32_t addr = (uint32_t)addr_in;
    if (!out) return 0;
    uint32_t *o = (uint32_t *)(uintptr_t)(uint32_t)out;
    memset(o, 0, 0x1C);
    o[0] = addr & ~0xFFFu;               /* BaseAddress */
    o[1] = addr & ~0xFFFu;               /* AllocationBase */
    o[2] = 4;                            /* AllocationProtect */
    o[3] = 0x1000;                       /* RegionSize */
    o[4] = 0x1000;                       /* State = MEM_COMMIT */
    o[5] = 4;                            /* Protect = PAGE_READWRITE */
    o[6] = 0x20000;                      /* Type = MEM_PRIVATE */
    pthread_mutex_lock(&vregion_lock);
    for (int i = 0; i < MAX_VREGIONS; i++) {
        const vregion *r = &vregions[i];
        if (!r->base || r->state == 0x10000) continue;
        if (addr >= r->base && addr < r->base + r->size) {
            uint32_t baseAddr = addr & ~0xFFFu;
            o[0] = baseAddr;
            o[1] = r->base;
            o[2] = r->prot;
            o[3] = r->base + r->size - baseAddr;
            o[4] = r->state;
            o[5] = r->prot;
            o[6] = r->type;
            break;
        }
    }
    pthread_mutex_unlock(&vregion_lock);
    if (!(o[4] & 0x1000u) && !w32_in_arena(addr)) {
        o[0] = addr & ~0xFFFu; o[1] = 0; o[2] = 1; o[3] = 0x10000; o[4] = 0x10000; /* MEM_FREE */
        o[5] = 1; o[6] = 0;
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
    return *(uint32_t *)(uintptr_t)((uintptr_t)__tls_arena + 0x100 + 4 * idx);
}
int32_t TlsSetValue(int32_t idx, int32_t val) {
    if (idx < 0 || idx >= 64) return 0;
    *(uint32_t *)(uintptr_t)((uintptr_t)__tls_arena + 0x100 + 4 * idx) = (uint32_t)val;
    return 1;
}

/* ---- files ---- */
#define HF_READ 1
#define HF_WRITE 2
static int hfd(int32_t h) {   /* the host descriptor of an open file handle, or -1 */
    int k = w32_ht_kind((uint32_t)h);
    return k == HF_READ || k == HF_WRITE ? (int)(intptr_t)w32_ht_get((uint32_t)h) : -1;
}
int32_t SetEvent(int32_t h);
int32_t ResetEvent(int32_t h);

/* A port may answer the request for a file that does not exist with a text of its own (a loose script that wraps one in the game's archive). */
__attribute__((weak)) const char *w32_missing_file(const char *path) { (void)path; return 0; }
static int missing_fd(const char *path) {
    const char *t = w32_missing_file(path); if (!t) return -1;
    int fd = (int)syscall(SYS_memfd_create, "w32", 1u); size_t n = strlen(t);
    if (fd < 0 || write(fd, t, n) != (ssize_t)n) { w32_log("missing_fd: %s", strerror(errno)); if (fd >= 0) close(fd); return -1; }
    lseek(fd, 0, SEEK_SET); return fd;
}
/* Windows says 3 (ERROR_PATH_NOT_FOUND) when the folder is missing and 2 when only the file is. Games create the
   folders of a save path only on 3. */
static uint32_t w32_missing_error(const char *path)
{
    char dir[1024];
    const char *e = strrchr(path, '/');
    struct stat st;
    if (!e || e == path || (size_t)(e - path) >= sizeof dir) return 2;
    memcpy(dir, path, (size_t)(e - path));
    dir[e - path] = 0;
    return stat(dir, &st) == 0 && S_ISDIR(st.st_mode) ? 2 : 3;
}

int32_t CreateFileA(int32_t name, int32_t access, int32_t share, int32_t sa, int32_t disp, int32_t flags,
                    int32_t tmpl) {
    (void)share; (void)sa; (void)tmpl;
    char path[1024];
    w32_path_a((uint32_t)name, path, sizeof path);
    int fl = 0;
    /* Win32 desired-access: GENERIC_READ 0x80000000, GENERIC_WRITE 0x40000000, or specific
       FILE_READ_DATA 0x1 / FILE_WRITE_DATA 0x2 / FILE_APPEND_DATA 0x4 (CryEngine uses 1 and 2). */
    int rd = (access & (int)0x80000000) || (access & 0x1) || (access & 0x8) || (access & 0x80);
    int wr = (access & 0x40000000) || (access & 0x2) || (access & 0x4) || (access & 0x100);
    if (rd && wr) fl = O_RDWR;
    else if (wr) fl = O_WRONLY;
    else fl = O_RDONLY;
    if (disp == 2) fl |= O_CREAT | O_TRUNC;         /* CREATE_ALWAYS */
    else if (disp == 1) fl |= O_CREAT | O_EXCL;     /* CREATE_NEW */
    else if (disp == 5) fl |= O_TRUNC;              /* TRUNCATE_EXISTING */
    else if (disp == 4) fl |= O_CREAT;              /* OPEN_ALWAYS */
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode) && !(flags & 0x02000000)) { last_error = 5; return -1; }
    int fd = open(path, fl, 0644);
    if (fd < 0 && errno == ENOENT && fl == O_RDONLY) { fd = missing_fd(path); if (fd < 0) errno = ENOENT; }
    if (fd < 0) w32_log("CreateFileA(%s) failed: %s", path, strerror(errno));
    if (fd < 0) { last_error = errno == EEXIST ? 80 : errno == EACCES ? 5 : w32_missing_error(path); return -1; }
    int h = w32_ht_add((void *)(intptr_t)fd, rd ? HF_READ : HF_WRITE);
    static uint32_t seen[2048]; static volatile unsigned nseen;      /* each file once: streamed music opens its file several times a second */
    uint32_t hash = 5381; for (const char *c = path; *c; c++) hash = hash * 33 ^ (uint8_t)*c;
    unsigned k = 0; while (k < nseen && k < 2048 && seen[k] != hash) k++;
    if (k == nseen && k < 2048) {       /* of a long run of files from one folder only the first ones: a player's log has to stay short enough to send */
        static char dir[512]; static int run; const char *e = strrchr(path, '/'); size_t n = e ? (size_t)(e - path) : 0;
        if (n && n < sizeof dir && !strncmp(dir, path, n) && !dir[n]) run++; else { run = 0; snprintf(dir, sizeof dir, "%.*s", (int)n, path); }
        seen[k] = hash; nseen = k + 1;
        if (run < 8) w32_log("CreateFileA(%s) -> h=%#x", path, h); else if (run == 8) w32_log("CreateFileA: more files from this folder, not listed");
    }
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
/* Overlapped requests are done synchronously at the offset in the OVERLAPPED, which then reads as completed. */
static int32_t file_io(int32_t h, int32_t buf, int32_t n, int32_t got, int32_t ov, int wr) {
    int fd = hfd(h);
    if (fd < 0) { last_error = 6; return 0; }
    uint32_t *o = (uint32_t *)(uintptr_t)(uint32_t)ov;
    char *p = (char *)(uintptr_t)(uint32_t)buf;
    size_t done = 0, want = (uint32_t)n;
    off_t at = o ? (off_t)(((uint64_t)o[3] << 32) | o[2]) : 0;
    if (o && o[4]) ResetEvent((int32_t)(o[4] & ~1u));
    while (done < want) {
        ssize_t r = o ? (wr ? pwrite(fd, p + done, want - done, at + (off_t)done) : pread(fd, p + done, want - done, at + (off_t)done))
                      : (wr ? write(fd, p + done, want - done) : read(fd, p + done, want - done));
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { last_error = 30; if (got) *(uint32_t *)(uintptr_t)(uint32_t)got = (uint32_t)done; return 0; }
        if (!r) break;
        done += (size_t)r;
    }
    if (got) *(uint32_t *)(uintptr_t)(uint32_t)got = (uint32_t)done;
    if (o) {
        o[0] = 0; o[1] = (uint32_t)done;
        if (o[4]) SetEvent((int32_t)(o[4] & ~1u));
        if (!wr && want && !done) { o[0] = 0xc0000011u; last_error = 38; return 0; }   /* ERROR_HANDLE_EOF */
    }
    return 1;
}
int32_t ReadFile(int32_t h, int32_t buf, int32_t n, int32_t got, int32_t ov) { return file_io(h, buf, n, got, ov, 0); }
int32_t WriteFile(int32_t h, int32_t buf, int32_t n, int32_t done, int32_t ov) {
    int k = w32_ht_kind((uint32_t)h);
    if (k != HF_READ && k != HF_WRITE) { if (getenv("W32_CONSOLE")) write(2, (void *)(uintptr_t)(uint32_t)buf, (uint32_t)n); if (done) *(uint32_t *)(uintptr_t)(uint32_t)done = (uint32_t)n; return 1; }  /* std handles */
    return file_io(h, buf, n, done, ov, 1);
}
int32_t GetOverlappedResult(int32_t h, int32_t ov, int32_t got, int32_t wait) {
    (void)h; (void)wait;
    const uint32_t *o = (const uint32_t *)(uintptr_t)(uint32_t)ov;
    if (got) *(uint32_t *)(uintptr_t)(uint32_t)got = o ? o[1] : 0;
    if (o && o[0]) { last_error = 38; return 0; }
    return 1;
}
int32_t SetFilePointer(int32_t h, int32_t lo, int32_t hi, int32_t method) {
    int fd = hfd(h);
    if (fd < 0) return (int32_t)-1;
    /* Win32 SetFilePointer: the 3rd arg is PLONG lpDistanceToMoveHigh, not the high dword itself.
       NULL => 32-bit signed distance; non-NULL => 64-bit signed distance at *lp and new high written back. */
    int64_t off;
    if (hi) {
        int32_t highv = *(int32_t *)(uintptr_t)(uint32_t)hi;
        off = ((int64_t)highv << 32) | (int64_t)(uint32_t)lo;
    } else {
        off = (int64_t)(int32_t)lo;
    }
    int whence = method == 1 ? SEEK_CUR : method == 2 ? SEEK_END : SEEK_SET;
    off_t r = lseek(fd, (off_t)off, whence);
    if (r == (off_t)-1) { last_error = 25 /*ERROR_SEEK*/; return (int32_t)-1; }
    if (hi) *(int32_t *)(uintptr_t)(uint32_t)hi = (int32_t)((uint64_t)r >> 32);
    if (getenv("FC3_FIOLOG")) {
        static unsigned n; if (n++ < 80 || (n % 100000) == 0)
            w32_log("SetFilePointer h=%#x fd=%d lo=%d highp=%#x*=%d method=%d -> %lld (n=%u)",
                    h, fd, lo, hi, hi ? *(int32_t *)(uintptr_t)(uint32_t)hi : 0, method, (long long)r, n);
    }
    return (int32_t)(uint32_t)r;
}
int32_t GetFileSize(int32_t h, int32_t high) {
    int fd = hfd(h);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0) return -1;
    if (high) *(uint32_t *)(uintptr_t)(uint32_t)high = (uint32_t)(st.st_size >> 32);
    return (int32_t)st.st_size;
}
int32_t SetEndOfFile(int32_t h) {
    int fd = hfd(h);
    if (fd < 0) return 0;
    off_t cur = lseek(fd, 0, SEEK_CUR);
    return ftruncate(fd, cur) == 0;
}
/* Real times: a program may stamp a file it derived with the time of its source and compare the two later. As a stub that says "done", this made
 * the engine throw its shader cache away at every level load. */
#include <sys/stat.h>
static struct timespec ft_to_ts(int32_t p) {
    struct timespec t = {0, UTIME_OMIT}; uint64_t v; if (!p) return t;
    memcpy(&v, (const void *)(uintptr_t)(uint32_t)p, 8); if (v < 116444736000000000ull) return t;
    v -= 116444736000000000ull; t.tv_sec = (time_t)(v / 10000000); t.tv_nsec = (long)(v % 10000000) * 100; return t;
}
int32_t SetFileTime(int32_t h, int32_t ct, int32_t at, int32_t wt) {
    (void)ct; int fd = (int)(intptr_t)w32_ht_get((uint32_t)h);
    struct timespec t[2] = {ft_to_ts(at), ft_to_ts(wt)};
    return fd >= 0 && !futimens(fd, t);
}
int32_t FlushFileBuffers(int32_t h) { int fd = hfd(h); if (fd >= 0) fsync(fd); return 1; }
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
    if (!mkdir(path, 0755)) return 1;
    last_error = errno == EEXIST ? 183 : 3;
    if (errno != EEXIST) w32_log("CreateDirectoryA(%s): %s", path, strerror(errno));
    return 0;
}

static int glob_match(const char *pat, const char *s) {
    if (!*pat) return !*s;
    if (*pat == '*') { for (const char *t = s; ; t++) { if (glob_match(pat + 1, t)) return 1; if (!*t) break; } return 0; }
    if (*pat == '?') return *s && glob_match(pat + 1, s + 1);
    char a = *pat, b = *s;
    if (a >= 'A' && a <= 'Z') a += 32;
    if (b >= 'A' && b <= 'Z') b += 32;
    return a == b && glob_match(pat + 1, s + 1);
}

/* Directory searches: the matches are collected up front, each as a filled WIN32_FIND_DATAA (320 bytes). */
typedef struct { size_t n, at; uint8_t (*e)[320]; } findstate;
static void find_fill(uint8_t *o, const char *name, const struct stat *st) {
    memset(o, 0, 320);
    uint32_t *d = (uint32_t *)o;
    uint64_t t = ((uint64_t)st->st_mtime + 11644473600ull) * 10000000ull;
    d[0] = S_ISDIR(st->st_mode) ? 0x10 : 0x80;
    for (int i = 0; i < 3; i++) { d[1 + 2*i] = (uint32_t)t; d[2 + 2*i] = (uint32_t)(t >> 32); }
    d[7] = (uint32_t)((uint64_t)st->st_size >> 32); d[8] = (uint32_t)st->st_size;
    snprintf((char *)o + 44, 260, "%s", name);
}
int32_t FindFirstFileA(int32_t pattern, int32_t data) {
    char path[1024], pat[256];
    w32_path_a((uint32_t)pattern, path, sizeof path);
    char *slash = strrchr(path, '/');
    snprintf(pat, sizeof pat, "%s", slash ? slash + 1 : path);
    if (slash) *slash = 0; else snprintf(path, sizeof path, ".");
    if (!strcmp(pat, "*.*")) strcpy(pat, "*");
    DIR *dir = opendir(path);
    if (!dir) { last_error = 3; return -1; }
    findstate *fs = calloc(1, sizeof *fs);
    for (struct dirent *de; (de = readdir(dir)); ) {
        if (!glob_match(pat, de->d_name)) continue;
        char full[1400]; struct stat st;
        snprintf(full, sizeof full, "%s/%s", path, de->d_name);
        if (stat(full, &st)) continue;
        if (!(fs->n & 15)) fs->e = realloc(fs->e, (fs->n + 16) * 320);
        find_fill(fs->e[fs->n++], de->d_name, &st);
    }
    closedir(dir);
    if (!fs->n) { free(fs); last_error = 2; return -1; }
    if (data) memcpy((void *)(uintptr_t)(uint32_t)data, fs->e[0], 320);
    fs->at = 1;
    return w32_ht_add(fs, 4);
}
int32_t FindNextFileA(int32_t h, int32_t data) {
    findstate *fs = w32_ht_kind((uint32_t)h) == 4 ? w32_ht_get((uint32_t)h) : NULL;
    if (!fs) { last_error = 6; return 0; }
    if (fs->at >= fs->n) { last_error = 18; return 0; }   /* ERROR_NO_MORE_FILES */
    if (data) memcpy((void *)(uintptr_t)(uint32_t)data, fs->e[fs->at], 320);
    fs->at++;
    return 1;
}
int32_t FindClose(int32_t h) {
    findstate *fs = w32_ht_kind((uint32_t)h) == 4 ? w32_ht_get((uint32_t)h) : NULL;
    if (!fs) return 0;
    free(fs->e); free(fs);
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
    const char *name = w32_images[0].file;
    for (int i = 0; i < w32_image_count; i++) if (w32_images[i].base == (uint32_t)hmod) name = w32_images[i].file;
    char hostp[1024], path[1024];
    snprintf(hostp, sizeof hostp, "%s/%s", w32_gamedir(), name);
    if (access(hostp, R_OK) == 0) snprintf(path, sizeof path, "C:\\" W32_GAME_DIR "\\%s", name);
    else snprintf(path, sizeof path, "C:\\" W32_GAME_DIR "\\%s", name);
    if ((int)strlen(path) + 1 > n) return n;
    memcpy((void *)(uintptr_t)(uint32_t)buf, path, strlen(path) + 1);
    return (int32_t)strlen(path);
}
int32_t GetModuleFileNameW(int32_t hmod, int32_t buf, int32_t n) {
    uint32_t g = w32_guest_alloc(1024);           /* guest buffer: host pointers do not fit in int32 */
    GetModuleFileNameA(hmod, (int32_t)g, 1024);
    return (int32_t)w32_u2w_buf((const char *)(uintptr_t)g, (uint32_t)buf, (uint32_t)n);
}
extern uint32_t w32_find_shim_addr(const char *dll, const char *name);
int32_t GetProcAddress(int32_t hmod, int32_t name) {
    char b[256];
    if ((uint32_t)name < 0x10000u) snprintf(b, sizeof b, "#%d", (int)(uint32_t)name);
    else w32_a2u((uint32_t)name, b, sizeof b);
    uint32_t r = 0; int own = 0;        /* a lifted module answers only for its own exports */
    for (int i = 0; i < w32_image_count; i++) if (w32_images[i].base == (uint32_t)hmod) { own = 1; r = w32_find_export_global(w32_images[i].file, b); }
    if (!r && !own) {
        const char *dll = module_name_for_base((uint32_t)hmod);
        r = w32_find_shim_addr(dll, b);
        if (!r && dll) r = w32_find_shim_addr(NULL, b);
        if (r && getenv("W32_TRACE")) w32_log("GetProcAddress(%s!%s) -> shim %#x", dll ? dll : "?", b, r);
    }
    if (!r && w32_verbose > 1) w32_log("GetProcAddress(%s) -> NULL", b);
    return (int32_t)r;
}
int32_t LoadLibraryA(int32_t name) {
    char b[256];
    w32_a2u((uint32_t)name, b, sizeof b);
    uint32_t base = module_base_for(b);
    if (!base) w32_log("LoadLibraryA(%s): failed", b);
    else if (base != w32_images[0].base) {
        /* lifted DLL: run its DllMain once; pseudo shim modules are no-ops */
        for (int i = 0; i < w32_image_count; i++)
            if (w32_images[i].base == base && w32_images[i].lifted) { w32_call_image_entry(base, 1); break; }
    }
    if (getenv("W32_TRACE")) w32_log("LoadLibraryA(%s) -> %#x", b, base);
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
           memcpy(tmp, (const void *)(uintptr_t)(uint32_t)src, (size_t)n); tmp[n] = 0; }
    if (!dst) return (int32_t)strlen(tmp);
    w32_u2w_buf(tmp, (uint32_t)dst, (uint32_t)dlen);
    return (int32_t)strlen(tmp);
}
int32_t WideCharToMultiByte(int32_t cp, int32_t flags, int32_t src, int32_t slen, int32_t dst, int32_t dlen,
                            int32_t def, int32_t used) {
    (void)cp; (void)flags; (void)used; (void)def;
    if (!src) return 0;
    char tmp[4096];
    uint32_t n;
    if (slen < 0) {
        n = w32_w2u_buf((uint32_t)src, tmp, sizeof tmp);
        n += 1; /* include terminating NUL, as the Win32 API does */
    } else {
        /* explicit wide length: may include the NUL terminator and/or be empty (empty env block) */
        n = 0;
        for (int32_t i = 0; i < slen && n + 4 < sizeof tmp; i++) {
            uint32_t ch = (uint32_t)((const uint16_t *)(uintptr_t)(uint32_t)src)[i];
            if (ch == 0) { tmp[n++] = 0; continue; }
            if (ch < 0x80) tmp[n++] = (char)ch;
            else if (ch < 0x800) { tmp[n++] = (char)(0xC0 | (ch >> 6)); tmp[n++] = (char)(0x80 | (ch & 0x3F)); }
            else { tmp[n++] = (char)(0xE0 | (ch >> 12)); tmp[n++] = (char)(0x80 | ((ch >> 6) & 0x3F)); tmp[n++] = (char)(0x80 | (ch & 0x3F)); }
        }
        if (n == 0) tmp[n++] = 0; /* empty input still needs/writes a terminator */
    }
    if (!dst) return (int32_t)n;
    uint32_t copy = (uint32_t)dlen > n ? n : (uint32_t)dlen;
    if (copy) memcpy((void *)(uintptr_t)(uint32_t)dst, tmp, copy);
    if (dlen > 0 && copy < (uint32_t)dlen) ((char *)(uintptr_t)(uint32_t)dst)[copy] = 0;
    return (int32_t)n;
}
int32_t GetACP(void) { return 1252; }
int32_t GetOEMCP(void) { return 437; }
int32_t IsValidCodePage(int32_t cp) { (void)cp; return 1; }
int32_t GetCPInfo(int32_t cp, int32_t info) {
    (void)cp;
    if (info) {
        uint8_t *o = (uint8_t *)(uintptr_t)(uint32_t)info;
        memset(o, 0, 20);
        *(uint32_t *)(o + 0) = 1;   /* MaxCharSize = 1 for SBCS */
        o[4] = '?';                 /* DefaultChar */
    }
    return 1;
}
static uint16_t ctype1_of(uint32_t ch) {
    if (ch >= 'A' && ch <= 'Z') return 0x0101;          /* ALPHA|UPPER */
    if (ch >= 'a' && ch <= 'z') return 0x0102;          /* ALPHA|LOWER */
    if (ch >= '0' && ch <= '9') return 0x0004;          /* DIGIT */
    if (ch == ' ' || ch == '\t') return 0x0040;        /* BLANK */
    if (ch == '\n' || ch == '\r' || ch == '\v' || ch == '\f') return 0x0008; /* SPACE */
    if (ch < 0x20 || ch == 0x7F) return 0x0020;         /* CNTRL */
    if ((ch >= 0x21 && ch <= 0x2F) || (ch >= 0x3A && ch <= 0x40) ||
        (ch >= 0x5B && ch <= 0x60) || (ch >= 0x7B && ch <= 0x7E)) return 0x0010; /* PUNCT */
    return 0;
}
int32_t GetStringTypeW(int32_t type, int32_t src, int32_t n, int32_t out) {
    (void)type;
    if (!src || !out) return 1;
    if (n < 0) n = 0;
    uint16_t *o = (uint16_t *)(uintptr_t)(uint32_t)out;
    const uint16_t *s = (const uint16_t *)(uintptr_t)(uint32_t)src;
    for (int32_t i = 0; i < n; i++) {
        uint32_t ch = s[i];
        uint16_t v = ctype1_of(ch);
        if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F') || (ch >= 'a' && ch <= 'f')) v |= 0x0080; /* XDIGIT */
        o[i] = v;
    }
    return 1;
}
int32_t GetStringTypeA(int32_t locale, int32_t type, int32_t src, int32_t n, int32_t out) {
    (void)locale;
    if (!src || !out) return 1;
    uint16_t *o = (uint16_t *)(uintptr_t)(uint32_t)out;
    const unsigned char *s = (const unsigned char *)(uintptr_t)(uint32_t)src;
    for (int32_t i = 0; i < n; i++) {
        uint32_t ch = s[i];
        uint16_t v = ctype1_of(ch);
        if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F') || (ch >= 'a' && ch <= 'f')) v |= 0x0080;
        o[i] = (uint16_t)((type == 1) ? v : 0);
    }
    return 1;
}
int32_t LCMapStringW(int32_t locale, int32_t flags, int32_t src, int32_t n, int32_t dst, int32_t dlen) {
    (void)locale; (void)flags;
    if (n < 0) n = (int32_t)(strlen((const char *)(uintptr_t)(uint32_t)src));
    if (dlen < n) return 0;
    memcpy((void *)(uintptr_t)(uint32_t)dst, (const void *)(uintptr_t)(uint32_t)src, (size_t)n * 2);
    *(uint16_t *)(uintptr_t)(uint32_t)(dst + 2 * n) = 0;
    return n;
}
int32_t LCMapStringA(int32_t locale, int32_t flags, int32_t src, int32_t n, int32_t dst, int32_t dlen) {
    (void)locale; (void)flags;
    if (n < 0) n = (int32_t)strlen((const char *)(uintptr_t)(uint32_t)src);
    if (dlen < n) return 0;
    memcpy((void *)(uintptr_t)(uint32_t)dst, (const void *)(uintptr_t)(uint32_t)src, (size_t)n);
    ((char *)(uintptr_t)(uint32_t)dst)[n] = 0;
    return n;
}
int32_t GetLocaleInfoW(int32_t locale, int32_t type, int32_t dst, int32_t n) {
    static const char *s = "English_United States.1252";
    return (int32_t)w32_u2w_buf(s, (uint32_t)dst, (uint32_t)n);
}
int32_t GetLocaleInfoA(int32_t locale, int32_t type, int32_t dst, int32_t n) {
    const char *s = "English_United States.1252";
    if ((int)strlen(s) + 1 > n) return 0;
    memcpy((void *)(uintptr_t)(uint32_t)dst, s, strlen(s) + 1);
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
static char cmdline_buf[2048];
const char *w32_cmdline(void) {
    if (!cmdline_buf[0]) {
        const char *e = getenv("W32_CMDLINE");      /* the whole command line, for a lifted helper program */
        if (e && *e) { snprintf(cmdline_buf, sizeof cmdline_buf, "%s", e); return cmdline_buf; }
        e = getenv("FC3_ARGS");
        snprintf(cmdline_buf, sizeof cmdline_buf, "\"FarCry3.exe\"%s%s", (e && *e) ? " " : "", e ? e : "");
    }
    return cmdline_buf;
}
int32_t GetCommandLineA(void) { return (int32_t)w32_dup_guest(w32_cmdline()); }
int32_t GetCommandLineW(void) {
    uint32_t p = w32_guest_alloc(4096);
    w32_u2w_buf(w32_cmdline(), p, 2048);
    return (int32_t)p;
}
int32_t GetEnvironmentVariableA(int32_t name, int32_t buf, int32_t n) {
    char b[256];
    w32_a2u((uint32_t)name, b, sizeof b);
    const char *v = getenv(b);
    if (!v) return 0;
    if ((int)strlen(v) + 1 > n) return (int32_t)strlen(v) + 1;
    memcpy((void *)(uintptr_t)(uint32_t)buf, v, strlen(v) + 1);
    return (int32_t)strlen(v);
}
int32_t GetTempPathA(int32_t n, int32_t buf) {
    const char *p = "C:\\" W32_GAME_DIR "\\";
    if ((int)strlen(p) + 1 > n) return 0;
    memcpy((void *)(uintptr_t)(uint32_t)buf, p, strlen(p) + 1);
    return (int32_t)strlen(p);
}
int32_t GetCurrentDirectoryA(int32_t n, int32_t buf) {
    const char *p = "C:\\" W32_GAME_DIR;
    if ((int)strlen(p) + 1 > n) return (int32_t)strlen(p) + 1;
    memcpy((void *)(uintptr_t)(uint32_t)buf, p, strlen(p) + 1);
    return (int32_t)strlen(p);
}
int32_t SetCurrentDirectoryA(int32_t path) {
    char b[1024];
    w32_path_a((uint32_t)path, b, sizeof b);
    return chdir(b) == 0;
}
int32_t GetFullPathNameA(int32_t name, int32_t n, int32_t buf, int32_t filepart) {
    (void)filepart;
    char in[1024], b[1024];
    w32_a2u((uint32_t)name, in, sizeof in);
    if (in[0] && in[1] == ':') snprintf(b, sizeof b, "%s", in);
    else if (in[0] == '\\' || in[0] == '/') snprintf(b, sizeof b, "C:%s", in);
    else snprintf(b, sizeof b, "C:\\" W32_GAME_DIR "\\%s", in);
    {   /* collapse \\. and \\.. and doubled separators, as Windows does: pak lookups compare the result as text */
        char o[1024]; size_t k = 2; memcpy(o, b, 2); const char *q = b + 2;
        while (*q) {
            while (*q == '\\' || *q == '/') q++;
            size_t l = strcspn(q, "\\/");
            if (!l) { if (q > b + 2 && k > 2 && !*q) o[k++] = '\\'; break; }
            if (l == 1 && q[0] == '.') { q += l; continue; }
            if (l == 2 && q[0] == '.' && q[1] == '.') { while (k > 2 && o[k - 1] != '\\') k--; if (k > 2) k--; q += l; continue; }
            o[k++] = '\\'; memcpy(o + k, q, l); k += l; q += l;
        }
        if (k == 2) o[k++] = '\\';
        o[k] = 0; strcpy(b, o);
    }
    if ((int)strlen(b) + 1 > n) return (int32_t)strlen(b) + 1;
    memcpy((void *)(uintptr_t)(uint32_t)buf, b, strlen(b) + 1);
    if (filepart) { char *z = strrchr(b, '\\'); *(uint32_t *)(uintptr_t)(uint32_t)filepart = z && z[1] ? (uint32_t)buf + (uint32_t)(z + 1 - b) : 0; }
    return (int32_t)strlen(b);
}

/* ---- system info ---- */
int32_t GetSystemInfo(int32_t out) {
    if (out) {
        uint32_t *o = (uint32_t *)(uintptr_t)(uint32_t)out;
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
int32_t GetLogicalProcessorInformation(int32_t buf, int32_t retlen) {
    /* Two logical processors, matching GetSystemInfo's dwNumberOfProcessors. */
    const uint32_t n = 2, need = n * 16;
    uint32_t have = retlen ? *(uint32_t *)(uintptr_t)(uint32_t)retlen : 0;
    if (retlen) *(uint32_t *)(uintptr_t)(uint32_t)retlen = need;
    if (!buf || !retlen || have < need) {
        SetLastError(122); /* ERROR_INSUFFICIENT_BUFFER */
        return 0;
    }
    memset((void *)(uintptr_t)(uint32_t)buf, 0, need);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t *e = (uint32_t *)(uintptr_t)(uint32_t)(buf + i * 16);
        e[0] = 1u << i;   /* ProcessorMask */
        e[1] = 0;         /* Relationship = RelationProcessorCore */
    }
    return 1;
}
int32_t GetVersion(void) { return 0x23F00206; }   /* 6.02.9200 */
int32_t GetVersionExA(int32_t out) {
    if (out) {
        uint32_t *o = (uint32_t *)(uintptr_t)(uint32_t)out;
        o[0] = 276;
        o[1] = 6; o[2] = 1; o[3] = 7601; o[4] = 2;   /* VER_PLATFORM_WIN32_NT, Windows 7 SP1 */
        ((char *)(uintptr_t)(uint32_t)out)[20] = 0;
    }
    return 1;
}
int32_t IsProcessorFeaturePresent(int32_t f) { (void)f; return 1; }
static int32_t put_systemtime(int32_t out, int local) {
    struct timeval tv; gettimeofday(&tv, NULL);
    struct tm g; time_t t = tv.tv_sec;
    if (local) localtime_r(&t, &g); else gmtime_r(&t, &g);
    /* SYSTEMTIME: year, month, day of week, day, hour, minute, second, milliseconds */
    const uint16_t v[8] = {(uint16_t)(g.tm_year + 1900), (uint16_t)(g.tm_mon + 1), (uint16_t)g.tm_wday, (uint16_t)g.tm_mday,
                           (uint16_t)g.tm_hour, (uint16_t)g.tm_min, (uint16_t)(g.tm_sec > 59 ? 59 : g.tm_sec), (uint16_t)(tv.tv_usec / 1000)};
    if (out) memcpy((void *)(uintptr_t)(uint32_t)out, v, sizeof v);
    return 0;
}
int32_t GetSystemTime(int32_t out) { return put_systemtime(out, 0); }
int32_t GetLocalTime(int32_t out) { return put_systemtime(out, 1); }
int32_t IsDebuggerPresent(void) { return 0; }
int32_t OutputDebugStringA(int32_t s) {
    const char *p = (const char *)(uintptr_t)(uint32_t)s;
    if (p) w32_log("ODS: %s", p);
    return 0;
}
int32_t SetUnhandledExceptionFilter(int32_t f) { (void)f; return 0; }
int32_t UnhandledExceptionFilter(int32_t p) { (void)p; return 1; }
int32_t RaiseException(int32_t code, int32_t flags, int32_t nargs, int32_t args) {
    w32_log("RaiseException code %#x pc=%#llx", code, (unsigned long long)_asm_program_counter);
    if ((uint32_t)code == 0xe06d7363u) {   /* the game's assert handler throws; its arguments sit further up the stack */
        const uint32_t *f = (const uint32_t *)(uintptr_t)esp;
        for (int i = 0; i < 64; i++)
            if (f[i] > 0x400000 && f[i] < 0x700000 && !strncmp((const char *)(uintptr_t)f[i], "\\project\\", 9)) {
                w32_log("  assert %s:%u: %s", (const char *)(uintptr_t)f[i], f[i + 1], (const char *)(uintptr_t)f[i - 1]);
                break;
            }
    }
    if ((uint32_t)code == 0x406D1388u) return 0;    /* SetThreadName: the handler only resumes */
    (void)flags; (void)nargs; (void)args;
    return 0;
}
int32_t RtlUnwind(int32_t a, int32_t b, int32_t c, int32_t d) { (void)a;(void)b;(void)c;(void)d; return 0; }
int32_t SetConsoleCtrlHandler(int32_t f, int32_t add) { (void)f; (void)add; return 1; }
int32_t TerminateProcess(int32_t h, int32_t code) { (void)h; w32_log("TerminateProcess(%d)", code); _exit(0); return 0; }
int32_t ExitProcess(int32_t code) { uint32_t *sp=(uint32_t*)(uintptr_t)esp; w32_log("ExitProcess(%d) pc=%#llx esp=%#x stack=%#x,%#x,%#x,%#x,%#x,%#x", code, (unsigned long long)_asm_program_counter, esp, sp?sp[0]:0,sp?sp[1]:0,sp?sp[2]:0,sp?sp[3]:0,sp?sp[4]:0,sp?sp[5]:0); { void w32_stack_codes(int); if (code) w32_stack_codes(3000); } _exit(code); return 0; }
int32_t SwitchToThread(void) { sched_yield(); return 1; }
int32_t GetStartupInfoA(int32_t out) { if (out) memset((void *)(uintptr_t)(uint32_t)out, 0, 68); return 0; }
int32_t GetStartupInfoW(int32_t out) { if (out) memset((void *)(uintptr_t)(uint32_t)out, 0, 104); return 0; }

/* ---- interlocked ---- */
int32_t InterlockedIncrement(int32_t p) { return (int32_t)__atomic_add_fetch((int *)p ? (int *)(uintptr_t)(uint32_t)p : 0, 1, __ATOMIC_SEQ_CST); }
int32_t InterlockedDecrement(int32_t p) { return (int32_t)__atomic_sub_fetch((int *)(uintptr_t)(uint32_t)p, 1, __ATOMIC_SEQ_CST); }
int32_t InterlockedExchange(int32_t p, int32_t v) { return (int32_t)__atomic_exchange_n((int *)(uintptr_t)(uint32_t)p, (int)v, __ATOMIC_SEQ_CST); }
int32_t InterlockedCompareExchange(int32_t p, int32_t a, int32_t b) {
    int expected = (int)b;
    __atomic_compare_exchange_n((int *)(uintptr_t)(uint32_t)p, &expected, (int)a, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
int32_t InterlockedExchangeAdd(int32_t p, int32_t v) { return (int32_t)__atomic_fetch_add((int *)(uintptr_t)(uint32_t)p, (int)v, __ATOMIC_SEQ_CST); }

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
    if (!sub) return 87;   /* ERROR_INVALID_PARAMETER */
    w32_a2u((uint32_t)sub, b, sizeof b);
    canon_key(b, c, sizeof c);
    int known = 0;
    if (!strncasecmp(c, "HARDWARE/DESCRIPTION/System/CentralProcessor/", 45)) {
        known = (c[45] == '0' && c[46] == 0);        /* only CPU 0 exists */
    } else if (!strncasecmp(c, "Software/Crytek", 15) ||
               !strncasecmp(c, "Software/Microsoft/Windows", 26) ||
               !strncasecmp(c, "Software/eSellerate", 19) ||
               !strncasecmp(c, "Software/Raptisoft", 18) ||
               !strncasecmp(c, "SYSTEM/", 7) || !strncasecmp(c, "Software/Classes", 16) ||
               !strcmp(c, "HARDWARE/DESCRIPTION/System")) {
        known = 1;
    }
    if (w32_verbose > 1) w32_log("RegOpenKeyExA(%s) -> %s", c, known ? "OK" : "NOT_FOUND");
    if (!known) return 2;   /* ERROR_FILE_NOT_FOUND: stops enumeration loops cleanly */
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0x70000001;
    return 0;
}
int32_t RegCreateKeyExA(int32_t hkey, int32_t sub, int32_t r, int32_t cls, int32_t opt, int32_t sam,
                        int32_t sa, int32_t out, int32_t disp) {
    (void)hkey; (void)r; (void)cls; (void)opt; (void)sam; (void)sa;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0x70000001;
    if (disp) *(uint32_t *)(uintptr_t)(uint32_t)disp = 1;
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
    memcpy(regs[i].value, (const void *)(uintptr_t)(uint32_t)data, copy);
    return 0;
}
int32_t RegQueryValueExA(int32_t hkey, int32_t name, int32_t res, int32_t type, int32_t data, int32_t len) {
    (void)hkey; (void)res;
    char k[256], n[128];
    w32_a2u((uint32_t)name, n, sizeof n);
    canon_key("Software/Crytek/FarCry3", k, sizeof k);
    uint32_t i = reg_find(k, n);
    if (i == (uint32_t)-1) {
        if (!strcmp(n, "~MHz")) {                      /* CPU speed: plausible 3 GHz DWORD */
            if (type) *(uint32_t *)(uintptr_t)(uint32_t)type = 4; /* REG_DWORD */
            if (len) *(uint32_t *)(uintptr_t)(uint32_t)len = 4;
            if (data) { uint32_t mhz = 3000; memcpy((void *)(uintptr_t)(uint32_t)data, &mhz, 4); }
            return 0;
        }
        return 2;                                       /* ERROR_FILE_NOT_FOUND: let the game use defaults */
    }
    uint32_t nbytes = (uint32_t)strlen(regs[i].value) + 1;
    if (type) *(uint32_t *)(uintptr_t)(uint32_t)type = regs[i].type;
    if (len) *(uint32_t *)(uintptr_t)(uint32_t)len = nbytes;
    if (data) memcpy((void *)(uintptr_t)(uint32_t)data, regs[i].value, nbytes);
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
    if (c && pthread_mutex_trylock(&c->m)) {
        extern int w32_d3d_mt; void w32_d3d_yield(int);
        if (w32_d3d_mt) w32_d3d_yield(1);        /* its holder may be waiting for the Direct3D device */
        pthread_mutex_lock(&c->m);
    }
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
