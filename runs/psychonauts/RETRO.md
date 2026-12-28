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

## Not checked
- Other games with the changed runtime (TMNT 2, Far Cry). Levels after the first, combat, C++ exceptions.
