# Run 6b - Far Cry 3 (Windows PE32, i386) -> ARM64 -> Android (Galaxy S23)

Status: **in progress**, stopped at **executed (host)**; W12/W13 (lift emitter: conditional fall-through into a lifted start; local taken branch kept when fall-through ends range) fixed and re-lift b77 built; boot walk continues past the ebp=0 wall next.
allocator init run lifted; not yet at D3D9 or device gameplay. Skill version: 0.7.1 + Windows i386 runtime notes
(references/14).

## Target
- PC release `Far.Cry.3-RELOADED` (i386, 32-bit, Direct3D 9): `farcry3.exe` (200 KB stub, imports
  `FC3.dll!RunGame`) + `FC3.dll` (29.9 MB engine, 663 imports across 25 DLLs, 481 exports). DRM: Ubisoft Connect
  loader stubbed.
- Decision: lift `farcry3.exe` + `FC3.dll`; generated cdecl CRT shims for MSVCR100/MSVCP100; kernel32/user32/shlwapi
  native shims; D3D9 COM thunk table prepared (`Direct3DCreate9` bound, device vtable stub-backed so far).

## Numbers
- Lifted: 124,545 functions / ~4.6 M instructions (chunks x12, `-O0` 20-30 min to compile, 10 min to lift).
- Differential G2: `tests/i386/run_diff.sh` 40/40 values identical (ints, x87 float/double, jump table, indirect
  call, rep-string ops, byte compares).

## What runs (labels)
- **executed (native ARM64 Linux; emulated bionic rig identical)**: exe entry, CRT init (`__getmainargs`, argv),
  `FC3.dll` CRT attach (`InitializeCriticalSection` flood, `EncodePointer`), path canonicalize, engine allocator,
  through several walls in the order:
  1. `wcslen` with `ebp=0x630072` -> entry-block prologue clobber (W1) after fixing the 3-operand `imul` lift (W2),
     8/16-bit flags (W3), host pointer in guest memory (W4), data-import misclassification (W5), arity (W6),
     GetSystemInfo values (W7).
  2. Current stop: `0x10005a5a` `mov eax,[ebp+0xc]` with `ebp = 0x896c6` (a code address = the return site of the
     allocator's lazy-init call at `0x896c1`) - a callee leaves `ebp` clobbered.
- **built**: signed APK `fc3-boot2.apk` (release `fc3-apk-build2`, private repo) — headless exec'd process with log +
  Share. Build 1 and 2 ran on the owner's S23 and returned logs.
- **NOT device-run** for any new code path since build 2; **NOT playable**.

## Open items
- Boot walk continues past the `ebp=0xfffffff8` wall after W21/W22 re-lift (b77).
- D3D9 -> GL translation (device is stub-backed).
- Engine data files not yet in the APK (only `bin/`), video/input not wired.
