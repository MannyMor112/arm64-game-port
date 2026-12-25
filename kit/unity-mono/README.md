# kit/unity-mono: overlay for Unity (Mono) Linux games (run 7, The Colonists, Unity 2021.3)

Copy `kit/` first, then this folder over it. Procedure and reasons: [reference 16](../../references/16-unity-linux-lift.md).
Names beginning with `col_`, the library name `libcolonists.so` and the Java package `org.recomp.colonists` are from the run: rename them.
Not a turnkey build: the per-game config, the link script and the app shell come from `kit/`.

| File | What it does | Reuse |
|---|---|---|
| `scripts/eh_frame_fde.py` | function starts + LSDA from `.eh_frame`: 73,701 FDEs in 0.2 s (pyelftools: over 30 s, 4.5 GB) | any ELF |
| `scripts/add_gap_chunk.py` | extra chunk for called functions that have no FDE (L36) | any chunked lift |
| `scripts/fix_fallthru.py` | pieces that fall through or jump into another piece but were lifted as `ret` (L33) | any chunked lift |
| `scripts/pass_jv.py` | value dispatch for jump tables Stage A could not parse (L35). `IMAGE=` original binary | any PIC image |
| `scripts/fix_jtself.py` | jump-table targets that begin with a dropped `mov r32, same r32` (L37). `IMAGE=` | any PIC image |
| `scripts/helpers_ae.py`, `build_helpers_bc.sh` | inlines the instruction helpers into -O2 chunks (`kit/scripts/lift_chunks.py --opt -O2` does the alias tags; it does not use these yet) | any lift |
| `scripts/scan_icalls.py`, `ildis.py` | ABI audit of the managed internal calls; IL viewer (read the consumer, rule 17) | Unity Mono |
| `scripts/rebuild_bdwgc.sh`, `android/build_mono.sh`, `tests/mono_threads/` | native ARM64 Unity Mono for glibc and bionic with Unity's own GC options (R29), and its 2-second test | Unity Mono |
| `scripts/stacks.py`, `perf_top.py`, `lock_bench.sh` | all threads with lifted names; profile; lock behaviour with slow wake-ups | any lift |
| `src/gil.c` | lifted-code lock: barging with a guaranteed turn, GC-suspend deferral, small TLS window (R26, R28, R30, R32) | any threaded game |
| `src/mono_bridge.c`, `col_cb.c` | lifted engine <-> native Mono: thunks both ways, GC roots, short calls that keep the lock (R33) | Unity Mono |
| `src/vk_host.c` | Vulkan on the native driver, Xlib surface -> Android surface, survives window loss (A32, A34), frame statistics | any Vulkan game |
| `src/col_x11.c`, `col_alsa.c`, `col_udev.c` | built-in Xlib, ALSA (AAudio) and libudev under a static SDL/FMOD | static SDL2 games |
| `src/col_touch.c`, `tests/touch/` | fingers -> mouse for camera games, plus 20,000 untidy gestures as a one-second test (T27) | mouse games; the game side (`col_cam`, `col_game_mode`, `col_game_over_ui`) is yours |
| `src/col_perf.c` | main and render thread off the small cores, Android performance hints | not measured on a device yet |
| `android/run_bionic.sh`, `bionic_host.c` | headless and Vulkan start-up run of the `.so` under Android's own linker and libc | in-app `.so` |
