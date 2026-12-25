---
name: arm64-game-port
description: Port a closed-source x86/x86-64 Linux or Windows (PE32) game binary to native ARM64 Linux and Android without its source code, by static recompilation instead of emulation. Lifts x86/x86-64 machine code to LLVM IR, repairs it with a pass chain, compiles it for AArch64 with a small runtime and an x86 interpreter fallback, checks every phase against the original binary with differential gates, and packages an Android APK (bionic, SDL/Win32, OpenGL ES / D3D8/9→GLES, touch controls). Use when asked to port, lift, recompile, translate or run an x86/x86-64 Linux or Windows executable or game on ARM64 (aarch64) Linux or an Android phone, or to compare such a port against qemu or Box64 emulation. Proven on OpenTTD, Chocolate Doom, Dwarf Fortress, Warzone 2100, Alien Arena, Serious Sam 2 (Windows PE32 / Direct3D 9), The Colonists (Unity Mono / Vulkan), Project Digimon Rumble Arena Remake (Windows Unity / Direct3D 11) and Hamsterball 3.6.B (Windows PE32 / Direct3D 8 / static CRT), the last four device-run on a Galaxy S23.
---

# Static x86/x86-64 -> ARM64 recompilation & Unity Android porting (skill v0.14)

This skill is meant to be **run on a game, then improved, then run again**. Each run produces a project log and a
retrospective; the retrospective is folded back into these files (see [IMPROVING.md](IMPROVING.md)).

**Identify executable format, engine, and CPU mode first.**
- **Unity Mono games with a Linux player** (`UnityPlayer.so` + `MonoBleedingEdge` + Vulkan shaders): lift the engine, run Mono as a native ARM64 build, keep DLLs and assets unchanged: [reference 16](references/16-unity-linux-lift.md), `kit/unity-mono/`. Device-run (run 7). Its s1 compares both Unity paths.
- **Unity Mono PC games, Windows only** (`UnityPlayer.dll` + `MonoBleedingEdge/EmbedRuntime/mono-2.0-bdwgc.dll` + `Managed/Assembly-CSharp.dll` with no custom native Windows plugins): never lift the Mono JIT. Swap in Unity's own Android player and convert the assets offline: [reference 15](references/15-unity-games.md), `kit/unity-swap/`. Device-run (run 8). Run its whole-file gates (15 s4c) before device build 1. Do not use the `scripts/unity_*.py` of v0.10/v0.11: they damaged data (U1, U8, U12).
- **Native Windows PE games** (non-Unity/non-JIT): start with
[reference 13](references/13-windows-pe.md) and `scripts/audit_pe_target.py`. Run the Windows ABI and loader
pilot before attempting the game; for a 32-bit (i386) Windows game also read [reference 14](references/14-windows-i386-runtime.md)
(arena, TEB, import window, mid-function starts, entry-block rule, boot-walk recipes) and use `templates/d3d9-gles/`
for Direct3D 9 shader translation. Windows PE32 + Direct3D 9 gameplay is now **device-run on Galaxy S23** (run 6,
Serious Sam 2, builds 13–16); run 6b (Far Cry 3) is in progress (engine CRT attach and allocator lifted on ARM64);
run 9 (Hamsterball 3.6.B, PE32/i386, reloc-stripped static CRT, Direct3D 8) is **device-run** (menus + race, menu pad)
on the owner's ARM64 phone, with the v1.3 tilt recalibration fix built (14 s14.6, 08 s3c).

## What this skill has proven so far (be honest about it)
| Claim | Level reached (OpenTTD 15.3 / Chocolate Doom 3.1.1 / Dwarf Fortress 53.17 / Warzone 2100 4.3.3) |
|---|---|
| Whole binary lifted, linked, runs | OpenTTD: executed (qemu-user and device). Chocolate Doom (PIE, stripped, C, dynamic SDL2): built, linked, executed (qemu-user and native ARM64 Linux) |
| Large C++ binary (6.59 M insns, 4 images incl. lifted x86 libstdc++/libgcc_s) | Dwarf Fortress: built, linked (21 chunks + 3 library images, 0 undefined, 0 duplicates), executed on native ARM64 Linux: title -> world creation -> embark -> fortress running with scripted mouse/keys; worldgen functionally tested within the x86 run-to-run band. Under Android 14 bionic (emulated, linker64 run natively): same worldgen result + app-path frames/input/audio. **Device-run on the S23 (owner, builds 2-8)**: title, world creation, fortress tutorial, Adventurer mode with walking; music on the title (fortress music fix emulated only) |
| Output identical to native x86 | OpenTTD: functionally tested (`-h`, 204/204 debug lines, 7/7 configs, savegames at 1/30/500/3000 ticks, qemu-user). Chocolate Doom: functionally tested (41/41 oracle cases: G3/G4/G5/G6 saves+statdumps+sync + GF 8,784 frames, native ARM64 Linux; 3/3 under emulated Android bionic in CI) |
| Reproducible pipeline from shipped binary | Chocolate Doom: verified end-to-end (`lift_all.py` + `gen_intrinsics.py --strict` + `build_runtime.sh lifted`, 0 duplicates L21, 0 estack imbalances L6). OpenTTD: not re-run after later hand-repairs |
| PIC jump tables native dispatch (L12) | Chocolate Doom: functionally tested (26/26 tables, 568/568 entries, 0 interpreter) |
| Android APK, headless + video/touch | OpenTTD: device-run (Galaxy S23, Android 17), exec'd process + frame sharing; Options menu crashes on device only (open). Chocolate Doom: device-run on the S23 - headless gate PASS (exec'd PIE), and the game **plays inside the app process** (`.so` + SDLActivity, real SDL video, owner's report); touch controls poor |
| Threads / audio callbacks | Chocolate Doom: functionally tested on Linux (lifted-code lock; OPL callback on SDL's audio thread, 41/41); audio NOT device-run. Dwarf Fortress: executed - simulation + render threads and 2,590 `lock` instructions under the same lock; FMOD emulated on SDL_mixer, music recorded (not listened to) |
| C++ exceptions caught by lifted code | Warzone 2100: functionally tested (339 + 275 catch functions wrapped; real `std::stoi` throws recovered inside oracle runs that PASS; 03 s5). Cleanup-only frames on the throw path not tested |
| 3D / GPU rendering (OpenGL ES) | Warzone 2100: functionally tested on ARM64 Linux (Mesa llvmpipe frames vs x86 within tolerance; oracle 4/4 incl. replay end state), executed under emulated bionic from the APK (4/4), **device-run on the S23** (Adreno 740 GLES 3.2: campaign + tutorial in 3D, 60 FPS at the vsync cap, sound, RTS touch gestures). Vulkan: see the Unity row ([references/11-3d-games.md](references/11-3d-games.md)) |
| Unity Mono game, Vulkan (6.7 M insns) | The Colonists 1.9.25: engine lifted (18 chunks, 0 undefined, 0 duplicates), native ARM64 Mono, shipped DLLs unchanged; menu, mission, sandbox, save and load functionally tested on ARM64 Linux; **device-run on the S23** (builds 3-8: campaign tutorial with touch controls). No x86 reference frames, no measured device frame rate ([16](references/16-unity-linux-lift.md)) |
| Windows Unity game, Direct3D 11, runtime swap | Project Digimon Rumble Arena Remake v1.17: Unity's Android player + converted shaders, textures and packages; every streamed reference checked and all 32 stages drawn on the host; **device-run on the S23** (build 6: menus and fights with touch controls, 846 MB). Frame rate not measured ([15](references/15-unity-games.md), [10](references/10-case-studies.md) H) |
| Windows PE32 game, Direct3D 9 | Serious Sam 2 (2005 Demo 2, 14 PE32/i386 images): lifted at `-O1` (96 MB), D3D9→GLES 3 backend (`templates/d3d9-gles/`, 310/310 shaders compile, intro matches software reference within 2/255), DirectSound mixer (WAV verified on Linux; private FIFO → Android `AudioTrack` on device), signed APK verified byte-identical under emulated bionic (`android/check_package.sh`), **device-run on the S23** (Adreno 740 GLES 3.2 + hardware S3TC, builds 13–16: Greendale loads in 69.3 s, plays in 3D with sound and fullscreen landscape FPS touch controls; build 15 telemetry 12.5–16.9 FPS outdoors / 30 FPS in cave before build 16 VBO orphaning and dispatch cache) ([13](references/13-windows-pe.md) s4, [10](references/10-case-studies.md) F) |
| Windows PE32 game, Direct3D 8, reloc-stripped static CRT | Hamsterball 3.6.B (1.4 MB exe, 5,926 lifted functions, no `.reloc`): dedicated D3D8→GLES3 fixed-function backend, DirectSound8 buffers mixed to SDL2 audio, full shipped data; host reaches menus and the 3D race with OGG sound effects (`mo3` music gap). In-app `.so` **device-run on the owner's ARM64 phone** (menus and race; on-screen menu pad confirmed on v1.2; v1.3 tilt recalibration built, final confirm pending) ([14](references/14-windows-i386-runtime.md) s14.6, [08](references/08-threads-display-input.md) s3c) |
| Performance | OpenTTD: NOT benchmarked (user-reported 30-55 fps idle). Chocolate Doom: `-timedemo` measured on native ARM64 Linux (317-318 fps, Neoverse-N1); S23 32.97 fps from one run, method not settled, not a benchmark. Dwarf Fortress: `-O1` = 2.7x the `-O0` main loop (native ARM64 Linux); S23 game FPS counter seen by the owner (e.g. 129 (43) in adventure mode), not a benchmark. Warzone 2100: **benchmarked** on ARM64 Linux (Neoverse-N1) against emulation of the shipped binary on the same replay, PASS required: median of 3 runs 43.5 s CPU recompiled vs 71.3 s qemu-x86_64 (1.64x); Box64 could not run it (no number); S23 steady 120 FPS = the panel's vsync cap (power saving off; 60 with it on, T23), headroom not measured |

Verification labels, always one of: **built / linked / executed (qemu-user) / functionally tested (differential) /
device-run / benchmarked**. qemu-user is a harness, never the delivered mechanism. Device results come only from
the human's own runs. Never write "works" without a label.

## Hard rules (each one was learned by losing hours)
1. **Pick the register model before lifting.** Lifted x86 registers as process-global variables means *no two threads
   may run lifted code at the same time*. Default (proven, no cost measured): a **lifted-code lock** released at every
   native call, with a per-thread estack and per-thread callee-saved registers (08 option b). `lock`-prefixed
   instructions are fine under it (only one thread runs lifted code, so they are atomic among lifted threads; DF: 2,590).
   The real risk is a lifted spin-wait on a flag another lifted thread sets: grep for pause/spin loops; if present,
   release the lock in `pause` or make the register file `__thread`.
   [references/08-threads-display-input.md](references/08-threads-display-input.md)
2. **Every IR rewriter is function-scoped, idempotent, verify-then-write.** Dry-run on one chunk, `llvm-as` the
   output, then apply globally. SSA names repeat across functions; never map them file-globally.
3. **Snapshot ignored build artifacts before any in-place edit.** `git checkout` on a gitignored path is a silent no-op.
4. **Every indirect call/jump in every generated artifact goes through the resolver** (`__ij_resolve`). Do that
   rewrite last, or make later passes emit the resolved form.
5. **Unknown targets go to the x86 interpreter, never to a raw jump or an abort.** Keep the interpreter; give it a
   "do not call this stub" list.
6. **Duplicate definitions are bugs until proven otherwise.** `--allow-multiple-definition` keeps the first one silently.
   Run `scripts/dup_defs.py` on every build (make it a CI gate).
7. **Gates before features.** Never move to the next phase without the previous gate green and logged.
8. **On Android, choose the process model from the image base.** Lift/rebase the image to a high base
   (`B = 0x2000000000`) and probe that window inside the app process: if free, load the game as a `.so` in the app
   (SDLActivity: real video and touch, no frame sharing); if the image must stay at its low original VMAs, ART's heap
   is in the way, so exec a fresh PIE process. Either way: persistent logs, a "share log" button, and on-device
   stdout/stderr redirected to that log from the first build. [references/07-android-bionic.md](references/07-android-bionic.md)
9. **Log every claim with evidence in the project DEVLOG**, including failed ideas and corrections.
10. **Check the rig before the device.** Parse CI workflow files, statically check that the emulated Android root
   contains the whole library closure of the app's native libraries, and make a missing-import fatal print every
   dlopen error. Each of these cost a full CI round once.
11. **C++ games: lift the x86 C++ runtime too.** If the game imports libstdc++ (GLIBCXX) and passes C++ objects across
   (mutex, filebuf, locale ids, typeinfo), lift the matching x86 `libstdc++.so.6` and `libgcc_s.so.1` as extra images
   at their own bases and pre-link all images at build time. The native boundary becomes C-only (libc/libm/SDL), with
   no per-type layout shims and no GNU libstdc++ build for bionic. (Proven on Dwarf Fortress; 03 section 6.)
12. **Measure scale before the first whole-binary step.** Above ~1 M instructions: Stage A must stream, and the lift
   must be chunked (group cold fragments with their parents) with only the last pass output kept per chunk. Estimate
   IR size (~330 bytes of IR per instruction), RAM and disk from a 2,000-function pilot first (02 section 3c).
13. **The lifted-code lock must be fair and cheap.** Let it be retaken at once, with a guaranteed turn after 0.5 ms (a strict FIFO
   never finished loading on a phone, R30); keep the lock across leaf imports (allocator,
   mem/str, math, clocks, draw calls), and save errno around the lock's own syscalls. A plain mutex starved the render
   thread on the device (R19); a clobbered errno turned a normal ENOENT into an abort (R20).
14. **Before every device build, run the app emulation from the APK itself and enter every top-level game mode.** The
   owner will click what the scripts never did (T19); missing data files must fail like the real library, never crash
   (A22, R21). Check compiler exit codes and that the product contains the change (T17, T18).
15. **3D games: read [references/11-3d-games.md](references/11-3d-games.md) in Phase 0** and run
   the skill's `scripts/audit_3d_target.py`. Proven path (WZ): in-app `.so`; static SDL2 driven through its `SDL_DYNAMIC_API`
   seam into native SDL; `*GetProcAddress` returns generated x86-callable thunks from the Khronos registry; the game's
   own GLES backend; a lifted spike triangle before the game; llvmpipe frames + the game's CPU oracles on the host.
16. **Device build 1 carries the whole diagnosis kit** (07 s12e): stderr to the log from the first constructor, a
   chained in-app fatal handler, `ApplicationExitInfo` + tombstone strings in the log, `check_jni.py` passed, the
   virtual cursor parked in the view centre, platform audio backend linked. WZ spent 4 of 6 device builds learning
   that the hard way (A29, A30, A31).
17. **Read the consumer before relying on an event or setting.** Before an input or config trick, read the game code
   that consumes it (WZ: `mouseInWindow` follows focus, not ENTER/LEAVE; a config change needs a process restart).
   Ask the owner what they saw happen before forming a renderer theory.
18. **Compare with emulation honestly.** Same oracle case, PASS required, CPU time, repeated (the skill's `scripts/bench_engines.sh`);
   an engine that cannot run the workload gets no number (time-box it). A device FPS at the vsync cap is not a benchmark; ask about the phone's power saving mode before chasing a 60 FPS cap (T23).
19. **Contribute back.** Every run ends with a pull request to this skill's repository ([CONTRIBUTING.md](CONTRIBUTING.md)),
   including failed runs. Never commit game files or anything derived from them.
20. **Before an Android device build, gate packaged `.so` symbols and rehearse input on the host.** Link with
   `-Wl,--no-undefined` and run `scripts/check_so_symbols.py --root <bionic-root> <signed.apk>`: bionic rejects
   undefined/TLS symbols at `dlopen` that glibc accepts (A44). Touch/motion games: separate key-state banks per
   source, view-local hit tests, calibration only on gameplay entry/rotation, host input contract test (GH) and
   transition logs from build 1 (A45-A49, T37; 07 s12f, 08 s3c).

## The procedure (phases, each ends in a gate)
| Phase | Do | Gate (must pass and be logged) | Reference |
|---|---|---|---|
| 0. Setup | Inventory host; acquire binary with hashes; Stage A analysis; make the up-front decisions | Decisions written in PROJECT_STATE | [01](references/01-setup-and-decisions.md) |
| 1. Pilot | Run the whole pipeline on a tiny binary with a perfect oracle (dfrotz + Zork transcript) | Byte-identical output on the pilot | [01](references/01-setup-and-decisions.md), [10](references/10-case-studies.md) |
| 2. Lift | Decoder-level lift (one run, or chunks for big binaries: 02 s3c); passes A..F, T, ijt, resolver, data image, relocs, TLS, intrinsics | Every chunk `llvm-as` clean; coverage = function map | [02](references/02-lifting-and-passes.md) |
| 3. Build + runtime | Compile per chunk; link with a safe layout; runtime maps the image, fixups, adapters, interpreter | Link with 0 undefined; binary reaches lifted `main` | [03](references/03-build-link-runtime.md) |
| 4. Parity (Linux, qemu) | Crash-by-crash until the help output matches, then the differential ladder | `-h` byte-identical -> debug-log differential -> config files -> savegames at several tick counts | [04](references/04-verification-gates.md), [05](references/05-debugging-playbook.md), [06](references/06-bug-classes.md) |
| 5. Android headless | NDK build (PIC from day one), bionic shims, process model (rule 8), bionic rig (Android's linker64 run directly on an ARM64 host, else qemu) with closure check, packaged `.so` symbol gate (`-Wl,--no-undefined`, `check_so_symbols.py`), CI | qemu+bionic parity gate in CI (G7); packaged symbol gate GS; device log of `-version` + a deterministic run (G8) | [07](references/07-android-bionic.md) |
| 6. Display + input | In-app: `.so` + SDLActivity (SDL video and touch; GPU games via EGL, 11). Exec'd: dummy video driver + frame sharing to a SurfaceView + input FIFO. Touch controls: side columns, held keys, mode-switched pad, independent motion/held key banks, view-local hit tests, gameplay-entry tilt calibration, host input contract test (GH); RTS: gestures from the game's own mouse code + centre-parked cursor (08 s3); 3D action: stick + look area (11) | Host input rehearsal GH passes; frames on device; input usable; transition logs + persistent logs present | [07](references/07-android-bionic.md), [08](references/08-threads-display-input.md) |
| 7. Perf + polish | Profile (lifted-pc sampler), fix redundant work, then -O levels; compare against emulation of the original (rule 18) | Measured numbers with method | [08](references/08-threads-display-input.md) |

When a crash or divergence appears in phases 3-7: classify it with [06-bug-classes.md](references/06-bug-classes.md)
(check the symptom index first), use [05-debugging-playbook.md](references/05-debugging-playbook.md) to localize,
fix the **class** with a scripted sweep (not one site), re-run the gates. Count hypotheses; after 5 ruled out on one
symptom, stop and bring the owner the evidence ([12](references/12-sessions-and-escalation.md) s4). For a 3D
rendering symptom on the device, use the router in [11](references/11-3d-games.md) s9.

## What to keep in the project repo while running this skill
- `DEVLOG.md`: timestamped entries (template in [templates/DEVLOG_ENTRY.md](templates/DEVLOG_ENTRY.md)).
- `PROJECT_STATE.md`: decisions, current gate, labels table, deviations, open items ([templates/PROJECT_STATE.md](templates/PROJECT_STATE.md)).
- `RETRO.md` at the end of each phase ([templates/RETRO.md](templates/RETRO.md)); this feeds the next skill version.
- Every session starts by reading PROJECT_STATE's **Watch list** and **Last handoff** plus the last DEVLOG entries, and
  ends by rewriting them. Temporary code carries `STUB(G<n>)` / `HARDCODED(G<n>)` markers that name the gate that must
  remove them ([12](references/12-sessions-and-escalation.md)).

## Files in this skill
- [references/01-setup-and-decisions.md](references/01-setup-and-decisions.md): host inventory, target choice, Stage A, decisions to make first, resource limits.
- [references/02-lifting-and-passes.md](references/02-lifting-and-passes.md): lifter, chunking, conventions, every pass in canonical order.
- [references/03-build-link-runtime.md](references/03-build-link-runtime.md): compile, link layout, runtime components, import-boundary marshaling.
- [references/04-verification-gates.md](references/04-verification-gates.md): the gate ladder with exact commands and false-pass traps.
- [references/05-debugging-playbook.md](references/05-debugging-playbook.md): tools, env switches, symptom -> method recipes.
- [references/06-bug-classes.md](references/06-bug-classes.md): every defect class found (lifter, runtime/ABI, Android, tooling), with detection and fix scripts.
- [references/07-android-bionic.md](references/07-android-bionic.md): process model, bionic rig, shims, assets, packaging, CI.
- [references/08-threads-display-input.md](references/08-threads-display-input.md): threading options, frame sharing, input, profiler, watchdog.
- [references/09-scripts-inventory.md](references/09-scripts-inventory.md): every script, its stage, and what is hard-coded for OpenTTD.
- [references/10-case-studies.md](references/10-case-studies.md): OpenTTD, dfrotz, Chocolate Doom, Dwarf Fortress and Warzone 2100 facts, numbers, timeline, open issues.
- [references/11-3d-games.md](references/11-3d-games.md): the proven GLES path (WZ), seam/thunk design, 3D gates, device lessons, rendering-symptom router for GLES on a tiler (s9); desktop GL and raw X11 (s10, gl4es with patches); Vulkan: [16](references/16-unity-linux-lift.md).
- [references/13-windows-pe.md](references/13-windows-pe.md): Windows PE intake, guest ABI and startup diagnostics; D3D9 (run 6) and D3D8/static-CRT (run 9) on the phone.
- [references/14-windows-i386-runtime.md](references/14-windows-i386-runtime.md): Windows i386 runtime side - 4 GiB arena, TEB/SEH, import stub window and arities, data vs function imports, mid-function starts, entry-block rule, boot-walk recipes, bionic bounds (run 6b Far Cry 3; run 9 Hamsterball reloc-stripped PE32 s14.6).
- [templates/android-input/](templates/android-input/README.md): host-testable input templates (`KeyState` separate banks, `TiltInput` calibration/hysteresis, `InputContractTest`, gate GH).
- [references/15-unity-games.md](references/15-unity-games.md): Windows Unity Mono game -> Android runtime swap: matching player and DLLs, shaders in Unity's own GLES3 layout, textures and sprites, whole-file gates, OBB pair with small updates, touch controls and game state.
- [kit/unity-swap/](kit/unity-swap/README.md): converters, data checks, OBB/APK builders and Java shell for reference 15.
- [references/12-sessions-and-escalation.md](references/12-sessions-and-escalation.md): session start and handoff protocol, gate-tagged stub markers, hypothesis budget and when to escalate to the owner, self-review before a gate (adapted from Apple's Game Porting Toolkit workflow skills).
- [references/16-unity-linux-lift.md](references/16-unity-linux-lift.md): Unity Mono Linux player: lifted engine + native ARM64 Mono + Vulkan, choice between the two Unity paths, GC and lock rules, changing UI/settings through internal calls.
- [references/17-google-play-release.md](references/17-google-play-release.md): Google Play bundle: rights, requirements, asset pack, 16 KB libraries, gates on the bundle, what breaks when a sideloaded app is renamed.
- [scripts/](scripts/README.md): generic tools (3D audit, JNI and closure gates, audio level, engine benchmark, private delivery).
- [IMPROVING.md](IMPROVING.md) and [CHANGELOG.md](CHANGELOG.md): how to fold a run's lessons back in.

- [kit/](kit/README.md): the complete reference pipeline from the latest run (Stage A, chunked lift driver, every IR pass,
  generators, runtime: loader/resolver/interpreter/adapters/va_list/setjmp/EH/lock, X11+GLX-on-SDL2 and GL thunk seams,
  bionic shims, Android `.so` + APK shell, bionic rig) plus the lifter source and toolchain setup. Start a new game by
  copying `kit/` into your project (Unity: `kit/unity-mono/` for a lifted Linux player; `kit/unity-swap/` alone for a runtime swap) and replacing the per-game config (kit/README.md says which files are per-game).
- [runs/](runs/): PROJECT_STATE + RETRO of every game ported with this skill (the evidence behind each rule).
- [CONTRIBUTING.md](CONTRIBUTING.md): **how to send your run's lessons back as a pull request (rule 19).**

Paths like `projects/<game>/...` in the references point into the original experiment repository, which is private
(it holds game files). Their public equivalent is `kit/` (newest run) and `runs/<game>/` (records).

## When you finish (or abandon) a run: contribute back
This skill only gets better if every run feeds it. **Rule 19: at the end of your run, open a pull request against this
repository** with your RETRO folded in (new bug classes, gate changes, generalized scripts, a `runs/<game>/` record),
following [CONTRIBUTING.md](CONTRIBUTING.md). Failed and partial runs are just as valuable: say where it stopped and why.
Never include game binaries, game data, lifted IR or anything else derived from a game's files.
