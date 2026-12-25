# 13. Windows PE: intake, ABI pilot, and game gates

The Windows path is in development. Reuse the Linux runs' logging, differential testing, chunking and device gates.
The PE loader, Win32 boundary, and x86-32 runtime need separate verification.

## 1. Phase 0: pin the actual Windows input

Record the product, edition, build and provenance (owned install, publisher-distributed demo, etc.). Hash the
installer or source archive and each extracted image. Keep installer code and the actual game EXE/DLLs distinct.
A demo is a development input; repeat Stage A and the oracle on the retail build before claiming retail parity.
Keep proprietary inputs and derived outputs out of version control; use an ignored local input directory.

Check where the entry point lies before anything else. An entry outside `.text`, in an oddly named section, with few or fake imports means disc
protection (W35). Do not write a bypass; ask the owner for a build that starts in `.text`.

Extract with a format-appropriate tool or install in an isolated Windows environment. Audit the extracted game tree:

```sh
python3 -m pip install pefile==2024.8.26
python3 scripts/audit_pe_target.py "$GAME_DIR" > pe-audit.json
```

Directory scans include .exe, .dll and .asi files regardless of case. Record ASI plugins separately from the base installation and verify which modules load at runtime.

Run this from the skill's root directory. The tool parses
PE metadata without loading guest code. Check its exit status, `errors`, and per-image `warnings`. Compare questionable
fields with `llvm-readobj --file-headers --sections --coff-imports --coff-basereloc IMAGE`. Use COFF `Machine` together
with the optional-header format (`I386`/PE32 vs `AMD64`/PE32+); PE32+ alone does not establish AMD64. Inventory the
entry RVA, executable ranges, preferred bases, relocation types, regular and delay imports by name or ordinal,
engine DLLs, export forwarders, TLS and exception metadata. The report inventories tables, not loaded dependencies:
record `LoadLibrary`/`GetProcAddress` modules and symbols separately using the Windows oracle. A missing import table
or a parser warning is a reason to investigate, especially for launchers and installers.

Select function seeds from entry points, executable export RVAs (exclude forwarders), TLS callbacks, direct call targets
and relocations pointing to code; validate boundaries before chunking. PE32 generally cannot use the ELF `.eh_frame`
function-map approach. PE32+ `.pdata` can help where present, but does not cover every leaf function.

## 2. Phase 1: prove the guest address and ABI model

| Concern | PE32 (i386) | PE32+ (AMD64) |
|---|---|---|
| Decode, call stack, pointers | 32-bit x86 mode; 4-byte return addresses and guest pointers | 64-bit x86 mode; 8-byte return addresses and guest pointers |
| Native crossings | Identify `cdecl`, `stdcall`, `thiscall`, `fastcall`, varargs and callbacks; check who cleans the stack and where `this` lives | Microsoft x64: RCX/RDX/R8/R9, positional XMM0–3, 32 bytes of caller shadow space, no SysV red zone |
| Loader and OS state | `HIGHLOW` relocations, `FS`/TEB, i386 SEH | `DIR64` relocations, `GS`/TEB, Windows `.pdata`/`.xdata` unwind |

The stock `mini_lifter` uses 64-bit mode even in raw mode. A byte such as `0x40` is `inc eax` in i386 and a REX
prefix in AMD64. Verify the decoder output and return-slot width before adapting the existing passes. For PE32 reserve
nonoverlapping guest image, stack, heap and thunk ranges that fit guest pointers. Either reserve low host VA with a
collision check or translate guest addresses at every memory access; the Linux skill's `0x2000000000` guest base
does not fit. Give native objects opaque guest handles or explicit marshaling; native pointers and vtables do not fit
guest slots. Decide this before the Android in-app address probe.

Run a small owned or synthetic PE built for the same machine. Pin inputs and compare against independent x86 execution:

1. Decode a mode-sensitive instruction; compare arithmetic, flags used by following instructions, stack arguments,
   nested calls, and exact SP deltas for caller and callee cleanup.
2. Map PE sections and zero-fill, apply base relocations, then exercise a relocated data reference and a controlled
   IAT call. Check explicit import errors; add delay loads and ordinal/forwarder resolution as the target requires.
3. Pass a guest callback through a native adapter; check register preservation, pointer widths, and stack balance on
   return. Add thread entry, TLS initialization/callbacks and exception/unwind cases when the target uses them.
4. Link AArch64 and rerun the same cases. Missing imports, unhandled instructions, and unresolved guest targets must
   be observable. A native function test does not pass the PE loader/startup gate.

## 3. Game startup and graphics

Capture the pinned original on Windows as the primary oracle (or on a pinned Wine build after checking that the
reference case agrees with Windows). Record loaded DLL order, startup logs, repeatable configuration and gameplay
milestones. Begin with a controlled error or the first title/menu frame if the game has no CLI oracle. For G2, reach
the lifted PE entry and the first reproducible game-owned milestone through its DLL initialization path. For G3–G6,
compare the same Windows edition and cases on the lifted build; use config/save hashes only after measuring baseline
nondeterminism. Continue to bionic and the device only after the host gates pass.

### Isolate the PE entry and CRT attach before the full loader gate

Offline prelink is a useful intermediate step. Keep one manifest with each image's base, size and unbound IAT slots.
Bind those slots to deterministic guest addresses and route all crossings through the guest resolver. Preserve the
explicit PE32 return slot and check callee stack cleanup at each import. When the shipped CRT uses dynamic symbol
lookup, return guest thunk addresses for system APIs and relocated addresses for packaged exports.

Run the original x86 instructions and ARM64 lift against the same narrow Win32 model to localize decoder and
dispatch problems. Compare import order, arguments, return values, and guest return PCs. Record the stop reason and
address on both sides. Derive known guard addresses from the generated IR or instruction map so the native trace
cannot set the reference's stopping point. Verify the model separately against Windows. Shared import behavior can
agree on both sides while differing from Windows.

Serious Sam II's October demo exercised direct EXE entry and one CRT's isolated process attach with this method.
Direct entry skips loader initialization. Treat both probes as intermediate evidence and retain the full DLL/TLS
startup and Windows-oracle milestone for G2. Emit separate diagnostics for unsupported instructions, unlifted guest
targets, and unsupported imports. Diagnostics that stop at a boundary are for development; keep the interpreter
fallback requirement for the port runtime.

For an i386 CRT, audit the x87 control and status instructions even on paths with no floating-point
arithmetic. Check the raw IR for missing effects, and keep the guest control word separate from the
host floating-point environment. Seed the same initial control word in the reference and the lift.
A load/store round trip verifies control-word storage and leaves x87 arithmetic and exception
delivery as separate gates.

For 3D, inspect which renderer is selected at runtime. A D3D import can be an optional backend, and a Windows OpenGL
path still needs Win32/WGL adaptation. Inventory the real window/input/audio APIs and the graphics interface before
choosing a bridge. For Direct3D, build a standalone device-creation and triangle/present spike first. COM vtable
slots, `this`, struct layouts, callbacks, resource lifetimes and return codes must agree with the guest ABI; a native
renderer backend does not make guest objects ABI-compatible. Use API trace and frame comparisons against the
original. Apply reference 11's Android 3D and input gates after the backend is demonstrated on the host.

### Verify dependency startup and Android packaging separately

1. Record an attach order from the dependency graph and check it against a Windows trace when available.
   Initialize static TLS before code reads it. Preserve the same guest memory, thread and loader state
   across each DLL entry and the EXE. Check the return value and stack after each attach.
2. Keep isolated attach tests while adding a combined launch test. Compare ordered calls, arguments,
   results and stopping addresses against x86. Bound mismatch output to the first differing calls.
   When both runs share adapters, agreement tests the lift. Check the adapters separately against Windows,
   especially clock, code page, directory enumeration and file error behavior.
3. Build the Android target with the same verified inputs. Verify signing and native library alignment,
   extract the signed APK, and run its exact executable and data under the target linker where available.
   Compare the resulting trace to the host test. Record this as a packaged executable test.
4. On a device, separately check installation, Activity startup, packaged file access, first frame,
   controls, audio, gameplay and suspend/resume. A successful DLL attach alone leaves all these gates open.

### Check split modules and worker startup

- When a PE image requires several compilation passes, exclude **all emitted symbols** of earlier passes from
  later discovery. Include their addresses when lowering fallthroughs. Reject duplicate dispatch entries.
  Check that direct transfers, callbacks and import stubs land on instruction boundaries. A relocation into
  executable memory may name a switch table. Check the bytes before treating it as a function.
- Distinguish the loader's relocated image from the original on-disk file. If the game reads both, expose the
  original bytes through an allowlisted guest path. Test the packaged data in isolation from the build tree.
- When the main thread blocks, identify who signals its event. Run that guest code. A successful thread
  handle or a forced successful wait cannot demonstrate worker initialization. For a cooperative pilot,
  preserve the host call stack, guest registers and flags, x87 stack, thread environment block, last error,
  TLS and FLS at every switch. Give each thread a distinct guest stack. Test the initial handoff, signal,
  retry, auto-reset and return to the caller. Report deadlocks and unimplemented exits explicitly.
- Compare the same scheduling decisions against original guest instructions. Keep full import traces for
  differential tests and bound on-device logs. Record the last common event separately from the first
  displayed frame, input response, audio output and suspend/resume results.

### From a PE32 launch trace to visible frames

1. Audit every exit from a translated range. A branch to an empty labelled LLVM
   block ending in `ret i32 undef` can denote a continuation in another object.
   Resolve the label against the guest instruction map and dispatch that PC.
   Report unresolved addresses. Test both outcomes of conditional branches.
   A repeating prologue with decreasing ESP suggests a stale PC. Increasing the
   stack only postpones the fault.
2. Test floating point operations with the original x86 routine and identical
   inputs. Compare x87 TOP, live registers, output bytes and return ESP. Check
   non-popping operations separately from popping forms. Isolate SIMD codec
   kernels with vectors covering stride, saturation and signed rounding.
3. Validate graphics through the guest vtable. Draw a synthetic indexed
   triangle using a stream offset, a declaration and a sampled texture.
   Check interior and exterior pixels and the stack after each call. Trace
   format negotiation, lock pitch and upload size together. Packed YUY2
   has two luma values and shared chroma in four bytes. A duplicated,
   tinted image can signal a 16-bit upload read as 32-bit pixels.
4. Keep logs off the binary frame channel. Bound dimensions and read each
   frame completely. Run the executable extracted from the signed APK with
   the same environment, working files and input pipe as the Activity.
   Limit presentations in tests only. Check multiple changing frames and
   inspect a non-black one. Refresh the watchdog on each complete frame.
5. Record separate results for boot, visible intro, interactive menu,
   level entry, input, sound output, resume and a physical device run.
   Buffer cursor movement alone cannot verify audible playback.


## 4. Direct3D 9 on the phone GPU (device-run on Galaxy S23, Serious Sam 2)

Keep the software D3D9 device as the reference renderer behind an environment switch (`SS2_RENDERER=soft`). Add GLES 3
as a second backend for the same guest COM objects. Diff the two on the same frames before trusting either.

### Shader translation (`templates/d3d9-gles/`)

**Translate shaders, do not interpret them.** Start from `templates/d3d9-gles/` (standalone D3D9 bytecode -> GLSL ES
3.00 translator covering vs/ps 1_1–3_0, with execution checks and a shader-corpus compile gate). Dump every shader at
create time on the first gameplay run and make "every dumped shader compiles" a gate (Serious Sam 2: 310/310).
Traps that cost time:
- Uniform block member names are program-global. Use `vc[]` for the vertex stage and `pc[]` for the pixel stage. Two
  blocks that both declare `c` fail to link (W14).
- `vs_1_x` `expp`/`logp` write four components (`expp`: `2^floor(x)`, `x - floor(x)`, `2^x`, `1`). Shaders use `.y`
  (the fraction) for sin/cos range reduction; mapping it to scalar `exp2` produced screen-filling billboards that
  washed the whole level out to white (W13). Only SM2+ forms are scalar.
- `ps_1_x` constants and arithmetic are clamped to `[-1, 1]`. `def` constants can be inlined.
- Orientation: negate clip `y` so GL row 0 is the D3D top row. With `y` negated, GL front face CCW equals D3D
  clockwise. Map `z` from `[0, w]` to `[-w, w]`. Add the half-pixel offset `posFixup.xy * w`. Test both top and bottom
  rows of a textured quad, not only the centre.
- `D3DCOLOR` vertex inputs are BGRA. Swizzle `.zyxw` per program, keyed on the vertex declaration.
- Alpha test and fixed-function fog go in the pixel epilogue, driven by uniforms. Table fog ranges larger than ~1.5
  are view-space distances: use clip `w`.

### Debug a wrong frame per draw, not per frame

Add a capture switch (`SS2_GL_CAPTURE=<frame>`) that writes the active render target after every clear, draw and blit
of that frame as a PPM plus one index line (shaders, vertex declaration, render states, textures, first constants, fog;
optional vertex/texture dump). Bisect to the first draw that looks wrong. This found the `expp` bug in one draw;
before it, a plausible global suspect (fog) wasted a cycle. Always disable a global suspect with a switch and compare
before fixing it.

### Backend design and Adreno 740 performance lessons (device-run, builds 13–16)

1. **Start with client-side arrays for correctness, then back `Buffer9` with GLES VBOs/IBOs.** Guest address == host
   address makes client-side arrays fast to bring up, but real VBOs/IBOs with dirty-range tracking avoid copying static
   meshes every draw.
2. **Orphan dynamic VBOs to avoid Adreno pipeline stalls (W17).** Device telemetry on Galaxy S23 (Adreno 740) showed
   `glBufferSubData` of only 87–246 KB/frame taking **10.5–14.4 ms/frame** because the GPU was still reading the
   previous draw's slice. Forward D3D9 `Lock` flags: full-buffer and `D3DLOCK_DISCARD` (`0x2000`) updates orphan with
   `glBufferData(..., NULL, GL_STREAM_DRAW)`; `D3DLOCK_NOOVERWRITE` (`0x1000`) and dynamic sub-ranges use
   `glMapBufferRange(..., GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT)`.
3. **Upload compressed S3TC when the GPU supports it.** Adreno 740 advertises `GL_EXT_texture_compression_s3tc`
   (`glCompressedTexImage2D`); fall back to CPU DXT decode only when absent. Guard `glSamplerParameter*` with a dirty
   bitmask and cache `getenv()` flags at init (never call `getenv()` inside the draw loop).
4. **Async double-buffered PBO RGBA presentation (W20).** Keep synchronous XRGB readback (`SS2_FRAME_PIPE=1`) for
   deterministic host/bionic frame diffs, and add `SS2_FRAME_PIPE=rgba` for the phone: double-buffered GLES 3
   `GL_PIXEL_PACK_BUFFER` streams RGBA8888 directly over stdout into `Bitmap.copyPixelsFromBuffer` with
   `bitmap.setHasAlpha(false)` (zero CPU swizzle, zero Java `int[]` loop; measured `0.49 ms` copy + `0.02 ms` UI draw
   on Galaxy S23).
5. **Compile lifted `.arm.ll` modules at `-O1` and cache indirect dispatch (W19).** Compiling Serious Sam 2's 15 lifted
   modules at `-O1` (parallelized with `wait -n`) shrunk `libstartup.so` from 140 MB to 96 MB and cut Greendale level
   load on Galaxy S23 from **222.59 s to 69.26 s (3.2x faster)** while staying byte-identical to `-O0` on
   `android/check_package.sh`. Adding a 16K direct-mapped cache in front of `find_lifted()` avoids 17-step binary
   searches across ~80K functions on every indirect call.
6. **Intercept `msvcr71.dll` math functions natively (W16).** Lifting `msvcr71.dll`'s x87 `asin`/`acos`/etc. hits
   unmodelled x87 edge-case traps during gameplay (`0x7c343a5f` inside `asin`). Intercept all cdecl and `_CI*` math
   exports in `dispatch()` via native ARM64 `libm`.

### Memory lifetimes, runtime services, audio and controls

- **Real guest heap + generous table limits (W15).** A bump-only 256 MB heap ran out during level load; even with a
  real coalescing heap and `Release` slot reuse, Greendale peaked at **254.0 MB** and crashed `CreateVertexBuffer`
  (`IDirect3DDevice9!slot26`) when a 1.42 MB buffer pushed past 256 MB. Size the guest heap to 480 MB
  (`0x32000000..0x50000000`, staying clear of `THUNKS` at `0x50000000` and `VirtualAlloc`'s `VM_BASE` at `0x60000000`),
  size `buffers[]` to 4,096, and print explicit allocation diagnostics on failure.
- **Deterministic vs real-time clock.** Keep fixed cycles per query for differential traces; add `SS2_REALTIME=1`
  (`CLOCK_MONOTONIC` + real `Sleep`) for play.
- **Audio from an exec'd Android child process (W18).** Mix DirectSound buffers at the guest cursor (`SS2_AUDIO_WAV`
  checked with `scripts/wav_level.py` on Linux). On Android 14+ (Galaxy S23), `AAudioStream_requestStart` from an
  exec'd child process failed with `-899` (`AAUDIO_ERROR_DISCONNECTED`) even with `AAUDIO_PERFORMANCE_MODE_NONE`.
  Instead, create a private FIFO (`Os.mkfifo` in `getFilesDir()`), pass `SS2_AUDIO_FIFO=<path>` to the child
  (`O_WRONLY | O_NONBLOCK`, `SIGPIPE` ignored), and stream 44.1 kHz stereo s16 PCM directly into `MainActivity`'s
  `AudioTrack` (`USAGE_GAME`).
- **Log hygiene and opt-in telemetry (W12).** `SS2_QUIET=1` must suppress both `Win32 import ` and `Win32 hook `
  (`WH_GETMESSAGE` spam pushed the first device crash out of the log). Flush `stderr` before every `exit(2)` and put
  the final error line in the Activity status banner. Add an opt-in `SS2_PERF=1` (off in deterministic tests) that
  prints a 5-second rolling + `FINAL` breakdown of CPU / GLES (buf, tex, prog) / present / audio ms, draw/tri/upload
  counts, and heap/buffer/texture/sound occupancy, plus a `JAVA PERF` summary.
- **Fullscreen landscape FPS touch HUD.** Lock `sensorLandscape` + immersive sticky fullscreen + cutout support; draw
  the game in a `MATCH_PARENT` `FrameView` with translucent overlays (Menu mode: direct tap + compact key bar; Game
  mode: floating left thumbstick with visual ring/nub, right-half look drag, and right-thumb `FIRE`/`ALT`/`JUMP`/
  `USE`/`WPN` buttons where dragging on `FIRE`/`ALT` aims while firing, plus a live FPS badge).

### Android packaging check

The host Bionic root has Android's `libEGL` without a GPU driver, so `libEGL` aborts there. Run `android/check_package.sh`
with `SS2_RENDERER=soft` against a freshly rebuilt host reference (refuse a reference older than `src/`), and verify
GLES on Linux with Mesa (`tests/check-gles.sh`).

Status: **device-run on Galaxy S23 (Adreno 740, builds 13–16)** — Greendale loads in 69.3 s (`-O1`), renders in 3D via
GLES 3.2 with hardware S3TC, plays with sound (FIFO → `AudioTrack`) and fullscreen landscape FPS touch controls
(reported playable by owner on build 16; steady-state outdoor combat measured 12.5–16.9 FPS on build 15 prior to the
build 16 VBO orphaning and `find_lifted` cache, 30 FPS in cave).

### A second PE32 / i386 game: reloc-stripped static CRT, Direct3D 8 (run 9, Hamsterball 3.6.B)
A 1.4 MB PE32/i386 exe with no relocations, a statically linked MSVC CRT and Direct3D 8 was lifted to a host runner that reached the 3D race;
the owner then ran the in-app SDLActivity `.so` on an ARM64 phone (menus and race). The runtime-side recipes are in
[14](14-windows-i386-runtime.md) s14.6; compare with Serious Sam 2 (D3D9, many DLLs) before choosing shims:
- Full-byte code-VA scans plus MSVC EH/switch/setjmp seeds for discovery (W25); host static-CRT setjmp/longjmp needs guest registers restored (W26).
- Preserve EFLAGS.ID across CPUID (W27) and resolve Windows paths case-insensitively (W28).
- Direct3D 8 is a separate COM/fixed-function surface, not the D3D9 shim (W29); DirectSound8 needs real secondary buffers (W30).
- Android: the omitted `globals32.o` TLS/x87 bank passed the host link and failed bionic `dlopen` (A44) — `-Wl,--no-undefined` + `check_so_symbols.py`.
- Device build 1 must log input transitions and use host-tested input state machines; four device rounds were spent on pad/touch/tilt bugs (A45-A49, T37, 08 s3c).
