/* col_alsa.c - the 20 ALSA functions FMOD dlopen()s from libasound.so.2, playback only.
 * Android: AAudio (blocking writes). Linux with COL_PCM_OUT=<file>: raw samples to a file, paced in real time, so sound can
 * be verified without a sound card. */
#define _GNU_SOURCE
#include "cd_rt.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#endif
typedef unsigned long uframes; typedef long sframes;
enum { S16 = 2, S32 = 10, FLT = 14 };
typedef struct { int fmt, ch; unsigned rate; uframes buf, per; } HW;
typedef struct {
    HW h; int open; unsigned long total; struct timespec t0;
#ifdef __ANDROID__
    AAudioStream *s;
#else
    FILE *f;
#endif
} PCM;
__attribute__((unused)) static size_t fsz(const HW *h) { return (size_t)h->ch * (h->fmt == S16 ? 2 : 4); }

static int a_hint(int card, const char *iface, void ***out) { (void)card; (void)iface; void **v = calloc(2, sizeof *v); v[0] = (void *)"default"; *out = v; return 0; }
static char *a_get_hint(const void *h, const char *id) { (void)h; if (!strcmp(id, "NAME")) return strdup("default"); if (!strcmp(id, "DESC")) return strdup("Default output"); return strdup("Output"); }
static int a_free_hint(void **v) { free(v); return 0; }
static int a_open(PCM **p, const char *name, int stream, int mode) { (void)mode; if (stream != 0) return -ENODEV; *p = calloc(1, sizeof **p); cd_log("alsa: open %s", name ? name : "?"); return 0; }
static void dev_close(PCM *p) {
#ifdef __ANDROID__
    if (p->s) { AAudioStream_requestStop(p->s); AAudioStream_close(p->s); p->s = 0; }
#else
    if (p->f) { fclose(p->f); p->f = 0; }
#endif
    p->open = 0;
}
static int a_close(PCM *p) { if (p) { dev_close(p); free(p); } return 0; }
static size_t a_hw_sizeof(void) { return 640; }                 /* same order as the real opaque struct */
static int a_hw_any(PCM *p, HW *h) { (void)p; memset(h, 0, sizeof *h); h->fmt = S16; h->ch = 2; h->rate = 48000; h->per = 512; h->buf = 2048; return 0; }
static int a_access(PCM *p, HW *h, int a) { (void)p; (void)h; return a == 3 ? 0 : -EINVAL; }              /* RW_INTERLEAVED */
static int a_format(PCM *p, HW *h, int f) { (void)p; if (f != S16 && f != FLT && f != S32) return -EINVAL; h->fmt = f; return 0; }
static int a_channels(PCM *p, HW *h, unsigned c) { (void)p; if (c < 1 || c > 2) return -EINVAL; h->ch = (int)c; return 0; }
static int a_rate(PCM *p, HW *h, unsigned r, int d) { (void)p; (void)d; h->rate = r; return 0; }
static int a_bufnear(PCM *p, HW *h, uframes *v) { (void)p; if (*v < 256) *v = 256; h->buf = *v; return 0; }
static int a_pernear(PCM *p, HW *h, uframes *v, int *d) { (void)p; (void)d; if (*v < 64) *v = 64; h->per = *v; return 0; }
static int a_hw(PCM *p, HW *h) { p->h = *h; cd_log("alsa: %u Hz %d ch format %d buffer %lu period %lu", h->rate, h->ch, h->fmt, h->buf, h->per); return 0; }
static int a_prepare(PCM *p) {
    if (p->open) return 0;
#ifdef __ANDROID__
    AAudioStreamBuilder *b; aaudio_result_t r = AAudio_createStreamBuilder(&b); if (r) return -EIO;
    AAudioStreamBuilder_setFormat(b, p->h.fmt == S16 ? AAUDIO_FORMAT_PCM_I16 : AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(b, p->h.ch); AAudioStreamBuilder_setSampleRate(b, (int)p->h.rate);
    AAudioStreamBuilder_setBufferCapacityInFrames(b, (int)p->h.buf);
    r = AAudioStreamBuilder_openStream(b, &p->s); AAudioStreamBuilder_delete(b);
    if (r) { cd_log("aaudio open failed: %s", AAudio_convertResultToText(r)); p->s = 0; return -EIO; }
    AAudioStream_setBufferSizeInFrames(p->s, (int)p->h.buf);
    r = AAudioStream_requestStart(p->s); cd_log("aaudio: started (%s), rate %d", AAudio_convertResultToText(r), AAudioStream_getSampleRate(p->s));
#else
    const char *f = getenv("COL_PCM_OUT"); if (f) p->f = fopen(f, "wb");
#endif
    clock_gettime(CLOCK_MONOTONIC, &p->t0); p->total = 0; p->open = 1; return 0;
}
static sframes a_writei(PCM *p, const void *d, uframes n) {
    if (!p->open && a_prepare(p)) return -EIO;
#ifdef __ANDROID__
    if (!p->s) return -EIO;
    int col_host_paused(void); if (col_host_paused()) { usleep((useconds_t)(n * 1000000 / p->h.rate)); return (sframes)n; }     /* app not visible: silent */
    static __thread float *tmp; static __thread uframes cap;
    if (p->h.fmt == S32) { if (cap < n) { tmp = realloc(tmp, n * (size_t)p->h.ch * 4); cap = n; } for (uframes i = 0; i < n * (uframes)p->h.ch; i++) tmp[i] = (float)((const int *)d)[i] / 2147483648.f; d = tmp; }
    aaudio_result_t r = AAudioStream_write(p->s, d, (int)n, 1000000000LL);
    if (r == AAUDIO_ERROR_DISCONNECTED) { dev_close(p); return a_prepare(p) ? -EIO : (sframes)n; }          /* headphones plugged/unplugged */
    return r < 0 ? -EPIPE : r;
#else
    if (p->f) { fwrite(d, fsz(&p->h), n, p->f); fflush(p->f); }
    p->total += n;
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    double played = (double)(t.tv_sec - p->t0.tv_sec) + (double)(t.tv_nsec - p->t0.tv_nsec) * 1e-9, ahead = (double)p->total / p->h.rate - played - (double)p->h.buf / p->h.rate;
    if (ahead > 0) usleep((useconds_t)(ahead * 1e6)); else if (ahead < -1) { p->t0 = t; p->total = 0; }
    return (sframes)n;
#endif
}
static sframes a_readi(PCM *p, void *d, uframes n) { (void)p; (void)d; (void)n; return -ENODEV; }
static int a_nonblock(PCM *p, int n) { (void)p; (void)n; return 0; }
static const char *a_strerror(int e) { return strerror(e < 0 ? -e : e); }

static const struct { const char *n; void *f; } T[] = {
    {"snd_device_name_hint", a_hint}, {"snd_device_name_get_hint", a_get_hint}, {"snd_device_name_free_hint", a_free_hint}, {"snd_pcm_open", a_open},
    {"snd_pcm_close", a_close}, {"snd_pcm_hw_params_sizeof", a_hw_sizeof}, {"snd_pcm_hw_params_any", a_hw_any}, {"snd_pcm_hw_params_set_access", a_access},
    {"snd_pcm_hw_params_set_format", a_format}, {"snd_pcm_hw_params_set_channels", a_channels}, {"snd_pcm_hw_params_set_rate", a_rate},
    {"snd_pcm_hw_params_set_buffer_size_near", a_bufnear}, {"snd_pcm_hw_params_set_period_size_near", a_pernear}, {"snd_pcm_hw_params", a_hw},
    {"snd_pcm_prepare", a_prepare}, {"snd_pcm_writei", a_writei}, {"snd_pcm_readi", a_readi}, {"snd_pcm_nonblock", a_nonblock}, {"snd_strerror", a_strerror},
};
void *col_alsa_sym(const char *n) { for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) if (!strcmp(T[i].n, n)) return T[i].f; return 0; }
