# multi-image - one exe plus many engine DLLs (run 11: 26 images, 96,000 functions)

Copy the `.sh` and `.py` files into the project's `scripts/` (`lifted_bionic.sh`, `build_bionic.sh`, `run_bionic.sh` into `android/`), replacing the single-image ones.

1. `scripts/images.txt`, one line per image: short id, file in `game/bin32/`, load base. Give **every** image a base between 0x400000 and 0x12000000. The preferred bases of engine DLLs (0x30000000 and up)
   lie in the Java heap of an Android app (W57). Leave 64 KB between images. `check_tables.py` must report 0 for each.
2. `lift_images.sh [ids]` (then the guest patches, `ID+RVA` addresses), `cc_images.sh [ids]`, `link_host.sh` (`SKIP="id .."` leaves images out).
3. `play.sh NAME SECONDS [ENV..]` runs in the background with its own control folder. With `W32_FAKE_MAPS=10000-300000,2000000-48200000,48383000-4c38b000,6f8c0000-75dbc000 W32_WIDE=1560x720` the
   host has the free memory and the picture of a Galaxy S23 on Android 17 (an older layout: `10000-300000,12c00000-4c387000,6f8c0000-72000000`, W65).
4. `build_helper.sh`: a program the game starts itself, as a second native program (W54). In the APK it must be named `lib*.so` and need `extractNativeLibs="true"`.
5. `lifted_bionic.sh`, `build_bionic.sh`, then `run_bionic.sh SECONDS`: the libraries of the APK under Android's own linker, without a GPU. `build/bion/host` is `inapp_dlopen_host.c`
   built for bionic (`kit/android/`). It gives load times and CPU per frame without the graphics driver.
   `chain.sh NAME LEVEL..` loads several levels in one process through the script console and prints the memory after each.

`flat_views.example.c`: 4:3 menus that fill a wide screen without stretching (W70), with the matching touch positions.

`frame_cpu.sh NAME` prints the CPU time per frame of the program itself, without the software GL; `GAME=other/game play.sh ...` runs another binary for comparison (W78).

`peek.py` reads guest memory of a running host game, `xdis.py` disassembles a DLL at its preferred base. If the game has a script console, bind a key to "reload a file" and send it questions: that found W58 in minutes.

**Two builds of one game (run 12).** `T=x86_64-linux-gnu` before `cc_images.sh`, `link_host.sh` and `try.sh` builds for the PC itself, without qemu: use it to find runtime and graphics faults, then repeat every
screen with the ARM64 build, because some faults exist only there (L38). `RUNDIR=name` gives a run its own folder `build/name`, so that two runs do not share saves.

**On a PC without a phone (run 12).** `ANDROID_HOST_DIR=~/android` holds the NDK, the SDK and SDL2; the scripts use the computer's own clang. Then `android/emulator.sh` runs the real APK in Google's emulator:
it found three faults that no host run showed (W91, the environment, a black strip after a return to the game) and four of its own (T46). Give the host build the folder made by the app's list as well.

**Per-draw trace.** `W32_TRACE_PIXELS=1` and the control command `trace` log the mean colour of the target before every draw; `W32_SHADER_DUMP=dir` writes the GLSL and logs which program is which.
`w32_vs_constants()` lets a port change the shader constants of one draw, for menus that a vertex shader draws (W90).

**Driving a slow run.** Under qemu a key held for 5 frames repeats and one held for 1 frame is sometimes missed. Send one step, take a screenshot, then send the next; never count key presses in advance.
