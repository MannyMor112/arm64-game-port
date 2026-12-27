# Far Cry (Windows, 2004, 1.40 hotfix) to ARM64

Target: the owner's own GOG copy (no copy protection found). i386 PE32, one exe and 25 engine DLLs, all with relocations. Commercial game: app 0.5 APK is published (store app and download page); no game data, IR or generated table is published.

| Gate | State | Evidence |
| --- | --- | --- |
| Lift | built | 26 images, about 96,000 functions; `check_tables.py`: 0 targets not lifted |
| Host run (ARM64 Linux, software GL) | functionally tested | menu, new game, intro movie, Training opening scene, Pier: movement, combat, grenade, binoculars, vehicle with gun, death, checkpoint load; 1560x720 with the free memory of a Galaxy S23 |
| Sound | functionally tested | recording is not silent; not judged by ear |
| APK | built | signature verified, no game files |
| APK library under Android 14 linker64 + bionic, no GPU | executed | Pier: 81 s load, 20-22 ms CPU per frame on a Neoverse-N1; packed shader compiler: 459 shaders identical to the host's |
| All 20 campaign levels, same setup | executed | load, about 10 s of walking, shooting and a grenade: 19 passed at once, Swamp after the fix of W64; no picture checked |
| In-app GOG download | functionally tested | against a local server; the real sign-in is untested |
| Android device, app 0.2 | device-run | owner's Galaxy S23, Android 17, 2344x1080, power saving on: menu and campaign level; six samples of 300 frames 52.2-60.0 fps, 14.0-18.3 ms CPU, 4.7-5.7 ms GPU; stopped with "guest heap exhausted" (W65) |
| App 0.3: heap regions, graphics copies above 2 GiB, 4:3 menus, no log text over the loading screen | device-run (screenshots only, no log) | under Android's linker with the phone's memory layout and no GPU: Training, Carrier, Fort, Swamp, Pier, Rebellion in one process, at most 363 of 707 MB guest heap and 250 MB graphics copies; on the phone the owner found the picture in the game right, rejected the black bars in menus and movies, and saw no sea from above (W67-W69) |
| App 0.4: the sea is drawn, menus, loading screens and movies fill the screen (W70), the campaign page opens on the newest save (W71) | functionally tested on the host: sea on two beaches also at the highest water quality, 0 failed draws, menus, touch, load of a save after a cold start; APK library under Android's linker without a GPU: executed (Training and Pier in one process; a save after a cold start); device-run: owner "Works great!", no log |
| App 0.5: larger menus, "Continue", faster loading, local condition flags, stays in memory for 30 minutes (W72-W78) | host: functionally tested (menus, touch, start with and without saves), benchmarked (Training: load 28 s, 6.1 ms own CPU per frame, before 9.9); APK library under Android's linker without a GPU: executed (save after a cold start, six levels in one process), benchmarked against 0.4 in Pier: load 77 to 25 s, 18.6 to 13.9 ms CPU per frame; device-run: owner "The game works great" (2026-12-27), no log, so frame rate, loading time and the keep-in-memory service are not measured on the phone |

| Public release, app 0.5 | published | Store entry `far-cry` in `recomp-games` (catalog 3) and release `far-cry-v5` (`far-cry-5.apk`, 34 MB, sha256 6978b45b...). No game data in the APK: the player signs in to GOG and downloads 2.6 GB. Store rights evidence: owner's decision of 2026-12-27 that the game cannot be played without buying it; rights holders can ask for removal. |

Known gaps: C++ exceptions end the game (none raised so far). Multiplayer not looked at.
