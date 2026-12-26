# TMNT 2: Battle Nexus (Windows, 2004) to ARM64

Target: the owner-supplied no-CD `TMNT2.exe` (sha256 `a75672db...`), i386 PE32, base 0x400000, no relocations. The other supplied exe enters through
SecuROM and is not used; this project contains no code to get around it. Game files, IR and objects stay out of git; the public build 4 data is in release `tmnt2-build4`.

| Gate | State | Evidence |
| --- | --- | --- |
| Intake | done | 21 files in inputs.sha256 |
| Lift | built | 27,178 functions; 5 of them in extra chunk c16 (W34) |
| Instruction test | functionally tested | `tests/insn_diff.py game/TMNT2.exe`: 842 forms, 20,206 runs against Unicorn; 1 failure, at data decoded as code |
| Host run (ARM64 Linux, Mesa software GL) | functionally tested | logos, movies with sound, menus, 1-4 pads, world map, stages 0-1 and 0-2, two-player combat, pause, save, boot-time load, Continue, 1440x1080 in stage 0-1; 0 failed draws |
| Memory | measured on host | 35 MB live, 87 MB of the arena used in stage 0-2 |
| Android library and APK | built, signature verified | `android/build_bionic.sh`, `android/build_apk.sh`; no game files inside; all symbols resolve against Android 14 libraries |
| APK library under Android 14 linker64 + bionic, no GPU | executed | start, data files, menus and the stage 0-2 fight; 5.9 ms CPU per frame in the last sample (Neoverse-N1) |
| Android run, build 1 | device-run | owner on the S23: some flicker; 1440x1080 log: 44.6-60.0 fps across 15 samples, steady 59.9-60.0 in stages and menus after startup; 4.9-12.8 ms CPU, 0.6-1.2 ms present |
| Android run, build 2 (widescreen, 60 Hz pacing, in-app download) | device-run | owner: looks great, frame rate far too low; 2340x1080 log: 51.7 fps then 24.5 fps (7.79 to 38.10 ms CPU, 8.82 to 1.53 ms present); cause not isolated |
| Android run, build 3 (persistent buffers, no 60 Hz request, CPU hints, new log) | device-run | owner on the S23: "works really well", flicker gone; no fps log of build 3/4 yet |
| Android build 4 (public data download, no token) | built, range check on host | same game code as build 3; `tmnt2-recomp-build4.apk` (13,447,870 B) and `tmnt2-gamedata.zip` (1,712,512,429 B) in public release `tmnt2-build4`; manifest `auth none`, first-file range and SHA-256 verified on host; not yet run on the phone |

Not tested: stages after 0-2, bosses, three or four players in a stage, clearing a stage normally, sound by ear, background download on the phone.

Known gaps: C++ exceptions end the game (`RaiseException` logs and stops; the unwind handlers are not lifted). A save made with fewer controllers than at the next start crashes the original game's own code
(see DEVLOG); the Android build always reports four pads, so the number never changes there.

Build: `FULL=1 bash build.sh` (full lift) or `bash build.sh`; then `android/build_bionic.sh`, `android/build_apk.sh`.
Host control: `scripts/title.sh`, `scripts/continue2.sh`, `scripts/fight.sh`, `scripts/stage1.sh`, `scripts/ctl.py`.

Known cosmetic: at 1440x1080 the P1/P2 name tags are small; the game draws them at a fixed pixel size.
