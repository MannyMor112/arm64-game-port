"""Project configuration: every per-game constant the pipeline needs, read from <project>/project.json and the ELF files.

project.json (create it with `port.py init`):
  {"name": "mygame", "main": "mygame",
   "images": {"mygame": {"path": "originals/extracted/usr/games/mygame", "base": "0x2000000000"},
              "stdcxx": {"path": "originals/x86libs/libstdc++.so.6",     "base": "0x2100000000"}}}
Per image, `base` is the load bias B (0 for ET_EXEC images that stay at their link VMAs). Text, PLT and executable
ranges, entry and span are derived from the ELF; any of them can be overridden in the image's object as a hex string.
Optional top-level keys: impv_base, thunk_base, x86_root.
PORT_PROJECT=<dir> selects the project (default: the directory above scripts/).
"""
import json, os, platform, shutil
from elftools.elf.elffile import ELFFile

ROOT = os.path.abspath(os.environ.get("PORT_PROJECT") or os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CONFIG = os.path.join(ROOT, "project.json")


def foreign(path):
    """'' if the program runs without emulation, else what is wrong"""
    with open(os.path.realpath(path), "rb") as f:
        h = f.read(20)
    if h[:4] != b"\x7fELF":
        return ""                                   # script or wrapper
    want = {"aarch64": 183, "x86_64": 62}.get(platform.machine())
    got = int.from_bytes(h[18:20], "little")
    return "" if want in (None, got) else f"built for another CPU (ELF machine {got}): runs under emulation, or not at all (T34)"


def find_lifter():
    """$MINI_LIFTER, <project>/build/tools/mini_lifter_sel, then PATH."""
    p = os.path.join(ROOT, "build/tools/mini_lifter_sel")
    return os.environ.get("MINI_LIFTER") or (not os.access(p, os.X_OK) and shutil.which("mini_lifter_sel")) or p


def find_tool(name):
    """LLVM 14 tool: $LLVM14_BIN, <project>/tools/bin, <project>/tools/llvm14*/bin, then PATH.
    Broken links are skipped; on PATH a native build wins over one for another CPU, wherever it is listed."""
    dirs = [os.environ.get("LLVM14_BIN"), os.path.join(ROOT, "tools/bin")]
    tools = os.path.join(ROOT, "tools")
    if os.path.isdir(tools):
        dirs += [os.path.join(tools, d, "bin") for d in sorted(os.listdir(tools)) if d.startswith(("llvm14", "llvm-14"))]
    for d in filter(None, dirs):
        for n in (name + "-14", name):
            p = os.path.join(d, n)
            if os.access(p, os.X_OK):
                return p
    found = [p for p in (os.path.join(d, name + "-14") for d in os.environ.get("PATH", "").split(os.pathsep) if d)
             if os.path.isfile(p) and os.access(p, os.X_OK)]
    return next((p for p in found if not foreign(p)), found[0] if found else name + "-14")


def _int(v):
    return int(v, 0) if isinstance(v, str) else v


def derive(path):
    """Layout facts of one x86-64 ELF image (link VMAs)."""
    with open(path, "rb") as f:
        e = ELFFile(f)
        loads = [s for s in e.iter_segments() if s["p_type"] == "PT_LOAD"]
        ex = [s for s in loads if s["p_flags"] & 1]
        if len(ex) != 1:
            raise SystemExit(f"{path}: {len(ex)} executable PT_LOADs; the kit handles exactly one")
        sec = {s.name: (s["sh_addr"], s["sh_addr"] + s["sh_size"]) for s in e.iter_sections() if s["sh_addr"]}
        if ".text" not in sec:
            raise SystemExit(f"{path}: no .text section header; set text_lo/text_hi in project.json")
        plt = [r for n, r in sec.items() if n.startswith(".plt")]
        lo = loads[0]["p_vaddr"] & ~0xfff
        end = max(s["p_vaddr"] + s["p_memsz"] for s in loads)
        return {"exec_lo": ex[0]["p_vaddr"], "exec_hi": ex[0]["p_vaddr"] + ex[0]["p_filesz"],
                "text_lo": sec[".text"][0], "text_hi": sec[".text"][1],
                "plt_lo": min((r[0] for r in plt), default=0), "plt_hi": max((r[1] for r in plt), default=0),
                "img_lo": lo, "span": (end - lo + 0xfffff) & ~0xfffff, "entry": e.header["e_entry"]}


def _load():
    if not os.path.exists(CONFIG):
        raise SystemExit(f"no {CONFIG}: run `python3 scripts/port.py init NAME=path/to/binary` first")
    cfg = json.load(open(CONFIG))
    targets = {}
    for name, im in cfg["images"].items():
        path = os.path.join(ROOT, im["path"])
        if not os.path.exists(path):
            raise SystemExit(f"project.json: image {name}: {path} does not exist")
        t = derive(path)
        t.update({k: _int(v) for k, v in im.items() if k in t})
        t.update(name=name, bin=path, B=_int(im.get("base", 0)))
        targets[name] = t
    return cfg, targets


CFG, TARGETS = _load()
MAIN = CFG.get("main") or next(iter(TARGETS))
if MAIN not in TARGETS:
    raise SystemExit(f"project.json: main image {MAIN!r} is not in images")
BIN_MAIN = TARGETS[MAIN]["bin"]
IMPV_BASE = _int(CFG.get("impv_base", 0x2300000000))    # fake import VMAs: IMPV(k) = IMPV_BASE + 16*k
THUNK_BASE = _int(CFG.get("thunk_base", 0x2400000000))  # x86-callable GL/dlsym thunk window

ANALYSIS = os.path.join(ROOT, "analysis")
BUILD = os.path.join(ROOT, "build")
IRDIR = os.path.join(BUILD, "ir")
RUNDIR = os.path.join(BUILD, "run")
TOOLS = os.path.join(ROOT, "tools")
X86_ROOT = os.path.join(ROOT, CFG.get("x86_root", "build/x86-root"))
LLVM_AS = find_tool("llvm-as")
CLANG = find_tool("clang")
