/* Direct3D 9 shader bytecode to GLSL ES 3.00. See d3d9_glsl.h. */
#include "d3d9_glsl.h"
int d3d9_zero_to_one;     /* clip space depth is 0..w as in Direct3D (EXT_clip_control) */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum {
    T_TEMP = 0, T_INPUT = 1, T_CONST = 2, T_ADDR = 3, T_RASTOUT = 4, T_ATTROUT = 5,
    T_OUTPUT = 6, T_CONSTINT = 7, T_COLOROUT = 8, T_DEPTHOUT = 9, T_SAMPLER = 10,
    T_CONSTBOOL = 14, T_LOOP = 15, T_MISC = 17, T_PREDICATE = 19
};
enum {
    OP_NOP, OP_MOV, OP_ADD, OP_SUB, OP_MAD, OP_MUL, OP_RCP, OP_RSQ, OP_DP3, OP_DP4,
    OP_MIN, OP_MAX, OP_SLT, OP_SGE, OP_EXP, OP_LOG, OP_LIT, OP_DST, OP_LRP, OP_FRC,
    OP_M4x4, OP_M4x3, OP_M3x4, OP_M3x3, OP_M3x2, OP_CALL, OP_CALLNZ, OP_LOOP, OP_RET,
    OP_ENDLOOP, OP_LABEL, OP_DCL, OP_POW, OP_CRS, OP_SGN, OP_ABS, OP_NRM, OP_SINCOS,
    OP_REP, OP_ENDREP, OP_IF, OP_IFC, OP_ELSE, OP_ENDIF, OP_BREAK, OP_BREAKC, OP_MOVA,
    OP_DEFB, OP_DEFI,
    OP_TEXCOORD = 64, OP_TEXKILL, OP_TEX, OP_TEXBEM, OP_TEXBEML, OP_TEXREG2AR,
    OP_TEXREG2GB, OP_TEXM3x2PAD, OP_TEXM3x2TEX, OP_TEXM3x3PAD, OP_TEXM3x3TEX,
    OP_TEXM3x3SPEC = 76, OP_TEXM3x3VSPEC, OP_EXPP, OP_LOGP, OP_CND, OP_DEF,
    OP_TEXREG2RGB, OP_TEXDP3TEX, OP_TEXM3x2DEPTH, OP_TEXDP3, OP_TEXM3x3, OP_TEXDEPTH,
    OP_CMP, OP_BEM, OP_DP2ADD, OP_DSX, OP_DSY, OP_TEXLDD, OP_SETP, OP_TEXLDL, OP_BREAKP,
    OP_PHASE = 0xfffd, OP_COMMENT = 0xfffe, OP_END = 0xffff
};

typedef struct {
    char *out;
    size_t cap, len;
    bool overflow;
} Text;

static void put(Text *t, const char *format, ...) {
    va_list ap;
    va_start(ap, format);
    size_t room = t->cap > t->len ? t->cap - t->len : 0;
    int n = vsnprintf(t->out + t->len, room, format, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= room) {
        t->overflow = true;
        if (t->cap) t->out[t->cap - 1] = 0;
        t->len = t->cap;
    } else {
        t->len += (size_t)n;
    }
}

typedef struct {
    const uint32_t *code;
    size_t words;
    const D3dGlslKey *key;
    D3dShaderInfo *info;
    bool pixel, sm1, vs3, ps3;
    unsigned major, minor;
    /* Inline def/defi/defb constants. */
    float defs[256][4];
    int defi[16][4];
    bool defb[16];
    uint8_t has_def[256];
    uint16_t has_defi, has_defb;
    /* VS 3.0 output declarations and PS 3.0 input declarations. */
    uint8_t out_usage[12], out_index[12];
    uint16_t out_mask;
    uint8_t in_usage[16], in_index[16];
    uint16_t in_mask;
    unsigned temps;     /* highest temp + 1 */
    unsigned colorouts; /* highest PS output color register + 1 */
    unsigned depth;     /* nesting level for indentation */
    bool failed;
    char pad[8][340];       /* rows of texm3x2pad / texm3x3pad */
} Ctx;

static bool fail(Ctx *c, const char *format, ...) {
    if (!c->failed) {
        va_list ap;
        va_start(ap, format);
        vsnprintf(c->info->error, sizeof(c->info->error), format, ap);
        va_end(ap);
    }
    c->failed = true;
    return false;
}

static unsigned reg_type(uint32_t tok) { return ((tok >> 28) & 7) | ((tok >> 8) & 0x18); }
static unsigned reg_num(uint32_t tok) { return tok & 0x7ff; }

/* Parameter count of an SM1 instruction: tokens with bit 31 set follow. */
static unsigned instruction_length(const Ctx *c, size_t pc) {
    uint32_t op = c->code[pc];
    if ((op & 0xffff) == OP_COMMENT) return 1 + ((op >> 16) & 0x7fff);
    if ((op & 0xffff) == OP_END) return 1;
    if (!c->sm1) return 1 + ((op >> 24) & 15);
    if ((op & 0xffff) == OP_DEF) return 6;
    unsigned n = 1;
    while (pc + n < c->words && (c->code[pc + n] & 0x80000000u)) ++n;
    return n;
}

static const char *usage_name(unsigned usage) {
    static const char *names[] = {"POSITION", "BLENDWEIGHT", "BLENDINDICES", "NORMAL",
        "PSIZE", "TEXCOORD", "TANGENT", "BINORMAL", "TESSFACTOR", "POSITIONT", "COLOR",
        "FOG", "DEPTH", "SAMPLE"};
    return usage < 14 ? names[usage] : "?";
}

bool d3d9_shader_scan(const uint32_t *code, size_t words, D3dShaderInfo *info) {
    memset(info, 0, sizeof(*info));
    if (words < 2) {
        snprintf(info->error, sizeof(info->error), "empty shader");
        return false;
    }
    uint32_t version = code[0];
    info->pixel = (version >> 16) == 0xffff;
    if (!info->pixel && (version >> 16) != 0xfffe) {
        snprintf(info->error, sizeof(info->error), "bad version %#x", version);
        return false;
    }
    info->major = (version >> 8) & 255;
    info->minor = version & 255;
    if (info->major < 1 || info->major > 3) {
        snprintf(info->error, sizeof(info->error), "unsupported version %#x", version);
        return false;
    }
    Ctx c = {.code = code, .words = words, .info = info, .sm1 = info->major == 1};
    for (size_t pc = 1; pc < words;) {
        uint32_t op = code[pc] & 0xffff;
        if (op == OP_END) return true;
        unsigned length = instruction_length(&c, pc);
        if (pc + length > words) break;
        if (op == OP_DCL && length >= 3) {
            uint32_t usage = code[pc + 1], reg = code[pc + 2];
            unsigned type = reg_type(reg), n = reg_num(reg);
            if (type == T_SAMPLER && n < 16) {
                info->sampler_mask |= 1u << n;
                info->sampler_type[n] = (usage >> 27) & 15;
            } else if (type == T_INPUT && !info->pixel && n < 16) {
                info->input_mask |= 1u << n;
                info->input_usage[n] = usage & 31;
                info->input_index[n] = (usage >> 16) & 15;
            }
        }
        if (info->pixel && info->major == 1 && (op == OP_TEX || (op >= OP_TEXBEM && op <= OP_TEXM3x3VSPEC) ||
            (op >= OP_TEXREG2RGB && op <= OP_TEXDEPTH))) {
            /* PS 1.x samples stage n for destination t<n> (1.4: source register). */
            unsigned n = info->minor == 4 && length >= 3 ? reg_num(code[pc + 1]) : reg_num(code[pc + 1]);
            if (n < 16 && op != OP_TEXM3x2PAD && op != OP_TEXM3x3PAD && op != OP_TEXDP3 &&
                op != OP_TEXM3x3 && op != OP_TEXDEPTH) {
                info->sampler_mask |= 1u << n;
                if (!info->sampler_type[n]) info->sampler_type[n] = 2;
            }
        }
        pc += length;
    }
    snprintf(info->error, sizeof(info->error), "missing end token");
    return false;
}

static const char swizzle_chars[] = "xyzw";

static void swizzle_text(uint32_t tok, char *s) {
    unsigned sw = (tok >> 16) & 255;
    s[0] = '.';
    for (int i = 0; i < 4; ++i) s[1 + i] = swizzle_chars[(sw >> (2 * i)) & 3];
    s[5] = 0;
    if (sw == 0xe4) s[0] = 0;
}

static void mask_text(uint32_t tok, char *s) {
    unsigned mask = (tok >> 16) & 15;
    char *p = s;
    *p++ = '.';
    for (int i = 0; i < 4; ++i)
        if (mask & (1u << i)) *p++ = swizzle_chars[i];
    *p = 0;
}

/* Name of a vec4 register for reading. rel is the relative token (SM2+). */
static bool reg_text(Ctx *c, uint32_t tok, uint32_t rel, bool has_rel, char *out, size_t size) {
    unsigned type = reg_type(tok), n = reg_num(tok);
    bool relative = (tok & 0x2000) != 0;
    char index[48] = "";
    if (relative) {
        if (c->sm1 && !c->pixel) {
            snprintf(index, sizeof(index), "a0.x");
        } else if (has_rel) {
            unsigned comp = (rel >> 16) & 3;
            if (reg_type(rel) == T_LOOP) snprintf(index, sizeof(index), "aL");
            else snprintf(index, sizeof(index), "a0.%c", swizzle_chars[comp]);
        } else {
            return fail(c, "relative address without register");
        }
    }
    switch (type) {
    case T_TEMP:
        if (n >= 32) return fail(c, "temp r%u", n);
        if (n + 1 > c->temps) c->temps = n + 1;
        snprintf(out, size, "r%u", n);
        return true;
    case T_INPUT:
        if (relative) return fail(c, "relative input");
        if (c->pixel && c->major < 3) {
            if (n > 1) return fail(c, "color input v%u", n);
            snprintf(out, size, "vD%u", n);
        } else {
            if (n >= 16) return fail(c, "input v%u", n);
            snprintf(out, size, "v%u", n);
        }
        return true;
    case T_CONST: {
        unsigned limit = c->pixel ? 224 : 256;
        if (n >= limit) return fail(c, "constant c%u", n);
        if (relative)
            snprintf(out, size, "%s[clamp(%s + %u, 0, %u)]", c->pixel ? "pc" : "vc", index, n, limit - 1);
        else if (c->has_def[n])
            snprintf(out, size, "K%u", n);
        else if (c->pixel && c->sm1)
            snprintf(out, size, "clamp(pc[%u], -1.0, 1.0)", n);
        else
            snprintf(out, size, "%s[%u]", c->pixel ? "pc" : "vc", n);
        return true;
    }
    case T_ADDR: /* vs: a0; ps: t# */
        if (!c->pixel) {
            snprintf(out, size, "vec4(a0)");
        } else {
            if (n >= 8) return fail(c, "texture t%u", n);
            if (c->sm1) snprintf(out, size, "t%u", n);
            else snprintf(out, size, "vT%u", n);
        }
        return true;
    case T_CONSTINT:
        if (n >= 16) return fail(c, "int constant i%u", n);
        c->info->uses_int = true;
        snprintf(out, size, (c->has_defi >> n) & 1 ? "vec4(I%u)" : "vec4(ci[%u])", n);
        return true;
    case T_MISC:
        if (!c->pixel) return fail(c, "misc register in vertex shader");
        if (n == 0) snprintf(out, size, "vec4(gl_FragCoord.xy - 0.5, gl_FragCoord.zw)");
        else snprintf(out, size, "vec4(gl_FrontFacing ? -1.0 : 1.0)");
        return true;
    case T_LOOP:
        snprintf(out, size, "vec4(aL)");
        return true;
    case T_OUTPUT: /* readable in vs_3_0 */
        if (c->vs3) { snprintf(out, size, "o%u", n); return true; }
        break;
    case T_RASTOUT: case T_ATTROUT:
        break;
    default:
        break;
    }
    return fail(c, "source register type %u", type);
}

/* Full source operand with swizzle and modifier, as a vec4 expression. */
static bool source(Ctx *c, size_t *pc, size_t end, char *out, size_t size) {
    if (*pc >= end) return fail(c, "missing source");
    uint32_t tok = c->code[(*pc)++], rel = 0;
    bool has_rel = false;
    if ((tok & 0x2000) && !c->sm1) {
        if (*pc >= end) return fail(c, "missing relative token");
        rel = c->code[(*pc)++];
        has_rel = true;
    }
    char reg[96], sw[8];
    if (!reg_text(c, tok, rel, has_rel, reg, sizeof(reg))) return false;
    swizzle_text(tok, sw);
    char x[128];
    if (sw[0] && (strchr(reg, '(') || strchr(reg, '[')) && reg[1] != 'c')
        snprintf(x, sizeof(x), "(%s)%s", reg, sw);
    else
        snprintf(x, sizeof(x), "%s%s", reg, sw);
    switch ((tok >> 24) & 15) {
    case 0: snprintf(out, size, "%s", x); break;
    case 1: snprintf(out, size, "(-%s)", x); break;
    case 2: snprintf(out, size, "(%s - 0.5)", x); break;
    case 3: snprintf(out, size, "(0.5 - %s)", x); break;
    case 4: snprintf(out, size, "(2.0 * %s - 1.0)", x); break;
    case 5: snprintf(out, size, "(1.0 - 2.0 * %s)", x); break;
    case 6: snprintf(out, size, "(1.0 - %s)", x); break;
    case 7: snprintf(out, size, "(2.0 * %s)", x); break;
    case 8: snprintf(out, size, "(-2.0 * %s)", x); break;
    case 9: snprintf(out, size, "(%s / %s.z)", x, x); break;
    case 10: snprintf(out, size, "(%s / %s.w)", x, x); break;
    case 11: snprintf(out, size, "abs(%s)", x); break;
    case 12: snprintf(out, size, "(-abs(%s))", x); break;
    default: return fail(c, "source modifier %u", (tok >> 24) & 15);
    }
    return true;
}

static void indent(Ctx *c, Text *t) {
    for (unsigned i = 0; i < c->depth + 1; ++i) put(t, "    ");
}

/* Store a vec4 expression to the destination with mask, shift and saturate. */
static bool store(Ctx *c, Text *t, uint32_t dst, const char *value) {
    unsigned type = reg_type(dst), n = reg_num(dst);
    unsigned shift = (dst >> 24) & 15;
    bool sat = (dst >> 20) & 1;
    char mask[8], name[24], v[1024];
    mask_text(dst, mask);
    const char *scale = shift == 0 ? NULL : shift == 1 ? "2.0" : shift == 2 ? "4.0" :
        shift == 3 ? "8.0" : shift == 15 ? "0.5" : shift == 14 ? "0.25" : shift == 13 ? "0.125" : "?";
    if (scale && scale[0] == '?') return fail(c, "result shift %u", shift);
    if (scale) snprintf(v, sizeof(v), "(%s) * %s", value, scale);
    else snprintf(v, sizeof(v), "%s", value);
    if (sat) {
        char w[1100];
        snprintf(w, sizeof(w), "clamp(%s, 0.0, 1.0)", v);
        snprintf(v, sizeof(v), "%s", w);
    }
    switch (type) {
    case T_TEMP:
        if (n >= 32) return fail(c, "temp r%u", n);
        if (n + 1 > c->temps) c->temps = n + 1;
        snprintf(name, sizeof(name), "r%u", n);
        break;
    case T_ADDR:
        if (!c->pixel) {
            indent(c, t);
            put(t, "a0%s = ivec4(floor((%s) + %s))%s;\n", mask, v, c->sm1 ? "0.002" : "0.5", mask);      /* vs_1_1 mov rounds down (a hair of slack for index * 255), vs_2 mova to the nearest */
            return true;
        }
        if (n >= 8) return fail(c, "texture t%u", n);
        snprintf(name, sizeof(name), "t%u", n);
        break;
    case T_RASTOUT:
        if (n == 0) snprintf(name, sizeof(name), "oPos");
        else {
            indent(c, t);
            if (n == 1) c->info->writes_fog = true;
            put(t, "%s = (%s).x;\n", n == 1 ? "oFog" : "oPts", v);
            return true;
        }
        break;
    case T_ATTROUT:
        if (n > 1) return fail(c, "color output oD%u", n);
        snprintf(name, sizeof(name), "oD%u", n);
        break;
    case T_OUTPUT:
        if (n >= (c->vs3 ? 12u : 8u)) return fail(c, "output o%u", n);
        snprintf(name, sizeof(name), c->vs3 ? "o%u" : "oT%u", n);
        break;
    case T_COLOROUT:
        if (n >= 4) return fail(c, "output oC%u", n);
        if (n + 1 > c->colorouts) c->colorouts = n + 1;
        snprintf(name, sizeof(name), "oC%u", n);
        break;
    case T_DEPTHOUT:
        indent(c, t);
        put(t, "gl_FragDepth = (%s).x;\n", v);
        return true;
    default:
        return fail(c, "destination register type %u", type);
    }
    indent(c, t);
    if (!strcmp(mask, ".xyzw")) put(t, "%s = %s;\n", name, v);
    else put(t, "%s%s = (%s)%s;\n", name, mask, v, mask);
    return true;
}

static const char *compare(unsigned control) {
    switch (control) {
    case 1: return ">";
    case 2: return "==";
    case 3: return ">=";
    case 4: return "<";
    case 5: return "!=";
    case 6: return "<=";
    default: return NULL;
    }
}

/* Sampler call for stage n with a coordinate expression. */
static bool sample(Ctx *c, unsigned n, const char *coord, unsigned control, const char *extra, char *out, size_t size) {
    if (n >= 16) return fail(c, "sampler %u", n);
    unsigned type = c->info->sampler_type[n];
    if (c->sm1 && c->key) {
        if ((c->key->cube_samplers >> n) & 1) type = 3;
        else if ((c->key->volume_samplers >> n) & 1) type = 4;
        else type = 2;
        c->info->sampler_type[n] = type;
        c->info->sampler_mask |= 1u << n;
    }
    const char *comps = type == 2 ? "xy" : "xyz";
    if (control == 1) /* projected */
        snprintf(out, size, "texture(s%u, (%s).%s / (%s).w)", n, coord, comps, coord);
    else if (control == 2) /* bias */
        snprintf(out, size, "texture(s%u, (%s).%s, (%s).w)", n, coord, comps, coord);
    else if (extra)
        snprintf(out, size, "%s(s%u, (%s).%s, %s)", control == 3 ? "textureLod" : "textureGrad", n, coord, comps, extra);
    else
        snprintf(out, size, "texture(s%u, (%s).%s)", n, coord, comps);
    return true;
}

static bool emit_body(Ctx *c, Text *t) {
    for (size_t pc = 1; pc < c->words;) {
        uint32_t token = c->code[pc];
        unsigned op = token & 0xffff, control = (token >> 16) & 0xff;
        if (op == OP_END) return true;
        unsigned length = instruction_length(c, pc);
        size_t end = pc + length;
        if (end > c->words) return fail(c, "truncated instruction %u", op);
        size_t p = pc + 1;
        pc = end;
        switch (op) {
        case OP_NOP: case OP_COMMENT: case OP_DCL: case OP_DEF: case OP_DEFI: case OP_DEFB:
        case OP_PHASE:
            continue;
        default:
            break;
        }
        char s[4][320], value[1300];
        uint32_t dst = 0;
        /* Flow control has no destination. */
        switch (op) {
        case OP_REP: case OP_LOOP: {
            unsigned ireg = op == OP_LOOP ? 1 : 0;
            if (length < 2 + ireg) return fail(c, "loop operands");
            uint32_t itok = c->code[p + ireg];
            unsigned n = reg_num(itok);
            if (reg_type(itok) != T_CONSTINT || n >= 16) return fail(c, "loop counter");
            c->info->uses_int = true;
            char iname[16];
            snprintf(iname, sizeof(iname), (c->has_defi >> n) & 1 ? "I%u" : "ci[%u]", n);
            indent(c, t);
            if (op == OP_LOOP)
                put(t, "aL = %s.y; for (int iter%u = 0; iter%u < %s.x && iter%u < 255; ++iter%u, aL += %s.z) {\n",
                    iname, c->depth, c->depth, iname, c->depth, c->depth, iname);
            else
                put(t, "for (int iter%u = 0; iter%u < %s.x && iter%u < 255; ++iter%u) {\n",
                    c->depth, c->depth, iname, c->depth, c->depth);
            ++c->depth;
            continue;
        }
        case OP_ENDLOOP: case OP_ENDREP: case OP_ENDIF:
            if (!c->depth) return fail(c, "unbalanced end of block");
            --c->depth;
            indent(c, t);
            put(t, "}\n");
            continue;
        case OP_ELSE:
            if (!c->depth) return fail(c, "else outside if");
            --c->depth;
            indent(c, t);
            put(t, "} else {\n");
            ++c->depth;
            continue;
        case OP_IF: {
            uint32_t btok = c->code[p];
            unsigned n = reg_num(btok);
            indent(c, t);
            if (reg_type(btok) == T_CONSTBOOL && n < 16) {
                c->info->uses_bool = true;
                if ((c->has_defb >> n) & 1) put(t, "if (%s) {\n", c->defb[n] ? "true" : "false");
                else put(t, "if (cb[%u] != 0) {\n", n);
            } else {
                return fail(c, "if on register type %u", reg_type(btok));
            }
            ++c->depth;
            continue;
        }
        case OP_IFC: case OP_BREAKC: {
            const char *cmp = compare(control & 7);
            if (!cmp || !source(c, &p, end, s[0], sizeof(s[0])) || !source(c, &p, end, s[1], sizeof(s[1])))
                return fail(c, "comparison operands");
            indent(c, t);
            if (op == OP_IFC) {
                put(t, "if ((%s).x %s (%s).x) {\n", s[0], cmp, s[1]);
                ++c->depth;
            } else {
                put(t, "if ((%s).x %s (%s).x) break;\n", s[0], cmp, s[1]);
            }
            continue;
        }
        case OP_BREAK:
            indent(c, t);
            put(t, "break;\n");
            continue;
        case OP_TEXKILL: {
            dst = c->code[p];
            char reg[96], mask[8];
            if (c->pixel && c->sm1) snprintf(reg, sizeof(reg), "t%u", reg_num(dst));
            else if (reg_type(dst) == T_TEMP) snprintf(reg, sizeof(reg), "r%u", reg_num(dst));
            else if (reg_type(dst) == T_ADDR) snprintf(reg, sizeof(reg), "vT%u", reg_num(dst));
            else return fail(c, "texkill register");
            mask_text(c->sm1 ? (dst & ~0xf0000u) | 0x70000u : dst, mask);
            indent(c, t);
            put(t, "if (any(lessThan(%s%s, vec4(0.0)%s))) discard;\n", reg, mask, mask);
            continue;
        }
        case OP_CALL: case OP_CALLNZ: case OP_LABEL: case OP_RET:
            return fail(c, "subroutines (opcode %u)", op);
        default:
            break;
        }
        dst = c->code[p++];
        /* Texture instructions. */
        if (op == OP_TEX || op == OP_TEXCOORD) {
            if (c->pixel && c->sm1 && c->minor < 4) {
                unsigned n = reg_num(dst);
                if (op == OP_TEXCOORD) {
                    snprintf(value, sizeof(value), "vec4(clamp(vT%u.xyz, 0.0, 1.0), 1.0)", n);
                } else {
                    char coord[16];
                    snprintf(coord, sizeof(coord), "vT%u", n);
                    bool projected = c->key && ((c->key->projected >> n) & 1);
                    if (!sample(c, n, coord, projected ? 1 : 0, NULL, value, sizeof(value))) return false;
                }
                if (!store(c, t, (dst & ~0x0ff00000u) | 0xf0000u, value)) return false;
                continue;
            }
            if (c->pixel && c->sm1) { /* ps_1_4 texld r, t/r and texcrd */
                if (!source(c, &p, end, s[0], sizeof(s[0]))) return false;
                if (op == OP_TEXCOORD) snprintf(value, sizeof(value), "%s", s[0]);
                else if (!sample(c, reg_num(dst), s[0], 0, NULL, value, sizeof(value))) return false;
                if (!store(c, t, dst, value)) return false;
                continue;
            }
            /* ps_2_0+: texld dst, coord, sampler */
            if (!source(c, &p, end, s[0], sizeof(s[0]))) return false;
            if (p >= end) return fail(c, "texld sampler");
            uint32_t stok = c->code[p++];
            if (!sample(c, reg_num(stok), s[0], control & 3, NULL, value, sizeof(value))) return false;
            /* The sampler swizzle applies to the result. */
            char sw[8], v2[1200];
            swizzle_text(stok, sw);
            if (sw[0]) { snprintf(v2, sizeof(v2), "(%s)%s", value, sw); snprintf(value, sizeof(value), "%s", v2); }
            if (!store(c, t, dst, value)) return false;
            continue;
        }
        if (op == OP_TEXLDL || op == OP_TEXLDD) {
            if (!source(c, &p, end, s[0], sizeof(s[0]))) return false;
            uint32_t stok = c->code[p++];
            char extra[700];
            if (op == OP_TEXLDL) snprintf(extra, sizeof(extra), "(%s).w", s[0]);
            else {
                if (!source(c, &p, end, s[1], sizeof(s[1])) || !source(c, &p, end, s[2], sizeof(s[2]))) return false;
                unsigned type = c->info->sampler_type[reg_num(stok) & 15];
                const char *cs = type == 2 ? "xy" : "xyz";
                snprintf(extra, sizeof(extra), "(%s).%s, (%s).%s", s[1], cs, s[2], cs);
            }
            if (!sample(c, reg_num(stok), s[0], op == OP_TEXLDL ? 3 : 4, extra, value, sizeof(value))) return false;
            if (!store(c, t, dst, value)) return false;
            continue;
        }
        if (op == OP_BEM) {                                             /* ps_1_4: s0.rg bent by s1.rg with the matrix of the target's stage */
            if (!source(c, &p, end, s[0], sizeof(s[0])) || !source(c, &p, end, s[1], sizeof(s[1]))) return false;
            snprintf(value, sizeof(value), "vec4((%s).xy + bemM[%u].xy * (%s).x + bemM[%u].zw * (%s).y, 0.0, 0.0)", s[0], reg_num(dst) & 7, s[1], reg_num(dst) & 7, s[1]);
            if (!store(c, t, dst, value)) return false;
            continue;
        }
        if (op >= OP_TEXBEM && op <= OP_TEXDEPTH && op != OP_CND && op != OP_DEF && op != OP_EXPP && op != OP_LOGP) {
            /* ps_1_1..1_3 dependent reads: the coordinate set and the sampler are those of the target register */
            unsigned n = reg_num(dst); char coord[1000];
            if (!c->pixel || !c->sm1 || c->minor >= 4 || n >= 8) return fail(c, "texture opcode %u", op);
            if (!source(c, &p, end, s[0], sizeof(s[0]))) return false;
            uint32_t full = (dst & ~0x0ff00000u) | 0xf0000u;
            switch (op) {
            case OP_TEXBEM: case OP_TEXBEML: {
                bool proj = c->key && ((c->key->projected >> n) & 1);
                char q[24] = ""; if (proj) snprintf(q, sizeof(q), " / vT%u.w", n);
                snprintf(coord, sizeof(coord), "vec4(vT%u.xy%s + bemM[%u].xy * (%s).x + bemM[%u].zw * (%s).y, 0.0, 1.0)", n, q, n, s[0], n, s[0]);
                break;
            }
            case OP_TEXREG2AR: snprintf(coord, sizeof(coord), "(%s).wxxx", s[0]); break;
            case OP_TEXREG2GB: snprintf(coord, sizeof(coord), "(%s).yzzz", s[0]); break;
            case OP_TEXREG2RGB: snprintf(coord, sizeof(coord), "(%s).xyzz", s[0]); break;
            case OP_TEXDP3TEX: snprintf(coord, sizeof(coord), "vec4(dot(vT%u.xyz, (%s).xyz), 0.0, 0.0, 1.0)", n, s[0]); break;
            case OP_TEXDP3:
                snprintf(value, sizeof(value), "vec4(dot(vT%u.xyz, (%s).xyz))", n, s[0]);
                if (!store(c, t, full, value)) return false;
                continue;
            case OP_TEXM3x2PAD: case OP_TEXM3x3PAD:                     /* one row; the last instruction of the group reads it */
                snprintf(c->pad[n], sizeof(c->pad[n]), "dot(vT%u.xyz, (%s).xyz)", n, s[0]);
                continue;
            case OP_TEXM3x2TEX:
                if (n < 1 || !c->pad[n - 1][0]) return fail(c, "texm3x2tex without its first row");
                snprintf(coord, sizeof(coord), "vec4(%s, dot(vT%u.xyz, (%s).xyz), 0.0, 1.0)", c->pad[n - 1], n, s[0]);
                break;
            case OP_TEXM3x3TEX: case OP_TEXM3x3: case OP_TEXM3x3SPEC: case OP_TEXM3x3VSPEC: {
                if (n < 2 || !c->pad[n - 1][0] || !c->pad[n - 2][0]) return fail(c, "texm3x3 without its first rows");
                char v[640]; snprintf(v, sizeof(v), "vec3(%s, %s, dot(vT%u.xyz, (%s).xyz))", c->pad[n - 2], c->pad[n - 1], n, s[0]);
                if (op == OP_TEXM3x3) { snprintf(value, sizeof(value), "vec4(%s, 1.0)", v); if (!store(c, t, full, value)) return false; continue; }
                if (op == OP_TEXM3x3TEX) snprintf(coord, sizeof(coord), "vec4(%s, 1.0)", v);
                else {
                    if (op == OP_TEXM3x3VSPEC) snprintf(s[1], sizeof(s[1]), "vec3(vT%u.w, vT%u.w, vT%u.w)", n - 2, n - 1, n);
                    else if (!source(c, &p, end, s[1], sizeof(s[1]))) return false;
                    snprintf(coord, sizeof(coord), "bemR(%s, (%s).xyz)", v, s[1]);
                }
                break;
            }
            default: return fail(c, "ps_1_x texture opcode %u", op);
            }
            if (!sample(c, n, coord, 0, NULL, value, sizeof(value))) return false;
            if (op == OP_TEXBEML) { char v2[1100]; snprintf(v2, sizeof(v2), "%s * vec4(vec3((%s).z * bemL[%u].x + bemL[%u].y), 1.0)", value, s[0], n, n); snprintf(value, sizeof(value), "%s", v2); }
            if (!store(c, t, full, value)) return false;
            continue;
        }
        /* Arithmetic: read sources. */
        unsigned count;
        switch (op) {
        case OP_MOV: case OP_MOVA: case OP_RCP: case OP_RSQ: case OP_EXP: case OP_LOG: case OP_LIT:
        case OP_FRC: case OP_ABS: case OP_NRM: case OP_EXPP: case OP_LOGP: case OP_DSX: case OP_DSY:
            count = 1; break;
        case OP_SINCOS: count = c->major >= 3 ? 1 : 3; break;
        case OP_SGN: count = c->major >= 3 ? 1 : 3; break;
        case OP_MAD: case OP_LRP: case OP_CND: case OP_CMP: case OP_DP2ADD: count = 3; break;
        default: count = 2; break;
        }
        for (unsigned i = 0; i < count; ++i)
            if (!source(c, &p, end, s[i], sizeof(s[i]))) return false;
        switch (op) {
        case OP_MOV: case OP_MOVA: snprintf(value, sizeof(value), "%s", s[0]); break;
        case OP_ADD: snprintf(value, sizeof(value), "%s + %s", s[0], s[1]); break;
        case OP_SUB: snprintf(value, sizeof(value), "%s - %s", s[0], s[1]); break;
        case OP_MUL: snprintf(value, sizeof(value), "%s * %s", s[0], s[1]); break;
        case OP_MAD: snprintf(value, sizeof(value), "%s * %s + %s", s[0], s[1], s[2]); break;
        case OP_RCP: snprintf(value, sizeof(value), "vec4(rcp((%s).w))", s[0]); break;
        case OP_RSQ: snprintf(value, sizeof(value), "vec4(inversesqrt(abs((%s).w)))", s[0]); break;
        case OP_DP3: snprintf(value, sizeof(value), "vec4(dot((%s).xyz, (%s).xyz))", s[0], s[1]); break;
        case OP_DP4: snprintf(value, sizeof(value), "vec4(dot(%s, %s))", s[0], s[1]); break;
        case OP_MIN: snprintf(value, sizeof(value), "min(%s, %s)", s[0], s[1]); break;
        case OP_MAX: snprintf(value, sizeof(value), "max(%s, %s)", s[0], s[1]); break;
        case OP_SLT: snprintf(value, sizeof(value), "vec4(lessThan(%s, %s))", s[0], s[1]); break;
        case OP_SGE: snprintf(value, sizeof(value), "vec4(greaterThanEqual(%s, %s))", s[0], s[1]); break;
        case OP_EXP: snprintf(value, sizeof(value), "vec4(exp2((%s).w))", s[0]); break;
        case OP_LOG: snprintf(value, sizeof(value), "vec4(lg2((%s).w))", s[0]); break;
        /* vs_1_x expp/logp return four components; .y of expp is the
         * fraction, which shaders use for sin/cos range reduction. */
        case OP_EXPP:
            if (c->sm1) snprintf(value, sizeof(value), "expp1((%s).w)", s[0]);
            else snprintf(value, sizeof(value), "vec4(exp2((%s).w))", s[0]);
            break;
        case OP_LOGP:
            if (c->sm1) snprintf(value, sizeof(value), "logp1((%s).w)", s[0]);
            else snprintf(value, sizeof(value), "vec4(lg2((%s).w))", s[0]);
            break;
        case OP_LIT: snprintf(value, sizeof(value), "lit(%s)", s[0]); break;
        case OP_DST: snprintf(value, sizeof(value), "vec4(1.0, (%s).y * (%s).y, (%s).z, (%s).w)", s[0], s[1], s[0], s[1]); break;
        case OP_LRP: snprintf(value, sizeof(value), "mix(%s, %s, %s)", s[2], s[1], s[0]); break;
        case OP_FRC: snprintf(value, sizeof(value), "fract(%s)", s[0]); break;
        case OP_POW: snprintf(value, sizeof(value), "vec4(pow(abs((%s).w), (%s).w))", s[0], s[1]); break;
        case OP_CRS: snprintf(value, sizeof(value), "vec4(cross((%s).xyz, (%s).xyz), 0.0)", s[0], s[1]); break;
        case OP_SGN: snprintf(value, sizeof(value), "sign(%s)", s[0]); break;
        case OP_ABS: snprintf(value, sizeof(value), "abs(%s)", s[0]); break;
        case OP_NRM: snprintf(value, sizeof(value), "nrm(%s)", s[0]); break;
        case OP_SINCOS: snprintf(value, sizeof(value), "vec4(cos((%s).w), sin((%s).w), 0.0, 0.0)", s[0], s[0]); break;
        case OP_CMP: snprintf(value, sizeof(value), "mix(%s, %s, greaterThanEqual(%s, vec4(0.0)))", s[2], s[1], s[0]); break;
        case OP_CND: snprintf(value, sizeof(value), "mix(%s, %s, greaterThan(%s, vec4(0.5)))", s[2], s[1], s[0]); break;
        case OP_DP2ADD: snprintf(value, sizeof(value), "vec4(dot((%s).xy, (%s).xy) + (%s).w)", s[0], s[1], s[2]); break;
        case OP_DSX: snprintf(value, sizeof(value), "dFdx(%s)", s[0]); break;
        case OP_DSY: snprintf(value, sizeof(value), "(-dFdy(%s))", s[0]); break;
        case OP_M4x4: case OP_M4x3: case OP_M3x4: case OP_M3x3: case OP_M3x2: {
            unsigned rows = op == OP_M4x4 || op == OP_M3x4 ? 4 : op == OP_M3x2 ? 2 : 3;
            bool four = op == OP_M4x4 || op == OP_M4x3;
            /* the matrix is the last operand; from vs_2_0 on a relative one (a bone palette, c[a0.x + n]) is two tokens */
            uint32_t mtok = c->code[p - 1], mrel = 0;
            bool rel2 = !c->sm1 && (c->code[p - 2] & 0x2000) && reg_type(c->code[p - 2]) == T_CONST;
            if (rel2) { mrel = mtok; mtok = c->code[p - 2]; }
            size_t n = 0;
            n += snprintf(value + n, sizeof(value) - n, "vec4(");
            for (unsigned r = 0; r < 4; ++r) {
                if (r >= rows) { n += snprintf(value + n, sizeof(value) - n, ", 0.0"); continue; }
                char row[320];
                size_t q = 0;
                uint32_t rt = mtok + r;
                uint32_t tmp[2] = {rt, mrel};
                Ctx sub = *c;
                sub.code = tmp;
                sub.words = rel2 ? 2 : 1;
                if (!source(&sub, &q, sub.words, row, sizeof(row))) return fail(c, "%s", c->info->error);
                c->temps = sub.temps;
                if (four) n += snprintf(value + n, sizeof(value) - n, "%sdot(%s, %s)", r ? ", " : "", s[0], row);
                else n += snprintf(value + n, sizeof(value) - n, "%sdot((%s).xyz, (%s).xyz)", r ? ", " : "", s[0], row);
                if (n >= sizeof(value)) return fail(c, "matrix expression too long");
            }
            snprintf(value + n, sizeof(value) - n, ")");
            break;
        }
        default:
            return fail(c, "opcode %u", op);
        }
        if (!store(c, t, dst, value)) return false;
    }
    return fail(c, "missing end token");
}

static void declare_defs(Ctx *c) {
    for (size_t pc = 1; pc < c->words;) {
        unsigned op = c->code[pc] & 0xffff;
        if (op == OP_END) break;
        unsigned length = instruction_length(c, pc);
        if (pc + length > c->words) break;
        uint32_t reg = length > 1 ? c->code[pc + 1] : 0;
        unsigned n = reg_num(reg);
        if (op == OP_DEF && length >= 6 && n < 256) {
            memcpy(c->defs[n], c->code + pc + 2, 16);
            c->has_def[n] = 1;
        } else if (op == OP_DEFI && length >= 6 && n < 16) {
            memcpy(c->defi[n], c->code + pc + 2, 16);
            c->has_defi |= 1u << n;
        } else if (op == OP_DEFB && length >= 3 && n < 16) {
            c->defb[n] = c->code[pc + 2] != 0;
            c->has_defb |= 1u << n;
        } else if (op == OP_DCL && length >= 3) {
            uint32_t usage = c->code[pc + 1], r = c->code[pc + 2];
            unsigned rn = reg_num(r), rt = reg_type(r);
            if (rt == T_OUTPUT && c->vs3 && rn < 12) {
                c->out_mask |= 1u << rn;
                c->out_usage[rn] = usage & 31;
                c->out_index[rn] = (usage >> 16) & 15;
            } else if (rt == T_INPUT && c->ps3 && rn < 16) {
                c->in_mask |= 1u << rn;
                c->in_usage[rn] = usage & 31;
                c->in_index[rn] = (usage >> 16) & 15;
            }
        }
        pc += length;
    }
}

static void float_text(float f, char *out, size_t size) {
    if (f != f) { snprintf(out, size, "0.0"); return; }
    if (f > 3.0e38f) { snprintf(out, size, "3.0e38"); return; }
    if (f < -3.0e38f) { snprintf(out, size, "-3.0e38"); return; }
    snprintf(out, size, "%.9g", f);
    if (!strpbrk(out, ".eE")) strncat(out, ".0", size - strlen(out) - 1);
}

size_t d3d9_glsl(const uint32_t *code, size_t words, const D3dGlslKey *key,
                 char *out, size_t capacity, D3dShaderInfo *info) {
    if (!d3d9_shader_scan(code, words, info)) return 0;
    static Ctx c; /* large: keep off the stack */
    memset(&c, 0, sizeof(c));
    c.code = code;
    c.words = words;
    c.key = key;
    c.info = info;
    c.pixel = info->pixel;
    c.major = info->major;
    c.minor = info->minor;
    c.sm1 = info->major == 1;
    c.vs3 = !c.pixel && c.major == 3;
    c.ps3 = c.pixel && c.major == 3;
    declare_defs(&c);

    /* Body first, so the header knows the temps used. */
    static char body[65536];
    Text b = {body, sizeof(body), 0, false};
    if (!emit_body(&c, &b)) return 0;
    if (b.overflow) { fail(&c, "shader body too long"); return 0; }
    if (c.depth) { fail(&c, "unterminated block"); return 0; }

    Text t = {out, capacity, 0, false};
    put(&t, "#version 300 es\nprecision highp float;\nprecision highp int;\n");
    if (c.pixel) put(&t, "layout(std140) uniform PC { vec4 pc[224]; };\n");
    else put(&t, "layout(std140) uniform VC { vec4 vc[256]; };\n");
    if (info->uses_int) put(&t, "uniform ivec4 ci[16];\n");
    if (info->uses_bool) put(&t, "uniform int cb[16];\n");
    char f[4][40];
    for (unsigned n = 0; n < 256; ++n) {
        if (!c.has_def[n]) continue;
        for (int i = 0; i < 4; ++i) float_text(c.defs[n][i], f[i], sizeof(f[i]));
        put(&t, "const vec4 K%u = vec4(%s, %s, %s, %s);\n", n, f[0], f[1], f[2], f[3]);
    }
    for (unsigned n = 0; n < 16; ++n)
        if ((c.has_defi >> n) & 1)
            put(&t, "const ivec4 I%u = ivec4(%d, %d, %d, %d);\n", n, c.defi[n][0], c.defi[n][1], c.defi[n][2], c.defi[n][3]);
    put(&t, "float rcp(float x) { return x == 1.0 ? 1.0 : 1.0 / x; }\n"
            "float lg2(float x) { return log2(abs(x)); }\n"
            "vec4 expp1(float x) { return vec4(exp2(floor(x)), x - floor(x), exp2(x), 1.0); }\n"
            "vec4 logp1(float x) { float a = abs(x), e = floor(log2(a));\n"
            "    return a == 0.0 ? vec4(-3.0e38, 1.0, -3.0e38, 1.0) : vec4(e, a / exp2(e), log2(a), 1.0); }\n"
                        "vec4 nrm(vec4 x) { float d = dot(x.xyz, x.xyz); return d > 0.0 ? x * inversesqrt(d) : x; }\n"
            "vec4 lit(vec4 s) { float p = clamp(s.w, -127.9961, 127.9961);\n"
            "    return vec4(1.0, max(s.x, 0.0), s.x > 0.0 && s.y > 0.0 ? pow(s.y, p) : 0.0, 1.0); }\n");
    const char *v = "vD0 vD1 vT0 vT1 vT2 vT3 vT4 vT5 vT6 vT7";
    (void)v;
    if (!c.pixel) {
        put(&t, "uniform vec4 posFixup;\ninvariant gl_Position;\n");
        for (unsigned n = 0; n < 16; ++n)
            if ((info->input_mask >> n) & 1)
                put(&t, "layout(location = %u) in vec4 a%u;\n", n, n);
        put(&t, "out vec4 vD0, vD1, vT0, vT1, vT2, vT3, vT4, vT5, vT6, vT7;\nout float vFog, vW;\n");
        put(&t, "void main() {\n");
        for (unsigned n = 0; n < 16; ++n)
            if ((info->input_mask >> n) & 1)
                put(&t, "    vec4 v%u = a%u%s;\n", n, n, key && ((key->color_inputs >> n) & 1) ? ".zyxw" : "");
        if (c.vs3) {
            for (unsigned n = 0; n < 12; ++n) put(&t, "    vec4 o%u = vec4(0.0);\n", n);
        } else {
            put(&t, "    vec4 oPos = vec4(0.0, 0.0, 0.0, 1.0), oD0 = vec4(1.0), oD1 = vec4(0.0);\n"
                    "    vec4 oT0 = vec4(0.0), oT1 = vec4(0.0), oT2 = vec4(0.0), oT3 = vec4(0.0);\n"
                    "    vec4 oT4 = vec4(0.0), oT5 = vec4(0.0), oT6 = vec4(0.0), oT7 = vec4(0.0);\n"
                    "    float oFog = 1.0, oPts = 1.0;\n");
        }
        put(&t, "    ivec4 a0 = ivec4(0);\n    int aL = 0;\n");
    } else {
        put(&t, "uniform ivec4 ffMode;\nuniform vec4 ffParam, ffFog;\n");
        if (c.sm1) put(&t, "uniform vec4 bemM[8];\nuniform vec2 bemL[8];\n"      /* bump matrix columns (00,01,10,11), luminance scale and offset */
                           "vec4 bemR(vec3 n, vec3 e) { return vec4(2.0 * dot(n, e) / max(dot(n, n), 1e-9) * n - e, 1.0); }\n");
        for (unsigned n = 0; n < 16; ++n) {
            if (!((info->sampler_mask >> n) & 1)) continue;
            unsigned type = info->sampler_type[n];
            put(&t, "uniform highp %s s%u;\n", type == 3 ? "samplerCube" : type == 4 ? "sampler3D" : "sampler2D", n);
        }
        put(&t, "in vec4 vD0, vD1, vT0, vT1, vT2, vT3, vT4, vT5, vT6, vT7;\nin float vFog, vW;\n"
                "layout(location = 0) out vec4 fragColor;\n");
        for (unsigned n = 1; n < c.colorouts; ++n)
            put(&t, "layout(location = %u) out vec4 fragColor%u;\n", n, n);
        put(&t, "void main() {\n    vec4 oC0 = vec4(0.0);\n");
        for (unsigned n = 1; n < c.colorouts; ++n)
            put(&t, "    vec4 oC%u = vec4(0.0);\n", n);
        if (c.sm1)
            for (unsigned n = 0; n < 8; ++n) put(&t, "    vec4 t%u = vT%u;\n", n, n);
        if (c.ps3) {
            for (unsigned n = 0; n < 16; ++n) {
                if (!((c.in_mask >> n) & 1)) continue;
                unsigned u = c.in_usage[n], i = c.in_index[n];
                if (u == 10 && i < 2) put(&t, "    vec4 v%u = vD%u;\n", n, i);
                else if (u == 5 && i < 8) put(&t, "    vec4 v%u = vT%u;\n", n, i);
                else if (u == 11) put(&t, "    vec4 v%u = vec4(vFog);\n", n);
                else { fail(&c, "ps_3_0 input %s%u", usage_name(u), i); return 0; }
            }
        }
    }
    for (unsigned n = 0; n < c.temps; ++n) put(&t, "    vec4 r%u = vec4(0.0);\n", n);
    put(&t, "%s", body);
    if (!c.pixel) {
        if (c.vs3) {
            bool pos = false;
            for (unsigned n = 0; n < 12; ++n) {
                if (!((c.out_mask >> n) & 1)) continue;
                unsigned u = c.out_usage[n], i = c.out_index[n];
                if (u == 0 && i == 0) { put(&t, "    vec4 oPos = o%u;\n", n); pos = true; }
                else if (u == 10 && i < 2) put(&t, "    vD%u = o%u;\n", i, n);
                else if (u == 5 && i < 8) put(&t, "    vT%u = o%u;\n", i, n);
                else if (u == 11) put(&t, "    vFog = o%u.x;\n", n);
                else if (u != 4) { fail(&c, "vs_3_0 output %s%u", usage_name(u), i); return 0; }
            }
            if (!pos) { fail(&c, "vs_3_0 without position"); return 0; }
        } else {
            put(&t, "    vD0 = oD0; vD1 = oD1; vT0 = oT0; vT1 = oT1; vT2 = oT2; vT3 = oT3;\n"
                    "    vT4 = oT4; vT5 = oT5; vT6 = oT6; vT7 = oT7; vFog = oFog;\n");
        }
        put(&t, "    gl_Position = vec4(oPos.x, -oPos.y, %s, oPos.w);\n"
                "    gl_Position.xy += posFixup.xy * oPos.w;\n    vW = oPos.w;\n", d3d9_zero_to_one ? "oPos.z" : "2.0 * oPos.z - oPos.w");
        if (c.vs3) put(&t, "    vFog = vFog;\n");
    } else {
        if (c.sm1) put(&t, "    oC0 = r0;\n");
        put(&t, "    if (ffMode.x != 0 && ffMode.x != 8) {\n"
                "        float a = floor(clamp(oC0.a, 0.0, 1.0) * 255.0 + 0.5), r = ffParam.x;\n"
                "        bool pass = ffMode.x == 2 ? a < r : ffMode.x == 3 ? a == r : ffMode.x == 4 ? a <= r :\n"
                "                    ffMode.x == 5 ? a > r : ffMode.x == 6 ? a != r : ffMode.x == 7 ? a >= r : false;\n"
                "        if (!pass) discard;\n"
                "    }\n"
                "    if (ffMode.y != 0) {\n"
                "        float d = ffMode.z != 0 ? vW : gl_FragCoord.z, f = vFog;\n"
                "        if (ffMode.y == 3) f = (ffFog.y - d) / (ffFog.y - ffFog.x);\n"
                "        else if (ffMode.y == 1) f = exp(-ffFog.z * d);\n"
                "        else if (ffMode.y == 2) f = exp(-(ffFog.z * d) * (ffFog.z * d));\n"
                "        oC0.rgb = mix(ffParam.yzw, oC0.rgb, clamp(f, 0.0, 1.0));\n"
                "    }\n"
                "    fragColor = oC0;\n");
        for (unsigned n = 1; n < c.colorouts; ++n)
            put(&t, "    fragColor%u = oC%u;\n", n, n);
    }
    put(&t, "}\n");
    if (t.overflow) { fail(&c, "output buffer too small"); return 0; }
    return t.len;
}
