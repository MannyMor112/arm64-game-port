/* xaudio2.c - minimal XAudio2 2.7 COM stubs.
 *
 * Far Cry 3 creates IXAudio2 (CLSID_XAudio2 {5a508685-...} / CLSID_XAudio2Debug {db05ea35-...}) through
 * CoCreateInstance, calls Initialize(), CreateMasteringVoice(), CreateSourceVoice(), SubmitSourceBuffer(),
 * Start() etc. Every method is stdcall: returning S_OK/zero with valid out-objects keeps the engine's audio
 * thread running silently, and the exact vtable arities keep the guest stack balanced. */
#include <stdint.h>
#include <string.h>

#include "w32.h"
#include "d9_slots.h"

extern const int w32_extra_base;
uint32_t w32_guest_alloc(uint32_t n);

static uint32_t xa_stub(int slot) {
    return W32_STUB_BASE + W32_STUB_STRIDE * (uint32_t)(w32_extra_base + slot);
}

enum { XA_ENGINE = 1, XA_MASTER, XA_SUBMIX, XA_SOURCE };

static uint32_t xa_alloc_obj(uint32_t vt, uint32_t kind) {
    uint32_t p = w32_guest_alloc(32);
    uint32_t *q = (uint32_t *)(uintptr_t)p;
    memset(q, 0, 32);
    q[0] = vt; q[1] = kind; q[2] = 1;
    return p;
}
static uint32_t xa_make_vt(int n, const int *slots) {
    uint32_t vt = w32_guest_alloc((uint32_t)(4 * n));
    uint32_t *v = (uint32_t *)(uintptr_t)vt;
    for (int i = 0; i < n; i++) v[i] = xa_stub(X__NOP0);
    for (int i = 0; i < n; i++) if (slots[i] >= 0) v[i] = xa_stub(slots[i]);
    return vt;
}

static uint32_t xa_eng_vt, xa_voice_vt, xa_src_vt;

static const int xa_eng_slots[16] = {
    X_XAQI, X_XAADDREF, X_XARELEASE,
    X_XAGETDEVICECOUNT, X_XAGETDEVICEDETAILS, X_XAINITIALIZE,
    X_XAREGISTERFORCALLBACKS, X_XAUNREGISTERFORCALLBACKS,
    X_XACREATESOURCEVOICE, X_XACREATESUBMIXVOICE, X_XACREATEMASTERINGVOICE,
    X_XASTARTENGINE, X_XASTOPENGINE, X_XACOMMITCHANGES,
    X_XAGETPERFORMANCEDATA, X_XASETDEBUGCONFIGURATION
};
/* IXAudio2Voice in XAudio2 2.7 does NOT inherit IUnknown: its vtable starts at GetVoiceDetails. */
static const int xa_voice_slots[19] = {
    X_XAGETVOICEDETAILS, X_XASETOUTPUTVOICES, X_XASETEFFECTCHAIN,
    X_XAENABLEEFFECT, X_XADISABLEEFFECT, X_XAGETEFFECTSTATE,
    X_XASETEFFECTPARAMETERS, X_XAGETEFFECTPARAMETERS,
    X_XASETFILTERPARAMETERS, X_XAGETFILTERPARAMETERS,
    X_XASETOUTPUTFILTERPARAMETERS, X_XAGETOUTPUTFILTERPARAMETERS,
    X_XASETVOLUME, X_XAGETVOLUME, X_XASETCHANNELVOLUMES, X_XAGETCHANNELVOLUMES,
    X_XASETOUTPUTMATRIX, X_XAGETOUTPUTMATRIX, X_XADESTROYVOICE
};
static const int xa_src_slots[29] = {
    X_XAGETVOICEDETAILS, X_XASETOUTPUTVOICES, X_XASETEFFECTCHAIN,
    X_XAENABLEEFFECT, X_XADISABLEEFFECT, X_XAGETEFFECTSTATE,
    X_XASETEFFECTPARAMETERS, X_XAGETEFFECTPARAMETERS,
    X_XASETFILTERPARAMETERS, X_XAGETFILTERPARAMETERS,
    X_XASETOUTPUTFILTERPARAMETERS, X_XAGETOUTPUTFILTERPARAMETERS,
    X_XASETVOLUME, X_XAGETVOLUME, X_XASETCHANNELVOLUMES, X_XAGETCHANNELVOLUMES,
    X_XASETOUTPUTMATRIX, X_XAGETOUTPUTMATRIX, X_XADESTROYVOICE,
    X_XASOURCESTART, X_XASOURCESTOP, X_XASUBMITSOURCEBUFFER,
    X_XAFLUSHSOURCEBUFFERS, X_XADISCONTINUITY, X_XAEXITLOOP,
    X_XASOURCEGETSTATE, X_XASETFREQUENCYRATIO, X_XAGETFREQUENCYRATIO,
    X_XASETSOURCESAMPLERATE
};

static uint32_t xa_engine(void) {
    if (!xa_eng_vt) xa_eng_vt = xa_make_vt(16, xa_eng_slots);
    return xa_alloc_obj(xa_eng_vt, XA_ENGINE);
}
static uint32_t xa_voice(int kind) {
    if (!xa_voice_vt) xa_voice_vt = xa_make_vt(19, xa_voice_slots);
    return xa_alloc_obj(xa_voice_vt, kind);
}
static uint32_t xa_source(int32_t fmt) {
    if (!xa_src_vt) xa_src_vt = xa_make_vt(29, xa_src_slots);
    uint32_t o = xa_alloc_obj(xa_src_vt, XA_SOURCE);
    if (fmt) {
        uint16_t ch = *(const uint16_t *)(uintptr_t)(uint32_t)(fmt + 2);
        uint32_t rate = *(const uint32_t *)(uintptr_t)(uint32_t)(fmt + 4);
        *(uint32_t *)(uintptr_t)(o + 12) = ch ? ch : 2;
        *(uint32_t *)(uintptr_t)(o + 16) = rate ? rate : 48000;
    }
    return o;
}

/* entry point used by CoCreateInstance */
uint32_t xa_XaCreate(void) {
    w32_log("CoCreateInstance(XAudio2) -> stub");
    return xa_engine();
}

/* ---- IUnknown ---- */
int32_t xa_XaQI(int32_t o, int32_t riid, int32_t out) {
    (void)riid;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = (uint32_t)o;
    return 0;
}
int32_t xa_XaAddRef(int32_t o) {
    if (o) ((uint32_t *)(uintptr_t)(uint32_t)o)[2]++;
    return 1;
}
int32_t xa_XaRelease(int32_t o) {
    if (!o) return 0;
    uint32_t *q = (uint32_t *)(uintptr_t)(uint32_t)o;
    if (q[2] > 1) q[2]--;
    return 0;
}

/* ---- IXAudio2 ---- */
int32_t xa_XaGetDeviceCount(int32_t o, int32_t out) {
    (void)o;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 1;
    return 0;
}
int32_t xa_XaGetDeviceDetails(int32_t o, int32_t idx, int32_t out) {
    (void)o; (void)idx;
    if (out) {
        uint8_t *d = (uint8_t *)(uintptr_t)(uint32_t)out;
        memset(d, 0, 1068);
        const char *nm = "Speakers";
        uint16_t *w = (uint16_t *)(uintptr_t)(uint32_t)(out + 512);
        for (int i = 0; nm[i]; i++) w[i] = (uint16_t)(unsigned char)nm[i];
        *(uint32_t *)(uintptr_t)(uint32_t)(out + 1024) = 0;      /* Role */
        /* WAVEFORMATEXTENSIBLE at +1028: 16-bit stereo PCM 48 kHz */
        uint8_t *f = (uint8_t *)(uintptr_t)(uint32_t)(out + 1028);
        *(uint16_t *)(f + 0) = 0xFFFE;                 /* WAVE_FORMAT_EXTENSIBLE */
        *(uint16_t *)(f + 2) = 2;
        *(uint32_t *)(f + 4) = 48000;
        *(uint32_t *)(f + 8) = 192000;
        *(uint16_t *)(f + 12) = 4;
        *(uint16_t *)(f + 14) = 16;
        *(uint16_t *)(f + 16) = 22;
        *(uint16_t *)(f + 18) = 16;
        *(uint32_t *)(f + 20) = 3;
        static const uint8_t pcm[16] = { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
                                         0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 };
        memcpy(f + 24, pcm, 16);
    }
    return 0;
}
int32_t xa_XaInitialize(int32_t o, int32_t flags, int32_t proc) {
    (void)o;
    w32_log("XAudio2 Initialize(flags=%#x processor=%#x)", (unsigned)flags, (unsigned)proc);
    return 0;
}
int32_t xa_XaRegisterForCallbacks(int32_t o, int32_t cb) { (void)o; (void)cb; return 0; }
int32_t xa_XaUnregisterForCallbacks(int32_t o, int32_t cb) { (void)o; (void)cb; return 0; }
int32_t xa_XaCreateSourceVoice(int32_t o, int32_t pp, int32_t fmt, int32_t flags, int32_t maxratio,
                               int32_t cb, int32_t sends, int32_t chain) {
    (void)o; (void)flags; (void)maxratio; (void)cb; (void)sends; (void)chain;
    uint32_t v = xa_source(fmt);
    if (pp) *(uint32_t *)(uintptr_t)(uint32_t)pp = v;
    w32_log("XAudio2 CreateSourceVoice -> %#x", v);
    return 0;
}
int32_t xa_XaCreateSubmixVoice(int32_t o, int32_t pp, int32_t in_ch, int32_t in_rate, int32_t flags,
                               int32_t stage, int32_t sends, int32_t chain) {
    (void)o; (void)flags; (void)stage; (void)sends; (void)chain;
    uint32_t v = xa_voice(XA_SUBMIX);
    if (v) {
        *(uint32_t *)(uintptr_t)(v + 12) = in_ch ? (uint32_t)in_ch : 2;
        *(uint32_t *)(uintptr_t)(v + 16) = in_rate ? (uint32_t)in_rate : 48000;
    }
    if (pp) *(uint32_t *)(uintptr_t)(uint32_t)pp = v;
    return 0;
}
int32_t xa_XaCreateMasteringVoice(int32_t o, int32_t pp, int32_t in_ch, int32_t in_rate, int32_t flags,
                                  int32_t devidx, int32_t chain) {
    (void)o; (void)flags; (void)devidx; (void)chain;
    uint32_t v = xa_voice(XA_MASTER);
    if (v) {
        *(uint32_t *)(uintptr_t)(v + 12) = in_ch ? (uint32_t)in_ch : 2;
        *(uint32_t *)(uintptr_t)(v + 16) = in_rate ? (uint32_t)in_rate : 48000;
    }
    if (pp) *(uint32_t *)(uintptr_t)(uint32_t)pp = v;
    w32_log("XAudio2 CreateMasteringVoice(%u ch, %u Hz) -> %#x", (unsigned)(in_ch ? in_ch : 2),
            (unsigned)(in_rate ? in_rate : 48000), v);
    return 0;
}
int32_t xa_XaStartEngine(int32_t o) { (void)o; return 0; }
int32_t xa_XaStopEngine(int32_t o) { (void)o; return 0; }
int32_t xa_XaCommitChanges(int32_t o, int32_t ops) { (void)o; (void)ops; return 0; }
int32_t xa_XaGetPerformanceData(int32_t o, int32_t out) {
    (void)o;
    if (out) memset((void *)(uintptr_t)(uint32_t)out, 0, 64);
    return 0;
}
int32_t xa_XaSetDebugConfiguration(int32_t o, int32_t cfg, int32_t reserved) {
    (void)o; (void)cfg; (void)reserved;
    return 0;
}

/* ---- IXAudio2Voice ---- */
int32_t xa_XaGetVoiceDetails(int32_t o, int32_t out) {
    if (out) {
        uint32_t *d = (uint32_t *)(uintptr_t)(uint32_t)out;
        uint32_t ch = 2, rate = 48000;
        if (o) {
            uint32_t c = *(uint32_t *)(uintptr_t)((uint32_t)o + 12);
            uint32_t r = *(uint32_t *)(uintptr_t)((uint32_t)o + 16);
            if (c) ch = c;
            if (r) rate = r;
        }
        d[0] = 0; d[1] = ch; d[2] = rate;
    }
    return 0;
}
int32_t xa_XaSetOutputVoices(int32_t o, int32_t sends) { (void)o; (void)sends; return 0; }
int32_t xa_XaSetEffectChain(int32_t o, int32_t chain) { (void)o; (void)chain; return 0; }
int32_t xa_XaEnableEffect(int32_t o, int32_t idx, int32_t ops) { (void)o; (void)idx; (void)ops; return 0; }
int32_t xa_XaDisableEffect(int32_t o, int32_t idx, int32_t ops) { (void)o; (void)idx; (void)ops; return 0; }
int32_t xa_XaGetEffectState(int32_t o, int32_t idx, int32_t out) {
    (void)o; (void)idx;
    if (out) *(uint32_t *)(uintptr_t)(uint32_t)out = 0;
    return 0;
}
int32_t xa_XaSetEffectParameters(int32_t o, int32_t idx, int32_t p, int32_t n, int32_t ops) {
    (void)o; (void)idx; (void)p; (void)n; (void)ops;
    return 0;
}
int32_t xa_XaGetEffectParameters(int32_t o, int32_t idx, int32_t p, int32_t n) {
    (void)o; (void)idx;
    if (p && n > 0) memset((void *)(uintptr_t)(uint32_t)p, 0, (size_t)n);
    return 0;
}
int32_t xa_XaSetFilterParameters(int32_t o, int32_t p, int32_t ops) { (void)o; (void)p; (void)ops; return 0; }
int32_t xa_XaGetFilterParameters(int32_t o, int32_t p) {
    (void)o;
    if (p) memset((void *)(uintptr_t)(uint32_t)p, 0, 12);
    return 0;
}
int32_t xa_XaSetOutputFilterParameters(int32_t o, int32_t dst, int32_t p, int32_t ops) {
    (void)o; (void)dst; (void)p; (void)ops;
    return 0;
}
int32_t xa_XaGetOutputFilterParameters(int32_t o, int32_t dst, int32_t p) {
    (void)o; (void)dst;
    if (p) memset((void *)(uintptr_t)(uint32_t)p, 0, 12);
    return 0;
}
int32_t xa_XaSetVolume(int32_t o, int32_t vol_bits, int32_t ops) {
    (void)o; (void)vol_bits; (void)ops;
    return 0;
}
int32_t xa_XaGetVolume(int32_t o, int32_t out) {
    (void)o;
    if (out) *(float *)(uintptr_t)(uint32_t)out = 1.0f;
    return 0;
}
int32_t xa_XaSetChannelVolumes(int32_t o, int32_t ch, int32_t vols, int32_t ops) {
    (void)o; (void)ch; (void)vols; (void)ops;
    return 0;
}
int32_t xa_XaGetChannelVolumes(int32_t o, int32_t ch, int32_t vols) {
    (void)o;
    if (vols) for (int i = 0; i < ch && i < 8; i++) ((float *)(uintptr_t)(uint32_t)vols)[i] = 1.0f;
    return 0;
}
int32_t xa_XaSetOutputMatrix(int32_t o, int32_t dst, int32_t sc, int32_t dc, int32_t m, int32_t ops) {
    (void)o; (void)dst; (void)sc; (void)dc; (void)m; (void)ops;
    return 0;
}
int32_t xa_XaGetOutputMatrix(int32_t o, int32_t dst, int32_t sc, int32_t dc, int32_t m) {
    (void)o; (void)dst;
    if (m) for (int i = 0; i < sc * dc && i < 64; i++) ((float *)(uintptr_t)(uint32_t)m)[i] = 1.0f;
    return 0;
}
int32_t xa_XaDestroyVoice(int32_t o) { (void)o; return 0; }

/* ---- IXAudio2SourceVoice ---- */
int32_t xa_XaSourceStart(int32_t o, int32_t flags, int32_t ops) { (void)o; (void)flags; (void)ops; return 0; }
int32_t xa_XaSourceStop(int32_t o, int32_t flags, int32_t ops) { (void)o; (void)flags; (void)ops; return 0; }
int32_t xa_XaSubmitSourceBuffer(int32_t o, int32_t buf, int32_t wma) {
    (void)o; (void)buf; (void)wma;
    return 0;
}
int32_t xa_XaFlushSourceBuffers(int32_t o) { (void)o; return 0; }
int32_t xa_XaDiscontinuity(int32_t o) { (void)o; return 0; }
int32_t xa_XaExitLoop(int32_t o, int32_t ops) { (void)o; (void)ops; return 0; }
int32_t xa_XaSourceGetState(int32_t o, int32_t out) {
    (void)o;
    if (out) memset((void *)(uintptr_t)(uint32_t)out, 0, 16);
    return 0;
}
int32_t xa_XaSetFrequencyRatio(int32_t o, int32_t ratio_bits, int32_t ops) {
    (void)o; (void)ratio_bits; (void)ops;
    return 0;
}
int32_t xa_XaGetFrequencyRatio(int32_t o, int32_t out) {
    (void)o;
    if (out) *(float *)(uintptr_t)(uint32_t)out = 1.0f;
    return 0;
}
int32_t xa_XaSetSourceSampleRate(int32_t o, int32_t rate) { (void)o; (void)rate; return 0; }
