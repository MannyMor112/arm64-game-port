# 04. Verification gates (in order; each must pass and be logged with its label)

| # | Gate | How | Label |
|---|---|---|---|
| G0 | IR valid | `llvm-as` every module after every pass | built |
| G1 | Link clean | 0 undefined symbols; `readelf -l` segments outside the image window; `check_dup_defs.py` shows no unexpected differing duplicates | linked |
| G2 | Reaches lifted main | CHK markers / `[early]` markers print | executed |
| G3 | Help text byte-identical | `-h` stdout of the recomp vs the native x86 binary under qemu-x86_64, `diff` clean, same exit code | functionally tested (narrow) |
| G4 | Debug-log differential | headless run with verbose debug categories, normalized, vs native | functionally tested |
| G5 | Output-file parity | config/high-score files written at exit, byte-compare | functionally tested |
| G6 | Savegame parity | seeded new game, autosave on exit, several tick counts, strict compare | functionally tested |
| G7 | Android headless (qemu + bionic) | CI: the Linux oracle cases (version, startup, one gameplay sync case) under qemu-aarch64 + a real Android root whose library closure was checked; strict compare (OpenTTD: `qemu-smoke` + `parity_ci.sh`) | functionally tested (emulated bionic) |
| G8 | Device headless | human runs the APK; log shows the expected exit codes (`-version` 0; a deterministic run, e.g. a timedemo, with the same tic count as Linux) and, for OpenTTD, save check NON-EMPTY | device-run |
| G8b | In-app `.so` before the device (if in-app model) | ARM64 Linux host: dlopen the `.so` from a non-main thread with other threads running; `-version` + a deterministic run; the game's exit must not run the host's atexit handlers (`kit/scripts/test_wz_so.sh`) | functionally tested (hosted process) |
| G9 | Device interactive | frames shown, input usable for the game's controls, no crash at exit; human report + persistent log | device-run |
| G10 | Performance | measured with a stated method (frame times, CPU share), several runs; "faster than emulation" = the same oracle case under each engine, timed only when it PASSes, CPU time (`scripts/bench_engines.sh` in the skill) | benchmarked |
| G3D-1..4 | 3D (11 s5) | import inventory vs Khronos registry; apitrace / shader order on llvmpipe; llvmpipe frames with tolerance; device screenshots + log | functionally tested / device-run |
| GJ | JNI gate (every APK) | skill `scripts/check_jni.py`: every Java `native` has an exported symbol (A30), checked on the libraries inside the finished APK or bundle (A39) | built |
| GI | Import ABI check (before G7) | every import exists in bionic with the same prototype, `_chk` functions one by one (A37, A38) | built |
| GS | Packaged `.so` symbols (before G7/G8/G8b) | link every Android `.so` with `-Wl,--no-undefined`; run skill `scripts/check_so_symbols.py --root <bionic-root> <signed.apk>` on the `arm64-v8a` libraries unpacked from the finished package: every non-weak undefined symbol (functions, objects, TLS) resolves in its DT_NEEDED closure/root (A44) | built |
| GH | Host input rehearsal (before G8/G9, touch/motion games) | skill `templates/android-input/*.java` (or the project's equivalent): interleaved sensor/button states, gameplay-entry and rotation recalibration, tap between polls, no-input baseline; test the overlay hit map at 16:9, 20:9 and with a cutout inset (A45-A49, T37) | functionally tested (host) |
| GP | Play bundle (17) | `kit/android-play/scripts/verify_bundle.sh`, then G7 from the `.aab` | built / executed |
| GU | Converted Unity data (15 s4c) | `kit/unity-swap/checks/`: no emptied object, every streamed reference readable, sprites unchanged, every level drawn and looked at | functionally tested |

## Commands that worked (OpenTTD)
- Native reference under qemu (needs the original's `lib/` dir):
  `LD_LIBRARY_PATH=<orig>/lib qemu-x86_64-static ./openttd-x86 -v null -s null -m null -d misc=3`
- Recomp (Linux build): from `build/run/`: `qemu-aarch64-static -L <aarch64 sysroot> ./openttd-recomp -h`
- Seeded game: `-v null:ticks=N -s null -m null -g -G 12345` with `autosave_on_exit=true` in the config;
  compare `~/.local/share/openttd/save/autosave/exit.sav`. Pin XDG/HOME dirs so both sides read the same config.
- Strict savegame compare: `scripts/sav_cmp.py A B` (decompress, equal length, per-chunk diffs).
  **Do not use `sav_diff.py` as a gate: it reported 0 diffs for an empty file.**
- CI gate: `scripts/parity_ci.sh` (env PIE QEMU ROOT LIBDIR GAME ORIG TICKS): fails on empty file, length or tag
  mismatch, or any diff outside the known nondeterministic field.

## Normalization rules
- Compare `openat` order and debug lines, not syscall-level seeks: glibc block-aligned seek patterns differ between
  x86 and aarch64 glibc.
- Known benign extra lines (environment): "No certificate files" (sysroot without a CA bundle).
- OpenTTD's DATE chunk bytes 379..410 differ between two native runs: exclude only that range, and prove it with a
  native-vs-native comparison first.

## False passes seen (guard against each)
- An exit code read through a pipe (`| head`) was the pipe's, not the binary's.
- A 0-byte save "matched" (thread body skipped; diff tool did not check emptiness).
- A gate that only checks "exit 0" passed while the save file was empty.
- Docs claimed parity at 4 tick counts while only 1 had been run: every claim needs a DEVLOG entry with the command.
- A savegame equal after 1 tick mostly tests world generation; run hundreds/thousands of ticks too.
- A G7 step with `continue-on-error` on the root download passes silently when the root artifact expired: read the log;
  "skipped" is not "passed".
- A status table claimed lifted fps "measured, see DEVLOG"; nothing was there (T11).
- A device timedemo of 32.97 fps on the S23 vs 317 fps on a server core: one cold run, 1.06 realtics per tic; do not
  quote a device fps without a repeated, warm, stated method.
- A demo playback (`-timedemo`) finishing with the same game-tic count does **not** prove gameplay sync: Doom continues
  playing a demo file to its end even after simulation desync. Always verify mid-demo savegames or frame hashes.
- Editing harness scripts while a parallel sweep runs corrupts in-flight runs (bash reads scripts incrementally);
  snapshot both the candidate binary and harness scripts per sweep.

- An app-emulation run "passed" on an old binary because the harness defaulted to a stale build output (T17), and an
  APK "built" from stale classes after a swallowed compiler error (T18): print the hash of what actually ran.
- The scripted path covered one game mode; the device crashed in another (T19). A device-build gate lists the modes
  entered in the emulated app.

- G7 passed 4/4 from the APK and build 1 still died on the device: the emulated rig loads the `.so` with a C harness
  and never runs SDL's Java (A30). Static JNI gate on every APK.
- Offscreen llvmpipe runs never have mouse focus, so a phantom-cursor edge-scroll (A31) cannot show on the host;
  "3D is black on the device" was the camera, not the renderer.
- "60 FPS" on the device was the vsync cap, not performance; a capped number is not a benchmark.
- A one-engine speed claim: the emulator that could not run the workload gets "no number" (T21).
- "0 errors, all textures converted" passed while 5,749 meshes in the same file were gone (T29, U12); "17,338 shaders compile" passed with a container the
  player could not use (T31, U8). Check the consumers, and compare with a file from the original tool chain.
- A `-shared` `.so` linked and passed the host in-app dlopen while an object defining the hidden TLS x87/register bank (`fptop`, `st*`, `fpu_cw`,
  `fpu_sw`) was missing; glibc accepted it, bionic's `dlopen` did not (A44). Run GS on the packaged libs, not the build tree.
- A "working" menu pad that worked for one arrow or one button: a sensor callback shared the same key array (A45), window vs local coordinates missed
  under a cutout (A46), or tilt kept driving menus (A47). Test every interleaving/coordinate case on the host, then read the first device log.
- Tilt tested in one grip/rotation only: a baseline captured at launch in the launcher pose became constant LEFT+DOWN in the race (A47). Test starting
  gameplay from a different pose and after a rotation change.
- A crash line at the end of the log treated as a gameplay crash when it was only the `atexit`/static-destructor teardown after the game exited (W31).
  Ask whether it happened while playing or when leaving, and keep teardown faults separate.

## Oracles that found the deep bugs
- Bisect game configuration (disable towns/industries/trees) to find which subsystem diverges.
- RNG trace: hook the game's random function on both sides (native via ptrace, recomp via `RECOMP_RNG_TRACE`), compare
  draw index and call site; the first mismatching call site names the function.
- Call-count diff of a downstream function, then an instruction-level trace of one call: native single-step rip trace
  vs per-instruction IR hooks; first differing branch = the defect.
- Force-interpret a suspect function: if the result changes to match native, the lift is wrong there (cross-validates
  the interpreter too).
- **Function-level differential fuzzing** (`projects/chocolate-doom/scripts/fuzz_fn.py`): map the original x86 binary at
  `B`, invoke eligible functions natively (or under `qemu-x86_64`) vs lifted ARM64 functions on identical register +
  memory states, compare GPRs/XMM/memory bit-for-bit. Caught L25 (`idiv` zext divisor) in isolation.
- **Display frame-hash oracle** (`projects/chocolate-doom/scripts/framehash_shim.c`): `LD_PRELOAD` wrapper on the
  backend-independent blit (`SDL_LowerBlit`) hashing every 8-bit frame + palette with FNV-1a 64; works on the lifted
  binary without runtime hooks via `dlsym(RTLD_NEXT)` + `dlopen(..., RTLD_NOLOAD)`.
- **Static IR/object gates**: `check_dup_defs.py` (L21, IR + linked objects, no `--allow-multiple-definition`) and
  `check_estack.py` (L6, CFG estack balance `+8` at every reachable `ret`) run in `lift_chunks.py`.

- **Lockstep game hash logs** (WZ, v0.7): RTS games with multiplayer lockstep log a per-tick sync hash
  (`--debug` `DataHash` lines) and support replays; a recorded replay run headless (`--headless --autogame
  --loadreplay`) plus the end-state table is a strong, fast, render-free G6. Ask Phase 0: does the game have a
  replay/demo format and a desync checker? Use it before inventing an oracle.

## Games whose x86 reference is not deterministic (v0.5, Dwarf Fortress)
DF worldgen with all four seeds pinned still differs run to run on x86 (thread timing): 10 runs, 10 distinct
histories, 1-24 differing lines out of ~97. Procedure: run the x86 reference >= 5 times, record the pairwise diff
distribution per output file, then accept a lifted run only inside that band; flag runs outside it for a larger
sample. Check that the reference actually used the intended config first (R17: DF ignored `./prefs/` and silently
used defaults). For interactive games without a replay format, the gate is scripted input + captured frames at
checkpoints (title, menus, game screen) plus "no fatal signal", labelled executed, not functionally tested.


## Pre-device gates for interactive Android builds (run 9, Hamsterball)
Four phone rounds (dlopen failure, dead pad buttons, sticky LEFT in menus, constant down-left drift in races) all belonged to two checks that can run
on the build host in seconds:
```sh
# 1. Packaged symbols against real bionic, after the signed APK exists
python3 scripts/check_so_symbols.py --root "$ANDROID_BIONIC_ROOT" build/android/game.apk
# 2. Input state machine, no Android imports
javac -d /tmp/input-test templates/android-input/*.java && java -cp /tmp/input-test InputContractTest
```
Then add the project's own glue tests: overlay hit rectangles in the view's local coordinates at the phone aspect ratios/cutout insets, and a no-input
baseline for tilt. A host pass is labelled functionally tested (host); it does not replace G9, it makes the first device build test only the touch
hardware, panel and feel. Details: 07 s12f, 08 s3c, 06 A44-A49/T37.
