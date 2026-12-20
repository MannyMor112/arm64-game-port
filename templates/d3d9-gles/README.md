# D3D9 shader bytecode to GLSL ES 3.00 (reusable)

From Serious Sam 2 (run 6). It is standalone C with no GL calls and no Win32 model. Copy it into a new D3D9 port
and keep the conventions in `d3d9_glsl.h`. That header is the contract with your GLES device backend.

| File | Purpose |
|---|---|
| `d3d9_glsl.h/.c` | `d3d9_shader_scan()` reads version, declarations and samplers. `d3d9_glsl()` emits a complete GLSL ES 3.00 stage. It covers vs_1_1-3_0, ps_1_1-3_0 (ps_1_x tex/texcoord, ps_1_4 phases, texld/texldp/texldb/texldl/texldd), modifiers, relative addressing and loops. It is not done for: CALL/LABEL subroutines and the texbem family (it fails with `info->error` and never emits a wrong shader). |
| `glsl_exec.c` | Synthetic execution checks with a headless EGL context. Covers arithmetic, def constants, ps_1_1 modifiers, ps_2_0 texld, image orientation (top/bottom rows), alpha test and vs_1_x `expp`. Add a case for every translator bug you fix. |
| `glsl_corpus.c` | Translates and compiles every dumped shader file (raw DWORD tokens). Have the device dump each shader at create time, then run this over the dump. |

Build and run on any Linux with Mesa (llvmpipe is enough):

```
clang -O1 -Wall -Wextra -Werror glsl_exec.c d3d9_glsl.c -lEGL -lGLESv2 -lm -o glsl_exec && ./glsl_exec
clang -O1 -Wall -Wextra -Werror glsl_corpus.c d3d9_glsl.c -lEGL -lGLESv2 -o glsl_corpus && ./glsl_corpus dump/*.bin
```

Proven level: functionally tested on ARM64 Linux (llvmpipe). All 310 shaders from Serious Sam 2 compile. Gameplay
frames match the software reference device in the intro (mean difference at most 2/255) and render the level
correctly in gameplay. No physical GPU result yet.

The device backend (EGL/FBO, render-state mapping, client arrays from guest memory, render targets,
per-draw capture) is too tied to its guest object layout to copy as is. Read it as the reference implementation:
`PortingExperiment/projects/serious-sam-2/src/d3d9_gles.inc`. Reference 12 section 4 has the design and the traps.
