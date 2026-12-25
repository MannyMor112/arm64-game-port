# PROJECT_STATE: Hamsterball 3.6.B (Win32 PE32) -> ARM64 Android

Run 9 of the skill (v0.13), folded into v0.14 on 2026-12-25. Ground rule: port the shipped `Hamsterball.exe`, not source.

## Target

- `Hamsterball.exe`: 1,404,928 bytes, PE32/i386, image base `0x400000`, entry `0x4bb448`, relocations stripped, 173 imports,
  statically linked MSVC CRT, Direct3D 8 + DirectSound 8, BASS `.mo3` music, eSellerate licence shim.
- Full shipped game data (~449 files, ~20 MB) packaged in the app; no source recompilation.

## Labels reached

- **built**: host ARM64 runner `build/run/game`; Android `build/and/libgame.so`; signed `build/android/hamsterball-tilt.apk`
  (v1.3, 14,189,245 bytes, sha256 `b478d8c3e6c777fd32d8840209d5cb1608fa1fa62d38a4d4e7ac5a5dd74f7abf`, `apksigner verify: OK`).
- **linked**: Android `.so` against NDK r27c bionic + bundled SDL2 (GLES3/EGL, audio), `-Wl,--no-undefined`;
  `scripts/check_so_symbols.py` PASS on the packaged APK (2 app libs, 213 needed libs, 64,553 defined symbols).
- **executed** (host, native ARM64 Linux): initializes DirectInput8, DirectSound, Direct3D8, decodes/uploads full data, reaches
  menus and the 3D Warm-Up Race, renders arena/ball/HUD, responds to scripted movement input.
- **functionally tested** (host): race timer/score/ball movement with scripted LEFT; OGG decoder runs through lifted static CRT
  (61 primary DirectSound buffers + 341 duplicates; `Play` reached at race start). `templates/android-input/InputContractTest`:
  16/16 on host.
- **device-run** (owner's ARM64 phone): app launches, renders menus and the 3D race, and the on-screen menu pad works on v1.2;
  v1.3 recalibrates tilt on race entry/rotation and is built, final device confirmation pending. Audio output not confirmed.

## Decisions / defects fixed

| Area | Decision / fix |
|---|---|
| Lifter | Generic i386 PE lifter (`kit/windows/scripts/lift_pe.py`) + Win32 runtime from run 6b. Discovery hardened for no `.reloc`: full-byte code-VA scan, MSVC EH prologues (`push imm; push imm`), switch-table targets, setjmp continuation starts; fixpoint 5,926 functions, 0 unresolved (W25) |
| setjmp/longjmp | Host `_setjmp` keyed by guest frame pointer; longjmp restores guest `ebp/ebx/edi/esi/esp/eax`; guest return addresses as image VAs (W26) |
| CPU | SSE/SSE2/MMX/3DNow + 8/16/32-bit mul/div helpers; preserve EFLAGS.ID across CPUID so audio codec picks the right IDCT path (W27) |
| Filesystem | Case-insensitive guest path resolution (`ci_resolve()`) for Windows paths on case-sensitive Android/Linux (W28) |
| Graphics | Dedicated D3D8 COM + GLES3 fixed-function backend (different vtable/caps/FVF/T&L from D3D9): 239 slots from header, FVF `0x144`/`0x152`/`0x112`, BGRA->RGBA uploads, D3D8 defaults, cull mode (W29) |
| Audio | Real DirectSound8 COM device/secondary buffers mixed in SDL2 callback (44.1 kHz stereo S16); BASS `.mo3` remains a silent stub gap (W30) |
| Android process | In-app `.so` under SDLActivity (`SDL_main` + JNI), launcher unpacks `assets/gamedir.zip`, in-app log/share activity |
| Android symbols | First device build failed bionic `dlopen` on `fptop`: missing `globals32.ll` TLS/x87 bank object; fixed by compiling it in `build_bionic.sh`, linking `-Wl,--no-undefined`, and running `check_so_symbols.py` on the APK (A44, gate GS) |
| Input | Independent key banks (`w32_key_override` tilt vs `w32_key_hold` explicit keys) ORed in DirectInput poll (A45); `PadView.onTouchEvent` in local coordinates for hit tests (A46); tilt muted in menus, recalibrated on race entry/rotation (A47); release latching and pause clear (A48); transition logs from the first interactive build (A49, T37) |
| Exit | `atexit` static destructor null deref at process teardown logged as signal 11 after gameplay; teardown fault recorded separately (W31) |

## Gates

| Gate | Status | Label | Evidence |
|---|---|---|---|
| G0/G1 host | PASS | built/linked | chunks asm-clean; host link 0 unresolved; 5,926 functions |
| G2/G4 host | PASS | executed/functionally tested | menus, Warm-Up Race, scripted movement; OGG decode + DirectSound trace |
| GS packaged symbols | PASS | built | `check_so_symbols.py` on signed APK (after adding `globals32.o` and `-Wl,--no-undefined`) |
| GH input contract | PASS | functionally tested (host) | `templates/android-input/InputContractTest` 16/16 |
| G8/G9 Android | PARTIAL / device-run | device-run | v1.0 build 1 dlopen `fptop`; v1.1/v1.2 menus/race/pad on owner phone; v1.2 tilt drift; v1.3 recalibration built, final confirm pending |

## Open items

1. Confirm v1.3 race tilt behaviour on the phone and audio output.
2. `.mo3` background music: BASS shim returns success silently; decode/bundle MO3 or convert offline to OGG.
3. Performance: host render loop ~22-24 fps at 800x600 with CPU T&L/lighting; optimize per-frame light/material setup.
4. BASS/eSellerate paths outside music/licence stubs remain minimal.
