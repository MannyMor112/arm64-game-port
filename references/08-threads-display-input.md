# 08. Threads, display, input, profiling and device diagnostics

## 1. Threads (decide before lifting)
Fact: lifted x86 registers are process-global; two threads running lifted code corrupt each other (run-to-run
varying crashes, R13). OpenTTD state:
- `std::thread` starts go through `x86_start_thread` (`src/runtime.c`): the thread is created, its body and the
  `_State` destructors are **skipped** by default. ~35 thread starts on device, all skipped (network, link-graph jobs).
- The save thread body (OpenTTD VMA 0xb0b130, mutex 0x3d823e0 found with `RECOMP_MTXTRACE`) runs **inline** on the
  main thread by default (without it the save file is 0 bytes). Running it inline without releasing the mutex deadlocks.
- `RECOMP_RUN_THREADS=1` (serialized by a lock only on the thread side) segfaults at the first thread start.
- Video uses `-v sdl:no_threads` (OpenTTD otherwise runs the game loop on a separate thread).
- `x86_pthread_create` passes the x86 entry VMA raw to native `pthread_create`: any lifted library that creates its own
  threads (SDL audio/timer) will crash. Fix before audio.

Options (effort estimates, none built):
| Option | Cost | Notes |
|---|---|---|
| a. Single-threaded: `no_threads` drivers + inline workers | hours | current; loses parallelism; any skipped body is lost work (check what each does) |
| b. Global lock with register save/restore at blocking calls and switches | days | correct, slow under contention. **Built in Chocolate Doom (`projects/chocolate-doom/src/gil.c`, ~1 day)**: release at *every* native call (inside the import thunk, after reading args), save/restore only rsp + SysV callee-saved regs per thread, own estack per thread; 0 measurable cost (317 vs 318 fps); OPL audio callback runs lifted on SDL's audio thread, g5_subst PASS. **Also used for Dwarf Fortress** (simulation thread + render thread + std::thread workers, 2,590 `lock` instructions, x86 TLS window swapped per thread). Precondition: no lifted spin-wait (all blocking through imports) |
| c. Per-thread register files (`__thread` globals) | days-week | TLS access per register use; needs full re-lift/re-link + perf check |
| d. Marshal thread entry (SDL_CreateThread / pthread_create) to a fresh register file | with c | |
**Lock fairness (v0.6, R19):** a plain mutex is not enough once two lifted threads both stay busy (DF: simulation +
render). Use a FIFO ticket lock, and keep the lock across leaf imports that cannot block or call back into lifted code
(allocator, mem/str, math, clocks, pure draw calls), so it is not handed over thousands of times per frame. Save and
restore errno around the lock's own syscalls (R20). Measure: frames per second of the thread that renders while the other
thread is loaded.

**Correction (v0.11, R30):** strict FIFO hands the lock to a sleeping thread at every release. With a loader thread making a million short native calls
per second, loading never finished on the phone. Let the lock be retaken at once and guarantee a turn after a grace time (0.5 ms):
`kit/unity-mono/src/gil.c`. Test with an artificial wake-up delay. If the runtime stops threads by signal (a GC), see R28.

**Recommendation for the next game:** start with b as built in Chocolate Doom (no re-lift, no per-access cost).
`lock`-prefixed instructions are not a blocker: only one thread runs lifted code at a time, so they stay atomic among
lifted threads (the interpreter ignores the prefix). Check instead for lifted spin-waits (`pause` loops, polling a
flag without a futex/condvar call); release the lock there or choose c. Consider c only if threads must run lifted code
truly in parallel for performance.

## 2. Display
**In-app (Chocolate Doom, device-run):** with the image at a high B the game runs as a `.so` under SDLActivity and SDL
draws to the app's own surface - nothing below is needed. Use frame sharing only for the exec'd-process model.

### Frame sharing (exec'd game process -> app)
- The SDL in the binary has no Android backend; use `SDL_VIDEODRIVER=dummy` and copy the window surface out.
- Find the `SDL_Surface` once by scanning the heap for the (w, h, pitch) triple with a tagged pixel pointer
  (`src/frame_dump.c`), then cache it. `RECOMP_FRAME_DUMP=<dir>` writes BMPs (first proof of rendering under qemu:
  83 frames in 110 s, date and money advancing).
- `RECOMP_FRAME_SHM=<file>`: mmap'd file in `filesDir`. Header (64 bytes): u32 magic `0x52464d31` ("1MFR" LE), w, h,
  seq (odd = being written), pitch, [5] = content-change counter; BGRA pixels at +64.
- Copy only when the frame content changed (hash), and the app draws only on a new seq. A build that redrew an
  unchanged frame ~30x/s lagged badly on pan/zoom; the change-only build panned smoothly (attribution not proven).
- App side (`android-diag/java/org/recomp/GameActivity.java`): SurfaceView, render thread maps the file, converts into
  a Bitmap and draws scaled; logs shown fps, average render ms and game change rate every 5 s.
  Measured on the S23: 17-19 ms per redraw at 640x360.

## 3. Input
**Touch vs keyboard games (Chocolate Doom, S23):** SDLActivity turns touch into mouse events. A game that is played
with keys (Doom: move, turn, fire, use, menu, Enter, Escape) "runs great but controls badly". Plan an on-screen control
layer that injects SDL key events (Java overlay over the SDL surface, or SDL's own touch events mapped in a small
native layer) before the first interactive device build; check which keys the game's default config binds.

**Touch control layout that worked on the S23 (DF builds 4-8, device-run):**
- Put buttons in side columns over what would otherwise be letterbox bars (12% of the width each) and size the game
  window to the remaining area: nothing covers the game's own toolbars (an overlay bar did, build 2).
- Movement/scroll buttons send key-down on touch and key-up on release, so the game's own key repeat runs while held
  (one key per tap felt like "camera very slow").
- One 3x3 pad with a mode button (Map = W/A/S/D view scrolling, Walk = 8 directions + Wait), remembered across starts:
  different game modes bind movement to different keys (DF fortress: w/a/s/d; adventure: Numpad 1-9 only).
- Pinch = the game's zoom keys (check the bindings: DF's plain wheel is z-level, zoom is `[`/`]`), two-finger drag =
  right button; Esc/Enter/Pause/Tab/level up/down as plain buttons; a Kbd button for text only (the soft keyboard covers
  most of the screen, so it is unusable during play); a Log button always visible.
- Use SDL key names (A25) and keep an input trace (`RECOMP_INPUT_TRACE=1`: command, pushed sym, polled type) in the log.
- 3D games need more: a virtual stick for movement, a drag area for relative mouse look, and fire/jump/use buttons (11).

**RTS on a touchscreen, in-app model (Warzone 2100, v0.7; device-run on the S23, builds 3-6):** a Java `TouchLayer`
over the SDL surface consumes every touch and injects mouse events with `SDLActivity.onNativeMouse(buttonState,
action, x, y, false)` (state = bitmask *after* the event: 1 L, 2 R, 4 M; action 0 down / 1 up / 2 move / 8 scroll).
Derive the gestures from the game's own mouse code, not from guesses: WZ's `display.cpp` says LMB = select/order,
LMB drag = box, RMB click = deselect, RMB drag = rotate/pitch, MMB drag = pan, wheel = zoom. So: tap = L click,
long-press = R click, 1-finger drag = L drag, 2-finger drag = M drag from the screen centre (WZ pan is positional,
so the virtual cursor moves *opposite* to the fingers for content-follows-finger), pinch = wheel notches, twist = R drag
in x, 3-finger vertical = R drag in y, plus a sticky "R-tap" button. **Park the cursor in the centre of the view after every
gesture and at startup** (`onNativeMouse(0, 2, w/2, h/2)`, ~250 ms after the release so the click is not moved):
SDL starts the cursor at (0,0), inside the edge-scroll zone (A31). Parking outside the window does not help when the
game ties "mouse in window" to keyboard focus (WZ does). Modifier chords (Ctrl+=) as
key-downs now, key-ups ~90 ms later. Buttons go in a column *outside* the surface (shrink `mSurface`'s layout
params), so nothing covers the game's own UI. Device evidence (owner): taps open the build/factory panels, two-finger
pan moved the camera back onto the map, camera stays put after build 6's centre parking ("works great now with the
camera and all"). Not yet reported on: pinch/twist/3-finger feel, pan speed (k = 0.5). Right column used: Menu (Esc),
R-tap, the game's reticule hotkeys (F1-F6, B), N (snap north), Slow/Fast, Kbd, Log.

**Headless scripted input (DF, R16):** inject `SDL_WINDOWEVENT_ENTER`/focus first (games gate the mouse on it), hold
buttons ~300 ms, release keys ~120 ms after the press (same-poll down+up is dropped by games that sample per frame),
and override `SDL_GetMouseState` (pushed events do not move SDL's cursor). Timed scripts drift with load: prefer
waiting on a frame condition (hash or pixel probe) before the next click.

### 3b. Touch for a mouse game with a free camera (run 7, device-run, builds 5-8)
- One finger moves the ground (with a short glide), tap = click, hold = right click. Two fingers: pinch = zoom, twist = turn, slide sideways = move, all at once around
  the point between them; both straight up or down = tilt. When placing something: preview, drag it, then a button builds.
- **Move the game's camera itself, not its mouse.** Imitated middle-button drags lost the first 10 pixels, blocked zoom while turning and turned around the wrong
  point. Apply the change before the game's own late update, so its limits still hold.
- Ask "is a finger over the UI?" only after the game has processed the new pointer place (2-3 frames), or the answer is stale.
- One finger may stay while the other lifts and returns. A lift is applied after its movement, or slow frames lose whole gestures.
- **Fingers never start together.** Do not decide for good on the first finger's movement: allow a later correction and take the small wrong turn back.
- Tutorials: change the wording to touch, and accept the same action done by touch. A bigger UI can cover tutorial boxes: move them aside.
- Test the recogniser alone with thousands of untidy gestures (T27, `kit/unity-mono/tests/touch/`), then a few in the game against its logged camera values.

### FIFO drained on the main thread (exec'd model)
- App writes 16-byte little-endian records `{kind, x, y, arg}` to `filesDir/input.fifo`; kind 1 motion, 2 button down,
  3 button up, 4 wheel. Touch mapping: 1 finger = left button; 2+ fingers = right button held at the centroid (drag
  scrolls). Pinch zoom not implemented.
- The game process reads the FIFO **on the main thread** (from the `nanosleep` shim the game calls every idle tick) and
  calls the lifted `SDL_PushEvent`. Never call lifted code from a helper thread.

## 4. Profiling
- `RECOMP_PROFILE=<s>`: SIGPROF every ~1 ms of main-thread CPU, the handler reads the lifted pc global into a
  256-byte-bucket histogram; the nanosleep shim prints hot buckets and the idle share every s seconds.
  A helper-thread profiler crashed the game; signal-based on the main thread works.
- Native helpers inside the PIE must use raw syscalls for the clock (`clock_gettime` there is an x86-ABI import stub).
- qemu-emulated result: idle = 95% of wall time in nanosleep; scrolling only 1.1-1.4x idle CPU. The -O0 blitter was not
  shown to be the bottleneck. Profile before optimizing.

## 5. Device diagnostics (ship from the first interactive build)
- Persistent logs: never delete; rotate `recomp.log` -> `recomp.prev.log`; Share button (last 150 KB via the share
  sheet); Prev-log toggle; a LOG button overlay on the game screen (full-screen views otherwise trap the user).
- Watchdog `RECOMP_WATCHDOG=1`: SIGALRM; if the main thread misses its idle sleep for 2 s, log `[hang?]` with the
  lifted pc and x86 return addresses every 5 s.
- Async-safe fatal handler (raw `svc` writes: signal, si_code, address, pc, lr, sp, tpidr, x0-x30) on a sigaltstack.
- Without these, a device-only "freeze" was undiagnosable; with them the next log showed it was a crash.
