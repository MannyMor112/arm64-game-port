# W. Windows PE / i386 runtime classes (run 6b, Far Cry 3; companion to [14](../14-windows-i386-runtime.md))
- **W1. Entry-block prologue clobber**: a guest loop named the function's first instruction as its header; at -O0
  the back-edge re-runs the AArch64 prologue (`str x30,[sp,#176]`), so the epilogue `ret`s to the last call's LR and
  the estack is popped dry (symptoms: `ebp` = an argument, a code address, or a huge value; `ret` into mid-function).
  Detect: watch the host LR-save slot or the guest `ebp`; a function whose first label is a branch target. Fix:
  separate entry block (`entry_sec_<hex>: br label %L_<hex>`) for every such function (lifter emits it).
- **W2. 3-operand `imul r, r/m, imm` lifted as `op0 * op1`**: table index becomes `ecx*ecx`; symptom is a write far
  outside the table (often into `.rsrc` or `.data`). Fix: operands `op1 * op2` when `len(ops)==3`.
- **W3. 8/16-bit flags computed at i32 sign**: `cmp al, x` / `setcc` on 8-bit operands used the i32 result sign for SF
  and "same sign" for OF. Compute SF/OF at the operation width.
- **W4. Host pointer stored in guest memory** (critical-section `this`, argv, handles): truncating a 64-bit host
  pointer to the guest's 4-byte field. On Android the truncated value (~0xa4xxxxxx) may look like a valid guest
  address; on glibc it is garbage. Fix: handle tables / guest allocations (`w32_guest_alloc`) for every value the
  guest keeps.
- **W5. Data-import misclassification**: "no `ff 15 <iat>` call site" used to mark an import as data; engines also call
  via `mov reg,[iat]; call reg`, so ~50 functions got zeroed cells and were called as code (resolver said "call to
  arena address"). Fix: whitelist CRT data symbols only; everything else gets a function stub.
- **W6. Unknown import bound with arity 0**: a stdcall Win32 import whose name has no shim entry cleans up 0 words;
  each call leaks its arguments and `esp` drifts (symptoms: locals read as pointers a few calls later). Fix: exact
  arity for every implemented shim; derive from call sites only as a fallback; keep the "MISSING import" log line.
- **W7. `GetSystemInfo` with wrong page size/granularity**: the engine's own allocator returns NULL and the caller
  dereferences it (`mov [eax],1` with eax=0). Give realistic values (PageSize 0x1000, Granularity 0x10000, 2 CPUs,
  Architecture 0) and a Win7-era `GetVersionEx`.
- **W8. Mid-function call targets left unlifted**: the engine calls addresses inside larger functions through thunk
  tables; unlifted targets returned 0 silently and crashed later. Fix: also mark imm32 values in `.text` as starts
  (124,545 fns vs 120,979 in run 6b) — the too-eager split is only a problem for W1 (fixed by the entry block rule).
- **W9. Null `fs_base` (SEH TE B)**: first `push fs:[0]` in `__tmainCRTStartup`/prologues faults. Build a TEB in the
  arena: `[0]=-1`, `[0x18]=self`; fold `fs:`/`gs:` operands to a base global in the lifter.
- **W10. Bionic `_errno()` and `-Ttext-segment`**: msvcrt shims must not call glibc-only `__errno_location` (own
  per-thread cell); NDK lld rejects `-Ttext-segment` (use PIE; the runtime must tolerate its own random high base).
- **W11. 12 parallel clang jobs on a 10 GB VM**: the link never runs; the box locks up. Bound the lifted-chunk build
  to 3 jobs (or `wait -n`).
- **W12. `WH_GETMESSAGE` hook unread / hook trace floods device log** (run 6, SS2): menu input arrived through a
  `SetWindowsHookExA(WH_GETMESSAGE)` callback; calling the hook unblocked menu->gameplay, but `SS2_QUIET=1` only
  suppressed `Win32 import ` lines, so `Win32 hook WH_GETMESSAGE` filled the 32 KB log tail and hid the first device
  `exit(2)` crash. Fix: suppress both `Win32 import ` and `Win32 hook ` under `SS2_QUIET=1`, flush `stderr` before
  every `exit(2)`, and display the final non-empty log line in the Activity status banner.
- **W13. `vs_1_x` `expp`/`logp` lowered as scalar `exp2`/`log2`** (run 6, SS2): in Shader Model 1.x, `expp` writes
  `(2^floor(x), x - floor(x), 2^x, 1)` and shaders use `.y` for trig range reduction; lowering it as scalar `exp2`
  blew up additive billboards to cover the screen in white. Fix: implement 4-component `expp1`/`logp1` for `vs_1_x`
  (scalar only in SM2+), verified with a per-draw capture (`SS2_GL_CAPTURE`) and an execution unit test.
- **W14. GLSL uniform block member name collision across stages** (run 6, SS2): declaring `uniform VC { vec4 c[256]; }`
  and `uniform PC { vec4 c[224]; }` in the same linked program fails to link because uniform block member names share
  program scope in GLSL ES 3.00. Fix: use distinct names (`vc[]` and `pc[]`).
- **W15. Guest heap / D3D9 buffer table exhaustion during level gameplay** (run 6, SS2 build 14): Greendale loaded to
  252–254 MB in guest heap and crashed `CreateVertexBuffer` (`IDirect3DDevice9!slot26` returning `false`) when a 1.42
  MB allocation pushed past the 256 MB heap (or 1,024-slot buffer table). Expanding the heap to `0x51000000+0x20000000`
  collided with `VirtualAlloc`'s `VM_BASE` (`0x60000000`, caught by `check-startup-components.sh`). Fix: map the heap
  at `0x32000000..0x50000000` (480 MB, clear of relocated DLLs, `THUNKS` at `0x50000000` and `VM_BASE` at `0x60000000`),
  bump `buffers[]` to 4,096, and log explicit allocation failures.
- **W16. Lifted `msvcr71.dll` x87 math edge-case abort** (run 6, SS2 build 15): gameplay hit `Unsupported lifted code
  at 0x7c343a5f` inside `msvcr71.dll!asin` when a domain/range check took an unmodelled x87 path. Fix: intercept all
  `msvcr71.dll` cdecl and `_CI*` math exports (`asin`, `acos`, `atan`, `atan2`, `sin`, `cos`, `tan`, `sinh`, `cosh`,
  `tanh`, `exp`, `fmod`, `log`, `log10`, `pow`, `sqrt`, `floor`, `ceil`) in `dispatch()` via native ARM64 `libm`.
- **W17. Dynamic VBO `glBufferSubData` stalls Adreno GPU pipeline** (run 6, SS2 build 15): device telemetry (`SS2_PERF=1`)
  showed `buf=10.5–14.4 ms/frame` for only 87–246 KB of VBO uploads because Adreno stalled waiting for in-flight draws
  reading the same VBO. Fix: forward D3D9 `Lock` flags; orphan full-buffer and `D3DLOCK_DISCARD` (`0x2000`) updates via
  `glBufferData(..., NULL, GL_STREAM_DRAW)`, and update `D3DLOCK_NOOVERWRITE` (`0x1000`) / dynamic sub-ranges with
  `glMapBufferRange(..., GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT)`.
- **W18. AAudio `AAUDIO_ERROR_DISCONNECTED` (-899) from an exec'd Android child process** (run 6, SS2 builds 14–15):
  `AAudioStream_requestStart` returned `-899` on Galaxy S23 even after falling back from `LOW_LATENCY` to `NONE`. Fix:
  create a private FIFO (`Os.mkfifo` in `getFilesDir()`), write non-blocking 44.1 kHz stereo s16 PCM from the child
  (`SS2_AUDIO_FIFO`, `SIGPIPE` ignored), and stream it into `MainActivity`'s `AudioTrack` (`USAGE_GAME`).
- **W19. Lifted IR shipped at `-O0` causes multi-minute level loads and low FPS** (run 6, SS2 build 13): compiling the
  15 lifted `.arm.ll` modules at `-O0` produced a 140 MB binary that took 187–222 s to load Greendale on Galaxy S23.
  Fix: compile lifted modules at `-O1` (parallelized with `wait -n` into a separate `obj-O1/` cache) and add a 16K
  direct-mapped cache in front of `find_lifted()`. Binary shrunk to 96 MB, load dropped to 69.3 s (3.2x faster), and
  `android/check_package.sh` remained byte-identical to `-O0`.
- **W20. Synchronous `glReadPixels` + CPU swizzle + Java `Bitmap.setPixels` stalls presentation** (run 6, SS2 build 13):
  reading back 1024×768 RGBA synchronously, swizzling to XRGB in C, and looping over 786,432 ints in Java before
  `Bitmap.setPixels` added heavy per-frame overhead. Fix: add `SS2_FRAME_PIPE=rgba` using double-buffered GLES 3 PBOs
  (`GL_PIXEL_PACK_BUFFER`) into `Bitmap.copyPixelsFromBuffer` with `setHasAlpha(false)` (Java side measured `0.49 ms`
  copy + `0.02 ms` UI draw on Galaxy S23), keeping `SS2_FRAME_PIPE=1` for deterministic frame diffs.
- **W21. Conditional fall-through into a lifted function start returned instead of tail-calling** (run 6b, Far Cry 3,
  b76): a conditional branch whose fall-through `nxt` was itself a discovered function start (so outside the current
  range) made the emitter `ret` from the current function; the caller's `pop ebp` then read the return address
  (`ebp = 0x896c6`) and the next deref faulted with `ecx = 0xfffffff8`. Fix: in `lift_pe.py` `finish_fall`, when the
  fall-through address is another function start, emit `musttail call @f_<nxt>()` + `ret` (not a bare `ret`);
  iterate discovery to a fixpoint (referenced `@f_<hex>` targets, up to 8 rounds; 152,035 fns lifted).
- **W22. Local taken branch dropped when fall-through ends the function range; retroactive label needs a terminator**
  (run 6b, Far Cry 3, b76): `jcc/loop` with a local taken target calls `finish_fall`; when the fall-through left the
  range `finish_fall` returned `"term"`, and the code returned `"term"` for the whole instruction, so the local
  target block was never emitted — 84 undefined `L_<addr>` labels across the chunks (`br label %L_5cbff` with no
  defining block). Separately, labelling an instruction already emitted mid-block (misaligned function start decoded
  into another block, e.g. 0x5cbfa -> 0x5cbff) must insert `br label %L_x` before `L_x:` or llvm-as fails
  ("expected instruction opcode"). Fix: return `[t]` when `finish_fall` returns `"term"` in both conditional and
  loop/jecxz paths; in `translate()` when `addr in seen` flush the pending `br` target by retroactively inserting
  `br label %L_x` (if previous line not a terminator) + `L_x:` and shifting `addr_line`; `pending_label` flushed in
  `body()`. Pilot-lift the offending addresses with `--only` and `llvm-as` before a full re-lift.
- **W23. PE discovery treated small immediates as RVAs -> false function starts and UNDEF wall** (run 6b, Far Cry 3,
  b78): `discover()`'s imm32 scan compared immediate values directly against code RVA ranges, but image pointers in
  FC3.dll are VAs (`base + RVA`); small constants like `mov eax,0x2020` / `xor eax,0x201f` became bogus starts that
  sliced real functions (`f_game_201f` = 1 byte, undecodable -> `w32_undef` then CRT abort). Fix: only accept
  immediate operands in `[base, base+image_size)` and normalize to `t = v - base` before `pe.is_code(t)`.
- **W23b. Stale chunk files survive a re-lift with fewer chunks** (run 6b, Far Cry 3, b79): after discovery shrank
  from 148k to 137k functions, old `build/ir/exe/c11.ll/.o` stayed on disk and the link failed with duplicate
  definitions (`f_exe_1738`, ...). Fix: `build32.sh` removes `$outdir/c*.ll` and `$outdir/c*.o` before lifting.
- **W24. Vtable/function-pointer targets missed by code-only discovery -> unlifted stub returns 0 and corrupts
  refcounts** (run 6b, Far Cry 3, b80): methods reached only through vtable slots (e.g. 0x10089352 in a `.rdata`
  vtable) were never function starts because no direct call/jmp/imm referenced them; `__ij_resolve` returned the
  unlifted stub (returns 0), and a later refcount helper stored through `ecx` (0 -> 0x4) and faulted at host 0x4.
  Fix: in `discover()` parse `.reloc` IMAGE_REL_BASED_HIGHLOW entries; any relocated dword whose stored value is a
  code VA (`pref_base <= v < pref_base + image_size`) is an address-taken code pointer (vtables, function-pointer
  tables, static initializers, inline switch tables) -> add `v - pref_base` as a start. FC3.dll 137,619 -> 220,029
  starts; farcry3.exe 33 -> 40. Re-lift after changing discovery: a mid-function or table-base start only adds
  unused lifted code, but missing indirect targets fail at runtime.

Run 9 (Hamsterball 3.6.B, PE32/i386, 1.4 MB, static MSVC CRT, relocations stripped, Direct3D 8): host
ARM64 reaches menus and the 3D Warm-Up Race; owner's ARM64 phone device-run (launches, renders the race, menus
and touch pad work from v1.2); v1.3 tilt-drift fix built. Details in [14](../14-windows-i386-runtime.md) s14.6.
- **W25. Reloc-stripped PE32 discovery needs byte scans and MSVC EH/switch seeds** (run 9): with no `.reloc`,
  function-pointer tables/callbacks and some switch targets were not found; a missed callback reached the
  unlifted stub (returned 0, looked like an empty fread). Fix: scan every byte of every section for code-VA
  dwords, add the continuation after the MSVC `_setjmp` call site (`call <setjmp-thunk>`) as a lifted start,
  scan `jmp [reg*4+table]` switch tables, and recognize MSVC EH prologues (`push imm; push imm`) that static CRT
  callbacks hide behind. Iterate discovery to a fixpoint; Hamsterball converged at 5,926 functions, 0 unresolved.
- **W26. Static-CRT setjmp/longjmp must stay in guest state** (run 9): replacing `_setjmp` with a host `_setjmp`
  but returning into lifted code without restoring guest `ebp/ebx/edi/esi/esp/eax` breaks the continuation. Fix:
  key a host `setjmp` slot by guest frame pointer in each call-continuation start, and make the longjmp shim
  restore the guest register frame before jumping back to the saved continuation. Also emit guest return
  addresses as image VAs (`base + RVA`): static CRT prologues/SEH read their own return address.
- **W27. CPUID must preserve the EFLAGS ID bit** (run 9): lazy flag emulation cleared EFLAGS.ID across CPUID,
  selecting the MMX IDCT path in the static CRT's audio codec and overflowing the guest stack at `0x4b758c`
  (symptom: stack overflow after an otherwise successful OGG load). Keep an `id_flag` across flag pack/unpack and
  test CPUID with ID set/clear. Also implement SSE/SSE2/MMX/3DNow and 8/16/32-bit mul/div helpers before audio
  codecs run.
- **W28. Windows paths are case-insensitive, Android/Linux are case-sensitive** (run 9): the game requested
  `DATA\HS.CFG` while the extracted file is `Data/HS.CFG`, and backslashes differ. Resolve each path component
  case-insensitively (`ci_resolve()`) in the guest-to-host path shim; verify every shipped asset filename is
  reachable through the shim, not just that the file exists on disk.
- **W29. D3D8 fixed-function T&L is not the D3D9 shim** (run 9): D3D8 struct sizes, caps layout (`D3DCAPS8`
  `0xd4`), method vtables (239 slots, parse from the header) and fixed-function pipeline differ. Implement a
  dedicated D3D8 COM object + GLES3 backend: CPU fixed-function T&L/lighting, FVF stride table (`0x144` 2D
  XYZRHW|DIFFUSE|TEX1; `0x152` XYZ|NORMAL|DIFFUSE|TEX1; `0x112` XYZ|NORMAL|TEX1), A8R8G8B8/X8R8G8B8 BGRA->RGBA
  uploads, D3D8 texture-stage defaults (MODULATE, TEXTURE*DIFFUSE, WRAP, POINT, no mips), and `glCullFace` from
  `D3DRS_CULLMODE` with `glFrontFace(GL_CCW)`. Validate with a textured triangle and a 2D screen-space quad
  before the game's first 3D scene.
- **W30. DirectSound8 secondary buffers and BASS `.mo3`** (run 9): implement DirectSound as real COM device and
  secondary-buffer objects (Create/Duplicate/Lock/Unlock/Play/Stop/volume/pan/frequency/status/cursor; vtable slots
  checked from the SDK header), share PCM on duplicate buffers, and mix them in the Android SDL2 callback
  (44.1 kHz stereo S16). Verify with a host trace (Hamsterball: 61 primaries, 341 duplicates, `Play` reached at
  race start). A success-returning BASS stub leaves `.mo3` music silent: record it as a gap or decode/bundle a
  real MO3 path; do not report music as working without an audio-level check.
- **W31. Shutdown-only exit crash can be mistaken for gameplay input failure** (run 9): after v1.1 input fixes the
  log ended `signal 11 ... guest pc 0x427a44` in an `atexit` destructor (`0x4279f0`, deref `[esi+0x230]` with
  null) during process teardown; the game had reached all menus and the race. Record exit/teardown faults
  separately, install the fatal handler and use the `_exit(rc)` rule (A6/A13) when destructors are not needed,
  and ask the owner whether the crash happened while playing or when leaving.
- **W32. Movies black or frozen because the play cursor does not advance** (run 10, TMNT 2): CRI Sofdec/ADX (and other middleware) uses
  `IDirectSoundBuffer::GetCurrentPosition` as the clock for video frames. A stub that returns 0, or a cursor that moves only when Android pulls audio,
  leaves the picture black while everything else runs. Advance the cursor in real time from the mixer, on the host too (10 ms thread, optional WAV
  capture), and make `Lock` return two ranges at the buffer end. Detection: the log shows Lock/GetCurrentPosition repeating with one value.
- **W33. D3D9 shader and vertex-declaration objects are not resources** (run 10): `IDirect3DVertexDeclaration9`, `...VertexShader9` and `...PixelShader9`
  derive from IUnknown: 5 slots, GetDevice 3, GetDeclaration/GetFunction 4. A generic 11-slot resource vtable calls the wrong method and unbalances
  the stack. `GetDeclaration` writes the element count; the value passed in is not a limit. Derive every vtable from the SDK header, including its base.
- **W34. Function after a tail `jmp` without padding is never discovered** (run 10; refines W25): a pointer scan that accepts targets only after CC/C3/90/00
  or a known prologue rejected `0x4d3550`, listed in ten vtables, because the byte before it is the `50` of `jmp [edx+50h]`. Menus, movies
  and the first stage ran; the first fight crashed. Detection: `kit/windows/d3d9-game/scripts/missed_ptrs.py EXE FUNCLIST` lists every code pointer in data that is not a
  start. Fix: for aligned dwords in data sections, decode from the previous start and accept a target on an instruction boundary after `jmp` or `ret`.
  Of 1,960 rejected pointers 5 were functions; most others were text ("LACP" is 0x5043414c), protection leftovers and C++ exception handlers.
- **W35. Entry point inside a protection section** (run 10): an entry outside `.text` in an oddly named section (`.ysnkvb`) and few or fake imports means
  disc protection. Check it at intake, before lifting. Do not write a bypass. Ask the owner for a build they may use that starts in `.text`, record both
  hashes, and make the app's importer check the hash with a clear message.
- **W36. Saved options depend on the number of input devices** (run 10): the game stores six pad configurations from an array sized for the devices present;
  loading with more devices reads garbage and stops on an assertion. Report a constant number of controllers from the first start (four, idle if absent)
  and test save, quit, start, load. A single session never shows it.
- **W37. x87 as `long double` makes a 3D game unplayable on ARM64** (run 10): `x86_fp80`/`long double` is 128-bit software arithmetic there (`__multf3`,
  `__addtf3`). A fight spent 80% of its time in game code, nearly all of it in the x87 helpers. Detection: `perf report --sort dso,symbol` on the heaviest scene
  before the first device build; `__*tf3` near the top. Fix: keep the stack in `double` (MSVC code runs at 53 bits), keep the 64-bit integer of `fild qword` in a
  side array, inline the operations as bitcode (`kit/windows/d3d9-game/src/inline/`, `scripts/lifted_cc.sh`), and gate with `insn_diff.py`. Use
  `long double` only inside `fyl2x`/`f2xm1`, where `pow` needs it. Same scene afterwards: 25%.
- **W38. One TLS lookup per register in an Android `.so`** (run 10): the emulated CPU state is thread-local. In an executable each access is a fixed offset,
  but in a shared library every variable costs a TLS descriptor call, which the host build never shows. Count them: `readelf -rW chunk.o | grep -c TLSDESC_CALL`
  (315 in five functions). `-mllvm -aarch64-elf-ldtls-generation` shares one lookup per function (5). lld 14 rejects the relocations
  (`unknown relocation (528)`); link with GNU `ld`, and run the result under a real bionic linker before shipping.
- **W39. Two frame limiters in a row** (run 10): the game waited 16 whole milliseconds with `Sleep`, the presenter waited again for its own interval. The phone
  showed 45-57 fps with 8.4-11.7 ms of CPU per frame. Detection: fps below the cap while CPU per frame is far below 16.7 ms. Fix: hook the game's limiter out and
  pace once, in Present, against absolute deadlines (`clock_nanosleep` with `TIMER_ABSTIME`). Keep that pacing on the host too: without it the game ran several times too fast.
- **W40. Flicker on the phone only** (run 10, cause not confirmed on the device): shadows and effects lie exactly on the floor and are drawn by another shader; the
  desktop GPU gives both the same depth, a phone GPU need not. Countermeasures: `invariant gl_Position` in every generated vertex shader, D3D depth range through
  `EXT_clip_control` where present, a small polygon offset for blended draws that test but do not write depth. Record host frames first to rule out game logic:
  this game blinks the players in a steady six-frame rhythm for about a second after they enter a stage, with their shadows left in place. Ask the owner what flickers and when.
- **W41. Another session's process has the same name** (run 10): test scripts ran `pkill -x game` while a second port on the machine used the same binary name.
  Give every project its own process name and stop only that, or keep the process ID.
- **W42. The owner's log shows an old run** (run 10): the app appended all runs to one file and the log screen began with the oldest, so a report about build 2 came
  with build 1's numbers. One file per run (rename the last one), app version and mode in the first line, speed and error lines at the top because long pastes get cut.
  Compare pid and version with the previous log before reading any number. Log per 300 frames: CPU, swap wait, GPU time, slow and worst frames, core and clock,
  display rate, heat level, power saving. Ship phone-only renderer changes behind a button, so the owner can switch back without a new build.
- **W43. Host frame rate without a display is not a frame rate** (run 10): without a buffer swap or `glFlush`, llvmpipe drops a frame that the next clear overwrites. The
  host showed 60 fps; with a flush the same code ran at 41. Flush once per frame on the host and compare CPU time per frame.
- **W44. A Win32 shim shadows a GL function** (run 10): the runtime defines `glGetString` for games that import opengl32, and it wins at link time over the real
  one. Extension checks then fail silently and every optional feature stays off. Detection: log each optional feature as on or off. Fix: `eglGetProcAddress`.
- **W45. Buffer updates on a phone GPU** (run 10; build 3 with this fix runs well on the S23, but it changed two other things too, 14 s14.9): two uploads per draw meant about 100 map/unmap calls per frame. With `EXT_buffer_storage` map once,
  persistent and coherent, split the buffer into slices and reuse a slice after a frame fence (`pers_*` in `d3d9_gles.inc`). RenderWare also rewrites parts of shared
  "static" 128 KB buffers several times per frame: give those slices too.
- **W46. `bts [mem], reg` treated as modulo 32** (run 11): with a register index the memory form addresses a bit *string*: dword `base + 4*(index >> 5)`, signed. Old CRTs build
  the 256-bit separator set of `strtok`, `strspn`, `strcspn` and `strpbrk` this way, so every separator also matches the characters 32, 64 and 96 above it: `-profile` was split
  at `i` (0x69) because tab is 0x09. Symptom: text parsers that fail on some words. Fixed in both `lift_pe.py`; `insn_diff.py` now covers it (T38).
- **W47. Switch tables without relocations** (run 11): the scan stopped at 128 entries (a compiler's parser had 293), at an invalid entry 0 (`memcpy`'s alignment switch uses 1..3 only)
  and never looked below the base (`neg ecx; jmp [ecx*4+table]` in `memmove`). DLLs with `.reloc` were not hit, the EXE was. Do not find these crash by crash: `check_tables.py IR_DIR PE`
  reads every table independently of the lifter and lists targets that were not lifted.
- **W48. `pushfw`/`popfw` lifted as 32-bit** (run 11): `66 9C`/`66 9D` move the stack pointer by 2 and keep EFLAGS bits 16-31. Old CPU detection uses them; the game concluded "80286" and quit.
  IOPL, NT, AC and ID must also be writable, or a 486 is reported.
- **W49. A missing import breaks its caller, not itself** (run 11): an unshimmed stdcall import pops no arguments, so the crash comes one or two returns later with a wrong `ebp`. When `ebp`
  is a small number at a crash, look for the last `UNSHIMMED import` before it. Zero-returning stubs need the right argument count.
- **W50. Computed jump into a run of string moves** (run 11): the AMD `memcpy` in old CRTs does `add ecx, END; jmp ecx` into a row of `movsb`/`movsd`. Every byte of the row is an entry point.
- **W51. Function discovery stopped by a round limit** (run 11): a renderer DLL needed 12 fixpoint rounds and the cap was 8. A cap must be an error, not a silent stop; require
  "0 unresolved targets" in the lift log.
- **W52. Capability questions answered carelessly** (run 11): `CreateQuery(type, NULL)` asks for support and must not fail with INVALIDCALL; `WSAStartup` must echo the requested version;
  the D3D9 adapter ID selects the shader path in games of 2004-2006 (unknown ID = ps_1_1 only). `imports32.c` now names every call that returns a 0x8876xxxx error.
- **W53. `GetFullPathName` without normalising** (run 11): Windows removes `.`, `..` and doubled separators and sets the file part. Archive lookups compare the result as text, so
  `#include "../x"` failed only for files inside archives.
- **W54. The game starts a helper program** (run 11): the renderer runs `fxc.exe` through `CreateProcess` for each shader not in its cache. Lift the helper as a second native program with the
  same runtime (87 imports, about 14,000 functions, 73 ms per shader on the host), run it synchronously and return an event that is already set as the process handle. Ship the filled shader cache too.
- **W55. The CRT is a DLL** (MSVCR71/MSVCP71, run 11): lift it like any engine DLL instead of writing shims. Bind imports to lifted exports first, also for data exports; attach DLLs in
  dependency order; `_setjmp3` is then an import, so its continuations are found through the import slot and `jmp [iat]` thunks; `longjmp` can arrive through a pointer.
- **W56. Input devices that are created but never report** (run 11): the DirectInput mouse returned zeros from `GetDeviceState` and nothing from `GetDeviceData`, without a log line. Games read
  the mouse in either form; the kit now serves both, for mouse and keyboard, from `w32_mouse_move`/`w32_mouse_button`.
- **W57. DLL images on top of the Java heap** (run 11, found before the device by reading a phone's memory map): engine DLLs prefer 0x30000000 and up. In an Android app ART owns about 0x12c00000..0x4c387000 (Java heap)
  and 0x6f8c0000 upward (boot image) on the S23, and a fallback to `MAP_FIXED` would silently overwrite it. Lift every image for a base between 0x400000 and 0x12000000 (`--load-base`, `multi-image/images.txt`),
  make a busy image address fatal, and log the low map at start. `W32_FAKE_MAPS` occupies the same ranges on the host. The runtime takes the largest gap as heap and the others as reserve (`find_regions`, W65).
- **W58. Key names from the keyboard layout** (run 11): the input DLL names keys with `MapVirtualKeyEx` + `ToAsciiEx`. Our stub returned 0, so every one-character name ("w", "f", "1") was unknown and its binding was
  dropped without a message, while "spacebar", "lctrl" and the numpad kept working. It looked like one dead action (USE). Fixed: `src/w32/keys.c`, a US layout, also behind `GetKeyState`.
  Before suspecting the lifter, compare a key that responds with one that does not, and ask the game for its own binding list.
- **W59. A layout stub that answers "failure" politely** (run 11): `GetFocus` returned a constant that was not the window handle, so the game skipped input; an unknown class ID got a fake COM object, so it used a
  sound path that did not exist. A stub must return what the game compares against (the real window), or the documented error (`REGDB_E_CLASSNOTREG`).
- **W60. Sound effects through the Audio Compression Manager** (run 11): MS-ADPCM waves are decoded by `msacm32`. With zero-returning stubs the effects are silent and nothing is logged. `src/w32/msacm.c` decodes format 2;
  predictor sums are shifted right by 8 with sign, not divided.
- **W61. Files only the installer creates** (run 11): the store's depot listing lacked files the game needs (`app/*`, default profile). Diff the installed folder against the download listing and let the app create the rest.
- **W62. Settings ignored without a message** (run 11): the engine's config reader wants quoted values (`r_Width = "1560"`). Windowed mode computed a client size of -16 x -32 from border metrics of 0.
  Write the config the way the game writes it, and read the value back in the game.
- **W63. Vertical field of view from height/width** (run 11): engines of 2004 fix the horizontal angle, so a 19.5:9 screen loses a third of the picture's height. Patch the ratio to 0.75 where it is loaded, for the screen
  only and not for cube maps and projectors (`after ADDR FN` in `guest_patch.py`). Every DLL can have its own inlined copy of the camera class: search all of them for the same instruction pattern.
- **W64. The heap grew into the guest stack** (run 11): the arena holds the main stack at its bottom and the heap grows down from its top. A new "first region full" check forgot the stack's 8 MB, so the largest level
  crashed in a different function each time, with vertices and indices in the stack dump. When a level crashes in changing places, compare the addresses of the newest heap blocks with the stack range first.
  Test the switch to a second region on purpose, with `W32_FAKE_MAPS` making the first one small, not only on the one level that happens to need it.
- **W65. The free low addresses changed with the Android version** (run 11): the same phone model kept its Java heap in 0x12c00000..0x4c387000 before, and in 0x02000000..0x48200000 on Android 17. The second heap
  region was gone and the game stopped with "guest heap exhausted" after a few minutes, although the APK's library had passed all levels under the older layout. Take **every** gap below 2 GiB as a heap region
  (also above the boot images, minus the import stub window), and keep the copies of Direct3D resources above 2 GiB (`w32_res_alloc`): the guest only writes them through Lock pointers. That cut the guest heap of one level
  from 479 to 278 MB. Test with the layout of each phone log you have, and load several levels in one process (`multi-image/chain.sh`).
- **W66. Menus, loading screens and movies stretched on a wide phone** (run 11): 4:3 art drawn over the whole target. Widening the camera (W63) does not touch it. The presenter can tell these frames apart, because almost no
  draw writes depth to the back buffer, and shows them 4:3 with black sides (`w32_flat_43 = 1`). Map touch positions through `w32_flat_width()`, and wait a few frames before switching, or a level start flashes.
  Bars were not accepted by the owner either: see W70 for filling the screen.
- **W67. The sea is missing: occlusion queries answered 0** (run 11): `GetData` of a D3DQUERYTYPE_OCCLUSION returned success and 0 pixels, so the engine never drew its ocean; sun glare was missing for the same reason. No error appears
  anywhere. GLES has only `GL_ANY_SAMPLES_PASSED`: answer with the projected area of the quad drawn inside the query when anything passed (callers divide the count by that area), never wait for the GPU, return the newest finished
  result and "visible" before the first one (`occ_*` in `d3d9_ffp.inc`). A stub that answers "nothing" is a wrong answer; log it once.
- **W68. Bump formats refused, `texbem` not translated** (run 11): with the queries fixed the sea was drawn but skipped: ps_1_1 `texbem` failed in the translator and `CheckDeviceFormat` refused V8U8, so the ripple maps were not created.
  Look at `fail=` in the `present` log line: 1302 failed draws had been there from the start, 0 afterwards. Search the shipped shader cache for the texture instructions in use before the first run
  (`texbem`, `texbeml`, `texreg2*`, `texm3x2*`, `texm3x3*`, `bem`). V8U8 = `GL_RG8_SNORM` with blue read as 1; matrices from D3DTSS_BUMPENVMAT00..11 of the target stage.
- **W69. `mov a0.x` in vs_1_1 rounds down, `mova` in vs_2_0 to the nearest** (run 11): one rule for both picks the wrong noise table entry for half of the wave positions.
- **W70. Fill the screen with 4:3 menus without stretching** (run 11): the menu is a stack of 2D layers, so treat each draw by its rectangle. `w32_flat_views()` of the port returns one or more viewports per draw: background enlarged until it covers,
  borders with logos cut into left end, repeated middle and right end, side ornaments at the real edges, button column left, panels in the middle. No vertex or texture changes, only viewport and scissor. Reverse the same mapping for
  touch, and keep the gap between column and panels inert. Loading screens and movies: enlarge until the content fills the height, stretch the rest of the width.
- **W71. "My saves are gone" after a restart** (run 11): the files were there and the engine listed them; the main menu opened on "new game", saves were one tab further, and the list stayed empty until a tiny level name was tapped, while
  the pause menu lists them at once. On a phone, hidden means lost, and "new game" there overwrites them. Reproduce such a report with a kill and a fresh start as a normal player, not with the developer switch: the first fix ran only with it.
  To change a script inside an archive without shipping or editing game files, answer the request for the missing loose file with a few lines that load the original and wrap one function (`w32_missing_file()` in `kernel32.c`).
  If the engine prefers its archive, switch that preference only for this one request; left on, it cost 3,800 failed file lookups at start.
- **W72. A lookup that misses, asked 65,000 times** (run 11): D3DX calls `GetProcAddress("DebugSetMute")` for every shader and texture, and each miss scanned the 4,275-row shim table twice. On the software-GL host a level load
  fell from 137-151 s to 115 s by remembering answers, misses included (`w32_find_shim_addr`). A profile of the load (`perf record` on the game process, not on its wrapper script) shows it in the first lines; reading the code does not.
- **W73. The loading screen is part of the loading time** (run 11): the engine redraws its progress screen 750-1000 times per load, and every present waits for the display. Show about 10 of these frames per second and return from the
  others at once (weak `w32_skip_present()`, `fc_touch.c`): 115 s to 41 s on the host. Only while the loading screen is really up; the same shortcut in a menu or movie makes it stutter.
- **W74. A stubbed `SetFileTime` disables the game's cache** (run 11): the engine stamps each compiled shader with the time of its source and compares at the next start. With `SetFileTime` empty and `GetFileTime` constant every cache
  entry looked old, so 250-490 shaders were compiled again at every load, one process each. Implement both (`futimens`, `fstat`), also the times in `GetFileInformationByHandle`. Test: load a level twice and count helper processes; the second count must be 0.
- **W75. Decompression as translated code** (run 11): zlib 1.1.4 linked into the engine. Hook the one function that inflates a whole archive entry and call the native zlib from the port's own C file (`hook ID+RVA` in `guest_patches.txt`), with a switch back to the translated one for comparisons.
- **W76. A game this large does not survive in the background** (run 11): Android closes it within minutes and the player waits for a complete new start. A foreground service in the game's process, with a notification that leads back, keeps it for a limited time
  (30 minutes here); swiping the app away must still end it. Also shorten the start itself: skip the logo movies once a save exists, and put "Continue" at the top of the main menu.
- **W77. A PC menu fitted to the phone screen is still too small for a finger** (run 11): the owner asked for larger menus after W70 had them right. A wide screen has a third of its width free next to a 4:3 menu: split the menu into parts (side buttons, panel, questions)
  and enlarge each into that room (up to 1.7x here, `flat_views.example.c`), with the same mapping for touch. Then enlarge the widgets themselves in the menu's own script (row height, fonts, scrollbars, Yes/No), hide what needs a mouse (arrow under a finger, tiny lists) or
  makes no sense on a phone, and let a vertical swipe turn the mouse wheel. Look at every page: 3D previews, drop-down lists and text drawn over a grown panel each need their own rule.
- **W78. Shared condition flags cost a third of the frame** (run 11): the lifter keeps cf pf zf sf of in thread-local variables, so every function stores them before each call and return although hardly anyone reads them there. `flag_local.py` follows the flags through
  the whole image and gives every function its own copies; shared ones are used only where a flag really crosses a direct call. Benchmarked on the ARM64 host (Training, same spot, 60 frames): 9.9 to 6.1 ms of the program's own CPU per frame, level load 36-40 s to 28-29 s, binary
  145 to 95 MB. With the other fixes of W72-W75, old and new APK library under Android's linker: 18.6 to 13.9 ms per frame, level load 77 to 25 s. `lifted_cc.sh` runs it for whole images (`FLAGS=shared` switches it off). Checks: the game's shader compiler, translated the same way, gave byte-identical output for 378 real shaders (functionally tested), and `insn_diff.py` had the same result with and without it.
  Flags read after a call through a pointer are taken as dead; the pass prints how many such reads it saw. A compiler run as a second translated program is a strict test for any new pass.
- **W79. Imports by ordinal** (run 12): a DLL imports from another lifted DLL by number only. Bind by the export table's ordinal, not by name; an import without a name must not fall through to "missing".
- **W80. Guest pointers above 2 GiB sign-extended in shims** (run 12): `(void *)(intptr_t)x` with an `int32_t` address gives `0xffffffffb039c000`. Games see such addresses when resource copies live above 2 GiB (W66 and later). Fix: `(uintptr_t)(uint32_t)x` everywhere, in generated shims too; grep for casts from `int32_t` after every new shim.
- **W81. Script coroutines made from setjmp and a changed esp** (run 12, Lua-like VM of Psychonauts): the scheduler calls `_setjmp3`, loads esp with a private stack and calls the script; yield and resume are longjmps, and jmp_bufs are **copied**. A slot table keyed by the buffer's address reports "unknown frame". Fix in `guest_jmp.c`:
  slots keyed by the buffer's content (esp and return address), and a host stack per guest stack. Mark the `mov esp, ...` with `costack VA NEXT` in `scripts/guest_patches.txt`. Find it: a `mov esp, [mem]` that is not followed by a function epilogue.
- **W82. Two threads draw on one device (D3DCREATE_MULTITHREADED, 0x4)** (run 12): a loading-screen thread presents while the main thread loads. GL calls fail with 0x502 and the picture is black, because a GL context belongs to one thread. Fix: `d3d9_mt.inc`, one owner at a time, handed over after Present, before every blocking wait, or after 2 ms. Release it before *every* wait, else the threads lock each other out.
- **W83. FindResource and LoadString find nothing** (run 12): the PE headers were not mapped, so the resource directory could not be found. Map the first page of every image read-only.
- **W84. "Not enough disk space" on a large disk** (run 12): GetDiskFreeSpace products and 32-bit free-byte counts wrap; exactly 16 GB free became 0. Report just under 1 GB.
- **W85. Saves fail because the folder is never made** (run 12): Windows distinguishes ERROR_FILE_NOT_FOUND (2, only the file is missing) from ERROR_PATH_NOT_FOUND (3, the folder is missing). Games create the folders only on 3. `ENOENT` alone does not tell them apart: check the parent folder.
- **W86. qsort does nothing** (run 12): the shim called the host's qsort with a bridge whose comparator was never set; the log says `ij_resolve: 0` at the call. Every game with a DLL-based MSVC runtime was affected. Fix: `w32_qsort` and `w32_bsearch`, written for guest memory. The host's qsort may pass a copy above 4 GiB,
  and equal elements must end up in MSVC's order.
- **W87. printf into its own argument** (run 12): `_snprintf(buf, 500, "%s\n", buf)` works with MSVC, a formatter that writes the destination first gives an empty string. Here the save lost its level name and loading it showed the title level with a garbage picture. Fix: format into a private buffer, then copy. `_snprintf` and `_vsnprintf` also
  return -1 when the text does not fit and write no terminator when it exactly fills the buffer.
- **W88. Characters are invisible, everything else is right** (run 12): `m4x3 r0, v0, c[a0.x + 20]`. From vs_2_0 on a relative operand is two tokens, and the shader translator took the second one (the address register) as the matrix. The draws are issued and nothing fails. Detect: trace a frame, find the draws of a mesh with bones, read the GLSL (`W32_SHADER_DUMP`).
  239 of 455 vertex shaders of this game use the form.
- **W89. HLSL compiled when the game starts** (run 12): D3DXCompileShader has no counterpart on the phone. `scripts/compile_hlsl9.py` compiles the game's own shader files on Windows into one file keyed by a hash of the source; `d3dx9_compile.c` looks them up. Shaders that Microsoft's compiler refuses are listed and answered with an error, as on Windows. The output is derived from the game: do not commit it.
- **W90. Menus drawn by a vertex shader are stretched on a wide screen** (run 12): `w32_flat_43` and `w32_flat_views` see fixed-function draws only. Find the shader's screen constants in a trace (here position * c10 + c11 with 2/640 and -2/480) and answer them from `w32_vs_constants()`: scale x to 4:3 in the middle, leave pictures as wide as the screen alone.
- **W91. The exe is not found on the phone only** (run 12): the app's file list is lower case, `open()` of the image used the name from `images.txt`. `rt32.c` now looks the name up without case. Run the host build once on a folder made by the app's own list, not on the PC copy (T40).
- **W92. Tap selects one entry, A acts on another** (run 12): in a list the entry under the mouse cursor and the one with the pad's focus are two different things. A tap that moved the cursor and pressed A loaded slot A instead of slot 2, and looked like a rendering bug. In menus made for a mouse, a tap is a mouse click. Test a tap on every kind of entry: menu, list row, button line, dialog.
- **W93. Leaving the app during a loading screen crashes it** (run 12): SDL handles the pause on the thread that pumps events and sets aside the GL context of that thread only. Here only the first thread pumped, while the loading screen presented from another one: Android removed the window under it, `glCreateShader` returned 0 and `eglSwapBuffers` ended the process. The thread that presents must pump. Test: press Home during a load, wait, return, let the load finish.
- **W94. Sound cuts out every few seconds on the phone, never on the PC** (run 12): three separate margins. (1) A film decoder that is too slow empties its own ring (W95). (2) An engine that keeps only 15 to 40 ms ahead of the play cursor in a 370 ms ring: every late wake-up of its timer is a cut. `dsound.c` shows such a ring a play cursor 60 ms further on (`W32_SND_RESERVE`), and the timer thread runs at audio priority. (3) SDL 2.30 writes to AAudio with a 1 ms limit and drops what did not fit;
  `dsound.c` uses an AAudio callback itself and pauses it while the app is away. Whether (3) ever happened on the phone is not known. Detect: the `SOUND:` line in the log (speed, longest pause, ring ran dry, least ahead); on the host `W32_SND_CHUNK=45` takes the sound in blocks as large as a phone does.
- **W95. Films run at 22 to 28 instead of 30 fps on a fast phone** (run 12): Bink decodes with MMX, and each MMX instruction was a call to a plain C loop. `src/inline/packed.c` has them as vector code that is inlined into the lifted code; `tests/packed_test.sh` compares every operation with the old version. Under qemu-user the calls and the colour conversion took 89% of the time, afterwards the film kept 30 fps. Detect: a film's frame rate follows the clock of the core in the `PERF:` lines, with fewer than 10 draws.
- **W96. Films are stretched on a wide screen** (run 12): a 4:3 film is one triangle over the whole screen, so neither the 4:3 menus nor W90 see it. Name the draw in `w32_film_shape()` (vertex count, texture size, constants, not a render target); it goes into a 4:3 viewport in the middle. A cutscene that looks blurred and too wide may be a film: check which `.bik` the log opened before you suspect the 3D resolution.
- **W97. Looking around with a finger is slow, and up and down hardly move** (run 12, S23): the game turns mouse counts into a stick deflection with a dead zone, so a slow drag (1 count per frame) is nothing, and the vertical angle goes through a damped spring with a limit per frame. A larger factor makes fast drags wild and leaves slow ones dead. Give the camera the angle itself: `w32_touch_look()` collects degrees, a hook in the camera update adds them to its angles before its own limits. Measure on the host: `look DX DY` in `ctl.py`, degrees asked against degrees turned, 20 small steps and one large one, both axes.
- **W98. A drag turns the camera ten times too far** (run 12, found while fixing W97): the game reads the pad once per frame but updates the camera in several steps when a frame is long. The first step used the drag, the others still saw the stick that stood for it. One large step hid this (14.6 degrees for 10), 20 small ones showed it (103 for 10). Whatever replaces a stick must also hold for the later steps of that frame.
- **W99. The stick is always at full deflection** (run 12): the game sets `DIPROP_RANGE` (-1000..1000) in the callback of `EnumObjects`; the kit enumerated no axes, ignored the property and reported -32768..32767. `dinput.c` now does both. Detect: a half pushed stick must walk, not run.
- **W100. The tutorial turns the camera upside down on a phone** (run 12, S23): "look up" is also a hidden question; the direction of the first movement, however small, becomes the inversion setting, and it starts inverted. A finger's jitter answers it at random. With touch, the script's three setters always store the direction of the finger; the options menu still changes it. Play the first tutorial by touch with a small slip the wrong way first.
- **W101. Hints name keys and the mouse** (run 12): the game's texts hold names like `/LookControls/` that become pictures of the bound keys. Hook the function that fills them in and use the labels of the buttons on the screen, or the pad's buttons while a controller is used, in every language of the game. Then check that each button a hint names is visible at that moment: here the powers screen said "press ITEMS" while the app hid ITEMS in menus.
