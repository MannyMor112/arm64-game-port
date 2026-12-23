# kit/: the reference pipeline (snapshot of run 5, Alien Arena; SDL seam from run 4, Warzone 2100)

This is the whole working pipeline as it was used on the latest game. It is not a polished library. It is a
proven set of scripts and runtime sources that you **copy into a new project and adapt**. Files named after a game
(`aa*`, `wz*`) or listed as per-game below are the parts you replace. Everything else has been carried unchanged or
nearly unchanged across 3+ games.

Expected project layout (scripts resolve paths from their own location):
```
<project>/scripts  <project>/src  <project>/android   (copied from kit/)
<project>/originals/extracted/...   your game binary (never committed)
<project>/analysis  <project>/build  <project>/tools  (generated, never committed)
```

## Per-game (replace first)
| File | What to change |
|---|---|
| `scripts/aaconf.py` | project constants: image base(s), text/PLT ranges, entry, paths. `cdconf.py` re-exports per-chunk values from it. Rename and fix the imports in the scripts that use it |
| `scripts/fetch_target.sh`, `setup_x86_root.py` | where your binary and its x86 library root come from (Debian example), with hashes |
| `scripts/stage_a_wz.py`, `stage_a_3d_audit.py` | Stage A analysis (function map, indirect sites, jump tables, imports). Generic logic, game names in defaults |
| `scripts/build_aa.sh`, `run_client_*.sh`, `test_wz_so.sh` | Linux link and run harnesses |
| `src/aa_shims.c` | game-specific import shims (e.g. curl offline, jpeg source manager trampolines) |
| `src/aa_x11.c` | Xlib/XF86VidMode/GLX on SDL2. **Generic for raw-X11 games** except the window title and grab policy |
| `src/gl_thunks.c` | dlopen'd GL/AL virtual handles + thunk slots (generic). The `FIXES` shader-rewrite table and the `AA_VMA_*` hit-effect hook are per game |
| `src/x86ref/` | x86 reference harness (same X11 shim built for x86, LD_PRELOAD under qemu) |
| `android/*` | `so_entry.c`, `libalienarena.map`, `build_*.sh`, `aa_apk/` (manifest + Launcher/Game/Touch/Log activities): rename the package and library. The Launcher's unpack-on-first-run and the log/exit-info kit are generic |
| `seams/sdl2-dynapi/` | for games that **statically link SDL2**: route SDL's `SDL_DYNAMIC_API` table to native SDL (`gen_sdl_dynapi.py`, `sdl_dynapi.c`), WZ config and shims as the example |

## Generic pipeline (see references/02 and 03 for order and meaning)
- Lift: `plan_chunks.py` → `lift_chunks.py` (drives `mini_lifter` in selected-range mode per chunk, then the pass chain)
  → `lift_split.py`. Passes: `pass_chunkfix`, `pass_merge`, `pass_cfrepair`, `pass_ab`, `fix_tailjmp_push`, `pass_c`,
  `pass_d`, `fix_repstr`, `pass_e`, `pass_f`, `pass_jtlabels`, `pass_jt` (+ `jt_check.py`), `pass_tls`, `pass_eh`,
  `fix_movsx32`, `fix_idiv_sext`, `fix_f80_double`, `fix_shadow_labels`, `canon_asm`.
- Gates: `check_estack.py` (L6), `check_dup_defs.py` (L21), `fix_detectors.py`, `jt_check.py`.
- Generators: `gen_intrinsics.py`, `gen_resolver.py`, `gen_plt_targets.py`, `gen_link.py` (static "dynamic linker"
  for several lifted images), `gen_gl_thunks.py` (Khronos registry → x86-callable GL thunks).
- Runtime (`src/`): `loader.c` (maps images at base B), `resolver.c` + `native_thunk.S` (indirect transfers, x86 →
  AAPCS64 adapter), `interp.c` (x86 interpreter fallback), `start.c` (estack, `__libc_start_main`, TLS), `gil.c`
  (fair lifted-code lock), `x86va.c` (x86 va_list → native printf/scanf, R15), `x86raw.c` (raw-convention shims incl.
  setjmp/longjmp), `eh.c` (C++ exceptions), `x87_rt.c`, `intrinsics_*`, `bionic_shims.c` + `ctype_compat.c`
  (glibc-only imports on Android), `debug.c` (fatal handler with x86 state + estack dump).
- 3D: `build_gl4es.sh` + `gl4es_patch4.py` to `gl4es_patch11.py` (desktop GL 1.x/2.x on GLES2, with 11 bug fixes for real games; list in references/11 s10).
- Android: `run_apk_bionic.sh` (G7: run from the APK or `.aab`'s own files under a real Android bionic root),
  `check_bionic_closure.py`, `check_jni.py`.

## Google Play bundle
[`android-play/`](android-play/README.md) (run 5): Gradle project with an install-time asset pack, 16 KB libraries, bundle gates, source archive. Reference 17.

## Unity Mono overlay
[`unity-mono/`](unity-mono/README.md) (run 7): newer lock, Vulkan seam, native Mono bridge, extra lift fixers, touch camera and its gesture test. Copy it over `kit/`.
Its `gil.c` and the lift fixers are useful for other games too.

## Toolchain
`toolchain/`: `mini_lifter.cpp` (RetDec decoder only, selected-range mode), `setup_toolchain.sh` (Ubuntu x86-64 host:
LLVM 14, RetDec v5.0, qemu-user, Python deps), `setup_sysroot_arm64.sh`, `TOOLCHAIN.md` (versions and checks). For a
native ARM64 Linux host, install the same versions natively (see references/01).

Known debt (good first PRs): one project config read by every script instead of `aaconf.py`/`cdconf.py` imports;
docstrings still name the game they came from; `references/09` inventories the older OpenTTD scripts, not this kit.
