# 02. Lifting and the IR pass pipeline

## 1. Lifter setup that worked
1. **Function map from `.eh_frame` FDEs** (OpenTTD: 53,175 functions, 18.16 MB) plus `.dynsym` names (28,424).
   Raw-mode RetDec without this config mis-detects function starts (missed 2,322 of 2,348 in a test chunk).
2. **Chunked raw-mode lift** (`scripts/lift_chunks.py plan|emit|lift N`, `scripts/trim_config.py`):
   `retdec -m raw -a x86-64 -b 64 --raw-section-vma --raw-entry-point` on a dd-sliced `.text` chunk plus a config
   JSON of that chunk's functions. Partition by function count (~275 functions per chunk avoided a nonlinear
   RetDec slowdown seen at ~1,100). OpenTTD: 52 chunks, 76,927 defines. Verify each chunk: 0 functions missing vs
   its config (`scripts/check_chunk.py`; match `define \S+ @`, RetDec sometimes returns `void`).
3. **Decoder-level relift** (`src/mini_lifter.cpp`, `scripts/relift_decoder.py`): RetDec's optimized IR dropped
   **all 21,601 indirect calls/jumps**. A 120-line C++ driver linked against RetDec's static libs runs only the
   Decoder pass. Its IR keeps register globals and a `; 0x<addr>` marker per instruction, which are exact injection
   points. Build: `clang++-14 -std=c++17 -Itools/include -Itools/include/retdec -fno-rtti`,
   `-Wl,--start-group tools/lib/*.a --end-group` + libcrypto/libssl. Gotchas: `SymbolicTree::setAbi(abi)` must be
   set or the Decoder segfaults; wrap raw input in `fileformat::RawDataFormat` with arch/endianness/base address.
   Result: 53,174/53,174 functions in ~48 s.
4. Persist an **instruction map** of the original (`objdump -d` linear sweep over `.text`, OpenTTD 4.4 M
   instructions, `build/openttd/insn-map.tsv`): source of return addresses, operands and lengths for every pass.

## 2. Execution conventions (all passes and runtime code must agree)
- Lifted functions are `i64 ()`; arguments live in the register globals (`@rdi`, `@rsi`, ...). Reading ARM `x0` at a
  breakpoint is meaningless.
- One register bank, defined once (`src/globals.ll`), `external` everywhere else (see class R1 in 06).
- Emulated x86 stack: a direct call pushes the return VMA (`rsp-=8; [rsp]=RA`), the **callee pops** it at `ret`
  (`rsp+=8; ret load @rax`). Callers never pop. Native code entered from lifted code (PLT adapters, shims, thunks)
  must also pop the caller's slot (+8). Native code that calls lifted code pushes a dummy return slot first.
- x86 VMAs inside the image are identity-mapped; data references are `inttoptr` absolute addresses.
- TLS: `fs:OFF` maps to `__tls_arena[OFF & 0x7FFF]`; arena[0] = TP self-pointer, [0x28] = stack guard,
  static TLS block at 0x7FE0..0x7FF0. **Multi-image variant (Dwarf Fortress, v0.5, preferred):** TP =
  `&__tls_arena[0x8000]`, `fs:X` -> `TP + X` for constant, null and computed addresses (pass_tls rewritten); every
  image's static TLS block lies below TP at the offset its TPOFF relocations say (DF -0x128, libstdc++ -0x148); the
  interpreter uses the same mapping; gil.c swaps the window `[TP-0x400, TP+0x40)` per thread.

## 3. Canonical pass order (reconstructed from the DEVLOG; verify each script header before running)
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

## 3b. Unified PIE pass chain (v0.3, Chocolate Doom reference: `projects/chocolate-doom/scripts/lift_all.py`)
For PIE binaries small enough for a single `mini_lifter` run (rebased directly at `B`), `lift_all.py` runs the full
chain end-to-end with `llvm-as-14` verification after every stage and zero hand-repairs:
`lift_funclist` (snapshot) -> `pass_plt` (drop lifted PLT stubs) -> `pass_merge` (all decoder pieces + `.cold` fragments)
-> `pass_cfrepair` (L5/L13) -> `pass_ab` (Pass A/B) -> `fix_tailjmp_push` (L3) -> `pass_c` (spurious pops, tail/JT sites)
-> `pass_d` -> `fix_repstr` (L24) -> `pass_e` (L9) -> `fix_movsx32` (L17/L17b/L17c) -> `pass_tls` (L20) -> `pass_f` (L10)
-> `fix_shadow_labels` (L15) -> `pass_jtlabels` -> `pass_jt` + `jt_check` (L12: PIC tables -> native LLVM `switch`)
-> `fix_idiv_sext` (L25: `idiv` divisor `zext` -> `sext`) -> `fix_detectors` -> `check_estack` (L6 gate)
-> `lift_split` -> `check_dup_defs` (L21 gate) -> `clang-14 -fPIC` (`-O0` for initial bring-up, `-O1` after parity).

## 3c. Chunked lift for large binaries (v0.5, Dwarf Fortress: `projects/dwarf-fortress/scripts/lift_chunks.py`)
When one lift would not fit (DF: 6.59 M insns -> ~2.1 GB of IR per copy, 30+ GB for the single-module chain on a host
with 10 GB RAM / 15 GB disk):
1. Pilot 200 and 2,000 functions first (`lift_pilot.py`): IR bytes per instruction, decode time, clang `-O0` time and RSS.
2. `plan_chunks.py`: union-find over mid-function jmp/jcc so a function and its far `.cold` fragments share a chunk
   (L26); chunks <= ~1.5 MB of code (21 for DF). One mega-function group can dominate (DF chunk 0: 0.96 MB,
   pass_merge 310 s, clang 2 GB RSS).
3. `mini_lifter` selected-range mode (`MINI_LIFTER_SELECTED=1`: RetDec `selectedRanges` + `setIsSelectedDecodeOnly`) -
   2.8 s instead of >10 min per slice, because the decoder no longer sweeps the whole segment.
4. Per chunk: `pass_chunkfix` (L27, L29) -> the 3b chain -> `lift_split` (one external register bank per chunk,
   R1) -> `canon_asm` (L28) -> clang. Keep only the final IR and the object; resume by chunk id.
5. Cross-chunk facts go through files: the noreturn set (check_estack), jump-table plan, chunk plan.
6. Libraries (ET_DYN) are separate images with their own B and their own chunk set (`--image`).
Each image's relocations, COPY relocs, TPOFF/DTPMOD and PLT stubs are resolved at build time by
`projects/dwarf-fortress/scripts/gen_link.py` (a static ld.so for fixed bases; native imports get IMPV slots).

## 4. Rewrite-script discipline (non-negotiable)
- Function-scoped SSA resolution only. Two incidents corrupted whole corpora by mapping `%N` names file-globally
  (`fix_movq_store.py` v1, `fix_movaps_passe.py` v1).
- Idempotent, or record a marker and refuse a second run. Stacked edits from re-running `fix_jcc.py` and
  `fix_store_addr.py` produced invalid IR.
- Never delete numbered SSA instructions: it shifts slot numbering for the rest of the function. Replace with a
  dummy (`add i64 0, 0`) or rename.
- Instructions after a terminator without a label form an unnamed block that consumes a slot number.
- Function boundary parsing: close functions on bare `}` lines only (string literals contain braces).
- Labels can carry `; preds=` comments; do not match with `endswith(':')`.
- Verify-then-write: write to a temp file, `llvm-as` it, then replace. Snapshot (`tar czf`) before global runs.
- After any upstream regen, the whole downstream chain must be re-run; a stale `rebuild_all.sh` predated ~15 passes.
- Re-check llvm-as on **all** files, not just the edited ones; print site counts and compare with the previous run.
