# 06. Bug-class catalog

Format: **ID. Name** - symptom / cause / detect / fix (script) / scale in OpenTTD. Check every L-class on a new
binary with its scanner **before** the first run; most cost a day to find by crash.
IDs are stable across skill versions: never renumber, only append.

## P. Pilot-only RetDec structured-output families (dfrotz; still useful as scanner ideas)
- **P-A. Value/address confusion**: `load(global)+1` lifted as `ptrtoint(global+1)`; pointer low bits used as the first
  character; small immediates (`cmp $0x403`) lifted as `ptrtoint(@global_var_403)`. Sweep: every sub-0x2000
  `@global_var_N` used as a value -> literal N (127 sites).
- **P-B. Short-circuit AND lifted as XNOR** (`icmp eq i1 %a, %b`): wrong only when both conditions are false. 28+ sites;
  audit every one against the disassembly.
- **P-C. Lost dereference**: a load from the register-save alloca (a byte of the pointer) instead of the pointee.
- **P-D. Cross-alloca stack arithmetic**: one flat x86 frame split into allocas that LLVM places independently.
- **P-E. Undersized buffer allocas**: element-0-only accesses made a 2-byte alloca for a 0x1a8-byte buffer.
- **P-F. Struct field via fake global**: `cwp->f` folded to `@global+off` (pointer deref dropped).
- Also: collapsed struct return (rax:edx -> rax only), dropped function arguments, dropped indirect handler calls.
Lesson: these families are why OpenTTD moved to decoder-level IR.

## L. Lifter / pass IR classes (decoder-level pipeline)
- **L1. Missing call/ret stack discipline**: decoder drops the call's RA push and the ret's pop; stack args off by 8.
  Fix: Pass A (`inject_passes.py`). 296 k calls / 106 k rets.
- **L2. Recovered blocks without RA push**: gap-spliced blocks call without pushing; callee pops anyway.
  Detect: `%m` SSA names + direct call without push. Fix `fix_mcalls.py` (48,635).
- **L3. Tail `jmp f` lifted as push/call/pop/ret**: callee's stack args shifted by 8 (lzma read the RA as `out_size`).
  Fix `fix_tailjmp_push.py` + `apply_tailjmp_fix.sh` (25,099 + 661 in chunk18/19).
- **L4. jcc to another function lifted as call + fall-through**: callee's ret returns, caller continues. Rewrite to
  `call T; ret`. `fix_jcc_tail.py` (~4,900).
- **L5. Local `jmp` dropped to a canonical `ret`** (shared epilogue skipped; frame leaks per call). `fix_jmp.py`
  (11,597 candidates; 7,575 real e9/eb), ijt variant `fix_ijt_epilogue_jmp.py`, `fix_ijt_jmp_interp.py`. Cross-function
  targets -> `fix_xjmp2.py` (interpreter).
- **L6. Mixed conventions at tail-jmp sites** (caller-side pop plus callee pop). Write a static estack-balance checker:
  per function every entry->ret path nets +8.
- **L7. Void SIMD store intrinsics get the loaded content instead of the address** (`__asm_store_*`, unprefixed
  `__asm_movhps.N`, `__asm_movq__g19_1`). Wild or lost stores. `pass_d.py`, `pass_d2.py`, `fix_store_addr.py`,
  `fix_movq_store2.py` (26,117 + 22,728 + 348 + 3,948). The movq helper's impl also never stored (fix the impl too).
- **L8. Stale SSA write-backs**: `store i128 <unrelated var>` after xmm ops, pointer stored as value.
  `pass_e2_xmmwb.py`, `pass_e3_memst.py`, `pass_e4_movapsmem.py` (~270 k).
- **L9. movaps/movups 16-byte store truncated to 64 bits** (`call i64 @__asm_movaps__v1` + `sext`). `pass_e.py`; the
  regex must also match the bare name (canon renames later). ~43 k sites.
- **L10. Raw indirect calls bypassing the resolver** (`inttoptr ... to i64 ()*` emitted by later passes or in ijt
  files). `pass_f.py` (18,200) + ijt rewrite (234). Rule: resolver rewrite is last, in every artifact.
- **L11. Indirect jmp with unknown target returning a raw VMA**: ARM jumps into x86 text. Resolver falls back to the
  interpreter for VMAs in x86 text.
- **L12. PIC (int32-relative) jump tables lifted with no cases**: only absolute tables were parsed. Solved in Chocolate
  Doom (`projects/chocolate-doom/scripts/pass_jt.py` + `jt_check.py`): 26/26 tables, 568/568 entries lifted to native
  LLVM `switch` (handles hoisted base, memory bound, byte index, case bias, holes; 866/866 vectors pass on x86 and aarch64).
- **L13. Dropped conditional branches** (flag computed, `br i1` missing): in spliced blocks (`fix_jcc.py`, 1,487) and in
  out-of-range jcc of jump-table fragments (`find_dropped_jcc.py`, `fix_dropped_jcc.py`, `inline_jt_fragments.py`;
  CleanUpRoadBits, 21 candidates).
- **L14. Ret-only gap stubs shadowing real functions** (`function_X` stub in one chunk, real body elsewhere). Silent
  no-op calls. `fix_stub_forward.py` (~700 of 807 stubs). Also the interpreter must not call them (`interp_nolift.h`).
- **L15. Shadow placeholder labels** `dec_label_pc_X: ret` while real code for X lives in another block.
  `find_shadow_labels.py --fix` (~1,100).
- **L16. Missing mid-function labels / interleaved fragments** pushing code into interpreter sessions;
  fix by `force_interp.py` + `force_ranges`. (regex `_M_dfs`, `GetRailFoundation`, `WindowDesc::SaveToConfig` + sort.)
- **L17. movsbl/movswl to a 32-bit destination sign-extended to 64 bits** (must zero the upper half).
  `fix_movsx32.py` (173 in one OpenTTD chunk; 324 in Chocolate Doom). Also **L17b** (`movd r32, xmm`, `cvttss2si`/`cvttsd2si`
  to r32, `pextrw` -> 62 sites in Chocolate Doom) and **L17c** (subregister `sext` -> 3 sites): all fixed by Chocolate
  Doom's `scripts/fix_movsx32.py`.
- **L18. Per-chunk private register banks** (`internal global` copies): cross-chunk state lost. `fix_regbank.py`.
- **L19. x87 `x86_fp80` unselectable on aarch64**: `fix_f80.py`, `fix_f80_i80.py`.
- **L20. fs/gs segment accesses compiled as absolute addresses 0/K**: `pass_tls.py`.
- **L21. Duplicate definitions with different bodies** (one is a broken fragment): first object wins.
  `dup_defs.py`; SDL_AtomicUnlock stub caused a spinlock self-deadlock that looked like a video hang.
- **L22. Lifted `main`/`_start` collide with crt / runtime**: objcopy rename + resolver entries.
- **L23. Lifted std::sort corrupts a vector** (duplicates/losses; not isolated). Detect by uniqueness check / output
  diffs; mitigate by force-interpreting the sort and its caller.
- **L24. `rep movs` leaves `rsi = final rdi`** (wrong source pointer after string copy). Detect/fix:
  `projects/chocolate-doom/scripts/fix_repstr.py` (4 sites in Chocolate Doom).
- **L25. `idiv` lifted with a zero-extended divisor** (`sdiv`/`srem` i128/i64 on `zext(divisor)` instead of `sext`):
  negative divisors become huge positive values, causing silent wrong results (e.g. `FixedDiv` returning 0 -> gameplay
  desync in every Doom demo, never triggered in OpenTTD parity). Detect/fix: `projects/chocolate-doom/scripts/fix_idiv_sext.py`
  (202 sdiv/srem sites in 52 functions = every signed division in Chocolate Doom). Always run in the canonical pass chain.
- *(Watch item, not yet hit)* **Lifted `neg` always clears OF** (x86 sets OF=1 iff operand is `INT_MIN`). Scan with
  `projects/chocolate-doom/scripts/fuzz_negof_scan.py` (117 `neg` in Chocolate Doom, 0 OF readers).

- **L26. Cold fragments far from their parents** (GCC `.text.unlikely`): 26,695 direct `jmp` into the middle of
  another FDE function in Dwarf Fortress, 26,166 of them > 2 MB away. Address-range chunks split 1,806 parent/cold
  pairs across modules. Detect: Stage A mid-function jump census. Fix: chunk by union-find over mid-function jmp/jcc
  (`projects/dwarf-fortress/scripts/plan_chunks.py`), cold member = no `endbr64` and never a direct call target; pass_merge takes the pairs
  from the plan.
- **L27. Selected-range decoding invents function pieces** that start mid-instruction (data/immediates decoded as
  code, calls to bogus addresses; 16 in one DF chunk) and turns out-of-selection targets into 1-block `ret undef`
  stub defines. Fix: `projects/dwarf-fortress/scripts/pass_chunkfix.py` drops unreferenced pieces (hard error if referenced) and turns
  stubs back into declares.
- **L28. Intrinsic name suffixes differ per module**: `.N`-suffixed asm intrinsics mean different signatures in
  different chunks (25 conflicts in DF). Fix: `projects/dwarf-fortress/scripts/canon_asm.py` renames every call/declare to a canonical
  `cdx.<base>.<sig>`; the intrinsic generator emits every form.
- **L29. 32-bit truncated call targets in images based above 4 GiB**: the decoder computes operand-size-prefixed call
  targets (TLS GD `data16 ... call __tls_get_addr@PLT`) in 32 bits -> `unknown_38240` instead of `0x2000038240`
  (99 in libg_src_lib.so, 9 in libstdc++). Fix: rebase in pass_chunkfix; compare PLT ranges against `B + PLT_LO`.
- **L30. Effective-address parser and scale-1 index**: capstone prints `[rdx + rax + 8]` without `*1`; the second
  register overwrote the base (1 site in DF, a call through a vtable-like array). Fix: parser in `pass_ab.py`;
  grep the disassembly for `[reg + reg` without `*` when porting the parser.
- **L31. x87 `f80` is not selectable on AArch64** (`Cannot select fp_to_sint f80`, 3 DF chunks). Fix:
  `projects/dwarf-fortress/scripts/fix_f80_double.py` + `src/x87_rt.c`: x87 values carried as double (deliberate precision deviation;
  record it).
- **L12b. Jump tables without a bound / with undecoded targets** (instance of L12 at scale; DF 2,571 tables): 96 have
  no `cmp/ja` (Stage A heuristic size; out-of-table -> interpreter at the real jmp target), 5 heuristic tables ran past
  the real table (truncate at the first bad target), 1 target was reachable only through the table and never decoded
  (-> interpreter case, `jt-undecoded.tsv`). Also `jmp reg` that the decoder constant-propagated into a direct call:
  drop the decoder guess, use the resolver tail.
- **L32. Decoder folds an indirect call into a direct call to a data address** (v0.7, WZ `gladLoadGL` /
  `gladLoadGLES2`): x86 loads a function pointer from `.bss` into `rax` and does `call *%rax`; RetDec propagated the
  load's *address* and emitted `call @unknown_<.bss VMA>()` - a call into data. Detect: direct calls whose target lies
  outside `.text` (`pass_ab.py` counts `B_weird_sites`). Fix: replace the call's target with `load i64, i64* @rax` and
  route it through the resolver (`projects/warzone2100/scripts/pass_ab.py strip_folded_indirect_calls`, keeps the
  anonymous SSA numbering). Scale: 2 sites in 8 chunks; both in GL loaders (every GL game has one).

- **L33. Piece that falls through, or jumps into another piece, lifted as `ret`** (run 7, Unity): the decoder ends a piece where the next begins and
  emits `ret` though the last x86 instruction just continues. The stack audit sees it only when the frame is unbalanced; a leaf is silently wrong.
  Same for `jmp imm` into the middle of a function and jcc whose branch was dropped (crypto asm). Detect/fix: `fix_fallthru.py` (13 fall-throughs, 24 jumps).
- **L34. A called function merged as a "cold fragment"** (run 7): "lowest address = cold" picked a function that others call. Fix in the planner:
  a candidate that is called, or has foreign jump sources, is not a fragment. Asm that is entered in the middle keeps its own define too.
- **L35. Jump table with a hoisted, copied or spilled base** (run 7; L12 family, about 150 of 1,500): not parsed, so the code ran in the interpreter
  from there on. Fix: `pass_jv.py`, a `switch` on the computed target over every table whose base the function takes. Bound each table by the next one.
- **L36. Functions without an FDE** (run 7): video codec, OpenSSL and crt asm in the gaps between FDEs. Symptom: undefined `function_X` at the first
  link. Fix: `add_gap_chunk.py` (direct call targets + relative code pointers in the gaps; 93 functions).
- **L37. Jump-table target that begins with `mov r32, same r32`** (run 7): a zero extension; the decoder drops it, no code is found at the target, the case
  runs in the interpreter (slow, not wrong). Fix: `fix_jtself.py` (15 cases).

## R. Runtime / ABI classes (Linux and Android)
- **R1. Callback imports receive x86 VMAs** (pthread_once, __cxa_atexit, qsort, signal, pthread_create). Marshal every
  callback-taking import; audit the import list up front.
- **R2. Adapter drift**: an adapter or shim that does not pop the caller's return slot leaks 8 bytes per call
  (also double-pop in a shim). Every native entry point from lifted code pops exactly once.
- **R3. Symbol interposition**: exported helper symbols captured by native libs. `.hidden` everything not needed.
  An in-app `.so` exported every runtime symbol (Chocolate Doom CI gate): link it with a version script
  `{ global: SDL_main; local: *; }` and gate that `SDL_main` is the only export.
- **R4. Dynamic-data identity**: image copies vs `.so` copies of the same data object (facet ids, stdout). Re-export
  (Linux), copy initial values pre-init, map the image before library init.
- **R5. Locale id / typeinfo identity across the boundary**: lazy ids diverge; typeinfo pointers differ. Canonical
  id by typeinfo name; translate typeinfo for `__dynamic_cast`.
- **R6. Copy relocations done wrong** (self-copy, RTLD_DEFAULT shadowing, local VTT symbols).
- **R7. Struct layout mismatch** glibc-x86 vs native: pthread objects (40/4/56 B vs 48/8/64), `stat` (x86-64 144 B with
  `st_mode` at +0x18 vs aarch64 128 B with `st_mode` at +0x10; shimmed in Chocolate Doom `src/shims.c`), `ofstream`
  (`ios_base` +0xf8 vs +0x100), `sigaction`. Audit every inlined std/libc type that crosses into native code.
- **R8. ABI constants**: O_* flags. (MAP_*, SA_*, SOCK_* verified identical.) Error codes of stubs for calls the
  target lacks: return what the target libc returns (aarch64 glibc `ioperm` -> ENOSYS). Chocolate Doom's stub returned
  EPERM and the game printed a 2-line "run as root" hint the reference did not have.
- **R9. Native code pointers reached through lifted indirect calls** need argument marshaling (`x86_native_thunk`);
  sret in rdi vs x8.
- **R10. Runtime intrinsic implementation bugs** (not the lifter): packed op macro zeroing lanes 1-3, shufps/shufpd
  immediate read from the data operand, cvtsi2ss width test on the wrong param, single-operand wrappers passing NULL
  (`sqrtsd/ss`, `cvt*`), x86 NaN sign/priority rules, `cvtt*2si` NaN/overflow must return `0x80000000...`, `rep movs`
  forward overlap via `memmove` (x86 replicates) and ignoring DF (35,649 failures found in the OpenTTD runtime when
  tested against real x86 in Chocolate Doom). Mandate differential tests against real x86 instructions (`tests/intrinsics/`).
- **R11. Image window collisions**: ARM segments inside the x86 window (zeroed own PLT), wrong CWD for images.
- **R12. Interpreter defects**: exit rule (entry-depth crossing), native-pointer branch without estack pop, calling
  ret-only stubs, missing opcodes (abort with pc + bytes, then add).
- **R13. Concurrency on global registers**: thread bodies or helper threads running lifted code corrupt rsp/rdi;
  run-to-run varying crashes. OpenTTD: worker bodies skipped (08). **Solved in Chocolate Doom** with a lifted-code lock
  (`projects/chocolate-doom/src/gil.c`, 08 option b): taken by whichever thread runs lifted code, released in the
  import thunk around every native call (arguments read first, results written after), per-thread estack and
  callee-saved x86 registers saved/restored; callbacks (`Mix_RegisterEffect`, `Mix_HookMusic`, `SDL_CreateThread`)
  wrapped in native trampolines that enter through it. OPL music callback ran on SDL's audio thread; 41/41 parity;
  no measurable cost. Precondition: no `lock`-prefixed instructions (all sync through imported calls). Also: a
  native-ABI shim runs with the lock released and must not read register globals.
- **R14. C++ exceptions** that lifted code must catch. **Solved in v0.7 (WZ, functionally tested):** wrap every
  lifted function that owns a catch clause (`pass_eh.py`: from the LSDA call-site tables of the game *and* the lifted
  libstdc++; cold fragments mapped to parents), let the lifted libgcc_s unwinder run over the x86 CFI of the image
  (needs real `_dl_find_object`/`dl_iterate_phdr` over the lifted images), hook its `uw_install_context` `jmp *%rcx`
  in the resolver, `longjmp` to the wrapper and resume the x86 landing pad in the interpreter on the saved stack
  (03 s5). WZ: 339 + 275 wrapped functions; 3 real throw/catch recoveries in G4 (`std::stoi`), oracle 4/4.
- **R15. x86-64 `va_list` and variadic ABI mismatch**: x86-64 `va_list` is a 24-byte `{gp_offset, fp_offset,
  overflow_arg_area, reg_save_area}` struct; AAPCS64 `va_list` is a 32-byte `{__stack, __gr_top, __vr_top, __gr_offs,
  __vr_offs}` struct, and variadic floats live in `xmm0-7` on x86. Format-driven translation from x86 `va_list` /
  register bank to AAPCS64 `va_list` (`projects/chocolate-doom/src/x86va.c`: `__vfprintf_chk`, `__vsnprintf_chk`,
  `__printf_chk`, `__fprintf_chk`, `__isoc99_sscanf`, `__isoc99_fscanf`).

- **R16. Headless input timing** (scripted SDL events): DF ignores the mouse until `SDL_WINDOWEVENT_ENTER` (a dummy
  window never gets one -> inject focus); press+release in one poll is shorter than the game's per-frame sampling
  (hold ~300 ms); KEYDOWN+KEYUP in one poll is dropped (defer key-up ~120 ms); pushed events do not update SDL's own
  mouse state (override `SDL_GetMouseState`). `projects/dwarf-fortress/src/df_io.c`.
- **R17. Config read from a per-user prefs directory**, not the cwd (DF: `$HOME/.local/share/Bay 12 Games/Dwarf
  Fortress/prefs/`): the oracle silently ran defaults ("parameter set not found"). Grep the game's log for "not found"
  / "default" lines and strace or SDL_GetPrefPath-trace the first run.
- **R18. Nondeterminism inside the x86 reference** (DF worldgen: 10 x86 runs, 10 different histories with all seeds
  pinned; thread timing). Measure the x86-vs-x86 band with >= 5 runs before judging the lifted build.

- **R19. Unfair lifted-code lock starves a thread** (DF, device-run symptom): the render thread and the simulation
  thread share the lock; with a plain mutex the thread that just released it re-took it almost every time, so the
  renderer got ~4 frames/s ("FPS 32 (4)") and a zoom key applied ~10 s late ("zoom does nothing"). Detect: count a
  per-frame import (SDL_RenderCopy/s) or the game's own FPS counter while the other thread is busy. Fix: FIFO ticket lock
  (fetch-add ticket, short spin, futex wait) + a keep-lock list of leaf imports that cannot block or call back
  (malloc/free/mem*/str*/math/clock/SDL_RenderCopy...) so the lock is not handed over thousands of times per frame
  (`projects/dwarf-fortress/src/gil.c`, `imports.c`). Result: ~22k -> ~145k RenderCopy/s, zoom in 75 ms.
- **R20. Runtime code clobbers errno between two lifted-visible libc calls**: the lock's futex syscall overwrote
  `ENOENT` from `stat()` before libstdc++ read it; `std::filesystem::status` threw, and C++ throws abort here. Rule:
  every runtime path that runs inside an import thunk (lock, tracing, shims) saves and restores errno.
- **R21. The game asks for data the release does not ship** (DF Classic: no FMOD banks; title/fortress themes requested
  through a call that never reaches the audio library, so the emulated library cannot see it). Detect: trace the game's
  own audio/asset entry points (DF: PLT stub trace `CD_TRACE_STUBS`, 09) and compare what is asked for with what is in
  the data. Fix as a listed deviation: emulate at the call that names the asset (native pre-hook on the PLT stub,
  `gen_link.py PRE_HOOKS`), or report the bank as loaded with no data. Missing files must fail like the real library
  (FMOD: `FMOD_ERR_FILE_NOTFOUND`), never crash (A22).
- **R22. A seam variable leaks into the native library** (v0.7, WZ): `SDL_DYNAMIC_API` set so the lifted static SDL
  loads our table was still in `environ` when the native libSDL2 initialised; it read it too and printed `SDL Dynamic
  API Failure!`. Fix: `unsetenv` the variable as soon as the lifted side has consumed it (end of `SDL_DYNAPI_entry`).
  General rule: any env/argv hook aimed at the x86 side must be removed before native code with the same reader runs.
- **R23. Multi-register FP returns** (v0.7, WZ): `_Complex double` (`cexp`) returns in d0+d1 on AArch64 and
  xmm0+xmm1 on x86-64; a thunk that copies only d0 -> xmm0 corrupts the imaginary part silently. Copy d0-d1 in `native_thunk.S`
  (HFA struct returns would need v0-v3; WZ had none); grep the import list for `_Complex` / struct-of-float returns.
- **R24. `__libc_single_threaded` stays 1** (v0.7, WZ): glibc clears this COPY-relocated byte on the first
  `pthread_create`; the lifted libstdc++ reads it to skip atomics in `shared_ptr` refcounts. A native
  `pthread_create` shim must clear the image's copy, or refcounts race once a second thread runs lifted code.
- **R25. glibc pthread objects embedded in x86 structs** (instance of R7 at scale, WZ): mutex/cond/rwlock/sem/attr
  live inside x86 objects with glibc sizes (mutex 40 B, cond 48 B, sem 32 B). Fix used: magic + canary header in the
  x86 bytes pointing to a heap-allocated native object (`projects/warzone2100/src/shims.c`), lazily created, so static
  initialisers (`PTHREAD_MUTEX_INITIALIZER` = zeros) work. Include `pthread_cond_clockwait` (libstdc++ 12 uses it).

- **R26. Livelock: lock kept across a polled cheap import** (run 7): a thread polls `clock_gettime` (keep-lock list) until another thread progresses, which
  never gets the lock. Black screen, one thread at 100 %. Fix: every 16th kept call yields if someone waits; x86 `pause` hands the lock over.
- **R27. Nice 19 on a loader thread = priority inversion** (run 7): with one lock the others wait for the slowest thread. Make `setpriority` a no-op.
- **R28. GC suspend signal against the lifted-code lock** (run 7): stop-the-world freezes a thread that owns the lock or the next ticket. Taking the lock before
  stopping deadlocks too (the engine stops the world itself). Fix: a thread with lock or ticket records the signal and raises it again after release.
- **R29. A runtime rebuilt natively with default options** (run 7, Boehm GC in Unity's Mono): thread-local allocation was on, each exiting thread was unregistered
  twice, SIGSEGV minutes later in a place that looked like heap corruption. Rule: configure options come from the vendor's build script, compared
  with the shipped binary. Test the runtime alone, without lifted code (reproduced in 2 s).
- **R30. Lock convoy on slow wake-ups** (run 7, device-run symptom; **corrects R19's strict FIFO**): about 1 M short native calls per second, each a hand-over to
  a sleeping thread; loading never finished on the phone, but did on Linux. Reproduce with an artificial 150 us wake-up delay. Fix: the lock may
  be retaken at once; a waiter that got nothing for 0.5 ms gets a guaranteed turn. Device: 22.7 M taken, 497 queued.
- **R31. Native function called through a pointer looked up on every call** (run 7): put native targets into the transfer cache as well.
- **R32. Oversized TLS swap at every lock change** (run 7): 2 KB copied twice per native call, the image needed 16 bytes. Size it from PT_TLS, check at start.
- **R33. Lock given up around calls of a few instructions** (run 7): GC write barrier 7,100 times per frame, all `vkCmd*`. Count lock takes per frame
  (18,600 here), then extend the keep list with calls that cannot block or call back.
- **R34. C# or C++ `bool` result read as int** (run 7): only the low byte is defined; inactive objects looked active. Mask it.
- **R35. Virtual `dlopen` handle, but `dlerror` still set** (run 5): the game treats a non-NULL `dlerror()` after a good `dlsym` as failure. Clear it on success.
- **R36. Data import resolved too early** (run 5): looking up native DATA symbols in preinit dlopened libstdc++ before libc was ready; crash in its init.
  Fix: in preinit use only libraries that are already loaded.
- **R37. `longjmp` from lifted code** (run 5, Quake's `Com_Error`): was fatal. Fix: wrap the callers of `_setjmp` with the exception frames (`pass_eh`), and let
  `longjmp` continue in the interpreter at the saved VMA. Test: provoke the game's recoverable error and compare with x86.

## A. Android / bionic classes (details in 07)
- **A1.** `RTLD_DEFAULT` resolver inside the exe finds the exe's own symbols -> use `RTLD_NEXT`.
- **A2.** `SHN_ABS` dynsyms get the load bias added by bionic -> `.hidden` (no ABS in `readelf --dyn-syms`).
- **A3.** x86 data slots touched before the image is mapped -> preinit order: map, fill, dlopen C++ runtime, fill again.
- **A4.** libstdc++ built without gthreads -> `condition_variable`/`thread` abort stubs.
- **A5.** x86 sigaction passed raw -> shim.
- **A6.** Exit-time static destructors crash under bionic -> `_exit(rc)` after main (`RECOMP_ATEXIT=1` to debug).
  Same rule inside an app process (A13).
- **A7.** Missing runtime assets (text-image.bin, NoSound/NoMusic sets, fonts) -> asset checklist.
- **A8.** bionic aborts on x86 `__dso_handle` in `__cxa_thread_atexit` -> no-op shim.
- **A9.** ART heap inside the x86 window in zygote-forked processes -> exec a fresh process. **Only for low image
  addresses** (OpenTTD's original VMAs `0x400000..`, ART heap `0x2000000-0x12000000` on the S23). A rebased image at
  `B = 0x2000000000` was free in the ART process on the S23 (Chocolate Doom probe), and the game ran in-app (07 s1).
- **A10.** `DT_TEXTREL` refused -> `-fPIC`, `-z text`, CI gate.
- **A11.** Native helper thread started from a constructor crashed init -> start helpers after the image is mapped.
- **A12.** Device-only crash with no log (Options menu, `NOT_REACHED` in gfx_layout) -> persistent logs + watchdog;
  still open.
- **A13.** libc `exit()` from the game inside an app process runs ART's and the framework's atexit handlers and static
  destructors on the game thread while their threads run -> SIGABRT (S23 `:inapp` probe, after `-version` printed).
  Fix: in the `.so`, the game's exit and main's return do `fflush(NULL); _exit(status)`. Gate: host harness registers
  its own atexit handler and fails if the game's exit runs it (`test_inapp_so.sh`; negative control fails as expected).
- **A14.** In an app process ART owns SIGSEGV/SIGBUS (implicit null checks fault on purpose): the `.so` build must not
  install the runtime's fatal signal handler; and an app's fd 1/2 are `/dev/null`: dup2 them to the persistent log
  before `SDL_main`, or the game's own error text is lost.
- **A15.** `.so` and `DT_PREINIT_ARRAY` (ignored by bionic dlopen): map the image in `constructor(101)`; run the x86
  init explicitly from `SDL_main`, not from constructors, so nothing reads the image before it is mapped.
- **A16.** Stock SDL2 on Android refuses `SDL_Init(VIDEO)` without `SDL_SetMainReady()` ("did you include
  SDL_main.h") when no Java glue called it (exec'd process): call it via dlsym at runtime init on bionic.
- **A17.** SDL2's Android build has no dummy video driver (`SDL_config_android.h`, `Android.mk`): an exec'd/headless
  process gets "dummy not available". Add `src/video/dummy/*.c` + `-DSDL_VIDEO_DRIVER_DUMMY=1` to SDL's Android.mk.
- **A18.** `SDL_CreateRenderer(-1)` with the dummy driver crashed in Android SDL (tries GLES first; null pc). Linux
  falls back to software. Set `SDL_RENDER_DRIVER=software` on bionic when the video driver is dummy.
- **A19.** Emulated Android root missing a library deep in the NEEDED closure (libSDL2 -> libandroid ->
  libharfbuzz_ng -> `libicu.so`, in the `com.android.i18n` APEX): dlopen of libSDL2 fails, every SDL import is
  "missing". Check the closure statically (`check_bionic_closure.py`) and extract every APEX it needs.

- **A20. Lifted GNU libstdc++ on bionic**: it reads glibc `__locale_struct` fields (`__ctype_b`, `__ctype_tolower/
  toupper`) from `locale_t`; bionic's `locale_t` is opaque. Fix: `__newlocale`/`__uselocale` return a static
  glibc-layout "C" locale, every `*_l` ignores the locale (`projects/dwarf-fortress/src/bionic_shims.c`). Also needed:
  `__ctype_*_loc`, `__errno_location`, `secure_getenv`, gettext, `__libc_single_threaded`.
- **A21. qemu-user ignores `MAP_FIXED_NOREPLACE`** (hint dropped, mapping lands elsewhere): map `MAP_FIXED` only after
  `mincore` proves every page of the window unmapped (`projects/dwarf-fortress/src/loader.c`).
- **A22. Android SDL in a process without a JVM** (exec'd model): `Android_JNI_SetupThread`, audio thread priority,
  `SDL_AndroidGetInternalStoragePath`, and relative `SDL_RWFromFile` paths (opened as APK assets via JNI) crash.
  Patch SDL (`projects/dwarf-fortress/android/patch_sdl_nojvm.py`) and make relative paths absolute.
  **Correction (v0.6, device crash in build 6):** that was not enough. `SDL_RWFromFile` falls back to the APK asset
  manager (JNI) for *every* file it cannot open on disk, absolute or relative, so any missing file crashed (DF Adventure
  mode streams 20+ Steam-only .ogg files Classic does not ship). Patch `Android_JNI_FileOpen` to fail when there is no
  JVM (DF-NOJVM3) and check `access()` before handing a path to SDL. Test: dlopen the APK's SDL_mixer under linker64
  and load a nonexistent file (must return NULL, not SIGSEGV).
- **A23. Heap pointer tagging** (Android 11+, top byte 0xb4): x86 code assumes canonical 48-bit pointers. Request
  `mallopt(M_BIONIC_SET_HEAP_TAGGING_LEVEL=-204, 0)` in preinit; it was not honoured under the emulated root (pointers
  stayed tagged, harmless so far) - watch on the device.
- **A24. `getenv` is dead in an executable's `.preinit_array` on bionic**: the linker runs it before libc.so's
  initialisers, so `environ` is unset (device: image loader fell back to a build-host default path). Read variables
  from the preinit function's `envp` argument; never bake a build-host path as a fallback on Android.

- **A25. On-screen buttons send key names SDL does not know**: "Less"/"Greater" -> `SDL_GetKeyFromName` = 0, the game
  got sym 0 and nothing happened (device). Use SDL's own names ("<", "Keypad 8", "Return") and log the resolved sym
  once per name (`RECOMP_INPUT_TRACE`). Check the game's bindings file for what each action is bound to (DF
  interface.txt: plain wheel = z-level, not zoom; adventure movement = Numpad 1-9 only).

- **A26. Silent audio backend in a cross-built sound library** (v0.7, WZ): openal-soft's CMake prints `Could NOT find
  OpenSL` and builds with the `Null` backend only; the APK would have been silent. Force the backend
  (`-DALSOFT_REQUIRE_OPENSL=ON` + explicit `OPENSL_*` paths from the NDK sysroot) and gate on
  `readelf -d libopenal.so | grep libOpenSLES.so` (`projects/warzone2100/android/build_android_libs.sh`).
- **A27. Library with an Android-only meaning for an argument** (v0.7, WZ): PhysFS >= 3.1 built for Android reads
  `PHYSFS_init(argv0)` as a `PHYSFS_AndroidInit*` {JNIEnv, Context}; the game passes the argv[0] string, so its bytes
  are dereferenced (fault address = ASCII "SDL_app", 0x7070615f4c4453). Shim to `PHYSFS_init(NULL)` on bionic. When a
  fault address decodes as text, look for a char* handed to an API that expects a struct. Find it with
  `RECOMP_CALLTRACE=1` (last import before the crash).
- **A28. glibc-only data aliases**: the binary imports `__environ` (COPY reloc); bionic exports only `environ` ->
  loader died "COPY reloc: native object not found". Map `__environ` -> `&environ` in `find_native_object`.

- **A29. In-app crash with no trace** (v0.7, WZ build 1 on the S23): stderr is /dev/null in an app and the runtime
  redirected it only in SDL_main; in-app mode installed no fatal handler. Redirect stderr to the log file in the first
  library constructor, install the fatal handler in-app too and *chain* to the previous handler (libsigchain gives
  ART first refusal, so this is safe), bracket `System.loadLibrary` with log lines, and have the launcher read
  `ApplicationExitInfo` (+ tombstone strings) for the game process. Ship all of this in device build 1, not build 2.

- **A30. Java `native` methods without an exported implementation** (v0.7, WZ build 2 on the S23): a `libSDL2.so`
  reused from an exec'd no-JVM build lacked hidapi, so `SDLActivity.onCreate` -> `HIDDeviceManager` threw
  `UnsatisfiedLinkError`. Emulated rigs never run the Java side. Gate every APK with `check_jni.py` (each `native`
  in the compiled Java -> `Java_<pkg>_<Class>_<method>` exported by some .so in `lib/`) and patch/allowlist knowingly.

- **A31. Phantom mouse on a touchscreen** (v0.7, WZ builds 3-6 on the S23; fixed in build 6, device-run): with no mouse, SDL's cursor stays at
  (0,0) and the game edge-scrolls to a map corner on its own (looked like "3D is black"). Park the cursor in the
  **centre** of the view at startup, on resume and after every gesture. **Correction (build 5):** parking it outside
  the window does not work for WZ - its `mouseInWindow` follows keyboard FOCUS_GAINED/LOST, not ENTER/LEAVE, so
  (-16,-16) is just another edge position. Read the game's own event handler before relying on an SDL event. Ask the
  owner *what moves* before debugging the renderer ("I saw the map, then the camera moved").

- **A32. Versioned soname in `dlopen`** (run 7, S23 build 2): `libvulkan.so.1` does not exist on Android, the engine exits with status 1 and no crash. Map such
  names in the dlopen shim and log every failed dlopen.
- **A33. An optional system library that is fatal when absent** (run 7): SDL built with udev only; without it all of `SDL_Init` fails, then a null video
  device. Provide a built-in stub that reports no devices.
- **A34. The window disappears while the game draws** (run 7, S23 build 3): acquire returns SURFACE_LOST, the engine goes on without a command buffer, SIGSEGV
  in the driver. Fix: wait while there is no window; acquire never fails (drop the frame); present reports OUT_OF_DATE. Test by destroying the window
  repeatedly, also while loading.
- **A35. Changed asset of the same size is not unpacked again** (run 7): the launcher compared sizes. Put a hash into the payload list for changed files.
- **A36. GL calls go to a context that is gone** (run 5): gl4es makes and destroys a probe context; SDL still believes its own is current and skips the bind.
  Fix: start gl4es after the SDL context exists, then force a real unbind and bind.
- **A37. Same import name, different ABI in bionic** (run 5): `__fread_chk` differs; `__fdelt_chk` is missing. Detect: list all imports against bionic's
  exports and compare every `_chk` prototype before the first emulated run.
- **A38. Object size -1 trips FORTIFY** (run 5, S23 build 1): glibc passes "unknown" as `(size_t)-1` to `__vsnprintf_chk`; forwarded as the buffer size, bionic aborts
  (`size > SSIZE_MAX`). Fix: clamp in the shim. Detect: scan for `mov $-1,%rdx` before `_chk` calls. The headless G7 case never reached it: add a client case.
- **A39. App package renamed, JNI names not** (run 5, first Play bundle): exports are `Java_<package>_...`. The first native call throws `UnsatisfiedLinkError`. Fix: a macro that
  exports for each package. Detect: `check_jni.py` on the libraries **inside the bundle**.
- **A40. Back key dead at target API 36** (run 5): Android 16 does not deliver `KEYCODE_BACK`. Fix: `OnBackInvokedCallback` (SDK 33+), send Esc from it (built; not yet device-run).
- **A41. Settings are lost although the menu "saves" them** (run 5): the game writes its config only on a clean quit; phone apps are swiped away. Fix: call the lifted
  save function on `SDL_APP_WILLENTERBACKGROUND`. Test: background event, `kill -9`, start again (functionally tested on Linux; not yet device-run).
- **A42. Desktop damage effect hides a phone screen** (run 5, S23 build 4): correct lifting, unusable result. A full-screen tint of alpha 0.2-0.6 starts again with every hit, and a blur
  goes with it. Fix: default the game's own option to off, and make the option cover the whole effect; "on" keeps the original look. Pass defaults only when the saved config lacks them.
  Functionally tested on Linux; not yet device-run.
- **A43. Game is silent because stdout is not a terminal** (run 5): `isatty` false turns its console off. Report a TTY while the runtime log is active.
- **A44. Android `.so` links with an undefined runtime object, bionic refuses `dlopen`** (run 9, Hamsterball v1.0 build 1): the shared link succeeded and host tests passed, but the Android build omitted the object defining the hidden `thread_local` x87/register bank (`fptop`, `st0..st7`, `fpu_cw`, `fpu_sw`). bionic reported `dlopen failed: cannot locate symbol "fptop" referenced by libgame.so`. `-shared` allows undefined symbols unless told otherwise, and `-Bsymbolic` hides the problem on glibc. Detect: link every Android `.so` with `-Wl,--no-undefined`, and run `scripts/check_so_symbols.py --root <bionic-root> <signed.apk>` (checks the packaged, stripped libs, including TLS symbols, against their DT_NEEDED closure). Do this before the first device install (G1/GS).
- **A45. Sensor callback overwrites the same key-state array as the menu pad** (run 9, Hamsterball v1.1): the ~83 Hz `nativeTilt` callback rewrote `w32_key_override[UP/DOWN/LEFT/RIGHT]`; resting tilt held LEFT, and every pad arrow press was cleared by the next sensor event before the game's 20-50 ms poll. Only LEFT appeared to work. Fix: separate `motion[256]` and `held[256]` banks (touch/tap/physical/scripted keys in `held`), merged with OR in the DirectInput poll; clear each bank only by its own source and clear held keys on pause/focus loss. Template/test: `templates/android-input/KeyState.java`, `InputContractTest.java`. (A46-A49 are the remaining v1.1-v1.3 device rounds.)
- **A46. Overlay hit-test uses window coordinates against view-local rects** (run 9, Hamsterball v1.1): `Activity.dispatchTouchEvent` compared `ev.getX()/getY()` with rects drawn by a non-clickable overlay `View`; with a landscape display cutout/window inset, touches missed or mapped to another button ("OK does nothing, only left works"). Fix: make the overlay a normal clickable `View` that handles `onTouchEvent` in its own local coordinates (the same coordinate space as `onDraw`), or use child button views; never duplicate rect math in `Activity` with raw/window coords. Log layout size/density and every down/up with x, y and hit result.
- **A47. Motion baseline captured once at launch, never at mode entry or rotation** (run 9, Hamsterball v1.2): calibration averaged the first ~150 ms after app start while the phone was in the launcher/rotating pose; when the race began in the landscape playing grip, the stale zero made resting tilt saturate LEFT+DOWN permanently. Fix: calibrate only during gameplay, reset and average ~16 samples (~200 ms) of the actual hold pose when gameplay starts, discard calibration on any display-rotation change and on resume, output zero during calibration, and mute motion output while menus are shown (menus use the pad only). Log the zero offsets. Template/test: `templates/android-input/TiltInput.java`.
- **A48. Touch releases shorter than a game poll / not cleared on pause** (run 9, Hamsterball v1.0): a quick tap could fall between two 20-50 ms input polls and be lost; a release scheduled on a background callback must not outlive the Activity. Fix: latch releases for at least 100-160 ms (longer than one worst-case frame), cancel a pending release on re-press, and clear all held keys and sensor registration in `onPause` (re-register and recalibrate in `onResume`). Keep a key-down state until at least one poll reads it.
- **A49. Input is not observable in the device log** (run 9, Hamsterball v1.0-v1.2): without per-event lines, "button dead" could be touch not delivered, hit rect wrong, key overwritten by sensor, or game not polling. Ship compact transition logs from the first interactive build: `pad layout WxH density=...`, `pad shown/hidden`, touch down/up with x/y/action/hit key, key down/up with DIK, calibration zero `dx0/dy0`, rotation reset. Do not log per-frame sensor samples; transitions are enough to separate the four failure layers from one owner log.

## T. Toolchain / process incidents (prevent, do not just fix)
- **T1.** Function-global SSA name mapping in a fixer corrupted 1,246 + 43,035 sites (rule: function-scoped).
- **T2.** Non-idempotent fixer run twice (stacked clones, truncated calls).
- **T3.** In-place edit of gitignored files, then `git checkout` "restore" (no-op) -> corrupted corpus; regenerate.
- **T4.** Unnamed basic blocks after terminators shift slot numbering ("instruction expected to be numbered").
- **T5.** Brace counting inside string literals mis-assigned functions.
- **T6.** Killed background jobs leave partial outputs (ld -r merged 15/16 parts; truncated files).
- **T7.** Stale symbol maps / stale DEVLOG facts (re-derive after each link).
- **T8.** CI artifact storage quota blocked all uploads for 10+ hours; publish deliverables as release assets.
- **T9.** Stale rebuild script (predated ~15 passes); the chain must be documented in one place (02) and re-run.
- **T10.** CI configuration never parsed: an unquoted `: ` in a step name made the whole workflow invalid YAML, so it
  never ran and nothing reported it. Parse every workflow (`yaml.safe_load`) before committing. Related: a CI poller
  that filtered runs by a hand-typed timestamp spun for 2 h; key pollers on the commit SHA.
- **T11.** Claimed-but-unrecorded results: status files said "measured, see DEVLOG" for numbers that were never written
  there. Every number in a status table needs the DEVLOG entry with the command.
- **T12. Stage A does not scale**: full-detail capstone objects for 6.59 M instructions + a quadratic uncovered-range
  pass ran 32 h at 5 GB RSS and starved everything else. Stream into compact arrays, decode detail on demand
  (`projects/dwarf-fortress/scripts/stage_a_df.py`: 2.4 min). Budget memory before any whole-binary step.
- **T13. pyelftools reports `STB_GNU_UNIQUE` as `STB_LOOS`**: 90 locale facet ids looked native in the static linker.
  Treat binding 10 as GLOBAL.
- **T14. `pkill -f <pattern>` matched the agent's own shell** (the pattern was in its command line). Kill by PID.
- **T15. The emulated test passed the same value as the baked-in default**, so a broken lookup still "passed"
  (DF A24). Emulated app runs must use the installed layout: extract the APK (libs + assets) and use only those paths.
- **T16. Hand patch outside the reproducible chain**: a one-site IR fix (DF L30 at 0x20b585c) was applied to an
  intermediate that was later deleted; the -O0 object had it, the kept final IR did not, and the first rebuild
  (-O1) crashed at that site. Every fix must be a script step in the chain (DF: `fix_ea_index.py`); a rebuild from the
  kept IR at a second -O level is a cheap check that nothing lives only in old objects.
- **T17. The emulated app test ran a stale binary**: `emulate_app.py` without `APK=` ran an old build output (-O0 from
  hours earlier); two runs "tested" the wrong build. The app emulation must run only what is inside the APK being
  delivered (extract it), and print the sha256 of the binary it runs.
- **T18. A build script swallowed a compiler error and shipped stale code**: `javac ... | grep -v ... || true` hid a
  compile error; the APK was packed from the previous classes. Never pipe a compiler into a filter without checking
  its own exit status; clear the output directory first; check the product contains the new code (a string grep).
- **T19. Only the tested mode was emulated**: the scripted path (title -> embark -> fortress) passed; the owner chose
  another top-level mode (Adventurer) and the game crashed on a code path no test had touched (A22 correction). Before
  each device build, enter every top-level mode/menu the game offers in the emulated app at least once.

- **T20. Wrong sample format in my own analysis** (v0.7, WZ): openal-soft's wave writer produced float32
  (WAVE_FORMAT_EXTENSIBLE); I parsed it as int16 and reported constant "noise" in the campaign audio. Read formats
  from headers (`deliverables/pipeline-skill/scripts/wav_level.py`), never from what the config was supposed to set.
- **T21. Comparison-tool rabbit hole** (v0.7, WZ): getting Box64 to run the x86 game for a speed comparison hit
  missing wrapped symbols (unbound lazy GOT -> jump to an unrebased PLT address), then SIGILL inside Box64's own
  generated code. Time-box third-party engines (1 h), record "no number", never estimate one. Unbound-GOT symptom:
  `RIP` = small PLT offset of the game (e.g. 0x8d056) -> that library's wrapper lacks a symbol; run the x86 library
  emulated (`BOX64_EMULATED_LIBS`).
- **T22. Stage A layout assumption copied from the previous game** (v0.7, WZ): `stage_a_df.py` assumed 16-byte
  `.plt.got` stubs; WZ (PIE, `-z now`) has 8-byte ones. Read every stride from the section headers / first stub bytes.
- **T23. Device frame rate stuck at 60: the phone's power saving mode, not the port** (v0.7, WZ build 6, device-run;
  cause found 2026-12-10): the owner saw 60 FPS after both the 120 Hz display-mode request and a launcher VSync toggle.
  With Samsung power saving off, the same build ran at a steady 120 FPS, also at 2x game speed with fast camera moves.
  Samsung power saving limits the panel to 60 Hz, and Android may override `preferredDisplayModeId` for battery or
  thermal reasons. Steady 120 = the 120 Hz vsync cap, so the VSync-off path is still unverified. Rules: (1) before
  debugging a frame cap, ask the owner to turn off power saving / adaptive-refresh limits and to report the panel
  setting; (2) log the display mode the system actually granted (`Display.getMode()` after the request, and the refresh
  rate on every change), not only the one requested; (3) a game setting toggled in a launcher must still kill the game
  process and have the game log the value it applied.

- **T24. LLVM through qemu on an ARM64 host** (run 7): one chunk took 2,273 s, similar chunks natively 475-501 s. Only the lifter has to be x86.
- **T25. Wrong picture from an old software renderer** (run 7): lit surfaces nearly black with Mesa 22 lavapipe, correct with Mesa 25, same binary. Without a
  reference frame, change the renderer version before suspecting lifted code.
- **T26. The emulated run skipped what failed on the phone** (run 7): `-nographics` never opened Vulkan. Run the graphics start-up under bionic too, up to
  "0 devices"; it reproduced A32 at once.
- **T27. Input tested with perfect gestures** (run 7, S23 build 7): all in-game checks passed, the owner's two-finger slide was read as a map move. With late, uneven,
  shaking fingers only 18.7 % were understood; 99.0 % after the fix. Test recognisers with thousands of untidy gestures, without the game (1 s).
- **T28. Own crash dumps packed into the APK** (run 7): the runtime wrote them into the game folder. Exclude them, and compare the APK with a file list.
- **T29. A gate named after the goal checked only what the tool had touched** (run 8): `G_TEX` promised "all stream ranges in bounds" but looked at textures only. 5,749 meshes
  in the same file pointed past its end through five builds (U12). A gate must enumerate the consumers of a file, not the products of the script.
- **T30. The log the owner copied held only system chatter** (run 8, S23): window-manager lines filled the buffer. Filter by tag, merge the saved log, put build, memory and
  game state on top. Open: video decoder tags (`CCodec`, `Codec2`) still crowd it.
- **T31. Compile-only shader gate** (run 8): 17,338 programs compiled on Mesa and none could be used by the player, because the container was wrong (U8). Compare with a file
  the engine's own tools wrote.
- **T32. First plausible cause shipped as the explanation** (run 8, build 5): dark stripes were blamed on precision (U10, a real defect) while most of the scene was garbage
  geometry (U12). When a rendering fault has a plausible cause, still draw the scene offline before you name it.
- **T33. Patch guard that never matches** (run 5): "already applied" looked for text the patch did not write; the patch was applied 4 times. Write a marker `recomp patch N`
  and test for that marker. Rebuild once from a fresh tarball before a release.
- **T34. The compiler is not the one you think** (run 5): an x86 clang earlier in `PATH` ran under emulation, and the native one was a link into another project that had been
  deleted. Links took minutes instead of 5 s. Check `file $(readlink -f $(which clang-14))` at session start; never depend on another project's `tools/`.
- **T35. A/B test of an option that a preset resets** (run 5): the command line set it, a config file set it back. Check the final value in the game's log before you conclude.
- **T36. Release text names another build** (run 5): the in-app source offer still said build 5 in bundle 6. Derive the number; grep the previous number before building.
- **T37. Input state machines tested only by hand on the phone** (run 9, Hamsterball, four device rounds for tilt/menu UX): v1.0 failed `dlopen`, v1.1 had sensor clearing held buttons / cutout coord mismatch / tilt in menus, v1.2 had stale launch-pose calibration. All of these are deterministic state-machine cases reproducible in milliseconds on the host. Before an interactive build, run `templates/android-input/InputContractTest.java` (or its equivalent for your input glue) with synthetic sensor/touch sequences: sensor callback during held button, gameplay entry in a different pose, rotation change, tap between polls, and a no-input race baseline. Render the pad and test its hit map in a host layout test / Robolectric-free coordinate test at 16:9, 20:9 and with a cutout inset. Label the result functionally tested (host); phone rounds then test only what a host cannot (panel behaviour, touch hardware, feel).

## W. Windows PE / i386 runtime classes (run 6b, Far Cry 3; companion to [14](14-windows-i386-runtime.md))
- **W1. Entry-block prologue clobber**: a guest loop named the function's first instruction as its header; at -O0
  the back-edge re-runs the AArch64 prologue (`str x30,[sp,#176]`), so the epilogue `ret`s to the last call's LR and
  the estack is popped dry (symptoms: `ebp` = an argument, a code address, or a huge value; `ret` into mid-function).
  Detect: watch the host LR-save slot or the guest `ebp`; a function whose first label is a branch target. Fix:
  separate entry block (`entry_sec_<hex>: br label %L_<hex>`) for every such function (lifter emits it).
- **W2. 3-operand `imul r, r/m, imm` lifted as `op0 * op1`**: table index becomes `ecx*ecx`; symptom is a write far
  outside the table (often into `.rsrc` or `.data`). Fix: operands `op1 * op2` when `len(ops)==3`.
- **W3. 8/16-bit flags computed at i32 sign**: `cmp al, x` / `setcc` on 8-bit operands used the i32 result sign for SF
  and "same sign" for OF. Compute SF/OF at the operation width.
- **W4. Host pointer stored in guest memory** (critical-section `this`, argv, handles): truncating a 64-bit host
  pointer to the guest's 4-byte field. On Android the truncated value (~0xa4xxxxxx) may look like a valid guest
  address; on glibc it is garbage. Fix: handle tables / guest allocations (`w32_guest_alloc`) for every value the
  guest keeps.
- **W5. Data-import misclassification**: "no `ff 15 <iat>` call site" used to mark an import as data; engines also call
  via `mov reg,[iat]; call reg`, so ~50 functions got zeroed cells and were called as code (resolver said "call to
  arena address"). Fix: whitelist CRT data symbols only; everything else gets a function stub.
- **W6. Unknown import bound with arity 0**: a stdcall Win32 import whose name has no shim entry cleans up 0 words;
  each call leaks its arguments and `esp` drifts (symptoms: locals read as pointers a few calls later). Fix: exact
  arity for every implemented shim; derive from call sites only as a fallback; keep the "MISSING import" log line.
- **W7. `GetSystemInfo` with wrong page size/granularity**: the engine's own allocator returns NULL and the caller
  dereferences it (`mov [eax],1` with eax=0). Give realistic values (PageSize 0x1000, Granularity 0x10000, 2 CPUs,
  Architecture 0) and a Win7-era `GetVersionEx`.
- **W8. Mid-function call targets left unlifted**: the engine calls addresses inside larger functions through thunk
  tables; unlifted targets returned 0 silently and crashed later. Fix: also mark imm32 values in `.text` as starts
  (124,545 fns vs 120,979 in run 6b) — the too-eager split is only a problem for W1 (fixed by the entry block rule).
- **W9. Null `fs_base` (SEH TE B)**: first `push fs:[0]` in `__tmainCRTStartup`/prologues faults. Build a TEB in the
  arena: `[0]=-1`, `[0x18]=self`; fold `fs:`/`gs:` operands to a base global in the lifter.
- **W10. Bionic `_errno()` and `-Ttext-segment`**: msvcrt shims must not call glibc-only `__errno_location` (own
  per-thread cell); NDK lld rejects `-Ttext-segment` (use PIE; the runtime must tolerate its own random high base).
- **W11. 12 parallel clang jobs on a 10 GB VM**: the link never runs; the box locks up. Bound the lifted-chunk build
  to 3 jobs (or `wait -n`).
- **W12. `WH_GETMESSAGE` hook unread / hook trace floods device log** (run 6, SS2): menu input arrived through a
  `SetWindowsHookExA(WH_GETMESSAGE)` callback; calling the hook unblocked menu->gameplay, but `SS2_QUIET=1` only
  suppressed `Win32 import ` lines, so `Win32 hook WH_GETMESSAGE` filled the 32 KB log tail and hid the first device
  `exit(2)` crash. Fix: suppress both `Win32 import ` and `Win32 hook ` under `SS2_QUIET=1`, flush `stderr` before
  every `exit(2)`, and display the final non-empty log line in the Activity status banner.
- **W13. `vs_1_x` `expp`/`logp` lowered as scalar `exp2`/`log2`** (run 6, SS2): in Shader Model 1.x, `expp` writes
  `(2^floor(x), x - floor(x), 2^x, 1)` and shaders use `.y` for trig range reduction; lowering it as scalar `exp2`
  blew up additive billboards to cover the screen in white. Fix: implement 4-component `expp1`/`logp1` for `vs_1_x`
  (scalar only in SM2+), verified with a per-draw capture (`SS2_GL_CAPTURE`) and an execution unit test.
- **W14. GLSL uniform block member name collision across stages** (run 6, SS2): declaring `uniform VC { vec4 c[256]; }`
  and `uniform PC { vec4 c[224]; }` in the same linked program fails to link because uniform block member names share
  program scope in GLSL ES 3.00. Fix: use distinct names (`vc[]` and `pc[]`).
- **W15. Guest heap / D3D9 buffer table exhaustion during level gameplay** (run 6, SS2 build 14): Greendale loaded to
  252–254 MB in guest heap and crashed `CreateVertexBuffer` (`IDirect3DDevice9!slot26` returning `false`) when a 1.42
  MB allocation pushed past the 256 MB heap (or 1,024-slot buffer table). Expanding the heap to `0x51000000+0x20000000`
  collided with `VirtualAlloc`'s `VM_BASE` (`0x60000000`, caught by `check-startup-components.sh`). Fix: map the heap
  at `0x32000000..0x50000000` (480 MB, clear of relocated DLLs, `THUNKS` at `0x50000000` and `VM_BASE` at `0x60000000`),
  bump `buffers[]` to 4,096, and log explicit allocation failures.
- **W16. Lifted `msvcr71.dll` x87 math edge-case abort** (run 6, SS2 build 15): gameplay hit `Unsupported lifted code
  at 0x7c343a5f` inside `msvcr71.dll!asin` when a domain/range check took an unmodelled x87 path. Fix: intercept all
  `msvcr71.dll` cdecl and `_CI*` math exports (`asin`, `acos`, `atan`, `atan2`, `sin`, `cos`, `tan`, `sinh`, `cosh`,
  `tanh`, `exp`, `fmod`, `log`, `log10`, `pow`, `sqrt`, `floor`, `ceil`) in `dispatch()` via native ARM64 `libm`.
- **W17. Dynamic VBO `glBufferSubData` stalls Adreno GPU pipeline** (run 6, SS2 build 15): device telemetry (`SS2_PERF=1`)
  showed `buf=10.5–14.4 ms/frame` for only 87–246 KB of VBO uploads because Adreno stalled waiting for in-flight draws
  reading the same VBO. Fix: forward D3D9 `Lock` flags; orphan full-buffer and `D3DLOCK_DISCARD` (`0x2000`) updates via
  `glBufferData(..., NULL, GL_STREAM_DRAW)`, and update `D3DLOCK_NOOVERWRITE` (`0x1000`) / dynamic sub-ranges with
  `glMapBufferRange(..., GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT)`.
- **W18. AAudio `AAUDIO_ERROR_DISCONNECTED` (-899) from an exec'd Android child process** (run 6, SS2 builds 14–15):
  `AAudioStream_requestStart` returned `-899` on Galaxy S23 even after falling back from `LOW_LATENCY` to `NONE`. Fix:
  create a private FIFO (`Os.mkfifo` in `getFilesDir()`), write non-blocking 44.1 kHz stereo s16 PCM from the child
  (`SS2_AUDIO_FIFO`, `SIGPIPE` ignored), and stream it into `MainActivity`'s `AudioTrack` (`USAGE_GAME`).
- **W19. Lifted IR shipped at `-O0` causes multi-minute level loads and low FPS** (run 6, SS2 build 13): compiling the
  15 lifted `.arm.ll` modules at `-O0` produced a 140 MB binary that took 187–222 s to load Greendale on Galaxy S23.
  Fix: compile lifted modules at `-O1` (parallelized with `wait -n` into a separate `obj-O1/` cache) and add a 16K
  direct-mapped cache in front of `find_lifted()`. Binary shrunk to 96 MB, load dropped to 69.3 s (3.2x faster), and
  `android/check_package.sh` remained byte-identical to `-O0`.
- **W20. Synchronous `glReadPixels` + CPU swizzle + Java `Bitmap.setPixels` stalls presentation** (run 6, SS2 build 13):
  reading back 1024×768 RGBA synchronously, swizzling to XRGB in C, and looping over 786,432 ints in Java before
  `Bitmap.setPixels` added heavy per-frame overhead. Fix: add `SS2_FRAME_PIPE=rgba` using double-buffered GLES 3 PBOs
  (`GL_PIXEL_PACK_BUFFER`) into `Bitmap.copyPixelsFromBuffer` with `setHasAlpha(false)` (Java side measured `0.49 ms`
  copy + `0.02 ms` UI draw on Galaxy S23), keeping `SS2_FRAME_PIPE=1` for deterministic frame diffs.
- **W21. Conditional fall-through into a lifted function start returned instead of tail-calling** (run 6b, Far Cry 3,
  b76): a conditional branch whose fall-through `nxt` was itself a discovered function start (so outside the current
  range) made the emitter `ret` from the current function; the caller's `pop ebp` then read the return address
  (`ebp = 0x896c6`) and the next deref faulted with `ecx = 0xfffffff8`. Fix: in `lift_pe.py` `finish_fall`, when the
  fall-through address is another function start, emit `musttail call @f_<nxt>()` + `ret` (not a bare `ret`);
  iterate discovery to a fixpoint (referenced `@f_<hex>` targets, up to 8 rounds; 152,035 fns lifted).
- **W22. Local taken branch dropped when fall-through ends the function range; retroactive label needs a terminator**
  (run 6b, Far Cry 3, b76): `jcc/loop` with a local taken target calls `finish_fall`; when the fall-through left the
  range `finish_fall` returned `"term"`, and the code returned `"term"` for the whole instruction, so the local
  target block was never emitted — 84 undefined `L_<addr>` labels across the chunks (`br label %L_5cbff` with no
  defining block). Separately, labelling an instruction already emitted mid-block (misaligned function start decoded
  into another block, e.g. 0x5cbfa -> 0x5cbff) must insert `br label %L_x` before `L_x:` or llvm-as fails
  ("expected instruction opcode"). Fix: return `[t]` when `finish_fall` returns `"term"` in both conditional and
  loop/jecxz paths; in `translate()` when `addr in seen` flush the pending `br` target by retroactively inserting
  `br label %L_x` (if previous line not a terminator) + `L_x:` and shifting `addr_line`; `pending_label` flushed in
  `body()`. Pilot-lift the offending addresses with `--only` and `llvm-as` before a full re-lift.
- **W23. PE discovery treated small immediates as RVAs -> false function starts and UNDEF wall** (run 6b, Far Cry 3,
  b78): `discover()`'s imm32 scan compared immediate values directly against code RVA ranges, but image pointers in
  FC3.dll are VAs (`base + RVA`); small constants like `mov eax,0x2020` / `xor eax,0x201f` became bogus starts that
  sliced real functions (`f_game_201f` = 1 byte, undecodable -> `w32_undef` then CRT abort). Fix: only accept
  immediate operands in `[base, base+image_size)` and normalize to `t = v - base` before `pe.is_code(t)`.
- **W23b. Stale chunk files survive a re-lift with fewer chunks** (run 6b, Far Cry 3, b79): after discovery shrank
  from 148k to 137k functions, old `build/ir/exe/c11.ll/.o` stayed on disk and the link failed with duplicate
  definitions (`f_exe_1738`, ...). Fix: `build32.sh` removes `$outdir/c*.ll` and `$outdir/c*.o` before lifting.
- **W24. Vtable/function-pointer targets missed by code-only discovery -> unlifted stub returns 0 and corrupts
  refcounts** (run 6b, Far Cry 3, b80): methods reached only through vtable slots (e.g. 0x10089352 in a `.rdata`
  vtable) were never function starts because no direct call/jmp/imm referenced them; `__ij_resolve` returned the
  unlifted stub (returns 0), and a later refcount helper stored through `ecx` (0 -> 0x4) and faulted at host 0x4.
  Fix: in `discover()` parse `.reloc` IMAGE_REL_BASED_HIGHLOW entries; any relocated dword whose stored value is a
  code VA (`pref_base <= v < pref_base + image_size`) is an address-taken code pointer (vtables, function-pointer
  tables, static initializers, inline switch tables) -> add `v - pref_base` as a start. FC3.dll 137,619 -> 220,029
  starts; farcry3.exe 33 -> 40. Re-lift after changing discovery: a mid-function or table-base start only adds
  unused lifted code, but missing indirect targets fail at runtime.

Run 9 (Hamsterball 3.6.B, PE32/i386, 1.4 MB, static MSVC CRT, relocations stripped, Direct3D 8): host
ARM64 reaches menus and the 3D Warm-Up Race; owner's ARM64 phone device-run (launches, renders the race, menus
and touch pad work from v1.2); v1.3 tilt-drift fix built. Details in [14](14-windows-i386-runtime.md) s14.6.
- **W25. Reloc-stripped PE32 discovery needs byte scans and MSVC EH/switch seeds** (run 9): with no `.reloc`,
  function-pointer tables/callbacks and some switch targets were not found; a missed callback reached the
  unlifted stub (returned 0, looked like an empty fread). Fix: scan every byte of every section for code-VA
  dwords, add the continuation after the MSVC `_setjmp` call site (`call <setjmp-thunk>`) as a lifted start,
  scan `jmp [reg*4+table]` switch tables, and recognize MSVC EH prologues (`push imm; push imm`) that static CRT
  callbacks hide behind. Iterate discovery to a fixpoint; Hamsterball converged at 5,926 functions, 0 unresolved.
- **W26. Static-CRT setjmp/longjmp must stay in guest state** (run 9): replacing `_setjmp` with a host `_setjmp`
  but returning into lifted code without restoring guest `ebp/ebx/edi/esi/esp/eax` breaks the continuation. Fix:
  key a host `setjmp` slot by guest frame pointer in each call-continuation start, and make the longjmp shim
  restore the guest register frame before jumping back to the saved continuation. Also emit guest return
  addresses as image VAs (`base + RVA`): static CRT prologues/SEH read their own return address.
- **W27. CPUID must preserve the EFLAGS ID bit** (run 9): lazy flag emulation cleared EFLAGS.ID across CPUID,
  selecting the MMX IDCT path in the static CRT's audio codec and overflowing the guest stack at `0x4b758c`
  (symptom: stack overflow after an otherwise successful OGG load). Keep an `id_flag` across flag pack/unpack and
  test CPUID with ID set/clear. Also implement SSE/SSE2/MMX/3DNow and 8/16/32-bit mul/div helpers before audio
  codecs run.
- **W28. Windows paths are case-insensitive, Android/Linux are case-sensitive** (run 9): the game requested
  `DATA\HS.CFG` while the extracted file is `Data/HS.CFG`, and backslashes differ. Resolve each path component
  case-insensitively (`ci_resolve()`) in the guest-to-host path shim; verify every shipped asset filename is
  reachable through the shim, not just that the file exists on disk.
- **W29. D3D8 fixed-function T&L is not the D3D9 shim** (run 9): D3D8 struct sizes, caps layout (`D3DCAPS8`
  `0xd4`), method vtables (239 slots, parse from the header) and fixed-function pipeline differ. Implement a
  dedicated D3D8 COM object + GLES3 backend: CPU fixed-function T&L/lighting, FVF stride table (`0x144` 2D
  XYZRHW|DIFFUSE|TEX1; `0x152` XYZ|NORMAL|DIFFUSE|TEX1; `0x112` XYZ|NORMAL|TEX1), A8R8G8B8/X8R8G8B8 BGRA->RGBA
  uploads, D3D8 texture-stage defaults (MODULATE, TEXTURE*DIFFUSE, WRAP, POINT, no mips), and `glCullFace` from
  `D3DRS_CULLMODE` with `glFrontFace(GL_CCW)`. Validate with a textured triangle and a 2D screen-space quad
  before the game's first 3D scene.
- **W30. DirectSound8 secondary buffers and BASS `.mo3`** (run 9): implement DirectSound as real COM device and
  secondary-buffer objects (Create/Duplicate/Lock/Unlock/Play/Stop/volume/pan/frequency/status/cursor; vtable slots
  checked from the SDK header), share PCM on duplicate buffers, and mix them in the Android SDL2 callback
  (44.1 kHz stereo S16). Verify with a host trace (Hamsterball: 61 primaries, 341 duplicates, `Play` reached at
  race start). A success-returning BASS stub leaves `.mo3` music silent: record it as a gap or decode/bundle a
  real MO3 path; do not report music as working without an audio-level check.
- **W31. Shutdown-only exit crash can be mistaken for gameplay input failure** (run 9): after v1.1 input fixes the
  log ended `signal 11 ... guest pc 0x427a44` in an `atexit` destructor (`0x4279f0`, deref `[esi+0x230]` with
  null) during process teardown; the game had reached all menus and the race. Record exit/teardown faults
  separately, install the fatal handler and use the `_exit(rc)` rule (A6/A13) when destructors are not needed,
  and ask the owner whether the crash happened while playing or when leaving.

## U. Unity runtime swap and asset conversion (run 8, Project Digimon Rumble Arena Remake; companion to [15](15-unity-games.md))
Device: Galaxy S23. Builds 1-5 found these; build 6 is device-run without them. Tools: [`kit/unity-swap/`](../kit/unity-swap/README.md).
- **U1. Lazy reader, truncated source**: `open(path, "wb")` before UnityPy had copied the unmodified objects wrote them as 0 bytes (`globalgamemanagers` 12.6 MB -> 5 KB);
  black screen. Detect: `audit_objects.py`, file size. Fix: serialise first, check, `os.replace`.
- **U2. Windows managed DLLs in an Android player**: engine modules and class library differ per platform. Fix: `unity_swap_managed.py`.
- **U3. OBB silently not mounted**: `unity_obb_guid` in the wrong place. It must be at the zip root and equal the APK's copy.
- **U4. OBB over 2 GiB**: the 32-bit zip reader seeks with a signed long. Fix: main + patch, `.splitN` for big assets.
- **U5. Serialized files keep the desktop platform id** (19 instead of 13): patch every file, not only the global one.
- **U6. Injected keys do nothing**: `KeyEvent` with source 0 is dropped by the native input code. Use `SOURCE_KEYBOARD` on the virtual keyboard.
- **U7. `Internal-ErrorShader.shader could not be loaded`, then SIGSEGV on the main thread**: `unity default resources` is looked up at the Data root and must be Unity's Android file.
- **U8. Valid GLSL in the wrong container**: separate vertex and fragment programs, stage count 2, wrong matrix and texture types. Crash or nothing drawn. Fix:
  `unity_shaders_gles3.py`; gate against Unity's own output (T31).
- **U9. Smeared, repeated or cropped UI after shrinking textures**: sprite rects are in texture pixels (7,104 sprites). Detect: `check_sprites.py`. Fix: `unity_scale_sprites.py`
  (rects, borders, offsets, uvTransform, pixels per unit).
- **U10. `mediump` from a source without precision**: 16-bit depth and position maths on phones, exact on desktop GPUs. Detect: grep the converted source. Fix: `highp`.
  The effect on the device was not isolated (T32).
- **U11. Reversed-Z leftovers**: D3D11 depth conventions in shadow cascades, fog and screen-space shadows. Fix: `depth_conventions()` in the converter.
- **U12. Scenery replaced by huge dark planes, characters fine**: the rebuilt `.resS` held only textures, but meshes and cubemaps stream from it too (5,749 of 6,996 meshes).
  Characters keep their data inline, which hid it. Detect: `check_streams.py`, `render_stage.py`. Fix: the converter keeps them now; `unity_restore_streams.py` repairs old data.
- **U13. New data in the APK has no effect**: OBBs are searched first.
- **U14. Top and bottom of menus cut off on a long phone**: `CanvasScaler` match-width at 4:3 reference. Fix: 16:9 view, centred.
- **U15. "Stuck" menu that is waiting for player 2**: the versus mode needs the second player's Start. Read the input actions; give one pad a player switch.
- **U16. `Resources$NotFoundException` in the `UnityPlayer` constructor**: a hand-made APK lacks the string `game_view_content_description` (and the id `unitySurfaceView`) that
  Unity's build normally adds. Fix: `kit/unity-swap/android/res/values/`.
