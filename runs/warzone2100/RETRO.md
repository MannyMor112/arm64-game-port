# RETRO: Warzone 2100 4.3.3, phases 0-6 (2026-12-08 23:46 .. 2026-12-09 ~19:00 UTC)

Run 4 of the skill (v0.6 -> v0.7). First 3D game: Debian bookworm amd64 PIE, 1.94 M instructions + lifted
libstdc++/libgcc_s, static SDL 2.26.2 with `SDL_DYNAMIC_API`, GLES3 backend, C++ exceptions on normal paths,
lockstep simulation with replays. No Android port exists.

## Outcome
- Linux ARM64 (functionally tested): oracle 4/4 - g3_version, g3_help, g4_saveandquit (52/52 DataHash, 17/22 save
  files byte-identical, the other 5 differ on x86 too), g6_replay (47/47 DataHash, exact end-state table); llvmpipe
  frames vs x86 within tolerance; sound path and campaign entry.
- Emulated Android (executed, Android 14 bionic, from the APK): the same 4/4.
- Device (device-run, owner's S23, builds 1-6): the lifted 3-image `.so` loads in ART; campaign CAM_1A and the
  tutorial play in 3D on Adreno 740 at 60 FPS (vsync cap); sound plays; tap/long-press/drag/two-finger pan reach the
  game; camera stays on the map after the build 6 cursor fix ("works great now with the camera and all").
- Benchmarked (ARM64 Linux, Neoverse-N1, g6_replay, PASS required, 3 runs each): recompiled 43.5 s CPU vs shipped
  binary under qemu-x86_64 71.3 s (1.64x less CPU). Box64 v0.3.8 could not run the game here: no number.
- Device FPS: steady 120 (the 120 Hz cap) with power saving off, also at 2x speed; the earlier 60 was power saving (T23). Not reached: uncapped device FPS; campaign videos (data not in
  the APK); feedback on pinch/twist/three-finger gestures.
- Time: ~19 h wall clock including a session restart. Top 3: (1) full lift of 8 chunks, ~4.5 h on 2 cores; (2) device
  rounds, 6 builds (~3 h of the owner's time), 4 of them for problems a checklist would have caught; (3) Box64
  comparison attempt, ~1 h, no result.

## For the skill (one line each; see IMPROVING.md section 2)
| Item | Type | Proposed change to which file (all done in v0.7) |
|---|---|---|
| Static SDL `SDL_DYNAMIC_API` seam into native SDL | procedure | 11 s2b |
| Khronos-generated GL/EGL thunk registry with ABI classes | procedure + tool | 11 s3, 09 |
| Spike triangle before the game | procedure | 11 s3 |
| C++ exceptions: lifted unwinder + catch wrappers + interpreter landing pads | new capability (R14 solved) | 03 s5, 06 R14 |
| RetDec folds `call *%rax` into a call to data | new class L32 | 06 |
| `SDL_DYNAMIC_API` leaks into native SDL | new class R22 | 06 |
| `_Complex double` d1 return; `__libc_single_threaded`; pthread shadows | new classes R23-R25 | 06 |
| openal-soft built without OpenSL | new class A26 + gate | 06, `build_android_libs.sh` |
| PhysFS argv0 as `PHYSFS_AndroidInit*`; `__environ` | new classes A27, A28 | 06 |
| Device build 1 had no native trace | new class A29 + rule 16 | 06, 07 s12e, SKILL.md |
| SDL Java natives missing in a reused libSDL2 | new class A30 + JNI gate | 06, 04, `scripts/check_jni.py` |
| Phantom mouse edge-scroll; first fix wrong | new class A31 + rule 17 | 06, 08 s3, 05 |
| float32 parsed as int16 in my analysis | new class T20 + tool | 06, `scripts/wav_level.py` |
| Box64 attempt with no result | new class T21 + rule 18 | 06, 04, `scripts/bench_engines.sh` |
| `.plt.got` stride copied from DF | new class T22 | 06 |
| Device stuck at 60 FPS: Samsung power saving (found 2026-12-10; 120 with it off) | class T23 | 06, 07, 11 s7 |
| Lockstep hash logs + replays as G6 | procedure | 04 |
| Private release delivery | tool | `scripts/deliver_private_release.sh`, 07 s12e |

## What the skill got wrong or did not say
- 11 assumed GL calls should keep the lock; the build used the unlock thunk and ran at the vsync cap anyway (unmeasured).
- 11 expected desktop GL -> GLES translation; the game had its own GLES backend, which made it unnecessary.
- Nothing in 07 said that an emulated rig never runs the app's Java (A30), or that an in-app build needs its own crash
  path from the first constructor (A29).
- 08's touch notes were for key-driven games; nothing about a phantom cursor on a touchscreen (A31).

## What the skill said that saved time
- Rule 8 (high base -> in-app `.so`): the ART window was free on the first try.
- Rule 11 (lift the x86 C++ runtime): exceptions became possible because the unwinder was already lifted code.
- Rule 12 (measure scale, chunk the lift): no Stage A or IR-size surprises at 1.94 M instructions.
- Rule 13 (fair lock): threads and 3,756 `lock` instructions caused no device problem.
- Rule 14/T17 (emulate from the APK): G7 ran exactly what was delivered.

## Scripts edited for this game (to generalize)
- `stage_a_df.py` -> `stage_a_wz.py`: `.plt.got` stride (T22) and 3 images.
- `gen_intrinsics.py`: `--canon` across images; 7 new intrinsics.
- `pass_ab.py`: L32 handling. `lift_chunks.py`: `pass_eh.py` in the chain.
- `audio_check_wz.sh`: now uses the skill's header-aware `wav_level.py`.
- Generic forms now in `deliverables/pipeline-skill/scripts/` (README there).
