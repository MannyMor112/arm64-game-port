#!/usr/bin/env python3
"""One entry point for a port. Run it from the project (a copy of kit/), or set PORT_PROJECT=<dir>.
  port.py init NAME=path/to/binary [LIB=path[@BASE] ...]   write project.json (bases are assigned; first image = main)
  port.py doctor                    check the toolchain, Python packages and project before a long step
  port.py analyze [IMAGE ...]       Stage A for images whose analysis is missing or outdated
  port.py plan [--target BYTES]     chunk plan + per-chunk inputs, every image
  port.py lift [lift_chunks.py options, e.g. --opt -O1 --jobs 2]   lift, repair and compile every image
  port.py status                    what exists per image, and the slowest stages of the last lift
Linking and packaging stay in the project's own build scripts (kit/README.md).
"""
import collections, glob, hashlib, json, os, platform, shutil, subprocess, sys

S = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.environ.get("PORT_PROJECT") or os.path.dirname(S))
sys.path.insert(0, S)


def run(script, *args):
    print(f"== {script} {' '.join(args)}", flush=True)
    rc = subprocess.run([sys.executable, os.path.join(S, script), *args]).returncode
    if rc:
        sys.exit(rc)


def init(args):
    path = os.path.join(ROOT, "project.json")
    if os.path.exists(path):
        sys.exit(f"{path} exists; edit it, or remove it first")
    if not args or any("=" not in a for a in args):
        sys.exit("usage: port.py init NAME=path/to/binary [LIB=path[@BASE] ...]")
    from elftools.elf.elffile import ELFFile
    images, nxt = collections.OrderedDict(), 0x2000000000
    for a in args:
        name, spec = a.split("=", 1)
        file, _, base = spec.partition("@")
        full = os.path.abspath(file)
        with open(full, "rb") as f:
            e = ELFFile(f)
            if e.header["e_machine"] != "EM_X86_64":
                sys.exit(f"{file}: {e.header['e_machine']}, this kit lifts x86-64 ELF (Windows: references/13)")
            if not base:
                base = "0x0" if e.header["e_type"] == "ET_EXEC" else hex(nxt)
        nxt += 0x100000000
        rel = os.path.relpath(full, ROOT)
        images[name] = {"path": full if rel.startswith("..") else rel, "base": base}
    main = next(iter(images))
    with open(path, "w") as f:
        json.dump({"name": main, "main": main, "images": images}, f, indent=2); f.write("\n")
    print(open(path).read(), end="")


def native(path):
    """'' if the program runs without emulation, else what is wrong"""
    real = os.path.realpath(path)
    with open(real, "rb") as f:
        h = f.read(20)
    if h[:4] != b"\x7fELF":
        return ""                                   # script or wrapper
    want = {"aarch64": 183, "x86_64": 62}.get(platform.machine())
    got = int.from_bytes(h[18:20], "little")
    return "" if want in (None, got) else f"built for another CPU (ELF machine {got}): runs under emulation, or not at all (T34)"


def doctor():
    bad = 0

    def report(ok, what, detail=""):
        nonlocal bad
        bad += ok is False
        print(f"  {'ok  ' if ok else 'FAIL' if ok is False else 'warn'} {what}{': ' + detail if detail else ''}")

    print(f"project {ROOT}")
    for mod in ("elftools", "capstone"):
        try:
            __import__(mod); report(True, f"python {mod}")
        except ImportError:
            report(False, f"python {mod}", "pip install " + {"elftools": "pyelftools"}.get(mod, mod))
    if bad:
        return bad
    if not os.path.exists(os.path.join(ROOT, "project.json")):
        report(False, "project.json", "missing: run port.py init"); return bad
    import portconf as c
    for name, need in (("llvm-as", True), ("clang", True), ("ld.lld", None)):
        p = c.find_tool(name)
        if not (os.path.isabs(p) and os.path.exists(p)):
            dead = [os.path.join(d, name + "-14") for d in os.environ.get("PATH", "").split(":")
                    if os.path.islink(os.path.join(d, name + "-14"))]
            report(False if need else None, name, "LLVM 14 not found; set LLVM14_BIN" + (f" (broken link {dead[0]})" if dead else ""))
            continue
        r = subprocess.run([p, "--version"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        first = next((l.strip() for l in r.stdout.splitlines() if "version" in l.lower() or "LLD" in l), "no version output")
        wrong = native(p) or ("" if "14." in first else "not LLVM 14: typed-pointer IR needs 14")
        report((False if need else None) if wrong or r.returncode else True, name, f"{p}: {first}" + (f"; {wrong}" if wrong else ""))
    ml = os.environ.get("MINI_LIFTER") or os.path.join(ROOT, "build/tools/mini_lifter_sel")
    report(os.access(ml, os.X_OK), "mini_lifter", ml if os.path.exists(ml) else f"{ml} missing: kit/toolchain/TOOLCHAIN.md")
    if os.path.exists(ml) and native(ml):
        report(None, "mini_lifter", native(ml))
    for n, t in c.TARGETS.items():
        report(True, f"image {n}", f"B={t['B']:#x} text={t['text_lo']:#x}..{t['text_hi']:#x} plt={t['plt_lo']:#x}..{t['plt_hi']:#x} span={t['span']:#x}")
    ts = sorted(c.TARGETS.values(), key=lambda t: t["B"] + t["img_lo"])
    for a, b in zip(ts, ts[1:]):
        if a["B"] + a["img_lo"] + a["span"] > b["B"] + b["img_lo"]:
            report(False, "layout", f"{a['name']} and {b['name']} overlap")
    from lift_chunks import MB_PER_JOB, default_jobs
    free = shutil.disk_usage(ROOT).free >> 30
    insns = sum(t["text_hi"] - t["text_lo"] for t in c.TARGETS.values()) / 4.3
    need = insns * 330 * 4 / 2**30          # ~330 bytes of IR per instruction; final IR + objects + work copies
    report(None if free < need else True, "disk", f"{free} GiB free, about {need:.1f} GiB needed")
    j = default_jobs()
    report(True, "parallel lift", f"{j} job(s) ({os.cpu_count()} CPUs, {MB_PER_JOB} MB per job)")
    return bad


def stamp(t):
    h = hashlib.sha256()
    for p in (t["bin"], os.path.join(S, "stage_a.py")):
        h.update(open(p, "rb").read())
    return h.hexdigest()


def analyze(args):
    import portconf as c
    for n in args or c.TARGETS:
        mark = os.path.join(c.ANALYSIS, n, ".stamp")
        if os.path.exists(mark) and open(mark).read() == stamp(c.TARGETS[n]):
            print(f"{n}: analysis up to date"); continue
        run("stage_a.py", n)
        with open(mark, "w") as f:
            f.write(stamp(c.TARGETS[n]))


def plan(args):
    import portconf as c
    size = [args[args.index("--target") + 1]] if "--target" in args else []
    for n in c.TARGETS:
        run("plan_chunks.py", *size, "--image", n)
        run("gen_plt_targets.py", "--image", n)
        run("lift_chunks.py", "prep", "--image", n)


def lift(args):
    import portconf as c
    for n in c.TARGETS:
        run("lift_chunks.py", "run", "all", "--image", n, *args)


def status():
    import portconf as c
    total = collections.Counter()
    for n in c.TARGETS:
        d = os.path.join(c.IRDIR, n)
        cs = glob.glob(os.path.join(d, "c[0-9]*"))
        have = lambda pat: sum(bool(glob.glob(os.path.join(x, pat))) for x in cs)
        failed = []
        for m in glob.glob(os.path.join(d, "c*/metrics*.json")):
            j = json.load(open(m)); total.update(j["stages"])
            if "failed" in j:
                failed.append(f"c{j['chunk']:02d} {j['failed']}")
        print(f"{n}: analysis {'yes' if os.path.exists(os.path.join(c.ANALYSIS, n, 'functions.json')) else 'NO'}, "
              f"{len(cs)} chunks, final IR {have('final.ll')}, objects O0 {have('*.o')} O1 {have('O1/*.o')} O2 {have('O2/*.o')}"
              + (f", FAILED {failed}" if failed else ""))
    for k, v in total.most_common(8):
        print(f"  {v:8.1f} s  {k}")


def main():
    cmd, args = (sys.argv[1] if len(sys.argv) > 1 else ""), sys.argv[2:]
    if cmd == "doctor":
        n = doctor(); print(f"{n} problem(s)"); sys.exit(1 if n else 0)
    if cmd == "status":
        return status()
    f = {"init": init, "analyze": analyze, "plan": plan, "lift": lift}.get(cmd)
    if not f:
        print(__doc__); sys.exit(2)
    f(args)


if __name__ == "__main__":
    main()
