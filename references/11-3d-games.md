# 11. 3D games (GPU rendering): what run 4 proved, and how to repeat it

**Status (v0.7):** proven once, on Warzone 2100 4.3.3 (Debian bookworm amd64, static SDL 2.26.2, GLES3 backend,
1.94 M instructions + lifted libstdc++/libgcc_s). Labels reached: lifted, linked, functionally tested on ARM64 Linux
(G3-G6 oracle parity, Mesa llvmpipe frames), executed under emulated bionic from the APK (G7 4/4), and **device-run on
the S23** (Adreno 740, GLES 3.2: campaign and tutorial in 3D at the 60 FPS vsync cap, sound, touch). Runs 1-3 drew in
software. Items still unproven are marked *(unproven)*. Case data: 10 section E.

## 1. Choosing the 3D target (Phase 0 additions)
Inventory before committing (`readelf -d`, `readelf --dyn-syms`, `strings`; WZ: `scripts/stage_a_3d_audit.py`):
| Check | Prefer | Avoid or plan for |
|---|---|---|
| Graphics API | A GLES 2/3 backend selectable at run time (WZ `--gfxbackend=opengles`), or OpenGL 3.x via SDL2, or Vulkan via SDL2 | Raw GLX/X11 (emulate GLX on EGL), D3D-through-wrapper builds |
| Window/input layer | SDL2, ideally **statically linked with `SDL_DYNAMIC_API`** (s2b), or dynamic SDL2 | GLFW/X11 (no Android backend; write a shim) |
| Extension loading | Any count: the generated registry (s3) handles WZ's 435 GL + 28 EGL names | Loaders that call through pointers the decoder constant-folds (L32) - scan for them |
| JIT | `mprotect`/`mmap` with `PROT_EXEC`: none (WZ: QuickJS interpreter only, 0 PROT_EXEC) | A JIT (LuaJIT, V8): needs the interpreter for generated code; stop or disable it |
| Store/DRM | DRM-free Linux build | Steam API (`libsteam_api.so`: stub it), anti-cheat (stop) |
| Oracle | Headless mode + replay or autogame (WZ: `--headless --autogame --loadreplay`, `--saveandquit`), a debug hash log | Only live play |
| Size | < 10 M instructions, data < ~1.5 GB | Huge data (APK limits; owner copies data instead, 07 s12) |
| Licence of data | Data the owner may copy to their own phone | Anything that would have to be published |
WZ fit every "prefer" column; a game that does not will cost more than run 4's ~1.5 days to the first device build.

## 2. Process model: in-app `.so` (proven)
A GPU context needs the app's `Surface`, so the exec'd-process model (DF) is out. Rebase the images high
(`B = 0x2000000000`, further images at +0x100000000, IMPV 0x2300000000, thunks 0x2400000000), probe the window inside
the ART process (WZ device log: `ART_WINDOW_CHECK [0x2000000000,0x2500000000) FREE (2558 VMAs)`), and run the game as
`lib<game>.so` exporting only `SDL_main` under `SDLActivity` in a separate `:game` process (07 s12e). SDL's Android
backend creates the EGL context; the game's `SDL_GL_CreateContext` / `SDL_GL_SwapWindow` reach it via s2b/s3.

### 2b. Static SDL2 with a dynamic-API seam (proven, WZ)
Distribution builds of SDL2 keep `SDL_DYNAMIC_API` even when linked statically: `SDL_InitDynamicAPI` reads
`getenv("SDL_DYNAMIC_API")`, dlopens it and calls `SDL_DYNAPI_entry(1, table, size)`, which fills the whole jump
table (WZ: 835 slots). Prove it on the x86 original first (qemu-x86_64: a bogus path prints `SDL Dynamic API
Failure!`, a real libSDL2 path changes the logged "Linked SDL version"). Then:
- `gen_sdl_dynapi.py` generates the slot list from the **target** SDL's `SDL_dynapi_procs.h` (the table order is
  append-only across 2.x, so a newer native SDL fills an older game's table); per-slot ABI class GENERIC / CUSTOM
  (callbacks, varargs, GL proc lookup: hand wrappers) / RAW.
- The runtime provides `SDL_DYNAPI_entry` that writes x86-callable thunk addresses (`0x2400000000 + 16*slot`) into
  the lifted table; the resolver maps a thunk address to the native function + adapter.
- **Unset `SDL_DYNAMIC_API` after the table is filled** (R22): the native libSDL2 reads the same variable.
- Result: the static SDL's X11/Wayland/ALSA/Pulse/evdev code is lifted but never runs; 250+ X11/Wayland/DRM imports
  become auto-stubs. All windowing, input, audio and GL context work is native SDL 2.30.9 (Android) or the host's SDL.

## 3. GL/EGL entry points: generated registry + thunk window (proven)
`gen_gl_thunks.py` parses Khronos `gl.xml` + `egl.xml` (3,459 commands) into a table of name, return class and
parameter classes. `SDL_GL_GetProcAddress` / `eglGetProcAddress` are wrapped: they resolve the native pointer
(SDL, then `eglGetProcAddress`, then `dlsym`), store it in slot k and return `THUNK_GL_BASE + 16*k`
(`0x2401000000`). Names not in the registry get a dynamic slot (logged with `RECOMP_IMPTRACE=1`).
- ABI classes: **GENERIC** (<= 6 integer + <= 8 FP args: x86 rdi..r9 / xmm0-7 map positionally to x0..x5 / v0-7, so
  one shared adapter serves 3,435 commands), **STACK_MIX** (more args than registers with FP mixed in: x86 and AAPCS64
  order the stack differently -> generated per-function wrapper, 17), **CALLBACK** (`glDebugMessageCallback*`,
  `eglGetProcAddress`, blob cache: hand wrappers that keep the x86 callback VMA and install a native trampoline).
- Lock: GL calls go through the unlock thunk (lock released, R13/R19); `glGetError` keeps it. Not measured whether
  keep-lock for all GL calls is faster *(unproven)*; the device ran at the vsync cap either way.
- G3D-1 gate: every GL/EGL name in the binary's strings is in the registry (WZ 435/435 GL, 28/28 EGL; glX ignored).
- Spike first (proven worth it): a 2 MB static-SDL2 + GLES3 x86-64 test program (`tests/spike/spike_tri.c`) lifted
  through the whole chain gave bit-identical frame hashes x86 vs lifted vs native in hours, before the 1.9 M-insn game.

## 4. GLES on the phone
- Pick the game's own GLES backend when it has one: WZ's GLES3 path ran unchanged on Adreno 740 (all 40 shaders
  compiled, WZ's own `--gfxdebug` per-call checks reported no GL error). No GL->GLES translation, no shader rewriting.
- Desktop-GL-only games still need translation (gl4es for GL 1.x/2.x; shader `#version 330` -> `300 es` rewriting in a
  `glShaderSource` wrapper for GL 3.3 core) *(unproven)*. Vulkan structs are LP64-identical; callbacks need the
  CALLBACK class *(unproven)*.
- Before blaming the GPU for a black scene, check the camera and input (A31): WZ's "black 3D" on the device was a
  phantom cursor edge-scrolling the camera off the map, not a renderer defect. A precision hypothesis (mediump) was
  ruled out by reading the binary's shader prelude (`precision highp float` injected). Ship a diagnostics switch for
  the game's own GL debug flags (WZ `--gfxdebug --debug=3d`: granted depth/stencil bits, renderer, limits).
- Log `GL_RENDERER`/`GL_VERSION` and the granted surface format in every build (WZ: `Adreno (TM) 740`, `OpenGL ES
  3.2 V@0676.79.1`, depth 24, stencil 8).

## 5. Verification for 3D (gates in 04)
- **G3D-1 import inventory**: s3 (WZ PASS).
- **G3D-2 API-call oracle (host)**: apitrace of the x86 original under qemu-x86_64 on Mesa llvmpipe (`egltrace.so`
  `LD_PRELOAD`; WZ 437,695 calls, 14/14 compiles, 7/7 links). The ARM64 side needs an ARM64 apitrace build (OL9 had
  none) -> WZ compared shader load order (38/38 identical) and GL error counts instead: partial.
- **G3D-3 frames (host)**: both sides offscreen on llvmpipe (`SDL_VIDEODRIVER=offscreen EGL_PLATFORM=surfaceless
  GALLIUM_DRIVER=llvmpipe`), frames dumped by a pre-swap `glReadPixels` hook in the SDL swap wrapper
  (`RECOMP_GL_DUMP_DIR`, `RECOMP_GL_QUIT_AFTER`). Compare with a stated tolerance: different Mesa versions and wall-
  clock animation differ (WZ title frame PSNR 31 dB / 96.4% exact; first 3D frame matching silhouettes). The x86 side
  needs a cursor: offscreen SDL has none and WZ is fatal without one -> `RECOMP_DUMMY_CURSOR=1` / an x86 preload.
- **The CPU oracles still carry the weight**: WZ's lockstep simulation logs `DataHash` lines; G4 52/52, G6 replay
  47/47 + exact end-state table proved the lifted game logic; frames only proved the render path.
- **G3D-4 device**: owner screenshots + log; FPS from the game's own counter. Note the cap: with vsync on, "60 FPS"
  is the display rate, not headroom (G10 below).
- Offscreen llvmpipe never had mouse focus, so it could not show A31; the emulated rig never runs SDL's Java, so it
  could not show A30. Both are device-only classes now with static gates or defaults (06).

## 6. CPU side of 3D
- SIMD: WZ needed 7 new intrinsics (BMI2 `shlx/shrx` with operand order checked against a real site, `pminub/pmaxub`,
  `cmpltss`); `gen_intrinsics.py --canon --strict` across all chunks (187 canonical forms, 0 gaps).
- `-O1` everywhere from the first build (WZ: no `-O0` build was ever made).
- C++ exceptions are on normal paths in modern C++ games (WZ: `std::stoi` throws on `"scavengers": "true"` in a
  stock skirmish file) -> the exception design in 03 s5 is required, not optional (proven: `pass_eh.py`).
- Threads: WZ's 3,756 `lock` instructions and pthread/`std::thread`/semaphore/rwlock use ran under the fair ticket
  lock with no spin-wait found (one `pause`, in the bypassed static SDL).

## 7. Input, audio, display for 3D on a phone
- Derive touch gestures from the game's own mouse code (08 s3, RTS mapping device-run on WZ). Park the virtual
  cursor in the view centre (A31). Add a Bluetooth gamepad path if the game supports controllers *(unproven)*.
- Audio: OpenAL games -> openal-soft for bionic with the OpenSL backend forced (A26); WZ sound device-run.
- Display rate: request the panel's fastest mode (`WindowManager.LayoutParams.preferredDisplayModeId`) so vsync caps at
  120 Hz instead of 60 (device-run, WZ: steady 120 FPS on the S23, at 2x game speed with fast camera moves, **with power
  saving off**; with Samsung power saving on, the panel stays at 60 Hz whatever the app asks - T23). Ask the owner about
  power saving first. A steady 120 is still the cap: it shows the frame time stays under 8.3 ms in that scene, not
  the headroom. Uncapped FPS needs a verified VSync-off run *(unproven)*.
- Campaign videos/cutscenes: check which data packages the distribution splits them into (Debian WZ: `sequences.wz` is
  not in `warzone2100-data`); say so up front instead of letting the owner discover the gap.

## 8. Time budget (calibrated by run 4)
Phase 0 (fetch, Stage A, seam proof, oracles): ~1 h. Spike (generators + lifted triangle + hosted .so + APK gates):
~1 h. Full lift of 3 images (8 chunks, -O1): ~4.5 h wall on 2 cores. Runtime shims + exceptions to 4/4 Linux parity:
~1.5 h. llvmpipe frames: ~15 min. Bionic libs + APK + G7: ~1 h (after a session restart). Device rounds: 6 builds in
~3 h of owner time (crash diagnostics, JNI gap, phantom cursor twice). The device rounds are where to save next time:
ship A29's crash path, A30's JNI gate and A31's cursor park in build 1.
