/* tmnt_extra.c - Win32 surface Battle Nexus needs beyond the shared shims: multimedia timers, INI files, misc. */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "w32.h"

extern __thread volatile uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
int32_t *__ij_resolve(uint32_t target);
int32_t SetEvent(int32_t h);
void w32_path_a(uint32_t name, char *out, size_t cap);

/* call a guest stdcall/cdecl function with n stack arguments, preserving the caller's register bank */
int32_t w32_call_guest_n(uint32_t vma, int n, const uint32_t *args) {
    uint32_t sp = esp, bx = ebx, si = esi, di = edi, bp = ebp;
    uint32_t nsp = ((sp - 4u * (uint32_t)n) & ~15u) - 4u;
    uint32_t *f = (uint32_t *)(uintptr_t)nsp;
    f[0] = 0xCBCB0000u;
    for (int i = 0; i < n; i++) f[1 + i] = args[i];
    esp = nsp;
    ((int32_t (*)(void))__ij_resolve(vma))();
    esp = sp; ebx = bx; esi = si; edi = di; ebp = bp;
    return (int32_t)eax;
}

/* ---- winmm timers ---- */
/* One thread runs every callback, as winmm does. Ids are never reused, so a callback may kill its own timer and
 * start the next one (CRI re-arms a one-shot timer this way every frame). */
typedef struct { uint32_t id, cb, user; int periodic, event; int64_t period, due; } mmtimer;
#define MAX_TIMERS 32
static mmtimer timers[MAX_TIMERS];
static uint32_t timer_next = 1;
static int timer_running;
static pthread_mutex_t timer_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t timer_cv;
static int64_t mono_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static void *timer_main(void *arg) {
    (void)arg;
    w32_thread_setup();
    pthread_mutex_lock(&timer_lock);
    for (;;) {
        mmtimer *t = NULL;
        for (int i = 0; i < MAX_TIMERS; i++) if (timers[i].id && (!t || timers[i].due < t->due)) t = &timers[i];
        if (!t) { pthread_cond_wait(&timer_cv, &timer_lock); continue; }
        int64_t now = mono_ns();
        if (t->due > now) {
            struct timespec at = {t->due / 1000000000ll, (long)(t->due % 1000000000ll)};
            pthread_cond_timedwait(&timer_cv, &timer_lock, &at);
            continue;
        }
        mmtimer run = *t;
        if (t->periodic) { t->due += t->period; if (t->due < now - 100000000ll) t->due = now + t->period; }
        else t->id = 0;
        pthread_mutex_unlock(&timer_lock);
        if (run.event) SetEvent((int32_t)run.cb);
        else { uint32_t a[5] = {run.id, 0, run.user, 0, 0}; w32_call_guest_n(run.cb, 5, a); }
        pthread_mutex_lock(&timer_lock);
    }
    return NULL;
}
int32_t timeSetEvent(int32_t ms, int32_t res, int32_t cb, int32_t user, int32_t flags) {
    (void)res;
    int32_t id = 0;
    pthread_mutex_lock(&timer_lock);
    if (!timer_running) {
        pthread_condattr_t ca; pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
        pthread_cond_init(&timer_cv, &ca);
        pthread_t th;
        if (!pthread_create(&th, NULL, timer_main, NULL)) { pthread_detach(th); timer_running = 1; }
    }
    for (int i = 0; i < MAX_TIMERS && !id && timer_running; i++) if (!timers[i].id) {
        int64_t p = (ms > 0 ? ms : 1) * 1000000ll;
        timers[i] = (mmtimer){timer_next, (uint32_t)cb, (uint32_t)user, flags & 1, (flags & 0x30) != 0, p, mono_ns() + p};
        id = (int32_t)timer_next++;
        pthread_cond_signal(&timer_cv);
    }
    pthread_mutex_unlock(&timer_lock);
    if (id < 4) w32_log("timeSetEvent(%d ms, cb=%#x, flags=%#x) -> %d", ms, cb, flags, id);
    return id;
}
int32_t timeKillEvent(int32_t id) {
    int32_t r = 97;
    pthread_mutex_lock(&timer_lock);
    for (int i = 0; i < MAX_TIMERS; i++) if (id && timers[i].id == (uint32_t)id) { timers[i].id = 0; r = 0; }
    pthread_mutex_unlock(&timer_lock);
    return r;
}
int32_t timeBeginPeriod(int32_t p) { (void)p; return 0; }
int32_t timeEndPeriod(int32_t p) { (void)p; return 0; }

/* ---- INI files ---- */
static char *ini_load(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    char *b = malloc((size_t)n + 1); n = (long)fread(b, 1, (size_t)n, f); b[n] = 0; fclose(f); return b;
}
static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s); while (e > s && strchr(" \t\r\n", e[-1])) *--e = 0;
    return s;
}
int32_t GetPrivateProfileStringA(int32_t app, int32_t key, int32_t def, int32_t buf, int32_t n, int32_t file) {
    const char *a = (const char *)(uintptr_t)app, *k = (const char *)(uintptr_t)key;
    const char *val = def ? (const char *)(uintptr_t)def : "";
    char path[1024]; w32_path_a((uint32_t)file, path, sizeof path);
    char *text = ini_load(path), *save = NULL; int in = 0;
    if (text && a && k) for (char *l = strtok_r(text, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
        l = trim(l);
        if (*l == '[') { char *e = strchr(l, ']'); if (e) *e = 0; in = !strcasecmp(l + 1, a); continue; }
        char *eq = in ? strchr(l, '=') : NULL;
        if (eq) { *eq = 0; if (!strcasecmp(trim(l), k)) { val = trim(eq + 1); break; } }
    }
    w32_log("INI [%s] %s = \"%s\"", a ? a : "", k ? k : "", val);
    if (n > 0) snprintf((char *)(uintptr_t)buf, (size_t)n, "%s", val);
    free(text);
    return n > 0 ? (int32_t)strlen((char *)(uintptr_t)buf) : 0;
}
int32_t WritePrivateProfileStringA(int32_t app, int32_t key, int32_t val, int32_t file) {
    const char *a = (const char *)(uintptr_t)app, *k = (const char *)(uintptr_t)key, *v = (const char *)(uintptr_t)val;
    if (!a || !k) return 1;
    char path[1024]; w32_path_a((uint32_t)file, path, sizeof path);
    char *text = ini_load(path), *save = NULL; int in = 0, done = 0;
    char tmp[1040]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *o = fopen(tmp, "wb"); if (!o) { free(text); return 0; }
    if (text) for (char *l = strtok_r(text, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
        l = trim(l);
        if (*l == '[') {
            if (in && !done) { if (v) fprintf(o, "%s=%s\r\n", k, v); done = 1; }
            size_t al = strlen(a); in = !strncasecmp(l + 1, a, al) && l[1 + al] == ']';
        } else if (in && !done) {
            size_t kl = strlen(k);
            if (!strncasecmp(l, k, kl) && (l[kl] == '=' || l[kl] == ' ')) { if (v) fprintf(o, "%s=%s\r\n", k, v); done = 1; continue; }
        }
        if (*l) fprintf(o, "%s\r\n", l);
    }
    if (!done && v) { if (!in) fprintf(o, "[%s]\r\n", a); fprintf(o, "%s=%s\r\n", k, v); }
    fclose(o); free(text);
    return rename(tmp, path) == 0;
}

/* ---- small ones ---- */
int32_t GetThreadPriority(int32_t h) { (void)h; return 0; }
int32_t lstrcmpiA(int32_t a, int32_t b) { return strcasecmp((const char *)(uintptr_t)a, (const char *)(uintptr_t)b); }
int32_t GetDiskFreeSpaceA(int32_t root, int32_t spc, int32_t bps, int32_t fr, int32_t tot) {
    (void)root;
    if (spc) *(uint32_t *)(uintptr_t)spc = 8;
    if (bps) *(uint32_t *)(uintptr_t)bps = 512;
    if (fr) *(uint32_t *)(uintptr_t)fr = 4u << 20;
    if (tot) *(uint32_t *)(uintptr_t)tot = 8u << 20;
    return 1;
}
int32_t GetMenu(int32_t h) { (void)h; return 0; }
int32_t FindWindowA(int32_t c, int32_t t) { (void)c; (void)t; return 0; }
int32_t SetRect(int32_t r, int32_t l, int32_t t, int32_t rr, int32_t b) {
    int32_t *p = (int32_t *)(uintptr_t)r; p[0] = l; p[1] = t; p[2] = rr; p[3] = b; return 1;
}

/* The game lists modes above 1024x768 only when its graphics device object has the high-resolution flag (+0x34)
 * set, and nothing in the PC build sets it. The object is not published yet while it counts display modes, so
 * find it on the caller's stack. */
void tmnt_allow_hires(void) {
    uint32_t low = w32_guest_alloc(16);     /* the arena grows down: everything above is mapped */
    for (uint32_t a = esp; a < esp + 1024; a += 4) {
        uint32_t o = *(uint32_t *)(uintptr_t)a;
        if (o < low || o >= 0x70000000u || (o & 3)) continue;
        if (*(uint32_t *)(uintptr_t)o == 0x663d40u) { *(uint32_t *)(uintptr_t)(o + 0x34) = 1; return; }
    }
}
