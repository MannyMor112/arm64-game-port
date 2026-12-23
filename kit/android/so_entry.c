/* so_entry.c - exports of libalienarena.so: SDL_main (run on SDL's thread by SDLActivity) + the touch layer's JNI calls. */
#include "cd_rt.h"
#include <jni.h>
#include <stdlib.h>
#include <unistd.h>
extern char **environ;
void aa_inject(int type, int a, int b);
extern volatile int aa_grabbed;
__attribute__((visibility("default"))) int SDL_main(int argc, char **argv) {
    cd_exit_without_destructors = 1;
    const char *dd = getenv("AA_DATADIR");          /* the game finds data1/ and arena/ relative to the CWD */
    if (dd && chdir(dd) != 0) cd_log("chdir(%s) failed", dd);
    return cd_run_x86_start(argc, argv, environ);
}
/* one pair per Java package that ships this library: a JNI name contains the package, so a renamed app id needs its own
 * exports (the Play build 5 bundle had only org.recomp.aa -> UnsatisfiedLinkError on the first touch) */
#define AA_JNI(PKG) \
__attribute__((visibility("default"))) void Java_##PKG##_AAActivity_nativeInput(JNIEnv *env, jclass cls, jint type, jint a, jint b) { \
    (void)env; (void)cls; aa_inject(type, a, b); } \
__attribute__((visibility("default"))) jint Java_##PKG##_AAActivity_nativeGrabbed(JNIEnv *env, jclass cls) { \
    (void)env; (void)cls; return aa_grabbed; }
AA_JNI(org_recomp_aa)
AA_JNI(io_github_mannymor112_alienarena)
