# kit/windows/d3d9-game - i386 game with Direct3D 9, DirectSound, DirectInput 8 (run 10, TMNT 2)

A coherent snapshot of lifter, Win32 runtime, host tools and in-process Android app. Prefer it over the older files one level up (run 6b) for a new i386
game; do not mix the two sets, because the lifter, `helpers32.c` and `globals32.ll` belong together. It holds no game data. Reached on ARM64 Linux:
two stages, co-op, save and load (functionally tested). Build 1 ran on a Galaxy S23; the widescreen and download changes after it are host-tested.

Layout: put the files in a project as they are (`scripts/`, `src/`, `tests/`, `android/`, `build.sh`), with the game folder linked as `game/`.

1. `python3 tests/insn_diff.py game/GAME.exe` - differential test of every instruction form.
2. `FULL=1 bash build.sh` - lift, compile, link the host run `build/run/game`.
3. `python3 scripts/missed_ptrs.py game/GAME.exe build/ir/exe/funclist.txt` - explain every code pointer that is not a function start.
4. `W32_CTL=build/ctl build/run/game game 600 &`, then `python3 scripts/ctl.py 'ptap 0 1' 'f 60' 'shot a'` - drive it by frames, look at `build/ctl/out.png`.
5. Copy `kit/android-download/java/` into `android/java/` and make `android/gamedata.txt` with its `make_manifest.py` (rule 21).
6. `android/build_bionic.sh`, `android/build_apk.sh` - library and APK.

Change for another game: exe name in `build.sh`, `scripts/`, `src/`; addresses in `scripts/guest_patches.txt` and `src/w32/tmnt_wide.c` (empty the list and delete the file at first), and in `src/w32/tmnt_extra.c` (delete the file and its calls if not needed);
file names, sizes and exe hash in `android/java/MainActivity.java`; package name; SDL2 and NDK paths in `android/*.sh`. `hamster_extra.c`, `d3d8*`, `bink.c`,
`xaudio2.c`, `wasapi.c` and `ws2_32.c` come from earlier runs and are only partly used here.
