/* Direct3D 9 shader bytecode (vs_1_1..vs_3_0, ps_1_1..ps_3_0) to GLSL ES 3.00.
 * Self-contained: no GL calls, no Win32 model. The GLES backend compiles the
 * output; tests translate a corpus of dumped game shaders.
 *
 * Conventions shared with the backend (d3d9_gles.inc):
 *   - float constants live in std140 blocks VC { vec4 vc[256]; } and
 *     PC { vec4 pc[224]; } (member names must differ per stage: block
 *     members are program-global), integer constants in uniform ivec4 ci[16],
 *     boolean constants in uniform int cb[16];
 *   - vertex input register n is attribute location n (vec4 a<n>);
 *   - stage varyings are vD0, vD1 (colors), vT0..vT7 (texcoords), vFog;
 *   - samplers are s0..s15;
 *   - the vertex epilogue negates y (row 0 of the GL target is the top
 *     row of the D3D surface), maps z from [0,w] to [-w,w] and adds
 *     uniform vec4 posFixup.xy * w for the D3D9 pixel-centre offset;
 *   - the pixel epilogue applies alpha test and vertex fog from
 *     uniform ivec4 ffMode (x: D3DCMP func or 0; y: fog, 0 off, 1 exp,
 *     2 exp2, 3 linear table fog, 4 vertex fog; z: 1 for w-based depth),
 *     uniform vec4 ffParam (x: alpha reference 0..255, yzw: fog colour)
 *     and uniform vec4 ffFog (x: start, y: end, z: density). */
#ifndef D3D9_GLSL_H
#define D3D9_GLSL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t color_inputs;   /* VS: input registers fed by D3DCOLOR (BGRA) */
    uint16_t cube_samplers;  /* PS 1.x: samplers bound to cube textures */
    uint16_t volume_samplers;/* PS 1.x: samplers bound to volume textures */
    uint16_t projected;      /* PS 1.x: stages with D3DTTFF_PROJECTED */
} D3dGlslKey;

typedef struct {
    bool pixel;
    unsigned major, minor;
    uint16_t input_mask;          /* VS input registers read */
    uint8_t input_usage[16], input_index[16];
    uint16_t sampler_mask;
    uint8_t sampler_type[16];     /* 2: 2D, 3: cube, 4: volume */
    bool uses_int, uses_bool, writes_fog;
    char error[128];
} D3dShaderInfo;

extern int d3d9_zero_to_one;
/* Parse the token stream only: version, declarations, samplers. */
bool d3d9_shader_scan(const uint32_t *tokens, size_t words, D3dShaderInfo *info);
/* Translate to GLSL. Returns the text length, or 0 with info->error set. */
size_t d3d9_glsl(const uint32_t *tokens, size_t words, const D3dGlslKey *key,
                 char *out, size_t capacity, D3dShaderInfo *info);

#endif
