# Serious Sam II (2005) → ARM64 Linux → Android (Galaxy S23)

Run 6, first Windows game. Updated 2026-12-15. Skill v0.7.1, [Windows PE workflow](../../deliverables/pipeline-skill/references/12-windows-pe.md).

## Pinned development input

- [October 2005 public Demo 2, archive mirror](https://archive.org/download/SeriousSam2NewDemo/Serious%20Sam%202%20-%20New%20Demo.exe), 388,551,338 bytes, SHA-256 `324fac53328fdd37b5c66241cede44e6301b07b531cfb8a7e797bf8b90b85796`. The demo contains Greendale and Siriusopolis Uptown. `Core.dll` build `2.064.00:57991`, `Engine.dll` build `2.064.00:57824`. Steam retail app 204340 is a separate, unaudited input.
- The package is a Croteam installer followed by ZIP archives. Python `zipfile` opens the last archive (the game payload), so no installer execution is required. Use `originals/` for the download and extracted data, `analysis/` and `build/` for generated outputs.
- `Bin/Sam2.exe` is PE32/i386, base `0x00400000`, entry RVA `0x1e77`, relocations stripped, SHA-256 `7a6beaf675c1022dc4500052c26928b43aa96ea8981afbb846c2d6a5676c8f4c`. `Core.dll` SHA-256 `4b11326ec0b24ca447c291783337794e602acb091d0bd177e9e39e0d05498e2c`.
- All 14 images are PE32/i386. Eleven game DLLs prefer `0x10000000`; the two bundled VC7.1 CRT DLLs have separate bases. 490,259 `HIGHLOW` records across the package. `Core.dll` has a 16-byte TLS template and an empty callback list. No delay imports observed in `Bin/`.

## Decisions

| Decision | Choice and evidence |
|---|---|
| Lifter | RetDec 5 decoder-only with 32-bit CPU mode; the existing x86-64 driver is left intact. LLVM 14 native lowering. |
| CPU and stack | i32 guest registers and four-byte slots. Proved on a small stack fixture and a `thiscall` leaf from the demo. The startup diagnostic dispatches indirect transfers through a guest-address table. The interpreter fallback remains open. |
| Image mapping | Keep the fixed EXE and available preferred bases; allocate colliding DLLs at 64 KiB boundaries starting at `0x30000000`. Test harness uses a separate low guest stack. Probe Android mappings later. |
| Imports and C++ | Retain the matching x86 VC7.1 CRT in the image inventory. Internal exports resolve by name or ordinal. The startup model provides a TEB/PEB, single-threaded TLS/FLS and selected Win32 adapters. The startup thread has Core.dll static TLS. Full loader order, SEH and threads remain open. |
| Graphics/audio | Start by testing the shipped OpenGL/WGL path on Windows, then assess EGL/GL translation. `GfxOGL.dll` imports WGL from `OPENGL32.dll`; `GfxD3D.dll` dynamically looks up D3D9. Actual runtime renderer choice is unverified. `SfxOAL.dll` imports OpenAL32; DirectSound is a separate path. |
| Oracle | Use the pinned demo on Windows for game startup and menu/replay evidence. Local Wine/Hangover stops before game code; the GitHub credential cannot create a Windows workflow. The Windows probe is `tests/windows-oracle.ps1`. |
| Delivery | Keep binaries and game assets local. Signed startup builds are under build/android. |

## Gates

| Gate | Status | Evidence |
|---|---|---|
| Phase 0, input and Stage A PE intake | PASS (offline) | 14 images parsed; 10,418 named exports in `Sam2Game.dll`; DLLs, CRT and both renderer candidates identified. |
| Phase 1, synthetic and shipped CPU probes | Partial — functionally tested | Exact x86/ARM64 result in four cases per probe; both sides check final guest ESP and EIP. One nested direct call, `ret imm16`, and the game leaf `CLexer::GetMarker` with guest `this` in ECX. |
| Phase 1, offline relocation and imports | Partial — functionally tested | Generated 14 disjoint image views, 473,358 `HIGHLOW` fixups and 5,046 in-package IAT bindings; 516 external IAT slots explicitly zero/unbound. Verified real `GfxOGL.dll` relocation and `Sam2.exe` IAT samples independently. |
| Phase 1, runtime import and callback round trip | PASS (synthetic) — functionally tested | One relocated IAT call to a native `stdcall` adapter, callback into lifted i386 code, relocated data read and exact result plus SP/PC parity against the original fixture EXE+DLL (4/4). |
| G0–G2, whole-game IR, link and startup | Partial — built, linked and functionally tested (differential) | AArch64 PIE executes the demo EXE entry and isolated CRT process attach. Matches original x86 under the shared Win32 model through 2 direct-entry events, 83 events and a successful return from CRT attach, and 123 events when launching after CRT attach and 423 events through successful Core.dll attach. |
| G3–G10, game parity, Android and device | Open | A signed startup diagnostic was tested under the Android linker. Intro frames on ARM64 Linux. Activity, phone and gameplay testing remain open. |

Engine.dll attach succeeds after CRT and Core.dll (912 trace events). The combined
launcher matched the x86 model through 13,482 events to CreateFileW. With SS2_DATA
set to the extracted demo directory, Linux ARM64 and the Android packaged child
complete 20 reads across the four GRO files and stop at Engine.dll RVA 0x1ad5aa.
The full x86 comparison matched 15,492 events with a 500-million instruction budget. The signed APK
runs the attach test automatically. Its optional archive test requires selecting
the four original Demo 2 GRO files together. It cannot launch a level.

Build 4 supersedes the archive-only boundary above. The launcher reaches
IDirect3D9::CreateDevice after 33,563 matching x86/ARM64 events. The Android
package child matches Linux. Display selection uses a guest window and a
diagnostic capability profile. Rendering and device testing remain open.

Build 5 reaches SfxDSD.dll+0x1640 after 94,026 matching launch events.
The software D3D9 smoke test passes on ARM64 Linux and Bionic. The game has
initialized resources but has not presented a frame.

Build 6 reaches Sam2Game.dll+0x8340 after 94,494 matching x86 and ARM64
events. DirectSound initialization and offline Winsock startup work. The
signed APK's Bionic executable matches the host with Demo 2 data. Game code
translation, shader execution, presentation, audio playback, controls and
physical device testing remain open.

Build 7 completes Sam2Game.dll process attach and resolves its startup
exports. Next is the CodecOGG.dll file probe. 94,945 events match x86.
Only a subset of game functions is translated. No physical device test.

Build 9 executes the game's first worker and resumes the main thread.
The signed package matches the host through 0x3014dc62. Build 8 matched
3,519,088 original x86 events before thread creation. Worker scheduling
is cooperative and incomplete. No actual game frame or device run yet.

## Build 10 progress

The launcher reaches boot completion and renders the demo intro at 1024×768
on ARM64 Linux. The device adapter supports indexed startup draws, a subset of
shader model 1 and packed YUY2. The Android Activity reads a dedicated frame
stream and sends touch events back to the guest. The current test input is
still the four original Demo 2 archives. No audible output or verified gameplay.

## Build 12 progress

Enter dismisses the menu notice and starts the demo on ARM64 Linux. Engine
input comes from a WH_GETMESSAGE hook, which is now called. The first run
creates a player profile under `$SS2_SAVE`. Gameplay rendering stops at the
first ps_2_0 shader. Next: ps_2_0 interpreter, near-plane clipping and a depth
buffer in the software device, or a GLES path for 3D. No device result yet.

## Build 13 progress

The game renders on the phone GPU: Direct3D 9 is translated to OpenGL ES 3
(all 310 shaders the demo creates compile). On ARM64 Linux (llvmpipe) the
Greendale level renders correctly with sky, fog and billboards. DirectSound
is mixed and played through AAudio. The guest clock runs in real time on
Android. Touch has a game mode (move stick, look drag, Fire/Alt/Jump/Use/Wpn).
The software renderer remains (`SS2_RENDERER=soft`). Performance on a phone
GPU is not measured yet. No device result yet.

## Build 14 progress

First Galaxy S23 gameplay test (build 13) loaded Greendale in 187.33 s and
entered gameplay, then exited with code 2 (hidden by `WH_GETMESSAGE` log spam).
Build 14 compiles all lifted modules at `-O1` (96 MB vs 140 MB), backs D3D9
vertex/index buffers with GLES VBOs/IBOs, streams frames via double-buffered
GLES PBOs (`SS2_FRAME_PIPE=rgba` + `Bitmap.copyPixelsFromBuffer`), silences
`WH_GETMESSAGE` spam under `SS2_QUIET=1`, surfaces the exact final error line
on exit, locks immersive fullscreen landscape, and replaces the opaque button
rows with a translucent FPS HUD (floating left stick, right look drag,
aim-while-firing `FIRE`/`ALT`, `JUMP`/`USE`/`WPN`, live FPS badge).

## Build 15 progress

Galaxy S23 test of build 14 ran at 15 FPS outdoors / 30 FPS in the cave on
Adreno 740 (with hardware S3TC), then hit `IDirect3DDevice9!slot26`
(`CreateVertexBuffer` failing when the 1024-slot buffer table or 256 MB guest
heap filled) and reported `Audio output aaudio unavailable`. Build 15 expands
`buffers` to 4096 and the guest heap to 480 MB (`0x32000000..0x50000000`), adds
AAudio fallback (`LOW_LATENCY` -> `NONE`) with error logging, and adds
`SS2_PERF=1` 5-second + exit CPU/GLES/present/audio/memory telemetry plus Java
presentation stats in a 32 KiB log tail.

## Build 16 progress

Build 15 on Galaxy S23 cut Greendale load time from 222.59 s to 69.26 s, proved
heap peaks at 252.4 MB (resolving the 256 MB crash), and exposed three targets:
`Unsupported lifted code at 0x7c343a5f` (`msvcr71.dll!asin`), `buf=10.6ms` VBO
pipeline stalls, and `AAudio requestStart failed (-899)` from the child process.
Build 16 intercepts all `msvcr71.dll` cdecl/`_CI*` math functions via native
`libm`, adds a 16K direct-mapped cache in front of `find_lifted()`, adds VBO/IBO
buffer orphaning + unsynchronized `glMapBufferRange` for dynamic locks, and
streams 44.1 kHz stereo PCM over a private FIFO (`SS2_AUDIO_FIFO`) into
`MainActivity`'s `AudioTrack`. **Device-run on Galaxy S23 (2026-12-20)**:
owner confirmed build 16 works well on the phone.

## Phone test procedure

Use an ARM64 Android 10+ phone. Allow space for the app and a private copy
of the four demo archives. Install the local signed APK and wait for the
runtime check. Choose **Open four Demo 2 .gro files** and select
`All_PC_Demo.gro`, `Content_DEU.gro`, `Content_ITL.gro` and
`Content_PC_DEMO_FRA.gro` together. The app checks hashes, then launches.
Later runs reuse these files. Tap the screen (or the menu buttons) to pass
the menus; then switch **Touch: game**: drag in the left third to move,
drag elsewhere to look, and use Fire, Alt, Jump, Use and Wpn. Sound should
play through the phone speaker. Android Back closes the active demo process and
returns to the log. Use **Share log** after it stops.

Build 10 passed the signed package check through 12 changing frames with
byte equality to the host interpreter. The menu notice is readable on
Linux after adding DXT sampling. There is no physical device result yet.
