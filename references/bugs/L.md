# L. Lifter / pass IR classes (decoder-level pipeline)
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
  In `kit/scripts/plan_chunks.py` only since v0.15 (found by `tests/run_e2e.py`); older copies of the kit still have the bug.
- **L35. Jump table with a hoisted, copied or spilled base** (run 7; L12 family, about 150 of 1,500): not parsed, so the code ran in the interpreter
  from there on. Fix: `pass_jv.py`, a `switch` on the computed target over every table whose base the function takes. Bound each table by the next one.
- **L36. Functions without an FDE** (run 7): video codec, OpenSSL and crt asm in the gaps between FDEs. Symptom: undefined `function_X` at the first
  link. Fix: `add_gap_chunk.py` (direct call targets + relative code pointers in the gaps; 93 functions).
- **L37. Jump-table target that begins with `mov r32, same r32`** (run 7): a zero extension; the decoder drops it, no code is found at the target, the case
  runs in the interpreter (slow, not wrong). Fix: `fix_jtself.py` (15 cases).
- **L38. A tail call out of a function that holds a live setjmp** (run 12): the lifter emits jumps to code in another function as `musttail`. In a `_setjmp3` continuation that frees the C frame the host `setjmp` points into. On x86-64 the return address stays in place, so the host run
  is fine; on AArch64 the saved x30 is overwritten and the function returns to a small number after the `longjmp` (signal 11 at `0xec`, host pc = return address = garbage). Fix: `notail call` in those functions (`lift_pe.py`). Executed under qemu-user. A build for the PC's own CPU does not test this: run the ARM64 build early.
