# PROJECT_STATE: Warzone 2100 4.3.3 -> ARM64 Linux -> Android (Galaxy S23)

Skill version used: 0.6; the run's lessons are folded into v0.7 (`deliverables/pipeline-skill/`, RETRO.md). Updated: 2026-12-09 19:10 UTC.
Purpose: run 4 of the skill — first 3D game (static SDL2 with dynamic API seam, GLES/Vulkan/null backends, multi-threaded C++, lockstep deterministic simulation; no existing Android port).

**Ground rule (AGENTS.md rule 1): port the shipped binary (`originals/extracted/usr/games/warzone2100`), never compile Warzone 2100 source.** Reading upstream source (`Warzone2100/warzone2100` tag 4.3.3) or Debian `-dbgsym` (`originals/dbgsym/`) is allowed only for human debugging, never as input to Stage A, `mini_lifter`, or any pass.

## Target (verified in Phase 0)
- **Packages & SHA-256 (Debian bookworm)**:
  - `warzone2100_4.3.3-3_amd64.deb` (4,173,760 B, `https://deb.debian.org/debian/pool/main/w/warzone2100/warzone2100_4.3.3-3_amd64.deb`): SHA-256 `2d33d0ff3f646f35d82cd48202a23e46f2f2373e0f94da3f9c809e8bdb8497fe`
  - `warzone2100-data_4.3.3-3_all.deb` (142,612,240 B): SHA-256 `53ad292569e0bf9d16de1642d13629f29ed5dfb68896787e4c65ac60edc07d3d`
  - `warzone2100-music_4.3.3-3_all.deb` (85,730,052 B): SHA-256 `d3b2c9f90ea5438d45d4aff18339a03ec808e1affa9dac91f7dad61cb15ee64e`
  - `warzone2100-dbgsym_4.3.3-3_amd64.deb` (55,508,688 B, debugging only): SHA-256 `4ccf360f77b77a4f76564573264e1711ddb0fe9ef39e3c433aba6244cb125727`
  - `libstdc++6_12.2.0-14+deb12u1_amd64.deb` (612,604 B): SHA-256 `5cd3171216d4ab0fc911cfe9c35509bf2dd8f47761c43b7f6a4296701551a24d`
  - `libgcc-s1_12.2.0-14+deb12u1_amd64.deb` (49,856 B): SHA-256 `3016e62cb4b7cd8038822870601f5ed131befe942774d0f745622cc77d8a88f7`
- **Shipped x86-64 binaries to lift (3 images)**:
  - **`warzone2100`** (`originals/extracted/usr/games/warzone2100`, 12,193,120 B, SHA-256 `91e30d21333fb534fc728b5cbba92b3954cc255f779bc0a2c90231b31f876a7f`):
    - ELF64 `ET_DYN` PIE (`FLAGS_1: NOW PIE`, `BIND_NOW`), stripped, entry `0xec250`, memsz `0x1234410` (~18.2 MiB), `.tbss` `0x210` B, `.text` `0x8f220..0x86d67e` (8,250,462 B), `.plt` `0x8c020..0x8f0c0` (16B stubs), `.plt.got` `0x8f0c0..0x8f210` (8B stubs).
    - Stage A: **1,939,928 insns** (`1,937,500` `.text`; est. ~610.5 MiB IR/copy -> chunked lift required), `21,005` FDEs, `1` uncovered real `.text` range (`0xec272..0xec340`, `_start`/crt), `14,068` mid-fn jumps (`8,201` > 2 MiB -> L26 union-find chunks), `516` PIC jump tables (`511/516` all targets in-FDE; the remaining 5 target cold fragments `0xdf3c8..0xdf422`), `3,756` `lock` insns (`xadd`/`add`/`cmpxchg`/`sub`/`or`), `1` `pause` (`0x794b41` in static SDL2 spinlock calling `0x78d9a0` after 32 spins), `120` x87, `0` AVX, `1,077` LSDA catch sites across `378` FDEs.
    - Security/JIT audit: `mprotect=0`, `mmap=2` (`0x8045be` `PROT_READ` `MAP_PRIVATE`; `0x807a14` `PROT_READ|PROT_WRITE` `MAP_SHARED` Wayland SHM) -> **zero `PROT_EXEC`** (QuickJS is pure interpreter).
  - **`libstdc++.so.6`** (`12.2.0-14+deb12u1`, 2,190,440 B, SHA-256 `e7848e32af4932840ba775169041759a2a8dd5a008af360e5c55bce506eebcf4`, identical to DF): `263,546` insns, `4,867` FDEs, `39` JTs, `630` `lock`, `628` LSDA catches, `.tbss` `0x20` B.
  - **`libgcc_s.so.1`** (`12.2.0-14+deb12u1`, 125,312 B, SHA-256 `2bd1552c47799ef67e701e81d4383061fd76059868e446e63560f0dd0d5ec14e`, identical to DF): `22,603` insns, `215` FDEs, `14` JTs, `0` `lock`, `0` catches.
- **Libraries & 3D / SDL seam**:
  - 38 `DT_NEEDED` libs; `1,255` func + `30` obj imports (`257` libc, `226` libstdc++, `61` libm, `4` libgcc_s, `1` ld-linux; SDL backends inside binary pull `150` libX11 + `42` Wayland + `35` DRM + `33` Pulse + `32` ALSA + `31` libdecor + `24` Xrandr + `22` xkbcommon + `18` GBM + Xext/Xi/Xfixes/Xss/Xcursor; C libs: `46` sqlite3, `43` physfs, `36` libpng16, `34` openal, `19` curl-gnutls, `17` ogg, `16` harfbuzz, `15` freetype, `14` sodium, `13` vorbis, `11` theoradec, `8` miniupnpc, `8` vorbisfile, `7` opus, `6` samplerate, `5` zlib, `3` fribidi, `3` unmapped weak CRT hooks).
  - Statically linked **SDL `2.26.2`** (`SDL-release-2.26.2-0-gf070c83a6 (Debian 2.26.2+dfsg-1)`) with `SDL_DYNAMIC_API` / `SDL_DYNAPI_entry(1, 0xb99ec0, 0x1a18)` (835 slots). **Seam proven (`executed (qemu-x86_64)`)**: setting `SDL_DYNAMIC_API` to bookworm `libSDL2-2.0.so.0` (`2.26.5`) cleanly switched `[wzMainScreenSetup:2979] Linked SDL version: 2.26.5`, whereas an invalid path printed `"SDL Dynamic API Failure!"` and kept `2.26.2`.
  - 3D/API string census: `gl=453`, `egl=28`, `glx=0` (uses `glXGetProcAddressARB` on desktop GL, `eglGetProcAddress` on GLES), `vk=549`, `sdl=273`.

## Decisions (01 s6 + 11-3d-games.md — locked at Phase 0)
| Decision | Choice | Why |
|---|---|---|
| Lifter | RetDec v5.0 decoder-only `mini_lifter`, chunked via `plan_chunks.py` union-find (`MINI_LIFTER_SELECTED=1`) | `1.94 M` insns (~610.5 MiB IR/copy) and `14,068` mid-fn jumps (`8,201` > 2 MiB, L26) |
| Register file | Process-global (`src/globals.ll`) + fair FIFO ticket lifted-code lock (`src/gil.c`, R19/R20) | Only 1 `pause` (in bypassed static SDL2); `3,756` `lock` insns safe under GIL |
| Address layout | `B_WZ=0x2000000000`, `B_STDCXX=0x2100000000`, `B_GCC_S=0x2200000000`, `IMPV=0x2300000000`, `THUNK=0x2400000000` | High bases free in ART process for in-app `.so` (rule 8, 11 s2) |
| Unknown targets | Resolver table + x86 interpreter fallback | Skill rule 5 |
| C++ runtime on target | Lift Debian bookworm `libstdc++.so.6` + `libgcc_s.so.1` as images | Same SHA-256 as DF (`GLIBCXX_3.4.29`); C-only native boundary (rule 11) |
| SDL2 seam | `SDL_DYNAMIC_API` -> generated `SDL_dynapi_procs.h` thunks in `THUNK_BASE` -> native SDL2 | Proven on shipped x86 binary (`2.26.2` -> `2.26.5`); bypasses static X11/Wayland/ALSA/Pulse code |
| 3D Graphics | `--gfxbackend=opengles` (GLES 3) + Khronos `gl.xml`/`egl.xml`-generated thunks in `THUNK_BASE` | Native Adreno 740 GLES without GL->GLES translation (11 s4); leaf GL calls keep GIL |
| Threads | All lifted threads under fair FIFO ticket lock + per-thread estack + `[TP-0x400, TP+0x40)` TLS swap | `pthread_create`, `std::thread::_M_start_thread`, `sem_*`, `pthread_rwlock_*` shimmed |
| Exceptions | Implemented via lifted `libgcc_s` + `_dl_find_object`/`dl_iterate_phdr` (`src/x86raw.c`) + `pass_eh.py` catch wrappers + `src/eh.c` `setjmp`/`longjmp` + `__x86_interp_eh` | WZ throws & catches C++ exceptions on normal init/skirmish paths (`std::stoi`, etc.); `pass_eh.py` wraps all 339 `wz` + 275 `stdcxx` catch functions (0 missing, 0 `ij_table` collisions) |
| Target process model | In-app `.so` (`libwarzone2100.so`, `SDL_main` exported, `-fPIC`, `-z text`) under `SDLActivity` | Required for GPU EGL Surface (11 s2); probe ART `[B_WZ, ...)` window first (G8b) |
| Delivery channel | Debug APK (same debug key); ~220 MiB data (`base.wz` + `mp.wz` + `music`) -> Git LFS private branch or split data unpack | Ask owner before making any artifact public; verify downloaded SHA-256 |

## Gate status (04 & 11 s5)
| Gate | Status | Label | Evidence (DEVLOG entry / run id) |
|---|---|---|---|
| Phase 0: Setup, Acquisition, Stage A & x86 Oracles | **PASS** | executed (qemu-x86_64) | DEVLOG 2026-12-08..09; `analysis/{wz,stdcxx,gcc_s}/`, `ORACLE.md` |
| Seam proof: `SDL_DYNAMIC_API` override on shipped x86 | **PASS** | executed (qemu-x86_64) | DEVLOG 2026-12-08 23:51 (`2.26.2` -> `2.26.5` in `probe_dynapi`) |
| Phase 1: Static-SDL + GLES3 spike (Linux ARM64) | **PASS** | functionally tested | DEVLOG 2026-12-09 00:43; `spike_tri-arm64` 5/5 `FRAME` `fnv1a` bit-identical to `ref_native_arm64.txt` + `ref_x86.txt`; `check_dup_defs` 0/6403 |
| Phase 1b: Hosted `.so` (G8b) & Android APK pre-device gates | **PASS** | emulated bionic | `test_spike_so.sh` PASS (3 spinner threads, host `atexit` untouched); `wz-spike-debug.apk` (SHA-256 `383dfd34...`) `check_bionic_closure` 216/0, `linker64 dlopen` PASS, `apksigner verify` PASS |
| G0 IR valid | **PASS** | built | DEVLOG 2026-12-09; 8 `-O1 -fPIC` chunks (`wz` c00..05 + `stdcxx` c00 + `gcc_s` c00, `failed chunks: []`); `187` canonical intrinsics (`0` gaps); `pass_ab.py` stripped 2 RetDec-folded `gladLoadGL`/`gladLoadGLES2` calls; `pass_eh.py` wrapped `339` `wz` + `275` `stdcxx` catch functions |
| G1 Link clean + dup_defs | **PASS** | linked | `build/run/warzone2100-arm64` (`74,686,048` B); `check_dup_defs.py` `28,242` strong globals across 37 objects (`0` duplicates); `0 TEXTREL`; `0` host `libstdc++`/`libgcc_s`; `build_arm64_libs.sh` 4 host C libs (`99/99` symbols) |
| G2 Reaches lifted main | **PASS** | functionally tested | `warzone2100-arm64` enters lifted `wz` via `gcc_s`/`stdcxx`/`wz` init arrays & `__libc_start_main` |
| G3 Help/version text identical | **PASS** | functionally tested | `oracle_verify_wz.sh`: `g3_version` (`rc=1`, `Warzone 2100 - Version: 4.3.3, Built: 2023-01-12`) & `g3_help` (`rc=1`, 48 lines matched) |
| G4 Debug-log differential | **PASS** | functionally tested | `g4_saveandquit` (`rc=0`): `52/52` `DataHash` lines identical to x86 ref; 3 real C++ throw/catch sites handled |
| G5 Output files / savegame | **PASS** | functionally tested | `g4_saveandquit`: `17/22` deterministic savegame files byte-identical SHA-256 to x86 ref |
| G6 Headless skirmish & replay parity | **PASS** | functionally tested | `g6_replay` (`rc=0`, `49.0s`): `47/47` `DataHash` lines identical, `0` desyncs, exact `Game State [gameTime: 546302]` table match |
| G3D-1 GL/EGL import inventory | **PASS** | functionally tested | `gen_gl_thunks.py`: `3,459` Khronos commands; WZ census `435/435` non-glX GL + `28/28` EGL matched |
| G3D-2 Apitrace diff (llvmpipe) | **partial PASS** | functionally tested / executed (qemu-x86_64) | `wz_x86.trace` captured (`437,695` GLES/EGL calls, `compile_ok=14/14`, `link_ok=7/7`, only harmless init `GL_DOUBLEBUFFER` `GL_INVALID_ENUM`); ARM64 `apitrace` absent on host OL9; shader load order `38/38` identical through 3D start, `0` GL errors on ARM64 |
| G3D-3 Screenshots (llvmpipe) | **PASS** | functionally tested | ARM64 Mesa 25.2.7 `llvmpipe` 220 frames (`640x480`, `err=0x0`, 40 shaders, live 3D `Sk-HighGround` frames `79..219` `99.1%` nonzero); vs x86 Mesa 22.3.6 `llvmpipe` `frame_0079` vs `frame_0663` `MAE=0.86 / PSNR=31.03 dB / 96.4% exact`, 3D `frame_0080` vs `frame_0664` `MAE=6.71 / PSNR=23.25 dB / 81.1% near10`, matching 3D silhouettes |
| G7 Android bionic headless (emulated) | **PASS 4/4** | executed (emulated bionic) | APK-faithful `android/run_apk_bionic.sh` (APK `ca72f253...`): g3_version, g3_help, g4_saveandquit 52/52 + 17 saves, g6_replay 47/47 + exact end state; non-main thread + 3 spinners |
| Sound path (Linux) | **PASS** | functionally tested | `audio_check_wz.sh`: menu.opus via OpenAL wave writer, 109/119 s non-silent; CAM_1A 222/248 s |
| Campaign mode entered (T19, Linux) | **PASS** | functionally tested | `--game=CAM_1A` 240 s, 400 frames err=0x0, 3D map + units + timer |
| G8 / G8b Device headless & hosted `.so` | **partial (G8b spike PASS)** | functionally tested | `libspike_tri_host.so` (`SDL_main` sole export, `0x2000000000` mapped, 5/5 bit-identical); WZ + S23 pending |
| G9 / G3D-4 Device interactive | **PASS (device-run; clean exit not reported)** | device-run | builds 3-6 on the S23: CAM_1A + tutorial in 3D on Adreno 740, 120 FPS steady with power saving off (60 with it on; = vsync cap), sound, taps/long-press/drag/two-finger pan; camera stays on the map after build 6 (A31). Not yet reported: pinch/twist/3-finger feel |
| G10 Performance (`-O1` FPS) | **partial** | benchmarked (Linux N1) / device-run | g6_replay CPU, PASS required, 3 runs each: recompiled median 43.5 s vs qemu-x86_64 71.3 s (1.64x); Box64 v0.3.8 could not run it (no number); S23: steady 120 FPS (owner, 2026-12-10, power saving off, also at 2x speed) = the 120 Hz vsync cap; the earlier 60 was Samsung power saving (T23); uncapped not measured |

## Deliberate deviations
- **Phase 1 `spike_tri.x86_64` SDL linking**: Linked Debian bookworm static `libSDL2.a` against dynamic `Libs.private` backend `.so`s (`libX11`, `libwayland-*`, `libasound`, `libpulse*`, `libdrm`, `libgbm`, `libxkbcommon`, `libdecor-0`, `libsamplerate`, `libdbus-1`) in `build/x86-root` with `dlopen` interception (`SDL_DYNAMIC_API="libSDL2_wz_dynapi_virtual"` unset inside `__wz_sdl_dynapi_entry`) and dead backend auto-stubs (`src/imports.c`). On target ARM64/Android only `libSDL2`, `libGLESv3`/`libEGL`, `libm`, `libdl`, `libc` are needed.
- **`check_estack.py` in static `libSDL2.a` (spike)**: 4,653 OK, 9 NORETURN, 0 CONFLICT, 2 `FAIL` in static SDL backend functions (`0x16a1f0 = spa_pod_builder_add`, `0x1b5190 = SDL_EVDEV_Poll`, both uncalled due to `SDL_DYNAMIC_API`).

## Open items
- Uncapped device FPS: make the VSync toggle kill `:game` and log the applied swap interval, then re-measure (60 FPS cap solved: power saving, T23).
- Controls feedback: pinch, twist, three-finger pitch; pan speed k=0.5.
- Campaign videos: need `sequences.wz` (not in Debian's data package).
- Box64 comparison: Box64 master on Linux or an Android Box64 build on the phone, only if the owner wants it.
- Dual `apitrace diff`: host OL9 ARM64 lacks `apitrace`, so `G3D-2` verified x86 `wz_x86.trace` + shared shader/error logs; full `apitrace diff` needs an ARM64 `apitrace` build.
