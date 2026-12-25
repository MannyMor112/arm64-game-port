#!/usr/bin/env python3
"""End-to-end test of the lift pipeline on tests/fixture/mini.elf, using the real kit scripts:
init -> analyze -> plan -> passes -> compile at -O0, -O1 and -O2 -> run the lifted ARM64 code -> compare with a native build.
The decoder output is a committed fixture, so RetDec is not needed; with MINI_LIFTER set, --lift decodes again.
Needs LLVM 14 (LLVM14_BIN or PATH), pyelftools, capstone. On x86-64 hosts: aarch64-linux-gnu-gcc and qemu-aarch64[-static].
Usage: run_e2e.py [--lift] [--keep DIR] | --record (rewrites the decoder fixture)
"""
import concurrent.futures, os, platform, shutil, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); KIT = os.path.join(HERE, "../kit")
FIX = os.path.join(HERE, "fixture"); ELF = os.path.join(FIX, "mini.elf"); BASE = 0x2000000000


def sh(*a, **k):
    r = subprocess.run([str(x) for x in a], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **k)
    if r.returncode:
        sys.exit(f"FAILED ({r.returncode}): {' '.join(map(str, a))}\n{r.stdout[-6000:]}")
    return r.stdout


def main():
    from elftools.elf.elffile import ELFFile
    a = sys.argv[1:]; record = "--record" in a
    work = os.path.abspath(a[a.index("--keep") + 1]) if "--keep" in a else tempfile.mkdtemp(prefix="lift-e2e-")
    os.makedirs(work, exist_ok=True)
    env = dict(os.environ, PORT_PROJECT=work, PYTHONDONTWRITEBYTECODE="1")
    port = lambda *x: sh(sys.executable, os.path.join(KIT, "scripts/port.py"), *x, env=env)
    lift = lambda *x: sh(sys.executable, os.path.join(KIT, "scripts/lift_chunks.py"), "run", "all", *x, env=env)
    if not os.path.exists(os.path.join(work, "project.json")):
        port("init", f"mini={ELF}")
    port("analyze"); port("plan")
    chunk = os.path.join(work, "build/ir/mini/c00")
    if record:
        lift("--no-compile", "--keep", "--force")
        shutil.copy(os.path.join(chunk, "dec.ll"), os.path.join(FIX, "mini.dec.ll"))
        print("recorded mini.dec.ll"); return
    if "--lift" not in a:
        shutil.copy(os.path.join(FIX, "mini.dec.ll"), os.path.join(chunk, "dec.ll"))

    # both routes through the passes must give the same module
    lift("--strict", "--no-compile", "--keep")
    strict = open(os.path.join(chunk, "final.ll")).read()
    os.remove(os.path.join(chunk, "final.ll")); os.remove(os.path.join(chunk, "state.json"))
    for i, o in enumerate(("-O0", "-O1", "-O2")):
        lift("--opt", o, "--keep")
        assert i or open(os.path.join(chunk, "final.ll")).read() == strict, "fast and strict pass runs differ"
    assert "up to date" in lift("--opt", "-O2"), "an unchanged chunk was rebuilt"

    with open(ELF, "rb") as f:
        e = ELFFile(f)
        dyn = e.get_section_by_name(".dynsym")
        syms = [(s.name, s["st_value"]) for s in dyn.iter_symbols() if s.name.startswith("t_")]
        rel = [(r["r_offset"], r["r_addend"] + (dyn.get_symbol(r["r_info_sym"])["st_value"] if r["r_info_sym"] else 0))
               for r in e.get_section_by_name(".rela.dyn").iter_relocations()]
        with open(os.path.join(work, "image.bin"), "wb") as o:
            for s in e.iter_segments():
                if s["p_type"] == "PT_LOAD":
                    o.seek(s["p_vaddr"]); o.write(s.data())
    fns = [l.split("\t")[0][9:] for l in open(os.path.join(chunk, "defines.tsv")) if l.startswith("function_")]
    plt = [l.rstrip("\n").split("\t") for l in open(os.path.join(work, "build/ir/mini/plt-targets.tsv")) if not l.startswith("#")]
    stubs = "".join(f"STUB({r[0][2:]}, {BASE + dict(syms)[r[4]]:x})\n" for r in plt)
    for name, text in (("stubs", stubs), ("cases", "".join(f"CASE({n}, {v:#x})\n" for n, v in syms)), ("table", "".join(f"ENT({v})\n" for v in fns)),
                       ("relocs", "".join(f"REL({o:#x}, {v:#x})\n" for o, v in rel))):
        open(os.path.join(work, name + ".inc"), "w").write(text)
    arm = platform.machine() == "aarch64"
    cc = os.environ.get("CC", "gcc" if arm else "aarch64-linux-gnu-gcc")
    emu = [] if arm else [shutil.which("qemu-aarch64-static") or "qemu-aarch64", "-L", "/usr/aarch64-linux-gnu"]
    sys.path.insert(0, os.path.join(KIT, "scripts")); os.environ["PORT_PROJECT"] = work
    from portconf import CLANG
    sh(CLANG, "--target=aarch64-linux-gnu", "-Wno-override-module", "-c", os.path.join(KIT, "src/globals.ll"), "-o", os.path.join(work, "globals.o"))

    def check(o):
        obj = os.path.join(chunk, "mini_c00.o" if o == "O0" else f"{o}/mini_c00.o"); exe = os.path.join(work, "test-" + o)
        sh(cc, "-O1", "-w", f"-DIMAGE_BASE={BASE:#x}ull", "-I", work, os.path.join(HERE, "harness.c"), os.path.join(FIX, "mini.c"),
           obj, os.path.join(work, "globals.o"), "-o", exe)
        return f"{o}: " + sh(*emu, exe, os.path.join(work, "image.bin")).strip()
    with concurrent.futures.ThreadPoolExecutor(2) as ex:
        print("\n".join(ex.map(check, ("O0", "O1", "O2"))))
    if "--keep" not in a:
        shutil.rmtree(work)
    print("PASS")


if __name__ == "__main__":
    main()
