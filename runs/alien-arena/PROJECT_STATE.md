# PROJECT_STATE: Alien Arena 7.71.3 -> ARM64 Linux -> Android (Galaxy S23)

Skill version used: 0.7. Updated: 2026-12-23. Run 5 of the skill: first game with **raw X11/GLX + desktop
OpenGL 1.x/2.x (GLSL 1.20 with fixed-function built-ins)**, i.e. the "avoid / unproven" column of references/11.

**Ground rule (AGENTS.md rule 1): port the shipped binary (`originals/extracted/usr/lib/games/alien-arena/alienarena`),
never compile Alien Arena source.** Upstream source (`build/upstream/`, Debian orig tarball) is read only.

## Target
- `alien-arena_7.71.3+dfsg-3_amd64.deb` (contrib, SHA-256 `17cf3b0c...e9dd25c8`), binary SHA-256 `7f9476eb...cbc34398`:
  ET_DYN PIE, stripped, 338,274 insns, 4,039 FDEs, 44 jump tables, 0 lock, 0 catch sites, BSS 197 MB, no TLS.
- `alien-arena-data_7.71.3+ds-1_all.deb` (non-free, SHA-256 `a3fdaf2b...8b21b70`, 1.87 GB unpacked, 4,904 files) +
  fonts from `fonts-freefont-ttf` / `fonts-aenigma` (the data package's symlinked dependencies).
- Imports: Xlib (40) + Xxf86vm (4), libjpeg62, vorbisfile, freetype, zlib, curl-gnutls, libstdc++ (new/delete only),
  libc/libm. libGL.so.1 and libopenal.so.1 are dlopened (qgl/qal). No SDL in the binary.

## Decisions
| Decision | Choice | Why |
|---|---|---|
| Lift | WZ pipeline (`scripts/`, `aaconf.py`), 2 chunks, -O1 | 338 k insns; ~10 min |
| C++ runtime | native (libstdc++ host / libc++ Android) | only new/delete/typeinfo vtables, no catch (rule 11 not needed) |
| setjmp/longjmp | real: `pass_eh` wraps the 2 `_setjmp` callers; longjmp -> interpreter continuation | Quake `Com_Error(ERR_DROP)` |
| Windowing/input | `src/aa_x11.c`: Xlib + XF86VidMode + GLX implemented on native SDL2 | binary talks X11 directly |
| GL | dlopen("libGL.so.1") -> virtual handle; dlsym -> THUNK slots -> **gl4es 1.1.6** (11 patches) -> GLES2 | no GLES backend in the game |
| Shaders | exact rewrites of the binary's GLSL in a glShaderSource wrapper (`src/gl_thunks.c`) | GLSL 1.20 -> ES gaps |
| Audio | dlopen("libopenal.so.1") -> native openal-soft (Android: OpenSL backend) | qal design |
| Network | curl offline (404), UDP sockets native (LAN untested) | |
| Android model | in-app `.so` under SDLActivity, `:game` process, B = 0x2000000000 | rule 8 / 11 s2 |
| Delivery | Public Android build 6 in `MannyMor112/recomp-games` release `games-v1` (download page https://mannymor112.github.io/recomp-games/); main-repo prerelease asset `aa-apk-buildN` stays private. Debian copyright permits redistributing the data as a whole for use with Alien Arena. |
| Google Play build 7 | App ID **`alien.arena`** (owner decision, 2026-12-23; permanent after the first upload), versionCode 7; Java namespace and JNI names unchanged; `alien-arena-build7.aab` **built**, gates PASS. Replaces build 6 for Play |
| Build 6 (superseded for Play) | `io.github.mannymor112.alienarena`, versionCode 6 / `7.71.3-build6`, minSdk 29, targetSdk 36, arm64-v8a; AAB `build/android/play/alien-arena-build6.aab` with install-time pack `aa_data`; **built**, bundle gates PASS, G7 2/2 from the bundle. APK from this bundle **device-run** on the S23 (owner, 2026-12-23: "Works really well"). Not uploaded to Play. **Build 5 is withdrawn**: no JNI exports for its package. See `android/play/release/BUILD_VERIFY.md` |
| Hit effect | `cl_paindist` defaults to 0 on Android; `src/gl_thunks.c` then also multiplies the damage tint by 0.3. Option on = original look | owner could not see while being shot |
| Settings | lifted `CL_WriteConfiguration` is called when the app goes to the background | the game writes config only on a clean quit |

## Gates
| Gate | Status | Label | Evidence |
|---|---|---|---|
| G0 IR valid | PASS | built | 2/2 chunks; 154 intrinsics, 0 gaps; estack 4,017/4,020 OK/noreturn (3 analyzer FAILs at jump-table loops) |
| G1 link | PASS | linked | 0 duplicates (5,178 globals), no TEXTREL |
| G2 reach main | PASS | functionally tested | dedicated server + client start |
| G4 dedicated-server log | PASS | functionally tested | dm-dynamo 20/20 lines = x86 (zlib version line excepted) |
| G4 ERR_DROP / longjmp | PASS | functionally tested | nosuchmap -> recover -> dm-dynamo, identical to x86 (host and bionic) |
| G3D-1 GL names | PASS | built | 394/394 real GL names in the Khronos registry |
| G3D shaders | PASS | functionally tested | 0 compile / 0 link errors via gl4es on Mesa GLES |
| G3D-3 frames | PASS (qualitative) | functionally tested | menu + in-game dm-deathray, llvmpipe; lifted+desktop GL and lifted+gl4es agree, x86 desktop-GL reference consistent; no pixel diff (random spawns) |
| Sound (host) | PASS | functionally tested | menu music via OpenAL wave writer, 9/9.1 s above -50 dBFS |
| G7 emulated Android (APK) | PASS 2/2 | executed (emulated bionic) | `run_apk_bionic.sh` APK sha256 61ee5622... |
| G8 device start | PASS (to map load) | device-run | build 1 on S23: init, gl4es on Adreno 740, OpenAL, practice map loads; then FORTIFY abort in `__sprintf_chk` (fixed in build 2) |
| G9 device play | PASS (playable) | device-run | build 2 on S23: practice match vs bots, 3D, HUD, touch; issues: flare squares, low look speed, tiny options UI -> build 3 OK on device except a black square when shooting -> build 4 (aa-apk-build4, c7d14448..., gl4es patches 6-10) device-run: owner reported "it seems to work" (no black squares when shooting) and raised the game's own red/black pain effect when hit |
| G10 perf | not measured | - | llvmpipe 5.7 fps is software rendering, not a benchmark |
| G11 Google Play bundle (build 5) | PASS (automated) | built / verified | AAB `44b3d721...7698ffc` (939,299,526 B): targetSdk 36, minSdk 29, package `io.github.mannymor112.alienarena`, `aa_data` install-time pack (4,904 files, payload `000a65daaf80ca4b`), 11 arm64 libs all 16 KB aligned, upload-key signed; `bundletool validate` rc 0; local download estimate 939.78 MB. Device-run/upload pending; details `android/play/release/BUILD_VERIFY.md` |

## Open items / risks
- Device: Adreno 740 reports `GL_MAX_VERTEX_UNIFORM_VECTORS` = 256 vs the skinning shader (~250 active vec4s): fits on paper, unverified in play.
- Touch controls (`TouchLayer.java`) never run (no emulator with video): first contact is on the phone.
- gl4es vs desktop GL: floors less shiny / scene a little darker under gl4es (host A/B); not yet investigated.
- Online play: curl offline, master server unreachable by design; LAN not tested.
- Graphics preset: "Reading /proc/cpuinfo failed" -> PERFORMANCE preset auto-selected (reasonable on a phone).
- Google Play build 5 is prepared but not uploaded: owner must upload/complete Play Console forms, back up and
  protect `android/play/keystore/aa-upload.jks` + `keystore.properties`, and test the Play internal-testing
  install on the S23. Build 4 remains the current device-run sideload release.
