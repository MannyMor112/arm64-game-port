/* inapp_dlopen_host.c - hosted-process harness for the Android in-app path (Phase 6), no emulator and no exec.
 *
 * It does what SDLActivity does on the device, minus the Java and the Android surface:
 *   1. dlopen libSDL2-2.0.so.0 with RTLD_GLOBAL (SDLActivity's System.loadLibrary("SDL2")),
 *   2. start N spinner threads (ART always has other threads; the game must not care),
 *   3. dlopen the game .so from a *non-main* thread (SDLActivity calls SDL_main on "SDLThread"),
 *   4. check /proc/self/maps for the x86 image window at B, then call SDL_main(argc, argv) with argv[0]="SDL_app"
 *      (exactly what SDL's nativeRunMain builds).
 *
 * The game ends in exit(), so the process exit status is the game's - the same contract as the ":inapp" probe.
 *
 * Usage: inapp_dlopen_host --so PATH [--threads N] [--no-sdl] -- <game args...>
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#define IMAGE_BASE 0x2000000000UL
#ifdef __BIONIC__
#define HOST_SDL_LIB "libSDL2.so"
#else
#define HOST_SDL_LIB "libSDL2-2.0.so.0"
#endif

static const char *g_so;
static int g_argc;
static char **g_argv;
static int g_rc = -1;

static void report_image_mapping(void)
{
    FILE *f = fopen("/proc/self/maps", "r");
    char line[512];
    int found = 0;
    while (f && fgets(line, sizeof line, f)) {
        if (strncmp(line, "2000000000-", 11) == 0) {
            fprintf(stderr, "[host] image window mapping: %s", line);
            found = 1;
            break;
        }
    }
    if (f) fclose(f);
    if (!found) fprintf(stderr, "[host] WARNING: nothing mapped at 0x%lx (image not at B)\n", IMAGE_BASE);
}

static void *spinner(void *p)
{
    volatile unsigned long x = 0;
    (void)p;
    while (1) x++;              /* mimics ART's compiler/GC threads */
    return NULL;
}

static void *caller(void *p)
{
    (void)p;
    void *h = dlopen(g_so, RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        fprintf(stderr, "[host] dlopen(%s) FAILED: %s\n", g_so, dlerror());
        return NULL;
    }
    fprintf(stderr, "[host] dlopen OK (constructors ran)\n");
    report_image_mapping();
    int (*entry)(int, char **) = (int (*)(int, char **))(void *)dlsym(h, "SDL_main");
    if (!entry) {
        fprintf(stderr, "[host] dlsym(SDL_main) FAILED: %s\n", dlerror());
        return NULL;
    }
    fprintf(stderr, "[host] calling SDL_main(argc=%d) on thread %ld (pid %d)\n",
            g_argc, (long)syscall(SYS_gettid), (int)getpid());
    g_rc = entry(g_argc, g_argv);
    fprintf(stderr, "[host] SDL_main returned %d without exit()\n", g_rc);
    return NULL;
}

/* Stands in for ART/framework atexit handlers and static destructors: the game's exit must NOT run them inside an
   app process (S23 :inapp probe died with SIGABRT after -version, 2026-12-03). */
static void host_atexit_marker(void) { fprintf(stderr, "[host] HOST ATEXIT HANDLER RAN (game exit ran process destructors)\n"); }

int main(int argc, char **argv)
{
    int threads = 3, no_sdl = 0, i;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--so") && i + 1 < argc) g_so = argv[++i];
        else if (!strcmp(argv[i], "--threads") && i + 1 < argc) threads = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--no-sdl")) no_sdl = 1;
        else if (!strcmp(argv[i], "--")) { i++; break; }
        else { fprintf(stderr, "usage: %s --so PATH [--threads N] [--no-sdl] -- <game args...>\n", argv[0]); return 64; }
    }
    if (!g_so) { fprintf(stderr, "missing --so\n"); return 64; }
    atexit(host_atexit_marker);

    /* SDLActivity loads SDL2 before the game library; RTLD_GLOBAL so the game's dlsym(RTLD_DEFAULT) lookups see it */
    if (!no_sdl) {
        void *sdl = dlopen(HOST_SDL_LIB, RTLD_NOW | RTLD_GLOBAL);
        if (!sdl) {
            fprintf(stderr, "[host] dlopen(%s) failed: %s\n", HOST_SDL_LIB, dlerror());
            return 65;
        }
        fprintf(stderr, "[host] SDL2 loaded (RTLD_GLOBAL)\n");
    }

    /* argv[0] is "SDL_app" on Android (SDL's nativeRunMain), then the arguments from SDLActivity.getArguments() */
    int extra = argc - i;
    g_argc = extra + 1;
    g_argv = calloc((size_t)g_argc + 1, sizeof(char *));
    if (!g_argv) return 70;
    g_argv[0] = (char *)"SDL_app";
    for (int k = 0; k < extra; k++) g_argv[k + 1] = argv[i + k];

    for (int t = 0; t < threads; t++) {
        pthread_t th;
        if (pthread_create(&th, NULL, spinner, NULL) == 0) pthread_detach(th);
    }
    fprintf(stderr, "[host] %d spinner threads running\n", threads);

    pthread_t t;
    if (pthread_create(&t, NULL, caller, NULL) != 0) { fprintf(stderr, "[host] pthread_create failed\n"); return 71; }
    pthread_join(t, NULL);
    return g_rc == -1 ? 1 : g_rc;
}
