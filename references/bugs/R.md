# R. Runtime / ABI classes (Linux and Android)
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
