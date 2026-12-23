# RETRO: The Colonists 1.9.25 (run 7, first Unity/Mono game), all phases (2026-12-22 to 2026-12-23)

## Outcome
- **device-run** on a Galaxy S23 (Adreno 740, Vulkan), builds 2-8. The owner played the campaign tutorial with touch controls; build 8: "works great now".
- **functionally tested** on ARM64 Linux (Mesa lavapipe): menu, mission 1, sandbox, save and load, tutorial steps 5-17 and 20 with simulated fingers.
- Not done: x86 reference frames (the x86 game hangs under qemu after loading), long play, trains and map editor by touch, a measured frame rate on the phone.
- Time: 7 h from the first commit to APK build 1; 22 h more (with pauses) to build 8. Top 3: hangs and crashes between lock, GC and loader threads;
  device start-up failures no emulated run had covered; touch controls (3 builds).

## For the skill
| Item | Type | Where |
|---|---|---|
| Unity Mono can be lifted: engine lifted, Mono native, DLLs unchanged | correction of 15 | 16, 15 s1 |
| Fall-through as ret, called cold fragment, hoisted table base, no FDE, self-mov target | new | L33-L37 |
| Polling livelock, nice 19, GC suspend, runtime build options | new | R26-R29 |
| Strict FIFO lock is a convoy on a phone | correction of rule 13 and R19 | R30 |
| Native pointer lookup, TLS swap size, lock around tiny calls, bool width | new | R31-R34 |
| Versioned soname, fatal optional library, window loss, same-size asset | new | A32-A35 |
| Emulated LLVM, old lavapipe, `-nographics`, perfect gestures, crash dumps in the APK | new | T24-T28 |
| Touch for mouse games: move the game's camera, not its mouse | procedure | 08 s3b |
| Engine's internal calls as the place to change UI and settings | procedure | 16 s6 |

## What the skill got wrong or did not say
- "Static x86 recompilation is a NO-GO for Unity Mono" (15): only true for the JIT, which can be replaced by a native one.
- Rule 13 asked for a strict FIFO lock. Correct on Linux and for two busy threads, fatal for loading on the phone.
- G7 "emulated Android" passed without ever opening the graphics API.

## What the skill said that saved time
- High image base and in-app `.so` (rule 8), diagnosis kit in device build 1 (rule 16), chunked lift, lifted `libgcc_s`, lifted-code lock.
- Read the consumer first (rule 17): the game's own IL explained each input problem.

## Scripts edited for this game (to generalize)
- `kit/unity-mono/`: names `col_*`, `libcolonists.so`, Java package. `lift_chunks.py` changes for -O2 are not folded in yet.
