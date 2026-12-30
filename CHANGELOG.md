# Changelog

## Unreleased - Psychonauts (run 12), Far Cry (run 11), games with many engine DLLs, game store
- **Psychonauts** (GOG, 2005): new game, tutorial, first camp level, save and load are functionally tested on an x86-64 Linux host; the ARM64 build is executed under qemu-user up to the same level. APK 0.1 is executed in the Android emulator: first start, new profile, save, load, first camp level by touch. Not on a phone yet. `runs/psychonauts/`.
- Runtime for games linked to an MSVC runtime DLL: working `qsort`/`bsearch`, `_snprintf` as MSVC does it, freeing `malloc`, `LoadString`, error 3 for a missing folder, coroutines (`costack` in `guest_patches.txt`), a Direct3D device used by two threads (`d3d9_mt.inc`), D3DX math and names of d3dx9_24 to 43.
- Shaders: bone matrices through `c[a0.x + n]` in `m4x3`/`m4x4` (vs_2_0 and later); characters were invisible. `scripts/compile_hlsl9.py` for games that compile HLSL when they start.
- The host build also runs natively on x86-64 (`T=x86_64-linux-gnu`), much faster to debug than qemu; it does not replace the ARM64 run (L38).
- `kit/android-download/gog_fetch.py`: the owner's GOG copy on the PC, with the sign-in on GOG's page. The crash handler prints where in the host program it was.
- `kit/windows/d3d9-game/`: APK build on an ordinary PC (`ANDROID_HOST_DIR`), `android/emulator.sh`, `env.txt` for debugging the app, per-draw target means (`W32_TRACE_PIXELS`), `w32_vs_constants()` for menus drawn by a vertex shader, images opened without regard to case, the thread that presents handles Android's pause.
- Psychonauts 0.1 device-run by the owner on an S23 (log): title and first scenes at 60 fps, films at 22-28 fps with cuts in the sound. 0.2 answers that: MMX and SSE2 integer operations inlined as vector code (`src/inline/packed.c`, `tests/packed_test.sh`), an AAudio callback instead of SDL's driver, a sound reserve for engines that write just ahead of the play cursor, a `SOUND:` line in the log, films in their own shape (`w32_film_shape`). 0.2 is executed in the emulator only. The shared runtime changed; TMNT 2 and Far Cry have not been run with it.
- Psychonauts 0.2 device-run by the owner on the S23: films and sound good; looking around was slow and upside down in the tutorial. 0.3: a finger turns the camera by an angle, the tutorial takes the finger's direction, hints name the buttons on the screen. Functionally tested on the host, executed in the emulator by touch.
- Runtime: pad axes in `EnumObjects`, `DIPROP_RANGE`, `w32_pad_poll()` and `w32_touch_look()` hooks, `look` in `ctl.py`; `guest_patch.py`: `after` covers code the lifter repeated. `scripts/lua4dis.py` disassembles Lua 4.0 bytecode inside game archives.
- Bug classes L38, W79-W101, T42-T50; 14 s14.11.
- **Game store** ([`store/`](store/README.md)): an Android app that lists, installs and updates the ports from a signed list on the download site,
  and `store/tools/store.py`, which checks rights, signer and version before it publishes. Device-run by the owner: the
  store works with Alien Arena on a phone. An update sent through the store is functionally tested only (simulated Android).
- New `kit/windows/d3d9-game/multi-image/`: lift, link, control and Android scripts for one exe with many DLLs; helper programs as a second native program.
- Runtime: US keyboard layout (`keys.c`), MS-ADPCM through ACM (`msacm.c`), every free gap below 2 GiB as heap, Direct3D copies above 2 GiB, 4:3 menus on wide screens (`w32_flat_43`), `W32_FAKE_MAPS`, a busy image address is fatal. `guest_patch.py`: `after ADDR FN`, `ID+RVA` addresses.
- Lifter: `bts/btr/btc [mem], reg` bit strings, 16-bit `pushf`/`popf`, switch tables without relocations, no silent round limit; `check_tables.py`.
- `kit/android-download/`: GOG route. The owner signs in on GOG's page and the app fetches the owner's copy; no upload (rule 21). Tested against a local server only.
- Direct3D 9: occlusion queries, bump formats, `texbem` and the other dependent texture reads of ps_1_x, `a0` rounding (the sea of Far Cry); menus that fill a wide screen (`w32_flat_views`, `flat_views.example.c`).
- `w32_missing_file()`: a port can wrap a script inside the game's archive; the campaign page of Far Cry opens on the newest save.
- Speed: `flag_local.py` keeps the x86 condition flags inside each function (a third less CPU per frame, benchmarked on the host); remembered export lookups, real file times, native zlib hook, loading screens that do not wait for the display (W72-W75, W78).
- Phone comfort: menus split into parts and enlarged (`flat_views.example.c`), `GameService.java` keeps the game in memory for half an hour (W76, W77). `multi-image/frame_cpu.sh` measures a frame without the software GL.
- Far Cry 0.5 device-run on the S23 (owner, no log); app 0.5 published free on the download page and in the store app (catalog 3, rights `permission`: owner's decision, 2026-12-27, that the game needs a GOG purchase and sign-in to play). The APK holds the translated program; the player's GOG sign-in downloads about 2.6 GB of game data. The site, README and store images are in `recomp-games`; a shop sign-in covers the data, not the program.
- Bug classes W46-W78, T39-T41; 14 s14.10; `runs/far-cry-1/`.

## 0.17 (2026-12-25) - TMNT 2 public build 4, phone-log frame rates, flicker gone
- **Public release:** TMNT 2: Battle Nexus build 4 (13.4 MB APK) and its 1.71 GB game data are on the public `recomp-games` release `tmnt2-build4`.
  The manifest now uses the public asset with `auth none`: no token is needed on the phone. Build 3's private release stays intact.
- **Publishing rule (rules 21-22):** a commercial game can be published when the owner asks; use a public release asset, credit the rights
  holders and offer a takedown. Otherwise the private release with the owner's token remains the default.
- **GitHub release assets are capped at 2 GiB (T38):** the stored 2.15 GB zip failed with HTTP 422; the deflated 1.71 GB zip uploaded.
  Compression changes offsets and method, so `make_manifest.py` must be run on the exact zip that is uploaded.
- **Phone log:** the supplied log is builds 1 and 2 (its header has no app version). Build 1 at 1440×1080 ran at 44.6-60.0 fps, steady
  59.9-60.0 in stages and menus after startup (4.9-12.8 ms CPU, 0.6-1.2 ms present); build 2 at 2340×1080 was 51.7 then 24.5 fps
  (38.1 ms CPU). Owner reports build 3 works very well and the flicker is gone; build 3/4 frame rate is not logged yet.
- Case study I, results, README, website and `llms.txt`: TMNT 2 public download and the new measurements.

## 0.16 (2026-12-25) - TMNT 2: Battle Nexus (run 10), device-run on Galaxy S23
- **Device result:** build 3 runs well on the S23 (owner). 14 s14.9 lists what changed after the slow build 2; the single cause is not known.
- **Correction:** 14 s14.8 told you to request a fixed 60 Hz display. Do not.
- Publishing check added to SKILL.md: commercial games, abandonware included, are listed without a download.
- Case study I, results, README, website and `llms.txt`: ten games.
- **In-app download of the game files for every port (rule 21):** `kit/android-download/`, background service, resume, hash check, host test.
- **Full-screen shape without stretching (rule 22):** `guest_patch.py`, `tmnt_wide.c`, 14 s14.8. Bug classes W39-W41, `flicker.py`, frame recording in `devctl.c`.
- After the second phone report: persistent mapped buffers, working extension detection, CPU clock hints, one log per run with speed lines first. Bug classes W42-W45,
  `par.sh`, `threads.sh`.
- D3D9 on GLES: state cache, unsynchronised buffer updates, exact frame pacing, clip control, decal offset.
- New `kit/windows/d3d9-game/`: lifter, runtime, host tools and in-process Android app for i386 games with D3D9, DirectSound and DirectInput 8.
- `lift_pe.py` there finds functions that follow a tail `jmp` without padding (W34); `missed_ptrs.py` lists every rejected code pointer.
- `insn_diff.py`: differential test of every instruction form in an exe against Unicorn. `devctl.c` + `ctl.py`: frame-timed control of a host run.
- x87 as inlined `double` operations, alias tags and local-dynamic TLS (W37, W38): a fight went from 80% to 25% of the time in game code on the host.
- Bug classes W32-W38, 14 s14.7, protection check in 13 s1, `runs/tmnt2-battle-nexus/`.
- **Tool lookup:** on `PATH`, a native LLVM 14 now wins over a `clang-14` built for another CPU, and `mini_lifter_sel` is found there too.
- **Lift driver:** passes no longer run with `python -I`, which hid packages installed with `pip install --user`: `doctor` was green and the first pass failed
  with `No module named 'elftools'`. Found by the first GitHub test run.

## 0.15 (2026-12-25) - faster lift loop, one project config, tests, less to read
- **Lift driver:** `lift_chunks.py` runs chunks in parallel, runs the pass chain in one process, validates IR once per chunk and caches by content (before, an
  edited pass did not rebuild an existing `final.ll`). A failed chunk is redone pass by pass to name the culprit. Alien Arena's two chunks:
  output byte-identical to the IR saved from run 5.
- **`jt_check.py`** was quadratic and took 24% of Dwarf Fortress's first lift: 54 s -> 5 s of CPU on one chunk, same report.
- **`port.py`** (`init`, `doctor`, `analyze`, `plan`, `lift`, `status`) and **`project.json`** replace `aaconf.py`; ranges are derived from the ELF. `doctor` catches dead links,
  wrong LLVM versions and compilers that run under emulation (T34). `stage_a_wz.py` is now `stage_a.py`.
- **`--opt -O2`** in the main kit: `opt_tag.py` moved from `kit/unity-mono` and corrected. It dropped every program-counter store, but C++ exceptions in the main
  kit recognise the unwinder by that value; stores the resolver can read now stay.
- **Resolver:** lock-free cache in front of the binary search for indirect calls. Unit-tested (6 M lookups) and compiled; not run in a game yet, no speed number.
- **Tests:** `tests/run_e2e.py` (own x86-64 program lifted, compiled at three levels, run, compared with native) and `tests/check_repo.py`. `.github/workflows/test.yml` runs both on GitHub.
- **L34 fixed in the planner.** The catalog described the fix since v0.11, but the kit never had it: a called function reached by a conditional jump was merged as a cold
  fragment. The new test found it. Alien Arena's plan is unchanged.
- **Docs:** 06 is a generated one-line index; entries moved unchanged to `references/bugs/`; `scripts/bugs.py` prints or searches them. Results table moved to
  `references/00-results.md`. OpenTTD-era pass order and script inventory moved to `references/archive/`.
- **Fixed:** `kit/unity-swap/tools/` (shader converter build) was never published because `.gitignore` had `tools/`. Rule 6 named a script that did not exist.
- Windows: `audit_pe_target.py` includes `.asi` plugins; `lift_pe.py --only` rejects unknown or absolute addresses.

## 0.14 (2026-12-25) - Hamsterball 3.6.B (run 9) folded in: pre-device symbol/input gates, D3D8 and reloc-stripped PE32
- New gate **GS**: link Android `.so`s with `-Wl,--no-undefined` and run `scripts/check_so_symbols.py --root ROOT TARGET...` on the
  packaged `arm64-v8a` libraries (undefined/TLS symbols that glibc tolerates fail bionic `dlopen`, A44). Kit copy in `kit/android/`.
- New gate **GH** + `templates/android-input/`: host-testable `KeyState` (separate motion/held key banks), `TiltInput` (gameplay-entry
  and rotation recalibration, hysteresis, menu mute) and `InputContractTest` (16/16 host assertions PASS). `kit/windows/android/build_bionic.sh`
  now links with `-Wl,--no-undefined`.
- 12 bug classes: A44-A49 (hidden TLS bank omitted from Android `.so`; sensor callback overwriting held keys; overlay window-vs-local
  hit test; launch-pose calibration drift; short tap between polls; missing input transition logs), T37 (input state machines tested only
  by hand), W25-W31 (reloc-stripped PE32 discovery, static-CRT setjmp/longjmp, CPUID ID bit, case-insensitive paths, D3D8 fixed-function
  T&L, DirectSound8 buffers/BASS `.mo3`, shutdown-only teardown crash).
- `references/04` false-pass traps and pre-device interactive checklist; `07` s12f packaged-symbol gate; `08` s3c touch+motion rules;
  `13` s4 D3D8/static-CRT summary; `14` s14.6 Hamsterball runtime recipes; `runs/hamsterball/`.
- `SKILL.md`, `README.md`, website and `llms.txt`: v0.14, 20 hard rules, nine games, Hamsterball result row.

## 0.13 (2026-12-23) - Alien Arena (run 5) folded in: raw X11/GLX, desktop GL, Google Play package
- 11 s10: raw X11/GLX and desktop GL 1.x/2.x are no longer "unproven": device-run on the S23. gl4es now has 11 patches in the kit (only patch 4 was published before).
- New [references/17-google-play-release.md](references/17-google-play-release.md) and `kit/android-play/`. The bundle is built and gated, not uploaded.
- 15 bug classes: R35-R37, A36-A43, T33-T36. New gates GI and GP; the JNI gate must read the finished package, because a renamed app passed every other check (A39).
- Kit synced with run 5's later builds: hit effect, settings saved in the background, Back key, UI size, look speed.

## 0.12 (2026-12-23) - Project Digimon Rumble Arena Remake (run 8, first Unity runtime swap) device-run on Galaxy S23
- **Corrections:** the converters of v0.10 passed every gate and still broke the game. The texture script dropped meshes that stream from the same file (U12), the patcher
  emptied `globalgamemanagers` (U1), the shader script wrote a layout the player cannot use (U8). They are removed from `scripts/`; **do not use old copies**.
- New `kit/unity-swap/`: corrected converters, HLSLcc patch, data checks, OBB pair with append-only updates, small APK with resumable downloader, touch controls, in-game log.
- Reference 15 rewritten from the device-run: Unity's own Android file as the shader reference, whole-file gates (`G_OBJ`, `G_STREAM`, `G_SCENE`), packaging limits, game state
  through an extra assembly. 16 s1 comparison updated.
- 20 bug classes: new group U (U1-U16), T29-T32. New gate GU in 04.
- `runs/digimon-rumble-arena/`, case study H, front page status and download links.

## 0.11 (2026-12-23) - The Colonists (run 7, first Unity Mono and first Vulkan game) device-run on Galaxy S23
- New [references/16-unity-linux-lift.md](references/16-unity-linux-lift.md) and `kit/unity-mono/`: lifted Unity engine + native ARM64 Mono + Vulkan.
- **Corrections:** reference 15 called recompiling Unity Mono games a no-go (true for the JIT only). Rule 13 and R19 asked for a strict FIFO lock; on the phone
  that stopped loading (R30).
- 23 bug classes: L33-L37, R26-R34, A32-A35, T24-T28.
- 08 s3b: touch controls for mouse games with a free camera; gesture recogniser test with untidy fingers.
- `runs/the-colonists/`, case study G, front page status and direct download links for every publicly available file. The Colonists build 8 APK is
  published as a self-contained unofficial fan build (commercial game, full game data included).

## 0.10 (2026-12-22) - Unity Mono PC -> Native Android path (Project Digimon Rumble Arena Remake v1.17)
- Added [references/15-unity-games.md](references/15-unity-games.md): full native Android porting path for shipped Unity
  Mono PC games (`UnityPlayer.dll` + `MonoBleedingEdge` + `Managed/Assembly-CSharp.dll`, zero custom native plugins)
  without requiring Unity Editor or x86 emulation.
- Added reusable scripts to `scripts/`:
  - `dxbc2gles3.cpp` + `validate_gles3.c`: thin C wrappers around `Unity-Technologies/HLSLcc` (DXBC -> GLSL ES 3.00)
    and headless Mesa EGL/GLES3 (`glCompileShader`) verification.
  - `unity_transcode_shaders.py`: parses Unity 2021.3 `m_CommonParameters` + per-variant parameter blobs
    (`ver=202012090`, handling 4-int texture bindings `btype=0` vs 3-int CB/buffer/UAV/sampler bindings), reconstructs
    stripped DXBC `RDEF` chunks (SM4 24B / SM5 40B), translates DXBC -> GLSL ES 3.00 (`UNITY_SUPPORTS_UNIFORM_LOCATION 0`),
    repacks `platform=9` (`kShaderCompPlatformGLES3Plus`) LZ4 blobs, and gates every subprogram against Mesa GLES3.
  - `unity_transcode_textures.py`: decodes PC-only `DXT1`/`DXT5`/`BC7`/`Crunch` and oversized `RGBA32`/`RGB24` textures
    via `texture2ddecoder`, detects opaque alpha channels for 2x smaller `ETC2_RGB`, caps max resolution for mobile VRAM
    and 32-bit `.resS`/APK limits, preserves `m_IsReadable` textures as `RGBA32`, and encodes Android-universal `ETC2`
    via `etcpak` with stream deduplication.
  - `unity_patch_android.py`: patches `globalgamemanagers` (`BuildSettings.m_GraphicsAPIs = [11]` OpenGLES3, landscape
    orientation) and `boot.config`.
- Updated `SKILL.md` to route Unity Mono PC targets directly to `references/15-unity-games.md` during Phase 0 intake.

## 0.9 (2026-12-20) - Serious Sam 2 (run 6, first Windows PE32 / Direct3D 9 game) device-run on Galaxy S23
- Added `templates/d3d9-gles/` (standalone D3D9 bytecode → GLSL ES 3.00 translator for vs/ps 1_1–3_0, execution checks,
  and shader-corpus compile gate; 310/310 Serious Sam 2 shaders compile) and `runs/serious-sam-2/` (`PROJECT_STATE.md`,
  `DEVLOG.md`).
- `references/13-windows-pe.md` s4: full Windows PE32 + Direct3D 9 on-device guide from builds 13–16 on Galaxy S23
  (Adreno 740, GLES 3.2 + S3TC): shader translation traps, per-draw capture (`SS2_GL_CAPTURE`), VBO/IBO backing with
  `DISCARD` orphaning + `NOOVERWRITE` unsynchronized `glMapBufferRange` (eliminating 10.6 ms/frame Adreno stalls),
  async double-buffered PBO RGBA presentation (`SS2_FRAME_PIPE=rgba` → `Bitmap.copyPixelsFromBuffer`), `-O1` lifted
  builds (140 MB → 96 MB, Greendale load 222.6 s → 69.3 s) + 16K `find_lifted()` cache, native `msvcr71.dll` math
  interception, 480 MB guest heap + 4,096 buffer slots, private FIFO → Android `AudioTrack` (working around AAudio
  `-899` `AAUDIO_ERROR_DISCONNECTED` from exec'd child processes), `SS2_PERF=1` + `JAVA PERF` telemetry, and fullscreen
  landscape FPS touch HUD.
- `references/06-bug-classes.md`: added bug classes **W12–W20** from Serious Sam 2 (builds 12–16).
- `references/10-case-studies.md`: added Case Study F (Serious Sam II, builds 1–16).
- `SKILL.md` and `README.md`: bumped to v0.9, added Windows PE32 / Direct3D 9 proof row and Serious Sam 2 to Results.

## Unreleased
- Front page (README and website): added a Downloads section linking the public, device-run Android builds on
  [Recompiled Games](https://mannymor112.github.io/recomp-games/): Serious Sam II build 16 (APK + four Demo 2
  `.gro` files) and Alien Arena 7.71.3 build 4 (APK). Website Results table and `llms.txt` now include
  Serious Sam II (6 runs).
- Run 6b (Far Cry 3, Windows i386 PE32, in progress): new `references/14-windows-i386-runtime.md` (4 GiB arena, TEB,
  import stub window + arities, data vs function imports, mid-function starts, entry-block rule, boot-walk recipes,
  bionic build bounds) and bug classes W1-W11 in `references/06-bug-classes.md`; `runs/far-cry-3/PROJECT_STATE.md`.
  Label reached: executed on host (exe CRT, WinMain, engine DLL CRT attach, allocator); APK build 2 device-run log
  only.
- Add PE32 branch continuation, codec, indexed rendering and Android frame verification checks.
- Cover split PE compilation, original file reads, worker scheduling and bounded phone diagnostics.
- Add Windows dependency startup checks and separate packaged Android executable tests from device gameplay.
- Add Windows PE32/PE32+ intake, an ABI pilot, and a differential startup procedure. The Serious Sam II demo's
  isolated EXE entry and CRT attach probes exercised lifted PE32 code on native ARM64 Linux.
- Discoverability: SKILL.md `description` rewritten for search and skill matching, and made valid YAML (the old one
  had an unquoted `: `, so strict loaders such as the `skills` CLI rejected the skill). The repo is now a Claude Code
  plugin marketplace (`.claude-plugin/`). Website: descriptive title, Open Graph/Twitter image, schema.org JSON-LD,
  `llms.txt` for agents; README and site list the plugin and `npx skills add` installs.
- Run 5 (Alien Arena) reached **device-run** on the Galaxy S23 (2026-12-10, owner report + screen recordings): practice
  matches in 3D with sound and touch. `runs/alien-arena/PROJECT_STATE.md` G9, README and website updated. The RETRO
  lessons are still not folded into SKILL.md/references.
- Adapted from Apple's Game Porting Toolkit agent skills (`apple/game-porting-toolkit`, Apache-2.0; ideas rewritten,
  no text copied). Not yet used in a run, so it is marked unproven: new `references/12-sessions-and-escalation.md`
  (session start protocol, gate-tagged `STUB(G<n>)`/`HARDCODED(G<n>)` markers, a budget of 5 hypotheses before
  escalating to the owner, self-review before a gate, handoff); `references/11-3d-games.md` s9 (rendering-symptom router
  and three-tier elimination for GLES/EGL on tile-based phone GPUs); PROJECT_STATE template gains Watch list and
  Last handoff; DEVLOG entry gains an Attempt line; 05 s3/s4 and SKILL.md point to them. NOTICE.md credits the source.
- T23 resolved (Warzone 2100, device-run 2026-12-10): the S23's 60 FPS cap was Samsung power saving, not the port;
  with it off the same build runs a steady 120 FPS (the 120 Hz vsync cap), also at 2x game speed. 06 T23 rewritten
  (ask about power saving first; log the display mode actually granted), 07 s12e, 11 s7, 10 E, SKILL.md perf row and
  rule 18, IMPROVING item 1.
- Project website (`docs/`, GitHub Pages) explaining the skill and how to install it in Claude Code, Codex, Gemini CLI
  and other agents; README rewritten around a quick start; `AGENTS.md` for agents that open this repository; issue
  templates (bug report, run report); `.github/FUNDING.yml`.
- Renamed the repository to `arm64-game-port` and the skill (`name:` in SKILL.md) to match. Reinstall under the new
  folder name; old GitHub URLs redirect, the website moved to https://mannymor112.github.io/arm64-game-port/.

## 0.7.1 (2026-12-10) - standalone public repository
- Published as its own repository: `kit/` (full reference pipeline snapshot from run 5 + the SDL2 dynapi seam from run 4,
  host paths replaced by environment variables), `kit/toolchain/` (mini_lifter source + setup), `runs/` (RETRO and
  PROJECT_STATE of runs 2-5), CONTRIBUTING.md, PR/issue templates, MIT LICENSE, NOTICE.md (no game content).
- SKILL.md: rule 19 (every run ends with a pull request back to this repository, failed runs included).
- Run 5 (Alien Arena) RETRO is in `runs/alien-arena/` and is NOT folded in yet (device results pending).

## 0.7 (2026-12-09) - folded in Warzone 2100 4.3.3 (run 4: first 3D game, phases 0-6, device-run on the S23)
- SKILL.md: WZ in the proof table (3D GLES device-run; C++ exceptions functionally tested; benchmark against
  emulation); rule 15 rewritten from evidence; new rules 16 (device build 1 carries the diagnosis kit), 17 (read the
  consumer of an event/setting; ask what the owner saw), 18 (honest comparison with emulation); phases 6-7 updated.
- 11-3d-games.md rewritten from evidence: target checks incl. JIT audit, static SDL dynamic-API seam, generated
  Khronos GL/EGL thunk registry (GENERIC/STACK_MIX/CALLBACK), spike-first, GLES backend on Adreno, 3D gates, device
  lessons, calibrated time budget.
- 03 s5: C++ exception support built (lifted unwinder + `_dl_find_object`, `uw_install_context` hook, catch wrappers,
  landing pads in the interpreter).
- 06: L32 (decoder folds an indirect call into a call to data), R14 solved, R22 (seam env leaks into the native lib),
  R23 (multi-register FP returns), R24 (`__libc_single_threaded`), R25 (glibc pthread objects in x86 structs), A26-A31
  (silent audio backend, PhysFS argv0, `__environ`, in-app crash with no trace, missing JNI natives, phantom mouse -
  corrected once), T20 (wrong sample format in analysis), T21 (third-party engine rabbit hole), T22 (copied Stage A
  layout assumption), T23 (settings toggle that did not reach the game; open).
- 04: G10 against emulation, G3D row, JNI gate, four new false passes, lockstep hash logs as an oracle.
- 05: WZ env switches; six new symptom rows (ASCII fault address, UnsatisfiedLinkError, Java-only log, black 3D,
  silent audio, unwinder abort); read-the-consumer discipline.
- 07 s12e: device-run; device-build-1 checklist; private release delivery script; owner feedback loop.
- 08 s3: RTS touch mapping device-run. 09: WZ scripts. 10: case study E.
- New `scripts/` directory with generic, tested tools: `audit_3d_target.py`, `check_jni.py`, `check_bionic_closure.py`,
  `wav_level.py`, `bench_engines.sh`, `deliver_private_release.sh` (README lists what each was verified on).
- Project script fix: `projects/warzone2100/scripts/audio_check_wz.sh` now reads the WAV sample format from the header.

## 0.6 (2026-12-08) - folded in the Dwarf Fortress device phase (S23 builds 2-8) and prepared for a 3D game
- SKILL.md: Dwarf Fortress device-run on the S23 in the results table; 3D row (NOT done); new hard rules 13 (fair,
  cheap lock; errno), 14 (emulate from the APK and enter every game mode before a device build), 15 (3D: read 11).
- 06: R19 (unfair lock starves the render thread), R20 (runtime clobbers errno), R21 (game asks for data the release
  lacks), A22 corrected (SDL asset fallback for every missing file without a JVM), A25 (unknown SDL key names),
  T17 (emulation ran a stale binary), T18 (build script hid a compiler error), T19 (only the tested mode emulated).
- 07 s12d device-phase checklist for exec'd-process games; 08 lock fairness and the touch control layout that worked;
  new 11-3d-games.md (target checks, in-app model, GetProcAddress thunks, GLES path, apitrace/llvmpipe oracle, controls);
  04 false passes; 09 new DF tools; 10 case study D device phase.

## 0.5 (2026-12-07) - folded in Dwarf Fortress Classic 53.17 (run 3: large C++ binary, phases 0-6 up to the APK)
- SKILL.md: rule 1 corrected (`lock` instructions are fine under the lifted-code lock; spin-waits are the risk); new
  rule 11 (lift the x86 libstdc++/libgcc_s as images for C++ games) and rule 12 (measure scale; stream Stage A, chunk
  the lift); proven-results table gains Dwarf Fortress; phase 5 rig can run linker64 natively.
- 06: L26 (cold fragments far from parents), L27 (selected-range pieces), L28 (intrinsic suffix conflicts), L29 (32-bit
  call targets above 4 GiB), L30 (EA scale-1 parser), L31 (x87 f80 -> double), L12b (unbounded/undecoded tables),
  R16 (headless input timing), R17 (per-user prefs dir), R18 (nondeterministic x86 reference), A20 (glibc locale for
  lifted libstdc++ on bionic), A21 (qemu ignores MAP_FIXED_NOREPLACE), A22 (Android SDL without a JVM), A23 (heap
  pointer tagging), T12 (Stage A scale), T13 (STB_GNU_UNIQUE in pyelftools), T14 (`pkill -f` kills own shell).
- 02 s2 multi-image TLS model, s3c chunked lift; 03 s6 multi-image pre-link + lifted C++ runtime; 01 Stage A scale and
  decisions; 04 nondeterministic-reference band; 07 native linker64 rig, s12c exec'd SDL without JVM, Gradle-less APK,
  private delivery of proprietary APKs; 08 lock with atomics, scripted input; 09/10 DF scripts and case study D.

## 0.4 (2026-12-03) - folded in Chocolate Doom Phases 5-6 (CI emulated Android, S23 headless, in-app play)
- SKILL.md: hard rule 1 now defaults to the lifted-code lock (proven; `__thread` only if the binary uses atomics);
  hard rule 8 chooses the Android process model from the image base (high B -> in-app `.so` + SDLActivity, proven on
  the S23; low VMAs -> exec'd PIE); new hard rule 10 (check the rig: YAML, library closure, dlopen errors);
  proven-results table and phases 5-6 updated.
- 06: new A13 (no libc exit in an app process), A14 (ART owns SIGSEGV; fd 1/2 are /dev/null), A15 (`.so` image mapping
  without preinit), A16 (`SDL_SetMainReady`), A17 (no dummy video driver in SDL's Android build), A18 (software
  renderer), A19 (emulated root library closure), T10 (unparsed CI YAML; SHA-keyed pollers), T11 (unrecorded numbers);
  R13 solved (lock); A9 limited to low image addresses; R3 version script; R8 errno of stubs.
- 07: in-app decision record, root completeness + closure check, new section 12b (stock SDL2 on Android).
- 04: G7/G8/G9 rewritten for the generic case, new G8b (in-app `.so` on an ARM64 host), three new false passes.
- 08: in-app display needs no frame sharing; touch-vs-keyboard input note. 09/10: new scripts, case study C.

## 0.3.1 (2026-11-30) - R13 solved with a lifted-code lock
- `references/08`: option b (global lock) built in Chocolate Doom (`src/gil.c`): released at every native call,
  per-thread estack + callee-saved save/restore, no measurable cost; now the recommended first option when the binary
  has no atomic instructions. Lesson from CI: parse workflow YAML before committing (an unquoted `: ` in a step name
  made the whole workflow invalid); export only the entry symbol from an in-app .so (version script, R3).

## 0.3 (2026-11-30) - folded in Chocolate Doom 3.1.1 Phases 0-4 retrospective
- Bug classes (`references/06-bug-classes.md`): added **L24** (`rep movs` rsi), **L25** (`idiv` zero-extended divisor,
  202 sites, silent gameplay desync), **R15** (x86-64 `va_list` -> AAPCS64 translation); marked **L12** solved (26/26 PIC
  jump tables lifted to native LLVM `switch`); expanded **L17** (L17b/L17c), **R7** (`stat` `st_mode` offset), **R10**
  (x86 NaN/cvtt/rep-movs differential testing); added latent watch item for `neg` OF (`fuzz_negof_scan.py`).
- Pipeline & gates: reproducible single-driver `lift_all.py` with automated static gates **L6** (`check_estack.py`) and
  **L21** (`check_dup_defs.py`, no `--allow-multiple-definition`), PIE rebasing at `B = 0x2000000000`, `-fPIC` from day
  one, function-level differential fuzzer (`fuzz_fn.py`), and `LD_PRELOAD` frame-hash oracle (`framehash_shim.c`).
- Updated `SKILL.md` proof table with Chocolate Doom Phases 0-4 verified results.

## 0.2 (2026-11-29) - consolidated after the OpenTTD 15.3 run
- Restructured into SKILL.md (procedure, rules, gates) + references/01-10 + templates + IMPROVING.md.
- Folded in everything from the project DEVLOG (Milestone 1 through Addendum 44), PORTING_GUIDE.md and
  THREADING_OPTIONS.md: canonical pass order, runtime components, import-boundary shims, gate ladder with false-pass
  traps, debugging tools and env switches, full bug-class catalog with stable IDs (P, L, R, A, T), Android process
  model, CI/quota lessons, frame/input/profiler/watchdog design, scripts inventory with portability marks, case data.
- Fixed contradictions in 0.1: video and touch are device-run (not "not done"); savegame parity is measured at
  1/30/500/3000 ticks (qemu-user).

## 0.1 (2026-11-27 .. 11-28) - first drafts
- SKILL.md bug classes 1-24 and ANDROID_BIONIC.md, written during the OpenTTD run.
