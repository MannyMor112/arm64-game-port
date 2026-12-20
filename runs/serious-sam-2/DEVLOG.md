# Serious Sam II DEVLOG

All commands below run from the PortingExperiment root. Set `P=projects/serious-sam-2` and use Python 3.9+
with `pefile==2024.8.26` and `unicorn==2.1.4` in a virtual environment.

## 2026-12-11 — Phase 0: host and provenance (NEW, built: audit tooling)

- Host: Oracle Linux 9.8, native AArch64, 2 CPUs, 10 GiB RAM, 4 GiB swap, 124 GiB free at start, `/dev/dri` present;
  no `/dev/kvm`. GCC 11.5, binutils 2.35.2, Python 3.9.25, JDK 21, LLVM 14 from previous runs, Android SDK and NDK
  27.2.12479018 on disk. `qemu-x86_64-static` 7.2.22 for the RetDec tooling; no Wine or x86 Windows runtime present.
  HTTPS worked; ordinary shell calls have a 120 s default timeout.
- The September and October demos differ. The updated demo release is corroborated by
  [Blue's News](https://bluesnews.com/s/61178/new-serious-sam-ii-demo) and the
  [archival download metadata](https://archive.org/metadata/SeriousSam2NewDemo). The historically advertised host no
  longer resolved. The working copy is unsigned; its SHA-1 and MD5 agree with the archive metadata, not a publisher checksum.
- 7-Zip chose the first embedded archive (installer assets), not the payload. Python `zipfile` reads the second ZIP
  from the last end-of-directory record. The 39 payload records and 2,997 entries in `All_PC_Demo.gro` passed CRC.
- Reproduce acquisition and audit:

```sh
mkdir -p "$P/originals" "$P/analysis"
curl -fL 'https://archive.org/download/SeriousSam2NewDemo/Serious%20Sam%202%20-%20New%20Demo.exe' -o "$P/originals/Sam2Setup.exe"
printf '%s  %s\n' 324fac53328fdd37b5c66241cede44e6301b07b531cfb8a7e797bf8b90b85796 "$P/originals/Sam2Setup.exe" | sha256sum -c
python3 -m zipfile -t "$P/originals/Sam2Setup.exe"
python3 -m zipfile -e "$P/originals/Sam2Setup.exe" "$P/originals/demo2"
python3 -m zipfile -t "$P/originals/demo2/All_PC_Demo.gro"
python3 deliverables/pipeline-skill/scripts/audit_pe_target.py "$P/originals/demo2/Bin" > "$P/analysis/demo2-pe.json"
```

## 2026-12-11 — PE audit completeness (NEW, functionally tested)

- Compared synthetic I386 and AMD64 PE EXE/DLL metadata (Clang and `lld-link` 14): format, named and ordinal imports,
  forwarded exports, `HIGHLOW` and `DIR64`. A separate delay-load DLL fixture was reported separately, with ordinal
  17. A corrupt `.dll` caused exit 1 while preserving successful records for the other images.
- Default pefile warned about an 8,192-export cap on `Sam2Game.dll`. Raised the guarded cap to 65,536 for the PE
  inventory/prelink tools. Repeated the Bin audit: all 10,418 named records present, no warnings. The D3D9 module loads
  its graphics API with `LoadLibraryA`/`GetProcAddress`: `strings Bin/GfxD3D.dll` exposes `d3d9.dll` and
  `Direct3DCreate9`. Static imports identify WGL/OpenGL in the alternate backend, not the selected renderer.

## 2026-12-11 — PE32 CPU proof (NEW, built, linked, functionally tested)

- The stock driver interprets byte `0x40` as a REX prefix and misses `inc eax` in i386. A script builds a trial driver
  with both architecture settings changed to i386 from the existing source. The decoder generates i32 register state.
  The first smoke test using RetDec optimized IR matched arithmetic but optimized away the guest stack ABI. Raw IR
  then exposed the real gap: the decoder omits the guest push at a direct call and emits `ret i32 undef`, losing
  callee cleanup. The probe adds the four-byte return slot and exact `4 + imm16` cleanup; validates IR with LLVM 14.
- `tests/pe32-stack.sh`: synthetic PE32 nested call with `inc eax` and `ret 4`; exact AArch64 vs Unicorn x86 outputs for
  4 inputs (`00000001`, `0000002a`, `80000000`, `00000000`); both sides verify ESP and return PC.
- `tests/pe32-stack.sh "$P/originals/demo2/Bin/Core.dll"`: lift shipped `CLexer::GetMarker` at preferred VMA
  `0x1000c4b0`, via its exported name. Four AArch64 outputs match Unicorn (`ffffffd5`, `fffffffe`, `7fffffd4`,
  `ffffffd4`); guest `this` in ECX, two levels of guest memory reads, balanced ESP/EIP. This is a function test.
- Both commands need `LLVM_BIN` (AArch64 LLVM 14 bin), `RETDEC_ROOT` (Linux x86-64 RetDec 5.0 distribution),
  `X86_SYSROOT` (x86-64 glibc development sysroot with libstdc++, OpenSSL and zlib; reused from Chocolate Doom),
  and optionally `PYTHON` (venv interpreter) and `QEMU_X86_64` (defaults to `qemu-x86_64-static`). Run with `bash`.

## 2026-12-11 — Offline PE32 prelink (NEW, built, functionally tested)

- `python3 "$P/scripts/prelink_pe32.py" "$P/originals/demo2/Bin" "$P/build/demo2-prelink"` emitted 14 disjoint
  prelinked image views, 473,358 `HIGHLOW` writes on rebased modules, 5,046 in-package import pointer writes, and a
  manifest with 516 unbound external IAT slots. `Sam2.exe` stayed at `0x400000`; external slots are zero until bound.
- Independently compared 1,763 rebased `GfxOGL.dll` relocation words with `pefile.get_memory_mapped_image(ImageBase=...)`,
  checked all 161 launcher game/CRT imports against pinned DLL export RVAs, and verified all 516 external slots are
  zero. An existing output directory is refused. This stage does not execute the image views or implement Win32.

## 2026-12-11 — Relocated IAT and callback probe (NEW, built, linked, functionally tested)

- `bash "$P/tests/pe32-stack.sh" --bridge` builds a synthetic i386 EXE and DLL with colliding preferred bases.
  Prelink moves the EXE to `0x30000000`, applies three `HIGHLOW` fixups (callback address, IAT operand, data read), and
  binds its single IAT slot. The decoder omitted the indirect call; the probe adds dispatch through the relocated IAT
  and reserves a four-byte return slot. The adapter consumes the two `stdcall` arguments, calls a lifted guest
  callback, checks its cleanup, and sets the imported return value. The caller reads the relocated data before returning.
- Unicorn runs the original fixture EXE+DLL, independently relocated with pefile and bound from the DLL export.
  The native AArch64 probe uses the prelinked EXE and a host implementation of the synthetic DLL function.
  Parity: `0000000f`, `0000008a`, `8000000c`, `0000000c` for four inputs; callback and final stack/return checks pass.
  The bridge is fixture-specific; process bootstrap and real game imports were not exercised.

## 2026-12-11 — Establishing the original-game oracle (NEW, local startup blocked)

- Tested x86-64 Wine WoW64 11.23 with Box64 0.3.8 as an oracle option. Wine aborted in `ntdll` at
  `set_mem_area_state` (allocation granularity assertion) before any game module observations.
- Wine WoW64 10.0 with Box64 and native ARM64 Hangover 11.16 both stopped in `ntdll` during `wineboot`. A native
  Hangover syscall trace showed `mprotect(PROT_READ|PROT_EXEC) = -1 EACCES` on file-backed `ntdll.dll` pages. A
  standalone file-backed mapping probe reproduced it under both the temp and project directories. A local Xvfb
  could start; display availability did not resolve the executable-mapping failure.
- Drafted a `windows-2022` job; GitHub rejected the push because the configured credential cannot create workflows.
  Kept the runnable PowerShell probe in the project instead: `tests/windows-oracle.ps1 -DemoDirectory <extracted demo>`
  checks the pinned EXE, samples loaded game modules, and prints startup logs. It requires Windows; no Windows result yet.

## 2026-12-13 — Lifted PE32 startup and shared Win32 differential (NEW, built, linked, functionally tested)

- The ARM64 PIE maps the prelinked image views, dispatches guest addresses to lifted functions or Win32 thunks,
  and runs isolated EXE entry and VC7.1 CRT attach. Recursive discovery seeded the launcher from its entry and
  the CRT from entry, exports and relocated code pointers. LLVM 14 accepted the transformed launcher and CRT
  modules. The generated dispatch table has 14 launcher and 4,604 CRT entries, including 560 guarded CRT functions.
  Coverage is partial. The diagnostic stops explicitly at a missing target, import or guarded function.
- RetDec's unnamed switch selector globals originally forced whole-function guards. Defining the selector storage
  let supported switch bodies run. The x86 comparison initially stopped too early at an orphan-block guard with a
  reused PC. It now recognizes whole-function guards from the transformed IR and symbol maps.
- Both runtimes bind the same IAT thunk addresses, use the same low guest memory layout, and call the same
  deterministic Win32 model. Unicorn still executes the original i386 instructions. The comparison checks import
  arguments, EAX results and guest return PCs as well as the terminal boundary. The model is single-threaded, has
  an empty environment and no inherited console handles, and does not run FLS teardown callbacks.
- Added a directional `REP STOSD` memory helper. RetDec already emits the EDI/ECX updates. The lift rewrites
  eleven helper calls and leaves those register updates in place. Matching the helper name without checking for a
  call caused an initial build failure when the scan encountered RetDec's declaration. Restricting it to call sites
  fixed the rebuild. CRT attach now runs past the guard at `0x7c341b05` into code-page initialization.
- Differential results on native ARM64 Linux with Unicorn 2.1.4: launcher 2 trace events including boundary
  at `0x7c351bd0` (`_control87`); CRT attach 51 events including boundary at unimplemented `GetStringTypeW`
  (guest return PC `0x7c3412a5`). The synthetic stack, shipped leaf and IAT callback probes each still passed 4/4.
  These checks cover execution under the shared model. The original Windows startup baseline remains open.

```sh
# LLVM_BIN, RETDEC_ROOT, X86_SYSROOT and PYTHON as in the PE32 CPU proof.
# This build also uses Capstone 5 in the Python environment.
bash "$P/scripts/build_native_startup.sh"
"$PYTHON" "$P/tests/compare-native-startup.py" "$P/build/native-startup" "$P/build/demo2-prelink"
"$PYTHON" "$P/tests/compare-native-startup.py" "$P/build/native-startup" "$P/build/demo2-prelink" --attach-crt
```

Next: cover the CRT's CP1252 classification and x87 control instructions, then exercise the combined DLL/TLS
startup path. A Windows run is needed to validate the Win32 model and the first game-owned milestone.

## 2026-12-13 — x87 control word (NEW, built, linked, functionally tested)

- RetDec leaves `FLDCW` and `FNSTCW` without memory effects and emits a placeholder for `WAIT`.
  The lift now emits guest control-word loads/stores and checks the pending exception summary on
  `WAIT`. Both probes start at `0x037f`. The host floating-point configuration is independent.
  Verified four distinct control words with an original x86 load/store fixture in Unicorn and
  an AArch64 build of the rewritten IR.
- `bash "$P/scripts/build_native_startup.sh"` rebuilt the AArch64 PIE. It rewrote 81 control-word
  accesses and 79 wait sites, leaving 535 guarded CRT functions. The same two
  `compare-native-startup.py` commands above passed. Direct entry now gets through
  `_control87` and stops on `HeapAlloc(0, 0, 0x20)` at return PC `0x7c3416b3`; the heap handle
  is null because direct entry skips CRT attach. Isolated CRT attach still matches 51 events
  through the `GetStringTypeW` boundary. These results cover the startup subset of x87.

## 2026-12-13 — VC7.1 CRT attach (NEW, built, linked, functionally tested)

- Implemented the observed CP1252 startup conversions, classification and case mapping, deterministic
  clock samples, processor feature query and exception-filter registration. These adapters model the
  startup calls only. Character tables have yet to be checked on Windows.
- The CRT reached a guarded FNCLEX, then CPUID. After implementing leaf 1 using the reference CPU's
  values, event 75 diverged. RetDec's PUSHFD omitted EFLAGS.ID, skipping the SSE2 test on ARM64.
  Preserve bit 21 on the stack and handle register MOVAPD. The two execution paths now agree.
- Rebuilt with `bash "$P/scripts/build_native_startup.sh"` at -O1. Used the existing startup
  comparison command with no switch, `--attach-crt`, then `--after-crt`. Direct entry matched the
  expected null-heap boundary. CRT attach matched 83 import events and returned TRUE with a balanced
  guest stack. The combined run first stopped at launcher RVA 0x23b0. Seeded the seven pointers
  at RVA 0x8004 in this fixed-base image. Both sides now reach the Core.dll CString constructor
  at RVA 0x584f0 after 90 trace events including the stop. Next integrate the Core.dll initialization
  and static TLS path. Full engine execution and Android delivery are open.

## 2026-12-14 — Core.dll process attach (NEW, built, linked, functionally tested)

- Rebuilt via `bash "$P/scripts/build_native_startup.sh"`. The pinned Core.dll uses one 16-byte static
  TLS template. Copied it into a distinct startup-thread slot vector. Relocated code pointers uncover
  indirect constructors. Scoped decoder placeholders by module and defined byte switch temporaries.
- The allocator required unnamed events, a process heap and guest virtual allocation tracking. The
  deterministic arena models reservation/commit state for startup. Host page protections, concurrent
  waits and real Windows allocation layout still differ. The x86 probe exceeded its earlier 100k
  instruction cap during initialization. Increased the bounded run and retained explicit stop checks.
- RetDec updated ESI from EDI during REP MOVS. Restore separate source advancement and directional,
  element-by-element copies. LLVM rejected extended constants in the first binary128 translation.
  Keep extended constants guarded. Binary128 rounds division differently from x87. Event 159 diverged
  because FNSTSW read stale condition bits. Packing the comparison flags and TOP corrected the branch.
- `tests/compare-native-startup.py` with the same build and prelink paths at -O1: direct entry 2 events,
  CRT attach 83 and TRUE, launcher after CRT 119 through Core.dll+0x47720, and `--attach-core`
  423 through TRUE with balanced stacks. The original Windows baseline remains open.

### Engine initialization and packaged startup probe

Added Engine.dll initializer and callback discovery, deterministic timing, CPU and
timezone adapters and a single pinned demo root listing. Isolating INT3 at its own
instruction allowed the normal branch of CStream::OpenFile_t to execute. The
combined launch matches x86 through 13,482 events to CreateFileW. Shared adapter
results still need comparison with Windows.

The first signed startup APK's extracted ARM64 child returned TRUE after all three
attaches under Android linker64 (912 events). The Activity and gameplay are untested.
Rebuild with the native startup script, then bash android/build_bionic.sh and
bash android/build_apk.sh on the porting host. Keep generated game files private.

### Archive startup diagnostic, Android build 2

The launcher opens the four demo GRO files through a read-only whitelist rooted at
SS2_DATA. The overlapped adapter completes reads immediately and signals the guest
event. A guest return must advance ESP past the four-byte return address even for
cdecl calls. Failing to do so in floor corrupted the saved registers during archive
indexing. Added REP STOSB and exact binary128 representations for four x87 literals.

After building, run `bash android/check_package.sh` on the ARM64 host. The signed
package's extracted executable returned 1 for attach, then performed 20 archive
reads in launch mode and stopped at Engine.dll RVA 0x1ad5aa. Android and ARM64 Linux
traces matched after excluding linker and tzdata diagnostics. The Android Activity
accepts the four GRO files together and checks SHA-256. No device test yet.

The full x86 comparison matched 15,492 events at Engine.dll RVA 0x1ad5aa after
increasing the per-phase budget to 500 million instructions. The comparison uses
basic-block hooks for calls and separate instruction hooks for RDTSC. Direct entry,
CRT, launcher after CRT, Core and Engine tests also passed (2, 83, 123, 423 and
912 events respectively). Set SS2_DATA to the absolute originals/demo2 path for
the archive comparison.

### Display selection and Direct3D entry, Android build 4

Expanded the engine lift to include relocated vtables, plus a separate set of 97
launcher import targets and dependencies. A CRT address table at RVA 0x2d1d9
produced a spurious branch into a JNE operand. Excluding that seed fixed the
stdio stream search. Added a cdecl memcpy adapter and in-memory game logs.

Guest window and mouse state remain a startup model. The optional iFeel adapter
reports no device. After dynamic GfxD3D attach, the game enumerated modeled D3D9
modes and requested a 1024x768 X8R8G8B8 device with D24S8. No frame is drawn yet.
Original x86 and ARM64 Linux matched through 33,563 trace events to CreateDevice
with SS2_DATA set. When the boundary is a Win32 import the original runs freely
between thunks with separate RDTSC hooks and a wall timeout. Both sides share the
same modeled calls. The signed APK child matched Linux in android/check_package.sh.
No physical device test. Debug builds and demo inputs remain local.

### Android build 5, graphics initialization

The GfxD3D scanner now omits chains of adjacent relocated code pointers as seeds.
These include the tables at 0x707c and 0x7994. Added engine targets imported by
GfxD3D. FISTP to int32 previously truncated 127.5 to 127 at 0x30543295. Rounding
according to the x87 control word restored parity with x86 (128). Square root
currently rounds at double precision.

The software device stores render state, guest buffers, 2D and cube textures and
shader tokens. Shader execution and indexed game draws are still open. The diagnostic
capability profile describes the target features, not complete renderer support.
The independent D3D9 test draws a colored triangle to memory and verifies pixels,
depth, stencil, index buffer contents and stack effects on both ARM64 targets.
Run bash tests/check-d3d9.sh. Build 5 matched 94,026 launch events through
SfxDSD.dll+0x1640. Both the x86 comparison and signed-package linker test passed.
No Android Activity, game frame or device verification.

## 2026-12-15 — Android diagnostic 6

Compiled SfxDSD and OnlineGS, implemented sound enumeration and initialization,
and allowed Engine fallthrough across separately lifted function ranges.
The launcher reads the original Sam2Game.dll from a fixed path. The Android
launcher reuses imported archives. Extended texture and shader storage tests.
The x86 comparison passed through 94,494 events and check_package.sh matched
both attach and launch, stopping at Sam2Game.dll+0x8340. No game frame yet.

## 2026-12-15 — Android diagnostic 7

Compiled the game entry, initializer table and selected callbacks using
bounded discovery. Exclude all previously emitted Engine symbols from
the second pass, including decoder-created functions. Lower x87 FSINCOS
through double-precision helpers and fabs through binary128. The launch
comparison matched 94,945 events through the CodecOGG.dll file probe.
The signed APK passed the host/Bionic comparison. Both discovery-depth.py
and check-d3d9.sh passed. GameAttach returns but there is no game frame.

## 2026-12-15 — Module startup and cooperative workers

Build 8 loads CodecOGG, Shaders, ProcRender and Sam2Game. The x86 and ARM64
traces matched through 3,519,088 events at CreateThread. The signed Android
executable matched the host. Store the raw data for file probes separately
from mapped images. Suppress verbose import traces during phone tests.

Build 9 adds 37,019 game functions and deterministic worker handoff at event
waits and Sleep. Each worker has a guest stack and saved register state, plus
a parked host call stack. The signed package matched the host through the
split Engine instruction at 0x3014dc62. Enable table exclusion on the next
Engine build. Worker exit, timeouts, thread attach notifications, concurrent
execution, rendering a real game frame and phone verification remain open.

## 2026-12-15 — Phase 3, first game presentations (NEW, functionally tested on ARM64 Linux)

The original Demo 2 launcher reached boot completion and presented more than
540 frames at 1024×768. The first attempt doubled the picture and tinted it
pink. The guest uploaded packed YUY2 into a fallback XRGB texture. Advertising
YUY2 texture support, honoring its row pitch and sampling shared chroma fixed
the picture. The presenter runs the startup shader subset on indexed triangles.

The translation now preserves x87 TOP on non-popping arithmetic and handles
empty branch targets split across objects. In particular the jump at
0x3020cbfb must dispatch 0x3020cc00 or the client prologue exhausts ESP.
Run `bash tests/check-startup-components.sh` in the project after lifting.
Seven mipmap and fifteen codec cases matched original x86. The indexed
triangle fixture passed on Linux and Bionic. The video path still needs
a signed package check, menu interaction and physical device testing.
DirectSound currently advances a ring buffer without speaker output.

## 2026-12-15 — Phase 3, menu textures and input (NEW, functionally tested)

Build 10 passed `bash android/check_package.sh build/android/ss2-v10.apk`.
The signed executable and host reached frame 12 with matching import traces.
The Android process running with the Activity pipe settings produced the same
12 changing 1024×768 frames as the host with the generic pixel interpreter.
The presentation cap is only for tests. The app watchdog measures inactivity.

A longer Linux run reached a graphics adapter notice over the menu. Text and
backgrounds were garbled when DXT1 and DXT5 were uploaded as XRGB. Added
block texture formats, pitch calculations, a decoded block cache and synthetic
BC1/2/3 and YUY2 tests. In a diagnostic run with faster guest cycle increments,
the notice became legible. A pointer moved the cursor. Keyboard messages
reached GetKeyboardState, previously missing. Build 11 adds that call, basic
ToUnicode, and navigation keys in the Activity. Test with
`bash tests/check-startup-components.sh` and the signed package check.

## 2026-12-15 — Phase 3, menu input reaches gameplay (NEW, functionally tested on Linux)

Enter now dismisses the graphics notice and starts the demo. Key messages
already reached Core's WndProc, but Engine.dll registers a WH_GETMESSAGE hook
(`SetWindowsHookExA`) and reads menu input from it. The model recorded the hook
and never called it. Peek/GetMessage now invoke it through a continuation thunk
before returning, and `CallNextHookEx` ends the chain.

The menu path then needed:
- `IDirectSound::DuplicateSoundBuffer` (shared PCM, own play state). Released
  buffer slots are reused.
- `GetFileAttributesW` for `C:\Sam2\C:\Sam2\Bin\Sam2.exe`. Like Windows, it
  returns `ERROR_INVALID_NAME` for a colon after the drive prefix.
- `GetDiskFreeSpaceExW`, plus writable user data (`src/user_files.inc`). Guest
  paths under `C:\Sam2\` that the game creates or writes map to `$SS2_SAVE`;
  the first run writes `Content/SeriousSam2/PlayerProfiles/<id>/Profile.{txt,dat}`.
  The Activity sets `SS2_SAVE` to app-private `files/save`. Without it, writes
  are reported as unmodelled.
- `DrawPrimitive` for line lists/strips and triangle lists/strips/fans.
- x87 `FPTAN` and `FPATAN` (96 call sites) in the fp128 lowering. One
  Sam2Game.dll function at 0x307f9d50 had been stubbed out because of FPTAN.
- vs_1_1 skinning: address register `a0` (`mov` rounds to nearest), relative
  constants `c[a0.x+n]`, `dp3`, `dp4`, `rcp`, `rsq`, `slt`, `sge`, `frc`, and
  ps_1_1 `texcoord`.

The run now stops at the first ps_2_0 pixel shader (version `0xffff0200`) in
an indexed draw, after black loading frames. `SS2_PRINT_LOG` prints the reason
a draw was refused and dumps both shaders. `-DSS2_CYCLE_STEP=200000` builds the
faster-clock diagnostic (`sam2-fast`) that reaches the menu at about frame 1000.
`bash tests/check-startup-components.sh` passes. The vs_1_1 and DrawPrimitive
additions only have run coverage so far; there is no unit test for them yet.

## 2026-12-15 — Phase 3, GLES backend reaches gameplay (NEW, functionally tested on Linux/llvmpipe)

Decision (owner): translate Direct3D 9 to the phone GPU instead of extending
the software device. The software device stays as the reference renderer
(`SS2_RENDERER=soft`) and for builds without `-DSS2_GLES`.

- `src/d3d9_glsl.{h,c}`: standalone D3D9 bytecode to GLSL ES 3.00 translator
  (vs_1_1-3_0, ps_1_1-3_0; game uses vs_1_1, ps_1_1, ps_1_4, ps_2_0). No GL or
  Win32 dependency. Constants are std140 blocks `VC{vc[256]}`/`PC{pc[224]}`
  (block members are program-global, so the names must differ per stage), `def`
  constants are inlined, ps_1_x constants clamp to [-1,1]. The vertex epilogue
  negates y so GL row 0 is the D3D top row, maps z [0,w] to [-w,w] and adds the
  D3D9 half-pixel offset. The pixel epilogue does alpha test and fog.
- `src/d3d9_gles.inc`: EGL (surfaceless on Mesa, default display or pbuffer on
  Android) and an offscreen FBO. Draws use client-side arrays straight from
  guest memory (guest address == host address) with `glDrawRangeElements`.
  Textures convert to RGBA8 (S3TC uploaded compressed when the GPU has it) and
  re-upload on unlock. Render states, samplers, scissor, stencil, depth bias,
  render-target textures, `SetRenderTarget`, `StretchRect` (blit) and
  `DrawPrimitiveUP` (pretransformed FVF) are mapped. Present reads the frame
  back into `device.front`, so the frame pipe and frame checks are unchanged.
- Level loading needed: a real guest heap (boundary tags, size-class free
  lists, coalescing; it was bump-only and ran out at 256 MiB), freeing
  textures/buffers/shaders/sound buffers on final Release with slot reuse,
  DXT cube textures, 1024 sound buffers, nested buffer locks, and
  `IDirectSound3DBuffer` setters (stored for positional mixing).
- Import tracing (`Win32 import ...`) is on unless `SS2_QUIET` is set. In
  gameplay it wrote 1.8 GB in a few frames; every gameplay run needs
  `SS2_QUIET=1` (the Activity already sets it).
- Fog: the game sets `FOGTABLEMODE=LINEAR`, start 500, end 2000, colour
  0xcde9e9 (black for additive passes). Ranges above 1.5 are treated as
  view-space distances (fog from clip w); `SS2_FOG=off` and `SS2_FOG_LOG=1`
  exist for diagnosis. Fog was NOT the cause of the washed-out white level
  (an `SS2_FOG=off` run looked identical); see the next section.

Checks: `tests/check-gles.sh` (synthetic shader execution: arithmetic, def,
ps_1_1 tex with modifiers, ps_2_0 texld, orientation, alpha test; 310/310
dumped game shaders compile; `FRAMES=1` compares intro frames 0-330 with the
software device, sampled mean difference below 2 of 255).
`tests/check-startup-components.sh` passes with the new heap. The Android
executable links libEGL/libGLESv3; the host Bionic check runs with
`SS2_RENDERER=soft` because Android's libEGL aborts without a GPU driver.

## 2026-12-15 — GLES gameplay correct, sound, real-time clock, touch controls (NEW, functionally tested on Linux)

- Per-draw capture (`SS2_GL_CAPTURE=<frame>`, `SS2_GL_CAPTURE_DIR=<dir>`):
  after every clear, draw and blit of that frame the FBO is written as
  `NNNN.ppm`, and `index.txt` gets one line per draw (shaders, decl, render
  states, textures, vs c0-c8, ps c0-c3, fog). `SS2_GL_CAPTURE_DUMP=<serial>`
  adds the first vertices of each stream element and texture 0 (DXT decoded).
  Bisecting the frame this way found the white sky in one draw (263) instead
  of guessing at global state.
- Root cause: an additive billboard pass whose vs_1_1 uses `expp r.y` (the
  fraction of x) for sin/cos range reduction. vs_1_x `expp`/`logp` are
  four-component partial-precision ops (`expp`: 2^floor(x), x-floor(x), 2^x, 1;
  `logp`: exponent, mantissa, log2|x|, 1); only SM2+ makes them scalar. The
  translator used exp2 for every component, the billboards became huge and
  covered the screen. Fixed (`expp1`/`logp1`), with an execution check.
- DirectSound mixer (`src/sound_mixer.inc`): each playing buffer is sampled
  at the guest-clock cursor (volume dB/2000, pan, inverse-distance 3D rolloff
  against the listener, linear interpolation), mixed to 44.1 kHz stereo s16.
  Mixing runs before every buffer call and at Present, so lock/position
  results stay consistent with what was heard. Outputs: `SS2_AUDIO_WAV=<file>`
  or `SS2_AUDIO=aaudio` (libaaudio dlopened on Android). Gameplay WAV: 106 s,
  peak -16 dBFS, 94 s above -50 dBFS (`wav_level.py`).
- `SS2_REALTIME=1`: guest clock follows CLOCK_MONOTONIC and `Sleep` really
  sleeps. Default stays deterministic (fixed cycles per query) so traces and
  frame checks reproduce. The Activity sets real time and AAudio.
- Input packets 4 (relative mouse), 5 (left/right button), 6 (wheel). The
  Activity has a "Touch: menu/game" toggle: in game mode the left third is a
  W/A/S/D stick and the rest a look drag; buttons Fire, Alt, Jump, Use, Wpn.
- Android build 13 (`13-gles`). `android/check_package.sh` now refuses to run
  against a host reference older than `src/` (a stale reference showed up as
  an opaque trace diff).

Checks: `tests/check-gles.sh` (all execution checks incl. expp, 310/310
shaders), `tests/check-startup-components.sh`, `android/check_package.sh
build/android/ss2-v13.apk` all pass. Real-time host run: 29 s of audio over
~41 s wall time in the intro.

Delivered: private prerelease `ss2-apk-build13`, asset `ss2-recomp-build13.apk`,
sha256 79d70f901c076c2fc1080d2e2b5befd4cf78966abb774ffabf5078aadf1e3132 (downloaded back, identical).

## 2026-12-17 — Build 14: -O1 lifted code, GLES VBO/IBO + PBO RGBA pipe, fullscreen landscape & FPS HUD (verified on Linux + Bionic)

Device report on build 13 (Galaxy S23): Greendale loaded in 187.33 s and reached
gameplay, but window was small (portrait with opaque button bars), framerate was
low, controls were awkward, and it exited with code 2 with the final error
pushed out by `Win32 hook WH_GETMESSAGE` log spam.

Fixes:
- **Crash visibility & log spam**: `SS2_QUIET=1` now suppresses `Win32 hook `
  lines in addition to `Win32 import ` (`src/win32.c`). `stderr` is flushed
  before every `exit(2)` (`src/native_startup.c`, `src/worker_dispatch.inc`).
  `MainActivity.java` shows the final non-empty log line in the status banner
  and trims the shared log cleanly to an 8 KiB tail starting at a line boundary.
- **CPU & GPU performance**:
  - `android/build_bionic.sh` now compiles all 15 lifted `.arm.ll` modules with
    `-O1` in parallel (`sam2` shrunk from 140 MB to 96 MB) and the C runtime at
    `-O2`.
  - `src/d3d9_gles.inc` + `src/d3d9_device.inc`: D3D9 vertex and index buffers
    are now backed by GLES VBOs/IBOs with dirty-range `glBufferSubData` on
    `Lock` instead of per-draw client-side arrays; sampler state updates are
    guarded by a dirty bitmask; per-draw `getenv()` calls are cached at init.
  - Added `SS2_FRAME_PIPE=rgba` using double-buffered GLES 3 Pixel Buffer
    Objects (`GL_PIXEL_PACK_BUFFER`) to stream RGBA8888 directly without GPU
    stalls or CPU swizzling; `MainActivity.java` loads frames via
    `Bitmap.copyPixelsFromBuffer` with `setHasAlpha(false)` and displays a live
    FPS counter.
- **Fullscreen landscape & FPS controls**: `AndroidManifest.xml` locks
  `sensorLandscape` with a fullscreen theme; `MainActivity.java` enables
  immersive sticky fullscreen with display cutout support, overlays a floating
  left virtual thumbstick (with ring/nub visual), right-half drag-to-look, and
  translucent right-thumb `FIRE`/`ALT`/`JUMP`/`USE`/`WPN` buttons (`FIRE` and
  `ALT` support aim-while-firing).

Checks: `tests/check-startup-components.sh`, `tests/check-gles.sh` (310/310
shaders), host RGBA PBO + VBO/IBO + quiet-hook check (15 frames, 0 hook lines),
and `android/check_package.sh build/android/ss2-v14.apk` (byte-identical to
host across `--attach-engine`, `--launch`, and 12 frames) all pass.

Delivered: private prerelease `ss2-apk-build14`, asset `ss2-recomp-build14.apk`,
sha256 `71f764486f7b23befb033924dafb903209f1bb3415537d21afe9b21317dd3373`
(downloaded back, identical).

## 2026-12-17 — Build 15: CreateVertexBuffer crash fix, AAudio fallback, and detailed PERF telemetry

Device report on build 14 (Galaxy S23, Adreno 740 with hardware S3TC):
- Reached 15 FPS outdoors and 30 FPS in the cave in Greendale.
- Crashed with `Unmodelled Win32 call IDirect3DDevice9!slot26(0x40003fe0, 0x16b600, 0, 0, 0x1, 0x210ff548, 0)`
  (`CreateVertexBuffer` returning `false` after exhausting either the 1024-slot
  buffer table or the 256 MB guest heap).
- Logged `Audio output aaudio unavailable` (no error code printed).

Fixes:
- **Buffer table & guest heap**: Bumped `buffers` from 1024 to 4096
  (`src/d3d9_device.inc`) and expanded the guest heap from 256 MB
  (`0x40000000..0x50000000`) to 480 MB (`0x32000000..0x50000000`, `src/win32.h`),
  staying clear of `THUNKS` (`0x50000000`) and `VM_BASE` (`0x60000000`), with
  explicit `stderr` diagnostics if a buffer allocation ever fails.
- **AAudio**: Added `AAUDIO_DIRECTION_OUTPUT` + `AAUDIO_SHARING_MODE_SHARED`,
  automatic fallback from `LOW_LATENCY` to `NONE` if `openStream` fails, and
  explicit logging of `dlerror()` / AAudio status codes (`src/sound_mixer.inc`).
- **Performance telemetry (`SS2_PERF=1`)**: Logs a 5-second rolling + `FINAL`
  `PERF` breakdown to `stderr` covering FPS (avg/min/max frame ms), CPU vs
  GLES draw/buffer/texture/shader/present vs audio mix ms, draw/triangle/upload
  counts, thunk/worker-switch counts, and guest heap / buffer / texture / sound
  occupancy (`src/win32.c`, `src/d3d9_device.inc`, `src/d3d9_gles.inc`).
  `MainActivity.java` appends `JAVA PERF` (pipe read, bitmap copy, UI draw ms)
  and keeps a 32 KiB log tail.

Checks: `tests/check-startup-components.sh`, `tests/check-gles.sh` (310/310),
host `SS2_PERF=1` check, and `android/check_package.sh build/android/ss2-v15.apk`
all pass.

Delivered: private prerelease `ss2-apk-build15`, asset `ss2-recomp-build15.apk`,
sha256 `f20d6b0dfac3bc95ec93897b40e68d4a766647b1f292213d4cbad9b1ea0cf093`
(downloaded back, identical).

## 2026-12-17 — Build 16: native msvcr71 math, find_lifted cache, VBO orphaning, FIFO->AudioTrack

Device report on build 15 (Galaxy S23, Adreno 740):
- Load time dropped from 222.59 s to 69.26 s (3.2x faster with `-O1`); guest
  heap peaked at 252.4 MB (confirming the build 14 256 MB heap crash is fixed).
- Hit `Unsupported lifted code at 0x7c343a5f` (inside `msvcr71.dll!asin`).
- Telemetry showed `buf=10.6ms` per frame for 246 KB of VBO uploads (Adreno
  stalling on in-flight dynamic VBOs) and `JAVA PERF` was fast (`bmp_copy=0.54ms`,
  `ui_draw=0.03ms`).
- AAudio failed with `AAudio requestStart failed (-899)` (`AAUDIO_ERROR_DISCONNECTED`)
  from the child process.

Fixes:
- **Native `msvcr71.dll` math + dispatch cache (`src/native_startup.c`)**:
  Intercepted all `msvcr71.dll` cdecl and `_CI*` math functions (`acos`, `asin`,
  `atan`, `atan2`, `sin`, `cos`, `tan`, `sinh`, `cosh`, `tanh`, `exp`, `fmod`,
  `log`, `log10`, `pow`, `sqrt`, `floor`, `ceil`) via native `libm`, and added a
  16,384-entry direct-mapped cache in front of `find_lifted()`.
- **VBO/IBO buffer orphaning (`src/d3d9_device.inc`, `src/d3d9_gles.inc`)**:
  Forwarded D3D9 `Lock` flags to `gles_buffer_dirty`; full-buffer and
  `D3DLOCK_DISCARD` updates orphan the GL buffer (`glBufferData(..., NULL)`),
  and `D3DLOCK_NOOVERWRITE` / dynamic sub-range updates use
  `glMapBufferRange(..., GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT)`.
- **Android `AudioTrack` via FIFO (`src/sound_mixer.inc`, `MainActivity.java`)**:
  Added `SS2_AUDIO_FIFO=<path>` non-blocking PCM output; `MainActivity.java`
  creates a private FIFO with `Os.mkfifo` and streams 44.1 kHz stereo s16 PCM
  directly into `AudioTrack` (`USAGE_GAME`).

Checks: `tests/check-startup-components.sh`, `tests/check-gles.sh` (310/310),
and `android/check_package.sh build/android/ss2-v16.apk` all pass.

Delivered: private prerelease `ss2-apk-build16`, asset `ss2-recomp-build16.apk`,
sha256 `4ac7a3fb9d5b4d3ce8a0958b5c27f0e3f57cdcfdc286ee137b0ff95b6e3ff323`
(downloaded back, identical).
