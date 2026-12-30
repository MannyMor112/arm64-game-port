# Psychonauts (Windows, 2005, GOG 1.05) to ARM64

Target: the owner's own GOG copy (product 1207658807, build 50083828684171230, no copy protection found). i386 PE32 linked to MSVCR DLLs, seven lifted DLLs besides the exe, Direct3D 9 with vs_2_0/ps_2_0, DirectSound, Bink. Commercial game: nothing from it is in this repository. Skill 0.17 plus the changes listed under "Unreleased". Updated 2026-12-30.

| Gate | State | Evidence |
| --- | --- | --- |
| Lift | built | 8 images, exe 26,181 functions; `check_tables.py`: 0 targets not lifted; 0 missing imports. `missed_ptrs.py` only partly reviewed |
| Instruction forms | functionally tested | `insn_diff.py` on x86-64 and ARM64: 464 forms, 0 failing; 3 `fstpnce` forms not tested |
| Shaders | functionally tested | all 455 vertex shaders and 53 pixel shaders translate and compile (Mesa); 7 of 60 HLSL files are refused by Microsoft's compiler (unfinished stubs) |
| Host run, x86-64 Linux, software GL | functionally tested | logos, intro movie, profile, title brain, new game, nightmare tutorial, Kids' Cabins: walk, jump, punch, camera, journal; save, cold start, load. Checked by screenshots |
| Sound | functionally tested | recording of title and level is not silent and never clips; not judged by ear |
| ARM64 Linux under qemu-user, software GL | executed | intro movie, title brain, journal, credits, load of a save, Kids' Cabins with characters and HUD, walk, jump, attack in the air. Checked by screenshots; 2-13 fps in the emulator, which says nothing about a phone |
| Widescreen, touch, controller (x86-64 host, 1560x720, virtual pad) | functionally tested | true wide view, menus and HUD in shape, tap on menu, list row, button line and dialog. Checked by screenshots |
| GOG download of the app | functionally tested | the app's Java code against the real GOG service on a PC: 1333 small files, complete, 200 compared, 0 different. The sign-in page inside the app has not been used |
| APK 0.1 | executed in the Android 14 emulator (x86-64 image that translates ARM64) | start screen, films and skip, new profile, load, Kids' Cabins with walk and camera, items wheel, save in a slot, leave and return, also during a load. 4-19 fps with software graphics, which says nothing about a phone |
| APK 0.1 on a phone | device-run (owner, Galaxy S23, Android 17, 2340x1080, log) | 60 fps in the scenes after the films (11.5 ms per frame, power saving on). Films 22-28 fps, stretched, sound cuts every few seconds |
| APK 0.2 | executed in the emulator | films in 4:3, leave and return during a film. Under qemu-user the intro film keeps 30 fps, 0.1 did not. Sound reserve 15 -> 75 ms (host) |
| APK 0.2 on a phone | device-run (owner, S23, no log) | films and sound good. Looking around slow, up and down very slow; in the tutorial almost dead and upside down |
| Look and hints of 0.3, x86-64 host | functionally tested | degrees asked = degrees turned (0.5 to 90, both axes, tutorial, camp, first person); both look exercises pass; hints name the screen buttons (checked by screenshots, English only) |
| APK 0.3 | executed in the emulator | installed over 0.2; new game by touch, both look exercises with one swipe each, started the wrong way on purpose. |
| APK 0.3 on a phone | device-run (owner, S23, log cut short) | reached Basic Braining, saved there. 28-60 fps in the level: 17-34 ms of CPU per frame at 940-1363 MHz with power saving on, GPU 3-6 ms |
| Basic Braining, Obstacle Course 1 (x86-64 host) | functionally tested in part | opening, wall, boat, first bridge, save and load; other places only looked at by moving the player there. Under qemu-user (ARM64): the save loads, and the shell explosions that go off every 1-5 s match the samples in the game's sound bank (correlation 0.91-0.95 after its random pitch) |

## What this game needs
- Camera: update at 0x4db540; the finger's degrees are added after 0x4dde36, 0x4de406, 0x4de438 and taken out of the speed after 0x4df7f7 (W97, W98). Tutorial setters 0x5ac9e8, 0x5acbd8, 0x5acd08 (W100). Hint texts: `hook 104f60` (W101).
- `scripts/guest_patches.txt`: `hook 6930` (the DirectX version check answers 9.0c), `costack 5ce9b8 5ce9bb` (script coroutines, W81).
- `scripts/game_shims.py`: nine `steam_api.dll` functions that return 0. `w32_key_messages = 1`: the nickname is typed with WM_CHAR.
- `shaders.bin` from `scripts/compile_hlsl9.py SRC "*.hlsl" OUT --profile ps_2_0` on Windows (W89).
- Keys: Esc skips movies, Space confirms, Enter ends the nickname, X closes hints.
- Saves are text: line 2 is the level name (`cakc`). An empty line there was W87.
- Basic Braining is `BBA1`. Lua state: `[[0x78bc20]+0x9a34+8]`, `lua_dobuffer` 0x6b0c00, `lua_tostring` 0x6af410, `lua_settop` 0x6aef40 (T51). Loading a save there puts Raz in the landing boat, facing its side; the back of the boat is closed by the level's own invisible wall, the way on is the ramp.

## Found here
L38, W79-W101, T42-T51. The most expensive ones: coroutines (W81), two threads on one device (W82), invisible characters (W88).

## Next
0.3 on the phone (owner): speed of looking around, tutorial, hints. French and German hints and the hints for a controller have not been seen on a screen. Then level by level, and speed. Known gaps: after a return to the game the emulator shows a black strip of 48 pixels at the bottom, although the window has the full size; C++ exceptions end the game; other levels, combat and boss fights have not been looked at; the PERF line can show a negative CPU time when two threads draw.
