# 14. Windows i386 runtime side: arena, TEB, import window, frameless entries

Companion to [13-windows-pe.md](13-windows-pe.md) (intake, ABI pilot, gates). Everything here is the **runtime-side**
experience from run 6b (Far Cry 3, i386 PE, 30 MB engine + 200 KB stub, 124,545 lifted functions): the pieces a
32-bit Windows game needs that the ELF runs never had, and the traps each one hides. Label every claim with the
project's own DEVLOG; nothing here is a substitute for a gate.

## 14.1 Process model: the arena
- 32-bit guest pointers must all be below 4 GiB. Reserve **one arena** with `mmap(MAP_FIXED|MAP_NORESERVE)` at a fixed
  base below 4 GiB (run 6: `0x20000000..0x70000000`), images at their PE preferred bases (`0x400000` exe,
  `0x10000000` first DLL), the import-stub window and the thunk table at the top of the 32-bit space (`0x70000000`).
- Everything the guest can hold a pointer to lives **inside** the arena: guest heap (`w32_guest_alloc`, page-aligned
  `mprotect` slices), the estack (a slice of the arena, not a fresh `mmap` whose 48-bit address would be truncated),
  data-import cells, argv/argc strings, the TEB.
- Host binaries: link the runtime at a high address (`0x6000000000`) so its own PIE text does not sit at `0x400000`
  where the guest image is mapped. Bionic `lld` rejects `-Ttext-segment`; a PIE at a random high base is fine there,
  but check the collision (run 6 crash: guest image over the runtime's own text = SIGILL on zeroed code).
- Big engine allocations happen (`VirtualAlloc` 256 MB in run 6): size the arena for the largest request and cap
  single allocations explicitly with a clear fatal message.

## 14.2 What the runtime must provide before the first lifted instruction
- **Multi-image PE loader**: map every image (exe + the exported engine DLL), copy raw sections, fill IAT slots.
  Sections containing IAT slots stay writable; `.rsrc` may need to be writable (engines patch resource data).
- **Imports**: each IAT slot gets the guest address of a per-import stub (`STUB_BASE + 16*k`). The stub's trampoline
  reads cdecl args from the estack, calls the C shim, writes `eax`, and pops `4 + 4*arity` words (stdcall) or `4`
  (cdecl). Keep arity exact for every implemented shim; "guess 0" corrupts `esp` invisibly.
- **Imports whose target is another lifted image** (exe imports `FC3.dll!RunGame`): write the *guest address* of the
  export, and let the indirect-call resolver find the lifted function from the image's sorted `{rva, fn}` table.
- **Data vs function imports**: the engine calls through `mov reg,[iat]; call reg` as well as `call [iat]`, so "no
  `ff 15` site" is **not** a data import. Data imports are a short whitelist of CRT symbols (`__p___argv`, `__argc`,
  `_acmdln`, ...); everything else is a function stub. A misclassified function bound to a zeroed data cell gives
  "call to arena address" crashes that look like pointer corruption.
- **TEB**: `fs:[0]` is the SEH chain end (`-1`), `fs:[0x18]` is the TEB self pointer. `fs:`/`gs:` operands fold to
  `@__fs_base` (+ displacement) in the lifter; a null `fs_base` crashes on the first `push fs:[0]`.
- **CRT imports**: generated shims (cdecl) for MSVCR/MSVCP names; `__getmainargs` must fill `argc`/`argv` with
  **guest** memory. `_errno()` returns a pointer to a per-thread int (bionic has no `__errno_location`).
- **`EncodePointer`/`DecodePointer`** are identity; **critical sections** need a handle table (store a small integer in
  the guest's 4-byte field, never a host pointer); `InitializeCriticalSectionAndSpinCount` must work, the engine
  initializes thousands.
- **`GetSystemInfo`** values matter to the engine's own allocator: `dwPageSize=0x1000`,
  `dwAllocationGranularity=0x10000`, 2 CPUs, `wProcessorArchitecture=0`. Wrong numbers make the allocator return
  NULL (`mov [eax],1` crash on a NULL block).

## 14.3 Lifting i386: what goes wrong that does not on x86-64
- **Registers are `i32` globals**, flags are `i1` globals; every memory operand is `zext i32 -> i64` then
  `inttoptr`. Direct calls push a 4-byte return address on the estack and the callee pops it (uniform callee-pops).
  Indirect calls/jumps go through `__ij_resolve(i32)`.
- **Instruction semantics that bit** (each was a real failure in run 6):
  - 3-operand `imul r, r/m, imm`: operands are `op1 * op2`, not `op0 * op1` (a table index computed as `ecx*ecx`
    instead of `ecx*0x14`).
  - 8/16-bit flag computation: SF/OF at the operation width, not the i32 result's sign.
  - x87 memory operands need their size (`fstp m32` vs `m64` vs `fild m16/m32/m64`) and `st(i)` register forms need
    a stack-to-stack helper.
  - `fs:`/`gs:` segment operands; `pushfd/popfd`; `cmpxchg8b`; `push/pop 16-bit` registers.
- **Discovery**: E8/E9 targets + exports + entry + TLS callbacks + SEH handler table are not enough. The engine calls
  **mid-function addresses** from its own thunk tables (`call esi` with a pointer loaded from data, or a computed
  `lea`). Mark any imm32 that lands in `.text` as a function start too (run 6: 120,979 -> 124,545 functions).
  A too-eager split is less harmful than an unlifted target: an unlifted target goes to a logging stub that returns 0.
- **Entry block rule (important)**: if a guest loop's header is the function's first instruction, the back-edge
  branches to `L_<entry>`. At `-O0` the AArch64 prologue (`sub sp; str x30,[sp,#176]`) sits in the entry block, so a
  back-edge to it re-executes the prologue and **overwrites the saved return address with the LR of the last call**.
  The epilogue then `ret`s into the middle of the function and pops the estack dry (symptom: `ebp`/`esp` become
  values that look like arguments or code addresses). Fix: give every function whose first label is branched to a
  separate LLVM entry block (`entry_sec: br label %L_<hex>`).

## 14.4 Boot walk (what to expect)
- The boot is a chain: exe CRT -> `WinMain`/`RunGame` -> engine DLL CRT attach (`_CRT_INIT`-style: critical sections,
  `EncodePointer`, locale) -> engine init (allocator, path canonicalize, config) -> D3D9 -> assets.
- Keep `W32_TRACE`, `W32_VERBOSE` env switches and a crash handler that prints `guest pc`, registers **and walks the
  estack for code-looking return addresses**; it turns "some pointer is wrong" into "which frame".
- gdb recipes that paid off: watch the guest `ebp` (or `esp`) global with a condition; watch the host `[sp,#176]`
  LR-save slot to see who clobbers a return address; break on a tiny lifted function's entry and print its `ebp`.
- Shims must never put a **host** pointer into a 4-byte guest field (critical-section `this`, argv, handles). Host
  pointers on Android sit around `0xa4xxxxxx` and truncate to garbage that looks like a valid guest address.
- Every unknown import that is called must be a shim, not a zero-returning stub: the engine frequently stores a
  returned pointer and dereferences it later (`GetModuleFileNameW`, `PathCanonicalizeW`, `EncodePointer`).

## 14.5 Android delivery for a 32-bit Windows game
- Process model: exec'd child process (the 4 GiB arena almost never fits inside ART's address space).
  `lib/arm64-v8a/libgame.so` is the runtime binary; stash the base dir (DLLs/exe, later data) in assets; the
  Activity unpacks, launches it, tails `files/log.txt` into a TextView and offers **Share log**.
- Build the runtime for bionic with `-fuse-ld=lld` (NDK lld rejects `-Ttext-segment`; PIE is fine), and **bound the
  clang parallelism** (`JOBS=3`): 12 parallel compiles of ~150 MB IR starved a 10 GB VM to death.
- The same log on host and in the emulated bionic rig is the proof that the wall is the engine, not Android.
