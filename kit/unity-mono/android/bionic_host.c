/* bionic_host.c - emulated Android run: loads libcolonists.so like GameActivity does (System.loadLibrary, native method on a
 * non-main thread) with a JNI table that has only the string functions the entry point uses. bionic_host <so> <datadir> <log> */
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
static const char *gs(JNIEnv *e, jstring s, jboolean *c) { (void)e; if (c) *c = 0; return (const char *)s; }
static void rs(JNIEnv *e, jstring s, const char *c) { (void)e; (void)s; (void)c; }
static struct JNINativeInterface tab; static const struct JNINativeInterface *envp = &tab;
static char **av; static void (*run)(JNIEnv *, jclass, jstring, jstring);
static void *th(void *a) { run((JNIEnv *)&envp, 0, (jstring)av[2], (jstring)av[3]); return a; }
int main(int c, char **v) {
    if (c < 4) return 2;
    av = v; tab.GetStringUTFChars = gs; tab.ReleaseStringUTFChars = rs;
    void *h = dlopen(v[1], RTLD_NOW); if (!h) { fprintf(stderr, "[host] dlopen: %s\n", dlerror()); return 3; }
    run = (void (*)(JNIEnv *, jclass, jstring, jstring))dlsym(h, "Java_org_recomp_colonists_GameActivity_nativeRun");
    if (!run) { fprintf(stderr, "[host] no nativeRun\n"); return 3; }
    fprintf(stderr, "[host] loaded, starting the game thread\n");
    pthread_t t; pthread_create(&t, 0, th, 0); pthread_join(t, 0); return 0;
}
