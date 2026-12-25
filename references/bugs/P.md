# P. Pilot-only RetDec structured-output families (dfrotz; still useful as scanner ideas)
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
