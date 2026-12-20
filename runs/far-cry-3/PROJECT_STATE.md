# Run 6b - Far Cry 3 (Windows PE32, i386) -> ARM64 -> Android (Galaxy S23)

Status: **in progress**, **built (host rebuild b77 running)**: CR
T startup, `WinMain`/`RunGame`, engine DLL CRT attach and
allocator init run lifted; not yet at D3D9 or device gameplay. Skill version: v0.9 (references/14).

## Target
- PC release `Far.Cry.3-RELOADED` (i386, 32-bit, Direct3D 9): `farcry3.exe` (200 KB stub, imports
  `FC3.dll!RunGame`) + `FC3.dll` (29.9 MB engine, 663 imports across 25 DLLs, 481 exports). DRM: Ubisoft Connect
  loader stubbed.
- Decision: lift `farcry3.exe` + `FC3.dll`; generated cdecl CRT shims for MSVCR100/MSVCP100; kernel32/user32/shlwapi
  native shims; D3D9 COM thunk table prepared (`Direct3DCreate9` bound, device vtable stub-backed so far).

## Numbers
- Lifted: 152,035 functions / ~5.5 M instructions (chunks x12, bounded `JOBS=3` compile, ~10 min to lift).
- Differential G2: `tests/i386/run_diff.sh` 40/40 values identical (ints, x87 float/double, jump table, indirect
  call, rep-string ops, byte compares).
- Known unhandled mnemonics in the game lift (14..18 sites): `psrad` 14, `cvttps2pi` 14, `pshufw` 14, `insd` 9,
  `ljmp` 8, `arpl` 7, `cvtps2pi` 6, `cvtpi2ps` 5, `packuswb` 3, `fstpnce` 3, `fidivr` 2, `pinsrw` 2, `movdq2q` 2,
  `psubsb` 1, `ud0` 1, `fsincos` 1, `ficomp` 1, `sldt` 1.

## What runs (labels)
- **executed (native ARM64 Linux; emulated bionic rig identical)**: exe entry, CRT init (`__getmainargs`, argv),
  `FC3.dll` CRT attach (`InitializeCriticalSection` flood, `EncodePointer`), path canonicalize, engine allocator,
  through several walls in the order:
  1. `wcslen` with `ebp=0x630072` -> entry-block prologue clobber (W1) after fixing the 3-operand `imul` lift (W2),
     8/16-bit flags (W3), host pointer in guest memory (W4), data-import misclassification (W5), arity (W6),
     GetSystemInfo values (W7).
  2. `ebp=0` at `0x10001be8` (`mov eax,[ecx]`, ecx=0xfffffff8) -> W21 (conditional fall-through into a function start
     returned instead of tail-calling; the caller's epilogue pops never ran). W22 (taken block dropped when the
     fall-through ends the range; 84 missing `L_<addr>` labels) found while compiling the re-lift.
- **built**: signed APK `fc3-boot2.apk` (release `fc3-apk-build2`, private repo) — headless exec'd process with log +
  Share. Build 1 and 2 ran on the owner's S23 and returned logs.
- **NOT device-run** for any new code path since build 2; **NOT playable**.

## Open items
- Verify W21/W22 fix with host rebuild b77 (lift + compile at `OPT=-O0 CHUNKS=12 JOBS=3`); walk the next boot wall.
- D3D9 -> GL translation (device is stub-backed).
- Engine data files not yet in the APK (only `bin/`), video/input not wired.
