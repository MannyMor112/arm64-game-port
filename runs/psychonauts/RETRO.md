# RETRO: Psychonauts (2005, GOG), phase 1: download to first level (2026-12-28, run not finished)

## Outcome
- ARM64 Linux build executed under qemu-user: title, load of a save, first camp level, walk and jump. The same on x86-64, functionally tested. No APK.
- Where the time went: runtime faults of an MSVC DLL game (coroutines, `qsort`, `_snprintf`), then two threads on one device and invisible characters. The lifter needed one change (L38).

## For the skill
| Item | Type | Where it went |
|---|---|---|
| No tail call out of a function with a setjmp | new class | L38, `lift_pe.py` |
| Coroutines, MSVC runtime, MULTITHREADED device, relative matrix operand | new classes | W79-W89, `kit/windows/d3d9-game/` |
| x86-64 host build, own run folders | tool | `multi-image/`, 14 s14.11 |
| GOG download on the PC | tool | `kit/android-download/gog_fetch.py` |

## What the skill got wrong or did not say
- The shims for the MSVC runtime had only been used by games that hardly called them: `qsort` never worked, and nothing said so.
- A shader that compiles was taken as right. Nothing told you to look at an animated character early.
- The ARM64 machine of earlier runs is assumed in the Android scripts (fixed paths, `/opt/android-sdk`). A PC needs its own values.

## What the skill said that saved time
- Load bases below 0x12000000 (W57), resource copies above 2 GiB, frame-timed control (`ctl.py`), labels for every claim.

## Phase 2: Android (2026-12-28)
- The emulator found what no host run could: the exe opened by its exact case (W91) and a crash when the app is left during a loading screen (W93).
- An hour went into a "badly overexposed level" that was treated as a graphics-driver difference. It was a tap that loaded the wrong slot, and that slot was a test save from before W87 was fixed (W92, T47, T48). The same input on the PC showed it at once.
- Four faults were the emulator's own (T46). One was first taken for a limit of real phones; the OpenGL ES rules and the runtime's own source (constants are in a uniform block) said otherwise.

## Phase 3: first phone run (2026-12-29)
- "Low resolution, stretched, sound cuts" were all about the films. I first suspected a 640x480 render target in the 3D scenes; playing the same moment on the PC showed that it was a film (W96).
- The player's log settled the speed question in one look: 60 fps in the scenes, 22-28 in the films, in step with the clock of the core (W95).
- No earlier check measured how close the sound came to running dry. A recording without gaps on a PC says nothing about the margin (W94).

## Phase 4: controls on the phone (2026-12-30)
- "Low sensitivity" was not a factor to raise: slow drags were swallowed whole by the game's dead zone (W97). Measuring degrees per count on the host showed it in a minute.
- One large test step passed while small ones were ten times too large (W98). Test input the way a finger sends it.
- The upside-down camera was the tutorial's own question, answered by finger jitter (W100). It took reading the game's script to see that.
- A patch was missing from both builds although everything passed (T50).

## Not checked
- Other games with the changed runtime (TMNT 2, Far Cry). Levels after the first, combat, C++ exceptions.
