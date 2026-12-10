"""Project constants for Alien Arena 7.71.3 (Debian bookworm amd64, contrib).
Import with: from aaconf import *
"""
import os

# High image base (in-app .so model on Android, above ART heap, below 39-bit VA limit)
B_AA = 0x2000000000       # alienarena (ET_DYN PIE)
IMPV_BASE = 0x2300000000  # Fake import VMA base: IMPV(k) = IMPV_BASE + 16*k
THUNK_BASE = 0x2400000000 # x86-callable thunk window (GL/GLX/AL dlsym + glXGetProcAddress)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # projects/alien-arena
EXT = os.path.join(ROOT, "originals/extracted")
BIN_AA = os.path.join(EXT, "usr/lib/games/alien-arena/alienarena")
BIN_WZ = BIN_AA  # legacy name used by copied scripts

ANALYSIS = os.path.join(ROOT, "analysis")
BUILD = os.path.join(ROOT, "build")
IRDIR = os.path.join(BUILD, "ir")
RUNDIR = os.path.join(BUILD, "run")
X86_ROOT = os.path.join(BUILD, "x86-root")
TOOLS = os.path.join(ROOT, "tools")
LLVM_AS = "llvm-as-14"
CLANG = "clang-14"

# alienarena link VMAs (ET_DYN base 0, rebased by +B_AA). PT_LOAD max end = 0x1e4930 + 0xbc344d0 = 0xbe18e00
AA_SPAN = 0xc000000
AA_EXEC_LO, AA_EXEC_HI = 0x14000, 0x18fa39
AA_TEXT_LO, AA_TEXT_HI = 0x14ea0, 0x18fa2f
AA_PLT_LO, AA_PLT_HI = 0x14020, 0x14ea0  # .plt (16B, 0x14020..0x14e90) + .plt.got (8B, 0x14e90..0x14ea0)
AA_ENTRY = 0x157e0

TARGETS = {
    "aa": {
        "name": "aa", "bin": BIN_AA, "B": B_AA, "img_lo": 0, "span": AA_SPAN,
        "exec_lo": AA_EXEC_LO, "exec_hi": AA_EXEC_HI, "text_lo": AA_TEXT_LO, "text_hi": AA_TEXT_HI,
        "plt_lo": AA_PLT_LO, "plt_hi": AA_PLT_HI,
    },
}


def rb(v, B=0):
    return B + v
