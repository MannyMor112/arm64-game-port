#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static EGLContext g;
static int init(void) {
    if (g) return 0; EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL); EGLint a, b, n; EGLConfig c;
    if (!eglInitialize(d, &a, &b) || !eglBindAPI(EGL_OPENGL_ES_API)) return -1;
    const EGLint ca[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE}; if (!eglChooseConfig(d, ca, &c, 1, &n) || n < 1) return -2;
    const EGLint pa[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE}; EGLSurface s = eglCreatePbufferSurface(d, c, pa);
    const EGLint xa[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE}; g = eglCreateContext(d, c, EGL_NO_CONTEXT, xa);
    return g && eglMakeCurrent(d, s, s, g) ? 0 : -3;
}
static GLuint comp(GLenum t, const char* ver, const char* def, const char* body, char* e, int ec) {
    const char* p[3] = {ver, def, body}; GLuint s = glCreateShader(t); glShaderSource(s, 3, p, 0); glCompileShader(s); GLint ok; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { GLsizei n = snprintf(e, ec, "%s: ", t == GL_VERTEX_SHADER ? "VS" : t == GL_FRAGMENT_SHADER ? "FS" : "CS"); glGetShaderInfoLog(s, ec - n - 1, 0, e + n); glDeleteShader(s); return 0; } return s;
}
/* returns 0 ok, 1 compile error, 2 link error; info gets the active uniforms: "name type size" */
int gles_link(const char* ver, const char* a, const char* b, char* e, int ec, char* info, int ic) {
    int r = init(); if (r) { snprintf(e, ec, "egl %d", r); return -1; } e[0] = 0; info[0] = 0;
    GLuint p = glCreateProgram(), v = 0, f = 0; 
    if (b) { v = comp(GL_VERTEX_SHADER, ver, "", a, e, ec); f = v ? comp(GL_FRAGMENT_SHADER, ver, "", b, e, ec) : 0; if (!v || !f) { glDeleteShader(v); glDeleteProgram(p); return 1; } glAttachShader(p, v); glAttachShader(p, f); }
    else { v = comp(GL_COMPUTE_SHADER, ver, "", a, e, ec); if (!v) { glDeleteProgram(p); return 1; } glAttachShader(p, v); }
    glLinkProgram(p); GLint ok; glGetProgramiv(p, GL_LINK_STATUS, &ok); if (!ok) glGetProgramInfoLog(p, ec - 1, 0, e);
    else { GLint n; int o = 0; glGetProgramiv(p, GL_ACTIVE_UNIFORMS, &n); for (int i = 0; i < n && o < ic - 300; i++) { char nm[256]; GLint sz; GLenum ty; glGetActiveUniform(p, i, 256, 0, &sz, &ty, nm); o += snprintf(info + o, ic - o, "%s %x %d\n", nm, ty, sz); } }
    glDeleteShader(v); if (f) glDeleteShader(f); glDeleteProgram(p); return ok ? 0 : 2;
}
