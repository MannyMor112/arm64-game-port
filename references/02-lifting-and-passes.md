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

## 3. Pass order
The order is the `CHAIN`, `FINISH` and `COMPILE` lists at the top of `kit/scripts/lift_chunks.py`; each script's header says what it fixes.
The first game (OpenTTD) used about 40 separate scripts that the kit does not contain; their order and names are in
[archive/openttd-pipeline.md](archive/openttd-pipeline.md), useful only when an older record mentions one.

## 3b. What the chain does (first run end to end on Chocolate Doom, v0.3)
Zero hand-repairs; the binary is lifted rebased at `B`:
`lift_funclist` (snapshot) -> `pass_plt` (drop lifted PLT stubs) -> `pass_merge` (all decoder pieces + `.cold` fragments)
-> `pass_cfrepair` (L5/L13) -> `pass_ab` (Pass A/B) -> `fix_tailjmp_push` (L3) -> `pass_c` (spurious pops, tail/JT sites)
-> `pass_d` -> `fix_repstr` (L24) -> `pass_e` (L9) -> `fix_movsx32` (L17/L17b/L17c) -> `pass_tls` (L20) -> `pass_f` (L10)
-> `fix_shadow_labels` (L15) -> `pass_jtlabels` -> `pass_jt` + `jt_check` (L12: PIC tables -> native LLVM `switch`)
-> `fix_idiv_sext` (L25: `idiv` divisor `zext` -> `sext`) -> `fix_detectors` -> `check_estack` (L6 gate)
-> `lift_split` -> `check_dup_defs` (L21 gate) -> `clang-14 -fPIC` (`-O0` for initial bring-up, `-O1` after parity).

## 3c. Chunked lift (every size; first needed for Dwarf Fortress, v0.5)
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
7. **Speed (v0.15).** `lift_chunks.py run` works on several chunks at once (`--jobs`; the default follows CPUs and free
   memory), runs the chain in one process and validates the IR once per chunk, on the module that is compiled. On a failure it redoes
   that chunk with one `llvm-as` per pass (`--strict`) and the log names the pass. Results are cached by content: a changed pass, input
   or opt level rebuilds what depends on it and nothing else. A hand-edited `final.ll` is kept, with a warning (but see T16).
8. **`--opt -O2`** also runs `opt_tag.py` (alias tags, program-counter stores dropped where nothing reads them). Bring a game up at `-O0` or
   `-O1`, where crash reports carry the exact x86 pc; switch after parity and run the gates again.
Each image's relocations, COPY relocs, TPOFF/DTPMOD and PLT stubs are resolved at build time by
`kit/scripts/gen_link.py` (a static ld.so for fixed bases; native imports get IMPV slots).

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
