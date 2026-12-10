# PROJECT_STATE: Chocolate Doom 3.1.1 (Debian amd64 binary) -> ARM64 Linux, then Android (Galaxy S23)

Skill version used: 0.3 (`deliverables/pipeline-skill/`). Updated: 2026-11-30.
Purpose: second run of the skill, chosen to generalize it (PIE, stripped, plain C, dynamic SDL2, small).

**Ground rule: we port the shipped binary, not the source.** Chocolate Doom source code is never compiled for this
project; it may only be read to understand what a function does. The Debian `-dbgsym` symbols are used for
debugging only and are never input to the lifter.

## Target
- Source: http://deb.debian.org/debian/pool/main/c/chocolate-doom/chocolate-doom_3.1.1-1_amd64.deb
  (package SHA-256 `63075f972035ada18718fb9d13668206a328b8ff2b7785d00028a1f489de0d26`, copy in `originals/`).
- Binary `/usr/games/chocolate-doom` SHA-256 `8c48e65b0906e5f38def2edde3c4b216e0bda4f88589ce64cdc55f69ba6f7486`,
  BuildID e2f132b0290abd2081a7e94d15eb00c1c2addda4.
- ELF: PIE (ET_DYN), stripped, BIND_NOW, CET (`endbr64` x1,334). Entry 0x15fe0.
- Segments: R 0x0-0x14c30, R E 0x15000-0x6ec59 (`.text` 0x58e8e bytes), R 0x6f000-0xb9da0 (`.rodata` 0x39000,
  `.eh_frame` 0xefb0), RW 0xba4d0 filesz 0x19088 memsz 0xd7ed8 (`.bss` 0xbee48). Whole image ~1.6 MB.
- 90,643 instructions, 1,464 FDE functions. Indirect calls 138, indirect jmps 282 (215 are PLT stubs); in .text: 26 PIC jump tables (all `notrack`, 568 entries,
  320 targets, 25 functions) + 41 tail jmps through registers/memory. (Earlier "~38 tables" was wrong: 14 of 40 `movsxd` are array loads.)
- No x87, no AVX; ~1,700 SSE operand uses. 401 `%fs:` references.
- NEEDED: libSDL2-2.0.so.0, libSDL2_mixer-2.0.so.0, libSDL2_net-2.0.so.0, libpng16.so.16, libsamplerate.so.0, libc.so.6
  (no libm, no libstdc++). 218 imports. Relocs: 2,880 RELATIVE, 213 JUMP_SLOT, 5 GLOB_DAT, 2 COPY.
- Code on other threads / callbacks (analysis/imports-callbacks.md): SoundThread 0x6b2d0 and OPL ThreadFunction 0x6c590
  (`SDL_CreateThread`, only when PC-speaker / OPL hardware access works), PCSound_Mix_Callback 0x6af30 and
  OPL_Mix_Callback 0x6bfc0 (`Mix_RegisterEffect`, SDL audio thread), libpng error/warning fns. `Mix_HookMusic` is
  only called with NULL. No atomics, no TLS other than the stack-protector canary (all 401 `%fs:` refs).
- Host-only paths to stub on Android: `ioperm` (OPL hardware port access), `system()` (external music command).
- Game data: Freedoom 0.13.0 (BSD), hashes in ORACLE.md (gitignored, fetched by URL).

## Decisions (skill references/01 section 6)
| Decision | Choice | Why |
|---|---|---|
| Lifter | RetDec v5.0 decoder-only via `src/mini_lifter.cpp` from the start | skill rule: RetDec optimized IR drops indirect transfers |
| Register file | process-global (as OpenTTD), revisit before sound | first goal is silent play; all known thread entries are audio/music |
| Address layout | **B = 0x2000000000**; lift at B so IR addresses are already rebased; data image = PT_LOADs at B + RELATIVE relocs (CONVENTIONS.md) | above 4 GiB (ART lives below), below 2^39 (39-bit Android VA) |
| Unknown targets | resolver table + x86 interpreter fallback | skill rule 5 |
| Jump tables | new pass that parses PIC tables (variants: hoisted base, memory bound, byte index, case bias, holes) | the 26 tables are gameplay core (line specials, doors, demo playback); interpreter fallback would put demo parity in the interpreter |
| C runtime | glibc (Linux phase), bionic shims (Android phase); no C++ runtime needed | plain C binary |
| Threads | lifted-code lock (skill 08 option b, `src/gil.c`): released at every native call, per-thread estack + rsp/callee-saved regs; audio/thread callbacks enter lifted code through it. Oracle runs still use `-nosound -nomusic` except `g5_subst_*` | no re-lift, no per-access TLS cost (A/B: 317-318 fps both) |
| Exceptions | none (C) | |
| Android process model | exec'd PIE (`libchocolatedoom_exe.so`, same proven path as OpenTTD) + empirical ART-process window probe at `B = 0x2000000000` in `android/recomp_loader.c`; `-DCD_SHARED_OBJECT` `.so` also linked and gated | keeps headless gate safe while testing the in-app `.so` hypothesis on device |
| ARM code | PIC/PIE from day one (`-O1` verified across all 41 oracle cases) | removes OpenTTD's separate PIC rebuild |
| Delivery | CI-built APK as release asset (`.github/workflows/chocolate-doom-android.yml` -> `cdoom-nightly`) | |

## Gate status (skill references/04)
| Gate | Status | Label | Evidence |
|---|---|---|---|
| G0 IR valid | pass: 4 modules `llvm-as-14` + `clang-14 -fPIC` (`-O0` & `-O1`), 26/26 PIC jump tables (`jt_check`), 0 L25 (`fix_idiv_sext`), 0 estack imbalances (`check_estack.py`: 1432 OK, 25 noreturn/trap, 0 fail) | built | DEVLOG 2026-11-30 |
| G1 Link clean + dup_defs | pass: 0 undefined, PIE, no TEXTREL, no ABS dynsyms (A2), no leaked runtime syms (R3), `check_dup_defs.py` 0 duplicates (1457 IR defines, 2204 linked strong globals; no `--allow-multiple-definition`) | linked | DEVLOG 2026-11-30 |
| G2 Reaches lifted main | pass (11/11 runtime unit/e2e tests PASS) | executed (qemu-user & native ARM64 Linux) | DEVLOG 2026-11-30 |
| G3 `-version` / no-IWAD text identical | 4/4 PASS | functionally tested (differential, native ARM64 Linux) | build/sweep2 (-O0), build/sweep3_o1 (-O1) |
| G4 Startup log differential | 4/4 PASS | functionally tested (differential, native ARM64 Linux) | build/sweep2 (-O0), build/sweep3_o1 (-O1) |
| G5 Output files (config, subst, recorded demo) | **6/6 PASS** (`g5_config_fd2`, `g5_record_fd2`, `g5_substmidi_fd1/2`, `g5_subst_fd1/2`: OPL mixer callback runs lifted on the SDL audio thread under the lock) | functionally tested (differential, native ARM64 Linux) | build/sweep4_gil |
| G6 Demo gametics, savegames, statdump, scripted demos, sync | 25/25 PASS (8 built-in demos, 8 multi-tic per-demo sync saves, 4 savegame + overrun, 2 DM statdumps, 3 scripted demos); plus 304 leaf functions (60,800 vectors) + 42 priority functions (12,600 vectors) 0 semantic FAILs via `fuzz_fn.py` | functionally tested (differential, native ARM64 Linux) | build/sweep2 (-O0), build/sweep3_o1 (-O1), build/fuzz/ |
| GF Frame checksums (`LD_PRELOAD` `framehash_shim.c`) | 2/2 PASS (`gf_frames_fd1_3`: 6,081/6,081 bit-identical; `gf_frames_fd2_1`: 2,701/2,703 bit-identical, 2 in native A5 allowlist) | functionally tested (differential, native ARM64 Linux) | build/sweep2 (-O0), build/sweep3_o1 (-O1) |
| G7 Android headless (emulated bionic) | **3/3 PASS**: g3_version, g4_startup_fd2, g6_sync_fd2_1 strict compare under qemu-aarch64 + real Android 14 bionic root (incl. i18n APEX); APK published (`cdoom-nightly`) | functionally tested (emulated bionic, CI) | CI run 46636929796 (e08f314); DEVLOG 2026-12-01 |
| G8 Device headless | **PASS** on the S23: `-version` rc=0 ("Chocolate Doom 3.1.1"); DEMO1 timedemo rc=255, 2664 gametics (same tic count as Linux), 32.97 fps; ART-process window probe at `B` OK | device-run | owner gate log 2026-12-01; DEVLOG 2026-12-01 |
| G9 Device interactive | **partial PASS**: in-app `.so` + `SDLActivity` shows the game and plays at a playable speed on the S23 (owner's report 2026-12-03); touch controls poor (touch = mouse, game needs keys); audio off | device-run | DEVLOG 2026-12-03 |
| In-app `.so` (Phase 6) | **PASS on native ARM64 Linux**: `scripts/test_inapp_so.sh` builds the APK's shared object, dlopens it from a non-main thread in a hosted process (3 spinner threads), image mapped at B, `-version` rc=0, DEMO1 `-timedemo` rc=255 with 2664 gametics; only `SDL_main` exported | functionally tested (host glibc, not Android) | DEVLOG 2026-12-03 |
| G10 Benchmark (`-timedemo`) | native x86 baseline: 608-731 fps (ORACLE.md); lifted ARM64 Linux: 317-318 fps on `g6_demo_fd2_1` (2664 tics, Neoverse-N1, current build/ir objects; DEVLOG 2026-11-30 lock entry). CORRECTION: earlier -O0/-O1 numbers were claimed here but never recorded in DEVLOG; S23 device not yet benchmarked | benchmarked (native ARM64 Linux, not S23) | DEVLOG 2026-11-30 |

## Deliberate deviations
- `ioperm` returns `-1/EPERM` (triggers SDL OPL fallback cleanly); `in al,dx` returns `0xff`, `out dx,al` no-op (hardware port I/O).
- `system()` refused (`-1/ENOSYS`, `system(NULL) -> 0`).
- `SDL_CreateThread`, `Mix_RegisterEffect`, `Mix_HookMusic`: x86 callbacks wrapped in native trampolines that enter lifted code under the lifted-code lock (`src/gil.c`, R13). `RECOMP_NO_THREADS=1` restores the old refusal.
- On `#ifdef __BIONIC__`, `SDL_GetPrefPath` uses POSIX `XDG_DATA_HOME`/`HOME` fallback so standalone exec'd PIE runs without a JVM.

## Open items
- G8 PASS on the S23 (ver rc=0, DEMO1 rc=255 at 32.97 fps, probe at `B` OK). Next: install the new APK (release
  `cdoom-nightly`, once the Phase 6 CI run is green), tap **In-app probe** (lifted .so inside the ART process), then
  **In-app video** (SDLActivity + real video + touch).
- Phase 6 Android interactive display + touch input (either in-app SDL2 `.so` if the S23 ART window probe at `B` succeeds, or OpenTTD-style frame shm + input FIFO).
- Audio / OPL music (requires per-thread `__thread` register bank, skill 08 option c).
