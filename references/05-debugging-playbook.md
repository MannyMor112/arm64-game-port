# 05. Debugging playbook

Look a class up with `python3 scripts/bugs.py R19` or `bugs.py -s futex starve`. The `scripts/dbg/` gdbstub clients named in s1 belong to the
OpenTTD project and are not in this repository; the descriptions are enough to rewrite the one you need.

## 1. Tools and how to use them on lifted code
- **Symbol map**: `nm -n <binary> > nm.txt` after **every** link (addresses of runtime symbols and register globals
  move; a stale map caused "breakpoint never hits"). Names of split/stubbed functions can be interior labels.
- **Last x86 pc**: the global `_asm_program_counter` (the interpreter does not update it).
- **Register globals**: find `@rax`, `@rsp`, ... with `nm | grep ' B rsp'`; read them from memory, not `x0`.
- **Original-binary symbols**: `nm -D` on the x86 binary gives names for thousands of functions; `objdump -d
  --start-address/--stop-address` for ground truth. Fetch the game's source for the same version to understand
  semantics (never to replace the translation).
- **qemu gdbstub**: `qemu-aarch64 -g PORT`. No hardware watchpoints; software breakpoints (`Z0,addr,4`) work. If no
  gdb is available, a raw gdbstub client in Python works (needs per-packet `+` acks). Scripts:
  `scripts/dbg/bphits2.py` (bp hit logger), `callret.py` (args at entry + rax at return), `crashregs.py`,
  `crashstack.py`, `crashwalk.py` (estack walk + resolver reverse lookup = live x86 call chain), `hangsample.py`,
  `grow_trace.py`, `vf_balance*.py`, `r15_balance.py` (rsp/register balance samplers). Their hard-coded addresses
  must be updated per link (see 09).
- **qemu -strace**: cheapest first look; shows syscalls, signals and `si_addr`. Found the exit-time crash and the
  O_DIRECTORY bug in minutes.
- **qemu -d exec,nochain -D file** (with `-dfilter` ranges): exact executed blocks; huge (737 MB in 14 s), take the tail
  and delete. Symbolize pcs with `nm -n` on the unstripped binary.
- **pageheap** (`scripts/dbg/pageheap.c`, `link_pageheap.sh`): guard-page allocator with tail canary, debug link only.
- **Unit tests for runtime intrinsics** (`scripts/dbg/sim_test_movq_punpck.c`): run under qemu against `intrinsics_rt.o`.
- **Native reference trace**: ptrace single-step on the x86 binary vs per-instruction IR hooks in the recomp.

## 2. Runtime switches (environment variables)
| Variable | Effect |
|---|---|
| `INTERP_TRACE=1` | log interpreter sessions (enter vma, retx, popped) |
| `RECOMP_IJTRACE=1` | log resolver fallbacks |
| `RECOMP_THUNKTRACE=1` | log native-thunk calls by symbol |
| `RECOMP_FIOTRACE=1` | trace fseek/ftell/fread |
| `RECOMP_MTXTRACE=1` | trace mutex lock/unlock with caller VMA |
| `RECOMP_HEAPCHECK=1` | malloc_trim at each allocation call (heap-corruption bisect) |
| `RECOMP_RNG_TRACE`, `RECOMP_FN_TRACE` | RNG draw / function-call trace hooks |
| `RECOMP_SEGV=1` | install the async-safe fatal-signal handler (regs, tpidr, x0-x30) |
| `RECOMP_DUMP_MAPS=1` | dump low mappings (window-collision diagnosis) |
| `RECOMP_ATEXIT=1` | run normal exit teardown (default: `_exit` after main on Android) |
| `RECOMP_RUN_THREADS=1` | run worker thread bodies (unsafe with global registers; segfaults) |
| `RECOMP_INLINE_THREADS=<vma>`, `RECOMP_INLINE_MUTEX=<vma>` | run one thread body inline on the main thread |
| `RECOMP_NO_INLINE_SAVE=1` | disable the default inline save-thread body |
| `RECOMP_FRAME_DUMP=<dir>` | write framebuffer BMPs (surface found by scanning the heap) |
| `RECOMP_FRAME_SHM=<file>`, `RECOMP_FRAME_W/H` | shared-memory frame output |
| `RECOMP_INPUT_FIFO=<fifo>` | input records from the app |
| `RECOMP_PROFILE=<s>` | SIGPROF lifted-pc sampler, report every s seconds |
| `RECOMP_WATCHDOG=1` | SIGALRM hang watchdog (`[hang?]` with lifted pc + x86 return chain) |
| `RECOMP_CALLTRACE=1` | (WZ) log every import call; the last line before a crash names the native callee (A27). Value must be `1` |
| `RECOMP_EH_TRACE=1` | (WZ) log each C++ exception recovery: landing pad, frame, rsp (03 s5) |
| `RECOMP_IMPTRACE=1` | (WZ) log GL extension names registered outside the Khronos table |
| `RECOMP_GL_DUMP_DIR=<dir>`, `RECOMP_GL_QUIT_AFTER=<n>` | (WZ) pre-swap `glReadPixels` frame dumps (PPM) + exit after n frames (G3D-3) |
| `RECOMP_DUMMY_CURSOR=1` | (WZ) fake cursor creation for offscreen SDL (game is fatal without cursors) |
| `RECOMP_LOG_FILE=<file>`, `RECOMP_EARLY=1` | (WZ, Android) stderr -> file from the first constructor; `[early]` markers (A29) |
| `WZ_ENV="VAR=v ..."` | (WZ) extra env for the APK-faithful emulated run (`android/run_apk_bionic.sh`) |

## 3. Symptom -> first moves
| Symptom | Likely class (06) | First move |
|---|---|---|
| Segfault at a small or ASCII-looking address | estack imbalance (L1-L6), lost store (L7-L9) | find the frame whose rsp delta is not +8 (balance sampler on entry/return) |
| pc equals an x86 VMA | raw indirect transfer (L10, L11) | find the call site; is it routed through `__ij_resolve`? |
| Garbage field in an object that was just initialized | SIMD store loss (L7-L9), stale SSA write-back (L8) | dump the object after the ctor; check the store's lifted form |
| Silent wrong output, no crash | dropped jcc / XNOR / ret-only stub (L13-L16) | differential oracle -> first divergent branch |
| Infinite loop / spin | lost unlock store, ret-only duplicate (L21), stale compare | strace (nanosleep/futex loop), sample the stack after N iterations |
| Native library crash | ABI/layout mismatch (R1-R9) | inspect the import's arguments vs the x86 layout |
| `std::bad_cast` / facet errors | locale id / typeinfo identity (R5) | compare image id objects with native ones |
| Abort naming a personality or `_Unwind_*` | C++ throw that must be caught | exception support, 03 section 5 (built in v0.7) |
| Works under qemu, fails on device | device-only input (fonts, SDL modes, timing) | persistent log + watchdog first, then reproduce the device input in qemu |
| Different behavior run to run | concurrency on global registers | disable threads, confirm determinism |
| Fault address decodes as ASCII text (e.g. 0x7070615f4c4453 = "SDL_app") | a `char*` passed where the native library expects a struct (A27) | `RECOMP_CALLTRACE=1`: last import before the fault |
| `UnsatisfiedLinkError` in the app's Java | native library lacks a JNI export (A30) | `check_jni.py` on the APK's libs and Java |
| Device: process dies, log has only Java lines | crash before stderr redirect / no in-app handler (A29) | redirect in the first constructor, chained fatal handler, `ApplicationExitInfo` |
| Device: "3D is black", UI fine | camera moved (phantom cursor, A31) before renderer bugs | ask the owner what they saw first; then the game's GL debug flags |
| Device: wrong colours, see-through window, garbage tiles, Z-fighting | GLES/EGL config or desktop-GL habit, not lifting (unless the lifted call stream differs) | rendering-symptom router, 11 s9 |
| Device: sound library loads, no sound | backend silently compiled out (A26) | `readelf -d` the audio lib for the platform backend |
| Abort inside the lifted libgcc_s (`abort` from `_Unwind_RaiseException`) | throw with no wrapped catcher (R14) | `pass_eh.py` coverage; `RECOMP_EH_TRACE=1` |
| Render fault with desktop GL on GLES | gl4es or GLSL rewrite, not the lift | run the lifted binary on desktop GL, then the one-pixel draw probe (11 s10) |
| `FORTIFY: ... size > SSIZE_MAX` | glibc's "unknown size" (A38) | clamp in the `_chk` shim |
| Options back to default after a restart | config written only on quit (A41) | save on the background event |

## 4. Investigation discipline
- Prove a hypothesis with one measurement before fixing; record disproven hypotheses (they saved later runs time).
- Count them: "Attempt N/5 on <symptom>". After 5 ruled out on one symptom, or as soon as you are changing things
  without a theory, stop and bring the evidence and one concrete question to the owner (12 s4).
- Once a site is understood, write a **scanner** for the class and count instances across all chunks before fixing.
- After a fix, re-run all lower gates (G3 at minimum) before trusting the next crash.
- When stuck on a function, force-interpret it to split "lifting bug" from "runtime bug".
- Before relying on an event or setting, read the code that *consumes* it (WZ: `mouseInWindow` follows FOCUS events,
  not ENTER/LEAVE; reading only SDL's side cost a device round, A31).
- For device symptoms, first ask the owner what they saw happen over time ("I saw the map, then the camera moved")
  before forming a renderer hypothesis.
