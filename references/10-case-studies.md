# 10. Case studies (facts to calibrate the next run)

## A. OpenTTD 15.3 linux-generic-amd64 -> Android arm64 (Galaxy S23)
**Target**: official tarball `cdn.openttd.org/openttd-releases/15.3/openttd-15.3-linux-generic-amd64.tar.xz`,
SHA-256 `f49eb25d61b00f8f4d332fee02b530ad75552d1efb8f2bb01e7ca5e6540fe059`; binary SHA-256
`276d5b698a6b706154f3af588f6f885b3aebe518f4ecc8f869abf71383b1904c`. ET_EXEC non-PIE, stripped (but `.dynsym` has
28,424 named functions), entry 0x7b2cf0, 59 MB file, 18.57 MB `.text`. NEEDED: libpthread, libfluidsynth.so.3,
libdl, libstdc++, libm, libgcc_s, libc. 540 imported functions + 14 objects; `.rela.plt` 521, `.rela.dyn` 139.
Statically linked: SDL2 (x11/wayland/offscreen/dummy video), OpenSSL, ICU 74, liblzma, curl, fmt 11.
Assets: OpenGFX 7.1, bundled NoSound/NoMusic sets, `openttd.grf`, `opntitle.dat`, fonts, `lang/*.lng`.

**Scale numbers**
| Item | Count |
|---|---|
| Functions (FDE map) | 53,175 |
| Chunks / defines after lift | 52 / 76,927 |
| Indirect calls / jumps dropped by RetDec | 16,752 / 4,849 |
| Instructions in the insn map | 4,439,557 |
| Jump-table trampolines (ijt) | 2,300-2,828 |
| `__asm_*` intrinsic symbols / hand-written impls | 892 / 312 |
| Resolver table entries | ~79,000 |
| Data image | 40.3 MB at 0x188f000 (13 sections) |
| Linked ARM binary (Linux, -O0 mostly) | ~340 MB |
| Final compressed IR in repo | `ir/*.ll.xz`, ~385 MB repo total |

**Timeline** (agent wall clock, one agent with a human relaying device logs)
| When | Milestone |
|---|---|
| 11-25 morning | host inventory, Stage A, dfrotz pilot started |
| 11-25 ~08:36 | pilot transcripts byte-identical; then save/restore identical |
| 11-25 10:00-12:30 | chunked lift, decoder relift, passes A-C, ijt |
| 11-25 14:20 | first full link; then crash series 1-13 |
| 11-26 04:19 | `-h` byte-identical (after crash 21) |
| 11-26 10:07 | `-h` gate re-passed on the clean regenerated chain |
| 11-27 05:25 | debug-log differential 204/204 |
| 11-27 ~19:00 | savegame parity (1 tick), later 1/30/500/3000 (Addendum 39) |
| 11-28 | Android: bionic rig, 6 bionic crash classes, first device headless run |
| 11-29 | video hang root cause (L21), frames + touch on device, profiler, watchdog |
About 4.5 days to a device-run interactive build. Roughly half the time went to estack/stack-discipline classes
(L1-L6) and to recovering from fixer-script incidents (T1-T3).

**Crash sequence (Linux, qemu)**: 1 lifted `_start`/main collision; 2 movq store NULL; 3 TLS arena uninitialized;
4 pthread_once native callback; 5 once-proxy estack; 6 cvt thunk arity; 7/12/15 estack imbalance family;
8 private register banks; 9 raw indirect calls; 10 adapter pop; 11 fs/gs absolute; 13 dropped jcc; 14 dynamic-data
interposition; 16 atexit VMAs; 17 O_* flags; 18 store address; 19 COPY relocs; 20 locale facet id; 21 movq stores
no-op; 22 pthread_once (OpenSSL); 23 qsort comparator; 24 thread start; 25 pthread layout. Then Addenda 18-36:
gap stubs, native thunks, sret, interp stub calls, shadow labels, PIC tables, tail-jmp shift, jcc-tail, ijt raw calls,
regex dfs, GetRailFoundation, ofstream layout, sort corruption, dropped jcc in fragments, SSE runtime bugs.

**Deliberate deviations (must stay documented)**
- `IniFile::SaveToDisk` replaced by a native shim walking the x86 object (output verified identical).
- Functions forced to the interpreter: regex `_M_dfs` (icase), `GetRailFoundation` (0xd599f0), `WindowDesc::SaveToConfig`
  and its sort (0xf0a8b0, 0xf0ad00).
- Worker thread bodies skipped; save thread inline; video `no_threads`.
- Signal handlers dropped (OpenTTD's crash handler not installed).
- `_exit` after main on Android (static destructors skipped).
- C++ throws that need a catch abort.
- 11 AVX-512 `vpbroadcastq` merge-masked store sites and 183 `__asm_movups.79` sites left unrepaired (never hit).

**Open issues at v0.2**
- Options menu crashes on device only (`NOT_REACHED` gfx_layout.cpp:86: a string with NUL/newline reaches the text
  layouter). Works in qemu.
- No audio; pinch zoom missing; pan/zoom lag attribution unproven; nothing benchmarked; no FEX comparison.
- CI gates not re-run green after the artifact-quota outage.
- `x86_pthread_create` raw VMA; `movd xmm->r32` sign-extension suspicion; PIC jump tables rely on the interpreter.

## B. dfrotz 2.55 (pilot)
Ubuntu jammy `.deb` binary (PIE, stripped, 111 KB code, libc only) failed: RetDec left 26 unresolvable jump-table holes.
Rebuilt from source with `-O1 -fno-jump-tables`, unstripped; then lifted (RetDec structured IR), patched with 33 repair
groups (`scripts/patch_ll.py`, families P-A..P-F), linked statically for aarch64. Results under qemu: Zork I scripts 1-6
transcripts and Quetzal save files byte-identical to native; 2729/2729 Z-machine fetch rows identical in a trace
comparison. Lessons carried over: in-binary trace hooks beat gdb (LLVM clones loops, breakpoints go blind); a SIGSEGV
handler dumping regs + stack nails corruption; every repair family needs a whole-file scanner.

## C. Chocolate Doom 3.1.1 (Debian amd64 `.deb` -> ARM64 Linux -> in-app on the Galaxy S23)
**Target**: Debian `chocolate-doom_3.1.1-1_amd64.deb` (`/usr/games/chocolate-doom`, SHA-256
`8c48e65b0906e5f38def2edde3c4b216e0bda4f88589ce64cdc55f69ba6f7486`). PIE (`ET_DYN`), stripped, BIND_NOW, CET (`endbr64`),
plain C, dynamically linked (`libSDL2-2.0.so.0`, `libSDL2_mixer-2.0.so.0`, `libSDL2_net-2.0.so.0`, `libpng16.so.16`,
`libsamplerate.so.0`, `libc.so.6`). Image ~1.6 MB rebased directly at `B = 0x2000000000`. Assets: Freedoom 0.13.0.

**Scale & results (Phases 0–4 complete, 2026-11-30)**
- Single `mini_lifter` run: 1,457 defines across 4 modules (`ir/mod0..3.ll.xz`, 2.2 MB total), 92/92 decoder pieces + 11
  `.cold` fragments merged, 26/26 PIC jump tables (568/568 entries) native LLVM `switch` (L12 solved), 79 canonical SSE/string
  intrinsics (327,700/327,700 x86 differential vectors PASS), 202 `idiv` sites fixed (L25).
- Static gates: `check_dup_defs.py` 0 duplicates (1,457 IR defines, 2,204 linked strong globals; no `--allow-multiple-definition`),
  `check_estack.py` 0 imbalances (1,432 OK, 25 noreturn/trap), `fuzz_negof_scan.py` 117 `neg` / 0 OF readers.
- Differential parity (native ARM64 Linux, both `-O0` and `-O1`): **39/39 non-XFAIL PASS, 2/2 documented R13 XFAIL**
  (`g5_subst_fd1/2` OPL audio-thread callback refused; covered by `g5_substmidi_fd1/2`), **0 FAIL, 0 XPASS** — including
  8 multi-tic per-demo sync save cases, 25 G6 cases, and 2 frame-hash cases (`gf_frames_fd1_3`: 6,081/6,081 frames
  bit-identical; `gf_frames_fd2_1`: 2,701/2,703 bit-identical, 2 in native A5 allowlist).
- Function-level differential fuzzing (`fuzz_fn.py`): 42/42 priority functions (12,600 vectors) + 304 leaf functions
  (60,800 vectors) = 0 semantic FAILs (only 2 deliberate `in`/`out` port I/O stubs + 1 `.cold` SKIP).
- After Phase 4 (2026-11-30): lifted-code lock (R13) turned the 2 XFAILs into PASS -> **41/41**; A/B cost none
  measurable (317 vs 317-318 fps, `g6_demo_fd2_1`, Neoverse-N1).

**Phases 5-6 (2026-11-30 .. 2026-12-03)**
- G7 (CI, qemu-aarch64 + Android 14 root): **3/3 PASS** after seven one-change rounds, each a packaging/rig issue, none a
  lifting bug: invalid workflow YAML (T10) -> `.so` exports (R3) -> linker warning filter -> `libicu` missing from the
  root (A19) -> `SDL_SetMainReady` (A16) -> no dummy video driver (A17) -> GLES renderer crash (A18).
- G8 (S23, Android 17, exec'd PIE): `-version` rc 0; DEMO1 timedemo rc 255, 2664 gametics (same as Linux), 32.97 fps
  (single cold run; not a benchmark). ART-process probe: `[B, B + 2 MB)` free.
- G9 partial (S23, owner's report): the game **plays in-app** - `libchocolate-doom.so` loaded by `InAppActivity extends
  SDLActivity`, real SDL video, "ran great"; touch controls poor (touch = mouse). `:inapp` `-version` probe ran inside
  ART, then SIGABRT at libc `exit()` (A13, fixed with `_exit`, verified on the host, not yet on the device).
- Not done: audio on the device (mixer libs not bundled), on-screen controls, a device benchmark.

**Timeline**: Phases 0-4 2026-11-29..30; lock + G7 + G8 2026-11-30..12-01; in-app G9 2026-12-03.

## D. Dwarf Fortress Classic 53.17 (bay12games.com Linux tarball -> ARM64 Linux -> Android APK, played on the S23)
**Target**: `df_53_17_linux.tar.bz2` (free Classic edition; all rights retained by Tarn Adams: never redistributed).
`dwarfort` ET_EXEC 34.3 MB (6.59 M insns, 25,624 FDEs, 2,571 PIC jump tables, 2,315 `lock`, 18 x87, 7,479 FDEs with
LSDA) + `libg_src_lib.so` PIE 1.5 MB (SDL2 renderer, Lua, input). C++ GLIBCXX_3.4.30, FMOD 2.x (`libfmod`,
`libfmodstudio`), SDL2 + SDL2_image, no OpenGL. Two threads run game code (simulation `call_loop`, main/render).

**What was built (2026-12-04 .. 12-07)**
- 4 images lifted: dwarfort in 21 chunks (union-find of 1,806 cold/parent pairs), libg_src_lib.so, x86 libstdc++
  6.0.30, libgcc_s; ~6.9 M insns total; 24 objects, 1.40 GB at `-O0`; one 457.6 MB PIE; 0 undefined, 0 duplicates.
- Runtime: static pre-link (`gen_link.py`), lock + per-thread TLS window swap, TP-based TLS, 77/77 FMOD imports on
  SDL2_mixer (Studio song events -> the two shipped .ogg files; Classic ships no banks), x87 as double, canned cpuid,
  `df_io.c` (frame dump/shm, scripted/FIFO input, focus, deferred key-up).
- Results: G0/G1/G2 PASS; worldgen within the x86 band; interactive title -> world creation -> embark -> fortress
  running (executed, headless); Android 14 bionic run natively via linker64 (worldgen in band, app-path emulation:
  249 frames, audio FIFO RMS up to 1,073, touch-equivalent input); debug APK 140.9 MB. NOT device-run.
- Open: fortress calendar did not advance in an 85 s run (to verify); `-O0` size; ~113 estack audit warnings
  believed false positives; longjmp/exceptions unimplemented; no bit-exact oracle.
- Biggest time sinks: non-streaming Stage A (32 h lost, T12); per-chunk pass bring-up; headless input timing (R16).

**Device phase (2026-12-07 .. 12-08, owner's Galaxy S23, Android 17, builds 2-8; device-run)**
- Build 1: fatal at start, image dir from a build-host default (A24, T15). Build 2: title, world creation, tutorial;
  no sound, `[ ]` dead, slow camera. Build 4: side-column buttons, window sized to the game area (984x600, 123x50 grid).
- Build 5 (`-O1`): loads much faster; "zoom does nothing" = render thread starved by the lock (R19) + DF's own
  minimum grid 114x46. Build 6: fair ticket lock + keep-lock leaf imports (~22k -> ~145k RenderCopy/s headless),
  errno fix (R20), Classic theme pre-hook for fortress music (R21, emulated only).
- Build 6 crashed entering Adventurer (missing Steam-only .ogg -> SDL asset fallback via JNI, A22 correction);
  build 7 fixed it (device-run: character creation and play). Build 8: Map/Walk 3x3 pad; owner walked the adventurer.
- Owner-reported FPS counter: "35 (6)" in fortress on build 2; "129 (43)" in adventure mode on build 8.
- Still open: fortress music on the device, C++ exceptions, `[` zoom-in room at this window size, no bit-exact oracle.

## E. Warzone 2100 4.3.3 (Debian bookworm amd64 `.deb` -> ARM64 Linux -> in-app APK, played on the S23; first 3D game)
**Target**: `warzone2100_4.3.3-3_amd64.deb` (binary SHA-256 `91e30d21...b31f876a7f`), PIE, stripped, 1.94 M insns,
21,005 FDEs, 516 PIC jump tables, 3,756 `lock`, 1 `pause` (in static SDL), 120 x87, 0 AVX, 1,077 catch sites; static
SDL 2.26.2 with `SDL_DYNAMIC_API`; GLES3 / OpenGL / Vulkan backends; QuickJS (no JIT); C++ (GLIBCXX_3.4.29);
38 NEEDED libs, 1,255 imported functions. Data: Debian `warzone2100-data` + `-music` (256 MB in the APK); campaign
videos (`sequences.wz`) are a separate download and were not included. No Android port of WZ exists.

**What was built (2026-12-08 23:46 .. 12-09 18:30 UTC, one agent; device rounds with the owner)**
- Phase 0-1 (~1.5 h): Stage A for 3 images, 3D audit, seam proof under qemu-x86_64, x86 oracles (version/help,
  `--saveandquit` DataHash + savegame, an 80 KiB replay to gameTime 546,302), generators for SDL dynapi (838 slots) and
  Khronos GL/EGL (3,459 commands), spike triangle bit-identical x86 / lifted / native, hosted `.so`, spike APK gates.
- Phase 2-4 (~6 h, mostly lift wall time on 2 cores): 3 images in 8 chunks at -O1; 7 new intrinsics; L32 (2 sites);
  shims for pthread shadows (R25), `__libc_single_threaded` (R24), complex returns (R23), callback-taking C libraries
  (png/curl/sqlite/physfs/vorbisfile); C++ exceptions (R14 solved); oracle 4/4 PASS (G3 x2, G4 52/52 DataHash + 17/22
  saves byte-identical, G6 replay 47/47 + exact end state); llvmpipe frames (G3D-3).
- Phase 5 (~1 h): 14 bionic C libs (A26 OpenSL), `.so` 89 MB, APK 309 MB (Gradle-less), APK-faithful G7 4/4 after
  A27 (PhysFS argv0) and A28 (`__environ`).
- Device (owner's S23, builds 1-6, ~3 h): build 1 died with no native trace (A29) -> build 2 showed the lifted
  3-image `.so` loads and fixes up inside ART, then SDL Java `UnsatisfiedLinkError` (A30) -> build 3 ran the game
  (CAM_1A HUD, FPS 60) but the 3D view was black -> build 4 diagnostics: Adreno 740 GLES 3.2, 24-bit depth, no GL
  errors, owner: "I saw the map, then the camera moved" = phantom cursor edge-scroll (A31) -> build 5 parked the cursor
  outside the window (wrong: WZ ties `mouseInWindow` to focus) -> build 6 parks in the centre: owner "works great now
  with the camera and all". Sound plays on the device (OpenAL Soft -> OpenSL ES). Campaign and tutorial played.

**Numbers**
| Item | Value |
|---|---|
| Linked ARM64 Linux binary / Android `.so` | 74.7 MB / 89.3 MB (all -O1) |
| Strong globals checked for duplicates | 28,242 (Linux) / 28,250 (Android), 0 duplicates |
| G6 replay, recompiled ARM64, Neoverse-N1 | 43.5 s CPU (3 runs: 43.5, 43.6, 43.4), all PASS, max RSS 154 MB |
| Same replay, shipped x86 binary under qemu-x86_64 7.2 | 71.3 s CPU (3 runs: 71.5, 71.3, 71.3), all PASS (1.64x the recompiled CPU time) |
| Same replay under Box64 v0.3.8 | did not run (wrapper gaps, then SIGILL in Box64's code); no number (T21) |
| S23 frame rate | 120 FPS steady (WZ's counter, owner's report, 2026-12-10) with power saving off, also at 2x game speed with fast camera moves; = the 120 Hz vsync cap, so frame time < 8.3 ms there. With power saving on: 60 (T23). Uncapped not measured |

**Open**: uncapped device FPS (VSync-off run verified in the game's log); pinch/twist/three-finger feel and pan speed; Box64 comparison (on the phone or
with Box64 master); ARM64 apitrace for a full G3D-2; campaign videos (needs `sequences.wz` from the owner's copy);
the exception path through cleanup-only frames (03 s5).

**Lessons that changed the skill** (v0.7): 3D chapter rewritten from evidence (11); static SDL dynapi seam; generated
GL thunks; exception support; device-build-1 checklist (07 s12e); JNI gate; centre cursor parking; read the consumer's
handler; time-box third-party engines; header-aware audio checks; generic scripts in `scripts/`.


## F. Serious Sam II (2005) — Run 6, first Windows PE32 / Direct3D 9 game (device-run on Galaxy S23)

**Target**: October 2005 public Demo 2 (`Serious Sam 2 - New Demo.exe`, SHA-256 `324fac53...0b85796`, 388.5 MB),
14 PE32/i386 images (`Sam2.exe` fixed at `0x00400000`, 11 game DLLs preferring `0x10000000` relocated at 64 KiB
boundaries from `0x30000000`, plus bundled VC7.1 `msvcr71.dll`/`msvcp71.dll`), 490,259 `HIGHLOW` relocations, Direct3D 9
(`GfxD3D.dll`), DirectSound (`SfxDSD.dll`), 4 `.gro` archives (`All_PC_Demo.gro` + 3 locale packs).

**What was built (2026-12-11 .. 2026-12-17, builds 1–16)**
- **Phases 0–2 (PE32 intake, pilot, multi-DLL lift)**: RetDec 5 decoder in 32-bit mode + LLVM 14 lowering across 15
  lifted modules (~80K functions in `native_tables.inc`), offline pre-linking of all 14 images, cooperative worker
  scheduling, static TLS for `Core.dll`, differential x86 startup verification through 3.5M+ events.
- **Phase 3 (D3D9 → GLES 3 + DirectSound)**:
  - Standalone D3D9 bytecode → GLSL ES 3.00 translator (`templates/d3d9-gles/`, vs/ps 1_1–3_0; 310/310 demo shaders
    compile). Fixed `vs_1_x` 4-component `expp`/`logp` (W13) using per-draw capture (`SS2_GL_CAPTURE`), and GLSL block
    member naming (W14). Intro frames match the software reference device within 2/255.
  - DirectSound software mixer (`44.1 kHz` stereo s16 with dB volume, pan, 3D inverse-distance rolloff), verified via
    `wav_level.py` on Linux.
- **Device rounds on Galaxy S23 (Adreno 740, GLES 3.2 with hardware S3TC, builds 13–16)**:
  - Build 13: Greendale loaded on the phone in 187.3 s and rendered in 3D, but ran in portrait with opaque button rows,
    low FPS (`-O0` lifted code + sync `glReadPixels` + client-side arrays), and `Win32 hook WH_GETMESSAGE` spam hid the
    `exit(2)` crash line (W12).
  - Build 14: Compiled all 15 lifted modules at `-O1` (140 MB → 96 MB), backed D3D9 buffers with GLES VBOs/IBOs, added
    async double-buffered PBO RGBA presentation (`SS2_FRAME_PIPE=rgba` → `Bitmap.copyPixelsFromBuffer`, W20), silenced
    hook spam, and locked immersive fullscreen landscape with a translucent FPS HUD (floating left stick, right look
    drag, aim-while-firing `FIRE`/`ALT`). Reached 15 FPS outdoors / 30 FPS in cave, then hit `IDirect3DDevice9!slot26`
    (`CreateVertexBuffer` exhausting the 256 MB guest heap, W15) and `Audio output aaudio unavailable`.
  - Build 15: Expanded guest heap to 480 MB (`0x32000000..0x50000000`) and buffer table to 4,096 slots, added AAudio
    diagnostics (`requestStart failed (-899)` `AAUDIO_ERROR_DISCONNECTED`, W18), and added `SS2_PERF=1` 5-second +
    `FINAL` + `JAVA PERF` telemetry. Confirmed `-O1` cut Greendale load from 222.6 s to 69.3 s (3.2× faster), heap
    peaked at 254.0 MB, steady-state outdoor combat ran 12.5–16.9 FPS (121k tris/frame: `cpu=44–58 ms`,
    `gles=8–13 ms` with `buf=5.3–14.4 ms` VBO stalls, `pres=7–8.4 ms`, Java `bmp_copy=0.49 ms` / `ui_draw=0.02 ms`),
    and pinpointed the next crash: `Unsupported lifted code at 0x7c343a5f` (`msvcr71.dll!asin`, W16).
  - Build 16: Intercepted all `msvcr71.dll` cdecl + `_CI*` math exports via native ARM64 `libm` (W16), added a 16K
    direct-mapped `find_lifted()` cache (W19), added VBO/IBO buffer orphaning + unsynchronized `glMapBufferRange`
    (W17), and switched Android audio to a private FIFO (`Os.mkfifo` + `SS2_AUDIO_FIFO`) streaming into `MainActivity`'s
    `AudioTrack` (W18). Verified byte-identical on `android/check_package.sh`; owner reported build 16 working well on
    the Galaxy S23.

**Numbers**
| Item | Value |
|---|---|
| Lifted Android binary / APK (`-O1`) | 96 MB (`sam2`, down from 140 MB at `-O0`) / 41 MB APK (user imports 4 `.gro` archives) |
| Shaders translated & compiled | 310 / 310 (`vs_1_1`, `ps_1_1`, `ps_1_4`, `ps_2_0`) |
| Greendale load time on Galaxy S23 | 69.3 s at `-O1` (down from 187–222.6 s at `-O0`, 3.2× speedup) |
| Galaxy S23 gameplay (build 15 telemetry, pre-build-16 VBO/dispatch fixes) | 12.5–16.9 FPS outdoors (~121k tris, 274–352 draws; `cpu=44–58 ms`, `buf=5.3–14.4 ms`, `pres=7–8.4 ms`), 30 FPS in cave; Java `bmp_copy=0.49 ms`, `ui_draw=0.02 ms`; heap peak 254.0 / 480 MB |

**Lessons that changed the skill** (v0.8–v0.9): `templates/d3d9-gles/` reusable D3D9→GLES translator; per-draw capture
(`SS2_GL_CAPTURE`); bug classes W12–W20 (hook log spam, `vs_1_x` `expp`, GLSL block names, 480 MB guest heap & buffer
table, native `msvcr71` math, VBO orphaning on Adreno, child-process AAudio `-899` → FIFO `AudioTrack`, `-O1` lifted
code + `find_lifted` cache, async PBO RGBA presentation); `SS2_PERF=1` telemetry; fullscreen landscape FPS HUD.

## G. The Colonists 1.9.25 (Unity 2021.3.45f2 Mono, Linux x86-64 -> ARM64 Linux -> APK; first Unity and first Vulkan game, device-run)
- Input: `UnityPlayer.so` with 6,727,576 instructions, 73,701 FDEs, 1,361 parsed jump tables; 188 managed DLLs, used unchanged; Mono replaced by a native build.
- 18 chunks at -O2: binary 444 MB (-O0) -> 132 MB. APK 726 MB with the game data, published as a self-contained unofficial fan build (commercial game).
- 7 h from the first commit to APK build 1. Build 2 failed on a library name (A32), build 3 on the lock convoy (R30) and window loss (A34); build 4 finished loading;
  build 5 was played; builds 6-8 were speed, touch controls and a tutorial written for touch.
- CPU time per frame about 42 -> 24 ms (ARM64 Linux, machine load differed: not a benchmark; R31-R33).
- Lesson beyond the bug classes: after loading worked, all owner feedback was about size, reach and feel. Plan UI scale and gestures before device build 1.

## H. Project Digimon Rumble Arena Remake v1.17 (Unity 2021.3.45f2 Mono, Windows x64 / D3D11 -> Android; first runtime swap, device-run)
- Fan-made game. 19 GB of PC data, 232,408 objects in `resources.assets`, 17,987 textures, 6,996 meshes, 8,135 sounds, 178 shaders, 32 stages, no native plug-ins.
- Result: APK 55 MB + 3.2 GB of game data from an in-app downloader; `armeabi-v7a`, OpenGL ES 3. The phone keeps old data between builds and fetched 5.6 to 390 MB.
- Build 1-2: black screen, then a crash (U1-U7). Build 3: first start and first fight. Build 4: readable UI, player 2 (U9, U14, U15). Build 5: arrows/stick, log access.
  Build 6: scenery back (U12); the owner: "works great". Log: a fight running, 846 MB PSS, same process for more than 6 minutes.
- Two days. Top 3 time sinks: the shader container (rewritten once), start-up faults that a byte comparison would have shown, and the lost meshes (present in every build,
  found only from a device screenshot).
- Not measured: frame rate, long sessions, each stage on the device. 3D textures are capped at 256 px without mipmaps; portraits and loading art are low resolution.

**Lessons that changed the skill** (v0.12): whole-file gates `G_OBJ`, `G_STREAM`, `G_SCENE`; Unity's own Android file as the shader reference; append-only updates; game state
through an extra assembly instead of a patched DLL. The converters published in v0.10 had U1, U8, U10 and U12: replace old copies.

## I. TMNT 2: Battle Nexus (Windows 2004, i386 PE32, RenderWare 3 on Direct3D 9 fixed function -> ARM64 Linux -> APK, device-run)
- Input: a 4.8 MB exe without relocations, 27,178 lifted functions, CRI movies, DirectSound, DirectInput. Public download in `recomp-games` release `tmnt2-build4` (13.4 MB app + 1.71 GB data).
- Found before the phone: 842 instruction forms compared with Unicorn (`insn_diff.py`); a virtual function missed after a tail jump (W34); x87 as `double` and cheap TLS (W37, W38)
  took a fight from 80% to 25% of the time in game code.
- Build 1: ran first time on the S23 at 1440x1080; log 44.6-60.0 fps, steady 59.9-60.0 in stages and menus after startup, 4.9-12.8 ms CPU, 0.6-1.2 ms present; some flicker.
  Build 2: real widescreen and in-app download; its log at 2340x1080 shows 51.7 fps then 24.5 fps (38.1 ms CPU), slow. Build 3: "works really well" and the flicker is gone
  (owner). Build 4: same game code, public data download without a token.
- Lost time: one round trip to a log that showed the oldest run first (W42), a host frame rate that counted skipped frames (W43), and GL extensions that were never detected (W44).
- Publishing: a stored 2.15 GB zip exceeded GitHub's 2 GiB release-asset limit (HTTP 422); a deflated 1.71 GB zip uploaded, and the manifest had to be regenerated from that
  zip because compression changed offsets and method (T38).
- Lesson beyond the bug classes: the first phone build should already have the full-screen picture and the in-app download. Both were the owner's first requests.
- Not tested: stages after 0-2, bosses, three or four players in a stage. Frame rate of build 3/4 not logged; flicker reported gone (owner).

## J. Far Cry 1.40 (Windows 2004, i386 PE32, CryEngine 1: one exe and 25 DLLs -> ARM64 Linux -> APK, device-run)
- Input: the owner's own GOG copy. App 0.5 is published free (store and download page) on the owner's decision that the game needs a GOG purchase and sign-in to play; no game data, IR or table is in it, only the translated program. About 96,000 lifted functions, Direct3D 9 with vs/ps 1.1-2.0, and a shader compiler program the game starts itself (W54).
- Four phone rounds: 0.2 ran at 52-60 fps, then out of memory (W65); 0.3 had black bars and no sea; 0.4 "Works great!", then the owner asked for larger menus, faster loading and more speed; 0.5 answers those: "The game works great" (owner, no log).
- Every one of these faults was present from the first build and none printed an error: a query that answers 0 (W67), refused formats (W68), a file time that is not stored (W74). Search the log for "refused", "failed" and stubbed calls before the owner finds the effect.
- 0.5, benchmarked on the ARM64 host: Training load 137-151 s to 28 s; own CPU per frame 9.9 to 6.1 ms (W72-W75, W78). The two APKs' libraries under Android's linker without a GPU, same spot in Pier: load 77 to 25 s, 18.6 to 13.9 ms CPU per frame (benchmarked, Neoverse-N1).
- Lost time: comfort came last. A menu that is right on a monitor needs its own pass for fingers (W70, W77), and a large game must survive a look at another app (W76); plan both for the first phone build.
