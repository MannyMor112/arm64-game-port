# A. Android / bionic classes (details in 07)
- **A1.** `RTLD_DEFAULT` resolver inside the exe finds the exe's own symbols -> use `RTLD_NEXT`.
- **A2.** `SHN_ABS` dynsyms get the load bias added by bionic -> `.hidden` (no ABS in `readelf --dyn-syms`).
- **A3.** x86 data slots touched before the image is mapped -> preinit order: map, fill, dlopen C++ runtime, fill again.
- **A4.** libstdc++ built without gthreads -> `condition_variable`/`thread` abort stubs.
- **A5.** x86 sigaction passed raw -> shim.
- **A6.** Exit-time static destructors crash under bionic -> `_exit(rc)` after main (`RECOMP_ATEXIT=1` to debug).
  Same rule inside an app process (A13).
- **A7.** Missing runtime assets (text-image.bin, NoSound/NoMusic sets, fonts) -> asset checklist.
- **A8.** bionic aborts on x86 `__dso_handle` in `__cxa_thread_atexit` -> no-op shim.
- **A9.** ART heap inside the x86 window in zygote-forked processes -> exec a fresh process. **Only for low image
  addresses** (OpenTTD's original VMAs `0x400000..`, ART heap `0x2000000-0x12000000` on the S23). A rebased image at
  `B = 0x2000000000` was free in the ART process on the S23 (Chocolate Doom probe), and the game ran in-app (07 s1).
- **A10.** `DT_TEXTREL` refused -> `-fPIC`, `-z text`, CI gate.
- **A11.** Native helper thread started from a constructor crashed init -> start helpers after the image is mapped.
- **A12.** Device-only crash with no log (Options menu, `NOT_REACHED` in gfx_layout) -> persistent logs + watchdog;
  still open.
- **A13.** libc `exit()` from the game inside an app process runs ART's and the framework's atexit handlers and static
  destructors on the game thread while their threads run -> SIGABRT (S23 `:inapp` probe, after `-version` printed).
  Fix: in the `.so`, the game's exit and main's return do `fflush(NULL); _exit(status)`. Gate: host harness registers
  its own atexit handler and fails if the game's exit runs it (`test_inapp_so.sh`; negative control fails as expected).
- **A14.** In an app process ART owns SIGSEGV/SIGBUS (implicit null checks fault on purpose): the `.so` build must not
  install the runtime's fatal signal handler; and an app's fd 1/2 are `/dev/null`: dup2 them to the persistent log
  before `SDL_main`, or the game's own error text is lost.
- **A15.** `.so` and `DT_PREINIT_ARRAY` (ignored by bionic dlopen): map the image in `constructor(101)`; run the x86
  init explicitly from `SDL_main`, not from constructors, so nothing reads the image before it is mapped.
- **A16.** Stock SDL2 on Android refuses `SDL_Init(VIDEO)` without `SDL_SetMainReady()` ("did you include
  SDL_main.h") when no Java glue called it (exec'd process): call it via dlsym at runtime init on bionic.
- **A17.** SDL2's Android build has no dummy video driver (`SDL_config_android.h`, `Android.mk`): an exec'd/headless
  process gets "dummy not available". Add `src/video/dummy/*.c` + `-DSDL_VIDEO_DRIVER_DUMMY=1` to SDL's Android.mk.
- **A18.** `SDL_CreateRenderer(-1)` with the dummy driver crashed in Android SDL (tries GLES first; null pc). Linux
  falls back to software. Set `SDL_RENDER_DRIVER=software` on bionic when the video driver is dummy.
- **A19.** Emulated Android root missing a library deep in the NEEDED closure (libSDL2 -> libandroid ->
  libharfbuzz_ng -> `libicu.so`, in the `com.android.i18n` APEX): dlopen of libSDL2 fails, every SDL import is
  "missing". Check the closure statically (`check_bionic_closure.py`) and extract every APEX it needs.

- **A20. Lifted GNU libstdc++ on bionic**: it reads glibc `__locale_struct` fields (`__ctype_b`, `__ctype_tolower/
  toupper`) from `locale_t`; bionic's `locale_t` is opaque. Fix: `__newlocale`/`__uselocale` return a static
  glibc-layout "C" locale, every `*_l` ignores the locale (`projects/dwarf-fortress/src/bionic_shims.c`). Also needed:
  `__ctype_*_loc`, `__errno_location`, `secure_getenv`, gettext, `__libc_single_threaded`.
- **A21. qemu-user ignores `MAP_FIXED_NOREPLACE`** (hint dropped, mapping lands elsewhere): map `MAP_FIXED` only after
  `mincore` proves every page of the window unmapped (`projects/dwarf-fortress/src/loader.c`).
- **A22. Android SDL in a process without a JVM** (exec'd model): `Android_JNI_SetupThread`, audio thread priority,
  `SDL_AndroidGetInternalStoragePath`, and relative `SDL_RWFromFile` paths (opened as APK assets via JNI) crash.
  Patch SDL (`projects/dwarf-fortress/android/patch_sdl_nojvm.py`) and make relative paths absolute.
  **Correction (v0.6, device crash in build 6):** that was not enough. `SDL_RWFromFile` falls back to the APK asset
  manager (JNI) for *every* file it cannot open on disk, absolute or relative, so any missing file crashed (DF Adventure
  mode streams 20+ Steam-only .ogg files Classic does not ship). Patch `Android_JNI_FileOpen` to fail when there is no
  JVM (DF-NOJVM3) and check `access()` before handing a path to SDL. Test: dlopen the APK's SDL_mixer under linker64
  and load a nonexistent file (must return NULL, not SIGSEGV).
- **A23. Heap pointer tagging** (Android 11+, top byte 0xb4): x86 code assumes canonical 48-bit pointers. Request
  `mallopt(M_BIONIC_SET_HEAP_TAGGING_LEVEL=-204, 0)` in preinit; it was not honoured under the emulated root (pointers
  stayed tagged, harmless so far) - watch on the device.
- **A24. `getenv` is dead in an executable's `.preinit_array` on bionic**: the linker runs it before libc.so's
  initialisers, so `environ` is unset (device: image loader fell back to a build-host default path). Read variables
  from the preinit function's `envp` argument; never bake a build-host path as a fallback on Android.

- **A25. On-screen buttons send key names SDL does not know**: "Less"/"Greater" -> `SDL_GetKeyFromName` = 0, the game
  got sym 0 and nothing happened (device). Use SDL's own names ("<", "Keypad 8", "Return") and log the resolved sym
  once per name (`RECOMP_INPUT_TRACE`). Check the game's bindings file for what each action is bound to (DF
  interface.txt: plain wheel = z-level, not zoom; adventure movement = Numpad 1-9 only).

- **A26. Silent audio backend in a cross-built sound library** (v0.7, WZ): openal-soft's CMake prints `Could NOT find
  OpenSL` and builds with the `Null` backend only; the APK would have been silent. Force the backend
  (`-DALSOFT_REQUIRE_OPENSL=ON` + explicit `OPENSL_*` paths from the NDK sysroot) and gate on
  `readelf -d libopenal.so | grep libOpenSLES.so` (`projects/warzone2100/android/build_android_libs.sh`).
- **A27. Library with an Android-only meaning for an argument** (v0.7, WZ): PhysFS >= 3.1 built for Android reads
  `PHYSFS_init(argv0)` as a `PHYSFS_AndroidInit*` {JNIEnv, Context}; the game passes the argv[0] string, so its bytes
  are dereferenced (fault address = ASCII "SDL_app", 0x7070615f4c4453). Shim to `PHYSFS_init(NULL)` on bionic. When a
  fault address decodes as text, look for a char* handed to an API that expects a struct. Find it with
  `RECOMP_CALLTRACE=1` (last import before the crash).
- **A28. glibc-only data aliases**: the binary imports `__environ` (COPY reloc); bionic exports only `environ` ->
  loader died "COPY reloc: native object not found". Map `__environ` -> `&environ` in `find_native_object`.

- **A29. In-app crash with no trace** (v0.7, WZ build 1 on the S23): stderr is /dev/null in an app and the runtime
  redirected it only in SDL_main; in-app mode installed no fatal handler. Redirect stderr to the log file in the first
  library constructor, install the fatal handler in-app too and *chain* to the previous handler (libsigchain gives
  ART first refusal, so this is safe), bracket `System.loadLibrary` with log lines, and have the launcher read
  `ApplicationExitInfo` (+ tombstone strings) for the game process. Ship all of this in device build 1, not build 2.

- **A30. Java `native` methods without an exported implementation** (v0.7, WZ build 2 on the S23): a `libSDL2.so`
  reused from an exec'd no-JVM build lacked hidapi, so `SDLActivity.onCreate` -> `HIDDeviceManager` threw
  `UnsatisfiedLinkError`. Emulated rigs never run the Java side. Gate every APK with `check_jni.py` (each `native`
  in the compiled Java -> `Java_<pkg>_<Class>_<method>` exported by some .so in `lib/`) and patch/allowlist knowingly.

- **A31. Phantom mouse on a touchscreen** (v0.7, WZ builds 3-6 on the S23; fixed in build 6, device-run): with no mouse, SDL's cursor stays at
  (0,0) and the game edge-scrolls to a map corner on its own (looked like "3D is black"). Park the cursor in the
  **centre** of the view at startup, on resume and after every gesture. **Correction (build 5):** parking it outside
  the window does not work for WZ - its `mouseInWindow` follows keyboard FOCUS_GAINED/LOST, not ENTER/LEAVE, so
  (-16,-16) is just another edge position. Read the game's own event handler before relying on an SDL event. Ask the
  owner *what moves* before debugging the renderer ("I saw the map, then the camera moved").

- **A32. Versioned soname in `dlopen`** (run 7, S23 build 2): `libvulkan.so.1` does not exist on Android, the engine exits with status 1 and no crash. Map such
  names in the dlopen shim and log every failed dlopen.
- **A33. An optional system library that is fatal when absent** (run 7): SDL built with udev only; without it all of `SDL_Init` fails, then a null video
  device. Provide a built-in stub that reports no devices.
- **A34. The window disappears while the game draws** (run 7, S23 build 3): acquire returns SURFACE_LOST, the engine goes on without a command buffer, SIGSEGV
  in the driver. Fix: wait while there is no window; acquire never fails (drop the frame); present reports OUT_OF_DATE. Test by destroying the window
  repeatedly, also while loading.
- **A35. Changed asset of the same size is not unpacked again** (run 7): the launcher compared sizes. Put a hash into the payload list for changed files.
- **A36. GL calls go to a context that is gone** (run 5): gl4es makes and destroys a probe context; SDL still believes its own is current and skips the bind.
  Fix: start gl4es after the SDL context exists, then force a real unbind and bind.
- **A37. Same import name, different ABI in bionic** (run 5): `__fread_chk` differs; `__fdelt_chk` is missing. Detect: list all imports against bionic's
  exports and compare every `_chk` prototype before the first emulated run.
- **A38. Object size -1 trips FORTIFY** (run 5, S23 build 1): glibc passes "unknown" as `(size_t)-1` to `__vsnprintf_chk`; forwarded as the buffer size, bionic aborts
  (`size > SSIZE_MAX`). Fix: clamp in the shim. Detect: scan for `mov $-1,%rdx` before `_chk` calls. The headless G7 case never reached it: add a client case.
- **A39. App package renamed, JNI names not** (run 5, first Play bundle): exports are `Java_<package>_...`. The first native call throws `UnsatisfiedLinkError`. Fix: a macro that
  exports for each package. Detect: `check_jni.py` on the libraries **inside the bundle**.
- **A40. Back key dead at target API 36** (run 5): Android 16 does not deliver `KEYCODE_BACK`. Fix: `OnBackInvokedCallback` (SDK 33+), send Esc from it (built; not yet device-run).
- **A41. Settings are lost although the menu "saves" them** (run 5): the game writes its config only on a clean quit; phone apps are swiped away. Fix: call the lifted
  save function on `SDL_APP_WILLENTERBACKGROUND`. Test: background event, `kill -9`, start again (functionally tested on Linux; not yet device-run).
- **A42. Desktop damage effect hides a phone screen** (run 5, S23 build 4): correct lifting, unusable result. A full-screen tint of alpha 0.2-0.6 starts again with every hit, and a blur
  goes with it. Fix: default the game's own option to off, and make the option cover the whole effect; "on" keeps the original look. Pass defaults only when the saved config lacks them.
  Functionally tested on Linux; not yet device-run.
- **A43. Game is silent because stdout is not a terminal** (run 5): `isatty` false turns its console off. Report a TTY while the runtime log is active.
- **A44. Android `.so` links with an undefined runtime object, bionic refuses `dlopen`** (run 9, Hamsterball v1.0 build 1): the shared link succeeded and host tests passed, but the Android build omitted the object defining the hidden `thread_local` x87/register bank (`fptop`, `st0..st7`, `fpu_cw`, `fpu_sw`). bionic reported `dlopen failed: cannot locate symbol "fptop" referenced by libgame.so`. `-shared` allows undefined symbols unless told otherwise, and `-Bsymbolic` hides the problem on glibc. Detect: link every Android `.so` with `-Wl,--no-undefined`, and run `scripts/check_so_symbols.py --root <bionic-root> <signed.apk>` (checks the packaged, stripped libs, including TLS symbols, against their DT_NEEDED closure). Do this before the first device install (G1/GS).
- **A45. Sensor callback overwrites the same key-state array as the menu pad** (run 9, Hamsterball v1.1): the ~83 Hz `nativeTilt` callback rewrote `w32_key_override[UP/DOWN/LEFT/RIGHT]`; resting tilt held LEFT, and every pad arrow press was cleared by the next sensor event before the game's 20-50 ms poll. Only LEFT appeared to work. Fix: separate `motion[256]` and `held[256]` banks (touch/tap/physical/scripted keys in `held`), merged with OR in the DirectInput poll; clear each bank only by its own source and clear held keys on pause/focus loss. Template/test: `templates/android-input/KeyState.java`, `InputContractTest.java`. (A46-A49 are the remaining v1.1-v1.3 device rounds.)
- **A46. Overlay hit-test uses window coordinates against view-local rects** (run 9, Hamsterball v1.1): `Activity.dispatchTouchEvent` compared `ev.getX()/getY()` with rects drawn by a non-clickable overlay `View`; with a landscape display cutout/window inset, touches missed or mapped to another button ("OK does nothing, only left works"). Fix: make the overlay a normal clickable `View` that handles `onTouchEvent` in its own local coordinates (the same coordinate space as `onDraw`), or use child button views; never duplicate rect math in `Activity` with raw/window coords. Log layout size/density and every down/up with x, y and hit result.
- **A47. Motion baseline captured once at launch, never at mode entry or rotation** (run 9, Hamsterball v1.2): calibration averaged the first ~150 ms after app start while the phone was in the launcher/rotating pose; when the race began in the landscape playing grip, the stale zero made resting tilt saturate LEFT+DOWN permanently. Fix: calibrate only during gameplay, reset and average ~16 samples (~200 ms) of the actual hold pose when gameplay starts, discard calibration on any display-rotation change and on resume, output zero during calibration, and mute motion output while menus are shown (menus use the pad only). Log the zero offsets. Template/test: `templates/android-input/TiltInput.java`.
- **A48. Touch releases shorter than a game poll / not cleared on pause** (run 9, Hamsterball v1.0): a quick tap could fall between two 20-50 ms input polls and be lost; a release scheduled on a background callback must not outlive the Activity. Fix: latch releases for at least 100-160 ms (longer than one worst-case frame), cancel a pending release on re-press, and clear all held keys and sensor registration in `onPause` (re-register and recalibrate in `onResume`). Keep a key-down state until at least one poll reads it.
- **A49. Input is not observable in the device log** (run 9, Hamsterball v1.0-v1.2): without per-event lines, "button dead" could be touch not delivered, hit rect wrong, key overwritten by sensor, or game not polling. Ship compact transition logs from the first interactive build: `pad layout WxH density=...`, `pad shown/hidden`, touch down/up with x/y/action/hit key, key down/up with DIK, calibration zero `dx0/dy0`, rotation reset. Do not log per-frame sensor samples; transitions are enough to separate the four failure layers from one owner log.
