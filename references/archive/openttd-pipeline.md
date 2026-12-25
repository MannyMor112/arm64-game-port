# Archive: earlier pipelines (OpenTTD to Warzone 2100)

**Not needed for a new port.** Most scripts named here live only in the private experiment repository; the ones that survived are in `kit/`
(some renamed). Kept because `runs/` and `references/bugs/` mention them.

## OpenTTD pass order (reconstructed from the DEVLOG; verify each script header before running)
Upstream (per chunk, from decoder IR):
1. `relift_decoder.py` -> `chunkNN.dec.ll`
2. `pass_merge.py` (Pass M): merge decoder-split pieces back into the parent; fix direct-jmp-as-ret.
3. `inject_passes.py` Pass A (stack discipline: RA push at 296,496 direct calls, 106,410 `ret undef` -> pop + `ret @rax`)
   and Pass B (indirect calls: 16,748/16,752 sites, operand parser for reg/[base+disp]/[base+idx*s+disp]/[rip+disp]).
   Injected code goes **before** the block terminator; body scans stop at the next label.
4. Gaps: `find_gaps.py` (644 real decoder-unreachable regions, 4,079 instructions; the rest is padding),
   `relift_gaps.py`, Pass A/B on the gaps, `splice_gaps2.py` (instruction-granular splice). Non-gap chunks:
   copy passB -> passC0.
5. `pass_c.py` (Pass C + D): indirect jumps -> `switch` over parsed table targets plus in-function labels, resolver
   tail for unknown targets (4,849 sites; 458 absolute tables parsed from `.rodata`); mid-block split for unlabeled
   targets; orphan targets -> `musttail call @unknown_<addr>`; cross-chunk direct calls renamed to real symbols
   (18,656). **Only absolute tables are parsed; PIC (int32-relative) tables fall to the interpreter** (06, L12).
6. `pass_d.py`, `pass_d2.py`: void store-form SIMD intrinsics -> direct stores through the real address
   (26,117 + 22,728 sites).
7. `pass_e.py` (movaps store truncation; regex must match bare and `__vN` names), then `pass_e2_xmmwb.py`,
   `pass_e3_memst.py`, `pass_e4_movapsmem.py` (stale-SSA write-backs; ~270 k stores).
8. `canon_intrinsics.py <globs>` (run to fixpoint; it takes glob args, bare run is a no-op), `fix_decls.py`,
   `fix_dupdecls.py` (llvm-as 14 rejects duplicate declares and declare+define of one name).
9. `pass_thunks.py` (Pass T v2: materialize resolver-table piece functions as self-contained thunks with simulated
   entry pushes; unmodeled patterns -> loud stub).
10. `pass_tls.py` (fs/gs address spaces -> TLS arena).
11. `fix_mcalls.py` (recovered blocks lacked the caller-side RA push; 48,635 sites).
12. `fix_f80.py`, `fix_f80_i80.py` (aarch64 cannot select x86_fp80: arithmetic -> `__x86_f80_*` helpers, storage -> i80;
    `llvm.fabs.f80` -> `and i80` clearing bit 79).
13. `pass_f.py` (every `inttoptr ... to i64 ()*` call target -> `__ij_resolve`; 18,200 sites). Must be last among
    passes that can emit indirect calls.
14. `fix_jcc.py` (dropped conditional branches in recovered blocks, 1,487 sites; clones cross-define targets).
15. `fix_jmp.py` + `fix_badbr.py` (canonical-ret blocks whose original is a local `jmp`; 11,597 candidates).
16. `fix_store_addr.py` (**exactly once**, not idempotent), `fix_movq_store2.py` (expect "v1-lines-reverted=0").
17. `fix_regbank.py` (register globals -> external; idempotent).
18. `survey_xjmp.py` -> `fix_xjmp2.py` (cross-function jmp caps -> `__x86_interp(target)`; slot-safe v3).
    Manifest format differs between `fix_jmp` and `fix_xjmp2` (hand-convert or fix the scripts).
19. `fix_unnamed_blocks.py` only on files that fail `llvm-as` with "instruction expected to be numbered".

Later class fixes (applied to the post-chain IR; add them to the chain for the next game):
`fix_stub_forward.py` + `apply_stub_forward.sh` (ret-only gap stubs shadowing real functions), `fix_ijt_jmp_interp.py`,
`find_shadow_labels.py --fix` + `apply_shadow_fix.sh`, `fix_tailjmp_push.py` + `apply_tailjmp_fix.sh`, `fix_jcc_tail.py`,
the ijt raw-indirect-call rewrite (Addendum 26b), `fix_unresolved2interp.py`, `fix_ijt_epilogue_jmp.py`,
`fix_movsx32.py`, `find_dropped_jcc.py` / `fix_dropped_jcc.py` / `inline_jt_fragments.py`, `force_interp.py`,
`fix_dup_<vma>.py` after `dup_defs.py`.

Trampolines / ijt (jump-table targets that are not function starts):
`gen_ijt.py <chunk ids>` to fixpoint (2,300-2,828 `unknown_<addr>` trampolines; Pass A/B/C-lite inside), then
`fix_f80*`, `fix_ijt_decls.py` (only chunks that have an ijt file), `dedupe_ijt.py`, `canon_intrinsics.py`.

Generated runtime tables:
`gen_resolver.py` -> `src/ijt_table.S` (~79 k `{vma, fp}` pairs; add renamed `_start`/`main` via
`analysis/extra-resolver.txt`), `gen_plt_adapters.py` -> `src/plt_adapters.S` (one adapter per PLT stub, 521),
`gen_relocs.py` -> `src/relocs_gen.c` (GOT/data fixups; COPY entries carry st_size), `gen_image.py` ->
`data-image.bin` (all SHF_ALLOC non-exec sections; OpenTTD base 0x188f000, 40.3 MB),
`gen_intrinsics.py` -> `src/intrinsics.ll` + `src/intrinsics_thunks.c` (892 `__asm_*` symbols over 312 hand-written
`impl_*` in `src/intrinsics_rt.c`), `fix_globals.sh` -> `src/globals.ll`.


## Scripts inventory (reference implementation in the PortingExperiment repo)

Portability column: **G** = generic (arguments only); **P** = generic logic but paths fixed to `build/openttd/`,
`analysis/` or `/tmp/<name>` intermediates (change the path constants or add arguments); **H** = hard-coded OpenTTD
values (text range 0x6d90c0..0x188ef44, PLT 0x6d7000, image base 0x188f000, specific VMAs or register-global
addresses): edit before reuse. Making every P/H script take a project config is the top improvement item (IMPROVING.md).

Text range / layout constants that recur: `.text` 0x6d90c0-0x188ef44, PLT at 0x6d7000 (521 stubs), x86 image window
0x400000-0x3f0e168, data image base 0x188f000, ARM text at 0x40000000, text image = file bytes [0, 0x148f000).

### Stage A / analysis
| Script | Purpose | Port. |
|---|---|---|
| `stage_a_analyze.py`, `analyze_elf.py` | machine-readable ELF report | G |
| `instr_coverage.py` | instruction coverage vs lifted IR | G |
| `find_gaps.py` | decoder-unreachable regions per function | P |
| `survey_xjmp.py` | cross-function jmp sites inventory | H |
| `find_dropped_jcc.py` | jcc in disassembly without `br i1` in IR | G (needs disasm file) |
| `find_shadow_labels.py` | ret-only placeholder labels shadowing real code | G |
| `dup_defs.py` | functions defined more than once with different bodies | G |

### Lift
| Script | Purpose | Port. |
|---|---|---|
| `lift_chunks.py` (`plan`/`emit`/`lift`), `trim_config.py`, `check_chunk.py` | chunked RetDec raw-mode lift + coverage check | H |
| `src/mini_lifter.cpp`, `relift_decoder.py` | decoder-only relift | P |
| `relift_gaps.py`, `splice_gaps2.py` | gap regions relift + splice | P |
| `pass_merge.py`, `merge_rewrite.py` | merge pieces, resolve `@unknown_<hex>` | P / H |

### IR passes (order in 02)
| Script | Class fixed (06) | Port. |
|---|---|---|
| `inject_passes.py` (A, B) | L1 | P |
| `pass_c.py` | indirect jmp dispatch, cross-chunk names | H |
| `pass_d.py`, `pass_d2.py` | L7 | P |
| `pass_e.py`, `pass_e2_xmmwb.py`, `pass_e3_memst.py`, `pass_e4_movapsmem.py`, `fix_movaps_passe.py` | L8, L9 | P |
| `canon_intrinsics.py`, `fix_decls.py`, `fix_dupdecls.py`, `fix_ijt_decls.py`, `dedupe_ijt.py` | declaration hygiene | G / P |
| `pass_thunks.py` | piece thunks | P |
| `pass_tls.py` | L20 | G |
| `fix_mcalls.py` | L2 | P |
| `fix_f80.py`, `fix_f80_i80.py` | L19 | G |
| `pass_f.py` | L10 | P |
| `fix_jcc.py`, `fix_dropped_jcc.py`, `inline_jt_fragments.py` | L13 | G / P |
| `fix_jmp.py`, `fix_badbr.py`, `fix_ijt_epilogue_jmp.py`, `fix_ijt_jmp_interp.py` | L5 | H / P (epilogue script has the frame size and reg list of one function) |
| `fix_xjmp.py` (v1, do not use), `fix_xjmp2.py` | L5 cross-function -> interpreter | P |
| `fix_store_addr.py` (run once), `fix_movq_store.py` (v1, do not use), `fix_movq_store2.py` | L7 | P |
| `fix_regbank.py`, `fix_globals.sh` | L18 | P |
| `fix_unnamed_blocks.py`, `fix_renumber.py` (WIP, disproven models, do not use) | T4 | G |
| `fix_stub_forward.py`, `apply_stub_forward.sh` | L14 | P |
| `fix_tailjmp_push.py`, `apply_tailjmp_fix.sh` | L3 | P |
| `fix_jcc_tail.py` | L4 | G |
| `fix_unresolved2interp.py` | stubs -> interpreter | G |
| `fix_movsx32.py` | L17 | G |
| `fix_pic_jumptables.py` | L12 (written, not applied) | P |
| `force_interp.py` | L16, L23 mitigation (also edit `force_ranges` in `src/interp.c`) | G |
| `fix_dup_1417870.py` | one L21 instance | H |
| `apply_shadow_fix.sh` | L15 verify-then-write | P |
| `patch_ll.py`, `gen_globals.py`, `build_dfrotz.sh` | dfrotz pilot only (P-families) | H |

### Generators
| Script | Output | Port. |
|---|---|---|
| `gen_ijt.py` | ijt trampolines (fixpoint) | H |
| `gen_resolver.py` | `src/ijt_table.S` | P |
| `gen_plt_adapters.py` | `src/plt_adapters.S` | G |
| `gen_relocs.py` | `src/relocs_gen.c` | G |
| `gen_image.py` | `data-image.bin` + layout json | H (base) |
| `gen_intrinsics.py` | `src/intrinsics.ll`, `src/intrinsics_thunks.c` | P |

### Build / link / CI
| Script | Purpose | Port. |
|---|---|---|
| `compile_one.sh`, `compile_batch.sh`, `compile_passd.sh`, `compile_passe.sh` | resumable chunk compiles | P |
| `compile_split.sh`, `compile_chunk19.sh`, `compile_chunk19_e.sh` | llvm-split path for giant modules | P / H |
| `link.sh` | Linux reference link (layout!) | H |
| `rebuild_all.sh` | **stale**; predates ~15 passes; use 02 instead | H |
| `android-pic/ci_pic_build.sh` | Android PIC rebuild + link + TEXTREL gate | P |
| `parity_ci.sh`, `sav_cmp.py` | savegame parity gate | P (OpenTTD config/paths) |
| `sav_diff.py` | per-chunk savegame diff (not a gate: passes empty files) | G |
| `lpextract.py` | Android super-image partitions (bionic root) | G |

### Debug (`scripts/dbg/`)
All gdbstub clients hard-code register-global or breakpoint addresses from one link (H): regenerate with `nm -n`.
`bphits.py`, `bphits2.py`, `callret.py`, `bt.py`, `crashregs.py`, `crashstack.py`, `crashwalk.py`, `hangsample.py`,
`grow_trace.py`, `dd_iter.py`, `vf_balance.py`, `vf_balance2.py`, `r15_balance.py`; `pageheap.c` + `link_pageheap.sh`
(guard-page allocator, G); `sim_test_movq_punpck.c` (intrinsic unit test pattern, G).

### Runtime sources (`src/`, `android-pic/`, `android-diag/`)
`runtime.c` (image map, fixups, resolver, thread/mutex/once/atexit/qsort shims, INI save shim), `interp.c` +
`interp_nolift.h`, `import_ptrs.c` (import override table, input FIFO drain, profiler, watchdog, nanosleep shim),
`frame_dump.c`, `intrinsics_rt.c`, `intrinsics_thunks.c`, `intrinsics.ll`, `f80_rt.c`, `fpr_rt.ll`, `native_thunk.S`,
`plt_adapters.S`, `import_stubs.S`, `dyn_exports.S`, `dyn_aliases.S`, `dyn_copies.h`, `vtt_exports.cpp`, `globals.ll`,
`resolver_tramps.ll`, `ijt_table.S`, `relocs_gen.c`; Android: `0_early.c` (early markers + fatal handler),
`android_shims.c`, `glibc_shims.c`, `recomp_dlsym.c`, `ctype_glibc_compat.c`, `abort_stubs.c`, `compat.h`;
app: `recomp_loader.c`, `window_check.c`, `LogActivity.java`, `GameService.java`, `GameActivity.java`.
Most of the runtime is generic; OpenTTD-specific pieces: the INI save shim, `force_ranges`, the save-thread VMA, the
`interp_nolift.h` list, the text-image size.

### Generalized PIE reference scripts (`projects/chocolate-doom/scripts/`, v0.3-v0.4)
All scripts below import `cdconf.py` (`B`, `BIN`, `ANALYSIS`, `IRDIR`, `TEXT_LO/HI`, `PLT_LO/HI`) and are **G/P**
(no `/tmp` intermediates, no OpenTTD VMAs):
- **Driver & passes**: `lift_all.py` (single end-to-end driver, `--opt -O0/-O1`, `--compile-only`), `pass_plt.py`,
  `pass_merge.py` (merges 100% of decoder pieces + `.cold`), `pass_cfrepair.py`, `pass_ab.py`, `fix_tailjmp_push.py`,
  `pass_c.py`, `pass_d.py`, `fix_repstr.py` (L24), `pass_e.py`, `fix_movsx32.py` (L17/17b/17c), `pass_tls.py`,
  `pass_f.py`, `fix_shadow_labels.py`, `pass_jtlabels.py`, `pass_jt.py` + `jt_check.py` (L12), `fix_idiv_sext.py` (L25).
- **Static & differential gates**: `fix_detectors.py`, `check_estack.py` (L6), `check_dup_defs.py` (L21, IR & `.o`),
  `fuzz_fn.py` (function-level differential fuzzer vs original x86), `fuzz_negof_scan.py` (latent `neg` OF scan),
  `framehash_shim.c` + `framediff.py` (backend-independent `LD_PRELOAD` frame-hash oracle).
- **Runtime (`projects/chocolate-doom/src/`)**: `loader.c` (PIE + `MAP_FIXED_NOREPLACE` + `RELATIVE`/`COPY`/`GLOB_DAT`),
  `imports.c`, `resolver.c`, `interp.c`, `x86va.c` (R15 `va_list`), `shims.c` (R7 `stat`, `__assert_fail`, bionic
  `SDL_GetPrefPath`), `ctype_compat.c`, `debug.c`, `start.c`, `intrinsics_rt.c` + `intrinsics.ll`.
- **Runtime additions (v0.4)**: `gil.c` (lifted-code lock, R13), `start.c` `cd_exit()` (`_exit` in an app process, A13;
  bionic: `SDL_SetMainReady` A16, software renderer A18), `imports.c` (missing-import fatal lists every dlopen error).
- **Android (`projects/chocolate-doom/android/`)**: `build_android_pie.sh` (NDK PIE + `.so` + TEXTREL/ABS/R3/L21 gates;
  `.so` via `libchocolate-doom.map` exporting only `SDL_main`), `so_entry.c` (`SDL_main`), `recomp_loader.c` (ART-process
  `B` window probe + exec'd headless gate + in-app probe), `check_bionic_closure.py` (A19), Java: `LogActivity`,
  `GameService`, `InAppService` (`:inapp` probe), `InAppActivity extends SDLActivity` (video + touch), `Native` (log dup2).
- **Host tests**: `scripts/test_inapp_so.sh` + `inapp_dlopen_host.c` (G8b: the in-app `.so` on ARM64 Linux, atexit marker).
- **CI**: `.github/workflows/chocolate-doom-bionic-root.yml` (Android 14 root incl. i18n APEX, closure gate, 90-day
  artifact), `chocolate-doom-android.yml` (NDK build + gates, SDL dummy video driver patch, APK, G7, release
  `cdoom-nightly`, failure artifact `cdoom-g7-failure`; re-runs when a new root succeeds).

### Dwarf Fortress additions (v0.5, `projects/dwarf-fortress/`)
- **Analysis/lift**: `scripts/stage_a_df.py` (streaming Stage A, T12), `plan_chunks.py` (L26 union-find chunks),
  `lift_chunks.py` (`prep`, `run <ids|all> [--image X]`, resumable per chunk), `mini_lifter.cpp` (selected-range mode),
  `pass_chunkfix.py` (L27/L29), `canon_asm.py` (L28), `fix_f80_double.py` (L31), `cdconf.py` (per image/chunk via env).
- **Link**: `gen_link.py` (static ld.so for fixed bases, COPY/TLS/IMPV), `gen_plt_targets.py`, `gen_resolver.py`.
- **Runtime**: `src/loader.c` (4 windows, mincore fallback A21, heap-tagging off A23), `start.c` (init order, atexit),
  `gil.c` (+ TLS window swap), `x86raw.c`, `shims.c`, `fmod_sdl.c`, `df_io.c`, `bionic_shims.c` (A20/A22), `x87_rt.c`,
  `intrinsics_df.c`, `cpuid.ll`.
- **Run/Android**: `build_runtime.sh`, `run_worldgen.sh`, `run_game.sh`; `android/ndk_env.sh`, `build_sdl_android.sh`,
  `build_sdlx_android.sh`, `patch_sdl_nojvm.py`, `build_android.sh`, `build_apk.sh`, `run_bionic.sh`, `emulate_app.py`,
  `java/org/recomp/df/DFActivity.java`. Port.: P (per-image constants live in `cdconf.py` / `gen_link.py` ORDER).
- **v0.6 additions**: `gen_link.py` `PRE_HOOKS` (native pre-hook on a lifted PLT stub, R21) and `CD_TRACE_STUBS=sym,...`
  + `RECOMP_STUB_TRACE=1` (debug stub tracer in `src/debug.c`); `src/gil.c` ticket lock + `imports.c` keep-lock list
  (R19); `patch_sdl_nojvm.py` DF-NOJVM3 (A22); `emulate_app.py APK=<apk>` (always set it, T17); `build_apk.sh` fails on
  javac errors (T18); `RECOMP_INPUT_TRACE`, `RECOMP_RC_TRACE` (render-copy rate) in `df_io.c`.

### Warzone 2100 additions (v0.7, `projects/warzone2100/`; first 3D game)
- **Phase 0**: `fetch_target.sh` (Debian debs + hashes), `setup_x86_root.py` (bookworm x86 root from `Packages.xz`,
  absolute symlinks rewritten relative), `stage_a.py` (streaming Stage A for 3 images; `.plt.got` stride read from
  the binary, T22), `stage_a_3d_audit.py` (GL/EGL/Vulkan/SDL string census, `getProcAddress` names, `PROT_EXEC`
  JIT audit, per-library import counts). Port.: P (paths/images in `wzconf.py`).
- **3D seam generators** (G, reusable for any SDL2/GL game): `gen_sdl_dynapi.py` (`SDL_dynapi_procs.h` -> slot
  table + ABI class + keep-lock flags; `--procs` path argument, default = the Android SDL tree), `gen_gl_thunks.py`
  (Khronos `gl.xml`/`egl.xml` -> registry with GENERIC/STACK_MIX/CALLBACK classes and generated STACK_MIX wrappers).
  Runtime side: `src/sdl_dynapi.c` (`SDL_DYNAPI_entry`, custom wrappers, frame dump, dummy cursor, R22 unsetenv),
  `src/gl_thunks.c` (proc lookup, thunk slots, debug-callback trampoline).
- **Spike** (G pattern): `tests/spike/spike_tri.c`, `setup_spike_x86.py`, `build_spike.sh`, `test_spike_so.sh`,
  `android/build_spike_android.sh`, `build_spike_apk.sh` - a tiny static-SDL2 + GLES3 x86 binary through the whole chain.
- **Lift/passes**: `pass_ab.py` (+ L32 `strip_folded_indirect_calls`), `pass_eh.py` (R14 catch wrappers), `gen_intrinsics.py
  --canon` (one canonical intrinsic set across chunks of several images), `lift_split.py`, `lift_common.py`.
- **Runtime**: `src/eh.c` (exception frames, R14), `src/x86raw.c` (`_dl_find_object`, `dl_iterate_phdr`, varargs
  and by-value-struct imports), `src/shims.c` (pthread shadows R25, `__libc_single_threaded` R24), `src/wz_shims.c`
  (libpng/curl/sqlite/physfs callbacks, PHYSFS_init A27, OpenAL extension hiding, offline curl on bionic),
  `src/debug.c` (`cd_redirect_log`, chained in-app fatal handler A29), `src/loader.c` (`__environ` A28).
- **Oracle/bench/audio**: `oracle_verify_wz.sh` (g3_version, g3_help, g4_saveandquit DataHash + saves, g6_replay
  DataHash + end state; `BIN=`/`OUT=`/`TIMEOUT_SECS=`), `bench_replay.sh` (lifted/qemu/box64 wrappers; generic form:
  skill `scripts/bench_engines.sh`), `audio_check_wz.sh` (openal-soft wave backend -> skill `scripts/wav_level.py`),
  `tests/bench/curl_offline_x86.c` (x86 offline libcurl for emulators).
- **Android**: `android/build_android_libs.sh` (14 bionic C libs with gates: OpenSL linked A26, unversioned SONAMEs,
  import coverage over all runtime sources), `build_android.sh` (`.so`: dup-defs, TEXTREL, SHN_ABS, sole `SDL_main`
  export, closure), `build_apk.sh` (Gradle-less; stored assets + payload manifest; patched SDL Java; `check_jni.py`),
  `run_apk_bionic.sh` (APK-faithful G7 for an in-app `.so`: extract libs + assets, bionic-built dlopen harness,
  linker64), `wz_apk/` (LauncherActivity with unpack/config seed/exit-info, WZActivity, TouchLayer, LogActivity).

### Skill-level generic scripts (v0.7, `deliverables/pipeline-skill/scripts/`)
`check_bionic_closure.py`, `check_jni.py`, `check_so_symbols.py`, `wav_level.py`, `bench_engines.sh`, `deliver_private_release.sh`;
see `scripts/README.md`. Prefer these over copying a project's version.

### Unity Mono overlay (v0.11, run 7)
`kit/unity-mono/`: see its [README](../../kit/unity-mono/README.md) for every script and what is generic.

### Unity runtime swap (v0.12, run 8)
`kit/unity-swap/`: converters, OBB and APK builders, data checks, Java shell ([README](../../kit/unity-swap/README.md)). It replaces the `unity_*.py`, `dxbc2gles3.cpp` and
`validate_gles3.c` that v0.10 had in `scripts/`; those copies damaged data (U1, U12) or wrote an unusable shader layout (U8).
