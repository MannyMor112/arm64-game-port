/* d3d9_mt.inc - a device created with D3DCREATE_MULTITHREADED and used by several threads (a loading screen that is drawn while the main
 * thread creates the level's textures and buffers). A GL context is current on one thread only, so the device has an owner. Nothing changes
 * hands while one thread uses it alone; when another one waits, the owner gives it away after Present, before anything that may block, or
 * when it has had it for 2 ms. imports32.c calls enter/leave around every Direct3D call and `yield` before every other import. */
int w32_d3d_mt;                                             /* set by CreateDevice */
int w32_d3d_waiting;                                        /* threads that want the device */
static pthread_mutex_t mt_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t mt_cond = PTHREAD_COND_INITIALIZER;
static int mt_owned, mt_grant; static int64_t mt_since; static unsigned mt_moves;
static __thread int mt_mine;
static int64_t mt_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000LL + t.tv_nsec; }
void w32_d3d_enter(void) {
    if (mt_mine) return;
    pthread_mutex_lock(&mt_lock);
    if (mt_owned || mt_grant) {
        __atomic_add_fetch(&w32_d3d_waiting, 1, __ATOMIC_RELAXED);
        do {
            struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += 10;
            if (pthread_cond_timedwait(&mt_cond, &mt_lock, &t)) w32_log("D3D9: a thread has waited 10 s for the device");
        } while (mt_owned);
        __atomic_sub_fetch(&w32_d3d_waiting, 1, __ATOMIC_RELAXED);
        mt_grant = 0; mt_moves++;
    }
    mt_owned = mt_mine = 1; mt_since = mt_now();
    pthread_mutex_unlock(&mt_lock);
    gles_make_current();
}
static void mt_release(void) {
    if (!mt_mine) return;
    if (gles_tls_bound) {
#ifdef __ANDROID__
        SDL_GL_MakeCurrent(g_sdl_window, NULL);
#else
        eglMakeCurrent(gl.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
#endif
        gles_tls_bound = 0;
    }
    pthread_mutex_lock(&mt_lock);
    mt_owned = mt_mine = 0; mt_grant = w32_d3d_waiting > 0;     /* a thread that waits goes before the one that just had it */
    pthread_cond_signal(&mt_cond);
    pthread_mutex_unlock(&mt_lock);
}
/* now = this call may block, or the thread is about to end */
void w32_d3d_yield(int now) { if (mt_mine && (now || mt_now() - mt_since > 2000000)) mt_release(); }
