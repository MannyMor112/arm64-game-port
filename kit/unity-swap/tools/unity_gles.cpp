// DXBC -> Unity GLES3 program source, with reflection emitted as text lines.
// Unity's GLES3 programs hold both stages in one source; the pixel shader is translated first
// and shares GLSLCrossDependencyData with the vertex shader, exactly as Unity does.
#include "hlslcc.h"
#include <csetjmp>
#include <csignal>
#include <cstring>
#include <string>
#include <vector>

static sigjmp_buf g_jmp;
static volatile sig_atomic_t g_in = 0;
static void on_segv(int) { if (g_in) { g_in = 0; siglongjmp(g_jmp, 1); } _exit(139); }

struct Refl : HLSLccReflection {
    std::string o;
    template <class... A> void f(const char* fmt, A... a) { char b[1024]; snprintf(b, sizeof b, fmt, a...); o += b; }
    bool OnConstantBuffer(const std::string& n, size_t sz, size_t cnt) override { f("CB\t%s\t%zu\t%zu\n", n.c_str(), sz, cnt); return true; }
    bool OnConstant(const std::string& n, int idx, SHADER_VARIABLE_TYPE t, int r, int c, bool m, int arr, bool used) override
    { f("V\t%s\t%d\t%d\t%d\t%d\t%d\t%d\n", n.c_str(), idx, (int)t, r, c, (int)m, arr); return true; }
    void OnConstantBufferBinding(const std::string& n, int i) override { f("CBB\t%s\t%d\n", n.c_str(), i); }
    void OnTextureBinding(const std::string& n, int i, int s, bool ms, HLSLCC_TEX_DIMENSION d, bool uav) override
    { f("T\t%s\t%d\t%d\t%d\t%d\t%d\n", n.c_str(), i, s, (int)ms, (int)d, (int)uav); }
    void OnBufferBinding(const std::string& n, int i, bool uav) override { f("B\t%s\t%d\t%d\n", n.c_str(), i, (int)uav); }
    void OnThreadGroupSize(unsigned x, unsigned y, unsigned z) override { f("G\t%u\t%u\t%u\n", x, y, z); }
    void OnDiagnostics(const std::string& e, int, bool) override { f("D\t%s\n", e.c_str()); }
};

static int one(const uint8_t* d, size_t n, GLLang lang, unsigned flags, GLSLCrossDependencyData* dep, Refl& r, std::string& src) {
    if (n < 32 || memcmp(d, "DXBC", 4)) return -2;
    std::vector<uint32_t> al((n + 3) / 4, 0); memcpy(al.data(), d, n);
    GlExtensions ext = {}; 
    HLSLccSamplerPrecisionInfo sp; GLSLShader* res = new GLSLShader(); int ok = 0;
    struct sigaction sa = {}, old = {}; sa.sa_handler = on_segv; sigemptyset(&sa.sa_mask); sigaction(SIGSEGV, &sa, &old);
    if (sigsetjmp(g_jmp, 1) == 0) { g_in = 1; ok = TranslateHLSLFromMem((const char*)al.data(), flags, lang, &ext, dep, sp, r, res); g_in = 0; }
    else { sigaction(SIGSEGV, &old, nullptr); return -99; }
    sigaction(SIGSEGV, &old, nullptr);
    if (!ok || res->sourceCode.empty()) { delete res; return -3; }
    src = res->sourceCode; delete res; return 0;
}

static const unsigned BASE = HLSLCC_FLAG_UNIFORM_BUFFER_OBJECT | HLSLCC_FLAG_GLOBAL_CONSTS_NEVER_IN_UBO | HLSLCC_FLAG_INOUT_APPEND_SEMANTIC_NAMES |
    HLSLCC_FLAG_FORCE_EXPLICIT_LOCATIONS | HLSLCC_FLAG_DISABLE_GLOBALS_STRUCT | HLSLCC_FLAG_WRAP_UBO | HLSLCC_FLAG_REMOVE_UNUSED_GLOBALS |
    HLSLCC_FLAG_TRANSLATE_MATRICES | HLSLCC_FLAG_MOBILE_TARGET;

static int put(const std::string& s, char* b, size_t cap) { if (s.size() + 1 > cap) return -1; memcpy(b, s.data(), s.size() + 1); return (int)s.size(); }

extern "C" int gles_pair(const uint8_t* vs, size_t vn, const uint8_t* fs, size_t fn, unsigned extra, char* src, size_t scap, char* refl, size_t rcap) {
    GLSLCrossDependencyData dep; dep.SetupGLSLResourceBindingSlotsIndices(); dep.ui32ProgramStages = PS_FLAG_VERTEX_SHADER | PS_FLAG_PIXEL_SHADER;
    Refl r; std::string v, f; int e;
    r.o += "STAGE\tF\n"; if ((e = one(fs, fn, LANG_ES_300, BASE | extra, &dep, r, f))) return e;
    r.o += "STAGE\tV\n"; if ((e = one(vs, vn, LANG_ES_300, BASE | extra, &dep, r, v))) return e - 1000;
    if (put(r.o, refl, rcap) < 0) return -5;
    int n = put("#ifdef VERTEX\n" + v + "\n#endif\n#ifdef FRAGMENT\n" + f + "\n#endif\n", src, scap);
    return n < 0 ? -4 : n;
}

extern "C" int gles_compute(const uint8_t* cs, size_t cn, unsigned extra, char* src, size_t scap, char* refl, size_t rcap) {
    GLSLCrossDependencyData dep; dep.SetupGLSLResourceBindingSlotsIndices(); Refl r; std::string c; int e;
    if ((e = one(cs, cn, LANG_ES_310, HLSLCC_FLAG_UNIFORM_BUFFER_OBJECT | HLSLCC_FLAG_INOUT_APPEND_SEMANTIC_NAMES | HLSLCC_FLAG_FORCE_EXPLICIT_LOCATIONS |
        HLSLCC_FLAG_DISABLE_GLOBALS_STRUCT | HLSLCC_FLAG_TRANSLATE_MATRICES | HLSLCC_FLAG_MOBILE_TARGET | HLSLCC_FLAG_GLES31_IMAGE_QUALIFIERS | extra, &dep, r, c))) return e;
    if (put(r.o, refl, rcap) < 0) return -5;
    int n = put(c, src, scap); return n < 0 ? -4 : n;
}
