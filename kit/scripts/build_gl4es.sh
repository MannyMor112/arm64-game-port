#!/usr/bin/env bash
# Build gl4es 1.1.6 (desktop GL 1.x/2.x -> GLES2) as a shared library, explicit init (NO_INIT_CONSTRUCTOR).
# Usage: build_gl4es.sh host|android   -> build/gl4es-<target>/libgl4es.so
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
T=${1:-host}
SRC="$ROOT/build/third_party/gl4es-1.1.6"
OUT="$ROOT/build/gl4es-$T"; mkdir -p "$OUT/obj"
# Patch (gl4es 1.1.6 bug): fpe_FragmentShader / fpe_CustomFragmentShader strcpy into the static buffer `shad`, which
# only fpe_VertexShader allocates -> NULL write when a program has a custom vertex shader but fixed-function fragment
# (Alien Arena "VertexOnly_*" programs). Allocate before first use. Idempotent.
python3 - "$SRC/src/gl/fpe_shader.c" <<'PYP'
import sys
p = sys.argv[1]; s = open(p).read()
old = "    strcpy(shad, fpeshader_signature);"
new = "    if(!shad_cap) shad_cap = 1024; /* recomp patch */\n    if(!shad) shad = (char*)malloc(shad_cap);\n    strcpy(shad, fpeshader_signature);"
if "/* recomp patch */" not in s:
    n = s.count(old); s = s.replace(old, new); open(p, "w").write(s); print(f"gl4es patch: fpe_shader.c {n} site(s)")
# Patch 2 (gl4es 1.1.6 link failure on strict GLES drivers): a program with a custom vertex shader gets a generated
# fragment shader (fpe_FragmentShader(need)) that reads varyings Color / SecColor / FogSrc, but shaderconv renames the
# custom shader's gl_FrontColor / gl_FrontSecondaryColor / gl_FogFragCoord to _gl4es_FrontColor / ... -> "fragment
# shader input `Color' has no matching output". Map the names when need != NULL (custom vertex shader).
s = open(p).read()
if "/* recomp patch 2b */" not in s:
    reps = [
      ('    ShadAppend("varying vec4 Color;\\n");\n    headers++;\n    if(twosided) {',
       '    if(need) { /* recomp patch 2b */\n        if(need->need_color) ShadAppend("#define Color gl_Color\\n");\n        else ShadAppend("#define Color vec4(1.0)\\n");\n    } else\n    ShadAppend("varying vec4 Color;\\n");\n    headers++;\n    if(twosided) {'),
      ('    if(light_separate || secondary) {\n        ShadAppend("varying vec4 SecColor;\\n");',
       '    if(light_separate || secondary) {\n        if(need) ShadAppend("#define SecColor gl_SecondaryColor\\n"); else /* recomp patch 2 */\n        ShadAppend("varying vec4 SecColor;\\n");'),
      ('            default: sprintf(buff, "varying %s float FogSrc;\\n", fogp);\n        }\n        ShadAppend(buff);',
       '            default: sprintf(buff, "varying %s float FogSrc;\\n", fogp);\n        }\n        if(need) strcpy(buff, "#define FogSrc gl_FogFragCoord\\n"); /* recomp patch 2 */\n        ShadAppend(buff);'),
    ]
    for a, b in reps:
        c = s.count(a); assert c == 1, ("patch 2 anchor count", c, a[:60]); s = s.replace(a, b)
    open(p, "w").write(s); print("gl4es patch 2: fpe_FragmentShader varying names for custom vertex shaders")
# Patch 3: the link-time fragment shader generated for a program without one (fpe_FragmentShader(need, NULL)) uses an
# all-zero default state, i.e. fog mode GL_EXP; desktop GL applies the CURRENT fog mode at draw time. Alien Arena only
# ever uses GL_LINEAR fog (R_SetupFog), and with its density 0.128 EXP fog saturates within ~30 units (grey walls).
s = open(p).read()
if "/* recomp patch 3 */" not in s:
    a = "    fpe_state_t default_state = {0};\n    int is_default = !need;\n    if(!state) state = &default_state;"
    c = s.count(a); assert c == 1, ("patch 3 anchor", c)
    s = s.replace(a, "    fpe_state_t default_state = {0};\n    default_state.fogmode = FPE_FOG_LINEAR; /* recomp patch 3 */\n    int is_default = !need;\n    if(!state) state = &default_state;")
    open(p, "w").write(s); print("gl4es patch 3: link-time default fragment shader fog mode = LINEAR")
PYP
python3 "$ROOT/scripts/gl4es_patch4.py" "$SRC"
python3 "$ROOT/scripts/gl4es_patch5.py" "$SRC"
python3 "$ROOT/scripts/gl4es_patch6.py" "$SRC"
python3 "$ROOT/scripts/gl4es_patch8.py" "$SRC"
python3 "$ROOT/scripts/gl4es_patch7.py" "$SRC"
python3 "$ROOT/scripts/gl4es_patch9.py" "$SRC"
python3 "$ROOT/scripts/gl4es_patch10.py" "$SRC"
python3 "$ROOT/scripts/gl4es_patch11.py" "$SRC"
FILES=$(sed -n '/LOCAL_SRC_FILES/,/^$/p' "$SRC/Android.mk" | grep -oE 'src/[^ ]+\.c')
DEFS="-DNOX11 -DEGL_NO_X11 -DNO_GBM -DDEFAULT_ES=2 -DNO_INIT_CONSTRUCTOR"
CF="-O2 -g -fPIC -std=gnu99 -funwind-tables -fvisibility=hidden -Wno-typedef-redefinition -Wno-dangling-else -w -I$SRC/include"
if [ "$T" = android ]; then
  source "$ROOT/android/ndk_env.sh"
  # stdio logging (not logcat): the app redirects stdout/stderr to files/aa.log, the only log the owner can share
  CC="$ACC"; CF="$CF -DANDROID"; LIBS="-llog -ldl -lm"; LDX="$ALD"
else
  CC=clang-14; LIBS="-ldl -lm"
fi
OBJS=()
for f in $FILES; do o="$OUT/obj/$(echo $f | tr / _).o"; OBJS+=("$o")
  [ "$o" -nt "$SRC/$f" ] || $CC $CF $DEFS -c "$SRC/$f" -o "$o" & 
  while [ "$(jobs -r | wc -l)" -ge 2 ]; do sleep 0.2; done
done; wait
$CC -shared -o "$OUT/libgl4es.so" "${OBJS[@]}" ${LDX:-} -Wl,-soname,libgl4es.so $LIBS
echo "built $OUT/libgl4es.so ($(stat -c %s "$OUT/libgl4es.so") B)"; nm -D --defined-only "$OUT/libgl4es.so" | grep -cE ' T '
