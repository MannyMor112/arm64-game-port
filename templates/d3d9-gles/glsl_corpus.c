/* Translate dumped D3D9 shaders (e.g. written by the device at CreateVertexShader/CreatePixelShader) to GLSL and compile each
 * with a headless GLES 3 context. Usage: glsl_corpus [-v] file... */
#include "d3d9_glsl.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool gl_context(void) {
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform = (void *)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay display = platform ? platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL)
                                  : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(display, NULL, NULL)) return false;
    EGLint attributes[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE}, count = 0;
    EGLConfig config;
    eglChooseConfig(display, attributes, &config, 1, &count);
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
    EGLContext context = eglCreateContext(display, count ? config : NULL, EGL_NO_CONTEXT, version);
    return context && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
}

int main(int argc, char **argv) {
    bool verbose = argc > 1 && !strcmp(argv[1], "-v");
    if (!gl_context()) { fprintf(stderr, "no GLES 3 context\n"); return 2; }
    unsigned failed = 0, total = 0;
    static char text[1 << 18];
    for (int i = 1 + verbose; i < argc; ++i) {
        FILE *f = fopen(argv[i], "rb");
        static uint32_t code[65536];
        size_t words = f ? fread(code, 4, 65536, f) : 0;
        if (f) fclose(f);
        D3dShaderInfo info;
        D3dGlslKey key = {.color_inputs = 0};
        ++total;
        size_t length = d3d9_glsl(code, words, &key, text, sizeof(text), &info);
        if (!length) {
            printf("%s: translate: %s\n", argv[i], info.error);
            ++failed;
            continue;
        }
        if (verbose) printf("== %s\n%s", argv[i], text);
        GLuint shader = glCreateShader(info.pixel ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        const char *source = text;
        glShaderSource(shader, 1, &source, NULL);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048];
            glGetShaderInfoLog(shader, sizeof(log), NULL, log);
            printf("%s: compile: %s\n%s", argv[i], log, verbose ? "" : text);
            ++failed;
        }
        glDeleteShader(shader);
    }
    printf("%u/%u shaders translated and compiled\n", total - failed, total);
    return failed != 0;
}
