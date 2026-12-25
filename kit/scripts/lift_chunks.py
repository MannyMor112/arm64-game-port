#!/usr/bin/env python3
"""Chunked lift driver. Plan first with plan_chunks.py (build/ir/<image>/chunks.json).
  lift_chunks.py prep [--image X]              per-chunk dirs c00..cNN with funclist.txt + analysis/ subsets, code.bin
  lift_chunks.py run all|0,3,7 [--image X] [--opt -O0|-O1|-O2] [--jobs N] [--keep] [--no-compile] [--force] [--strict]
Per chunk (references/02 s3b, s3c): lift (mini_lifter, selected ranges) -> the CHAIN passes in one process -> pass_jt
  + jt_check -> idiv -> f80 -> ea_index -> detectors + estack audit -> lift_split -> canon_asm -> pass_eh -> llvm-as
  -> opt_tag (-O2 and up) -> clang.
Speed: chunks run in parallel (--jobs, default from CPU count and free memory). IR is validated once, on the module that
  gets compiled. If anything fails, the chunk is redone with --strict: one process and one llvm-as per pass, intermediates
  kept, so the log names the pass that broke it.
Caching (<chunk>/state.json): final.ll is reused while the binary, the chunk's inputs and the pass scripts are
  unchanged; the object is reused while final.ll, the compile steps and the opt level are unchanged. A final.ll edited by
  hand or written by an older driver is used as it is, with a warning; --force rebuilds everything.
Writes <chunk>/metrics.json (seconds per stage) and <chunk>/chain.log.
"""
import argparse, bisect, concurrent.futures, glob, hashlib, json, os, subprocess, sys, time
S = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, S)
from portconf import ANALYSIS, CLANG, IRDIR, LLVM_AS, MAIN, ROOT, TARGETS
from elftools.elf.elffile import ELFFile

IMG = sys.argv[sys.argv.index("--image") + 1] if "--image" in sys.argv else MAIN
T = TARGETS[IMG]
B = T["B"]
DFIR = os.path.join(IRDIR, IMG)
with open(T["bin"], "rb") as _f:
    EXEC = [(g["p_vaddr"], g["p_filesz"], g["p_offset"]) for g in ELFFile(_f).iter_segments()
            if g["p_type"] == "PT_LOAD" and g["p_flags"] & 1][0]     # the R E PT_LOAD (vaddr, filesz, offset)
CHAIN = ["pass_chunkfix.py", "pass_merge.py", "pass_cfrepair.py", "pass_ab.py", "fix_tailjmp_push.py", "pass_c.py",
         "pass_d.py", "fix_repstr.py", "pass_e.py", "fix_movsx32.py", "pass_tls.py", "pass_f.py",
         "fix_shadow_labels.py", "pass_jtlabels.py"]
FINISH = ["pass_jt.py", "jt_check.py", "fix_idiv_sext.py", "fix_f80_double.py", "fix_ea_index.py"]
COMPILE = ["lift_split.py", "canon_asm.py", "pass_eh.py", "opt_tag.py"]
SHARED = ["lift_common.py", "cdconf.py", "portconf.py", "run_passes.py"]
MB_PER_JOB = 2500       # peak seen on ~1.5 MB code chunks: about 2 GB (clang; the Python chain on the largest functions)

def cdir(k): return os.path.join(DFIR, f"c{k:02d}")

def prep():
    plan = json.load(open(os.path.join(DFIR, "chunks.json")))
    data = open(T["bin"], "rb").read()
    code = os.path.join(DFIR, "code.bin")
    open(code, "wb").write(data[EXEC[2]:EXEC[2] + EXEC[1]])          # R E PT_LOAD, lifted at B + its vaddr
    rng = []                                                        # (start, end, chunk)
    for ch in plan["chunks"]:
        d = cdir(ch["id"]); os.makedirs(os.path.join(d, "analysis"), exist_ok=True)
        with open(os.path.join(d, "funclist.txt"), "w") as f:
            for s, e in ch["funcs"]:
                f.write(f"function_{B+int(s,16):x} {B+int(s,16):x} {B+int(e,16):x}\n")
                rng.append((int(s, 16), int(e, 16), ch["id"]))
        with open(os.path.join(d, "analysis/cold-groups.tsv"), "w") as f:
            f.write("# cold\tparent\n")
            for c, p in ch["cold"]:
                f.write(f"{c}\t{p}\n")
    rng.sort()
    rs = [r[0] for r in rng]
    def chunk_of(a):
        i = bisect.bisect_right(rs, a) - 1
        return rng[i][2] if i >= 0 and rng[i][0] <= a < rng[i][1] else None
    n = len(plan["chunks"])
    # insn-map + indirect-sites subsets (one pass over each file)
    for fname in ("insn-map.tsv", "indirect-sites.tsv"):
        outs = [open(os.path.join(cdir(k), "analysis", fname), "w") for k in range(n)]
        for l in open(os.path.join(ANALYSIS, IMG, fname)):
            if l.startswith("#"):
                for o in outs: o.write(l)
                continue
            a = int(l.split("\t", 1)[0], 16)
            k = chunk_of(a)
            if k is not None:
                outs[k].write(l)
        for o in outs: o.close()
    jt = json.load(open(os.path.join(ANALYSIS, IMG, "jump-tables.json")))
    # heuristic-bound tables (no cmp/ja in the binary): Stage A's length guess can run past the real table.
    # Truncate at the first target that is not an instruction start or not inside the function's group
    # (function + its cold fragment from the chunk plan).
    fr = {int(s, 16): int(e, 16) for ch in plan["chunks"] for s, e in ch["funcs"]}
    cold_of = {int(p, 16): int(c, 16) for ch in plan["chunks"] for c, p in ch["cold"]}
    starts_ok = set()
    for l in open(os.path.join(ANALYSIS, IMG, "insn-map.tsv")):
        if not l.startswith("#"):
            starts_ok.add(int(l.split("\t", 1)[0], 16))
    ntrunc = 0
    per = [[] for _ in range(n)]
    for t in jt["tables"]:
        k = chunk_of(int(t["site"], 16))
        if k is None:
            continue
        if t.get("truncated_at") is not None:     # table ran past its section in Stage A: not a real table
            ntrunc += 1
            continue                               # the site keeps the generic resolver tail (pass_c)
        if t.get("bound_source") == "heuristic":
            f0 = int(t["function"], 16); rngs = [(f0, fr[f0])]
            if f0 in cold_of: rngs.append((cold_of[f0], fr[cold_of[f0]]))
            good = 0
            for x in t["targets"]:
                a = int(x, 16)
                if a in starts_ok and any(lo <= a < hi for lo, hi in rngs): good += 1
                else: break
            if good < len(t["targets"]):
                ntrunc += 1
                t = dict(t, targets=t["targets"][:good], entries_int32=t["entries_int32"][:good], bound=hex(good),
                         unique_targets=sorted(set(t["targets"][:good]), key=lambda x: int(x, 16)), bad_targets=[])
            if good == 0:
                continue                                  # nothing usable: leave the site to the resolver/interpreter
        per[k].append(t)
    print(f"prep: heuristic jump tables truncated: {ntrunc}")
    for k in range(n):
        json.dump({**{x: jt[x] for x in jt if x != "tables"}, "count": len(per[k]), "tables": per[k]},
                  open(os.path.join(cdir(k), "analysis/jump-tables.json"), "w"))
    print(f"prep: {n} chunks; jump tables per chunk {[len(p) for p in per]}")

def digest(*items):
    """sha256 over file contents (paths that exist) and plain strings"""
    h = hashlib.sha256()
    for it in items:
        if os.path.isfile(it):
            h.update(os.path.basename(it).encode() + b"\0")
            with open(it, "rb") as f:
                for blk in iter(lambda: f.read(1 << 20), b""):
                    h.update(blk)
        else:
            h.update(it.encode() + b"\0")
    return h.hexdigest()


class Failed(Exception):
    pass


class Chunk:
    def __init__(self, k, a, lifter):
        self.k, self.a, self.lifter, self.d = k, a, lifter, cdir(k)
        self.env = dict(os.environ, DF_CHUNK_DIR=self.d, DF_IMAGE=IMG, MINI_LIFTER_SELECTED="1",
                        PYTHONDONTWRITEBYTECODE="1")
        self.state_path = self.p("state.json")
        self.state = json.load(open(self.state_path)) if os.path.exists(self.state_path) else {}
        self.m = {"chunk": k, "stages": {}}

    def p(self, f):
        return os.path.join(self.d, f)

    def save(self, **kv):
        self.state.update(kv)
        with open(self.state_path + ".tmp", "w") as f:
            json.dump(self.state, f, indent=1)
        os.replace(self.state_path + ".tmp", self.state_path)

    def step(self, name, args):
        self.log.write(f"\n== {name}: {' '.join(args)}\n"); self.log.flush()
        t = time.time()
        rc = subprocess.run(args, stdout=self.log, stderr=subprocess.STDOUT, env=self.env).returncode
        self.m["stages"][name] = round(self.m["stages"].get(name, 0) + time.time() - t, 1)
        if rc:
            raise Failed(f"{name} rc={rc}")

    def py(self, script, *args):
        self.step(" ".join([script] + [x for x in args if x == "--detect"]),
                  [sys.executable, "-I", os.path.join(S, script), *args])

    def lift(self, key):
        """dec.ll = decoder output; kept until final.ll is complete"""
        dec = self.p("dec.ll")
        if os.path.exists(dec) and not self.a.force and self.state.get("dec", key) == key:
            return
        self.step("lift", [self.lifter, os.path.join(DFIR, "code.bin"), hex(B + EXEC[0]), self.p("funclist.txt"),
                           dec + ".part"])
        os.replace(dec + ".part", dec)
        self.save(dec=key)

    def passes(self, strict):
        """dec.ll -> final.ll"""
        tmp = []
        if strict:
            src = "dec.ll"
            for i, script in enumerate(CHAIN):
                dst = f"s{i:02d}.{script[:-3]}.ll"
                self.py(script, self.p(src), self.p(dst)); tmp.append(dst); src = dst
        else:
            src = "s13.chain.ll"; tmp.append(src)
            self.py("run_passes.py", self.p("dec.ll"), self.p(src), *CHAIN)
        n = json.load(open(self.p("analysis/jump-tables.json")))["count"]
        self.py("pass_jt.py", "--expect", str(n), "--report", self.p("jt-report.json"), "--out", self.p("s14.jt.ll"), self.p(src))
        self.py("jt_check.py", self.p("s14.jt.ll"))
        self.py("fix_idiv_sext.py", self.p("s14.jt.ll"), self.p("s15.ll"))
        self.py("fix_f80_double.py", self.p("s15.ll"), self.p("s15.ll"))
        self.py("fix_ea_index.py", self.p("s15.ll"), self.p("s15.ll"))
        os.replace(self.p("s15.ll"), self.p("final.ll"))
        if not self.a.keep:
            for f in tmp + ["s14.jt.ll"]:
                os.remove(self.p(f))

    def gates(self):
        f = self.p("final.ll")
        for script, *opt in (["fix_idiv_sext.py", "--detect"], ["fix_detectors.py"], ["fix_movsx32.py", "--detect"],
                             ["fix_repstr.py", "--detect"]):
            self.py(script, *opt, f)
        # logged, not fatal: a chunk alone does not know the noreturn functions of the others (DF_NORETURN_FILE)
        env = dict(self.env, DF_NORETURN_FILE=os.path.join(DFIR, "noreturn-fns.txt"), DF_NORETURN_EMIT=self.p("noreturn.txt"))
        self.log.write("\n== check_estack.py (non-fatal per chunk)\n"); self.log.flush()
        r = subprocess.run([sys.executable, "-I", os.path.join(S, "check_estack.py"), f], stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, env=env)
        self.log.write(r.stdout); self.m["estack"] = r.stdout.splitlines()[0] if r.stdout else "?"
        self.save(estack=self.m["estack"])

    def compile(self, obj):
        mod, opt = self.p("mod0.ll"), self.a.opt
        # register bank externalization + declaration hygiene + aarch64 datalayout, one module per chunk
        self.py("lift_split.py", self.p("final.ll"), "1")
        self.py("canon_asm.py", mod)
        self.py("pass_eh.py", mod)
        if opt not in ("-O0", "-O1"):
            self.py("opt_tag.py", mod, mod)
        self.step("llvm-as", [LLVM_AS, mod, "-o", "/dev/null"])
        if self.a.no_compile:
            return
        os.makedirs(os.path.dirname(obj), exist_ok=True)
        self.step("clang", [CLANG, "--target=aarch64-linux-gnu", "-fPIC", opt, "-Wno-override-module", "-c", mod,
                            "-o", obj + ".part"])
        os.replace(obj + ".part", obj)
        self.m["obj_bytes"] = os.path.getsize(obj)
        if not self.a.keep:
            os.remove(mod)

    def attempt(self, strict):
        a, final = self.a, self.p("final.ll")
        if strict:
            self.env.pop("RECOMP_DEFER_VERIFY", None)
        else:
            self.env["RECOMP_DEFER_VERIFY"] = "1"
        scripts = lambda names: [os.path.join(S, n) for n in names]
        inputs = [os.path.join(DFIR, "code.bin"), self.p("funclist.txt")]
        dec_key = digest(*inputs, hex(B + EXEC[0]))
        final_key = digest(dec_key, T["bin"], *sorted(glob.glob(self.p("analysis/*"))), *scripts(CHAIN + FINISH + SHARED))
        have = os.path.exists(final) and not a.force
        note = ""
        if have and self.state.get("final_sha") != digest(final):
            note = " [final.ll was edited or comes from an older driver: used as is, --force rebuilds it]"
        elif have and self.state.get("final") != final_key:
            have = False                            # an input or a pass changed
        if not have:
            self.lift(dec_key)
            self.passes(strict)
            self.save(final=final_key, final_sha=digest(final), obj={}, gates=None)
        self.m["final_ll_bytes"] = os.path.getsize(final)
        gate_key = digest(final, *scripts(["check_estack.py", "fix_detectors.py", "fix_movsx32.py", "fix_repstr.py",
                                           "fix_idiv_sext.py"] + SHARED))
        if self.state.get("gates") != gate_key:
            self.gates()
            self.save(gates=gate_key)
        self.m["estack"] = self.state.get("estack")
        obj = self.p(f"{IMG}_c{self.k:02d}.o") if a.opt == "-O0" else self.p(f"{a.opt.lstrip('-')}/{IMG}_c{self.k:02d}.o")
        lsda = os.path.join(ANALYSIS, IMG)
        obj_key = digest(final, a.opt, CLANG, *scripts(COMPILE + SHARED), os.path.join(S, "../src/globals.ll"),
                         os.path.join(lsda, "lsda-catches.json"), os.path.join(lsda, "sjlj-funcs.txt"), T["bin"])
        objs = self.state.get("obj") or {}
        if a.no_compile or a.force or not os.path.exists(obj) or objs.get(a.opt) != obj_key:
            self.compile(obj)
            if not a.no_compile:
                self.save(obj=dict(objs, **{a.opt: obj_key}))
        if not a.keep and os.path.exists(self.p("dec.ll")):
            os.remove(self.p("dec.ll"))
        return note

    def run(self):
        a = self.a
        with open(self.p("chain.log"), "a") as self.log:
            try:
                try:
                    note = self.attempt(a.strict)
                except Failed as e:
                    if a.strict or str(e).startswith("lift "):      # a retry cannot locate a decoder failure
                        raise
                    print(f"c{self.k:02d}: {e}; redoing the chunk pass by pass to locate it", flush=True)
                    final = self.p("final.ll")
                    if os.path.exists(final) and self.state.get("final_sha") == digest(final) and os.path.exists(self.p("dec.ll")):
                        os.remove(final)            # generated by us, and dec.ll is still here to rebuild it from
                    a = self.a = argparse.Namespace(**dict(vars(a), strict=True, keep=True, force=False))
                    note = self.attempt(True)
            except Failed as e:
                self.m["failed"] = str(e)
                print(f"c{self.k:02d}: FAILED at {e} (see {self.d}/chain.log)", flush=True)
                return False
            finally:
                if self.m["stages"]:
                    with open(self.p("metrics.json" if a.opt == "-O0" else f"metrics{a.opt}.json"), "w") as f:
                        json.dump(self.m, f, indent=1)
        print(f"c{self.k:02d}: OK {json.dumps(self.m['stages']) if self.m['stages'] else 'up to date'}{note}", flush=True)
        return True


def default_jobs():
    mb = 1 << 20
    for l in open("/proc/meminfo"):
        if l.startswith("MemAvailable:"):
            mb = int(l.split()[1]) // 1024
    return max(1, min(os.cpu_count() or 1, mb // MB_PER_JOB))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["prep", "run"])
    ap.add_argument("ids", nargs="?", default="all")
    ap.add_argument("--image", default=MAIN)
    ap.add_argument("--opt", default="-O0")
    ap.add_argument("--jobs", type=int, default=0)
    for f in ("--keep", "--no-compile", "--force", "--strict"):
        ap.add_argument(f, action="store_true")
    argv = sys.argv[1:]
    if "--opt" in argv:                             # argparse takes "-O1" for an option unless it is glued on
        i = argv.index("--opt"); argv[i:i + 2] = [f"--opt={argv[i + 1]}"]
    a = ap.parse_args(argv)
    if a.cmd == "prep":
        return prep()
    chunks = {c["id"]: c for c in json.load(open(os.path.join(DFIR, "chunks.json")))["chunks"]}
    ks = sorted(chunks) if a.ids == "all" else [int(x) for x in a.ids.split(",")]
    ks.sort(key=lambda k: -chunks[k]["code_bytes"])         # longest first keeps the last worker short
    lifter = os.environ.get("MINI_LIFTER") or os.path.join(ROOT, "build/tools/mini_lifter_sel")
    jobs = a.jobs or default_jobs()
    t = time.time()
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        ok = list(ex.map(lambda k: Chunk(k, a, lifter).run(), ks))
    bad = sorted(k for k, r in zip(ks, ok) if not r)
    print(f"{len(ks)} chunks, {jobs} jobs, {time.time() - t:.0f} s; failed chunks: {bad}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
