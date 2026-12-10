#!/usr/bin/env python3
"""gl4es 1.1.6 patch 4 (recomp): vertex-only GLSL programs get a fragment stage generated from the DRAW-TIME fixed-function
state (texture env, alpha test, fog), cached per state like fpe_CustomShader_DefaultVertex does for fragment-only programs.
Upstream builds that fragment stage once at link time from an all-zero state: untextured, fog mode EXP, fog even when
GL_FOG is off (Alien Arena: map models drawn flat and fully fogged). Idempotent. Usage: gl4es_patch4.py SRC_DIR"""
import sys
src = sys.argv[1]
p = src + "/src/gl/fpe.c"; s = open(p).read()
if "/* recomp patch 4 */" in s:
    print("gl4es patch 4: already applied"); sys.exit(0)
fn = r'''/* recomp patch 4 */
program_t* APIENTRY_GL4ES fpe_CustomShader_DefaultFragment(program_t* glprogram, fpe_state_t* state)
{
    fpe_fpe_t *fpe = fpe_GetCache((fpe_cache_t*)glprogram->fpe_cache, state, 0);
    if(fpe->glprogram==NULL) {
        GLint status;
        /* needs = the program's link-time needs + every texture unit this state samples; the vertex shader is
           re-converted from its original source with them, so it outputs exactly what this fragment stage reads */
        shaderconv_need_t need;
        memcpy(&need, glprogram->default_need, sizeof(need));
        for(int i=0; i<MAX_TEX; i++) if(state->texture[i].textype) need.need_texs |= (1<<i);
        need.need_notexarray = 1;   /* fpe_FragmentShader always reads split _gl4es_TexCoord_N varyings */
        fpe->vert = gl4es_glCreateShader(GL_VERTEX_SHADER);
        gl4es_glShaderSource(fpe->vert, 1, (const GLchar* const*)&glprogram->last_vert->source, NULL);
        gl4es_glCompileShader(fpe->vert);
        redoShader(fpe->vert, &need);
        fpe->frag = gl4es_glCreateShader(GL_FRAGMENT_SHADER);
        gl4es_glShaderSource(fpe->frag, 1, fpe_FragmentShader(&need, state), NULL);
        gl4es_glCompileShader(fpe->frag);
        gl4es_glGetShaderiv(fpe->frag, GL_COMPILE_STATUS, &status);
        if(status!=GL_TRUE) {
            char buff[1000];
            gl4es_glGetShaderInfoLog(fpe->frag, 1000, NULL, buff);
            printf("LIBGL: FPE Default Fragment (draw-time state) compile failed: %s\n", buff);
            return glprogram;
        }
        fpe->prog = gl4es_glCreateProgram();
        gl4es_glAttachShader(fpe->prog, fpe->vert);
        gl4es_glAttachShader(fpe->prog, fpe->frag);
        {
            attribloc_t *al;
            LOAD_GLES2(glBindAttribLocation);
            kh_foreach_value(glprogram->attribloc, al,
                gles_glBindAttribLocation(fpe->prog, al->index, al->name);
            );
        }
        gl4es_glLinkProgram(fpe->prog);
        gl4es_glGetProgramiv(fpe->prog, GL_LINK_STATUS, &status);
        if(status!=GL_TRUE) {
            char buff[1000];
            gl4es_glGetProgramInfoLog(fpe->prog, 1000, NULL, buff);
            printf("LIBGL: FPE Custom Program with Default Fragment link failed: %s\n", buff);
            return glprogram;
        }
        {
            khash_t(programlist) *programs = glstate->glsl->programs;
            khint_t k_program = kh_get(programlist, programs, fpe->prog);
            if (k_program != kh_end(programs))
                fpe->glprogram = kh_value(programs, k_program);
        }
        if(!fpe->glprogram) return glprogram;
        {
            khash_t(uniformlist) *father_uniforms = glprogram->uniform;
            khash_t(uniformlist) *uniforms = fpe->glprogram->uniform;
            uniform_t *m, *n;
            khint_t k;
            kh_foreach(uniforms, k, m,
                if(!m->builtin) {
                    n = findUniform(father_uniforms, m->name);
                    if(n) {
                        m->parent_offs = n->cache_offs;
                        m->parent_size = n->cache_size;
                    }
                }
            )
        }
    }
    return fpe->glprogram?fpe->glprogram:glprogram;
}

'''
a = "program_t* APIENTRY_GL4ES fpe_CustomShader_DefaultVertex(program_t* glprogram, fpe_state_t* state_vertex)\n{"
assert s.count(a) == 1, "anchor 1"
s = s.replace(a, fn + a)
b = "        } else if(!fpe_IsEmpty(&state))\n        {\n            // need to create a new program for that..."
assert s.count(b) == 1, "anchor 2"
s = s.replace(b, r'''        } else if(glprogram->default_fragment && glprogram->default_need) {   /* recomp patch 4 */
            fpe_state_t frag_state;
            fpe_ReleventState(&frag_state, glstate->fpe_state, 1);
            if(!glprogram->fpe_cache)
                glprogram->fpe_cache = fpe_NewCache();
            glprogram = fpe_CustomShader_DefaultFragment(glprogram, &frag_state);
            program = glprogram->id;
''' + b, 1)
open(p, "w").write(s)
# fog in a need-based (custom vertex) fragment stage only when GL_FOG is enabled in the passed state
p2 = src + "/src/gl/fpe_shader.c"; t = open(p2).read()
c = "    int fog = is_default?state->fog:need->need_fogcoord;\n"
assert t.count(c) == 1, "anchor 3"
t = t.replace(c, "    int fog = is_default?state->fog:(need->need_fogcoord && state->fog); /* recomp patch 4 */\n")
open(p2, "w").write(t)
print("gl4es patch 4: draw-time fragment stage for vertex-only programs")
