"""Project constants for Warzone 2100 4.3.3-3 (Debian bookworm amd64).
Import with: from wzconf import *
"""
import os

# High image bases (in-app .so model on Android, above ART heap, below 39-bit VA limit)
B_WZ = 0x2000000000       # warzone2100 (ET_DYN PIE)
B_STDCXX = 0x2100000000   # Debian bookworm libstdc++.so.6.0.30
B_GCC_S = 0x2200000000    # Debian bookworm libgcc_s.so.1
IMPV_BASE = 0x2300000000  # Fake import VMA base: IMPV(k) = IMPV_BASE + 16*k
THUNK_BASE = 0x2400000000 # x86-callable thunk window (SDL_DYNAPI + *GetProcAddress)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # projects/warzone2100
EXT = os.path.join(ROOT, "originals/extracted")
BIN_WZ = os.path.join(EXT, "usr/games/warzone2100")
BIN_STDCXX = os.path.join(ROOT, "originals/x86libs/libstdc++.so.6")
BIN_GCC_S = os.path.join(ROOT, "originals/x86libs/libgcc_s.so.1")

ANALYSIS = os.path.join(ROOT, "analysis")
BUILD = os.path.join(ROOT, "build")
IRDIR = os.path.join(BUILD, "ir")
RUNDIR = os.path.join(BUILD, "run")
X86_ROOT = os.path.join(BUILD, "x86-root")
TOOLS = os.path.join(ROOT, "tools")
MINI_LIFTER = os.path.join(TOOLS, "bin/mini_lifter")
LLVM_AS = "llvm-as-14"
CLANG = "clang-14"

# warzone2100 link VMAs (ET_DYN base 0, rebased by +B_WZ)
# PT_LOAD max end = 0xb69358 + 0x6cb0b8 = 0x1234410 -> span 0x1300000
WZ_SPAN = 0x1300000
WZ_EXEC_LO, WZ_EXEC_HI = 0x8c000, 0x86d689
WZ_TEXT_LO, WZ_TEXT_HI = 0x8f220, 0x86d67e
WZ_PLT_LO, WZ_PLT_HI = 0x8c020, 0x8f210  # .plt (0x8c020..0x8f0c0) + .plt.got (0x8f0c0..0x8f210)
WZ_ENTRY = 0xec250

# libstdc++.so.6.0.30 (Debian bookworm 12.2.0-14+deb12u1)
STDCXX_SPAN = 0x300000
STDCXX_EXEC_LO, STDCXX_EXEC_HI = 0x99000, 0x1995c9
STDCXX_TEXT_LO, STDCXX_TEXT_HI = 0x9d1d0, 0x1995be
STDCXX_PLT_LO, STDCXX_PLT_HI = 0x99020, 0x9d1c8

# libgcc_s.so.1 (Debian bookworm 12.2.0-14+deb12u1)
GCC_S_SPAN = 0x100000
GCC_S_EXEC_LO, GCC_S_EXEC_HI = 0x3000, 0x198d1
GCC_S_TEXT_LO, GCC_S_TEXT_HI = 0x3350, 0x198c5
GCC_S_PLT_LO, GCC_S_PLT_HI = 0x3020, 0x3348

TARGETS = {
    "wz": {
        "name": "wz",
        "bin": BIN_WZ,
        "B": B_WZ,
        "img_lo": 0,
        "span": WZ_SPAN,
        "exec_lo": WZ_EXEC_LO,
        "exec_hi": WZ_EXEC_HI,
        "text_lo": WZ_TEXT_LO,
        "text_hi": WZ_TEXT_HI,
        "plt_lo": WZ_PLT_LO,
        "plt_hi": WZ_PLT_HI,
    },
    "stdcxx": {
        "name": "stdcxx",
        "bin": BIN_STDCXX,
        "B": B_STDCXX,
        "img_lo": 0,
        "span": STDCXX_SPAN,
        "exec_lo": STDCXX_EXEC_LO,
        "exec_hi": STDCXX_EXEC_HI,
        "text_lo": STDCXX_TEXT_LO,
        "text_hi": STDCXX_TEXT_HI,
        "plt_lo": STDCXX_PLT_LO,
        "plt_hi": STDCXX_PLT_HI,
    },
    "gcc_s": {
        "name": "gcc_s",
        "bin": BIN_GCC_S,
        "B": B_GCC_S,
        "img_lo": 0,
        "span": GCC_S_SPAN,
        "exec_lo": GCC_S_EXEC_LO,
        "exec_hi": GCC_S_EXEC_HI,
        "text_lo": GCC_S_TEXT_LO,
        "text_hi": GCC_S_TEXT_HI,
        "plt_lo": GCC_S_PLT_LO,
        "plt_hi": GCC_S_PLT_HI,
    },
}


def _spike_target():
    b = os.path.join(BUILD, "spike", "spike_tri.x86_64")
    t = {
        "name": "spike",
        "bin": b,
        "B": B_WZ,
        "img_lo": 0,
        "span": 0x300000,
        "exec_lo": 0x9e220,
        "exec_hi": 0x1b90b0,
        "text_lo": 0x9e220,
        "text_hi": 0x1b813e,
        "plt_lo": 0x1b8170,
        "plt_hi": 0x1b90b0,
    }
    if os.path.exists(b):
        from elftools.elf.elffile import ELFFile
        with open(b, "rb") as fh:
            ef = ELFFile(fh)
            hi = max(s["p_vaddr"] + s["p_memsz"] for s in ef.iter_segments() if s["p_type"] == "PT_LOAD")
            ex = [s for s in ef.iter_segments() if s["p_type"] == "PT_LOAD" and (s["p_flags"] & 1)][0]
            txt = ef.get_section_by_name(".text")
            plts = [ef.get_section_by_name(n) for n in (".plt", ".plt.got", ".plt.sec")]
            plts = [s for s in plts if s is not None]
            t["span"] = (hi + 0xfff) & ~0xfff
            t["exec_lo"] = ex["p_vaddr"]
            t["exec_hi"] = ex["p_vaddr"] + ex["p_filesz"]
            t["text_lo"] = txt["sh_addr"]
            t["text_hi"] = txt["sh_addr"] + txt["sh_size"]
            t["plt_lo"] = min(s["sh_addr"] for s in plts)
            t["plt_hi"] = max(s["sh_addr"] + s["sh_size"] for s in plts)
    return t


TARGETS["spike"] = _spike_target()


def rb(v, B=0):
    return B + v
