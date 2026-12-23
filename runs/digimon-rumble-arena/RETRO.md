# RETRO: Project Digimon Rumble Arena Remake v1.17 (run 8, first Unity runtime swap), all phases (2026-12-22 to 2026-12-23)

## Outcome
- **device-run** on a Galaxy S23, builds 3-6 (build 2 crashed at start). An arcade run was completed on build 4; build 6: "works great".
- Not done: measured frame rate, long sessions, each stage on the device.
- Time: two days, six builds. Top 3: shader container written wrong first, start-up faults visible in the files, meshes lost by the texture script.

## For the skill
| Item | Type | Where |
|---|---|---|
| Runtime swap reaches the device | label change | 15, 16 s1 |
| 15 conversion and packaging classes | new | U1-U15 |
| Whole-file gates: objects, streams, drawn scenes | gate | 04 GU, 15 s4c |
| Reference for formats = a file written by the original tool | procedure | 15 s4a, T31 |
| Gate looked only at the script's own output | process | T29 |
| Named a cause without drawing the scene | process | T32 |
| Append-only data updates | tool | `kit/unity-swap/scripts/update_main_obb.py` |
| Game state through an extra assembly | procedure | 15 s6 |
| Log inside the game, filtered | tool | T30, `DigimonActivity.java` |

## What the skill got wrong or did not say
- v0.10 published this path as host-verified. Its texture script dropped every mesh in a shared `.resS`, its patcher emptied `globalgamemanagers`, its shader script wrote a layout
  the player cannot use. All gates were green.
- It suggested one 2.7 GB APK; the 32-bit player cannot read archives over 2 GiB.

## What the skill said that saved time
- Diagnosis kit in the app (rule 16): the crash report of build 2 named the missing file at once.
- Read the consumer (rule 17): the "stuck" menu and the dropped keys were both explained by the code that reads them.

## Scripts edited for this game (to generalize)
- `kit/unity-swap/`: Java package, OBB names, GUID, release URL and version numbers are still in the sources.
