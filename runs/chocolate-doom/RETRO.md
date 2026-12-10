# RETRO: Chocolate Doom 3.1.1, Phases 0–4 (2026-11-29 .. 2026-11-30)

## Outcome
- Gate reached, label, evidence:
  - **G0–G6 + GF**: **PASS (39/39 non-XFAIL, 2/2 documented R13 XFAIL, 0 FAIL, 0 XPASS)** — labeled **functionally tested (differential, native ARM64 Oracle Linux 9.8 + qemu-user on Ubuntu 24.04)**.
    - G0/G1: 4 lifted modules (`mod0..3.{ll,o}`) valid with `llvm-as-14`, 0 undefined, PIE, no TEXTREL, no ABS dynsyms (A2), no leaked runtime symbols (R3), `check_dup_defs.py` 0 duplicates across IR (1,457 defines) and linked objects (2,203 strong globals), `check_estack.py` 0 imbalances across 1,457 functions (1,432 OK, 25 noreturn/trap, 0 conflict, 0 fail).
    - G2–G4: 4/4 G3 (`-version` + error paths), 4/4 G4 startup logs.
    - G5: 4/4 PASS (`g5_config_fd2`, `g5_record_fd2`, `g5_substmidi_fd1/2`), 2/2 XFAIL (`g5_subst_fd1/2`: OPL music requires SDL audio-thread `Mix_RegisterEffect` callback, refused by design under R13).
    - G6: 25/25 PASS (8 built-in demos, 8 per-demo multi-tic sync saves, 4 savegame + overrun error path, 2 deathmatch statdumps, 3 synthetic scripted demos including nightmare `--fast --respawn`).
    - GF: 2/2 PASS (`gf_frames_fd1_3`: 6,081/6,081 frames bit-identical; `gf_frames_fd2_1`: 2,701/2,703 bit-identical, remaining 2 in native ASLR allowlist A5).
  - Reproducible end-to-end from the shipped `.deb` via `scripts/lift_all.py` + `scripts/gen_intrinsics.py --strict` + `scripts/build_runtime.sh lifted`.
- Time spent and where it went (top 3):
  1. **Gameplay desync localization & fix (NEW class L25: `idiv` zero-extended divisor)**: bisecting saves by tic, differential call-trace instrumentation, function-level differential fuzzer, and verifying 202 sites across 52 functions.
  2. **PIC jump-table lifting (`pass_jt.py`, solving skill L12)**: 6 compiler variants across 26 tables / 568 entries, plus fixing `pass_merge` to merge all 92/92 decoder pieces.
  3. **Import-boundary ABI marshaling (NEW class R15 `va_list`, `stat` layout R7, glibc `ctype` tables, intrinsic differential testing R10)**.

## For the skill (one line each; see IMPROVING.md section 2)
| Item | Type | Proposed change to which file |
|---|---|---|
| **L25**: x86 `idiv` lifted as `sdiv`/`srem` with `zext` divisor instead of `sext` (202 sites in 52 functions; silent gameplay desync, never hit in OpenTTD) | new class | `references/06-bug-classes.md` (append L25); add `fix_idiv_sext.py` to canonical chain in `02-lifting-and-passes.md` |
| **L24**: `rep movs` leaves `rsi = final rdi` (4 sites) | new class | `references/06-bug-classes.md` (append L24); add `fix_repstr.py` to `02-lifting-and-passes.md` |
| **L17b/L17c**: `movd r32, xmm` / `cvtt*2si r32` / `pextrw` sign-extended to 64 bits (62 sites) and subregister `sext` (3 sites) | instance | `references/06-bug-classes.md` (expand L17) |
| **L12 solved**: PIC int32-relative jump tables lifted to native LLVM `switch` (26/26 tables, 568/568 entries, 6 variants) | procedure / tool | `references/02-lifting-and-passes.md`, `06-bug-classes.md`, `09-scripts-inventory.md` |
| **R15**: x86-64 `va_list` (24 B struct) passed to native `v*printf`/`v*scanf` (11 callers + ~170 variadic sites) | new class | `references/06-bug-classes.md` (append R15), `03-build-link-runtime.md` |
| **R7**: `struct stat` `st_mode` at +0x18 (x86-64) vs +0x10 (aarch64) | instance | `references/06-bug-classes.md` (expand R7), `03-build-link-runtime.md` |
| **R10**: OpenTTD intrinsics bugs caught by x86 differential tests (35,649 failures: x86 NaN sign/priority, `cvtt*2si` 0x80000000 overflow, single-op `NULL`, `rep movs` overlap/DF) | instance / procedure | `references/06-bug-classes.md` (expand R10); mandate differential intrinsic tests in `04-verification-gates.md` |
| **PIE target (base 0)**: lift directly at chosen `B` (`0x2000000000`), apply `R_X86_64_RELATIVE` + `COPY` + `GLOB_DAT` in loader; `pass_plt` drops lifted PLT stubs | procedure | `references/01-setup-and-decisions.md`, `02-lifting-and-passes.md`, `03-build-link-runtime.md` |
| **Function-level differential fuzzing (`fuzz_fn.py`)**: execute original x86 functions at `B` vs lifted functions on random + edge vectors; caught L25 in isolation | procedure / tool | `references/04-verification-gates.md`, `05-debugging-playbook.md` |
| **Static gates L6 (`check_estack.py`) and L21 (`check_dup_defs.py`)** wired directly into `lift_all.py` and `build_runtime.sh` (no `--allow-multiple-definition`) | procedure / tool | `references/04-verification-gates.md`, `06-bug-classes.md` |
| **Oracle traps**: `-timedemo` game-tic count is NOT a sync oracle (game keeps playing while desynced); harness scripts must be snapshotted per sweep; `LD_PRELOAD` frame-hash shim works on lifted binaries via `RTLD_NEXT` + `RTLD_NOLOAD` | procedure | `references/04-verification-gates.md` |
| **Tooling defects in OpenTTD scripts**: `pass_e4_movapsmem` regex matched xmm write-backs (would corrupt 539 SSE results); `pass_d`/`pass_e` deleted numbered SSA lines (T4); `pass_merge` left 13/92 decoder pieces unmerged; capstone prints `notrack jmp`; `mini_lifter` end addresses are exclusive | tool / bug | `references/06-bug-classes.md` (T-class notes), `09-scripts-inventory.md` |
| **Lifted `neg` clears OF**: verified by static scan (`fuzz_negof_scan.py`) — 117 `neg` in Chocolate Doom, 0 OF readers (monitor on future games) | procedure | `references/06-bug-classes.md` (latent watch item) |

## What the skill got wrong or did not say
- Skill v0.2 assumed `ET_EXEC` (identity VMA mapping). PIE binaries link at 0 and require rebasing everything to a single `B` and applying `R_X86_64_RELATIVE` relocations.
- Skill v0.2 assumed `clang-18` cannot parse typed-pointer IR; small samples parsed fine (though `clang-14` remained safer for the full corpus).
- Skill v0.2 did not anticipate games with no `-h` / `--help` option (G3 needs `-version` + deterministic error paths).
- Skill v0.2 relied on crash-driven bug discovery; L25 (`idiv` zext divisor) never crashed and silently corrupted gameplay. Semantic unit/differential testing per instruction class is essential.
- `binutils` 2.35 `readelf -h` prints `DYN (Shared object file)` for PIEs (check `FLAGS_1` for `PIE` instead of `readelf -h` text).

## What the skill said that saved time
- Decoder-only `mini_lifter` from day one avoided RetDec structured-IR bugs (P-A..P-F).
- Hard rules 1–5 (register model up front, function-scoped idempotent `llvm-as`-verified passes, snapshots before edits, resolver last, interpreter fallback) prevented every major OpenTTD regression.
- Single `cdconf.py` / `cdconf.h` constants file and single `lift_all.py` driver made full re-lifts reproducible in ~1 minute.
- Compiling ARM64 objects `-fPIC` from day one eliminated OpenTTD's separate PIC-rebuild phase.

## Scripts edited for this game (to generalize)
- All scripts in `projects/chocolate-doom/scripts/` were rewritten/adapted to import constants from `cdconf.py` (`B`, `BIN`, `ANALYSIS`, `IRDIR`, `TEXT_LO/HI`, `PLT_LO/HI`) and operate on binary-only Stage A outputs (`analysis/functions.json`, `analysis/insn-map.tsv`, `analysis/jump-tables.json`) with zero `/tmp` hardcoded intermediates.
- `build_runtime.sh` and `fuzz_fn.py` were generalized to support native aarch64 hosts (`QEMU=none`, `FUZZ_NAT_CC`, `FUZZ_NAT_RUNNER`) as well as x86-64 cross hosts.

---

# RETRO: Chocolate Doom 3.1.1, Phases 5-6 (2026-11-30 .. 2026-12-03)

## Outcome
- **R13 solved on Linux** (functionally tested): a lifted-code lock (`src/gil.c`) lets SDL's audio thread run the
  lifted OPL callback; `g5_subst_fd1/2` turned from XFAIL to PASS, full sweep 41/41; A/B cost 317 vs 317-318 fps.
- **G7 3/3 PASS** (functionally tested, emulated bionic, CI run 46636929796): g3_version, g4_startup_fd2,
  g6_sync_fd2_1 under qemu-aarch64 + a real Android 14 root.
- **G8 PASS** (device-run, S23, Android 17): exec'd PIE, `-version` rc 0, DEMO1 rc 255, 2664 gametics, 32.97 fps
  (not yet a benchmark: method open). ART-process window at B free.
- **G9 partial** (device-run, owner's report): the game plays **inside the app process** as a `.so` loaded by
  `SDLActivity`, real SDL video, "ran great"; touch controls poor; audio off.
- Time went to: (1) seven one-change CI rounds to green G7, (2) the in-app process model, (3) the lock.

## For the skill (one line each)
| Item | Type | Proposed change to which file |
|---|---|---|
| A high image base (`B = 0x2000000000`) is free inside the ART process on the S23: the in-app `.so` + SDLActivity path runs; OpenTTD's "ART heap is in the window, exec a process" (A9) only holds for low, original-VMA images | procedure (reverses a default) | SKILL.md hard rule 8; 07 s1; 06 A9 |
| `.so` image mapping without `DT_PREINIT_ARRAY`: map in `constructor(101)`, keep x86 init explicit (after dlopen), export only `SDL_main` (version script) | procedure | 07 s1; 03 |
| In an app process: no libc `exit()` (ART destructors -> SIGABRT; S23 :inapp probe), no fatal SIGSEGV handler (ART owns it), stdout/stderr are /dev/null (dup2 to a log) | new class A13 + A14 + A15 | 06; 07 |
| Lifted-code lock (option b): release at every native call, per-thread estack + callee-saved regs; precondition: no lock-prefixed instructions | procedure | 08 s1; 06 R13; SKILL.md hard rule 1 |
| Stock SDL2 on Android for a headless / exec'd process: SDL_SetMainReady, build the dummy video driver, force the software renderer | new class A16 + A17 + A18 | 06; 07 |
| Emulated Android root must contain every APEX in libSDL2's NEEDED closure (libicu from com.android.i18n); check the closure statically before the first run | new class A19 + gate | 06; 07 s2; 04 |
| `ioperm` stub errno: return what the target libc returns (ENOSYS), not EPERM (game printed an extra 2-line hint) | instance (R8 ABI constants) | 06 R8 |
| CI: parse workflow YAML before committing (unquoted `: ` made the workflow invalid); a missing-import fatal must print every dlopen error (found libicu in one round); keep the APK/binary as an artifact when the gate fails | new class T10 + procedure | 06 T; 07 s14 |
| Pre-device gate on any ARM64 Linux host: dlopen the app's `.so` from a non-main thread in a hosted process, with a host atexit marker (no emulator needed) | procedure / tool | 04; 09 |
| Touch-only device, keyboard game: SDL maps touch to mouse; plan an on-screen control layer before the first interactive build | procedure | 08 s3 |
| Claimed-but-unrecorded numbers (G10 "see DEVLOG" with nothing there) | process | 04 false passes |

## What the skill got wrong or did not say
- v0.3 hard rule 8 said "always exec a fresh process on Android"; at a high B the in-app process works and is simpler.
- v0.3 recommended `__thread` registers (option c) for threads; the lock (b) was cheaper, needed no re-lift, and cost nothing measurable.
- The bionic rig section did not say that the root must cover the library closure of the app's native libs, nor that
  stock SDL2 Android builds have no dummy video driver.

## What the skill said that saved time
- Image base chosen high at Phase 0 "so an in-app .so may work" - it did.
- Persistent log + Share button from the first device build: every device round was diagnosable from a pasted log.
- The qemu + real-bionic rig in CI: each Android packaging problem was found and fixed without the phone.
