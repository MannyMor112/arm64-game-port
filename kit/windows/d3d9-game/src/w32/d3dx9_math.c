/* d3dx9_math.c - D3DX9 vector, quaternion and right-handed camera helpers. stdcall; float arguments arrive as their bits.
 * Every result goes through a local copy: D3DX allows the output to be one of the inputs. */
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "w32.h"

typedef struct { float m[4][4]; } M;
#define G(T, a) ((T *)(uintptr_t)(uint32_t)(a))
static float f32(int32_t b) { float f; memcpy(&f, &b, 4); return f; }
static int32_t put(int32_t out, const void *v, size_t n) { memcpy(G(void, out), v, n); return out; }
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void norm3(float *v) { float l = sqrtf(dot3(v, v)); if (l > 0) { v[0] /= l; v[1] /= l; v[2] /= l; } else v[0] = v[1] = v[2] = 0; }
static void cross(float *o, const float *a, const float *b) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }

int32_t D3DXVec4Transform(int32_t out, int32_t v, int32_t m) {
    const float *a = G(float, v); const M *b = G(M, m); float r[4];
    for (int i = 0; i < 4; i++) r[i] = a[0] * b->m[0][i] + a[1] * b->m[1][i] + a[2] * b->m[2][i] + a[3] * b->m[3][i];
    return put(out, r, 16);
}
int32_t D3DXQuaternionMultiply(int32_t out, int32_t q1, int32_t q2) {        /* rotation q1 followed by q2, that is q2 * q1 */
    const float *a = G(float, q1), *b = G(float, q2);
    float r[4] = { b[3] * a[0] + b[0] * a[3] + b[1] * a[2] - b[2] * a[1], b[3] * a[1] - b[0] * a[2] + b[1] * a[3] + b[2] * a[0],
                   b[3] * a[2] + b[0] * a[1] - b[1] * a[0] + b[2] * a[3], b[3] * a[3] - b[0] * a[0] - b[1] * a[1] - b[2] * a[2] };
    return put(out, r, 16);
}
int32_t D3DXQuaternionRotationMatrix(int32_t out, int32_t pm) {
    const float (*m)[4] = G(M, pm)->m; float q[4], t = m[0][0] + m[1][1] + m[2][2] + 1.f;
    if (t > 1.f) { float s = 2.f * sqrtf(t); q[0] = (m[1][2] - m[2][1]) / s; q[1] = (m[2][0] - m[0][2]) / s; q[2] = (m[0][1] - m[1][0]) / s; q[3] = .25f * s; return put(out, q, 16); }
    int i = m[1][1] > m[0][0] ? 1 : 0; if (m[2][2] > m[i][i]) i = 2;
    int j = (i + 1) % 3, k = (i + 2) % 3; float s = 2.f * sqrtf(1.f + m[i][i] - m[j][j] - m[k][k]);
    q[i] = .25f * s; q[j] = (m[i][j] + m[j][i]) / s; q[k] = (m[i][k] + m[k][i]) / s; q[3] = (m[j][k] - m[k][j]) / s;
    return put(out, q, 16);
}
int32_t D3DXMatrixRotationQuaternion(int32_t out, int32_t pq) {
    const float *q = G(float, pq); float x = q[0], y = q[1], z = q[2], w = q[3];
    M r = {{{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0}, {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0},
            {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0}, {0, 0, 0, 1}}};
    return put(out, &r, 64);
}
int32_t D3DXMatrixReflect(int32_t out, int32_t plane) {
    const float *s = G(float, plane); float l = sqrtf(dot3(s, s)), p[4]; for (int i = 0; i < 4; i++) p[i] = l > 0 ? s[i] / l : 0;
    M r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r.m[i][j] = (i == j) - (j < 3 ? 2 * p[i] * p[j] : 0);
    return put(out, &r, 64);
}
int32_t D3DXMatrixOrthoRH(int32_t out, int32_t w, int32_t h, int32_t zn, int32_t zf) {
    float n = f32(zn), f = f32(zf); M r = {{{2 / f32(w)}, {0, 2 / f32(h)}, {0, 0, 1 / (n - f)}, {0, 0, n / (n - f), 1}}};
    return put(out, &r, 64);
}
int32_t D3DXMatrixPerspectiveFovRH(int32_t out, int32_t fovy, int32_t aspect, int32_t zn, int32_t zf) {
    float n = f32(zn), f = f32(zf), y = 1.f / tanf(f32(fovy) / 2); M r = {{{y / f32(aspect)}, {0, y}, {0, 0, f / (n - f), -1}, {0, 0, n * f / (n - f), 0}}};
    return put(out, &r, 64);
}
int32_t D3DXMatrixLookAtRH(int32_t out, int32_t eye, int32_t at, int32_t up) {
    const float *e = G(float, eye), *a = G(float, at); float z[3] = {e[0] - a[0], e[1] - a[1], e[2] - a[2]}, x[3], y[3];
    norm3(z); cross(x, G(float, up), z); norm3(x); cross(y, z, x);
    M r = {{{x[0], y[0], z[0], 0}, {x[1], y[1], z[1], 0}, {x[2], y[2], z[2], 0}, {-dot3(x, e), -dot3(y, e), -dot3(z, e), 1}}};
    return put(out, &r, 64);
}
