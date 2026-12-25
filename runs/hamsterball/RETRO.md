# RETRO: Hamsterball 3.6.B (run 9, Windows PE32/i386 -> ARM64 Android, tilt + menu pad)

Run 9 of the skill (v0.13), folded into v0.14 on 2026-12-25. Full project record in `../hamsterball/PROJECT_STATE.md`.

## Outcome

- Host ARM64: menus and 3D Warm-Up Race executed; scripted input and audio decode functionally tested (host).
- Android: signed in-app APK; **device-run** on the owner's ARM64 phone through v1.0-v1.2 (menus, race, menu pad); v1.3
  tilt recalibration built. `mo3` music remains a gap.
- Top time sinks: (1) discovering/lifting the reloc-stripped static CRT (missed MSVC EH `fread` callback -> empty data reads)
  and CPUID/x87 audio codec path; (2) four device rounds on things host tests could have caught (missing TLS object in the
  Android link, sensor overwriting pad keys, window-vs-local touch coords, launch-pose tilt calibration); (3) D3D8
  fixed-function T&L backend differences from D3D9.

## Folded into the skill (v0.14)

| Lesson | Type | Where |
|---|---|---|
| Android `.so` undefined/TLS symbol gate on the packaged APK; link `-Wl,--no-undefined` | bug class + gate + script | 06 A44, 04 GS, 07 s12f, `scripts/check_so_symbols.py`, `kit/android/` |
| Separate key banks for sensor vs held/touch sources; merge with OR at poll | bug class + template | 06 A45, 08 s3c, `templates/android-input/KeyState.java` |
| Overlay hit-test in view-local coordinates (cutout/inset safe) | bug class | 06 A46, 08 s3c |
| Tilt calibration only on gameplay entry/rotation/resume; mute in menus; hysteresis | bug class + template | 06 A47, 08 s3c, `templates/android-input/TiltInput.java` |
| Release latching longer than game poll; clear keys/sensor on pause | bug class | 06 A48, 08 s3c |
| Transition logs from the first interactive build | bug class | 06 A49, 08 s5 |
| Host input contract test before the phone (GH) | process + gate + template | 06 T37, 04 GH, `templates/android-input/InputContractTest.java` |
| Reloc-stripped PE32 discovery, setjmp/longjmp guest state, CPUID ID bit, case-insensitive paths | bug classes + runtime recipe | 06 W25-W28, 14 s14.6 |
| D3D8 fixed-function COM/GLES3 backend; DirectSound8 buffers; BASS `.mo3` gap | bug classes | 06 W29-W30, 13 s4, 14 s14.6 |
| Teardown-only `atexit` crash vs gameplay crash | bug class | 06 W31, 14 s14.6 |
| Hamsterball run record | run docs | `runs/hamsterball/` |

All proposed items above are folded in; v1.3 final device confirmation and audio/performance items remain open in the run record.
