/* dsound.c - DirectSound on a software mixer.
 *
 * One mixer advances every playing buffer in real time, so guest code can use play cursors as its clock
 * (CRI Sofdec paces movies from them). Android: the data callback of an AAudio stream drives it (SDL is the fallback:
 * its AAudio driver writes with a 1 ms limit and drops what did not fit, W94). Host: a 10 ms thread does, and
 * W32_WAV=<path> records what would have been heard. The log has a SOUND line every 10 s: how fast the mixer ran
 * against the clock, the longest pause between two callbacks, and how often a ring buffer ran out of new data. */
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <SDL.h>
#include <aaudio/AAudio.h>
#include <dlfcn.h>
#endif
#include "w32.h"
#include "d9_slots.h"

extern const int w32_extra_base;
#define MAX_BUFS 1024
#define E_PARAM ((int32_t)0x80070057)
#define E_NOIFACE ((int32_t)0x80004002)

typedef struct { int refs; uint32_t guest, size, cap; } Pcm;   /* sample memory, shared by duplicates */
typedef struct {
    int used, device, refs, primary;
    Pcm *pcm;
    uint32_t ch, bits, rate, align, freq, flags;
    uint8_t wfx[18];
    int playing, looping, vol, pan;
    double pos;             /* in frames */
    float gl, gr;
    double fresh;           /* frames written ahead of the play cursor; only for a ring that is refilled while it plays */
    int ring, dry, writes;
    uint32_t most, reserve; /* bytes: the furthest the game was ahead; how much further it is made to stay ahead */
} Buf;
static Buf bufs[MAX_BUFS];
static pthread_mutex_t lk = PTHREAD_MUTEX_INITIALIZER;
static int trace = -1, started, dev_rate = 44100;
static uint32_t vt_dev, vt_buf;
#define TR(...) do { if (trace) w32_log(__VA_ARGS__); } while (0)
#define P32(a) (*(uint32_t *)(uintptr_t)(uint32_t)(a))

/* ---- mixer ---- */
static unsigned n_dry; static double min_ahead = 1e9;     /* ms */
static int64_t snd_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000LL + t.tv_nsec; }
static void mix_stats(int n) {      /* one caller at a time */
    static int64_t t0, last, worst; static int64_t frames; static unsigned calls, dry0;
    int64_t t = snd_now();
    if (!t0 || t - last > 2000000000LL) { t0 = last = t; worst = frames = calls = 0; dry0 = n_dry; return; }     /* start, or back from a pause */
    if (t - last > worst) worst = t - last;
    last = t; frames += n; calls++;
    if (t - t0 < 10000000000LL) return;
    w32_log("SOUND: speed %.3f, %u callbacks, longest pause %.1f ms, ring ran dry %u times, least ahead %.0f ms", frames * 1e9 / dev_rate / (double)(t - t0), calls, worst / 1e6, n_dry - dry0, min_ahead < 1e9 ? min_ahead : 0.);
    t0 = t; worst = frames = calls = 0; dry0 = n_dry; min_ahead = 1e9;
}
static void mix(int16_t *out, int n) {
    static float acc[2 * 8192];
    if (n > 8192) n = 8192;
    memset(acc, 0, (size_t)n * 2 * sizeof *acc);
    pthread_mutex_lock(&lk);
    for (int b = 0; b < MAX_BUFS; b++) {
        Buf *d = &bufs[b];
        if (!d->used || !d->playing || !d->pcm || !d->align) continue;
        uint32_t frames = d->pcm->size / d->align;
        if (!frames) continue;
        const uint8_t *p = (const uint8_t *)(uintptr_t)d->pcm->guest;
        double step = (double)d->freq / dev_rate;
        for (int i = 0; i < n; i++) {
            if (d->pos >= frames) {
                if (!d->looping) { d->playing = 0; d->pos = 0; break; }
                d->pos = fmod(d->pos, frames);
            }
            uint32_t a = (uint32_t)d->pos, c = a + 1 < frames ? a + 1 : d->looping ? 0 : a;
            float f = (float)(d->pos - a), l, r;
            if (d->bits == 16) {
                const int16_t *x = (const int16_t *)(p + (size_t)a * d->align), *y = (const int16_t *)(p + (size_t)c * d->align);
                l = x[0] + (y[0] - x[0]) * f;
                r = d->ch > 1 ? x[1] + (y[1] - x[1]) * f : l;
            } else {
                const uint8_t *x = p + (size_t)a * d->align;
                l = (x[0] - 128) * 256.f; r = d->ch > 1 ? (x[1] - 128) * 256.f : l;
            }
            acc[2*i] += l * d->gl; acc[2*i+1] += r * d->gr;
            d->pos += step;
        }
        if (d->ring && d->playing) {
            d->fresh -= n * step;
            if (d->fresh * 1000 / d->freq < min_ahead) min_ahead = d->fresh * 1000 / d->freq;
            if (d->fresh >= 0) d->dry = 0; else if (!d->dry) { d->dry = 1; n_dry++; }
        }
    }
    pthread_mutex_unlock(&lk);
    for (int i = 0; i < 2 * n; i++) { float v = acc[i]; out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
}
#ifdef __ANDROID__
static void sdl_cb(void *u, Uint8 *s, int len) { (void)u; mix((int16_t *)s, len / 4); mix_stats(len / 4); }
#define AA(ret, name, args) static ret (*p_##name) args
AA(aaudio_result_t, AAudio_createStreamBuilder, (AAudioStreamBuilder **)); AA(aaudio_result_t, AAudioStreamBuilder_openStream, (AAudioStreamBuilder *, AAudioStream **));
AA(aaudio_result_t, AAudioStreamBuilder_delete, (AAudioStreamBuilder *)); AA(void, AAudioStreamBuilder_setFormat, (AAudioStreamBuilder *, aaudio_format_t));
AA(void, AAudioStreamBuilder_setChannelCount, (AAudioStreamBuilder *, int32_t)); AA(void, AAudioStreamBuilder_setSampleRate, (AAudioStreamBuilder *, int32_t));
AA(void, AAudioStreamBuilder_setUsage, (AAudioStreamBuilder *, aaudio_usage_t)); AA(void, AAudioStreamBuilder_setDataCallback, (AAudioStreamBuilder *, AAudioStream_dataCallback, void *));
AA(void, AAudioStreamBuilder_setErrorCallback, (AAudioStreamBuilder *, AAudioStream_errorCallback, void *)); AA(aaudio_result_t, AAudioStream_requestStart, (AAudioStream *));
AA(aaudio_result_t, AAudioStream_requestPause, (AAudioStream *)); AA(aaudio_result_t, AAudioStream_close, (AAudioStream *)); AA(int32_t, AAudioStream_getSampleRate, (AAudioStream *));
AA(int32_t, AAudioStream_getBufferCapacityInFrames, (AAudioStream *)); AA(aaudio_result_t, AAudioStream_setBufferSizeInFrames, (AAudioStream *, int32_t));
AA(int32_t, AAudioStream_getFramesPerBurst, (AAudioStream *)); AA(int32_t, AAudioStream_getXRunCount, (AAudioStream *));
static AAudioStream *aa; static pthread_mutex_t aa_lk = PTHREAD_MUTEX_INITIALIZER; static int aa_away;
static aaudio_data_callback_result_t aa_data(AAudioStream *s, void *u, void *out, int32_t n) {
    (void)u; int16_t *o = out;
    for (int32_t k; n > 0; n -= k, o += 2 * k) { k = n > 4096 ? 4096 : n; mix(o, k); mix_stats(k); }
    static int32_t seen; int32_t x = p_AAudioStream_getXRunCount(s);
    if (x != seen) { if (x > seen) w32_log("SOUND: the device ran out of data %d times", x); seen = x; }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
static int aa_open(void);
static void *aa_reopen(void *old) {     /* headphones came or went; a stream must not be closed in its own callback */
    pthread_mutex_lock(&aa_lk);
    if (aa == old) { p_AAudioStream_close(old); aa = NULL; for (int i = 0; i < 20 && !aa_open(); i++) usleep(100000); }
    pthread_mutex_unlock(&aa_lk);
    return NULL;
}
static void aa_error(AAudioStream *s, void *u, aaudio_result_t e) {
    (void)u; w32_log("SOUND: stream lost (%d), opening another", e);
    pthread_t t; if (!pthread_create(&t, NULL, aa_reopen, s)) pthread_detach(t);
}
static int aa_open(void) {      /* called with aa_lk, or before there is a stream */
    AAudioStreamBuilder *b = NULL; AAudioStream *s = NULL;
    if (p_AAudio_createStreamBuilder(&b)) return 0;
    p_AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16); p_AAudioStreamBuilder_setChannelCount(b, 2); p_AAudioStreamBuilder_setSampleRate(b, 44100);
    p_AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME); p_AAudioStreamBuilder_setDataCallback(b, aa_data, NULL); p_AAudioStreamBuilder_setErrorCallback(b, aa_error, NULL);
    aaudio_result_t r = p_AAudioStreamBuilder_openStream(b, &s);
    p_AAudioStreamBuilder_delete(b);
    if (r) { w32_log("SOUND: AAudio open failed (%d)", r); return 0; }
    dev_rate = p_AAudioStream_getSampleRate(s);
    int cap = p_AAudioStream_getBufferCapacityInFrames(s), size = p_AAudioStream_setBufferSizeInFrames(s, cap < 4096 ? cap : 4096);
    w32_log("SOUND: AAudio, %d Hz, burst %d, buffer %d of %d frames", dev_rate, p_AAudioStream_getFramesPerBurst(s), size, cap);
    if (!aa_away && (r = p_AAudioStream_requestStart(s))) { w32_log("SOUND: AAudio start failed (%d)", r); p_AAudioStream_close(s); return 0; }
    aa = s;
    return 1;
}
static int open_aaudio(void) {
    void *l = getenv("W32_SDL_AUDIO") ? NULL : dlopen("libaaudio.so", RTLD_NOW);
    if (!l) return 0;
#define AS(name) if (!(*(void **)&p_##name = dlsym(l, #name))) return 0
    AS(AAudio_createStreamBuilder); AS(AAudioStreamBuilder_openStream); AS(AAudioStreamBuilder_delete); AS(AAudioStreamBuilder_setFormat); AS(AAudioStreamBuilder_setChannelCount);
    AS(AAudioStreamBuilder_setSampleRate); AS(AAudioStreamBuilder_setUsage); AS(AAudioStreamBuilder_setDataCallback); AS(AAudioStreamBuilder_setErrorCallback);
    AS(AAudioStream_requestStart); AS(AAudioStream_requestPause); AS(AAudioStream_close); AS(AAudioStream_getSampleRate); AS(AAudioStream_getBufferCapacityInFrames);
    AS(AAudioStream_setBufferSizeInFrames); AS(AAudioStream_getFramesPerBurst); AS(AAudioStream_getXRunCount);
    pthread_mutex_lock(&aa_lk); int ok = aa_open(); pthread_mutex_unlock(&aa_lk);
    return ok;
}
void w32_sound_away(int away) {     /* the app left the screen or came back (d3d9_gles.inc); SDL does this itself for its own device */
    pthread_mutex_lock(&aa_lk);
    aa_away = away;
    if (aa) { if (away) p_AAudioStream_requestPause(aa); else p_AAudioStream_requestStart(aa); }
    pthread_mutex_unlock(&aa_lk);
}
static int open_sdl(void) {
    if (open_aaudio()) return 1;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) { w32_log("DSOUND: %s", SDL_GetError()); return 0; }
    SDL_AudioSpec want = {.freq = 44100, .format = AUDIO_S16SYS, .channels = 2, .samples = 512, .callback = sdl_cb}, got;
    SDL_AudioDeviceID id = SDL_OpenAudioDevice(NULL, 0, &want, &got, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!id) { w32_log("DSOUND: %s", SDL_GetError()); return 0; }
    dev_rate = got.freq;
    w32_log("DSOUND: audio open, %d Hz, %d samples", got.freq, got.samples);
    SDL_PauseAudioDevice(id, 0);
    return 1;
}
#else
static int open_sdl(void) { return 0; }
#endif
/* without an audio device the play cursors still have to move: movies take their clock from them */
static void *timer_mixer(void *arg) {
    (void)arg;
    const char *path = getenv("W32_WAV");
    FILE *f = path ? fopen(path, "wb") : NULL;
    uint32_t bytes = 0, h[11] = {0x46464952, 0, 0x45564157, 0x20746d66, 16, 0x00020001, 44100, 176400, 0x00100004, 0x61746164, 0};
    if (f) fwrite(h, 1, sizeof h, f);
    struct timespec at; clock_gettime(CLOCK_MONOTONIC, &at);
    static int16_t out[2 * 8192];
    int ms = getenv("W32_SND_CHUNK") ? atoi(getenv("W32_SND_CHUNK")) : 10, fr = 441 * ms / 10; if (ms < 1 || ms > 180) { ms = 10; fr = 441; }     /* a phone takes 20 to 45 ms at once */
    for (unsigned n = 1;; n++) {
        at.tv_nsec += ms * 1000000L;
        if (at.tv_nsec >= 1000000000) { at.tv_nsec -= 1000000000; at.tv_sec++; }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &at, NULL);
        mix(out, fr); mix_stats(fr);
        if (!f) continue;
        fwrite(out, 4, (size_t)fr, f); bytes += 4u * (uint32_t)fr;
        if (n % 100 == 0) {     /* keep the header valid: the process ends by _exit */
            h[1] = bytes + 36; h[10] = bytes;
            fseek(f, 0, SEEK_SET); fwrite(h, 1, sizeof h, f); fseek(f, 0, SEEK_END); fflush(f);
        }
    }
    return NULL;
}
static void start_mixer(void) { pthread_t t; if (!open_sdl() && !pthread_create(&t, NULL, timer_mixer, NULL)) pthread_detach(t); }

/* ---- objects: [vtable][index] in guest memory ---- */
static uint32_t stub_for(int slot) { return W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)(w32_extra_base + slot); }
static uint32_t mk_vt(const int *s, int n) {
    uint32_t v = w32_guest_alloc(4u * (uint32_t)n);
    for (int i = 0; i < n; i++) P32(v + 4u * (uint32_t)i) = stub_for(s[i]);
    return v;
}
static uint32_t mk_obj(Buf **out, int device) {
    static uint32_t guest[MAX_BUFS];
    static const int dv[11] = {X_D_QUERYINTERFACE, X_D_ADDREF, X_D_RELEASE, X_D_CREATESOUNDBUFFER, X_D_GETCAPS, X_D_DUPLICATESOUNDBUFFER,
                               X_D_SETCOOPERATIVELEVEL, X_D_COMPACT, X_D_GETSPEAKERCONFIG, X_D_SETSPEAKERCONFIG, X_D_INITIALIZE};
    static const int bv[21] = {X_B_QUERYINTERFACE, X_B_ADDREF, X_B_RELEASE, X_B_GETCAPS, X_B_GETCURRENTPOSITION, X_B_GETFORMAT, X_B_GETVOLUME,
                               X_B_GETPAN, X_B_GETFREQUENCY, X_B_GETSTATUS, X_B_INITIALIZE, X_B_LOCK, X_B_PLAY, X_B_SETCURRENTPOSITION,
                               X_B_SETFORMAT, X_B_SETVOLUME, X_B_SETPAN, X_B_SETFREQUENCY, X_B_STOP, X_B_UNLOCK, X_B_RESTORE};
    if (!vt_dev) { vt_dev = mk_vt(dv, 11); vt_buf = mk_vt(bv, 21); }
    pthread_mutex_lock(&lk);
    int i = 0;
    while (i < MAX_BUFS && bufs[i].used) i++;
    if (i < MAX_BUFS) { bufs[i] = (Buf){.used = 1, .device = device, .refs = 1, .gl = 1, .gr = 1}; *out = &bufs[i]; }
    pthread_mutex_unlock(&lk);
    if (i == MAX_BUFS) { w32_log("DSOUND: out of buffers"); return 0; }
    if (!guest[i]) guest[i] = w32_guest_alloc(16);
    P32(guest[i]) = device ? vt_dev : vt_buf; P32(guest[i] + 4) = (uint32_t)i;
    return guest[i];
}
static Buf *of(int32_t o) { uint32_t i = o ? P32((uint32_t)o + 4) : MAX_BUFS; return i < MAX_BUFS && bufs[i].used ? &bufs[i] : NULL; }
/* released sample memory is kept for the next buffer that fits */
static Pcm *pool[256]; static int npool;
static Pcm *pcm_new(uint32_t size) {
    Pcm *p = NULL; int best = -1;
    pthread_mutex_lock(&lk);
    for (int i = 0; i < npool; i++) if (pool[i]->cap >= size && pool[i]->cap <= size * 2 + 4096 && (best < 0 || pool[i]->cap < pool[best]->cap)) best = i;
    if (best >= 0) { p = pool[best]; pool[best] = pool[--npool]; }
    pthread_mutex_unlock(&lk);
    if (!p) { p = calloc(1, sizeof *p); p->cap = (size + 4095) & ~4095u; p->guest = w32_guest_alloc(p->cap); }
    p->refs = 1; p->size = size;
    memset((void *)(uintptr_t)p->guest, 0, size);
    return p;
}
static void set_format(Buf *d, const uint8_t *w) {
    memcpy(d->wfx, w, 16);
    d->ch = w[2]; d->rate = d->freq = *(const uint32_t *)(w + 4); d->bits = w[14];
    if (!d->ch) d->ch = 2; if (!d->bits) d->bits = 16; if (!d->rate) d->rate = d->freq = 44100;
    d->align = d->ch * d->bits / 8;
}
static void set_gain(Buf *d) {
    float g = d->vol <= -10000 ? 0 : powf(10.f, d->vol / 2000.f);
    d->gl = d->pan > 0 ? g * powf(10.f, -d->pan / 2000.f) : g;
    d->gr = d->pan < 0 ? g * powf(10.f, d->pan / 2000.f) : g;
}

/* ---- IDirectSound ---- */
int32_t DirectSoundCreate(int32_t guid, int32_t out, int32_t outer) {
    (void)guid; (void)outer;
    if (trace < 0) trace = getenv("HB_SND_TRACE") != NULL;
    if (!out) return E_PARAM;
    if (!started) { started = 1; start_mixer(); }
    Buf *d; P32(out) = mk_obj(&d, 1);
    return P32(out) ? 0 : (int32_t)0x8007000e;
}
/* one device: callback(guid = NULL, description, module, context) */
int32_t DirectSoundEnumerateA(int32_t cb, int32_t ctx) {
    static uint32_t name, mod;
    if (!name) { name = w32_guest_alloc(64); mod = w32_guest_alloc(16); strcpy((char *)(uintptr_t)name, "Primary Sound Driver"); *(char *)(uintptr_t)mod = 0; }
    if (cb) w32_call_guest4(cb, 0, (int32_t)name, (int32_t)mod, ctx);
    return 0;
}
int32_t sndd_QueryInterface(int32_t self, int32_t iid, int32_t out) { (void)iid; if (out) P32(out) = (uint32_t)self; Buf *d = of(self); if (d) d->refs++; return 0; }
int32_t sndd_AddRef(int32_t self) { Buf *d = of(self); return d ? ++d->refs : 1; }
int32_t sndd_Release(int32_t self) { Buf *d = of(self); if (!d) return 0; int r = --d->refs; if (r <= 0) d->used = 0; return r > 0 ? r : 0; }
int32_t sndd_CreateSoundBuffer(int32_t self, int32_t desc, int32_t out, int32_t outer) {
    (void)self; (void)outer;
    if (!desc || !out) return E_PARAM;
    uint32_t flags = P32(desc + 4), bytes = P32(desc + 8), w = P32(desc + 16);
    static const uint8_t def[16] = {1, 0, 2, 0, 0x44, 0xac, 0, 0, 0x10, 0xb1, 2, 0, 4, 0, 16, 0};
    Buf *d; uint32_t o = mk_obj(&d, 0);
    if (!o) return (int32_t)0x8007000e;
    set_format(d, w ? (const uint8_t *)(uintptr_t)w : def);
    d->flags = flags;
    d->primary = flags & 1;
    if (!d->primary) d->pcm = pcm_new(bytes ? bytes : 4);
    if (*(const uint16_t *)d->wfx != 1) w32_log("DSOUND: buffer format tag %u", *(const uint16_t *)d->wfx);
    P32(out) = o;
    TR("DSOUND: CreateSoundBuffer flags=%#x bytes=%u ch=%u rate=%u bits=%u -> %#x", flags, bytes, d->ch, d->rate, d->bits, o);
    return 0;
}
int32_t sndd_GetCaps(int32_t self, int32_t caps) {
    (void)self;
    if (caps) { uint32_t n = P32(caps); if (n < 4 || n > 96) n = 96; memset((void *)(uintptr_t)(uint32_t)caps, 0, n); P32(caps) = n;
        static const uint32_t v[] = {0xf5f, 100, 100000, 1, 64, 64, 64};   /* all formats, continuous rates; mixing buffers */
        for (uint32_t i = 0; i < 7 && 8 + 4 * i <= n; i++) P32(caps + 4 + 4 * i) = v[i]; }
    return 0;
}
int32_t sndd_DuplicateSoundBuffer(int32_t self, int32_t src, int32_t out) {
    (void)self;
    Buf *s = of(src), *d;
    if (!s || !out || !s->pcm) return E_PARAM;
    uint32_t o = mk_obj(&d, 0);
    if (!o) return (int32_t)0x8007000e;
    pthread_mutex_lock(&lk);
    set_format(d, s->wfx); d->flags = s->flags; d->freq = s->freq; d->vol = s->vol; d->pan = s->pan; set_gain(d);
    d->pcm = s->pcm; s->pcm->refs++;
    pthread_mutex_unlock(&lk);
    P32(out) = o;
    return 0;
}
int32_t sndd_SetCooperativeLevel(int32_t self, int32_t hwnd, int32_t flags) { (void)self; (void)hwnd; (void)flags; return 0; }
int32_t sndd_Compact(int32_t self) { (void)self; return 0; }
int32_t sndd_GetSpeakerConfig(int32_t self, int32_t out) { (void)self; if (out) P32(out) = 4; return 0; }   /* stereo */
int32_t sndd_SetSpeakerConfig(int32_t self, int32_t cfg) { (void)self; (void)cfg; return 0; }
int32_t sndd_Initialize(int32_t self, int32_t guid) { (void)self; (void)guid; return 0; }

/* ---- IDirectSoundBuffer ---- */
int32_t sndb_QueryInterface(int32_t self, int32_t iid, int32_t out) {
    uint32_t id = iid ? P32(iid) : 0;
    Buf *d = of(self);
    if (d && (id == 0 || id == 0x279afa85u || id == 0x6825a449u)) { if (out) P32(out) = (uint32_t)self; d->refs++; return 0; }  /* buffer, buffer8 */
    w32_log("DSOUND: buffer interface %#x not available", id);
    if (out) P32(out) = 0;
    return E_NOIFACE;
}
int32_t sndb_AddRef(int32_t self) { Buf *d = of(self); return d ? ++d->refs : 1; }
int32_t sndb_Release(int32_t self) {
    Buf *d = of(self);
    if (!d) return 0;
    pthread_mutex_lock(&lk);
    int r = --d->refs;
    if (r <= 0) {
        if (d->pcm && --d->pcm->refs == 0) { if (npool < 256) pool[npool++] = d->pcm; }
        d->pcm = NULL; d->playing = 0; d->used = 0;
    }
    pthread_mutex_unlock(&lk);
    return r > 0 ? r : 0;
}
int32_t sndb_GetCaps(int32_t self, int32_t caps) {
    Buf *d = of(self);
    if (caps && d) { P32(caps) = 20; P32(caps + 4) = d->flags | 8; P32(caps + 8) = d->pcm ? d->pcm->size : 0; P32(caps + 12) = 0; P32(caps + 16) = 0; }
    return 0;
}
static uint32_t play_byte(const Buf *d) { return d->pcm ? (uint32_t)d->pos * d->align % (d->pcm->size ? d->pcm->size : 1) : 0; }
/* What the game is told. An engine that keeps only a few ms ahead of the play cursor in a long ring gets away with it on a PC; on a phone every late wake-up of
 * its timer is a cut in the sound (W94). Such a ring reports a play cursor that is RESERVE ms further than the real one, so the game writes that much earlier.
 * A game that fills most of its ring is left alone: it would overwrite what is still to be played. */
static uint32_t shown_byte(const Buf *d) { uint32_t p = play_byte(d); return d->reserve && d->playing && d->looping ? (p + d->reserve) % d->pcm->size : p; }
static void watch_ring(Buf *d, uint32_t ahead) {
    static int ms = -1; if (ms < 0) { const char *e = getenv("W32_SND_RESERVE"); ms = e ? atoi(e) : 60; }
    if (d->reserve || !ms) return;
    if (ahead > d->most) d->most = ahead;
    uint32_t want = d->freq * (uint32_t)ms / 1000 * d->align;
    if (++d->writes < 40 || (d->most + want) * 2 > d->pcm->size) return;
    d->reserve = want;
    w32_log("SOUND: ring of %u ms is only filled %u ms ahead, %d ms more from now on", d->pcm->size / d->align * 1000 / d->freq, d->most / d->align * 1000 / d->freq, ms);
}
static uint32_t write_byte(const Buf *d) {   /* the write cursor runs 15 ms ahead while playing */
    uint32_t p = shown_byte(d);
    return d->playing && d->pcm ? (p + d->freq * 15 / 1000 * d->align) % d->pcm->size : p;
}
int32_t sndb_GetCurrentPosition(int32_t self, int32_t play, int32_t write) {
    Buf *d = of(self);
    if (!d) return E_PARAM;
    pthread_mutex_lock(&lk);
    if (play) P32(play) = shown_byte(d);
    if (write) P32(write) = write_byte(d);
    pthread_mutex_unlock(&lk);
    return 0;
}
int32_t sndb_GetFormat(int32_t self, int32_t w, int32_t sz, int32_t written) {
    Buf *d = of(self);
    uint32_t n = 18;
    if (w && (uint32_t)sz < n) n = (uint32_t)sz;
    if (w && d) memcpy((void *)(uintptr_t)(uint32_t)w, d->wfx, n);
    if (written) P32(written) = n;
    return 0;
}
int32_t sndb_GetVolume(int32_t self, int32_t out) { Buf *d = of(self); if (out) P32(out) = d ? (uint32_t)d->vol : 0; return 0; }
int32_t sndb_GetPan(int32_t self, int32_t out) { Buf *d = of(self); if (out) P32(out) = d ? (uint32_t)d->pan : 0; return 0; }
int32_t sndb_GetFrequency(int32_t self, int32_t out) { Buf *d = of(self); if (out) P32(out) = d ? d->freq : 44100; return 0; }
int32_t sndb_GetStatus(int32_t self, int32_t out) { Buf *d = of(self); if (out) P32(out) = d && d->playing ? (d->looping ? 5u : 1u) : 0u; return 0; }
int32_t sndb_Initialize(int32_t self, int32_t ds, int32_t desc) { (void)self; (void)ds; (void)desc; return 0; }
int32_t sndb_Lock(int32_t self, int32_t off, int32_t n, int32_t p1, int32_t b1, int32_t p2, int32_t b2, int32_t flags) {
    Buf *d = of(self);
    if (!d || !d->pcm || !p1 || !b1) return E_PARAM;
    uint32_t size = d->pcm->size, o = (uint32_t)off, len = (uint32_t)n;
    if (flags & 1) { pthread_mutex_lock(&lk); o = write_byte(d); pthread_mutex_unlock(&lk); }
    if (flags & 2) len = size;
    if (o >= size || len > size) return E_PARAM;
    uint32_t first = len < size - o ? len : size - o;
    P32(p1) = d->pcm->guest + o; P32(b1) = first;
    if (p2) P32(p2) = len > first ? d->pcm->guest : 0;      /* the part that wraps to the start of the ring */
    if (b2) P32(b2) = len - first;
    return 0;
}
int32_t sndb_Unlock(int32_t self, int32_t p1, int32_t b1, int32_t p2, int32_t b2) {
    Buf *d = of(self);
    if (!d || !d->pcm || !d->pcm->size || !(b1 | b2)) return 0;
    pthread_mutex_lock(&lk);
    if (d->playing && d->looping) {
        uint32_t size = d->pcm->size, end = (p2 && b2 ? (uint32_t)b2 : (uint32_t)p1 - d->pcm->guest + (uint32_t)b1) % size, ahead = (end + size - play_byte(d)) % size;
        d->ring = 1; d->fresh = (ahead ? ahead : size) / d->align; watch_ring(d, ahead ? ahead : size);
    }
    pthread_mutex_unlock(&lk);
    return 0;
}
int32_t sndb_Play(int32_t self, int32_t r1, int32_t prio, int32_t flags) {
    (void)r1; (void)prio;
    Buf *d = of(self);
    if (!d) return E_PARAM;
    pthread_mutex_lock(&lk);
    d->looping = flags & 1; d->playing = 1;     /* continues from the current position */
    pthread_mutex_unlock(&lk);
    TR("DSOUND: Play %#x flags=%#x size=%u ch=%u freq=%u vol=%d pan=%d", self, flags, d->pcm ? d->pcm->size : 0, d->ch, d->freq, d->vol, d->pan);
    return 0;
}
int32_t sndb_SetCurrentPosition(int32_t self, int32_t pos) {
    Buf *d = of(self);
    if (!d) return E_PARAM;
    pthread_mutex_lock(&lk); d->pos = (uint32_t)pos / d->align; d->ring = d->writes = 0; d->most = d->reserve = 0; pthread_mutex_unlock(&lk);
    return 0;
}
int32_t sndb_SetFormat(int32_t self, int32_t w) { Buf *d = of(self); if (d && w) set_format(d, (const uint8_t *)(uintptr_t)(uint32_t)w); return 0; }
int32_t sndb_SetVolume(int32_t self, int32_t v) { Buf *d = of(self); if (d) { pthread_mutex_lock(&lk); d->vol = v; set_gain(d); pthread_mutex_unlock(&lk); } return 0; }
int32_t sndb_SetPan(int32_t self, int32_t v) { Buf *d = of(self); if (d) { pthread_mutex_lock(&lk); d->pan = v; set_gain(d); pthread_mutex_unlock(&lk); } return 0; }
int32_t sndb_SetFrequency(int32_t self, int32_t f) { Buf *d = of(self); if (d) { pthread_mutex_lock(&lk); d->freq = f ? (uint32_t)f : d->rate; pthread_mutex_unlock(&lk); } return 0; }
int32_t sndb_Stop(int32_t self) { Buf *d = of(self); if (d) { pthread_mutex_lock(&lk); d->playing = d->ring = 0; pthread_mutex_unlock(&lk); } return 0; }
int32_t sndb_Restore(int32_t self) { (void)self; return 0; }
