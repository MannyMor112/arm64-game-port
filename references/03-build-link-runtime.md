# 03. Compile, link and the runtime

## 1. Compiling the lifted IR
- clang/llc **LLVM 14** (`--target=aarch64-unknown-linux-gnu` for Linux, `aarch64-linux-android24` + NDK sysroot and
  `-fPIC` for Android). Most chunks at `-O0` (`-O1` for ijt/trampoline/pieces modules).
- Giant functions (OpenSSL crypto: 310,583-line `function_128af80`, `ossl_sm3_block_data_order`) hang the aarch64
  backend at -O0 or exceed RAM at -O1. Recipe: `llvm-split -jN`, compile parts in parallel at -O1, the parts holding
  a mega-function **sequentially at -O0**, then `ld -r`. `llvm-split` cannot split a function and collapses when one
  dominates. It names outputs `part.bcN`; rename to `partN.bc` before clang.
- After `ld -r`, audit that every `T` symbol of the module is present (a killed run once merged 15/16 parts silently).
- Compile scripts are resumable (skip existing `.o`): **delete stale objects before recompiling** a changed module.
- The chunk that holds the lifted `_start`/`main` must have them renamed
  (`objcopy --redefine-sym _start=x86_start --redefine-sym main=x86_main`) after every recompile, and the resolver
  table must list the renamed symbols.

## 2. Link layout (Linux reference build: `scripts/link.sh`)
`gcc -no-pie -Wl,--allow-multiple-definition -Wl,-Ttext-segment=0x40000000 build/obj/*.o -lm -ldl -lpthread -lstdc++`
- Use `-Ttext-segment`, not `-Ttext`: the latter left headers+PLT at 0x400000, inside the x86 image window, and the
  runtime's `MAP_FIXED` image map zeroed our own PLT (`udf #0` crash).
- All ARM load segments must be outside the x86 image window. Check with `readelf -l`.
- `--allow-multiple-definition` was needed for boundary duplicates; it silently keeps the first definition. Run
  `scripts/dup_defs.py`: OpenTTD had 2,407 differing duplicates, one real conflict (a ret-only `SDL_AtomicUnlock`).
  Prefer making duplicates impossible (declare instead of define in non-owner chunks).
- Native helper symbols exported from assembly (`dyn_aliases.S`, `plt_adapters.S`, `import_stubs.S`) must be
  `.hidden`, or native library startup binds to them (interposition crash before any lifted code ran).
- Run from the directory that holds `data-image.bin` and `text-image.bin` (a CWD mistake cost a bisect session).
Android link: see 07 (`-pie -Wl,-Bsymbolic -z text`, TEXTREL gate).

## 3. Runtime components (`src/runtime.c` and friends)
| Component | What it does | Lessons |
|---|---|---|
| `map_image` | maps `data-image.bin` at its VMAs (MAP_FIXED) | Must run in `.preinit_array` (before any library init); idempotent (a second call wiped preinit-filled slots) |
| text image (`interp.c`) | maps original file bytes `[0, 0x148f000)` at 0x400000 for the interpreter | ship `text-image.bin` as an asset |
| `apply_fixups` (`relocs_gen.c`) | GLOB_DAT/ABS/COPY slots: FUNC -> PLT-stub VMA (resolver maps it to the adapter), OBJECT -> `dlsym` | Use the symbol's own value when it is defined in the binary (ICU `fgClassID`); COPY relocs use `dlsym(RTLD_NEXT)` and must not take the self-pointer path; VTT symbols are local in libstdc++, so `src/vtt_exports.cpp` instantiates them |
| `dyn_exports.S` | re-exports the binary's 5,491 defined data dynsyms at their VMAs so native libs bind to the image's copies | Linux only. On bionic ABS dynsyms get the load bias added: make them `.hidden` (07) |
| `dyn_copies` | copies initial values of `.so`-owned copy-reloc data (stdout, stderr, cin, locale facet ids) into the image | Run after `map_image` and again after loading the C++ runtime |
| `__ij_resolve` | binary search VMA -> lifted function; PLT range masked to 16-byte stubs; native pointers pass through via `x86_native_thunk` | Unknown VMAs inside x86 text must go to `__x86_interp`, never be returned raw |
| `__x86_interp` (`src/interp.c`) | interprets x86 bytes on the same register globals until control reaches a lifted define or crosses its entry depth | Exit rule: an emulated `ret` popping at `rsp >= entry_rsp` returns rax. `interp_nolift.h` lists VMAs whose "lifted" symbol is a ret-only stub, so the interpreter runs the bytes instead. `force_ranges` pins functions to the interpreter. Opcode coverage is a subset (see below). |
| PLT adapters (`plt_adapters.S`) | x86 SysV -> AAPCS64: rdi..r9 -> x0..x5, xmm0-7 -> v0-7, 16 stack args; return rax/rdx/xmm0; **pop the caller's return slot** | Generator must emit the pop (a hand patch was once lost on regeneration) |
| `x86_native_thunk` / `_sret` (`native_thunk.S`) | calls native library code pointers reached through lifted indirect calls/jumps (facet virtuals) | sret differs: x86 passes it in rdi, AAPCS64 in x8; chosen by `dladdr` name |
| `import_ptrs.c` | table of import overrides (shims below) | the single place to add marshaling |
| `intrinsics_rt.c` | SSE..AVX-512, AES-NI, SHA-NI, cpuid (canned GenuineIntel), rdtsc, rep-string | Unit-test every `impl_*` with an immediate or two vector operands on the target before trusting lifted code (three bugs found this way, 06 R12) |
| `f80_rt.c`, `fpr_rt.ll` | x87 80-bit helpers, st0-7 access | |
| debug hooks | `rec_trace_rng`, `rec_trace_fn`, SEGV handler, CHK markers | see 05 for env switches |

Interpreter opcode coverage reached (add as crashes demand): ALU r/m and acc,imm forms incl. 8-bit, adc/sbb,
test (84, a8, f6 grp3), cmp r8, grp1 r/m8,imm8, jcc short/near, cmovcc, setcc, imul, mul/div, movsxd, cbw/cwde/cdqe,
cwd/cdq/cqo, xchg, bt r,r, bsr/bsf, rep stos/movs, movaps (0f 28/29), movd/movq xmm<->r/m, movq m64 forms,
punpcklqdq, shufpd, movhps/movlps m64, an SSE2 int/fp subset, cs-prefix nop.

## 4. Import-boundary marshaling (every import that takes a callback, a struct or ABI constants)
| Import | Problem | Shim |
|---|---|---|
| `pthread_once` | callback is an x86 VMA | `x86_pthread_once` trampoline (`__once_proxy` reads the emulated TLS arena) |
| `__cxa_atexit` | static dtors registered as VMAs, run natively at exit | `x86_cxa_atexit` + adapter pool |
| `qsort` | x86 comparator | `x86_qsort` trampoline |
| `pthread_create`, `std::thread::_M_start_thread` | x86 entry; concurrent lifted code | thread start shim (bodies skipped by default; 08). **`x86_pthread_create` still passes the x86 VMA raw: fix before any game that calls it** |
| `pthread_mutex_*`, `mutexattr`, `cond_*wait`, `attr_*` | glibc x86 sizes 40/4/56 B vs aarch64 48/8/64 B: native init overflowed the x86 object | x86 object holds `{native_ptr, magic}`; zero static initializers create the native one lazily; recursive kind read at +16 |
| `open/openat(64)` | x86 O_* values (O_DIRECTORY 0x10000 = aarch64 O_DIRECT) | `xlate_oflags` (DIRECTORY, NOFOLLOW, DIRECT, LARGEFILE, TMPFILE) |
| `stat` family | x86-64 struct stat 144 B, different order | convert in `__xstat/__fxstat/__lxstat` shims |
| `sigaction`, `signal` | x86 struct layout; handler is an x86 VMA | honor IGN/DFL, drop real handlers (deviation) |
| `std::locale::id::_M_id` | lazily assigned ids diverge from the native classic locale | map image id objects to the canonical index by typeinfo name |
| `__dynamic_cast` | x86-image `_ZTI` pointers vs native typeinfo | translate typeinfo args to native |
| `std::basic_ofstream` users | x86 layout (ios_base at +0xf8) vs native (+0x100) | replace the user (`IniFile::SaveToDisk`) with a native shim walking the x86 object |
| `__cxa_thread_atexit` | bionic aborts on x86 `__dso_handle` | no-op shim |
| `clock_gettime` inside native helpers | the PIE's symbol is an x86-ABI import stub | raw `svc` syscall |
Verified numerically identical x86-64 vs aarch64 (no translation needed): mmap `MAP_*`, `SA_*`, `SOCK_*`.
Open layout risks: `jmp_buf`, inlined `FILE` access, other glibc pthread struct users, wide-char locale facets.

## 5. C++ exceptions (built and functionally tested in v0.7, Warzone 2100)
Native unwinding cannot walk lifted ARM frames, and lifted code has no ARM unwind tables. What works (WZ, R14):
1. **Lift the x86 C++ runtime** (s6): the throw path (`__cxa_throw` -> `_Unwind_RaiseException` -> personality) is
   then lifted x86 code reading the images' own `.eh_frame`/LSDA. It needs `_dl_find_object` and `dl_iterate_phdr`
   that answer for the lifted images (`projects/warzone2100/src/x86raw.c`: walk `df_images`, report `PT_GNU_EH_FRAME`).
2. **Phase 2 of the unwinder ends in `uw_install_context`**, an indirect `jmp *%rcx` to the landing pad with a rebuilt
   x86 register state. Hook those sites in the resolver (WZ libgcc_s: 4 sites) instead of jumping.
3. **Wrap every function that owns a catch** (`scripts/pass_eh.py`, from LSDA call-site tables; cold fragments to
   their parents; game image and lifted libstdc++): the wrapper `setjmp`s into a frame record holding the function's
   entry estack pointer. The resolver hook `longjmp`s to the innermost wrapper whose frame contains the target rsp.
4. **Resume the landing pad in the interpreter** (`__x86_interp_eh(lp_vma, entry_rsp)`) with the register state the
   unwinder installed, until it returns from the wrapped function; then return natively.
Gate: a stock input that throws (WZ: `std::stoi("true")` in a skirmish JSON) passes the oracle; `RECOMP_EH_TRACE=1`
logs each recovery (WZ G4: 3). The hook picks the innermost wrapper whose entry rsp is at or above the target rsp;
not tested: a throw whose path crosses cleanup-only pads in unwrapped functions before reaching the catcher (WZ's
3 recoveries had none) - add a test for it in the next C++ game. `longjmp`
from lifted code is still not supported.

## 6. Multi-image builds and the lifted C++ runtime (v0.5, Dwarf Fortress)
- Lift the game, its own shared libraries, and the **x86 `libstdc++.so.6` + `libgcc_s.so.1` of the exact GLIBCXX level
  the game needs** (DF: Debian bookworm 6.0.30) as images at separate bases (0x2000000000, 0x2100000000, 0x2200000000;
  the ET_EXEC stays at its VMAs). Every C++ object then has x86 layout on both sides; there is nothing to marshal.
- Pre-link at build time (`gen_link.py`): lookup scope in ld.so order, RELATIVE + symbol relocs baked into image blobs,
  COPY relocs applied after the libraries are relocated (zero-extend `.bss` first), STB_GNU_UNIQUE treated as global
  (T13), TLS relocs to fixed TP offsets. PLT stubs branch straight to the lifted target in the other image; only C
  imports remain native (DF: 382 functions, 4 data objects).
- Native imports get a fake address `IMPV(k) = 0x2300000000 + 16k` for GOT slots and function pointers; the resolver
  maps it to an adapter. Native data imports (stdin/stdout/stderr/`__libc_single_threaded`) are runtime fixups.
- Init order is ld.so's: DT_INIT + DT_INIT_ARRAY of libgcc_s, libstdc++, game libraries, then the executable; then
  `main` through a `__libc_start_main` emulation; x86 `__cxa_atexit` handlers run in reverse from the exit shim.
- Cost: the lifted libstdc++ adds ~264 k instructions; locale code then needs glibc `locale_t` internals on bionic (A20).
- Exceptions: section 5 (solved in v0.7). Still open: `longjmp` from lifted code (DF `_setjmp` returns 0, `longjmp` is fatal).
