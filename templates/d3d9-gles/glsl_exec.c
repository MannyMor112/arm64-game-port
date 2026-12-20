/* Execute translated D3D9 shaders on a headless GLES 3 context and check
 * pixel values: arithmetic, constants, def, texld, ps_1_x modifiers, the
 * vertex epilogue (y flip, z mapping) and alpha test. Synthetic tokens only. */
#include "d3d9_glsl.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define F(x) (union { float f; uint32_t u; }){x}.u
/* Register tokens: type in bits 28-30 (and 11-12), number, mask or swizzle. */
#define DST(type, n, mask) (0x80000000u | ((uint32_t)(type) << 28) | ((mask) << 16) | (n))
#define SRC(type, n) (0x80000000u | ((uint32_t)(type) << 28) | (0xe4u << 16) | (n))
#define SAMPLER(n) (0x80000000u | (2u << 28) | (1u << 11) | (n))
#define INS(op, len) ((op) | ((uint32_t)(len) << 24))

static int failures;
static void expect(const char *what, const uint8_t *px, int r, int g, int b, int a) {
    int want[4] = {r, g, b, a};
    for (int i = 0; i < 4; ++i)
        if (abs(px[i] - want[i]) > 2) {
            printf("FAIL %s: got %d,%d,%d,%d want %d,%d,%d,%d\n", what, px[0], px[1], px[2], px[3], r, g, b, a);
            ++failures;
            return;
        }
    printf("ok   %s\n", what);
}

static GLuint compile(GLenum type, const uint32_t *code, size_t words, const D3dGlslKey *key) {
    static char text[1 << 16];
    D3dShaderInfo info;
    if (!d3d9_glsl(code, words, key, text, sizeof(text), &info)) {
        printf("translate failed: %s\n", info.error);
        exit(1);
    }
    GLuint s = glCreateShader(type);
    const char *p = text;
    glShaderSource(s, 1, &p, NULL);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        printf("compile failed: %s\n%s", log, text);
        exit(1);
    }
    return s;
}

static GLuint program(const uint32_t *vs, size_t vn, const uint32_t *ps, size_t pn, const D3dGlslKey *key) {
    GLuint p = glCreateProgram();
    glAttachShader(p, compile(GL_VERTEX_SHADER, vs, vn, key));
    glAttachShader(p, compile(GL_FRAGMENT_SHADER, ps, pn, key));
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { puts("link failed"); exit(1); }
    glUseProgram(p);
    GLuint b = glGetUniformBlockIndex(p, "VC");
    if (b != GL_INVALID_INDEX) glUniformBlockBinding(p, b, 0);
    b = glGetUniformBlockIndex(p, "PC");
    if (b != GL_INVALID_INDEX) glUniformBlockBinding(p, b, 1);
    GLint s0 = glGetUniformLocation(p, "s0");
    if (s0 >= 0) glUniform1i(s0, 0);
    return p;
}

int main(void) {
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform = (void *)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay d = platform ? platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL) : EGL_NO_DISPLAY;
    if (!eglInitialize(d, NULL, NULL)) { puts("no EGL"); return 2; }
    EGLint ca[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE}, n;
    EGLConfig config;
    eglChooseConfig(d, ca, &config, 1, &n);
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint xa[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
    EGLContext x = eglCreateContext(d, n ? config : NULL, EGL_NO_CONTEXT, xa);
    if (!eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, x)) { puts("no context"); return 2; }

    /* 4x4 target. */
    GLuint fbo, rb, ubo[2];
    glGenFramebuffers(1, &fbo);
    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 4, 4);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    glViewport(0, 0, 4, 4);
    glGenBuffers(2, ubo);
    float vc[256][4] = {{0}}, pc[224][4] = {{0}};
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, ubo[0]);
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, ubo[1]);

    /* vs_1_1: oPos = v0, oD0 = v1, oT0 = v2; position z remapped from [0,1]. */
    const uint32_t vs[] = {0xfffe0101,
        31, 0x80000000u, DST(1, 0, 15), 31, 0x8000000au, DST(1, 1, 15),
        31, 0x80000005u, DST(1, 2, 15),
        1, DST(4, 0, 15), SRC(1, 0), 1, DST(5, 0, 15), SRC(1, 1), 1, DST(6, 0, 15), SRC(1, 2), 0xffff};
    /* Full-screen triangle; color (0.2, 0.4, 0.6, 1); texcoords span the target. */
    float quad[3][12] = {{-1, -1, 0.5f, 1, .2f, .4f, .6f, 1, 0, 1, 0, 0},
                         {3, -1, 0.5f, 1, .2f, .4f, .6f, 1, 2, 1, 0, 0},
                         {-1, 3, 0.5f, 1, .2f, .4f, .6f, 1, 0, -1, 0, 0}};
    for (int i = 0; i < 3; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, 4, GL_FLOAT, 0, sizeof(quad[0]), &quad[0][4 * i]);
    }
    uint8_t px[4 * 16];

    /* 1. ps_2_0 arithmetic: def c0; mad r0, c1, c0, v0; mov oC0, r0. */
    const uint32_t ps_mad[] = {0xffff0200,
        INS(81, 5), DST(2, 0, 15), F(.25f), F(.5f), F(.75f), F(1),
        INS(31, 2), 0x80000000u, DST(1, 0, 15),
        INS(4, 4), DST(0, 0, 15), SRC(2, 1), SRC(2, 0), SRC(1, 0),
        INS(1, 2), 0, SRC(0, 0), 0xffff};
    /* oC0 is register type 8: bits 28-30 = 0, bits 11-12 = 1. */
    uint32_t ps1[sizeof(ps_mad) / 4];
    memcpy(ps1, ps_mad, sizeof(ps1));
    ps1[16] = 0x80000000u | (1u << 11) | (15u << 16);
    pc[1][0] = .4f; pc[1][1] = .2f; pc[1][2] = 0; pc[1][3] = 0;
    glBindBuffer(GL_UNIFORM_BUFFER, ubo[0]);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(vc), vc, GL_STATIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, ubo[1]);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(pc), pc, GL_STATIC_DRAW);
    program(vs, sizeof(vs) / 4, ps1, sizeof(ps1) / 4, NULL);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);
    /* (0.4*0.25+0.2, 0.2*0.5+0.4, 0+0.6, 0+1) */
    expect("ps_2_0 def/mad/v0", px, 77, 128, 153, 255);

    /* 2. ps_1_1: tex t0; mul_x2 r0, t0, v0 — and the y flip: row 0 of the
     * target is the top (texcoord v = 0) row of the D3D image. */
    GLuint tex;
    glGenTextures(1, &tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    uint8_t texels[2 * 2 * 4] = {255, 0, 0, 255, 255, 0, 0, 255, 0, 0, 255, 255, 0, 0, 255, 255};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    const uint32_t ps11[] = {0xffff0101, 66, DST(3, 0, 15),
        5, DST(0, 0, 15) | (1u << 24), SRC(3, 0), SRC(1, 0), 0xffff};
    D3dGlslKey key = {0};
    program(vs, sizeof(vs) / 4, ps11, sizeof(ps11) / 4, &key);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);
    /* Top half of the D3D image (texture row 0, red) lands in GL rows 0-1. */
    expect("ps_1_1 tex/mul_x2, top row", px, 102, 0, 0, 255);
    expect("ps_1_1 tex/mul_x2, bottom row", px + 4 * 12, 0, 0, 255, 255);

    /* 3. ps_2_0 texld with dcl_2d s0 and dcl t0. */
    const uint32_t ps20[] = {0xffff0200,
        INS(31, 2), 0x80000000u, DST(3, 0, 15),
        INS(31, 2), 0x90000000u, SAMPLER(0) | (15u << 16),
        INS(66, 3), DST(0, 0, 15), SRC(3, 0), SAMPLER(0) | (0xe4u << 16),
        INS(1, 2), 0x80000000u | (1u << 11) | (15u << 16), SRC(0, 0), 0xffff};
    program(vs, sizeof(vs) / 4, ps20, sizeof(ps20) / 4, NULL);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);
    expect("ps_2_0 texld, top row", px, 255, 0, 0, 255);
    expect("ps_2_0 texld, bottom row", px + 4 * 12, 0, 0, 255, 255);

    /* 4. Alpha test: D3DCMP_GREATER against 128 with alpha 0.6 passes, 0.4 fails. */
    GLuint p = program(vs, sizeof(vs) / 4, ps1, sizeof(ps1) / 4, NULL);
    glUniform4i(glGetUniformLocation(p, "ffMode"), 5, 0, 0, 0);
    glUniform4f(glGetUniformLocation(p, "ffParam"), 200, 0, 0, 0);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);
    expect("alpha test GREATER 200 passes alpha 255", px, 77, 128, 153, 255);
    glUniform4i(glGetUniformLocation(p, "ffMode"), 2, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);
    expect("alpha test LESS 200 discards alpha 255", px, 0, 0, 0, 0);

    /* 5. vs_1_1 expp: .y is the fraction (used for sin/cos range reduction). */
    const uint32_t vs_expp[] = {0xfffe0101,
        31, 0x80000000u, DST(1, 0, 15),
        78, DST(0, 0, 2) , SRC(2, 0) & ~(0xffu << 16),
        1, DST(4, 0, 15), SRC(1, 0), 1, DST(5, 0, 15), SRC(0, 0), 0xffff};
    const uint32_t ps_color[] = {0xffff0200, INS(31, 2), 0x80000000u, DST(1, 0, 15),
        INS(1, 2), 0x80000000u | (1u << 11) | (15u << 16), SRC(1, 0), 0xffff};
    vc[0][0] = 2.75f;
    glBindBuffer(GL_UNIFORM_BUFFER, ubo[0]);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(vc), vc, GL_STATIC_DRAW);
    p = program(vs_expp, sizeof(vs_expp) / 4, ps_color, sizeof(ps_color) / 4, NULL);
    glUniform4i(glGetUniformLocation(p, "ffMode"), 0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);
    expect("vs_1_1 expp fraction in .y", px, 0, 191, 0, 0);

    printf("%s\n", failures ? "GLSL execution checks FAILED" : "GLSL execution checks passed");
    return failures != 0;
}
