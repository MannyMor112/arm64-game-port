# 13. Windows PE: intake, ABI pilot, and game gates

The Windows path is in development. Reuse the Linux runs' logging, differential testing, chunking and device gates.
The PE loader, Win32 boundary, and x86-32 runtime need separate verification.

## 1. Phase 0: pin the actual Windows input

Record the product, edition, build and provenance (owned install, publisher-distributed demo, etc.). Hash the
installer or source archive and each extracted image. Keep installer code and the actual game EXE/DLLs distinct.
A demo is a development input; repeat Stage A and the oracle on the retail build before claiming retail parity.
Keep proprietary inputs and derived outputs out of version control; use an ignored local input directory.

Extract with a format-appropriate tool or install in an isolated Windows environment. Audit the extracted game tree:

```sh
python3 -m pip install pefile==2024.8.26
python3 scripts/audit_pe_target.py "$GAME_DIR" > pe-audit.json
```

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
