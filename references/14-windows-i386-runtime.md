# 14. Windows i386 runtime side: arena, TEB, import window, frameless entries

Companion to [13-windows-pe.md](13-windows-pe.md) (intake, ABI pilot, gates). Everything here is the **runtime-side**
experience from run 6b (Far Cry 3, i386 PE, 30 MB engine + 200 KB stub, 124,545 lifted functions): the pieces a
32-bit Windows game needs that the ELF runs never had, and the traps each one hides. Label every claim with the
project's own DEVLOG; nothing here is a substitute for a gate.

## 14.1 Process model: the arena
- 32-bit guest pointers must all be below 4 GiB. Reserve **one arena** with `mmap(MAP_FIXED|MAP_NORESERVE)` at a fixed
  base below 4 GiB (run 6: `0x20000000..0x70000000`), images at their PE preferred bases (`0x400000` exe,
  `0x10000000` first DLL), the import-stub window and the thunk table at the top of the 32-bit space (`0x70000000`).
- Everything the guest can hold a pointer to lives **inside** the arena: guest heap (`w32_guest_alloc`, page-aligned
  `mprotect` slices), the estack (a slice of the arena, not a fresh `mmap` whose 48-bit address would be truncated),
  data-import cells, argv/argc strings, the TEB.
- Host binaries: link the runtime at a high address (`0x6000000000`) so its own PIE text does not sit at `0x400000`
  where the guest image is mapped. Bionic `lld` rejects `-Ttext-segment`; a PIE at a random high base is fine there,
  but check the collision (run 6 crash: guest image over the runtime's own text = SIGILL on zeroed code).
- Big engine allocations happen (`VirtualAlloc` 256 MB in run 6): size the arena for the largest request and cap
  single allocations explicitly with a clear fatal message.

## 14.2 What the runtime must provide before the first lifted instruction
- **Multi-image PE loader**: map every image (exe + the exported engine DLL), copy raw sections, fill IAT slots.
  Sections containing IAT slots stay writable; `.rsrc` may need to be writable (engines patch resource data).
- **Imports**: each IAT slot gets the guest address of a per-import stub (`STUB_BASE + 16*k`). The stub's trampoline
  reads cdecl args from the estack, calls the C shim, writes `eax`, and pops `4 + 4*arity` words (stdcall) or `4`
  (cdecl). Keep arity exact for every implemented shim; "guess 0" corrupts `esp` invisibly.
- **Imports whose target is another lifted image** (exe imports `FC3.dll!RunGame`): write the *guest address* of the
  export, and let the indirect-call resolver find the lifted function from the image's sorted `{rva, fn}` table.
- **Data vs function imports**: the engine calls through `mov reg,[iat]; call reg` as well as `call [iat]`, so "no
  `ff 15` site" is **not** a data import. Data imports are a short whitelist of CRT symbols (`__p___argv`, `__argc`,
  `_acmdln`, ...); everything else is a function stub. A misclassified function bound to a zeroed data cell gives
  "call to arena address" crashes that look like pointer corruption.
- **TEB**: `fs:[0]` is the SEH chain end (`-1`), `fs:[0x18]` is the TEB self pointer. `fs:`/`gs:` operands fold to
  `@__fs_base` (+ displacement) in the lifter; a null `fs_base` crashes on the first `push fs:[0]`.
- **CRT imports**: generated shims (cdecl) for MSVCR/MSVCP names; `__getmainargs` must fill `argc`/`argv` with
  **guest** memory. `_errno()` returns a pointer to a per-thread int (bionic has no `__errno_location`).
- **`EncodePointer`/`DecodePointer`** are identity; **critical sections** need a handle table (store a small integer in
  the guest's 4-byte field, never a host pointer); `InitializeCriticalSectionAndSpinCount` must work, the engine
  initializes thousands.
- **`GetSystemInfo`** values matter to the engine's own allocator: `dwPageSize=0x1000`,
  `dwAllocationGranularity=0x10000`, 2 CPUs, `wProcessorArchitecture=0`. Wrong numbers make the allocator return
  NULL (`mov [eax],1` crash on a NULL block).

## 14.3 Lifting i386: what goes wrong that does not on x86-64
- **Registers are `i32` globals**, flags are `i1` globals; every memory operand is `zext i32 -> i64` then
  `inttoptr`. Direct calls push a 4-byte return address on the estack and the callee pops it (uniform callee-pops).
  Indirect calls/jumps go through `__ij_resolve(i32)`.
- **Instruction semantics that bit** (each was a real failure in run 6):
  - 3-operand `imul r, r/m, imm`: operands are `op1 * op2`, not `op0 * op1` (a table index computed as `ecx*ecx`
    instead of `ecx*0x14`).
  - 8/16-bit flag computation: SF/OF at the operation width, not the i32 result's sign.
  - x87 memory operands need their size (`fstp m32` vs `m64` vs `fild m16/m32/m64`) and `st(i)` register forms need
    a stack-to-stack helper.
  - `fs:`/`gs:` segment operands; `pushfd/popfd`; `cmpxchg8b`; `push/pop 16-bit` registers.
- **Discovery**: E8/E9 targets + exports + entry + TLS callbacks + SEH handler table are not enough. The engine calls
  **mid-function addresses** from its own thunk tables (`call esi` with a pointer loaded from data, or a computed
  `lea`). Mark any imm32 that lands in `.text` as a function start too (run 6: 120,979 -> 124,545 functions).
  A too-eager split is less harmful than an unlifted target: an unlifted target goes to a logging stub that returns 0.
- **Entry block rule (important)**: if a guest loop's header is the function's first instruction, the back-edge
  branches to `L_<entry>`. At `-O0` the AArch64 prologue (`sub sp; str x30,[sp,#176]`) sits in the entry block, so a
  back-edge to it re-executes the prologue and **overwrites the saved return address with the LR of the last call**.
  The epilogue then `ret`s into the middle of the function and pops the estack dry (symptom: `ebp`/`esp` become
  values that look like arguments or code addresses). Fix: give every function whose first label is branched to a
  separate LLVM entry block (`entry_sec: br label %L_<hex>`).

## 14.4 Boot walk (what to expect)
- The boot is a chain: exe CRT -> `WinMain`/`RunGame` -> engine DLL CRT attach (`_CRT_INIT`-style: critical sections,
  `EncodePointer`, locale) -> engine init (allocator, path canonicalize, config) -> D3D9 -> assets.
- Keep `W32_TRACE`, `W32_VERBOSE` env switches and a crash handler that prints `guest pc`, registers **and walks the
  estack for code-looking return addresses**; it turns "some pointer is wrong" into "which frame".
- gdb recipes that paid off: watch the guest `ebp` (or `esp`) global with a condition; watch the host `[sp,#176]`
  LR-save slot to see who clobbers a return address; break on a tiny lifted function's entry and print its `ebp`.
- Shims must never put a **host** pointer into a 4-byte guest field (critical-section `this`, argv, handles). Host
  pointers on Android sit around `0xa4xxxxxx` and truncate to garbage that looks like a valid guest address.
- Every unknown import that is called must be a shim, not a zero-returning stub: the engine frequently stores a
  returned pointer and dereferences it later (`GetModuleFileNameW`, `PathCanonicalizeW`, `EncodePointer`).

## 14.5 Android delivery for a 32-bit Windows game
- Process model: exec'd child process (the 4 GiB arena almost never fits inside ART's address space).
  `lib/arm64-v8a/libgame.so` is the runtime binary; stash the base dir (DLLs/exe, later data) in assets; the
  Activity unpacks, launches it, tails `files/log.txt` into a TextView and offers **Share log**.
- Build the runtime for bionic with `-fuse-ld=lld` (NDK lld rejects `-Ttext-segment`; PIE is fine), and **bound the
  clang parallelism** (`JOBS=3`): 12 parallel compiles of ~150 MB IR starved a 10 GB VM to death.
- The same log on host and in the emulated bionic rig is the proof that the wall is the engine, not Android.


## 14.6 Run 9 (Hamsterball 3.6.B): reloc-stripped static-CRT PE32, D3D8 and a tilt/touch phone port
Companion to the W25-W31 bug classes and 08 s3c. Target: 1.4 MB `Hamsterball.exe`, PE32/i386 image base `0x400000`, relocations stripped,
173 imports, static MSVC CRT, Direct3D 8 + DirectSound 8, no CRT DLLs. Host ARM64 reached menus and the 3D Warm-Up Race; in-app Android `.so`
(owner's phone) ran menus and race with the on-screen menu pad, with tilt-control defects fixed across v1.1-v1.3.
- **Discovery without `.reloc` (W25):** E8/E9 + exports + imm32-in-text were not enough. Scan every byte of every section for code-VA dwords
  (callbacks, static initializers, switch tables); seed continuations after the MSVC `_setjmp` call site; scan `jmp [reg*4+table]` switch tables;
  recognise MSVC EH prologues (`push imm; push imm`, static-CRT callbacks such as the OGG `fread` callback). Iterate to a fixpoint and log every
  unlifted indirect target; Hamsterball converged at 5,926 functions, 0 unresolved. A missed callback showed as a zero-returning unlifted stub
  (looked like an empty read), so make the stub log fatal during bring-up.
- **Static-CRT setjmp/longjmp (W26):** a host `_setjmp` cannot resume lifted code without the guest register frame. Key a host slot by the guest
  frame pointer in each call-continuation start; a longjmp shim restores guest `ebp/ebx/edi/esi/esp/eax` then jumps to the continuation. Emit guest
  return addresses as image VAs (`base + RVA`), because static prologues/SEH read their own return address.
- **CPU rules that bite audio codecs (W27):** preserve EFLAGS.ID across CPUID (cleared ID selected the MMX IDCT path and overflowed the guest stack
  at 3D audio init after OGG loaded); implement SSE/SSE2/MMX/3DNow and 8/16/32-bit mul/div helpers before content decoders run. Test CPUID with ID
  set and clear.
- **Case-insensitive paths (W28):** guest `DATA\HS.CFG` vs extracted `Data/HS.CFG` and backslashes; resolve every path component in the guest-to-host
  shim (`ci_resolve()`), and verify each shipped filename is reachable through the shim, not only present on disk.
- **D3D8 is not D3D9 (W29):** implement a dedicated D3D8 COM object (239 vtable slots parsed from the header; caps struct `0xd4`) and GLES3 backend:
  CPU fixed-function T&L/lighting, FVF stride table (`0x144` screen-space 2D, `0x152` lit 3D, `0x112` unlit 3D), A8R8G8B8/X8R8G8B8 BGRA->RGBA
  uploads, D3D8 defaults (MODULATE, TEXTURE*DIFFUSE, WRAP, POINT, no mips), `glCullFace` from `D3DRS_CULLMODE` with `glFrontFace(GL_CCW)`. Validate a
  textured triangle and a screen-space quad before the first game 3D scene.
- **DirectSound8 + BASS (W30):** real COM device + secondary-buffer objects, duplicate buffers share PCM, mix active buffers in the SDL2 callback
  (44.1 kHz stereo S16); verify with a host trace (Hamsterball: 61 primaries, 341 duplicates, `Play` at race start). A success-returning BASS stub
  leaves `.mo3` music silent: record it as a gap; do not call music working without an audio-level check.
- **Teardown crash vs gameplay crash (W31):** an `atexit`/static-destructor null deref appeared as `signal 11 ... guest pc ...` at the end of a
  device log while menus and race were fine. Record exit faults separately, install the fatal handler, use the `_exit(rc)` rule (A6/A13) when
  destructors are not needed, and ask the owner whether the crash happened while playing or leaving.
- **Android packaging/input gates:** link the `.so` with `-Wl,--no-undefined` and run `scripts/check_so_symbols.py` on the APK (the missing
  `globals32.o` TLS/x87 bank failed bionic dlopen, A44); test the touch/tilt state machines on the host and ship transition logs (08 s3c, A45-A49,
  T37). The separate `motion[]`/`held[]` key banks are the single most important input fix for a sensor + pad game.

## 14.7 Run 10 (TMNT 2: Battle Nexus): RenderWare on D3D9 fixed function, CRI movies, four pads
4.8 MB PE32 exe, no relocations, static CRT, 27,178 lifted functions, 152 imports. Reached on ARM64 Linux: movies with sound, menus, two stages, two-player
combat, save and load (functionally tested). Build 1 ran on a Galaxy S23 at 1440x1080; its log shows 44.6-60.0 fps, steady 59.9-60.0 in stages and menus after
startup (4.9-12.8 ms CPU, 0.6-1.2 ms present), with some flicker. Build 3/4: owner reports "works really well" and the flicker is gone (no fps log). A coherent copy of lifter, runtime and scripts is in
`kit/windows/d3d9-game/`; start from it for the next i386 game with D3D9, DirectSound and DirectInput 8.

1. **Test instructions before the first run.** `tests/insn_diff.py EXE` wraps every distinct instruction form of the exe, lifts it and compares it with Unicorn
   on random inputs (842 forms, 20,206 runs, under 30 s). Run it after every lifter change.
2. **List the missed pointers** after discovery (W34). `lift_pe.py --only RVA,...` lifts the few missing functions as an extra chunk: 25 s instead of a full
   relift. Add the new starts to `funclist.txt` before generating the image table.
3. **Fixed function on GLES:** generate one GLSL program per state combination (lights, texture stages, fog, alpha test) instead of doing T&L on the CPU.
4. **Display modes:** games of this age accept only 4:3 and may filter the list again. After a fullscreen CreateDevice/Reset the window size and
   `GetSystemMetrics` must follow the mode. Present letterboxed.
5. **Free memory for real.** HeapFree and VirtualFree must reuse memory, and D3D objects must be freed once released and unbound. Android leaves about 450 MB
   below 4 GiB. Log live and used MB every 1,000 frames.
6. **Frame limit:** the phone presents at 120 Hz. Limit to the rate the game expects.
7. **Drive the host run by frames, not milliseconds.** `src/w32/devctl.c` + `scripts/ctl.py 'ptap 0 1' 'f 60' 'shot a'`. On a loaded machine a 100 ms press
   fell between two frames and looked like an input bug. State units in the tool's help: stick values are percent.
8. **Reach later stages early.** A save edited to unlock the map exposed W34 within one fight; the first stage alone had passed.
9. **Compile with a native clang** and use the NDK only to link when its clang is an x86 binary under emulation (about 15 times slower).
10. **Profile the heaviest scene before the device build** (W37, W38). Software GL hides the problem: check what share of the time is in the game binary.
    Tag guest memory and CPU state as non-overlapping (`scripts/tag_alias.py`); without it every guest store reloads all registers.
11. **Play the APK's library under Android's own linker64, without a GPU.** With `W32_CTL` set, the packaged `.so` can be driven by frames into a fight. That tests
    bionic, TLS and relocations, and the `PERF:` log line gives CPU per frame without the renderer. Start the harness with no spinner threads when measuring.

## 14.8 Run 10, after the first phone test: frame rate, widescreen, flicker
**Patching a lifted game.** `scripts/guest_patch.py` edits the lifted IR from a short list (`hook RVA` renames the lifted function to `..._orig` and lets C code
take its place, `jump`/`nojump VA` fixes a conditional jump). Idempotent, so it runs in every build. Hooks work through the emulated stack: arguments at `esp+4`,
return address at `esp`, and a hook that does not call the original pops the return address itself.

**Widescreen for a RenderWare 3 game** (`src/w32/tmnt_wide.c`). Five places, found in this order; each one alone leaves a visible fault:
1. the display-mode filters (width limit, 4:3 test);
2. `RwCameraSetViewWindow`: multiply x by the ratio to 4:3. Vertical view unchanged, and culling follows the window;
3. the game's own 640x480 screen for sprites: x from -320k, width 640k, so units stay square and the 4:3 layout is centred;
4. `Rt2dDeviceSetMetric`: the same screen for text. Without it letters are stretched;
5. the caller of `Rt2dDeviceGetStep` that fits 2D animations to the screen (title, map, legends). Without it they are stretched, and shifted once 4 is done.
Check title, menu, map, play, pause and a movie. Movies and painted backgrounds stay 4:3 with bars here; the owner of run 11 wanted them to fill the screen: W70.

**Frame rate.** A game's own limiter plus the presenter's gives 48-57 fps although the CPU needs 9 ms (W39). Remove one. Do not ask the display for a
fixed 60 Hz with `Surface.setFrameRate`: build 2 did, was slow on the phone, and build 3 runs without it (s14.9; cause not isolated).

**Flicker that a host recording does not show** (W40). `rec NAME N` in `devctl.c` stores N frames, `scripts/flicker.py` finds pixels that change back and forth.

## 14.9 Run 10, build 2 to build 3: a slow phone build that was fast on the host
Build 1's log at 1440x1080 shows 44.6-60.0 fps, steady 59.9-60.0 in stages and menus after startup (4.9-12.8 ms CPU, 0.6-1.2 ms present), with some flicker.
Build 2 looked right but the owner reported a dramatic frame rate drop; its log at 2340x1080 shows 51.7 fps then 24.5 fps (38.1 ms CPU).
Build 3: "works really well" and the flicker is gone (owner's words; no fps log of build 3/4).
Three things changed at once, so **which one was the cause is not known**. Treat all three as suspects in another port:
1. about 100 buffer map/unmap calls per frame, replaced by persistent mapping with frame fences (W45);
2. a fixed 60 Hz display request, removed;
3. no CPU clock hints, now an `APerformanceHint` session.

**Publishing (build 4).** When the owner asks to publish a commercial game, put the app and the data in a public release and set `auth none`; build 3's
private-token manifest was replaced. GitHub release assets are capped at 2 GiB: the stored 2.15 GB zip failed with HTTP 422; the deflated 1.71 GB
zip uploaded, and `make_manifest.py` had to be run again on that zip because compression changes offsets and method (T38).

**Order for the next port.** Start with this renderer, not with that of build 1 or 2. Put each phone-only change behind a switch the owner can reach (`W32_SAFE`,
the "Renderer" button), and change one group per build when the phone is the only place to measure. Get a log of the good build too: without it the
improvement has no number.

## 14.10 Run 11 (Far Cry, 2004): one exe and 25 engine DLLs
State: **device-run** on a Galaxy S23 (Android 17, app 0.2): 52-60 fps at 2344x1080 with power saving on, 14-18 ms CPU and 5-6 ms GPU per frame, until the heap ran out (W65). The fix (0.3) is executed under Android's linker with that phone's memory layout, not yet device-run. Scripts: `kit/windows/d3d9-game/multi-image/`.
1. **Lift every DLL on its own** with a prefix per image, the CRT DLLs included (W55). Imports bind to lifted exports first; attach in dependency order.
2. **Choose the load bases for the phone, not for Windows** (W57), before the first full compile: changing them later means lifting and compiling everything again.
3. **Boot with the engine's null renderer first**, if it has one. It separates runtime faults from graphics faults.
4. **Programs the game starts** become a second native program (W54). Android only allows starting files from the native library folder: name it `lib*.so`, set `extractNativeLibs`.
5. **Use the engine's script console** as a debugger: positions, bindings, loading a level by name, giving ammunition. Many "lifter bugs" are answered there (W58).
6. **Wide picture:** patch the camera ratio in every DLL that inlines the camera class (W63).
7. **Before the first phone build:** build a folder with exactly the files of the download list plus what the app writes, start from that, and load every level under the Android linker (T40).
8. **After the first phone log:** copy its `low memory in use` lines into `W32_FAKE_MAPS`. The layout belongs to the Android version, not to the phone model (W65).
9. **Then make it fast to come back to.** Profile one level load and one frame on the host, apart from the software GL (`multi-image/frame_cpu.sh`). In run 11 five causes took a Training load from 137-151 s to 28 s on the host: missed export lookups (W72),
   a loading screen that waited for the display (W73), a shader cache thrown away at every load (W74), translated zlib (W75) and shared condition flags (W78). Log the time of every load, so that a phone log answers the question. Keep the game in memory while the player is elsewhere (W76).
   With a software GL a "precaching" step that renders the level takes most of a load; that share says nothing about a phone.

## 14.11 Run 12 (Psychonauts, 2005): MSVC runtime DLL, shader model 2, script coroutines
State: see `runs/psychonauts/PROJECT_STATE.md`; an APK runs in the Android emulator, no phone yet.
1. **Build for the PC first** (`T=x86_64-linux-gnu`), the ARM64 build right after the first screen works. A tail call out of a function that holds a `setjmp` was harmless on x86-64 and fatal on ARM64 (L38).
2. **Test the C runtime shims on their own** before looking for lifter bugs. `qsort` did nothing (W86) and `_snprintf` into its own argument lost the text (W87); both showed up far away, as missing objects and a wrong level.
3. **Follow failed file calls.** The game makes its save folder only when the error is 3, not 2 (W85).
4. **Translate and compile every shader of the game in one batch** before playing. Compiling is not enough: the bone matrices were wrong in shaders that compiled (W88). Look at an animated character early.
5. **Coroutines**: search the exe for an instruction that loads `esp` from memory between `_setjmp3` calls (W81).
6. **A loading screen with moving pictures** means a second thread draws (W82).
7. **Save, quit, start cold, load**: this found W85 and W87, which no first run through the game shows.
8. **Touch in menus made for a mouse**: find the game's cursor sprite among the 2D draws, move the mouse until it is under the finger, then click. Not the A button (W92).
9. **Read what each screen accepts.** Here only Esc skips a film and only Enter ends the nickname, so the touch buttons MENU and A send those keys as well.
10. **Run the APK in the emulator before it goes to the owner** (`android/emulator.sh`, T46): first start, skip films, new profile, load, leave and return.
