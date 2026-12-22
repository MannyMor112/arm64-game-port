#include "hlslcc.h"
#include <cstdint>
#include <cstring>
#include <csignal>
#include <csetjmp>
#include <string>
#include <vector>

struct NoopReflection : public HLSLccReflection {};

static sigjmp_buf g_jmp;
static volatile sig_atomic_t g_in_hlslcc = 0;

static void segv_handler(int) {
    if (g_in_hlslcc) {
        g_in_hlslcc = 0;
        siglongjmp(g_jmp, 1);
    }
    _exit(139);
}

extern "C" int dxbc_to_gles3(
    const uint8_t* dxbc,
    size_t len,
    unsigned int extra_flags,
    char* out_buf,
    size_t out_cap,
    size_t* out_len
) {
    if (!dxbc || len < 32 || !out_buf || out_cap == 0) return -1;

    // Unity's DXBC blob inside ShaderSubProgram may have a 6-byte Unity header before "DXBC"
    size_t offset = 0;
    for (size_t i = 0; i + 4 <= len && i <= 64; ++i) {
        if (dxbc[i] == 'D' && dxbc[i+1] == 'X' && dxbc[i+2] == 'B' && dxbc[i+3] == 'C') {
            offset = i;
            break;
        }
    }
    if (offset + 32 > len || std::memcmp(dxbc + offset, "DXBC", 4) != 0) {
        return -2;
    }

    GlExtensions ext = {};
    ext.ARB_explicit_attrib_location = 0;
    ext.ARB_explicit_uniform_location = 0;
    ext.ARB_shading_language_420pack = 0;

    unsigned int flags =
        HLSLCC_FLAG_UNIFORM_BUFFER_OBJECT |
        HLSLCC_FLAG_INOUT_APPEND_SEMANTIC_NAMES |
        HLSLCC_FLAG_COMBINE_TEXTURE_SAMPLERS |
        HLSLCC_FLAG_DISABLE_EXPLICIT_LOCATIONS |
        HLSLCC_FLAG_DISABLE_GLOBALS_STRUCT |
        HLSLCC_FLAG_WRAP_UBO |
        HLSLCC_FLAG_REMOVE_UNUSED_GLOBALS |
        HLSLCC_FLAG_TRANSLATE_MATRICES |
        HLSLCC_FLAG_MOBILE_TARGET |
        extra_flags;

    std::vector<uint32_t> aligned((len - offset + 3) / 4, 0);
    std::memcpy(aligned.data(), dxbc + offset, len - offset);

    HLSLccSamplerPrecisionInfo samplerPrecisions;
    NoopReflection refl;
    GLSLShader result;

    struct sigaction sa = {}, old_sa = {};
    sa.sa_handler = segv_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &old_sa);

    int ok = 0;
    if (sigsetjmp(g_jmp, 1) == 0) {
        g_in_hlslcc = 1;
        ok = TranslateHLSLFromMem(
            reinterpret_cast<const char*>(aligned.data()),
            flags,
            LANG_ES_300,
            &ext,
            nullptr,
            samplerPrecisions,
            refl,
            &result
        );
        g_in_hlslcc = 0;
    } else {
        sigaction(SIGSEGV, &old_sa, nullptr);
        return -99;
    }
    sigaction(SIGSEGV, &old_sa, nullptr);
    if (!ok || result.sourceCode.empty()) {
        return -3;
    }

    // Disable GLES 3.1+ layout(binding=...) macro for GLES 3.00 compatibility
    std::string src = result.sourceCode;
    const std::string from = "#define UNITY_SUPPORTS_UNIFORM_LOCATION 1";
    const std::string to   = "#define UNITY_SUPPORTS_UNIFORM_LOCATION 0";
    size_t fpos = src.find(from);
    if (fpos != std::string::npos) {
        src.replace(fpos, from.size(), to);
    }

    size_t n = src.size();
    if (out_len) *out_len = n;
    if (n + 1 > out_cap) return -4;
    std::memcpy(out_buf, src.data(), n);
    out_buf[n] = '\0';
    return 0;
}
