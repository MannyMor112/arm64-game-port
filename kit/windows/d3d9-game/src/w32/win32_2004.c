#define _GNU_SOURCE
/* win32_2004.c - Windows calls that a multi-DLL engine of 2004 (run 11) needs beyond the shared runtime. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../w32.h"
#define G(t, a) ((t *)(uintptr_t)(uint32_t)(a))
void w32_a2u(uint32_t asrc, char *dst, size_t cap);
void w32_path_a(uint32_t gpath, char *out, size_t cap);
int32_t ReadFile(int32_t h, int32_t buf, int32_t n, int32_t got, int32_t ov);
int32_t GetLastError(void); int32_t SetLastError(int32_t e);
int32_t WaitForSingleObject(int32_t h, int32_t ms);
int32_t w32_old_SleepEx(int32_t ms, int32_t alert);
int32_t GetCurrentDirectoryA(int32_t n, int32_t buf);

int32_t fc_ret_err(void) { return 6; }                          /* MMSYSERR_NODRIVER / nonzero = failure */

/* ---- ReadFileEx: done synchronously, the completion routine runs in the issuing thread's next alertable wait ---- */
typedef struct { uint32_t fn, err, n, ov; } apc;
static __thread apc apcs[256]; static __thread unsigned apc_r, apc_w;
static int run_apcs(void) {
    int n = 0;
    while (apc_r != apc_w) { apc a = apcs[apc_r++ & 255]; w32_call_guest3((int32_t)a.fn, (int32_t)a.err, (int32_t)a.n, (int32_t)a.ov); n++; }
    return n;
}
int32_t fc_ReadFileEx(int32_t h, int32_t buf, int32_t n, int32_t ov, int32_t fn) {
    if (apc_w - apc_r >= 256) w32_fatal("ReadFileEx: more than 256 completions pending");
    uint32_t got = 0;
    /* `got` lives on the host stack, so take the count from OVERLAPPED.InternalHigh instead of an out pointer */
    int32_t ok = ReadFile(h, buf, n, 0, ov);
    uint32_t err = ok ? 0 : (uint32_t)GetLastError();
    got = G(uint32_t, ov)[1];
    if (!ok) return 0;                                          /* EOF and bad handles fail at issue time, no completion */
    apcs[apc_w++ & 255] = (apc){(uint32_t)fn, err, got, (uint32_t)ov};
    return 1;
}
int32_t fc_SleepEx(int32_t ms, int32_t alert) {
    if (alert && run_apcs()) return 0xC0;                       /* WAIT_IO_COMPLETION */
    return w32_old_SleepEx(ms, alert);
}
int32_t fc_WaitForSingleObjectEx(int32_t h, int32_t ms, int32_t alert) {
    if (alert && run_apcs()) return 0xC0;
    return WaitForSingleObject(h, ms);
}

/* ---- strings ---- */
int32_t fc_lstrcpyA(int32_t d, int32_t s) { strcpy(G(char, d), G(char, s)); return d; }
int32_t fc_lstrcatA(int32_t d, int32_t s) { strcat(G(char, d), G(char, s)); return d; }
int32_t fc_lstrcpynA(int32_t d, int32_t s, int32_t n) { if (n > 0) { snprintf(G(char, d), (size_t)n, "%s", G(char, s)); } return d; }
int32_t fc_CompareStringA(int32_t lc, int32_t fl, int32_t a, int32_t na, int32_t b, int32_t nb) {
    (void)lc; const char *x = G(char, a), *y = G(char, b);
    if (na < 0) na = (int32_t)strlen(x); if (nb < 0) nb = (int32_t)strlen(y);
    for (int i = 0; i < na && i < nb; i++) {
        int p = (uint8_t)x[i], q = (uint8_t)y[i];
        if (fl & 1) { p = tolower(p); q = tolower(q); }
        if (p != q) return p < q ? 1 : 3;
    }
    return na == nb ? 2 : na < nb ? 1 : 3;
}

/* ---- files and folders ---- */
int32_t fc_CompareFileTime(int32_t a, int32_t b) {
    uint64_t x, y; memcpy(&x, G(void, a), 8); memcpy(&y, G(void, b), 8); return x < y ? -1 : x > y;
}
int32_t fc_LocalFileTimeToFileTime(int32_t in, int32_t out) { memcpy(G(void, out), G(void, in), 8); return 1; }
int32_t fc_LockFile(void) { return 1; }
int32_t fc_UnlockFile(void) { return 1; }
int32_t fc_VirtualLock(void) { return 1; }
int32_t fc_OpenFile(int32_t name, int32_t of, int32_t mode) { (void)of; (void)mode; w32_log("OpenFile(%s): not supported", G(char, name)); return -1; }
int32_t fc_GetDriveTypeA(int32_t p) { (void)p; return 3; }      /* fixed disk: no CD drive exists */
int32_t fc_GetDriveTypeW(int32_t p) { (void)p; return 3; }
int32_t fc_GetLogicalDrives(void) { return 4; }                 /* C: */
int32_t fc_GetVolumeInformationA(int32_t root, int32_t name, int32_t nn, int32_t ser, int32_t mcl, int32_t fl, int32_t fs, int32_t nfs) {
    (void)root; if (name && nn > 0) *G(char, name) = 0;
    if (ser) *G(uint32_t, ser) = 0x20040323; if (mcl) *G(uint32_t, mcl) = 255; if (fl) *G(uint32_t, fl) = 0;
    if (fs && nfs > 4) strcpy(G(char, fs), "NTFS"); return 1;
}
int32_t fc_GetSystemDirectoryA(int32_t buf, int32_t n) { const char *s = "C:\\WINDOWS\\system32"; if (n > 19) strcpy(G(char, buf), s); return 19; }
int32_t fc_GetCurrentDirectoryW(int32_t n, int32_t buf) {
    uint32_t t = w32_galloc(1024); int32_t l = GetCurrentDirectoryA(1024, (int32_t)t);
    if (l < n) for (int i = 0; i <= l; i++) G(uint16_t, buf)[i] = (uint8_t)G(char, t)[i];
    w32_gfree(t); return l < n ? l : l + 1;
}
int32_t fc_SetCurrentDirectoryW(int32_t p) { (void)p; w32_log("SetCurrentDirectoryW: not implemented"); return 0; }
int32_t fc_GetFullPathNameW(int32_t a, int32_t n, int32_t b, int32_t part) { (void)a; (void)n; (void)b; (void)part; w32_log("GetFullPathNameW: not implemented"); return 0; }
int32_t fc_MakeSureDirectoryPathExists(int32_t p) {
    char b[1024]; w32_path_a((uint32_t)p, b, sizeof b);
    for (char *c = b + 1; *c; c++) if (*c == '/') { *c = 0; mkdir(b, 0755); *c = '/'; }
    return 1;                                                   /* text after the last backslash is a file name */
}

/* ---- process, window ---- */
int32_t fc_CreateToolhelp32Snapshot(void) { return -1; }
int32_t fc_GetPriorityClass(int32_t p) { (void)p; return 0x20; }
int32_t fc_SetPriorityClass(int32_t p, int32_t c) { (void)p; (void)c; return 1; }
int32_t fc_SetEnvironmentVariableA(int32_t n, int32_t v) { if (v) setenv(G(char, n), G(char, v), 1); else unsetenv(G(char, n)); return 1; }
int32_t fc_GetUserNameA(int32_t buf, int32_t n) { if (*G(uint32_t, n) < 7) { *G(uint32_t, n) = 7; return 0; } strcpy(G(char, buf), "Player"); *G(uint32_t, n) = 7; return 1; }
int32_t GetForegroundWindow(void);
int32_t fc_GetActiveWindow(void) { return GetForegroundWindow(); }
int32_t fc_IsWindow(int32_t h) { return h != 0; }
int32_t fc_InflateRect(int32_t r, int32_t dx, int32_t dy) { int32_t *q = G(int32_t, r); q[0] -= dx; q[1] -= dy; q[2] += dx; q[3] += dy; return 1; }

/* ---- CreateProcess: only a helper program lifted as a second native program (W54): W32_HELPER=fxc.exe=/path/to/fxc, or `fxc` next to this one.
 * It runs to the end before the call returns, so the process handle is an event that is already set. ---- */
#include <sys/wait.h>
#include <spawn.h>
extern char **environ;
const char *w32_gamedir(void);
int32_t CreateEventA(int32_t sa, int32_t manual, int32_t init, int32_t name);
int32_t fc_CreateProcessA(int32_t app, int32_t cmd, int32_t pa, int32_t ta, int32_t inh, int32_t fl, int32_t env, int32_t dir, int32_t si, int32_t pi) {
    (void)pa; (void)ta; (void)inh; (void)fl; (void)env; (void)dir; (void)si; (void)app;
    const char *c = cmd ? G(char, cmd) : ""; char exe[1024], line[2100];
    const char *hp = getenv("W32_HELPER"), *eq = hp ? strchr(hp, '=') : NULL; char hn[64] = "fxc.exe";
    if (eq) snprintf(hn, sizeof hn, "%.*s", (int)(eq - hp), hp);
    if (!strcasestr(c, hn)) { w32_log("CreateProcess(%s): not supported", c); SetLastError(2); return 0; }
    if (eq) snprintf(exe, sizeof exe, "%s", eq + 1);
    else { ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 8); if (n < 0) return 0; exe[n] = 0; char *s = strrchr(exe, '/'); strcpy(s + 1, "fxc"); }
    snprintf(line, sizeof line, "W32_CMDLINE=%s", c);
    char *ev[256]; int k = 0; for (char **p = environ; *p && k < 250; p++) if (strncmp(*p, "W32_", 4)) ev[k++] = *p;
    ev[k++] = line; ev[k] = 0;
    char *av[] = {exe, (char *)w32_gamedir(), "0", 0}; pid_t pid; int st = -1;
    posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", 1, 0); posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", 1, 0);
    int r = posix_spawn(&pid, exe, &fa, 0, av, ev); posix_spawn_file_actions_destroy(&fa);
    if (r) { static int once; if (!once++) w32_log("helper program %s: %s", exe, strerror(r)); SetLastError(2); return 0; }
    waitpid(pid, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st)) w32_log("helper program status %#x for: %s", st, c);
    if (pi) { uint32_t *p = G(uint32_t, pi); p[0] = (uint32_t)CreateEventA(0, 1, 1, 0); p[1] = (uint32_t)CreateEventA(0, 1, 1, 0); p[2] = (uint32_t)pid; p[3] = (uint32_t)pid; }
    return 1;
}
/* multi-image/link_host.sh writes a stub that lands here for every direct target nothing lifted: say which one instead of failing at link time */
int32_t w32_unlifted_sym(const char *sym) {
    extern __thread volatile uint32_t esp;
    w32_log("UNLIFTED direct target %s, guest return %#x", sym, *G(uint32_t, esp)); esp += 4; return 0;
}
