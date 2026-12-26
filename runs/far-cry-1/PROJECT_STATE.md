# Far Cry (Windows, 2004, 1.40 hotfix) to ARM64

Target: the owner's own GOG copy (no copy protection found). i386 PE32, one exe and 25 engine DLLs, all with relocations. Commercial game: no APK, data, IR or generated table is published.

| Gate | State | Evidence |
| --- | --- | --- |
| Lift | built | 26 images, about 96,000 functions; `check_tables.py`: 0 targets not lifted |
| Host run (ARM64 Linux, software GL) | functionally tested | menu, new game, intro movie, Training opening scene, Pier: movement, combat, grenade, binoculars, vehicle with gun, death, checkpoint load; 1560x720 with the free memory of a Galaxy S23 |
| Sound | functionally tested | recording is not silent; not judged by ear |
| APK | built | signature verified, no game files |
| APK library under Android 14 linker64 + bionic, no GPU | executed | Pier: 81 s load, 20-22 ms CPU per frame on a Neoverse-N1; packed shader compiler: 459 shaders identical to the host's |
| All 20 campaign levels, same setup | executed | load, about 10 s of walking, shooting and a grenade: 19 passed at once, Swamp after the fix of W64; no picture checked |
| In-app GOG download | functionally tested | against a local server; the real sign-in is untested |
| Android device | not run | |

Known gaps: C++ exceptions end the game (none raised so far). Movies, menus and loading screens are stretched on a wide screen. Multiplayer not looked at.
