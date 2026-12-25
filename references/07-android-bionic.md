# 07. Android / bionic: running a statically recompiled glibc x86-64 binary on a phone

Labels: **built**, **qemu-emulated** (qemu-user on a real bionic userland), **device-run** (human ran it on the phone and
sent the log), **benchmarked** (never claimed so far).

Status (Chocolate Doom, 2026-12-03): G7 3/3 under qemu + real Android 14 bionic in CI; G8 headless PASS on the S23
(exec'd PIE); G9 partial: the game **plays inside the app process** as a `.so` loaded by SDLActivity (real SDL video,
owner's report), touch controls poor, audio off.

Status (OpenTTD, 2026-11-29): headless run device-run (exit 0, saves NON-EMPTY); video and touch device-run (Play mode,
640x360, frames via shared memory); Options menu crashes on device only (`NOT_REACHED` in gfx_layout.cpp, open);
no audio; threads limited (08). CI gates (qemu-smoke + parity) were last green before the artifact-quota outage.

## 1. Process model on Android (decision record)
- Loader (`android-diag/recomp_loader.c`, JNI in the app): extracts assets to `filesDir`, then fork+exec of
  `libopenttd_exe.so` (the PIE, shipped in `jniLibs` with `useLegacyPackaging = true` so it is extracted to disk and
  executable) with `LD_LIBRARY_PATH=<nativeLibraryDir>`, `HOME=<filesDir>`, XDG dirs, `RECOMP_SEGV=1`,
  `RECOMP_DUMP_MAPS=1`; stdout+stderr on a pipe into `recomp.log` and logcat tag `RECOMP`.
  Two modes: headless gate (`-v null:ticks=30 -s null -m null -g -G 12345 -d misc=3`, autosave on exit, then
  `SAVECHECK` of `exit.sav`) and Play (`-v sdl:no_threads -b 32bpp-optimized -r 640x360 -s null -m null -g -G 12345`
  with `SDL_VIDEODRIVER=dummy`, `RECOMP_FRAME_SHM`, `RECOMP_INPUT_FIFO`,
  `RECOMP_WATCHDOG=1`, profiler only if `filesDir/profile.on` exists). Java side: `LogActivity` (log, Share,
  Prev log), `GameService` (runs the loader in its own process), `GameActivity` (SurfaceView + touch, see 08).
- The game runs in a **fresh fork+exec'd PIE process**, not inside the ART app process. Reason: the lifted code needs the
  original x86 data image mapped at its original virtual addresses (`0x400000..~0x3f0e168`), and ART's Java heap
  (`0x2000000-0x12000000` on the S23) sits inside that window in every zygote-forked app process. A freshly exec'd native process
  has no such mapping.
- That reason holds only for a **low** image window. **Chocolate Doom (2026-12-01..03) took the other branch**: the PIE
  image was rebased to `B = 0x2000000000` at lift time, a probe (`mmap` with `MAP_FIXED_NOREPLACE` over
  `[B, B + span)` inside the ART process) reported it free on the S23, and the game then ran **in-app**:
  - `libchocolate-doom.so` (same objects as the PIE, `-DCD_SHARED_OBJECT`) ships in `jniLibs`; `InAppActivity extends
    SDLActivity` returns `{"SDL2", "chocolate-doom"}` from `getLibraries()` and SDLActivity calls the `.so`'s `SDL_main`
    on its SDL thread. Real SDL video and touch; no frame sharing, no input FIFO, no exec.
  - `DT_PREINIT_ARRAY` is ignored by dlopen, so the `.so` maps the image in `constructor(101)` and runs the x86 init
    from `SDL_main` (A15). Only `SDL_main` is exported (version script, R3).
  - Inside the app: no libc `exit()` (A13), no fatal SIGSEGV handler (ART owns it, A14), stdout/stderr dup2'd to the
    persistent log (A14), HOME/XDG set with SDLActivity's `nativeSetenv` in `getArguments()` (before `SDL_main`) for the POSIX
    `SDL_GetPrefPath` fallback.
  - Keep the exec'd-PIE headless gate in the same APK: it is the clean G8 and a fallback if a device's ART layout
    ever covers B.
  - Pre-device test without an emulator on any ARM64 Linux host: build the `.so` for glibc and dlopen it from a
    non-main thread in a hosted process with extra threads running (`kit/scripts/test_wz_so.sh`).
- OpenTTD (low VMAs): the exe is a PIE with `-z text` (no TEXTREL), exec'd as above.
- The Java app (`LogActivity` / loader `.so`) only extracts assets, execs the PIE with stdout+stderr on a pipe, forwards the
  log to the screen and logcat, and reports `RESULT game process exited, code=N` or `KILLED by signal N`.
  If no `RESULT` line appears, the child is still running or the log was copied early; do not read it as a crash.

## 2. The qemu-user + real-bionic rig (device-free verification loop)
Purpose: reproduce device crashes in seconds on a CI runner or a sandbox, so phone cycles are only spent on things qemu cannot cover.
- **Root completeness (Chocolate Doom)**: the root needs every library in the NEEDED closure of the app's native libraries.
  libSDL2 -> libandroid -> libharfbuzz_ng -> `libicu.so` lives in the `com.android.i18n` APEX, which the OpenTTD root
  never extracted (212 libraries, 2 missing). `projects/chocolate-doom/android/check_bionic_closure.py ROOT` lists them;
  `.github/workflows/chocolate-doom-bionic-root.yml` extracts runtime + i18n APEXes and fails unless 0 are missing.
  Put `/apex/com.android.i18n/lib64` on `LD_LIBRARY_PATH`. The linker's linkerconfig warning comes in two spellings
  (`WARNING: linker: ...` and `linker: Warning: ...`); filter exactly that line, both forms.
- **Bionic root**: workflow `bionic-root.yml` pulls the official arm64 Android emulator system image
  (`system-images;android-34;default;arm64-v8a`), unpacks GPT -> super image (`scripts/lpextract.py`) -> `system` partition, and
  tars a minimal root (`/system/bin/linker64`, `/apex/com.android.runtime/lib64/bionic`, `/system/lib64`). Artifact `bionic-root`.
  Copy `linker64` into `system/bin/` as a real file, not a symlink, or qemu cannot find the interpreter.
- **ARM64 host, no qemu (Dwarf Fortress, v0.5)**: run Android's own linker64 directly:
  `LD_LIBRARY_PATH=$ROOT/apex/com.android.runtime/lib64/bionic:$ROOT/system/lib64:$ROOT/apex/com.android.i18n/lib64:<app libs>
  $ROOT/apex/com.android.runtime/bin/linker64 <pie>` on the Linux kernel. Native speed (DF worldgen 102 s vs > 15 min
  under qemu), same bionic code as the device. `projects/dwarf-fortress/android/run_bionic.sh` (MODE=native|qemu) and
  `emulate_app.py` (stand-in for the Activity: same env, FIFOs, frame file). The root can be built without root/sudo:
  GPT -> super -> system ext4 read with `debugfs`, plus the runtime and i18n APEX payloads.
- **qemu**: `qemu-aarch64-static` v7.2.0-1 (multiarch release asset; Ubuntu 22.04's package works too).
- **Command** (from the directory that holds the assets):
  ```
  qemu-aarch64-static -B 0x4000000000 -L /path/root \
    -E LD_LIBRARY_PATH=/path/lib:/apex/com.android.runtime/lib64/bionic:/system/lib64 \
    -E HOME=$PWD -E RECOMP_SEGV=1 ./openttd-pie -v null -s null -m null -d misc=3
  ```
  - **`-B 0x4000000000` is mandatory.** Without it the guest image window collides with qemu's own host heap and qemu dies with
    `malloc_consolidate(): invalid chunk size` long before the game code is the problem. `-B` moves the guest address space base.
  - The bionic linker prints a harmless `failed to find generated linker configuration` warning.
  - A passing headless run takes under a minute (about 40 s under qemu on a CI-class core).
- **Localizing a crash**: `-d exec,nochain -D file` plus a ring buffer of the last N translation blocks before the fault, then
  symbolize each pc with `nm -n` on the **unstripped** PIE (guest base `0x5500000000` with this `-B`). Tracing is slow
  (15+ minutes for a full run) and can livelock in bionic spin loops, so use it only on short windows. `qemu -strace` is much cheaper and
  shows the last syscalls, signals and `mmap` addresses; it found the exit-time crash (section 8) in under a minute.
- **PLT stubs**: decode a PLT stub to its libc symbol (`pltsym.py`-style: read the stub's GOT slot, find the matching `.rela.plt`).
- **Limits**: qemu-user does not deliver every signal the way the kernel does (a handler for a fault inside libc teardown never ran),
  it is not a performance reference, and it cannot judge GL/Surface/touch behavior. Emulated bionic userland is not the device.
- **CI gate**: `.github/workflows/qemu-smoke.yml` runs automatically after each successful `build-apk` (or by dispatch with a
  `build_run` id). It downloads `pie-unstripped` and the APK artifact from that run (needs `permissions: actions: read` for cross-run
  downloads), stages assets, runs the command above, and **fails unless**: exit code 0, `x86 main() returned rc=0` present, no `FATAL`,
  no `uncaught target signal`. A first dispatch failed only on a missing `actions: read` permission, not on the build.

## 3. Pre-main ordering rule (preinit)
The x86 image slots (stdout/stderr/`environ` copies etc.) live inside the mapped image window. Anything that touches them before the window
exists crashes at a tiny address (device log: `[early] FATAL sig=0xb addr=0x3ca5740`). Required order in `preinit_map_image`:
1. map the x86 image, 2. `apply_dyn_copies` (fill slots from the real libc), 3. only then `dlopen` the C++ runtime (`libgnustdcxx.so`),
4. `apply_dyn_copies` again (the C++ runtime's own symbols, e.g. `std::cout`, now exist).
Before step 1 use only `dprintf(2, ...)` or a raw `write` syscall; never `stdio` (it reads the unmapped slot). A `.init`/constructor
tracer object linked first (`0_early.c`: markers `preinit_array #1 reached`, `constructor(101)`, `main() entered`, plus a fatal-signal handler
printing pc/lr/sp/x0/x1) makes the next failure self-locating; keep it.

## 4. Symbol binding on bionic: RTLD_NEXT, and hidden ABS exports
- **`RTLD_DEFAULT` vs `RTLD_NEXT`** (crash 1): the dynamic-symbol resolver `recomp_dlsym` used `RTLD_DEFAULT`, which finds the exe's *own*
  exported ABS symbols (`stdout`, `stderr`). `dyn_copies` then copied code bytes over the x86 stdout/stderr slots. Use `RTLD_NEXT` so lookups
  skip the executable and hit libc/libgnustdcxx. Rule: a resolver inside the exe must never resolve against the exe.
- **ABS symbols must not be in `.dynsym`** (crash 3): `dyn_exports.S` defined `stdout`/`stderr` as `SHN_ABS` global symbols so lifted code could
  link against them. **bionic adds the load bias to `SHN_ABS` dynamic symbols** (glibc does not). So once the PIE is loaded at a bias, libc-internal code
  (for example `perror`) and the C++ runtime bound to the exe's `stdout` and read code bytes from `abs+bias`. Fix: every `.globl` in `dyn_exports.S`
  is followed by `.hidden`, so the symbols link statically but are not exported. Check with `readelf --dyn-syms`: no `ABS` entries.
- Prebuilt-runtime consequence: after hiding, libc/libgnustdcxx use their own `stdout`, and the lifted side keeps a copy in the x86 slot filled by `dyn_copies`.
  `std::cout` in the x86 image is only a shallow snapshot of the C++ runtime's `cout` (known limitation).

## 5. The C++ runtime (`libgnustdcxx.so`) on bionic
- Why: the x86 binary statically embeds nothing of libstdc++; it imports glibc-ABI libstdc++ symbols (`std::__cxx11::...`, `std::condition_variable`, ...).
  bionic has no libstdc++ and NDK libc++ has a different ABI. We build GCC 13.2 `libstdc++-v3` with NDK clang (workflow `build-libstdcxx.yml`).
- Build notes: `os/gnu-linux` config, glibc ctype masks (`ctype_compat.o`; the x86 code reads glibc-format ctype tables), `-mno-outline-atomics`
  (outline atomics need `__aarch64_have_lse` from libgcc, absent on bionic), compiler-rt builtins merged into `ctype_compat.o`, `gthr-default.h` copied in,
  floating `from_chars/to_chars` and C++20 tzdb blanked.
- **Gthreads must be on** (crash 2): a build without gthreads compiled `std::condition_variable`/`std::thread` to stubs that call `abort()`;
  qemu showed an abort in `_ZNSt18condition_variableC1Ev`. Verify with `nm -D` that `_ZNSt18condition_variableC1Ev` and `_ZTINSt6thread6_StateE` are exported.
- Bundle `libc++_shared.so` as well (device run #1 failed before main without it).

## 6. Struct layout and ABI shims (x86 glibc layouts, not bionic)
The lifted code reads x86-64 glibc structure layouts with x86 offsets. Every shim must emit those layouts:
- `stat`: x86-64 is 144 bytes with different field order than aarch64 (`__xstat/__fxstat/__lxstat` shims convert).
- `ctype` tables (`__ctype_b_loc` etc.): glibc bit masks, 384-entry tables indexed from -128.
- `O_*` flags: x86-64 values for `O_DIRECTORY/O_NOFOLLOW/O_DIRECT/O_LARGEFILE` differ from aarch64 and must be translated before `open`.
- `pthread_*` objects: glibc x86-64 `pthread_mutex_t` is 40 bytes, attr 56; the code allocates them inline, so shims keep a native object behind a
  magic-tagged pointer slot.
- **signal/sigaction** (device-relevant): the x86 code passes a glibc-x86 `struct sigaction` (`handler, mask[16 longs], flags, restorer`) and its handlers are
  *x86 VMAs*, which the kernel cannot call. Raw pass-through to bionic misreads the struct and installs garbage. Shim (`glibc_shims.c`): honor
  `SIG_IGN/SIG_DFL`, accept and drop any real handler, return a zeroed old-action. This is a deliberate deviation: OpenTTD's crash-log handler is not installed,
  so our own fatal-signal handler stays active.
- Known open layout risks: `jmp_buf` size (glibc x86 200 B vs bionic), inlined `FILE` access, glibc `pthread` struct sizes in other users.

## 7. Diagnostics that must stay in the product
- **Async-safe fatal handler**: one built only from raw `svc` write syscalls (no libc, no TLS, no stdio): prints signal, `si_code`, fault address, pc, lr, sp,
  `tpidr_el0` and x0-x30, then `exit_group`. A handler that calls `fprintf` can itself fault when TLS or the stack is the corrupt thing. Use `SA_ONSTACK` with a
  `sigaltstack`. Install it before the first lifted code runs, and keep the game from replacing it (section 6).
- Checkpoint markers `CHK0..CHK5` around map/fixups/TLS init print `environ[0]` so memory corruption in startup is bracketed.
- Log: `[recomp] ...` lines through `dprintf(2, ...)`, mirrored to the app log screen.
- Symbolizing: ship the unstripped PIE as a separate CI artifact (`pie-unstripped`, `openttd-recomp-pie.xz`); the device runs the stripped copy. Offset = pc - load base.

## 8. Exit-time teardown crashes under bionic (RECOMP_ATEXIT)
Symptom (device log #7): everything fine through `main() entered`, then `KILLED by signal 11` after main. Cause (observed with `qemu -strace`): the game finished,
saved `hs.dat`/config, returned from `main`, and libc's `exit()` ran the lifted static destructors / `atexit` handlers, one of which faulted. The exact destructor was not
isolated. Pending-work note: this is the interaction of lifted static-destructor lists with bionic's `exit()`.
Fix, a deliberate deviation recorded here: right after the x86 `main()` returns, print `[recomp] x86 main() returned rc=N`, `fflush(NULL)` and `_exit(rc)`.
`RECOMP_ATEXIT=1` restores normal teardown for debugging. Game state is already saved when `main` returns; destructors that would flush other buffers are skipped.

## 9. Asset staging checklist (the game aborts without these)
Each of these was missing at some point and each produced a distinct failure:
- `data-image.bin` (the x86 data segment image, xz in the repo; unxz in CI).
- **`text-image.bin`** = original ELF bytes `[0, 0x148f000)`, loaded at `0x400000`, **required by the interpreter fallback** (`interp.c` opens it relative to the working directory;
  missing it printed `text-image.bin: No such file or directory` then crashed on the first interpreted pc).
- `lang/*.lng` and the base sets under `<HOME>/.local/share/openttd/baseset/` (symlink `lang` and `baseset` there from the extraction dir): OpenGFX (`opengfx-7.1/`),
  **plus** `no_sound.obs`, `no_music.obm` (the "NoSound/NoMusic" sets: without them startup stops with `Failed to find a sounds set`), `openttd.grf`, `opntitle.dat`,
  `openttd.32.bmp`, and the `OpenTTD-*.ttf` fonts. Do not stage `orig_*` sets without their `.cat` data: the scan logs hundreds of "File is missing" lines.
- Set `HOME` to the extraction dir; OpenTTD derives its personal/config directories from it.
- `__bionic_open_tzdata: couldn't find any tzdata` is harmless in qemu (the root has no tzdata) and on the device falls back to UTC-style behavior.

## 10. Unresolved-import triage (read the first `[game]`/`fixup:` lines of every new build)
| Message | Meaning | Action |
|---|---|---|
| `_ITM_registerTMCloneTable`, `_ITM_deregisterTMCloneTable`, `__gmon_start__` unresolved | Weak hooks of glibc's crt startup (transactional memory, gprof). Never called in this binary. | Ignore. |
| `fixup COPY: _ZNSt7codecvtIwc...2idE`, `...IDic...2idE unresolved` | `codecvt<wchar_t>`/`<char32_t>` facet-id statics from libstdc++. Used only by wide-char locale paths. | Ignore until a wide-locale path crashes. |
| `import: __gcc_personality_v0 unresolved` | The C-language exception personality routine. It is referenced from the x86 `.eh_frame` CIEs, not called by lifted code, so the unresolved symbol is not itself a fault. | **Not a shim problem.** See below. |
**Exceptions are a design limit, not a missing symbol.** Native unwinding walks ARM64 frames of lifted functions, which carry no x86 LSDA and no catch tables.
So a C++ `throw` that must be *caught* by lifted code cannot work by providing `__gxx_personality_v0`/`__gcc_personality_v0`: `abort_stubs.c` aborts loudly
instead (by design). Landing pads were also decoded into neighboring functions (DEVLOG, "EH landing pads"). Unwinding through lifted frames needs its own mechanism:
the proposed bounded design is to wrap the small number of lifted functions that contain a *catch* (from LSDA call-site tables), `setjmp` in the wrapper, make `__cxa_throw` longjmp to the nearest
wrapper and resume at the x86 landing pad through the interpreter on the saved estack, skipping cleanup-only pads (leaks). It is designed, not built. Treat any `abort` naming a personality
or `_Unwind_*` stub as a throw that needs this.

## 11. The TEXTREL gate
bionic (and Android 6+ policy, enforced by the loader) refuses `DT_TEXTREL`. The CI PIC rebuild (clang-14, `android-pic/ci_pic_build.sh`) compiles every chunk with `-fPIC`,
links the exe with `-z text`, and runs a gate that fails the workflow if `readelf -d` shows `TEXTREL` or the PIE is missing (`pic/GATE_FAIL`, final step `test ! -f gate-failed`).
Absolute address constants in hand-written assembly (`.quad sym` in tables) need `-fPIC`-clean forms (`R_AARCH64_RELATIVE` in `.data.rel.ro`), not text relocations.

## 12. Packaging and delivery lessons (phone is the only install target)
- Build the APK in CI (GitHub Actions) with the NDK; keep the unstripped PIE as a separate artifact for symbolization.
- Artifact zips: GitHub wraps every artifact in a zip. The first artifact (`recomp-android-diagnostics`) bundled the APK with ~100 log files; the owner could not find the APK
  on the phone. Then a 135 MB zip containing only the APK (`install-apk-only`) **could not be extracted by the phone's built-in unzip** ("couldn't extract file, error unknown").
  Conclusion: do not rely on a phone zip tool for a 100+ MB payload.
- **Raw release asset**: the workflow ends by deleting and re-creating a prerelease with tag `nightly` and uploading `openttd-recomp.apk`.
  The stable link is `https://github.com/<owner>/<repo>/releases/download/nightly/openttd-recomp.apk`. Needs `permissions: contents: write`.
  **For a private repo that URL returns 404 unless the browser is signed in as a collaborator**; an anonymous download needs a public repo or another host, which is the owner's decision.
- The APK is a debug build (`app-debug.apk`, `jniLibs useLegacyPackaging = true` so the exe is extracted to disk and can be exec'd). The launcher icon may not show on Samsung One UI
  (open via Settings > Apps if so).
- Each build prints exact identifiers in the report: workflow run URL and artifact id, never "the latest".

## 12a. Game data: the app fetches it (rule 21)
Asking the owner to copy 2 GB by hand was the weakest step of runs 5-10. `kit/android-download/` replaces it: one zip on a server, a list of byte ranges and
hashes in the APK, one HTTP range request per file. That needs no second copy of the zip on the phone, resumes inside a file and can repair a single
damaged file. A foreground service of type `dataSync` keeps it alive with the screen off; without one, Android stops the process minutes after the app is left.
Test the plain Java class on the host against a server that misbehaves: that found files in subfolders failing forever and being reported as "no connection".

## 12b. Stock SDL2 (2.30.x) in an Android app, from the Chocolate Doom CI rounds
| Symptom | Cause | Fix |
|---|---|---|
| `Failed to initialize video: Application didn't initialize properly, did you include SDL_main.h` | no Java glue called `SDL_SetMainReady()` (exec'd process) | call it via dlsym at runtime init on bionic (A16) |
| `Failed to initialize video: dummy not available` | SDL's Android build has only the android video driver | add `src/video/dummy/*.c` and `-DSDL_VIDEO_DRIVER_DUMMY=1` to SDL's Android.mk (A17) |
| SIGSEGV with pc 0 in `SDL_CreateRenderer(window, -1, ...)` | GLES renderer tried first on a window without GL | `SDL_RENDER_DRIVER=software` when the driver is dummy (A18) |
| every SDL import "missing" | dlopen of libSDL2 failed deeper in its closure | print every dlopen error in the missing-import fatal; closure check (A19) |
| keyboard game unplayable | SDLActivity maps touch to mouse | on-screen control overlay sending SDL key events (08 s3) |

The APK's SDL2_mixer, libsamplerate, libpng and SDL2_net are not built by SDL's android-project: bundle them before
enabling audio or screenshots.

## 12c. Exec'd game process with Android SDL (v0.5, Dwarf Fortress)
- The exec'd process has no JVM: SDL's Android code calls JNI on thread setup, audio priority, focus-loss, internal
  storage path and relative `SDL_RWFromFile` (APK assets) -> crash (A22). Build SDL from its source lists with the
  dummy video driver and the no-JVM patch (`projects/dwarf-fortress/android/build_sdl_android.sh`, `patch_sdl_nojvm.py`).
- Toolchain on an ARM64 Linux host (no x86 NDK binaries): system clang-14 + lld + NDK r27c sysroot + compiler-rt,
  API 29 for native ELF TLS (`android/ndk_env.sh`). Lifted chunk objects from the Linux build link unchanged.
- APK without Gradle (`android/build_apk.sh`): javac + d8 + aapt2 + zipalign (x86 build-tools under qemu-x86_64) +
  apksigner; `extractNativeLibs=true` so the game binary can be exec'd from `nativeLibraryDir`.
- I/O between app and game: frames via a shared file (`RECOMP_FRAME_SHM`, header + seqlock counter), text input
  commands via a FIFO, PCM via an audio FIFO into an AudioTrack.
- Delivery of a proprietary game: no public release. A 141 MB APK exceeds GitHub's 100 MB file limit and the release
  API needs a token; an SSH deploy key can push it as a Git LFS file on a private branch (download signed in, delete the
  branch after install). Dropbox/Drive connectors cannot carry a binary that size.

## 12d. Device phase of an exec'd-process game (v0.6, Dwarf Fortress on the S23, builds 2-8)
What the owner's runs found, in order, and what to do from the first device build next time:
- **Preinit has no environment** (A24): pass paths through the preinit `envp`, never a build-host default.
- **Audio**: the game mixes into an audio FIFO (s16le stereo 44.1 kHz) and the app plays it with an AudioTrack. Log on
  both sides every ~10 s: bytes written/dropped and peak sample (game) and bytes read, peak, playback head (app). This
  split told "silent mix" (game peak 0) from "playback broken" in one log, and found that the game never asked for
  fortress music (R21).
- **Every missing file is a crash path** in SDL without a JVM (A22 correction): grep the data for every file the game
  can request in any mode and make each failure return the library's own "not found" code.
- **Controls** (08 s3): side columns in the letterbox bars, held keys for repeat, a mode switch for different control
  sets, never rely on the soft keyboard during play (it covers most of the screen).
- **Performance** is felt as "slow camera" and "zoom does nothing": ask the owner for the game's own FPS counter first
  (DF shows sim (graphics) fps); the cause was lock starvation (R19), then -O0 code (-O1: 2.7x main loop, half size).
- **Delivery** of each build: same debug key (install over the old one), Git LFS file on a private branch, sha256
  checked after downloading it back from GitHub; the owner installs from the GitHub web page while signed in.
- **Per-build checklist** before handing over: emulated app run from the APK itself (T17), every top-level mode entered
  (T19), compiler exit status checked (T18), sha256 recorded in the DEVLOG.

## 12e. In-app 3D game APK (v0.7, Warzone 2100; device-run on the S23, builds 1-6)
- Data the game mounts by real path (PhysFS archives): store it uncompressed under `assets/data/` with a
  `payload.txt` manifest (first line = payload id) and copy it to `files/data` on first run with a progress bar
  (`LauncherActivity`). Re-copy only when the manifest changes.
- Launcher in the main process, game activity in `android:process=":game"`: the game's `exit()` kills only its own
  process, the launcher with Log / Previous log survives.
- Seed the game's own config once with phone defaults (display scale, GLES backend, FPS counter on, no UPnP) and offer
  "Reset settings".
- APK-faithful G7 for an in-app `.so`: extract libs + assets from the APK, cross-compile the dlopen harness for bionic,
  run it under the root's `linker64` and point the existing oracle script at it (`android/run_apk_bionic.sh`).
- **Delivery > 100 MB without LFS**: a prerelease asset in the private repo (REST `POST /releases`, then
  `uploads.github.com/.../assets?name=`), downloaded back with `Accept: application/octet-stream` and sha256-checked:
  `deliverables/pipeline-skill/scripts/deliver_private_release.sh` (refuses a public repo). One tag per build
  (`wz-apk-buildN`) so the owner can always say which build they ran.
- **Device build 1 must already contain** (each cost WZ one device round):
  - stderr -> log file from the *first library constructor*, early markers, in-app fatal handler that logs native pc
    + lifted pc + x86 registers and then **chains** to the previous handler (libsigchain lets ART claim its own faults
    first, so this is safe), `System.loadLibrary` bracketed by log lines, uncaught Java exceptions logged (A29);
  - the launcher (main process) appends `ActivityManager.getHistoricalProcessExitReasons` for `:game` (reason, status,
    description, printable strings of the tombstone from `getTraceInputStream`) to the log on resume - the owner
    then sends one log that includes the native crash;
  - `check_jni.py` passed on the APK (A30); a Java patch for SDL classes whose natives are absent
    (`HIDDeviceManager.acquire` -> null when libSDL2 has no hidapi);
  - the virtual cursor parked in the view centre at startup (A31); the platform audio backend linked (A26);
  - a Log viewer showing head + tail of the log with Copy/Share, and "Previous log" (the game rotates its log).
- Libraries with Android-specific behaviour behind a normal API (PhysFS argv0 as `PHYSFS_AndroidInit*`, A27;
  openal-soft backends, A26): read their Android `#ifdef`s before linking them for an app.
- Display: `preferredDisplayModeId` = the fastest mode at the current resolution (log requested/previous Hz and the
  mode actually granted). Device-run on WZ: 120 FPS on the S23, but only with power saving off - Samsung power saving
  caps the panel at 60 Hz (T23); ask the owner about it before chasing a 60 FPS cap. Settings that the game reads at
  start need the game process restarted.
- Owner feedback loop that worked: one step per message, the build tag + sha256 in the message, the owner sends the
  Log -> Share text or a screenshot, the agent logs it in the DEVLOG with `device-run` before changing anything.

## 12f. First-device-build static gate: undefined and TLS symbols (run 9, Hamsterball; companion gate GS)
- **Symptom (v1.0 build 1, owner's ARM64 phone):** `dlopen failed: cannot locate symbol "fptop" referenced by libgame.so` before the game ran.
  Cause: the Android build compiled `src/*.c` and `src/w32/*.c` but not `src/globals32.ll`, the hidden `thread_local` x87/register bank
  (`fptop`, `st0..st7`, `fpu_cw`, `fpu_sw`). The host Linux runner compiled it, and the shared `libgame.so` link succeeded because `-shared`
  allows undefined symbols by default. bionic resolves every non-weak undefined symbol at `dlopen`; glibc did not (A44).
- **Rule:** link every Android `.so` with `-Wl,--no-undefined` (the kit does), and run the skill's packaged-symbol gate on the signed APK/AAB
  **before** handing it to the phone:
  ```sh
  python3 scripts/check_so_symbols.py --root "$ANDROID_BIONIC_ROOT" build/android/game.apk
  ```
  It extracts `lib/arm64-v8a/*.so` from the package, walks DT_NEEDED against the real bionic root (including `apex/*/lib64` and `lib64/bionic`),
  and fails on any non-weak undefined function/object/TLS symbol that no loaded library defines (and on a missing NEEDED library). Weak undefined
  hooks are ignored. Useful flags: `--extra-dir DIR` for bundled libs, `--allow SYMBOL` for known gaps.
- **Why the packaged libs:** stripping/packaging can change what shipped, and the build tree may contain a different link. `check_bionic_closure.py`
  only answers "is every NEEDED library present"; this gate also checks symbols inside the libraries. The emulated bionic rig (G7) catches the
  same class if it actually dlopens the `.so`, but the static gate is faster and catches it even when G7 runs an exec'd PIE or a C harness.
- Hamsterball verification: `check_so_symbols.py` on the signed APK = 2 app libs, 213 needed libs, 64,553 defined symbols, PASS; on a deliberately
  incomplete aarch64 `.so` built with `__thread int fptop` = `UNRESOLVED libbad.so: fptop (TLS GLOBAL)`, exit 1.

## 13. Reporting rules that kept the project honest
- Never write "works" without the label: built / qemu-emulated / device-run / benchmarked.
- Device logs come only from the owner; a qemu pass is not a device pass (here both happened to agree).
- Deliberate deviations are listed, not hidden: the exit-time `_exit`, dropped signal handlers, skipped cleanup pads, null video/audio. No silent substitution of source recompilation or emulation for the translation.
- Misdiagnoses are recorded too (an early ordering diagnosis was partly wrong; the fix still needed `RTLD_NEXT` and `.hidden` found later through qemu).

## 14. CI and delivery details
- Workflows: `build-libstdcxx.yml` (GCC 13.2 libstdc++ for bionic, prebuilt into `prebuilt/arm64-v8a/libgnustdcxx.so`),
  `bionic-root.yml` (bionic root from the emulator system image), `build-apk.yml` (PIC rebuild of `ir/*.ll.xz` with
  clang-14 via `android-pic/ci_pic_build.sh`, link, TEXTREL gate, SDL2 android-project template as the APK shell,
  assets, gradle `assembleDebug`, release assets `nightly`/`openttd-recomp.apk` and `pie-latest`), `qemu-smoke.yml`
  (runs after each successful build-apk: headless gate + `scripts/parity_ci.sh`).
- Artifact quota: about 93 artifacts (5.6 GB) blocked every `upload-artifact` for 10+ hours even after deleting half.
  Use `retention-days`, prune early, and publish deliverables as release assets (separate store). Verify a release
  asset with sha256/`cmp` against the build output before handing it over.
- Print exact run ids, commit and asset ids in every report; never "the latest".

## 15. Open items
- Options-menu crash on device (A12 in 06): needs a device log containing the offending string, or a qemu run fed
  with the device's SDL mode list / fonts / locale.
- Audio (SDL audio needs threads: blocked by the register model). [OpenTTD; solved for later games by the lock]
- C++ exception catch support (section 10). [OpenTTD; built for WZ, 03 s5]
- `jmp_buf`/`FILE`/pthread layout audits; wide-locale facets; `x86_pthread_create` still passes raw x86 VMAs.
- Performance: nothing benchmarked; chunks mostly `-O0`.
