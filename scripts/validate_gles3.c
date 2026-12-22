#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <string.h>

static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static EGLSurface g_surf = EGL_NO_SURFACE;

int gles3_init(void) {
    if (g_ctx != EGL_NO_CONTEXT) return 0;
    g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g_dpy == EGL_NO_DISPLAY) return -1;
    EGLint maj = 0, min = 0;
    if (!eglInitialize(g_dpy, &maj, &min)) return -2;
    if (!eglBindAPI(EGL_OPENGL_ES_API)) return -3;

    const EGLint cfg_attr[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLConfig cfg;
    EGLint ncfg = 0;
    if (!eglChooseConfig(g_dpy, cfg_attr, &cfg, 1, &ncfg) || ncfg < 1) return -4;

    const EGLint pb_attr[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
    g_surf = eglCreatePbufferSurface(g_dpy, cfg, pb_attr);

    const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    g_ctx = eglCreateContext(g_dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
    if (g_ctx == EGL_NO_CONTEXT) return -5;
    if (!eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) return -6;
    return 0;
}

int gles3_compile(const char* src, int is_vertex, char* err_buf, int err_cap) {
    if (g_ctx == EGL_NO_CONTEXT) {
        int r = gles3_init();
        if (r != 0) {
            if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "egl init failed: %d", r);
            return r;
        }
    }
    GLuint sh = glCreateShader(is_vertex ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok && err_buf && err_cap > 0) {
        GLsizei len = 0;
        glGetShaderInfoLog(sh, err_cap - 1, &len, err_buf);
        err_buf[len] = '\0';
    }
    glDeleteShader(sh);
    return ok ? 0 : 1;
}
