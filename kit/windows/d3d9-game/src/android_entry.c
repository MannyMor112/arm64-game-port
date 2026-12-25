/* android_entry.c - SDL_main and the JNI input hooks of the in-process Android build. */
#if defined(__ANDROID__)
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "w32/w32_pad.h"
extern int w32_run(const char *gamedir, int watchdog_seconds);
extern int w32_key_hold[256];

__attribute__((visibility("default"))) int SDL_main(int argc, char **argv) {
    (void)argc; (void)argv;
    const char *logf = getenv("HB_LOGFILE"), *d = getenv("HB_GAMEDIR"), *w = getenv("HB_WATCHDOG");
    if (logf && *logf) {
        if (freopen(logf, "a", stderr)) setvbuf(stderr, NULL, _IONBF, 0);
        if (freopen(logf, "a", stdout)) setvbuf(stdout, NULL, _IONBF, 0);
    }
    fprintf(stderr, "[port] SDL_main pid=%d gamedir=%s\n", (int)getpid(), d ? d : ".");
    int r = w32_run(d && *d ? d : ".", w ? atoi(w) : 0);
    fprintf(stderr, "[port] game returned %d\n", r);
    return r;
}
__attribute__((visibility("default"))) void JNICALL
Java_org_recomp_tmnt2_GameActivity_nativePad(JNIEnv *env, jclass cls, jint i, jint buttons, jfloat lx, jfloat ly, jfloat rx, jfloat ry) {
    (void)env; (void)cls;
    if (i < 0 || i >= W32_MAX_PADS) return;
    W32Pad *p = &w32_pads[i];
    p->axis[0] = lx; p->axis[1] = ly; p->axis[2] = rx; p->axis[3] = ry;
    p->buttons = (uint32_t)buttons;
}
__attribute__((visibility("default"))) void JNICALL
Java_org_recomp_tmnt2_GameActivity_nativeKey(JNIEnv *env, jclass cls, jint dik, jboolean down) {
    (void)env; (void)cls;
    if (dik >= 0 && dik < 256) w32_key_hold[dik] = down ? 0x80 : 0;
}
#endif
