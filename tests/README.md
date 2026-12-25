# Tests of the skill itself

| Command | Checks | Needs |
|---|---|---|
| `python3 tests/check_repo.py` | links, script names in the procedure, syntax, bug-class index, versions, size of SKILL.md | Python, git, bash |
| `python3 tests/run_e2e.py` | the lift pipeline: our own x86-64 program is analyzed, repaired, compiled at `-O0`, `-O1`, `-O2` and run as ARM64 code; every result is compared with a native build. Fast and `--strict` pass runs must give the same module | LLVM 14, pyelftools, capstone (x86-64 host: also `aarch64-linux-gnu-gcc`, `qemu-aarch64`) |

Run both before you push a change to `kit/scripts/`. `github-workflow.yml` runs them on GitHub once it is copied to `.github/workflows/test.yml`;
it has not run yet.

The fixture (`fixture/mini.c`) names the defect classes each function covers. **A new lifter class gets a function here** that fails without the
fix; rebuild with `fixture/build.sh`. `mini.elf` and `mini.dec.ll` come from `mini.c` only; never add anything made from a game.

Not covered: SSE and x87, C++ exceptions, thread-local storage, the interpreter, `kit/windows` and `kit/unity-*`.
`external_scripts.txt` lists scripts of the private experiment repository that the references still mention by name.
