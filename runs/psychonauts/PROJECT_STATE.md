# Psychonauts (Windows, 2005, GOG 1.05) to ARM64

Target: the owner's own GOG copy (product 1207658807, build 50083828684171230, no copy protection found). i386 PE32 linked to MSVCR DLLs, seven lifted DLLs besides the exe, Direct3D 9 with vs_2_0/ps_2_0, DirectSound, Bink. Commercial game: nothing from it is in this repository. Skill 0.17 plus the changes listed under "Unreleased". Updated 2026-12-28.

| Gate | State | Evidence |
| --- | --- | --- |
| Lift | built | 8 images, exe 26,181 functions; `check_tables.py`: 0 targets not lifted; 0 missing imports. `missed_ptrs.py` only partly reviewed |
| Instruction forms | functionally tested | `insn_diff.py` on x86-64 and ARM64: 464 forms, 0 failing; 3 `fstpnce` forms not tested |
| Shaders | functionally tested | all 455 vertex shaders and 53 pixel shaders translate and compile (Mesa); 7 of 60 HLSL files are refused by Microsoft's compiler (unfinished stubs) |
| Host run, x86-64 Linux, software GL | functionally tested | logos, intro movie, profile, title brain, new game, nightmare tutorial, Kids' Cabins: walk, jump, punch, camera, journal; save, cold start, load. Checked by screenshots |
| Sound | functionally tested | recording of title and level is not silent and never clips; not judged by ear |
| ARM64 Linux under qemu-user, software GL | executed | intro movie, title brain, journal, credits, load of a save, Kids' Cabins with characters and HUD, walk, jump, attack in the air. Checked by screenshots; 2-13 fps in the emulator, which says nothing about a phone |
| Android library, APK | not started | |
| Device | not started | |

## What this game needs
- `scripts/guest_patches.txt`: `hook 6930` (the DirectX version check answers 9.0c), `costack 5ce9b8 5ce9bb` (script coroutines, W81).
- `scripts/game_shims.py`: nine `steam_api.dll` functions that return 0. `w32_key_messages = 1`: the nickname is typed with WM_CHAR.
- `shaders.bin` from `scripts/compile_hlsl9.py SRC "*.hlsl" OUT --profile ps_2_0` on Windows (W89).
- Keys: Esc skips movies, Space confirms, Enter ends the nickname, X closes hints.
- Saves are text: line 2 is the level name (`cakc`). An empty line there was W87.

## Found here
L38, W79-W89, T42-T45. The most expensive ones: coroutines (W81), two threads on one device (W82), invisible characters (W88).

## Next
Level by level on the ARM64 build, `flag_local.py` timing, then the Android phases: the GOG sign-in of Far Cry (`kit/android-download/`), touch controls, widescreen. Known gaps: C++ exceptions end the game; other levels, combat and boss fights have not been looked at; the PERF line can show a negative CPU time when two threads draw.
