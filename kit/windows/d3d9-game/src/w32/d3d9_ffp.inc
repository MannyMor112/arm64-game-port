/* d3d9_ffp.inc - Direct3D 9 fixed-function vertex and texture-stage pipelines as generated GLSL ES 3.00,
 * plus the draw calls shared by programmable and fixed-function rendering (included by d3d9_gles.inc).
 *
 * Either half can be combined with a translated shader: varyings and the ffMode/ffParam/ffFog epilogue
 * uniforms follow the conventions in d3d9_glsl.h. The fixed-function constants reuse the two shader
 * constant blocks: VC (vertex) and PC (pixel), laid out as the V_* and P_* indices below. */

/* attribute locations of the fixed-function vertex shader */
enum { A_POS = 0, A_WEIGHT = 1, A_INDICES = 2, A_NORMAL = 3, A_PSIZE = 4, A_DIFFUSE = 5, A_SPECULAR = 6, A_TEX = 8 };
/* vc[] layout */
enum { V_PROJ = 0, V_WV = 4, V_TEX = 20, V_MAT = 52, V_AMBIENT = 56, V_FOG = 57, V_POINT = 58, V_VIEWPORT = 59,
       V_LIGHT = 60, V_NRM = 124, V_PSCALE = 136, V_COUNT = 137 };
/* pc[] layout */
enum { P_FACTOR = 0, P_CONST = 1, P_COUNT = 9 };

typedef struct { uint8_t colorop, c1, c2, c0, alphaop, a1, a2, a0, result, tex, proj, pad; } StageKey;
typedef struct {
    uint32_t vs, ps;                      /* shader objects, 0 for fixed function */
    uint16_t colors, cubes, volumes, projected;
    /* fixed-function vertex processing */
    uint8_t rhw, normal, lighting, normalize, viewer, specular, src[4];
    uint8_t blend, fog, range_fog, psize, sprite, has_diffuse, has_specular, point_scale;
    uint8_t light[8], tci[8], ttff[8], tdim[8];
    uint8_t pspecular, pad[3];
    StageKey stage[8];
} ProgKey;
typedef struct {
    ProgKey key;
    GLuint program;
    GLint fixup, ff_mode, ff_param, ff_fog, bem_m, bem_l;
    uint32_t input_mask, sampler_mask, vc_size, pc_size;
    int used, failed;
} Prog;

typedef struct { char *p; size_t cap, len; } GText;
static void gput(GText *t, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(t->p + t->len, t->cap - t->len, fmt, ap);
    va_end(ap);
    if (n > 0) t->len += (size_t)n < t->cap - t->len ? (size_t)n : t->cap - t->len - 1;
}

/* constants the program reads: lights and normals come last in the layout */
static int ffp_vc_count(const ProgKey *k) { return k->lighting || k->normal || k->point_scale ? V_COUNT : V_LIGHT; }
static void ffp_vertex_text(const ProgKey *k, char *out, size_t cap) {
    GText t = {out, cap, 0};
    gput(&t, "#version 300 es\nprecision highp float;\nprecision highp int;\n"
             "layout(std140) uniform VC { vec4 vc[%d]; };\nuniform vec4 posFixup;\ninvariant gl_Position;\n"
             "layout(location=0) in vec4 aPos;\nlayout(location=1) in vec4 aWeight;\nlayout(location=3) in vec4 aNormal;\n"
             "layout(location=4) in vec4 aPsize;\nlayout(location=5) in vec4 aDiffuse;\nlayout(location=6) in vec4 aSpecular;\n", ffp_vc_count(k));
    for (int i = 0; i < 8; i++) gput(&t, "layout(location=%d) in vec4 aT%d;\n", A_TEX + i, i);
    gput(&t, "out vec4 vD0, vD1, vT0, vT1, vT2, vT3, vT4, vT5, vT6, vT7;\nout float vFog, vW;\n"
             "vec4 xf(vec4 v, int r) { return v.x*vc[r] + v.y*vc[r+1] + v.z*vc[r+2] + v.w*vc[r+3]; }\n"
             "vec3 xn(vec3 v, int r) { return v.x*vc[r].xyz + v.y*vc[r+1].xyz + v.z*vc[r+2].xyz; }\n"
             "vec3 nz(vec3 v) { float d = dot(v, v); return d > 0.0 ? v * inversesqrt(d) : vec3(0.0); }\n"
             "void main() {\n");
    const char *dif = k->has_diffuse ? (k->colors >> A_DIFFUSE & 1 ? "aDiffuse.zyxw" : "aDiffuse") : "vec4(1.0)";
    const char *spc = k->has_specular ? (k->colors >> A_SPECULAR & 1 ? "aSpecular.zyxw" : "aSpecular") : "vec4(0.0)";
    gput(&t, "    vec4 dif = %s, spc = %s;\n    vec3 P = vec3(0.0), N = vec3(0.0);\n    float fog = 1.0;\n", dif, spc);
    if (k->rhw) {
        gput(&t, "    float w = aPos.w != 0.0 ? 1.0 / aPos.w : 1.0;\n"
                 "    vec2 p = (aPos.xy + 0.5 - vc[%d].xy) * 2.0 / vc[%d].zw - 1.0;\n"
                 "    gl_Position = vec4(p * w, %s * w, w);\n    vW = w;\n"
                 "    vD0 = dif; vD1 = spc; vFog = spc.a;\n", V_VIEWPORT, V_VIEWPORT,
             d3d9_zero_to_one ? "clamp(aPos.z, 0.0, 1.0)" : "(2.0 * clamp(aPos.z, 0.0, 1.0) - 1.0)");
    } else {
        gput(&t, "    vec4 pos = vec4(aPos.xyz, 1.0);\n");
        if (k->blend) {
            /* k->blend = number of explicit weights; the last matrix gets the remainder */
            gput(&t, "    float rest = 1.0;\n");
            for (int i = 0; i <= k->blend; i++) {
                char wt[24];
                if (i < k->blend) snprintf(wt, sizeof wt, "aWeight.%c", "xyzw"[i]); else snprintf(wt, sizeof wt, "rest");
                gput(&t, "    P += xf(pos, %d).xyz * %s;\n", V_WV + 4 * i, wt);
                if (k->normal) gput(&t, "    N += xn(aNormal.xyz, %d) * %s;\n", V_NRM + 3 * i, wt);
                if (i < k->blend) gput(&t, "    rest -= %s;\n", wt);
            }
        } else {
            gput(&t, "    P = xf(pos, %d).xyz;\n", V_WV);
            if (k->normal) gput(&t, "    N = xn(aNormal.xyz, %d);\n", V_NRM);
        }
        if (k->normalize) gput(&t, "    N = nz(N);\n");
        gput(&t, "    vec4 oPos = xf(vec4(P, 1.0), %d);\n", V_PROJ);
        if (k->lighting) {
            static const char *mat[4] = {"vc[52]", "vc[53]", "vc[54]", "vc[55]"};
            const char *m[4];
            for (int i = 0; i < 4; i++) m[i] = k->src[i] == 1 ? "dif" : k->src[i] == 2 ? "spc" : mat[i];
            gput(&t, "    vec3 amb = vc[%d].rgb, ld = vec3(0.0), ls = vec3(0.0), V = %s;\n", V_AMBIENT,
                 k->viewer ? "nz(-P)" : "vec3(0.0, 0.0, -1.0)");
            for (int i = 0; i < 8; i++) {
                if (!k->light[i]) continue;
                int b = V_LIGHT + 8 * i;
                gput(&t, "    {\n        float att = 1.0;\n");
                if (k->light[i] == 3) gput(&t, "        vec3 L = -vc[%d].xyz;\n", b + 4);
                else {
                    gput(&t, "        vec3 L = vc[%d].xyz - P; float d = length(L); L = nz(L);\n"
                             "        att = d > vc[%d].w ? 0.0 : 1.0 / max(vc[%d].x + d * (vc[%d].y + d * vc[%d].z), 1e-6);\n",
                         b + 3, b + 5, b + 5, b + 5, b + 5);
                    if (k->light[i] == 2)
                        gput(&t, "        float rho = dot(-L, vc[%d].xyz);\n"
                                 "        att *= rho > vc[%d].x ? 1.0 : rho <= vc[%d].y ? 0.0 :\n"
                                 "               pow((rho - vc[%d].y) / (vc[%d].x - vc[%d].y), vc[%d].z);\n",
                             b + 4, b + 6, b + 6, b + 6, b + 6, b + 6, b + 6);
                }
                gput(&t, "        float nl = max(dot(N, L), 0.0);\n        amb += vc[%d].rgb * att;\n"
                         "        ld += vc[%d].rgb * nl * att;\n", b + 2, b);
                if (k->specular)
                    gput(&t, "        float nh = dot(N, nz(L + V));\n"
                             "        if (nl > 0.0 && nh > 0.0) ls += vc[%d].rgb * pow(nh, vc[%d].x) * att;\n", b + 1, V_FOG);
                gput(&t, "    }\n");
            }
            gput(&t, "    vD0 = clamp(vec4(%s.rgb + %s.rgb * amb + %s.rgb * ld, %s.a), 0.0, 1.0);\n", m[3], m[1], m[0], m[0]);
            if (k->specular) gput(&t, "    vD1 = clamp(vec4(%s.rgb * ls, %s.a), 0.0, 1.0);\n", m[2], m[2]);
            else gput(&t, "    vD1 = vec4(0.0);\n");
        } else gput(&t, "    vD0 = dif; vD1 = spc;\n");
        if (k->fog) {
            gput(&t, "    float fd = %s;\n", k->range_fog ? "length(P)" : "abs(P.z)");
            if (k->fog == 3) gput(&t, "    fog = (vc[%d].z - fd) / (vc[%d].z - vc[%d].y);\n", V_FOG, V_FOG, V_FOG);
            else if (k->fog == 1) gput(&t, "    fog = exp(-vc[%d].w * fd);\n", V_FOG);
            else gput(&t, "    fog = exp(-(vc[%d].w * fd) * (vc[%d].w * fd));\n", V_FOG, V_FOG);
        } else gput(&t, "    fog = spc.a;\n");
        gput(&t, "    vFog = clamp(fog, 0.0, 1.0);\n");
    }
    for (int i = 0; i < 8; i++) {
        int mode = k->tci[i] >> 4, idx = k->tci[i] & 7;
        char src[96];
        if (mode == 0) {
            if (!k->tdim[i]) snprintf(src, sizeof src, "vec4(0.0)");
            else if (k->tdim[i] == 1) snprintf(src, sizeof src, "vec4(aT%d.x, 1.0, 0.0, 0.0)", idx);
            else if (k->tdim[i] == 2) snprintf(src, sizeof src, "vec4(aT%d.xy, 1.0, 0.0)", idx);
            else if (k->tdim[i] == 3) snprintf(src, sizeof src, "vec4(aT%d.xyz, 1.0)", idx);
            else snprintf(src, sizeof src, "aT%d", idx);
        } else if (mode == 1) snprintf(src, sizeof src, "vec4(N, 1.0)");
        else if (mode == 2) snprintf(src, sizeof src, "vec4(P, 1.0)");
        else if (mode == 3) snprintf(src, sizeof src, "vec4(reflect(nz(P), N), 1.0)");
        else snprintf(src, sizeof src, "sph");
        if (mode == 4) gput(&t, "    vec4 sph; { vec3 r = reflect(nz(P), N); float m = 2.0 * sqrt(r.x*r.x + r.y*r.y + (r.z-1.0)*(r.z-1.0));\n"
                                "        sph = vec4(r.x / m + 0.5, r.y / m + 0.5, 0.0, 1.0); }\n");
        int count = k->ttff[i] & 7;
        if (count && !k->rhw) gput(&t, "    vT%d = xf(%s, %d);\n", i, src, V_TEX + 4 * i);
        else gput(&t, "    vT%d = %s;\n", i, src);
        /* projected coordinates are always divided by .w in the pixel stage */
        if (k->ttff[i] & 8) {
            int last = count ? count : k->tdim[i];
            if (last >= 1 && last < 4) gput(&t, "    vT%d.w = vT%d.%c;\n", i, i, "xyz"[last - 1]);
        }
    }
    if (!k->rhw)
        gput(&t, "    gl_Position = vec4(oPos.x, -oPos.y, %s, oPos.w);\n"
                 "    gl_Position.xy += posFixup.xy * oPos.w;\n    vW = oPos.w;\n", d3d9_zero_to_one ? "oPos.z" : "2.0 * oPos.z - oPos.w");
    gput(&t, "    float ps = %s;\n", k->psize ? "aPsize.x" : "vc[58].x");
    if (k->point_scale && !k->rhw)
        gput(&t, "    { float d = length(P); ps = vc[59].w * ps * inversesqrt(max(vc[%d].x + d * (vc[%d].y + d * vc[%d].z), 1e-9)); }\n",
             V_PSCALE, V_PSCALE, V_PSCALE);
    gput(&t, "    gl_PointSize = clamp(ps, max(vc[58].y, 1.0), vc[58].z);\n}\n");
}

static void ffp_arg(char *out, size_t cap, unsigned arg, int stage) {
    static const char *base[] = {"dif", "cur", "tex", "pc[0]", "spc", "tmp", ""};
    char b[16];
    unsigned a = arg & 15;
    if (a == 6) snprintf(b, sizeof b, "pc[%d]", P_CONST + stage);
    else snprintf(b, sizeof b, "%s", a < 6 ? base[a] : "cur");
    char r[32];
    if (arg & 0x20) snprintf(r, sizeof r, "%s.aaaa", b); else snprintf(r, sizeof r, "%s", b);
    if (arg & 0x10) snprintf(out, cap, "(1.0 - %s)", r); else snprintf(out, cap, "%s", r);
}
static void ffp_op(GText *t, unsigned op, unsigned r1, unsigned r2, unsigned r0, int stage) {
    char a[48], b[48], c[48];
    ffp_arg(a, sizeof a, r1, stage); ffp_arg(b, sizeof b, r2, stage); ffp_arg(c, sizeof c, r0, stage);
    switch (op) {
    case 2: gput(t, "%s", a); break;
    case 3: gput(t, "%s", b); break;
    case 4: gput(t, "%s * %s", a, b); break;
    case 5: gput(t, "%s * %s * 2.0", a, b); break;
    case 6: gput(t, "%s * %s * 4.0", a, b); break;
    case 7: gput(t, "%s + %s", a, b); break;
    case 8: gput(t, "%s + %s - 0.5", a, b); break;
    case 9: gput(t, "(%s + %s - 0.5) * 2.0", a, b); break;
    case 10: gput(t, "%s - %s", a, b); break;
    case 11: gput(t, "%s + %s - %s * %s", a, b, a, b); break;
    case 12: gput(t, "mix(%s, %s, dif.a)", b, a); break;
    case 13: gput(t, "mix(%s, %s, tex.a)", b, a); break;
    case 14: gput(t, "mix(%s, %s, pc[0].a)", b, a); break;
    case 15: gput(t, "%s + %s * (1.0 - tex.a)", a, b); break;
    case 16: gput(t, "mix(%s, %s, cur.a)", b, a); break;
    case 18: gput(t, "%s + (%s).a * %s", a, a, b); break;
    case 19: gput(t, "%s * %s + (%s).a", a, b, a); break;
    case 20: gput(t, "(1.0 - (%s).a) * %s + %s", a, b, a); break;
    case 21: gput(t, "(1.0 - %s) * %s + (%s).a", a, b, a); break;
    case 24: gput(t, "vec4(4.0 * dot((%s).rgb - 0.5, (%s).rgb - 0.5))", a, b); break;
    case 25: gput(t, "%s + %s * %s", c, a, b); break;
    case 26: gput(t, "mix(%s, %s, %s)", b, a, c); break;
    default: gput(t, "cur"); gles_log_once("texture stage operation", op); break;
    }
}
static void ffp_pixel_text(const ProgKey *k, char *out, size_t cap) {
    GText t = {out, cap, 0};
    gput(&t, "#version 300 es\nprecision highp float;\nprecision highp int;\nlayout(std140) uniform PC { vec4 pc[9]; };\n"
             "uniform ivec4 ffMode;\nuniform vec4 ffParam, ffFog;\n");
    for (int i = 0; i < 8; i++)
        if (k->stage[i].tex) gput(&t, "uniform highp %s s%d;\n", k->stage[i].tex == 3 ? "samplerCube" : k->stage[i].tex == 4 ? "sampler3D" : "sampler2D", i);
    gput(&t, "in vec4 vD0, vD1, vT0, vT1, vT2, vT3, vT4, vT5, vT6, vT7;\nin float vFog, vW;\n"
             "layout(location=0) out vec4 fragColor;\nvoid main() {\n"
             "    vec4 dif = vD0, spc = vD1, cur = vD0, tmp = vec4(0.0), tex = vec4(1.0);\n");
    for (int i = 0; i < 8; i++) {
        const StageKey *s = &k->stage[i];
        if (s->colorop <= 1) break;
        if (s->tex) {
            char crd[64];
            if (k->sprite && s->tex == 2) snprintf(crd, sizeof crd, "vec2(gl_PointCoord.x, 1.0 - gl_PointCoord.y)");
            else if (s->tex == 2) snprintf(crd, sizeof crd, s->proj ? "vT%d.xy / vT%d.w" : "vT%d.xy", i, i);
            else snprintf(crd, sizeof crd, s->proj ? "vT%d.xyz / vT%d.w" : "vT%d.xyz", i, i);
            gput(&t, "    tex = texture(s%d, %s);\n", i, crd);
        }
        gput(&t, "    { vec4 r = cur;\n      r = ");
        ffp_op(&t, s->colorop, s->c1, s->c2, s->c0, i);
        gput(&t, ";\n");
        if (s->colorop != 24) {
            if (s->alphaop <= 1) gput(&t, "      r.a = cur.a;\n");
            else { gput(&t, "      r.a = ("); ffp_op(&t, s->alphaop, s->a1, s->a2, s->a0, i); gput(&t, ").a;\n"); }
        }
        gput(&t, "      %s = clamp(r, 0.0, 1.0); }\n", s->result == 5 ? "tmp" : "cur");
    }
    if (k->pspecular) gput(&t, "    cur.rgb = min(cur.rgb + spc.rgb, 1.0);\n");
    gput(&t, "    if (ffMode.x != 0 && ffMode.x != 8) {\n"
             "        float a = floor(clamp(cur.a, 0.0, 1.0) * 255.0 + 0.5), r = ffParam.x;\n"
             "        bool pass = ffMode.x == 2 ? a < r : ffMode.x == 3 ? a == r : ffMode.x == 4 ? a <= r :\n"
             "                    ffMode.x == 5 ? a > r : ffMode.x == 6 ? a != r : ffMode.x == 7 ? a >= r : false;\n"
             "        if (!pass) discard;\n    }\n"
             "    if (ffMode.y != 0) {\n"
             "        float d = ffMode.z != 0 ? vW : gl_FragCoord.z, f = vFog;\n"
             "        if (ffMode.y == 3) f = (ffFog.y - d) / (ffFog.y - ffFog.x);\n"
             "        else if (ffMode.y == 1) f = exp(-ffFog.z * d);\n"
             "        else if (ffMode.y == 2) f = exp(-(ffFog.z * d) * (ffFog.z * d));\n"
             "        cur.rgb = mix(ffParam.yzw, cur.rgb, clamp(f, 0.0, 1.0));\n    }\n    fragColor = cur;\n}\n");
}

/* ---- program cache ---- */
static void gles_dump_text(const char *tag, unsigned n, const char *text) {
    const char *dir = getenv("W32_SHADER_DUMP");
    if (!dir) return;
    char nm[512]; snprintf(nm, sizeof nm, "%s/%s_%u.glsl", dir, tag, n);
    FILE *f = fopen(nm, "wb"); if (f) { fputs(text, f); fclose(f); }
}
static Prog *gles_get_program(const ProgKey *key) {
    static Prog progs[2048];
    static Prog *last;
    static unsigned built;
    if (last && !memcmp(&last->key, key, sizeof *key)) return last->failed ? NULL : last;
    uint32_t h = 2166136261u;
    const uint8_t *kb = (const uint8_t *)key;
    for (size_t i = 0; i < sizeof *key; i++) h = (h ^ kb[i]) * 16777619u;
    for (unsigned probe = 0; probe < 2048; ++probe) {
        Prog *p = &progs[(h + probe) & 2047u];
        if (p->used) {
            if (memcmp(&p->key, key, sizeof *key)) continue;
            last = p;
            return p->failed ? NULL : p;
        }
        p->used = 1; p->key = *key; last = p;
        D3dShaderInfo info;
        if (key->vs) {
            D3dGlslKey gk = {.color_inputs = key->colors};
            Obj *s = obj_of(key->vs);
            if (!d3d9_glsl((const uint32_t *)(uintptr_t)s->data, s->size / 4, &gk, gles_vtext, sizeof gles_vtext, &info)) {
                p->failed = 1; w32_log("GLES: vertex shader %#x: %s", key->vs, info.error); return NULL;
            }
            p->input_mask = info.input_mask;
        } else ffp_vertex_text(key, gles_vtext, sizeof gles_vtext);
        if (key->ps) {
            D3dGlslKey gk = {.cube_samplers = key->cubes, .volume_samplers = key->volumes, .projected = key->projected};
            Obj *s = obj_of(key->ps);
            if (!d3d9_glsl((const uint32_t *)(uintptr_t)s->data, s->size / 4, &gk, gles_ptext, sizeof gles_ptext, &info)) {
                p->failed = 1; w32_log("GLES: pixel shader %#x: %s", key->ps, info.error); return NULL;
            }
            p->sampler_mask = info.sampler_mask;
        } else {
            ffp_pixel_text(key, gles_ptext, sizeof gles_ptext);
            for (int i = 0; i < 8; i++) if (key->stage[i].tex) p->sampler_mask |= 1u << i;
        }
        gles_dump_text("vs", built, gles_vtext); gles_dump_text("ps", built, gles_ptext);
        if (getenv("W32_SHADER_DUMP")) w32_log("GLES: program %u: vs %#x ps %#x", built, key->vs, key->ps);
        built++;
        GLuint v = gles_compile(GL_VERTEX_SHADER, gles_vtext), f = v ? gles_compile(GL_FRAGMENT_SHADER, gles_ptext) : 0;
        GLuint program = glCreateProgram();
        GLint ok = 0;
        if (v && f) { glAttachShader(program, v); glAttachShader(program, f); glLinkProgram(program); glGetProgramiv(program, GL_LINK_STATUS, &ok); }
        if (v) glDeleteShader(v);
        if (f) glDeleteShader(f);
        if (!ok) {
            char log[1024] = ""; GLsizei n = 0;
            glGetProgramInfoLog(program, sizeof log - 1, &n, log);
            w32_log("GLES: link failed vs %#x ps %#x: %s", key->vs, key->ps, log);
            glDeleteProgram(program); p->failed = 1; return NULL;
        }
        p->program = program;
        glUseProgram(program); gl.cur_program = program;
        p->vc_size = key->vs ? 256 * 16 : (uint32_t)ffp_vc_count(key) * 16; p->pc_size = key->ps ? 224 * 16 : P_COUNT * 16;
        GLuint block = glGetUniformBlockIndex(program, "VC");
        if (block != GL_INVALID_INDEX) glUniformBlockBinding(program, block, 0);
        block = glGetUniformBlockIndex(program, "PC");
        if (block != GL_INVALID_INDEX) glUniformBlockBinding(program, block, 1);
        for (int i = 0; i < 16; ++i) {
            char nm[8]; snprintf(nm, sizeof nm, "s%d", i);
            GLint loc = glGetUniformLocation(program, nm);
            if (loc >= 0) glUniform1i(loc, i);
        }
        p->fixup = glGetUniformLocation(program, "posFixup");
        p->ff_mode = glGetUniformLocation(program, "ffMode");
        p->ff_param = glGetUniformLocation(program, "ffParam");
        p->ff_fog = glGetUniformLocation(program, "ffFog");
        p->bem_m = glGetUniformLocation(program, "bemM"); p->bem_l = glGetUniformLocation(program, "bemL");
        return p;
    }
    gles_log_once("program cache full", 0);
    return NULL;
}

/* ---- constants ---- */
static void mat_mul(float *o, const float *a, const float *b) {
    float r[16];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++)
        r[i*4+j] = a[i*4]*b[j] + a[i*4+1]*b[4+j] + a[i*4+2]*b[8+j] + a[i*4+3]*b[12+j];
    memcpy(o, r, sizeof r);
}
/* inverse transpose of the upper 3x3, as three rows padded to vec4 */
static void mat_normal(float *o, const float *m) {
    float c[9] = { m[5]*m[10]-m[6]*m[9], m[6]*m[8]-m[4]*m[10], m[4]*m[9]-m[5]*m[8],
                   m[2]*m[9]-m[1]*m[10], m[0]*m[10]-m[2]*m[8], m[1]*m[8]-m[0]*m[9],
                   m[1]*m[6]-m[2]*m[5], m[2]*m[4]-m[0]*m[6], m[0]*m[5]-m[1]*m[4] };
    float det = m[0]*c[0] + m[1]*c[1] + m[2]*c[2], s = det != 0 ? 1.f / det : 0;
    for (int r = 0; r < 3; r++) { for (int k = 0; k < 3; k++) o[r*4+k] = c[r*3+k] * s; o[r*4+3] = 0; }
}
static void unpack_color(float *o, uint32_t c) {
    o[0] = (c >> 16 & 255) / 255.f; o[1] = (c >> 8 & 255) / 255.f; o[2] = (c & 255) / 255.f; o[3] = (c >> 24) / 255.f;
}
static void ffp_vertex_constants(const ProgKey *k, const int *lights, float (*v)[4]) {
    const float *view = (const float *)g_transform[2];
    memcpy(v[V_PROJ], g_transform[3], 64);
    for (int i = 0; i <= k->blend; i++) {
        mat_mul(v[V_WV + 4*i], (const float *)g_transform[256 + i], view);
        if (k->normal) mat_normal(v[V_NRM + 3*i], v[V_WV + 4*i]);
    }
    for (int i = 0; i < 8; i++) if (k->ttff[i] & 7) memcpy(v[V_TEX + 4*i], g_transform[16 + i], 64);
    /* D3DMATERIAL9: diffuse, ambient, specular, emissive, power */
    memcpy(v[V_MAT], g_material, 64);
    unpack_color(v[V_AMBIENT], g_render_states[139]);
    memcpy(&v[V_FOG][0], &g_material[16], 4);
    v[V_FOG][1] = state_float(36); v[V_FOG][2] = state_float(37); v[V_FOG][3] = state_float(38);
    if (v[V_FOG][1] == v[V_FOG][2]) v[V_FOG][2] += 1.f;
    v[V_POINT][0] = state_float(154); v[V_POINT][1] = state_float(155); v[V_POINT][2] = state_float(166);
    for (int i = 0; i < 4; i++) v[V_VIEWPORT][i] = (float)(int)g_viewport[i];
    if (k->point_scale) { v[V_PSCALE][0] = state_float(158); v[V_PSCALE][1] = state_float(159); v[V_PSCALE][2] = state_float(160); v[V_PSCALE][3] = 0; }
    for (int i = 0; i < 8; i++) {
        if (!k->light[i]) continue;
        const float *l = (const float *)g_lights[lights[i]];
        float (*o)[4] = &v[V_LIGHT + 8*i];
        memcpy(o[0], l + 1, 16); memcpy(o[1], l + 5, 16); memcpy(o[2], l + 9, 16);
        const float *p = l + 13, *d = l + 16;
        float n[3];
        for (int c = 0; c < 3; c++) {
            o[3][c] = p[0]*view[c] + p[1]*view[4+c] + p[2]*view[8+c] + view[12+c];
            n[c] = d[0]*view[c] + d[1]*view[4+c] + d[2]*view[8+c];
        }
        float len = sqrtf(n[0]*n[0] + n[1]*n[1] + n[2]*n[2]);
        for (int c = 0; c < 3; c++) o[4][c] = len > 0 ? n[c] / len : 0;
        o[5][0] = l[21]; o[5][1] = l[22]; o[5][2] = l[23]; o[5][3] = l[19];
        o[6][0] = cosf(l[24] * 0.5f); o[6][1] = cosf(l[25] * 0.5f); o[6][2] = l[20]; o[6][3] = 0;
        if (o[6][0] <= o[6][1]) o[6][0] = o[6][1] + 1e-5f;
    }
}

/* ---- streaming buffers: append; gen changes when a new piece of memory is started ---- */
typedef struct { GLuint name; uint32_t size, pos, gen; Pers p; } Ring;
static uint32_t ring_put(Ring *r, GLenum target, const void *data, uint32_t size, uint32_t align) {
    uint32_t pos = (r->pos + align - 1) / align * align;
    gst.puts++; gst.put_kb += size;
    if (gles_storage) {
        if (!r->p.map || size > r->p.size) {
            if (r->p.map) glDeleteBuffers(1, &r->p.name);
            uint32_t want = 1u << 20; while (want < size) want *= 2;
            if (pers_make(&r->p, target, want, 6)) { r->name = r->p.name; r->gen++; pos = 0; }
        } else if (pos + size > r->p.size) { pers_next(&r->p); r->gen++; pos = 0; }
        if (r->p.map) {
            uint32_t at = r->p.slice * r->p.size + pos;
            glBindBuffer(target, r->name);
            memcpy(r->p.map + at, data, size); r->pos = pos + size;
            return at;
        }
        r->size = 0;
    }
    if (!r->size) { glGenBuffers(1, &r->name); pos = 0; }
    glBindBuffer(target, r->name);
    if (!r->size || pos + size > r->size) {
        if (r->size < (4u << 20)) r->size = 4u << 20;
        if (size > r->size) r->size = size;
        glBufferData(target, r->size, NULL, GL_STREAM_DRAW);
        pos = 0; r->gen++;
    }
    glBufferSubData(target, pos, size, data);
    r->pos = pos + size;
    return pos;
}
static Ring g_vring, g_iring, g_uring;
/* A game whose 2D layer goes through a vertex shader stretches it on a wide screen (W90). A port may look at the constants and vertices of a draw and
 * answer with other constants (same layout), or NULL. Only called for pictures wider than 4:3. */
__attribute__((weak)) const void *w32_vs_constants(const float (*c)[4], const uint8_t *v, uint32_t stride, uint32_t n, float aspect);
/* A film made for 4:3 is one picture over the whole screen: no constants to change, and its triangle may reach beyond the screen. A port that knows such
 * a draw answers with the shape of the film (4 / 3.f), and the draw goes into a viewport of that shape in the middle; 0 = leave it alone (W96). */
__attribute__((weak)) float w32_film_shape(const float (*c)[4], uint32_t n, uint32_t tex_w, uint32_t tex_h, int is_target);
static void put_constants(int slot, const void *data, uint32_t size) {
    static uint8_t last[2][256 * 16]; static uint32_t last_size[2]; static GLint align;
    if (!align) { glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &align); if (align < 16) align = 16; }
    if (last_size[slot] == size && !memcmp(last[slot], data, size)) return;
    gst.consts++;
    /* a wrap replaces the storage, so the other slot has to be written again */
    uint32_t before = g_uring.gen, pos = ring_put(&g_uring, GL_UNIFORM_BUFFER, data, size, (uint32_t)align);
    glBindBufferRange(GL_UNIFORM_BUFFER, (GLuint)slot, g_uring.name, pos, size);
    memcpy(last[slot], data, size); last_size[slot] = size;
    if (g_uring.gen != before && last_size[!slot]) {
        pos = ring_put(&g_uring, GL_UNIFORM_BUFFER, last[!slot], last_size[!slot], (uint32_t)align);
        glBindBufferRange(GL_UNIFORM_BUFFER, (GLuint)!slot, g_uring.name, pos, last_size[!slot]);
    }
}

/* ---- vertex layout ---- */
static int fvf_elements(uint32_t fvf, VtxElem *e) {
    int n = 0; uint16_t off = 0;
#define ADD(T, U, I, B) (e[n++] = (VtxElem){0, off, (T), 0, (U), (I)}, off += (B))
    unsigned pos = fvf & 0x400e;
    if (pos == 4) ADD(3, 9, 0, 16);
    else if (pos == 0x4002) ADD(3, 0, 0, 16);
    else {
        ADD(2, 0, 0, 12);
        int betas = (pos & 0xe) >= 6 ? ((int)(pos & 0xe) - 4) / 2 : 0, w = betas;
        if (betas && (fvf & 0x9000)) w--;
        if (w) ADD((uint8_t)((w > 4 ? 4 : w) - 1), 1, 0, (uint16_t)(4 * w));
        if (w < betas) ADD(fvf & 0x1000 ? 5 : 4, 2, 0, 4);
    }
    if (fvf & 0x10) ADD(2, 3, 0, 12);
    if (fvf & 0x20) ADD(0, 4, 0, 4);
    if (fvf & 0x40) ADD(4, 10, 0, 4);
    if (fvf & 0x80) ADD(4, 10, 1, 4);
    for (unsigned i = 0; i < (fvf >> 8 & 15) && i < 8; i++) {
        static const uint8_t dims[] = {2, 3, 4, 1};
        unsigned d = dims[fvf >> (16 + 2 * i) & 3];
        ADD((uint8_t)(d - 1), 5, (uint8_t)i, (uint16_t)(4 * d));
    }
#undef ADD
    return n;
}
static int ffp_location(const VtxElem *e) {
    switch (e->usage) {
    case 0: case 9: return e->index ? -1 : A_POS;
    case 1: return e->index ? -1 : A_WEIGHT;
    case 2: return e->index ? -1 : A_INDICES;
    case 3: return e->index ? -1 : A_NORMAL;
    case 4: return e->index ? -1 : A_PSIZE;
    case 5: return e->index < 8 ? A_TEX + e->index : -1;
    case 10: return e->index < 2 ? A_DIFFUSE + e->index : -1;
    default: return -1;
    }
}

typedef struct {
    int up;                 /* vertices come from up_name at up_off instead of the streams */
    GLuint up_name; uint32_t up_off, up_stride; const uint8_t *up_data;
    int64_t base, first; uint32_t n;      /* the vertices this draw uses */
} VtxSource;

/* Bind state and program for a draw. Returns 0 if the draw cannot be done. */
static int gles_setup(const VtxSource *src) {
    VtxElem elems[64];
    int nelem = g_cur_decl ? gles_parse_decl(elems, 64) : g_fvf ? fvf_elements(g_fvf, elems) : 0;
    if (!nelem) { gles_log_once("draw without a vertex layout", g_cur_decl); return 0; }
    uint32_t vs = g_cur_vs, ps = g_cur_ps;
    for (int i = 0; i < nelem; i++) if (elems[i].usage == 9) vs = 0;  /* pretransformed vertices skip the shader */
    const D3dShaderInfo *vscan = vs ? gles_scan(vs) : NULL;
    if (vs && !vscan) return 0;

    ProgKey k; memset(&k, 0, sizeof k);
    int loc[64]; uint32_t have = 0;
    for (int i = 0; i < nelem; i++) {
        loc[i] = -1;
        if (vs) {
            for (int n = 0; n < 16; n++)
                if ((vscan->input_mask >> n & 1) && vscan->input_usage[n] == elems[i].usage && vscan->input_index[n] == elems[i].index) loc[i] = n;
        } else loc[i] = ffp_location(&elems[i]);
        if (loc[i] < 0) continue;
        have |= 1u << loc[i];
        if (elems[i].type == 4) k.colors |= (uint16_t)(1u << loc[i]);
    }
    k.vs = vs; k.ps = ps;
    const uint32_t *rs = g_render_states;
    int lights[8] = {0};
    if (!vs) {
        for (int i = 0; i < nelem; i++) {
            if (elems[i].usage == 9) k.rhw = 1;
            if (elems[i].usage == 5 && elems[i].index < 8) {
                /* component count, remembered per texture-coordinate set until the stages are resolved */
                unsigned ty = elems[i].type;
                lights[elems[i].index] = ty <= 3 ? (int)ty + 1 : ty == 6 || ty == 9 || ty == 13 ? 2 : 4;
            }
        }
        for (int i = 0; i < 8; i++) {
            uint32_t tci = g_tex_stage[i][11], ff = g_tex_stage[i][24];
            unsigned mode = tci >> 16 & 7;
            if (k.rhw) mode = 0;
            k.tci[i] = (uint8_t)(mode << 4 | (tci & 7));
            k.tdim[i] = mode ? 3 : (uint8_t)lights[tci & 7];
            unsigned cnt = ff & 7; if (cnt > 4) cnt = 0;
            k.ttff[i] = (uint8_t)((k.rhw ? 0 : cnt) | (ff & 256 ? 8 : 0));
        }
        memset(lights, 0, sizeof lights);
        k.has_diffuse = have >> A_DIFFUSE & 1; k.has_specular = have >> A_SPECULAR & 1;
        k.psize = have >> A_PSIZE & 1; k.point_scale = rs[157] != 0;
        if (!k.rhw) {
            k.normal = have >> A_NORMAL & 1;
            k.normalize = rs[143] != 0 && k.normal;
            k.lighting = rs[137] != 0;
            if (k.lighting) {
                k.viewer = rs[142] != 0; k.specular = rs[29] != 0;
                static const uint8_t srcs[4] = {145, 147, 146, 148};
                for (int i = 0; i < 4; i++) {
                    uint32_t s = rs[141] ? rs[srcs[i]] : 0;
                    if ((s == 1 && !k.has_diffuse) || (s == 2 && !k.has_specular) || s > 2) s = 0;
                    k.src[i] = (uint8_t)s;
                }
                int n = 0;
                for (int i = 0; i < MAX_LIGHTS && n < 8; i++)
                    if (g_light_on[i]) { uint32_t ty = g_lights[i][0]; if (ty >= 1 && ty <= 3) { lights[n] = i; k.light[n++] = (uint8_t)ty; } }
            }
            if (rs[151] >= 1 && rs[151] <= 3) k.blend = (uint8_t)rs[151];
            if (rs[167]) gles_log_once("indexed vertex blending", rs[151]);
            if (rs[28] && !rs[35] && rs[140] <= 3) k.fog = (uint8_t)rs[140];
            k.range_fog = k.fog && rs[48];
        }
    }
    unsigned bound = 0;
    for (unsigned i = 0; i < 16; ++i) {
        Obj *t = g_textures[i] ? obj_of(g_textures[i]) : NULL;
        if (t && t->magic != 0x39334457u) t = NULL;
        unsigned kind = !t ? 0 : t->kind == K_CUBE ? 3 : t->kind == K_VOL ? 4 : 2;
        if (!ps && i < 8 && !(bound >> 31)) {
            const uint32_t *s = g_tex_stage[i];
            StageKey *o = &k.stage[i];
            if (s[1] <= 1) { bound |= 1u << 31; continue; }
            o->colorop = (uint8_t)s[1]; o->c1 = (uint8_t)s[2]; o->c2 = (uint8_t)s[3]; o->c0 = (uint8_t)s[26];
            o->alphaop = (uint8_t)s[4]; o->a1 = (uint8_t)s[5]; o->a2 = (uint8_t)s[6]; o->a0 = (uint8_t)s[27];
            o->result = (uint8_t)(s[28] == 5 ? 5 : 1);
            o->tex = (uint8_t)kind; o->proj = (s[24] & 256) != 0;
#define TEXARG(a) (((a) & 15) == 2)
            if (!kind) {  /* an operation that reads an unset texture passes the current value through */
                if ((o->colorop != 3 && TEXARG(o->c1)) || (o->colorop != 2 && TEXARG(o->c2)) || (o->colorop >= 25 && TEXARG(o->c0)))
                    { o->colorop = 2; o->c1 = 1; }
                if ((o->alphaop != 3 && TEXARG(o->a1)) || (o->alphaop != 2 && TEXARG(o->a2)) || (o->alphaop >= 25 && TEXARG(o->a0)))
                    { o->alphaop = 2; o->a1 = 1; }
            }
            /* drop arguments that the operation ignores so equal stages share a program */
            if (o->colorop < 25) o->c0 = 1;
            if (o->alphaop < 25) o->a0 = 1;
            if (o->colorop == 2) o->c2 = 1;
            if (o->colorop == 3) o->c1 = 1;
            if (o->alphaop <= 2) o->a2 = 1;
            if (o->alphaop <= 1 || o->alphaop == 3) o->a1 = 1;
            if (o->tex && !TEXARG(o->c1) && !TEXARG(o->c2) && !TEXARG(o->c0) && !TEXARG(o->a1) && !TEXARG(o->a2) && !TEXARG(o->a0) &&
                o->colorop != 13 && o->colorop != 15 && o->alphaop != 13 && o->alphaop != 15) o->tex = 0;
        } else if (ps) {
            if (kind == 3) k.cubes |= (uint16_t)(1u << i);
            if (kind == 4) k.volumes |= (uint16_t)(1u << i);
            if (g_tex_stage[i][24] & 256) k.projected |= (uint16_t)(1u << i);
        }
    }
    if (ps) {
        const D3dShaderInfo *pscan = gles_scan(ps);
        if (!pscan) return 0;
        if (pscan->major >= 2) k.cubes = k.volumes = 0;
        if (pscan->major >= 2 || pscan->minor == 4) k.projected = 0;
    } else k.pspecular = rs[29] != 0;
    k.sprite = 0;
    if (!vs) for (int i = 0; i < 8; i++) if (!ps && !k.stage[i].tex) k.tci[i] = k.tdim[i] = k.ttff[i] = 0;
    if (gl.points && rs[156]) k.sprite = 1;

    Prog *p = gles_get_program(&k);
    if (!p) return 0;
    if (gl.cur_program != p->program) { glUseProgram(p->program); gl.cur_program = p->program; }

    /* vertex attributes */
    glBindVertexArray(gl.vao);
    uint32_t want = vs ? vscan->input_mask : 0xff7bu, enabled = 0;
    for (int i = 0; i < nelem; i++) {
        int n = loc[i];
        GLint size; GLenum type; GLboolean norm;
        if (n < 0 || !(want >> n & 1)) continue;
        if (!gles_decl_type(elems[i].type, &size, &type, &norm)) { gles_log_once("vertex element type", elems[i].type); continue; }
        int64_t off; uint32_t stride;
        if (src->up) {
            if (elems[i].stream) continue;
            glBindBuffer(GL_ARRAY_BUFFER, src->up_name); stride = src->up_stride; off = src->up_off + (int64_t)elems[i].offset;
        } else {
            unsigned st = elems[i].stream;
            Obj *buf = st < 16 && g_stream_buf[st] ? obj_of(g_stream_buf[st]) : NULL;
            if (!buf) continue;
            stride = g_stream_stride[st];
            off = (int64_t)stride * src->base + g_stream_off[st] + elems[i].offset;
            if (off < 0 || off >= buf->size) { gles_log_once("vertex offset outside the buffer", (uint32_t)off); return 0; }
            gles_bind_buffer(GL_ARRAY_BUFFER, buf); off += gles_buf_base(buf);
        }
        glEnableVertexAttribArray((GLuint)n);
        glVertexAttribPointer((GLuint)n, size, type, norm, (GLsizei)stride, (const void *)(uintptr_t)off);
        enabled |= 1u << n;
    }
    for (int n = 0; n < 16; n++) {
        if (enabled >> n & 1) continue;
        if (gl.attribs >> n & 1) glDisableVertexAttribArray((GLuint)n);
        glVertexAttrib4f((GLuint)n, 0, 0, 0, 1);
    }
    gl.attribs = enabled;

    /* constants */
    film_shape = 0;
    if (vs) {
        const void *c = NULL;
        if (w32_film_shape && g_textures[0] && (!gl.target_surf || gl.target_surf == g_backbuffer)) {
            const Obj *t = obj_of(g_textures[0]); film_shape = w32_film_shape((const float (*)[4])g_vs_const, src->n, t->w, t->h, t->usage & 1);
        }
        if (w32_vs_constants && cur_w * 3 > cur_h * 4 + 3 && src->n && (!gl.target_surf || gl.target_surf == g_backbuffer)) {
            const Obj *b = !src->up && g_stream_buf[0] ? obj_of(g_stream_buf[0]) : NULL; uint32_t st = src->up ? src->up_stride : g_stream_stride[0];
            int64_t off = (int64_t)g_stream_off[0] + src->first * st;
            const uint8_t *d = src->up ? src->up_data + src->first * st : b && off >= 0 && off + (int64_t)src->n * st <= b->size ? (const uint8_t *)(uintptr_t)(b->data + (uint32_t)off) : NULL;
            if (d && st >= 12) c = w32_vs_constants((const float (*)[4])g_vs_const, d, st, src->n, (float)cur_w / cur_h);
        }
        put_constants(0, c ? c : g_vs_const, p->vc_size);
    }
    else {
        static float v[V_COUNT][4];
        ffp_vertex_constants(&k, lights, v);
        put_constants(0, v, p->vc_size);
    }
    if (ps) put_constants(1, g_ps_const, p->pc_size);
    else {
        float v[P_COUNT][4];
        unpack_color(v[P_FACTOR], rs[60]);
        for (int i = 0; i < 8; i++) unpack_color(v[P_CONST + i], g_tex_stage[i][32]);
        put_constants(1, v, p->pc_size);
    }
    if (p->fixup >= 0) glUniform4f(p->fixup, 1.f / (g_viewport[2] ? g_viewport[2] : 1), 1.f / (g_viewport[3] ? g_viewport[3] : 1), 0, 0);
    if (p->bem_m >= 0) {                                                /* D3DTSS_BUMPENVMAT00, 01, 10, 11; LSCALE, LOFFSET */
        float m[8][4], l[8][2];
        for (int i = 0; i < 8; i++) { memcpy(m[i], &g_tex_stage[i][7], 16); memcpy(l[i], &g_tex_stage[i][22], 8); }
        glUniform4fv(p->bem_m, 8, m[0]); if (p->bem_l >= 0) glUniform2fv(p->bem_l, 8, l[0]);
    }
    if (p->ff_mode >= 0) {
        float start = state_float(36), end = state_float(37);
        const float *pr = (const float *)g_transform[3];
        int affine = pr[3] == 0 && pr[7] == 0 && pr[11] == 0 && pr[15] == 1.f;
        int wfog = vs ? (start > 1.5f || end > 1.5f) : k.rhw ? 0 : !affine;
        glUniform4i(p->ff_mode, rs[15] ? (int)rs[25] : 0, !rs[28] ? 0 : rs[35] ? (int)rs[35] : 4, wfog, 0);
        glUniform4f(p->ff_fog, start, end == start ? start + 1 : end, state_float(38), 0);
        float fc[4]; unpack_color(fc, rs[34]);
        glUniform4f(p->ff_param, (float)(rs[24] & 255), fc[0], fc[1], fc[2]);
    }
    for (unsigned i = 0; i < 16; ++i) {
        if (!(p->sampler_mask >> i & 1)) continue;
        int cube;
        gles_bind_texture(i, g_textures[i], &cube);
        gles_sampler(i);
    }
    gles_apply_state();
    if ((!gl.target_surf || gl.target_surf == g_backbuffer) && g_render_states[7] && g_render_states[14] && (int)g_viewport[2] * 10 >= cur_w * 9) world_draws++;
    if (k.rhw) glDepthRangef(0, 1);
    return 1;
}
static void gles_trace_draw(const char *what, uint32_t type, uint32_t prims) {
    if (!gles_trace()) return;
    static int tpx = -1; if (tpx < 0) tpx = getenv("W32_TRACE_PIXELS") != NULL;
    if (tpx) {      /* W32_TRACE_PIXELS: what the target holds before this draw; a jump between two lines names the draw to look at */
        int x = (int)g_viewport[0], y = (int)g_viewport[1], w = (int)g_viewport[2], h = (int)g_viewport[3]; double m[4] = {0};
        if (w > 0 && h > 0) {
            uint8_t *px = gles_scratch((size_t)w * h * 4); glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
            for (size_t i = 0; i < (size_t)w * h * 4; i++) m[i & 3] += px[i];
            w32_log("GLES: target mean %.1f %.1f %.1f %.1f", m[0] / w / h, m[1] / w / h, m[2] / w / h, m[3] / w / h);
        }
    }
    const uint32_t *s = g_render_states;
    w32_log("GLES: %s #%u type=%u prims=%u fvf=%#x decl=%#x vs=%#x ps=%#x tex=%#x,%#x rt=%#x vp=%u,%u,%ux%u z=%u/%u/%u cull=%u blend=%u/%u/%u atest=%u/%u/%u light=%u fog=%u/%u/%u stage0=%u(%u,%u)/%u(%u,%u) stage1=%u tf=%08x",
            what, gl.draws, type, prims, g_fvf, g_cur_decl, g_cur_vs, g_cur_ps, g_textures[0], g_textures[1], gl.target_surf,
            g_viewport[0], g_viewport[1], g_viewport[2], g_viewport[3], s[7], s[14], s[23], s[22], s[27], s[19], s[20], s[15], s[25], s[24],
            s[137], s[28], s[35], s[140], g_tex_stage[0][1], g_tex_stage[0][2], g_tex_stage[0][3], g_tex_stage[0][4], g_tex_stage[0][5],
            g_tex_stage[0][6], g_tex_stage[1][1], s[60]);
    if (g_textures[0]) {
        Obj *t = obj_of(g_textures[0]);
        double sum = 0; const uint8_t *p = (const uint8_t *)(uintptr_t)t->data;
        uint32_t n = fmt_level_size(t->fmt, t->w, t->h, 1);
        for (uint32_t i = 0; i < n; i++) sum += p[i];
        w32_log("GLES:   tex0 %ux%u fmt=%#x levels=%u dirty=%#x data=%#x mean byte %.1f", t->w, t->h, t->fmt, t->levels, t->gl_dirty, t->data, n ? sum / n : 0);
        const char *dir = getenv("FC3_GL_DUMP_DIR");
        if (dir) { char nm[512]; snprintf(nm, sizeof nm, "%s/tex_%u_%ux%u_%x.raw", dir, gl.draws, t->w, t->h, t->fmt); FILE *f = fopen(nm, "wb"); if (f) { fwrite(p, 1, n, f); fclose(f); } }
    }
    if (g_stream_buf[0]) {
        const Obj *b = obj_of(g_stream_buf[0]); uint32_t st = g_stream_stride[0];
        for (uint32_t i = 0; i < 4; i++) {
            const uint32_t *q = (const uint32_t *)(uintptr_t)(b->data + g_stream_off[0] + i * st); const float *f = (const float *)q;
            w32_log("GLES:   v%u stride=%u %.2f %.2f %.2f %.2f | %08x %08x | %.3f %.3f", i, st, f[0], f[1], f[2], f[3], q[4], q[5], f[5], f[6]);
        }
    }
    if (g_cur_vs) for (int i = 0; i < 8; i++) { const float *f = (const float *)g_vs_const[i]; w32_log("GLES:   c%d %g %g %g %g", i, f[0], f[1], f[2], f[3]); }
    const float *w = (const float *)g_transform[256], *v = (const float *)g_transform[2], *pr = (const float *)g_transform[3];
    w32_log("GLES:   world %.2f %.2f %.2f | %.2f %.2f %.2f view %.2f %.2f %.2f | %.2f %.2f %.2f proj %.3f %.3f %.3f %.3f", w[0], w[5], w[10], w[12], w[13], w[14], v[0], v[5], v[10], v[12], v[13], v[14], pr[0], pr[5], pr[10], pr[14]);
}
/* ---- flat pictures on a wide screen ----
 * A port may define w32_flat_views(): it gets the rectangle of a 2D draw (0..1 of the 4:3 picture) and answers with the places where it is
 * shown. The draw is repeated once per view with another viewport, cut to clip[]; no vertex changes. */
__attribute__((weak)) int w32_flat_views(const float r[4], int textured, W32FlatView *v, float aspect);
static int draw_rect(const VtxSource *src, int64_t first, uint32_t n, float r[4]) {        /* bounds of the vertices on the viewport, 0..1; fixed function only */
    if (g_cur_vs || !n) return 0;
    const uint8_t *p; uint32_t st;
    if (src->up) { p = src->up_data; st = src->up_stride; p += first * st; }
    else {
        const Obj *b = g_stream_buf[0] ? obj_of(g_stream_buf[0]) : NULL; st = g_stream_stride[0]; int64_t off = (int64_t)g_stream_off[0] + first * st;
        if (!b || off < 0 || off + (int64_t)n * st > b->size) return 0;
        p = (const uint8_t *)(uintptr_t)(b->data + (uint32_t)off);
    }
    if (st < 12) return 0;
    float m[16], t[16]; const float *a = (const float *)g_transform[256], *v = (const float *)g_transform[2], *q = (const float *)g_transform[3];
    for (int i = 0; i < 16; i++) { t[i] = 0; for (int k = 0; k < 4; k++) t[i] += a[i / 4 * 4 + k] * v[k * 4 + i % 4]; }
    for (int i = 0; i < 16; i++) { m[i] = 0; for (int k = 0; k < 4; k++) m[i] += t[i / 4 * 4 + k] * q[k * 4 + i % 4]; }
    r[0] = r[1] = 1e9f; r[2] = r[3] = -1e9f;
    for (uint32_t i = 0; i < n; i++, p += st) {
        float f[3]; memcpy(f, p, 12);
        float w = f[0] * m[3] + f[1] * m[7] + f[2] * m[11] + m[15]; if (!(w > 1e-6f)) return 0;
        float x = .5f + .5f * (f[0] * m[0] + f[1] * m[4] + f[2] * m[8] + m[12]) / w, y = .5f - .5f * (f[0] * m[1] + f[1] * m[5] + f[2] * m[9] + m[13]) / w;
        if (x < r[0]) r[0] = x; if (x > r[2]) r[2] = x; if (y < r[1]) r[1] = y; if (y > r[3]) r[3] = y;
    }
    return 1;
}
static void gles_emit(GLenum mode, GLsizei count, GLenum it, const void *ip) { if (it) glDrawElements(mode, count, it, ip); else glDrawArrays(mode, 0, count); }
static void flat_emit(const VtxSource *src, int64_t first, uint32_t n, GLenum mode, GLsizei count, GLenum it, const void *ip) {
    float r[4]; W32FlatView v[8]; int nv = 0;
    int whole = (!gl.target_surf || gl.target_surf == g_backbuffer) && !g_viewport[0] && !g_viewport[1] && (int)g_viewport[2] == cur_w && (int)g_viewport[3] == cur_h;
    if (w32_flat_views && w32_flat && whole && cur_w * 3 > cur_h * 4 && n <= 20000 && draw_rect(src, first, n, r)) nv = w32_flat_views(r, g_textures[0] != 0, v, (float)cur_w / cur_h);
    if (!nv) { gles_emit(mode, count, it, ip); return; }       /* below 0: not shown at all */
    int sc = g_render_states[174] != 0;
    for (int i = 0; i < nv; i++) {
        int x = (int)lrintf(v[i].x * cur_w), y = (int)lrintf(v[i].y * cur_h), w = (int)lrintf(v[i].w * cur_w), h = (int)lrintf(v[i].h * cur_h);
        int c0 = (int)lrintf(v[i].clip0 * cur_w), c1 = (int)lrintf(v[i].clip1 * cur_w), t0 = 0, t1 = cur_h;
        if (sc) {                                                       /* the game's own scissor moves with the draw */
            int a = x + (int)((double)(int)g_scissor[0] * w / cur_w), b = x + (int)((double)(int)g_scissor[2] * w / cur_w + .999);
            if (a > c0) c0 = a; if (b < c1) c1 = b;
            t0 = y + (int)((double)(int)g_scissor[1] * h / cur_h); t1 = y + (int)((double)(int)g_scissor[3] * h / cur_h + .999); if (t0 < 0) t0 = 0; if (t1 > cur_h) t1 = cur_h;
        }
        if (c1 <= c0 || t1 <= t0) continue;
        glViewport(x, y, w, h); glEnable(GL_SCISSOR_TEST); glScissor(c0, t0, c1 - c0, t1 - t0);
        gles_emit(mode, count, it, ip);
    }                                                                   /* the next draw sets viewport and scissor again */
}
static int occ_is_open(void); static void occ_draw(int fan4, int32_t base, int32_t start);
static int gles_draw(int32_t prim_type, int32_t base, int32_t minv, int32_t nv,
                     int32_t start, int32_t primcount, int indexed) {
    gles_make_current();
    if (!gl.active) return 0;
    GLsizei count;
    GLenum mode = gles_mode((uint32_t)prim_type, (uint32_t)primcount, &count);
    if (mode == GL_NONE) { gles_log_once("primitive type", (uint32_t)prim_type); return 0; }
    if (primcount <= 0) return 1;
    gl.draws++;
    gles_trace_draw("draw", (uint32_t)prim_type, (uint32_t)primcount);
    gl.points = mode == GL_POINTS;
    VtxSource src = {.base = base, .first = indexed ? (int64_t)base + minv : base, .n = indexed ? (uint32_t)nv : (uint32_t)count};
    if (!gles_setup(&src)) { gl.st_draw_fail++; return 0; }
    if (occ_is_open()) occ_draw(!indexed && prim_type == 6 && primcount == 2, base, start);
    if (indexed) {
        if (!g_indices) { gles_log_once("draw without index buffer", 0); return 0; }
        Obj *ib = obj_of(g_indices);
        unsigned isz = ib->fmt == 101 ? 2 : 4;
        if ((uint64_t)(uint32_t)start + (uint64_t)count > ib->size / isz) { gles_log_once("index range", (unsigned)start); return 0; }
        gles_bind_buffer(GL_ELEMENT_ARRAY_BUFFER, ib);
        (void)minv; (void)nv;
        flat_emit(&src, (int64_t)base + minv, (uint32_t)nv, mode, count, isz == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, (const void *)(uintptr_t)(gles_buf_base(ib) + (uint32_t)start * isz));
    } else flat_emit(&src, base, (uint32_t)count, mode, count, 0, 0);
    return 1;
}
static int gles_draw_up(int32_t prim_type, int32_t primitives, int32_t data, int32_t stride,
                        int indexed, int32_t minv, int32_t nv, int32_t count_idx, int32_t idx, int32_t idxfmt) {
    (void)count_idx;
    gles_make_current();
    if (!gl.active) return 0;
    GLsizei count;
    GLenum mode = gles_mode((uint32_t)prim_type, (uint32_t)primitives, &count);
    if (mode == GL_NONE) { gles_log_once("primitive type", (uint32_t)prim_type); return 0; }
    if (primitives <= 0) return 1;
    if (!data || !stride) return 0;
    gl.draws++;
    gles_trace_draw("drawUP", (uint32_t)prim_type, (uint32_t)primitives);
    gl.points = mode == GL_POINTS;
    glBindVertexArray(gl.vao);
    uint32_t nverts = indexed ? (uint32_t)(minv + nv) : (uint32_t)count;
    VtxSource src = {.up = 1, .up_stride = (uint32_t)stride, .up_data = (const uint8_t *)(uintptr_t)(uint32_t)data, .n = nverts};
    src.up_off = ring_put(&g_vring, GL_ARRAY_BUFFER, (const void *)(uintptr_t)(uint32_t)data, nverts * (uint32_t)stride, 16);
    src.up_name = g_vring.name;
    if (!gles_setup(&src)) { gl.st_draw_fail++; return 0; }
    if (occ_is_open()) occ_draw(0, 0, 0);
    if (indexed) {
        unsigned isz = idxfmt == 101 ? 2 : 4;
        uint32_t off = ring_put(&g_iring, GL_ELEMENT_ARRAY_BUFFER, (const void *)(uintptr_t)(uint32_t)idx, (uint32_t)count * isz, 4);
        flat_emit(&src, 0, nverts, mode, count, isz == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, (const void *)(uintptr_t)off);
    } else flat_emit(&src, 0, nverts, mode, count, 0, 0);
    /* D3D clears stream 0 (and the indices) after a *UP draw */
    g_stream_buf[0] = 0; g_stream_off[0] = g_stream_stride[0] = 0;
    if (indexed) g_indices = 0;
    return 1;
}

/* ---- occlusion queries ----
 * GLES only says whether any sample passed, D3D counts them. Callers compare the count with 0 (is the water in view?) or with the area of
 * the quad they drew (how much of the sun is free?), so a visible query answers with the projected area of its fans of four, else the viewport.
 * GetData never waits: until the GPU has finished it gives the newest finished answer, and "visible" before the first one. */
#define OCC_N 4
typedef struct { GLuint name[OCC_N]; uint32_t area[OCC_N], last; uint8_t pend[OCC_N], cur, open, have; } OccQ;
static OccQ **g_occ; static uint32_t n_occ; static OccQ *occ_open; static double occ_area;
static int occ_is_open(void) { return occ_open != NULL; }
static uint32_t occ_viewport(void) { uint32_t a = g_viewport[2] * g_viewport[3]; return a ? a : (uint32_t)cur_w * (uint32_t)cur_h; }
static void occ_draw(int fan4, int32_t base, int32_t start) {          /* a draw inside an open query: add its area */
    double add = occ_viewport();
    const Obj *b = fan4 && !g_cur_vs && g_stream_buf[0] ? obj_of(g_stream_buf[0]) : NULL;
    uint32_t st = g_stream_stride[0]; int64_t off = (int64_t)g_stream_off[0] + (int64_t)(base + start) * st;
    if (b && st >= 12 && off >= 0 && off + 4 * (int64_t)st <= b->size) {
        double x[4], y[4]; int ok = 1;
        for (int i = 0; i < 4 && ok; i++) {
            const float *f = (const float *)(uintptr_t)(b->data + (uint32_t)off + (uint32_t)i * st); double v[4] = {f[0], f[1], f[2], 1};
            static const int order[3] = {256, 2, 3};
            for (int m = 0; m < 3; m++) { const float *t = (const float *)g_transform[order[m]]; double r[4]; for (int c = 0; c < 4; c++) r[c] = v[0] * t[c] + v[1] * t[4 + c] + v[2] * t[8 + c] + v[3] * t[12 + c]; memcpy(v, r, sizeof v); }
            if (v[3] <= 1e-6) ok = 0; else { x[i] = v[0] / v[3] * .5 * g_viewport[2]; y[i] = v[1] / v[3] * .5 * g_viewport[3]; }
        }
        double a = 0; if (ok) { for (int i = 0; i < 4; i++) { int j = (i + 1) & 3; a += x[i] * y[j] - x[j] * y[i]; } a = fabs(a) / 2; if (a >= 1 && a < add) add = a; }
    }
    occ_area += add;
}
static OccQ *occ_get(Obj *h) {
    if (!h->w) { g_occ = realloc(g_occ, (n_occ + 1) * sizeof *g_occ); g_occ[n_occ] = calloc(1, sizeof(OccQ)); h->w = ++n_occ; }
    return g_occ[h->w - 1];
}
static void occ_close(void) {
    if (!occ_open) return;
    OccQ *q = occ_open; double m = occ_viewport(); glEndQuery(GL_ANY_SAMPLES_PASSED);
    q->area[q->cur] = (uint32_t)(occ_area < 1 ? 1 : occ_area > m ? m : occ_area); q->pend[q->cur] = 1; q->open = 0; occ_open = NULL;
}
static void occ_issue(Obj *h, int begin) {
    gles_make_current(); if (!gl.active) return;
    OccQ *q = occ_get(h);
    if (!begin) { if (occ_open == q) occ_close(); return; }
    if (occ_open) { if (occ_open != q) gles_log_once("overlapping occlusion queries", 0); occ_close(); }
    q->cur = (q->cur + 1) % OCC_N; if (!q->name[q->cur]) glGenQueries(1, &q->name[q->cur]);
    q->pend[q->cur] = 0; glBeginQuery(GL_ANY_SAMPLES_PASSED, q->name[q->cur]); q->open = 1; occ_open = q; occ_area = 0;
}
static uint32_t occ_result(Obj *h) {
    gles_make_current(); if (!gl.active) return occ_viewport();
    OccQ *q = occ_get(h);
    for (int k = 1; k <= OCC_N; k++) {                                  /* oldest first, so the newest finished one stays */
        int i = (q->cur + k) % OCC_N; GLuint ok = 0, any = 0; if (!q->pend[i]) continue;
        glGetQueryObjectuiv(q->name[i], GL_QUERY_RESULT_AVAILABLE, &ok); if (!ok) break;
        glGetQueryObjectuiv(q->name[i], GL_QUERY_RESULT, &any); q->pend[i] = 0; q->have = 1; q->last = any ? q->area[i] : 0;
    }
    static int log = -1; if (log < 0) log = getenv("W32_OCC_LOG") != NULL;
    if (log) w32_log("OCC query %u: %u%s", h->w, q->last, q->have ? "" : " (none yet)");
    return q->have ? q->last : occ_viewport();
}
static void occ_free(Obj *h) {
    if (!h->w || !gl.active) return;
    OccQ *q = g_occ[h->w - 1]; if (occ_open == q) occ_close();
    for (int i = 0; i < OCC_N; i++) if (q->name[i]) glDeleteQueries(1, &q->name[i]);
    memset(q, 0, sizeof *q);
}
