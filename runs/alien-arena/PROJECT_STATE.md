# PROJECT_STATE: Alien Arena 7.71.3 -> ARM64 Linux -> Android (Galaxy S23)

Skill version used: 0.7. Updated: 2026-12-10 16:45 UTC. Run 5 of the skill: first game with **raw X11/GLX + desktop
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
| GL | dlopen("libGL.so.1") -> virtual handle; dlsym -> THUNK slots -> **gl4es 1.1.6** (4 patches) -> GLES2 | no GLES backend in the game |
| Shaders | exact rewrites of the binary's GLSL in a glShaderSource wrapper (`src/gl_thunks.c`) | GLSL 1.20 -> ES gaps |
| Audio | dlopen("libopenal.so.1") -> native openal-soft (Android: OpenSL backend) | qal design |
| Network | curl offline (404), UDP sockets native (LAN untested) | |
| Android model | in-app `.so` under SDLActivity, `:game` process, B = 0x2000000000 | rule 8 / 11 s2 |
| Delivery | private prerelease asset `aa-apk-buildN` in MannyMor112/PortingExperiment | data is non-free: never public |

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
| G9 device play | **PASS** | device-run | owner's S23 (Adreno 740), 2026-12-10: launcher -> menu -> practice match vs bots on dm-deathray; 3D, sound, touch move/look/fire/jump/duck reported working; kills and scoreboard on the recordings (owner's `Screen_Recording_20261210_160009/_162729/_180025`). A weapon-switch rendering bug (gun solid magenta, walls flat white, persists after the switch) seen in the _162729 recording; owner reports it fixed, _180025 recording clean |
| G10 perf | not measured | - | llvmpipe 5.7 fps is software rendering, not a benchmark |

## Open items / risks
- Device: Adreno 740 reports `GL_MAX_VERTEX_UNIFORM_VECTORS` = 256 vs the skinning shader (~250 active vec4s): fits on paper, unverified in play.
- Touch controls (`TouchLayer.java`): device-run on the S23 (owner report + recordings, 2026-12-10).
- Weapon-switch rendering bug (magenta weapon / white untextured walls): owner reports fixed; the cause and fix are not
  recorded in this repository yet. Add them to RETRO.md and fold into 11-3d-games.md s9 when the run's notes come back.
- Map load takes ~40-55 s on the S23 (recordings); not profiled.
- Online play: curl offline, master server unreachable by design; LAN not tested.
- Graphics preset: "Reading /proc/cpuinfo failed" -> PERFORMANCE preset auto-selected (reasonable on a phone).
