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
