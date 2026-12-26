# RETRO: TMNT 2 Battle Nexus (2026-12-24 to 2026-12-25)

## Outcome
Playable on ARM64 Linux (functionally tested: two stages, co-op combat, save and load). Device-run on the owner's S23: build 3 "works really well", flicker gone; build 4 publishes the app and 1.7 GB game data as a public download.
Main time sinks: finding wrong instructions by playing before the differential test existed; millisecond-timed input on a loaded machine; one build with an emulated clang.

## For the skill
| Item | Type | Where |
|---|---|---|
| Missed vtable function after a tail jmp without padding | new class W34 | `lift_pe.py`, `missed_ptrs.py`, 14 s14.7 |
| Movie clock is the DirectSound play cursor | new class W32 | 14 s14.7 |
| IUnknown-derived D3D9 vtables | new class W33 | 14 s14.7 |
| Entry point in a protection section | procedure W35 | 13 s1 |
| Number of devices saved with the options | new class W36 | 14 s14.7 |
| Test every instruction form before the first run | gate | 04, `insn_diff.py` |
| x87 as long double, TLS lookups in a `.so` | new classes W37, W38 | `cpu_inline.c`, `tag_alias.py`, `lifted_cc.sh` |
| Frame-timed control of a host run | tool | `devctl.c`, `ctl.py` |
| GitHub release asset over 2 GiB rejected (HTTP 422) | new class T38 | `14` s14.9, `kit/android-download/` |

## What the skill got wrong or did not say
- The rule "accept a code pointer only after padding or ret" (W25) loses functions. Rejections must be listed and explained.
- Nothing asks for a profile of the heaviest scene before the first device build. This one would have failed on the phone.
- It did not say to check that the compiler is native. The NDK clang here is x86 under emulation, about 15 times slower.

An extension filter excluded DLLs packaged as ASI plugins; both audit scripts now include them.

## After the first phone test
- Asking the owner to import 2 GB by hand was avoidable: in-app download is now rule 21 (`kit/android-download/`).
- Widescreen belongs in the first device build: rule 22, 14 s14.8.
- Two limiters in a row (W39) were visible in the host log too, had anyone compared fps with CPU per frame.
- `pkill -x game` could hit another project's run (W41).

## Build 3
- A log that starts with the oldest run cost a whole round trip: the owner sent build 1's log for build 2 (W42).
- Host fps with a software renderer and no flush measured skipped frames (W43). Compare CPU per frame, and flush.
- Several phone-only changes shipped at once without a switch or timings in the log, so the slow one could not be named.
- Build 3 fixed the speed (owner). Three changes shipped together, so the cause stays unknown; no log of the good build was asked for (14 s14.9).

## Build 4: log numbers and public release
- The supplied log held two runs from older builds (header has no app version): build 1 at 1440x1080 reached 59.9-60.0 fps steady in stages and menus after
  startup (44.6-60.0 across 15 samples, 4.9-12.8 ms CPU, 0.6-1.2 ms present); build 2 at 2340x1080 was 51.7 then 24.5 fps (38.1 ms CPU). Build 3/4 fps is still not logged.
- The owner asked for a public download and reported the flicker is gone. Build 4 keeps build 3's game code and replaces the private-token manifest with
  public release `tmnt2-build4` (`auth none`): APK 13.4 MB, data zip 1.71 GB. Rule 21 now allows a public release when the owner asks.
- A stored 2.15 GB zip failed to upload with HTTP 422: GitHub release assets are capped at 2 GiB. A deflated 1.71 GB zip uploaded; because deflate
  changes the member method and offsets, the manifest was regenerated from that zip and the APK rebuilt (T38).
