# 11. 3D games (GPU rendering): what run 4 proved, and how to repeat it

**Status (v0.7):** proven once, on Warzone 2100 4.3.3 (Debian bookworm amd64, static SDL 2.26.2, GLES3 backend,
1.94 M instructions + lifted libstdc++/libgcc_s). Labels reached: lifted, linked, functionally tested on ARM64 Linux
(G3-G6 oracle parity, Mesa llvmpipe frames), executed under emulated bionic from the APK (G7 4/4), and **device-run on
the S23** (Adreno 740, GLES 3.2: campaign and tutorial in 3D at the 60 FPS vsync cap, sound, touch). Runs 1-3 drew in
software. Items still unproven are marked *(unproven)*. Case data: 10 section E.
**Desktop GL and raw X11 (v0.13):** device-run with Alien Arena (run 5): s10.

## 1. Choosing the 3D target (Phase 0 additions)
Inventory before committing (`readelf -d`, `readelf --dyn-syms`, `strings`; WZ: `scripts/stage_a_3d_audit.py`):
| Check | Prefer | Avoid or plan for |
|---|---|---|
| Graphics API | A GLES 2/3 backend selectable at run time (WZ `--gfxbackend=opengles`), or OpenGL 3.x via SDL2, or Vulkan via SDL2 | D3D-through-wrapper builds. Raw X11/GLX with GL 1.x/2.x costs more but is proven (s10) |
| Window/input layer | SDL2, ideally **statically linked with `SDL_DYNAMIC_API`** (s2b), or dynamic SDL2 | GLFW *(unproven)*; raw X11: use the seam in s10 |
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
- Desktop GL 1.x/2.x: gl4es with patches, device-run (s10). GL 3.3 core still needs translation (shader `#version 330` -> `300 es` rewriting in a
  `glShaderSource` wrapper) *(unproven)*. Vulkan: 16.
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

## 9. Rendering-symptom router (GLES on a phone GPU) *(unproven: not yet used in a run)*
Adapted from Apple's `debugging-rendering-issues` and `translating-to-metal4-api/references/tbdr-architecture.md`
(`apple/game-porting-toolkit`, Apache-2.0). Their Metal-specific causes are replaced here with the GLES/EGL
equivalents. Adreno and Mali are tile-based GPUs like Apple's (binning/tiling, on-chip tile memory), so the TBDR
lessons apply. Use this table *after* s4's rule: ask the owner what they saw over time, and rule out camera/input (A31)
before you form a renderer theory. Then read the game's own GL debug output (WZ `--gfxdebug`).

Before you trust any row, find out what the device actually gave you. Log `GL_RENDERER`/`GL_VERSION`, the granted
EGL config (R/G/B/A, depth, stencil bits), and the `glGetError` count per frame. Compare them with the llvmpipe run (G3D-3).

| Symptom (device) | Likely cause | First check / fix |
|---|---|---|
| Clear colour only, no geometry | Viewport 0x0 or stale (set before the Android surface had its size), culling/winding, depth compare vs clear value | Force a magenta clear: if you see magenta, nothing drew (a draw problem, not a pass problem). Then `glDisable(GL_CULL_FACE)` and depth test off, one at a time |
| Garbage or flicker in parts of the frame, worse on some frames | Game assumes the back buffer is preserved after swap (desktop habit). Android EGL swap is `EGL_BUFFER_DESTROYED`, and tiles load undefined contents | Check whether the game clears each frame or redraws only dirty regions. Add a full `glClear` at frame start, or request `EGL_SWAP_BEHAVIOR_PRESERVED_BIT` (slow) |
| Window see-through / dark halos / UI looks faded over the launcher | EGL config with alpha, and the game writes alpha < 1. Android composites the surface as premultiplied alpha | Request alpha 0 (`SDL_GL_ALPHA_SIZE 0`) or mask alpha writes on the final pass. Log the granted config |
| Colours washed out or too dark vs x86 frames | sRGB: `GL_FRAMEBUFFER_SRGB` does not exist in core GLES (invalid enum, silently ignored without debug). Default framebuffer sRGB-ness comes from `EGL_GL_COLORSPACE_KHR`. Double encode = sRGB surface + shader `pow(c, 1/2.2)` | Count `GL_INVALID_ENUM` per call site. Decide where encoding happens and do it once |
| Wrong colours / swapped red-blue textures | BGRA upload (`GL_BGRA` needs `EXT_texture_format_BGRA8888`), or desktop-only formats (`GL_RGB8` as `format`, `GL_UNSIGNED_INT_8_8_8_8_REV`) | `glGetError` after `glTexImage2D`. Swizzle in the wrapper or in the shader |
| Textures black, shapes right | Incomplete texture: mipmapped min-filter without mips, GLES2 non-power-of-two + `GL_REPEAT`/mipmaps, float texture filtering without `OES_texture_float_linear` | Check completeness rules for the GLES version actually granted. Set `GL_TEXTURE_MIN_FILTER` explicitly |
| Z-fighting / wrong depth order on device only | Fewer depth bits granted than on desktop (16 vs 24). Depth-bias units differ between 16/24-bit depth | Log the granted depth bits. Request 24 (`SDL_GL_DEPTH_SIZE`), rescale `glPolygonOffset` if bits changed |
| Banding / clamped highlights | Render target format downgraded: float/half-float colour buffers need `EXT_color_buffer_(half_)float` | `glCheckFramebufferStatus` on every FBO the game creates. Log incomplete ones |
| Upside-down frame dumps only | `glReadPixels` is bottom-up: the dump, not the game, is flipped | Flip in `ppm2png.py`/the hook, once. Never flip in both the projection and the viewport |
| Shader looks right on llvmpipe, wrong on Adreno | Precision (`mediump`) or driver-specific GLSL ES strictness | Read the compiled shader's prelude in the binary (WZ injected `highp`). Check the compile/link logs on device |
| Runs at full rate on llvmpipe, slow on the phone, GPU-bound | Tiler cost model: each FBO switch stores and reloads attachments. `glReadPixels`/`glFinish` stall the pipeline | Turn the frame-dump hook (`RECOMP_GL_DUMP_DIR`) off for every device and G10 run. Count FBO binds per frame. Clear or `glInvalidateFramebuffer` depth/stencil you do not need after a pass |

If no row fits, eliminate in three tiers, one tier at a time:
1. **Instant** - frame presented (swap called and returning), draws issued (call count > 0), clear colour test, viewport
   and scissor, culling/winding, colour mask.
2. **State** - FBO completeness, depth/stencil state and granted bits, blend (premultiplied vs straight), sRGB, texture
   formats, program link status, uniform locations (-1 = silently ignored), buffer-orphaning races.
3. **Data** - texture completeness and contents, UV origin, vertex attribute formats/strides, uniform values (compare
   the x86 apitrace when you have one, G3D-2), render-to-texture order.

Note for the lifted path: a wrong-but-valid GL call is just as likely to come from a lifter or ABI bug (06 R-classes:
a float argument passed in the wrong register, STACK_MIX order) as from the GL port. If the x86 original under
qemu-x86_64 on llvmpipe renders correctly and the lifted build does not, diff the call stream (G3D-2) before you
apply any row above.

## 10. Raw X11/GLX + desktop GL 1.x/2.x (run 5, Alien Arena: device-run)
**Window and input.** Implement the imported Xlib, XF86VidMode and GLX functions on native SDL2 (`kit/src/aa_x11.c`; 44 functions here). Use the real LP64 Xlib structs from
vendored headers. `XWarpPointer` must queue a `MotionNotify`, or mouse look drifts. The grab state tells the touch layer "game" or "menu".

**Loading GL and AL.** The game calls `dlopen("libGL.so.1")` and `dlsym`. Return a virtual handle and thunk slots (`kit/src/gl_thunks.c`), and see R35.

**GL to GLES2.** gl4es 1.1.6 with 11 patches (`kit/scripts/build_gl4es.sh`, `gl4es_patch4.py` to `gl4es_patch11.py`; 1-3 are in the build script). Unpatched, it failed this game in these ways:
| Patch | Fault without it |
|---|---|
| 1-4 | NULL shader buffer; varying names; fog mode fixed at link; vertex-only programs get a fragment stage at link |
| 5 | fixed-function texture state not refreshed while a program is bound: untextured surfaces |
| 6, 11 | `GL_TEXTURE_MAX_LEVEL` ignored; `glGenerateMipmap` on a framebuffer texture during the first blit: one black square at the first explosion |
| 7-10 | copies and blits from the default framebuffer: wrong size, RGBA from RGBX, filters, wrong unit restored. Bloom and distortion were broken |

Start it after the SDL context and bind again (A36).

**Shaders.** Rewrite the binary's GLSL 1.20 text in the `glShaderSource` wrapper, as exact string replacements with logged counts: `mat3x4` to `vec4[]`, shadow samplers to the game's own fallback,
int to float, `ftransform ()`. Gate: 0 shader errors, and every rewrite count above 0.

**Phone settings.** Fonts that scale with the render height become tiny: the launcher offers a UI size that sets the game's own font options. Keep overlay buttons away from the menu's content. Offer look
speed outside the game, because the in-game slider may not be reachable. Then A41 and A42.

**Finding a render fault** (the "grey patches" cost 1.5 h, the largest item of the run):
1. Run the *lifted* binary on desktop GL (`RECOMP_DESKTOP_GL`). Correct there: the fault is in the GL translation, not in the lift.
2. Probe one bad pixel after every draw. Report the draw that changes it, with x86 call site, program and framebuffer.
3. For an effect caused by a weapon or a hit: use cheats and console commands through the scripted input, dump the frames, scan them for black areas or a colour.
4. Random spawn points defeat screenshot comparison: count pixels of a known colour, or find a fixed view.
5. When the owner says an effect "does not make sense", read what the original draws before calling it a fault or a feature. In run 5 it was both: correct, and unusable on a phone (A42).
