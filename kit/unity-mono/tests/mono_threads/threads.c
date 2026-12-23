#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
static void* (*alloc)(void*);
static void* (*newstr)(void*,const char*); static void*dom;
static void fn(void*a){ for(int i=0;i<2000;i++) newstr(dom,"hello"); printf("thr %ld done\n",(long)a); fflush(stdout);}
int main(int c,char**v){ void*h=dlopen(v[1],RTLD_NOW|RTLD_GLOBAL); if(!h){puts(dlerror());return 1;}
#define S(n) dlsym(h,#n)
 ((void(*)(const char*))S(mono_set_assemblies_path))(v[2]);
 dom=((void*(*)(const char*,const char*))S(mono_jit_init_version))("t","v4.0.30319"); newstr=S(mono_string_new);
 for(long i=0;i<6;i++){ ((void*(*)(void*,void*,void*))S(mono_thread_create))(dom,fn,(void*)i); usleep(200000);}
 sleep(1); puts("OK"); fflush(stdout); _exit(0);}
