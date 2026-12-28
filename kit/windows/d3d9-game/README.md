# kit/windows/d3d9-game - i386 game with Direct3D 9, DirectSound, DirectInput 8 (run 10, TMNT 2)

A coherent snapshot of lifter, Win32 runtime, host tools and in-process Android app. Prefer it over the older files one level up (run 6b) for a new i386
game; do not mix the two sets, because the lifter, `helpers32.c` and `globals32.ll` belong together. It holds no game data. Reached on ARM64 Linux:
two stages, co-op, save and load (functionally tested). Device-run on a Galaxy S23: build 3, with widescreen and persistent buffers (14 s14.9).

Layout: put the files in a project as they are (`scripts/`, `src/`, `tests/`, `android/`, `build.sh`), with the game folder linked as `game/`.

1. `python3 tests/insn_diff.py game/GAME.exe` - differential test of every instruction form.
2. `FULL=1 bash build.sh` - lift, compile, link the host run `build/run/game`.
3. `python3 scripts/missed_ptrs.py game/GAME.exe build/ir/exe/funclist.txt` - explain every code pointer that is not a function start.
   For a game that draws with shaders, compile its HLSL files on Windows with `scripts/compile_hlsl9.py SRC "*.hlsl" OUT --profile ps_2_0` (W89).
4. `W32_CTL=build/ctl build/run/game game 600 &`, then `python3 scripts/ctl.py 'ptap 0 1' 'f 60' 'shot a'` - drive it by frames, look at `build/ctl/out.png`.
5. Copy `kit/android-download/java/` into `android/java/` and make `android/gamedata.txt` with its `make_manifest.py` (rule 21).
6. `android/build_bionic.sh`, `android/build_apk.sh` - library and APK.

Change for another game: exe name in `build.sh`, `scripts/`, `src/`; addresses in `scripts/guest_patches.txt` and `src/w32/tmnt_wide.c` (empty the list and delete the file at first), `src/w32/tmnt_modes.c` (delete it), and in `src/w32/tmnt_extra.c` (delete the file and its calls if not needed);
file names, sizes and exe hash in `android/java/MainActivity.java`; package name; SDL2 and NDK paths in `android/*.sh`. `hamster_extra.c`, `d3d8*`, `bink.c`,
`xaudio2.c`, `wasapi.c` and `ws2_32.c` come from earlier runs and are only partly used here.

Run 12 (Psychonauts) added what a game linked to an MSVC runtime **DLL** needs: `crt_rt.c`, `crt_more.c`, `win32_2005.c`; `d3dx9_math.c` and `d3dx9_compile.c`; `d3d9_mt.inc` (two threads on one device, W82);
`guest_jmp.c` (setjmp/longjmp and coroutines, W81). A coroutine is declared in `guest_patches.txt`: `costack VA NEXT`, where VA is the instruction that loads `esp` with the private stack and NEXT the one after it.
The crash handler prints host addresses as `game+0x..`: feed them to `llvm-symbolizer -e build/run/$T/game`. These changes were tested with Psychonauts only; TMNT 2 and Far Cry have not been run again.
