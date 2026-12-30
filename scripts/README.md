# Generic scripts shipped with the skill (v0.7)

Game-independent tools, taken from the projects and parameterized. The full per-game pipeline snapshot is in [`../kit/`](../kit/README.md)
(older inventory in `references/09-scripts-inventory.md`). Each one prints its usage when run without arguments.

| Script | Stage | What it checks or does | From |
|---|---|---|---|
| `bugs.py ID...`, `bugs.py -s WORD...` | any | prints defect classes from `references/bugs/`, or finds them by symptom; `--index` rebuilds reference 06 | v0.15 |
| `audit_3d_target.py BINARY` | 0 | 3D go/no-go facts from the ELF: API name census, GetProcAddress, static SDL + dynapi seam, JIT imports, lock/pause/x87/AVX counts (11 s1) | Warzone 2100 |
| `check_bionic_closure.py ROOT [--extra-dir D] lib...` | 5 (rig) | NEEDED closure of the APK's libs inside an Android root; exit 1 on a missing lib (A19) | Chocolate Doom |
| `check_jni.py LIBDIR JAVADIR... [--allow C.m]` | 5/6 (APK) | every Java `native` method has an exported `Java_<pkg>_<Class>_<method>` (A30) | Warzone 2100 |
| `check_so_symbols.py --root ROOT TARGET...` | 5/6 (APK) | every non-weak undefined dynamic symbol in the package's `lib/arm64-v8a/*.so` resolves in its DT_NEEDED closure / Android bionic root; catches a missing object (e.g. x87/TLS bank) before device `dlopen` (A44) | Hamsterball |
| `lua4dis.py FILE [TEXT]` | 3-5 | disassembles every Lua 4.0 bytecode chunk inside a file (also uncompressed game archives); with TEXT only functions whose constants contain it. Shows what a level script does with your input | Psychonauts |
| `wav_level.py FILE.wav` | 6 (audio) | loudness per second from the WAV header's real sample format (T20); PASS if not silent | Warzone 2100 |
| `bench_engines.sh OUT VERIFY NAME=WRAPPER...` | 7 (G10) | same oracle case under several engines (recompiled, qemu, Box64...); CPU time of PASS runs only | Warzone 2100 |
| `deliver_private_release.sh OWNER/REPO TAG FILE` | delivery | prerelease asset in a private repo, download back, sha256 compare; refuses public repos | Warzone 2100 |

Verified here: `audit_3d_target.py` on the WZ binary reproduces Stage A's census and counts exactly (453/28/549/273
names, 1,937,500 insns, 3,756 lock, 120 x87, 1 pause; 3 s); `wav_level.py` on run 4's int16 and float32 recordings
(109 and 222 loud seconds, as in the DEVLOG); `bench_engines.sh` on WZ's g6_replay with 2 reps per engine: recompiled
43.6/43.4 s CPU, qemu-x86_64 71.3/71.3 s, all PASS, and a deliberately broken engine reported as "no number"
(2026-12-09). `deliver_private_release.sh`: syntax-checked only; it scripts the REST sequence used by hand for WZ builds
1-6 (each downloaded back with an identical sha256) - its first real use is its test, check the sha256 line.

Verified here: `check_so_symbols.py` parses the libs extracted from a signed APK (Hamsterball, 2 app libs / 213 needed libs / 64,553 defined symbols -> PASS) and fails with `UNRESOLVED libbad.so: fptop (TLS GLOBAL)` on a deliberately incomplete aarch64 `.so`. `templates/android-input/InputContractTest.java`: 16/16 assertions PASS on the host (interleaved sensor/button states, gameplay-entry and rotation recalibration, hysteresis).
