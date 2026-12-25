"""Per-chunk constants for the lift passes (`from cdconf import *`), selected by environment (lift_chunks.py sets it):
  DF_IMAGE     = an image name from project.json (default: its main image)
  DF_CHUNK_DIR = build/ir/<image>/cNN
"""
import os
from elftools.elf.elffile import ELFFile
from portconf import CLANG, LLVM_AS, MAIN, ROOT, TARGETS, TOOLS

IMAGE = os.environ.get("DF_IMAGE", MAIN)
_T = TARGETS[IMAGE]
B = _T["B"]
BIN = _T["bin"]
IMGDIR = os.path.join(ROOT, "build/ir", IMAGE)
IRDIR = os.environ.get("DF_CHUNK_DIR") or os.path.join(IMGDIR, "NO_CHUNK_SET")
ANALYSIS = os.path.join(IRDIR, "analysis")
TEXT_LO, TEXT_HI = _T["exec_lo"], _T["exec_hi"]
PLT_LO, PLT_HI = _T["plt_lo"], _T["plt_hi"]

with open(BIN, "rb") as _f:
    _LOADS = [
        (s["p_vaddr"], s["p_vaddr"] + s["p_filesz"], s["p_offset"])
        for s in ELFFile(_f).iter_segments()
        if s["p_type"] == "PT_LOAD"
    ]


def rb(v):
    return B + v


def FILE_OFF(v):
    for lo, hi, off in _LOADS:
        if lo <= v < hi:
            return off + (v - lo)
    raise ValueError(f"VMA 0x{v:x} not in a PT_LOAD file range of {BIN}")
