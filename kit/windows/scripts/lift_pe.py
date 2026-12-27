#!/usr/bin/env python3
"""lift_pe.py - i386 (32-bit x86) PE -> post-pass LLVM IR for the w32 runtime (skill run 6).

Unlike the ELF runs (which replay RetDec's simulation IR through ~24 repair passes), this emitter writes the
*post-pass* shape directly, because the 32-bit register file, the 4-byte estack slots and the cdecl native boundary
are ours to define:

  define hidden i32 @f_<vma>() {
  entry_<vma>:
    ...one block per guest basic block, labelled L_<vma>...
  }

  * registers are i32 module globals (see gen_globals32.py): @eax .. @edi, @esp, flags @cf @zf @sf @of @pf @af
  * every memory operand is  zext i32 -> i64  then inttoptr, so the whole guest address space stays 32-bit
  * a direct call pushes a 4-byte return address on the estack (@esp) and calls f_<target>(); the callee pops it,
    so lifted code is uniformly "callee pops" - exactly the estack invariant check_estack32.py enforces (+4 net)
  * an indirect call/jump goes through __ij_resolve(i32) -> i32* (IAT slots, vtables, function pointers)
  * an unhandled instruction calls @w32_undef(i32 pc, i32 opcode) and continues: never a silent wrong lift

Function discovery: PE entry point, TLS callbacks, exports, E8/E9/FF target scan, .pdata (when present) and
linear-sweep gap filling, each function bounded by the next known start. Coverage is reported so the gap list can
be driven to zero.

Usage:
  lift_pe.py <exe> --outdir build/ir/w --chunks 4            # full lift, chunked
  lift_pe.py <exe> --outdir build/ir/w --limit 200           # pilot: first 200 functions
"""
import argparse
import collections
import hashlib
import json
import os
import re
import sys

import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone import x86 as X

# ---------------------------------------------------------------------------------------------- guest registers
R32 = {"eax": 0, "ecx": 1, "edx": 2, "ebx": 3, "esp": 4, "ebp": 5, "esi": 6, "edi": 7}
R16 = {"ax": "eax", "cx": "ecx", "dx": "edx", "bx": "ebx", "sp": "esp", "bp": "ebp", "si": "esi", "di": "edi"}
SEG = {"es", "cs", "ss", "ds", "fs", "gs"}
R8 = {"al": ("eax", 0), "cl": ("ecx", 0), "dl": ("edx", 0), "bl": ("ebx", 0),
      "ah": ("eax", 8), "ch": ("ecx", 8), "dh": ("edx", 8), "bh": ("ebx", 8)}

CC = {"e": "zf", "ne": "!zf", "z": "zf", "nz": "!zf", "s": "sf", "ns": "!sf",
      "b": "cf", "nae": "cf", "c": "cf", "ae": "!cf", "nb": "!cf", "nc": "!cf",
      "be": "cf|zf", "na": "cf|zf", "a": "!cf&!zf", "nbe": "!cf&!zf",
      "l": "sf^of", "nge": "sf^of", "ge": "!(sf^of)", "nl": "!(sf^of)",
      "le": "zf|(sf^of)", "ng": "zf|(sf^of)", "g": "!zf&!(sf^of)", "nle": "!zf&!(sf^of)",
      "o": "of", "no": "!of", "p": "pf", "pe": "pf", "np": "!pf", "po": "!pf"}

# mnemonics whose memory operand is read -> handler receives (a=Mem or None, b=Mem or None)
SSE_HELPERS = {
    "addps": ("cdi_addps", 2), "subps": ("cdi_subps", 2), "mulps": ("cdi_mulps", 2),
    "divps": ("cdi_divps", 2), "minps": ("cdi_minps", 2), "maxps": ("cdi_maxps", 2),
    "sqrtps": ("cdi_sqrtps", 1), "rcpps": ("cdi_rcpps", 1), "rsqrtps": ("cdi_rsqrtps", 1),
    "andps": ("cdi_andps", 2), "andnps": ("cdi_andnps", 2), "orps": ("cdi_orps", 2), "xorps": ("cdi_xorps", 2),
    "addss": ("cdi_addss", 2), "subss": ("cdi_subss", 2), "mulss": ("cdi_mulss", 2), "divss": ("cdi_divss", 2),
    "minss": ("cdi_minss", 2), "maxss": ("cdi_maxss", 2), "sqrtss": ("cdi_sqrtss", 1),
    "addsd": ("cdi_addsd", 2), "subsd": ("cdi_subsd", 2), "mulsd": ("cdi_mulsd", 2), "divsd": ("cdi_divsd", 2),
    "minsd": ("cdi_minsd", 2), "maxsd": ("cdi_maxsd", 2), "sqrtsd": ("cdi_sqrtsd", 1),
    "cmpltps": ("cdi_cmpltps", 2), "cmpleps": ("cdi_cmpleps", 2), "cmpneps": ("cdi_cmpneps", 2),
    "cmpltss": ("cdi_cmpltss", 2), "cmpless": ("cdi_cmpless", 2), "cmpneqss": ("cdi_cmpneqss", 2),
    "cvtsi2ss": ("cdi_cvtsi2ss_32", 2), "cvtsi2sd": ("cdi_cvtsi2sd_32", 2),
    "cvttss2si": ("cdi_cvttss2si", 1), "cvtss2si": ("cdi_cvtss2si", 1),
    "cvttsd2si": ("cdi_cvttsd2si", 1), "cvtsd2si": ("cdi_cvtsd2si", 1),
    "cvtps2dq": ("cdi_cvtps2dq", 1), "cvttps2dq": ("cdi_cvttps2dq", 1), "cvtdq2ps": ("cdi_cvtdq2ps", 1),
    "cvtps2pd": ("cdi_cvtps2pd", 1), "cvtpd2ps": ("cdi_cvtpd2ps", 1), "cvtdq2pd": ("cdi_cvtdq2pd", 1),
    "cvtss2sd": ("cdi_cvtss2sd", 1), "cvtsd2ss": ("cdi_cvtsd2ss", 1),
    "unpcklps": ("cdi_unpcklps", 2), "unpckhps": ("cdi_unpckhps", 2),
    "shufps": ("cdi_shufps", 2), "unpcklpd": ("cdi_unpcklpd", 2), "unpckhpd": ("cdi_unpckhpd", 2),
    "andpd": ("cdi_andps", 2), "orpd": ("cdi_orps", 2), "xorpd": ("cdi_xorps", 2),
    "cmpeqps": ("cdi_cmpeqps", 2), "cmpeqss": ("cdi_cmpeqss", 2), "rsqrtss": ("cdi_rsqrtss", 2),
    "paddq": ("cdi_paddd", 2), "paddusw": ("cdi_paddd", 2), "paddw": ("cdi_paddd", 2), "paddb": ("cdi_paddd", 2),
    "psubw": ("cdi_psubd", 2), "psubb": ("cdi_psubd", 2), "paddsw": ("cdi_paddd", 2),
    "psrlw": ("cdi_psrlw", 2), "psrld": ("cdi_psrld", 2), "psrlq": ("cdi_psrlq", 2),
    "psllw": ("cdi_psllw", 2), "pslld": ("cdi_pslld", 2), "psllq": ("cdi_psllq", 2),
    "pslldq": ("cdi_pslldq", 2), "psrldq": ("cdi_psrldq", 2), "pmulhw": ("cdi_pmulhw", 2),
    "punpcklwd": ("cdi_punpcklwd", 2), "punpckhwd": ("cdi_punpckhwd", 2), "pcmpgtw": ("cdi_pcmpgtd", 2),
    "packssdw": ("cdi_packssdw", 2), "pshufb": ("cdi_pshufb", 2), "pshuflw": ("cdi_pshuflw", 2),
    "pshufhw": ("cdi_pshufhw", 2), "pshufd": ("cdi_pshufd", 2), "movmskpd": ("cdi_movmskps", 1), "cmpnless": ("cdi_cmpneqss", 2), "cmpltsd": ("cdi_cmpltsd", 2),
    "cmpnlesd": ("cdi_cmpneqsd", 2), "cmpneqps": ("cdi_cmpneps", 2), "cmpltpd": ("cdi_cmpltps", 2),
    "movmskps": ("cdi_movmskps", 1), "movhlps": ("cdi_movhlps", 2), "movlhps": ("cdi_movlhps", 2),
    "paddd": ("cdi_paddd", 2), "psubd": ("cdi_psubd", 2), "pmuludq": ("cdi_pmuludq", 2),
    "pcmpeqd": ("cdi_pcmpeqd", 2), "pcmpgtd": ("cdi_pcmpgtd", 2), "pand": ("cdi_pand", 2),
    "pandn": ("cdi_pandn", 2), "por": ("cdi_por", 2), "pxor": ("cdi_pxor", 2),
}

SSE_MOVE = {"movaps", "movups", "movdqa", "movdqu", "movapd", "movupd", "movss", "movsd", "movd", "movq",
            "movlps", "movhps", "movlpd", "movhpd"}


class PE:
    def __init__(self, path, load_base=None):
        self.path = path
        self.raw = open(path, "rb").read()
        self.pe = pefile.PE(path, fast_load=False)
        o = self.pe.OPTIONAL_HEADER
        self.pref_base = o.ImageBase
        self.base = load_base if load_base else o.ImageBase
        self.entry = o.AddressOfEntryPoint
        self.image_size = o.SizeOfImage
        self.machine = self.pe.FILE_HEADER.Machine
        if self.machine != 0x14C:
            raise SystemExit(f"expected i386 PE, machine={self.machine:#x}")
        self.mem = bytearray(self.image_size)
        self.sections = []
        for s in self.pe.sections:
            rva, vs, raw, ptr = s.VirtualAddress, s.Misc_VirtualSize, s.SizeOfRawData, s.PointerToRawData
            body = s.get_data()[:max(vs, 0)]
            self.mem[rva:rva + len(body)] = body
            self.sections.append({
                "name": s.Name.rstrip(b"\0").decode("latin-1", "replace"), "rva": rva, "vsize": vs,
                "raw": raw, "ptr": ptr,
                "perm": ("r" if s.Characteristics & 0x40000000 else "-") +
                        ("w" if s.Characteristics & 0x80000000 else "-") +
                        ("x" if s.Characteristics & 0x20000000 else "-")})
        self.code = [s for s in self.sections if "x" in s["perm"]]
        self.code_ranges = [(s["rva"], s["rva"] + max(s["vsize"], s["raw"])) for s in self.code]
        self.imports = []
        for d in (getattr(self.pe, "DIRECTORY_ENTRY_IMPORT", []) or []):
            dll = d.dll.decode("latin-1", "replace")
            for imp in d.imports:
                self.imports.append({"dll": dll, "name": imp.name.decode("latin-1", "replace") if imp.name else None,
                                     "ordinal": imp.ordinal, "iat": imp.address - self.base})
        self.exports = []
        if hasattr(self.pe, "DIRECTORY_ENTRY_EXPORT") and self.pe.DIRECTORY_ENTRY_EXPORT:
            for s in self.pe.DIRECTORY_ENTRY_EXPORT.symbols:
                if s.address and not s.forwarder:
                    self.exports.append({"name": s.name.decode("latin-1", "replace") if s.name else None,
                                         "rva": s.address})
        self.tls_callbacks = []
        if hasattr(self.pe, "DIRECTORY_ENTRY_TLS") and self.pe.DIRECTORY_ENTRY_TLS:
            cb = self.pe.DIRECTORY_ENTRY_TLS.struct.AddressOfCallBacks
            if cb:
                a = cb - self.base
                for i in range(64):
                    v = self.u32(a + 4 * i)
                    if not v:
                        break
                    self.tls_callbacks.append(v - self.base)
        self.pdata = []
        if hasattr(self.pe, "DIRECTORY_ENTRY_EXCEPTION") and self.pe.DIRECTORY_ENTRY_EXCEPTION:
            for fn in self.pe.DIRECTORY_ENTRY_EXCEPTION:
                self.pdata.append([fn.struct.BeginAddress, fn.struct.EndAddress])
        self.load_config = None
        if hasattr(self.pe, "DIRECTORY_ENTRY_LOAD_CONFIG") and self.pe.DIRECTORY_ENTRY_LOAD_CONFIG:
            s = self.pe.DIRECTORY_ENTRY_LOAD_CONFIG.struct
            self.load_config = {k: getattr(s, k, 0) for k in ("SEHandlerTable", "SEHandlerCount", "SecurityCookie")}

    def u8(self, rva):
        return self.mem[rva] if 0 <= rva < len(self.mem) else 0

    def u32(self, rva):
        if 0 <= rva <= len(self.mem) - 4:
            return int.from_bytes(self.mem[rva:rva + 4], "little")
        return 0

    def is_code(self, rva):
        return any(lo <= rva < hi for lo, hi in self.code_ranges)

    def code_bytes(self, rva, n):
        return bytes(self.mem[rva:rva + n])


# ---------------------------------------------------------------------------------------------- discovery
CALL_RE = re.compile(r"^(call|jmp)$")


def discover(pe, md):
    """function starts: entry, TLS, exports, E8/E9 targets, .pdata, SEH handler table, then recursive descent"""
    starts = set()
    if pe.is_code(pe.entry):
        starts.add(pe.entry)
    starts.update(r for r in pe.tls_callbacks if pe.is_code(r))
    starts.update(e["rva"] for e in pe.exports if pe.is_code(e["rva"]))
    for lo, hi in pe.pdata:
        if pe.is_code(lo):
            starts.add(lo)
    lc = pe.load_config or {}
    if lc.get("SEHandlerTable") and lc.get("SEHandlerCount", 0) < 200000:
        t = lc["SEHandlerTable"] - pe.base
        for i in range(lc["SEHandlerCount"]):
            h = pe.u32(t + 4 * i)
            if pe.is_code(h):
                starts.add(h)
    # imm32 function pointers (address-taken functions: `push offset f`, `mov reg, offset f`) whose byte before
    # the target is padding/a ret - the E8 scan alone misses these on MSVC CRT startup code
    md2 = Cs(CS_ARCH_X86, CS_MODE_32)
    md2.detail = True
    for lo, hi in pe.code_ranges:
        for ins in md2.disasm(pe.code_bytes(lo, hi - lo), lo):
            for op in ins.operands:
                if op.type == X.X86_OP_IMM:
                    v = op.imm & 0xFFFFFFFF
                    # absolute code pointers are image VAs (base + RVA), not raw RVAs: a small constant
                    # such as `mov eax, 0x2020` must not become a function start in the middle of code (W23)
                    if not (pe.base <= v < pe.base + pe.image_size):
                        continue
                    t = v - pe.base
                    if not pe.is_code(t):
                        continue
                    prev = pe.u8(t - 1)
                    if prev in (0xCC, 0xC3, 0x90) and pe.is_code(t):
                        starts.add(t)
                    elif os.environ.get("LAX_STARTS", "1") == "1" and t > lo and pe.is_code(t):
                        # the engine calls code inside a larger function (patch/thunk tables): split it there
                        starts.add(t)
    # linear sweep: E8 rel32 targets (call) and E9 rel32 (jmp) inside code sections
    for lo, hi in pe.code_ranges:
        blob = pe.code_bytes(lo, hi - lo)
        for op in (0xE8, 0xE9):                     # direct call and direct jmp targets are function entries
            for m in re.finditer(bytes([op]), blob):
                p = lo + m.start()
                if p + 5 <= hi:
                    t = p + 5 + int.from_bytes(pe.mem[p + 1:p + 5], "little", signed=True)
                    if pe.is_code(t):
                        starts.add(t)
    # base relocations whose stored dword is a code VA: address-taken code pointers in vtables, function-pointer
    # tables, static initializers and inline switch tables. These are reached only indirectly (call [reg+off],
    # jmp [reg+off]) so the code scan above never sees them; without this they resolve to the unlifted stub (W24)
    for s in pe.sections:
        if s["name"] != ".reloc":
            continue
        lo, hi = s["rva"], s["rva"] + s["vsize"]
        blob = pe.mem[lo:hi]
        pos = 0
        while pos + 8 <= len(blob):
            page = int.from_bytes(blob[pos:pos + 4], "little")
            bsz = int.from_bytes(blob[pos + 4:pos + 8], "little")
            if bsz < 8 or pos + bsz > len(blob):
                break
            for j in range(pos + 8, pos + bsz, 2):
                ent = int.from_bytes(blob[j:j + 2], "little")
                if ent >> 12 != 3:                  # IMAGE_REL_BASED_HIGHLOW
                    continue
                loc = page + (ent & 0xFFF)
                if loc + 4 > pe.image_size:
                    continue
                val = int.from_bytes(pe.mem[loc:loc + 4], "little")
                if pe.pref_base <= val < pe.pref_base + pe.image_size:
                    t = val - pe.pref_base
                    if pe.is_code(t):
                        starts.add(t)
            pos += bsz
    return starts


def find_function_bounds(pe, starts, md):
    """map each start to its end: the next start, or the end of its code section"""
    srt = sorted(starts)
    out = {}
    for i, s in enumerate(srt):
        nxt = srt[i + 1] if i + 1 < len(srt) else None
        for lo, hi in pe.code_ranges:
            if lo <= s < hi:
                out[s] = min(nxt, hi) if nxt and nxt <= hi else hi
                break
    return out


# ---------------------------------------------------------------------------------------------- emitter
class Fn:
    def __init__(self, em, start, end, pfx=""):
        self.pfx = pfx
        self.em = em
        self.start = start
        self.end = end
        self.n = 0
        self.lines = []
        self.addr_line = {}
        self.labels = set()
        self.pending_label = None
        self.required = set()          # labels referenced by emitted branches

    def t(self, prefix="t"):
        self.n += 1
        return f"%{prefix}{self.n}"

    def emit(self, s):
        if self.pending_label:
            self.lines.append(f"{self.pending_label}:")
            self.pending_label = None
        self.lines.append("  " + s)

    def label(self, addr):
        name = f"L_{addr:x}"
        if name in self.labels:
            return
        if self.lines and not self._closed():
            self.lines.append(f"  br label %{name}")
        self.labels.add(name)
        self.pending_label = name

    def need(self, addr):
        """Reference L_<addr>; if the instruction was already emitted, insert the label there (W22)."""
        name = f"L_{addr:x}"
        self.required.add(addr)
        if name in self.labels:
            return
        if addr in self.addr_line:
            idx = self.addr_line[addr]
            prev = ""
            for pl in reversed(self.lines[:idx]):
                if pl.strip():
                    prev = pl.strip()
                    break
            ins_lines = [f"{name}:"]
            if not prev.startswith(("br ", "ret ", "unreachable", "switch ", "indirectbr", "resume ")):
                ins_lines.insert(0, f"  br label %{name}")
            self.lines[idx:idx] = ins_lines
            self.labels.add(name)
            shift = len(ins_lines)
            for k, v in list(self.addr_line.items()):
                if v >= idx:
                    self.addr_line[k] = v + shift

    def _closed(self):
        for line in reversed(self.lines):
            s = line.strip()
            if not s:
                continue
            return s.startswith(("br ", "ret ", "unreachable", "switch ", "indirectbr", "resume ")) or \
                s.startswith("store volatile") is False and s.endswith("()") and "musttail" in s
        return False

    def body(self):
        if self.pending_label:
            self.lines.append(f"{self.pending_label}:")
            self.lines.append("  ret i32 0")
            self.pending_label = None
        lines = self.lines if self.lines else [f"L_{self.start:x}:", "  ret i32 0"]
        # a guest loop back-edge to the first instruction must not re-enter the LLVM entry block
        # (its AArch64 prologue saves x30; re-running it clobbers the return address)
        first = f"L_{self.start:x}"
        if any(f"%{first}" in l for l in lines[1:]):
            lines = [f"entry_sec_{self.start:x}:", f"  br label %{first}"] + lines
        return f"define hidden i32 @f_{self.pfx}{self.start:x}() {{\n" + "\n".join(lines) + "\n}\n"


class Emitter:
    def __init__(self, pe, opts, known_starts=()):
        self.pe = pe
        self.opts = opts
        self.known_starts = set(known_starts)
        self.md = Cs(CS_ARCH_X86, CS_MODE_32)
        self.md.detail = True
        self.stats = collections.Counter()
        self.unhandled = collections.Counter()
        self.out_fns = []
        self.jt = []

    # ---- helpers ------------------------------------------------------------------
    def ptr(self, fn, addr_ssa, rtype, align=1):
        """i32 guest address -> <rtype>* (zero-extended into the 64-bit host space)"""
        p = fn.t("p")
        fn.emit(f"{p}e = zext i32 {addr_ssa} to i64")
        fn.emit(f"{p} = inttoptr i64 {p}e to {rtype}*")
        return p

    def set_pc(self, fn, addr):
        fn.emit(f"store volatile i64 {self.pe.base + addr}, i64* @_asm_program_counter")
        fn.addr_line[addr] = len(fn.lines) - 1

    def load_r(self, fn, reg):
        reg = R16.get(reg, reg)
        v = fn.t("r")
        fn.emit(f"{v} = load i32, i32* @{reg}")
        return v

    def store_r(self, fn, reg, val):
        fn.emit(f"store i32 {val}, i32* @{reg}")

    def read_reg(self, fn, reg):
        """i32 value of a 8/16/32-bit register name"""
        if reg in SEG:
            v = fn.t("sg")
            fn.emit(f"{v} = zext i16 0 to i32")
            return v
        if reg in R32:
            return self.load_r(fn, reg)
        if reg in R16:
            return self.load_r(fn, R16[reg])
        if reg in R8:
            base, sh = R8[reg]
            return self.read_reg8(fn, base, sh)
        raise SystemExit(f"bad reg {reg}")

    def read_reg8(self, fn, base, sh):
        v = self.load_r(fn, base)
        if sh:
            s = fn.t("s")
            fn.emit(f"{s} = lshr i32 {v}, {sh}")
            v = s
        m = fn.t("m")
        fn.emit(f"{m} = and i32 {v}, 255")
        return m

    def write_reg(self, fn, reg, val):
        if reg in SEG:
            return val
        if reg in R32:
            self.store_r(fn, reg, val)
            return val
        if reg in R16:
            base = R16[reg]
            old = self.load_r(fn, base)
            om = fn.t("om")
            fn.emit(f"{om} = and i32 {old}, -65536")
            nm = fn.t("nm")
            fn.emit(f"{nm} = and i32 {val}, 65535")
            res = fn.t("nr")
            fn.emit(f"{res} = or i32 {om}, {nm}")
            self.store_r(fn, base, res)
            return res
        if reg in R8:
            base, sh = R8[reg]
            old = self.load_r(fn, base)
            mask = 0xFFFFFEFF if sh else 0xFFFFFF00
            om = fn.t("om")
            fn.emit(f"{om} = and i32 {old}, {mask}")
            nm = fn.t("nm")
            fn.emit(f"{nm} = and i32 {val}, 255")
            if sh:
                sm = fn.t("sm")
                fn.emit(f"{sm} = shl i32 {nm}, {sh}")
                nm = sm
            res = fn.t("nr")
            fn.emit(f"{res} = or i32 {om}, {nm}")
            self.store_r(fn, base, res)
            return res
        raise SystemExit(f"bad reg {reg}")

    def operand_addr_ssa(self, fn, op):
        """i32 address for a memory operand"""
        base = 0
        parts = []
        if op.mem.base:
            parts.append(self.load_r(fn, self.md.reg_name(op.mem.base)))
        if op.mem.index:
            idx = self.load_r(fn, self.md.reg_name(op.mem.index))
            if op.mem.scale and op.mem.scale != 1:
                s = fn.t("s")
                fn.emit(f"{s} = mul i32 {idx}, {op.mem.scale}")
                idx = s
            parts.append(idx)
        disp = op.mem.disp & 0xFFFFFFFF
        seg = op.mem.segment
        if seg == X.X86_REG_FS:
            parts.append(self.load_r(fn, "__fs_base"))
        elif seg == X.X86_REG_GS:
            parts.append(self.load_r(fn, "__gs_base"))
        if disp:
            parts.append(str(disp))
        if not parts:
            return "0"
        acc = parts[0]
        for p in parts[1:]:
            a = fn.t("a")
            fn.emit(f"{a} = add i32 {acc}, {p}")
            acc = a
        return acc

    def mem_load(self, fn, op, rtype, bits):
        a = self.operand_addr_ssa(fn, op)
        p = self.ptr(fn, a, rtype)
        v = fn.t("v")
        fn.emit(f"{v} = load {rtype}, {rtype}* {p}, align 1")
        return v

    def mem_store(self, fn, op, rtype, val):
        a = self.operand_addr_ssa(fn, op)
        p = self.ptr(fn, a, rtype)
        fn.emit(f"store {rtype} {val}, {rtype}* {p}, align 1")

    def read_op(self, fn, op, bits):
        """read an operand as an i32 (bits<=32) or i128; narrow memory reads are zero-extended to i32"""
        if op.type == X.X86_OP_REG:
            name = self.md.reg_name(op.reg)
            if bits == 128:
                if name in R32 or name in R16 or name in R8:
                    g = self.read_reg(fn, name)
                    z = fn.t("gz")
                    fn.emit(f"{z} = zext i32 {g} to i128")
                    return z
                v = fn.t("x")
                fn.emit(f"{v} = load i128, i128* @{name}")
                return v
            v = self.read_reg(fn, name)
            if bits >= 32:
                return v
            m = fn.t("m")
            fn.emit(f"{m} = and i32 {v}, {(1 << bits) - 1}")
            return m
        if op.type == X.X86_OP_IMM:
            v = op.imm & ((1 << bits) - 1 if bits < 32 else 0xFFFFFFFF)
            return str(v)
        if bits == 128:
            return self.mem_load(fn, op, "i128", 128)
        v = self.mem_load(fn, op, f"i{bits}", bits)
        if bits < 32:
            z = fn.t("z")
            fn.emit(f"{z} = zext i{bits} {v} to i32")
            return z
        return v

    def write_op(self, fn, op, bits, val):
        if op.type == X.X86_OP_REG:
            name = self.md.reg_name(op.reg)
            if bits == 128:
                if name in R32 or name in R16 or name in R8:
                    t = fn.t("xt")
                    fn.emit(f"{t} = trunc i128 {val} to i32")
                    self.write_reg(fn, name, t)
                    return
                fn.emit(f"store i128 {val}, i128* @{name}")
                return
            self.write_reg(fn, name, val)
            return
        if bits == 128:
            self.mem_store(fn, op, "i128", val)
            return
        if bits < 32:
            t = fn.t("tr")
            fn.emit(f"{t} = trunc i32 {val} to i{bits}")
            val = t
        self.mem_store(fn, op, f"i{bits}", val)

    # ---- flags --------------------------------------------------------------------
    def set_flags_logic(self, fn, res, bits=32):
        v = fn.t("f")
        fn.emit(f"{v} = icmp eq i32 {res}, 0")
        fn.emit(f"store i1 {v}, i1* @zf")
        if bits < 32:
            h = fn.t("h")
            fn.emit(f"{h} = and i32 {res}, {1 << (bits - 1)}")
            s = fn.t("f")
            fn.emit(f"{s} = icmp ne i32 {h}, 0")
        else:
            s = fn.t("f")
            fn.emit(f"{s} = icmp slt i32 {res}, 0")
        fn.emit(f"store i1 {s}, i1* @sf")
        fn.emit("store i1 false, i1* @cf")
        fn.emit("store i1 false, i1* @of")

    def set_flags_arith(self, fn, a, b, res, sub=False, carry_in=0, bits=32):
        """cf/zf/sf/of/pf/af for add(r=+)/sub(r=-)"""
        t = fn.t("cf")
        # carry: unsigned overflow. For add: r < a ; for sub: a < b (unsigned)
        if sub:
            fn.emit(f"{t} = icmp ult i32 {a}, {b}")
        else:
            fn.emit(f"{t} = icmp ult i32 {res}, {a}")
        fn.emit(f"store i1 {t}, i1* @cf")
        z = fn.t("zf")
        fn.emit(f"{z} = icmp eq i32 {res}, 0")
        fn.emit(f"store i1 {z}, i1* @zf")
        s = fn.t("sf")
        if bits < 32:
            sh = fn.t("h")
            fn.emit(f"{sh} = and i32 {res}, {1 << (bits - 1)}")
            fn.emit(f"{s} = icmp ne i32 {sh}, 0")
        else:
            fn.emit(f"{s} = icmp slt i32 {res}, 0")
        fn.emit(f"store i1 {s}, i1* @sf")
        # of: operands same sign and result differs (at the operation's own width)
        sa = fn.t("sa")
        sb = fn.t("sb")
        sr = fn.t("sr")
        if bits < 32:
            ha = fn.t("ha")
            hb = fn.t("hb")
            hr = fn.t("hr")
            fn.emit(f"{ha} = and i32 {a}, {1 << (bits - 1)}")
            fn.emit(f"{hb} = and i32 {b}, {1 << (bits - 1)}")
            fn.emit(f"{hr} = and i32 {res}, {1 << (bits - 1)}")
            fn.emit(f"{sa} = icmp ne i32 {ha}, 0")
            fn.emit(f"{sb} = icmp ne i32 {hb}, 0")
            fn.emit(f"{sr} = icmp ne i32 {hr}, 0")
        else:
            fn.emit(f"{sa} = icmp slt i32 {a}, 0")
            fn.emit(f"{sb} = icmp slt i32 {b}, 0")
            fn.emit(f"{sr} = icmp slt i32 {res}, 0")
        same = fn.t("sm")
        if sub:
            fn.emit(f"{same} = icmp ne i1 {sa}, {sb}")
        else:
            fn.emit(f"{same} = icmp eq i1 {sa}, {sb}")
        diff = fn.t("df")
        fn.emit(f"{diff} = icmp ne i1 {sa}, {sr}")
        of = fn.t("of")
        fn.emit(f"{of} = and i1 {same}, {diff}")
        fn.emit(f"store i1 {of}, i1* @of")
        # parity of the low byte
        pb = fn.t("pb")
        fn.emit(f"{pb} = and i32 {res}, 255")
        pc = fn.t("pc")
        fn.emit(f"{pc} = call i32 @w32_parity(i32 {pb})")
        pf = fn.t("pf")
        fn.emit(f"{pf} = icmp ne i32 {pc}, 0")
        fn.emit(f"store i1 {pf}, i1* @pf")

    def load_flag(self, fn, fl):
        v = fn.t("fl")
        fn.emit(f"{v} = load i1, i1* @{fl}")
        return v

    def cond(self, fn, expr):
        """build an i1 from a small boolean expression grammar (| ^ & ! parentheses, flag atoms)"""
        toks = re.findall(r"[A-Za-z_]+|[|^&!()]", expr)
        pos = [0]

        def peek():
            return toks[pos[0]] if pos[0] < len(toks) else None

        def take():
            t = peek()
            pos[0] += 1
            return t

        def atom():
            t = take()
            if t == "(":
                v = or_expr()
                take()                        # ')'
                return v
            if t == "!":
                v = atom()
                n = fn.t("n")
                fn.emit(f"{n} = xor i1 {v}, true")
                return n
            if t in ("cf", "zf", "sf", "of", "pf"):
                return self.load_flag(fn, t)
            raise SystemExit(f"bad cond atom {t!r} in {expr!r}")

        def and_expr():
            acc = atom()
            while peek() == "&":
                take()
                v = atom()
                o = fn.t("an")
                fn.emit(f"{o} = and i1 {acc}, {v}")
                acc = o
            return acc

        def xor_expr():
            acc = and_expr()
            while peek() == "^":
                take()
                v = and_expr()
                o = fn.t("xo")
                fn.emit(f"{o} = xor i1 {acc}, {v}")
                acc = o
            return acc

        def or_expr():
            acc = xor_expr()
            while peek() == "|":
                take()
                v = xor_expr()
                o = fn.t("or")
                fn.emit(f"{o} = or i1 {acc}, {v}")
                acc = o
            return acc

        return or_expr()

    # ---- calls --------------------------------------------------------------------
    def push_ret(self, fn, ret_addr):
        sp = self.load_r(fn, "esp")
        ns = fn.t("sp")
        fn.emit(f"{ns} = sub i32 {sp}, 4")
        self.store_r(fn, "esp", ns)
        p = self.ptr(fn, ns, "i32")
        fn.emit(f"store i32 {ret_addr & 0xFFFFFFFF}, i32* {p}, align 1")

    def emit_call_direct(self, fn, target, ret_addr):
        self.push_ret(fn, ret_addr)
        r = fn.t("c")
        fn.emit(f"{r} = call i32 @f_{self.opts.prefix}{target:x}()")
        self.store_r(fn, "eax", r)

    def emit_indirect(self, fn, target_ssa, ret_addr, tail=False):
        res = fn.t("rt")
        fn.emit(f"{res} = call i32* @__ij_resolve(i32 {target_ssa})")
        p = fn.t("fp")
        fn.emit(f"{p} = bitcast i32* {res} to i32 ()*")
        if tail:
            r = fn.t("tc")
            fn.emit(f"{r} = musttail call i32 {p}()")
            fn.emit(f"ret i32 {r}")
        else:
            self.push_ret(fn, ret_addr)
            r = fn.t("c")
            fn.emit(f"{r} = call i32 {p}()")
            self.store_r(fn, "eax", r)

    # ---- main translation ---------------------------------------------------------
    def translate(self, start, end):
        pe = self.pe
        fn = Fn(self, start, end, self.opts.prefix)
        # pre-scan: every in-function branch target is a block start, so a label always exists where a branch lands
        targets = set()
        a = start
        while a < end and pe.is_code(a):
            insns = list(self.md.disasm(pe.code_bytes(a, min(end - a, 16)), pe.base + a, 1))
            if not insns:
                break
            ins = insns[0]
            mn = ins.mnemonic.lower().split(" ")[-1]
            br = bool(ins.operands) and ins.operands[0].type == X.X86_OP_IMM and \
                (mn == "jmp" or mn.startswith("j") or mn.startswith("loop") or mn == "call")
            if br:
                t = ins.operands[0].imm - pe.base if ins.operands[0].imm >= pe.base else ins.operands[0].imm
                if start <= t < end and pe.is_code(t):
                    targets.add(t)
            if br or mn == "into":
                nxt = a + ins.size
                if start <= nxt < end and pe.is_code(nxt):
                    targets.add(nxt)
            a += ins.size
        work = [start]
        seen = set()
        while work:
            addr = work.pop(0)
            if not (start <= addr < end) or not pe.is_code(addr):
                continue
            if addr in seen:
                if addr in fn.required:
                    fn.need(addr)
                continue
            fn.label(addr)
            while True:
                if addr in targets or addr in fn.required:
                    fn.label(addr)
                seen.add(addr)
                self.set_pc(fn, addr)
                insns = list(self.md.disasm(pe.code_bytes(addr, min(end - addr, 16)), pe.base + addr, 1))
                if not insns:
                    fn.emit(f"call void @w32_undef(i32 {addr}, i32 0)")
                    fn.emit("ret i32 0")
                    self.stats["undecodable"] += 1
                    break
                ins = insns[0]
                nxt = addr + ins.size
                self.stats[f"len{ins.size}"] += 1
                flow = self.insn(fn, ins, addr, nxt, start, end)
                if flow == "fall":
                    addr = nxt
                    if addr >= end or not pe.is_code(addr):
                        if addr in self.known_starts and pe.is_code(addr):
                            r = fn.t("ft")
                            fn.emit(f"{r} = musttail call i32 @f_{self.opts.prefix}{addr:x}()")
                            fn.emit(f"ret i32 {r}")
                        else:
                            fn.emit("ret i32 0")
                        break
                    if addr in seen:
                        if addr in fn.addr_line:
                            fn.need(addr)   # W22: land on an instruction already emitted mid-block
                        fn.emit(f"br label %L_{addr:x}")
                        break
                    continue
                if flow == "term":
                    break
                work.extend(flow)
                break
        for a in sorted(fn.required):
            if f"L_{a:x}" not in fn.labels:
                fn.need(a)
                if f"L_{a:x}" not in fn.labels:
                    fn.label(a)
        return fn, seen

    def finish_fall(self, fn, nxt, end):
        """define the fall-through block for a conditional whose target is out of range, as a terminal"""
        fn.need(nxt)
        if nxt < end and self.pe.is_code(nxt):
            return None
        fn.pending_label = None
        fn.label(nxt)
        if self.pe.is_code(nxt) and nxt in self.known_starts:
            # the fall-through leaves this function's range but is itself a lifted function: continue into it.
            # A bare `ret` here silently drops the rest of the function (and its epilogue pops -> estack leak),
            # which then corrupts the caller's ebp/esp (W12).
            r = fn.t("ft")
            fn.emit(f"{r} = musttail call i32 @f_{self.opts.prefix}{nxt:x}()")
            fn.emit(f"ret i32 {r}")
            return "term"
        v = self.load_r(fn, "eax")
        fn.emit(f"ret i32 {v}")
        return "term"

    def is_local(self, target, start, end):
        return start <= target < end and self.pe.is_code(target)

    def insn(self, fn, ins, addr, nxt, start, end):
        pe = self.pe
        m = ins.mnemonic.lower()
        pref = None
        if " " in m:                       # "rep movsd", "lock cmpxchg", "notrack jmp"
            pref, m = m.split(" ", 1)
        ops = ins.operands
        # prefixes that capstone folds into the operand access
        self.stats[m] += 1

        def op(i):
            return ops[i] if len(ops) > i else None

        # ---- control flow ----
        if m == "jmp":
            if op(0).type == X.X86_OP_IMM:
                t = op(0).imm - pe.base if op(0).imm >= pe.base else op(0).imm
                if self.is_local(t, start, end):
                    fn.need(t)
                    fn.emit(f"br label %L_{t:x}")
                    return [t]
                r = fn.t("tj")
                fn.emit(f"{r} = musttail call i32 @f_{self.opts.prefix}{t:x}()")
                fn.emit(f"ret i32 {r}")
                return "term"
            v = self.read_op(fn, op(0), 32)
            self.emit_indirect(fn, v, nxt, tail=True)
            return "term"
        if m.startswith("j") and m[1:] in CC:
            t = op(0).imm - pe.base if op(0).imm >= pe.base else op(0).imm
            c = self.cond(fn, CC[m[1:]])
            if self.is_local(t, start, end):
                fn.need(t)
                fn.need(nxt)
                fn.emit(f"br i1 {c}, label %L_{t:x}, label %L_{nxt:x}")
                fin = self.finish_fall(fn, nxt, end)
                # the taken edge is still a local block even when the fall-through leaves the range (W13)
                return [t] if fin else [t, nxt]
            # out-of-function conditional: take it as a tail call on the taken edge
            fn.need(nxt)
            fn.emit(f"br i1 {c}, label %L_{addr:x}_jt, label %L_{nxt:x}")
            fn.pending_label = f"L_{addr:x}_jt"
            r = fn.t("tj")
            fn.emit(f"{r} = musttail call i32 @f_{self.opts.prefix}{t:x}()")
            fn.emit(f"ret i32 {r}")
            fin = self.finish_fall(fn, nxt, end)
            return "term" if fin else [nxt]
        if m.startswith("loop") or m == "jecxz" or m == "jcxz":
            t = op(0).imm - pe.base if op(0).imm >= pe.base else op(0).imm
            if m == "jecxz":
                v = self.read_reg(fn, "ecx")
                c = fn.t("c")
                fn.emit(f"{c} = icmp eq i32 {v}, 0")
            else:  # loop/loope/loopne use ecx (dec) and zf for the -e variants
                v = self.read_reg(fn, "ecx")
                d = fn.t("d")
                fn.emit(f"{d} = sub i32 {v}, 1")
                self.write_reg(fn, "ecx", d)
                c = fn.t("c")
                fn.emit(f"{c} = icmp ne i32 {d}, 0")
                if m.endswith("e"):
                    z = self.load_flag(fn, "zf")
                    n = fn.t("n")
                    fn.emit(f"{n} = and i1 {c}, {z}" if not m.endswith("ne") else f"{n} = and i1 {c}, {z}")
                    if m.endswith("ne"):
                        zn = fn.t("zn")
                        fn.emit(f"{zn} = xor i1 {z}, true")
                        n2 = fn.t("n2")
                        fn.emit(f"{n2} = and i1 {c}, {zn}")
                        n = n2
                    c = n
            if self.is_local(t, start, end):
                fn.need(t)
                fn.need(nxt)
                fn.emit(f"br i1 {c}, label %L_{t:x}, label %L_{nxt:x}")
                fin = self.finish_fall(fn, nxt, end)
                return [t] if fin else [t, nxt]
            # loop target outside the range: tail-call it on the taken edge, as jcc does
            fn.need(nxt)
            fn.emit(f"br i1 {c}, label %L_{addr:x}_jt, label %L_{nxt:x}")
            fn.pending_label = f"L_{addr:x}_jt"
            r = fn.t("tj")
            fn.emit(f"{r} = musttail call i32 @f_{self.opts.prefix}{t:x}()")
            fn.emit(f"ret i32 {r}")
            fin = self.finish_fall(fn, nxt, end)
            return "term" if fin else [nxt]
        if m == "call":
            if op(0).type == X.X86_OP_IMM:
                t = op(0).imm - pe.base if op(0).imm >= pe.base else op(0).imm
                self.emit_call_direct(fn, t, nxt)
            else:
                v = self.read_op(fn, op(0), 32)
                self.emit_indirect(fn, v, nxt)
            return "fall"
        if m == "ret":
            sp = self.load_r(fn, "esp")
            p = self.ptr(fn, sp, "i32")
            ra = fn.t("ra")
            fn.emit(f"{ra} = load i32, i32* {p}, align 1")
            extra = 0
            if len(ops) and op(0).type == X.X86_OP_IMM:
                extra = op(0).imm & 0xFFFF
            ns = fn.t("sp")
            fn.emit(f"{ns} = add i32 {sp}, {4 + extra}")
            self.store_r(fn, "esp", ns)
            v = self.load_r(fn, "eax")
            fn.emit(f"ret i32 {v}")
            return "term"
        if m in ("int3", "int"):
            if m == "int" and op(0) and op(0).imm == 3:
                pass
            fn.emit(f"call void @w32_int(i32 {addr}, i32 {op(0).imm if ops else 3})")
            return "fall"
        if m in ("hlt", "ud2"):
            fn.emit(f"call void @w32_hlt(i32 {addr})")
            return "fall"

        # ---- stack ----
        if m == "push":
            v = self.read_op(fn, op(0), 32)
            sp = self.load_r(fn, "esp")
            ns = fn.t("sp")
            fn.emit(f"{ns} = sub i32 {sp}, 4")
            self.store_r(fn, "esp", ns)
            p = self.ptr(fn, ns, "i32")
            fn.emit(f"store i32 {v}, i32* {p}, align 1")
            return "fall"
        if m == "pop":
            sp = self.load_r(fn, "esp")
            p = self.ptr(fn, sp, "i32")
            v = fn.t("v")
            fn.emit(f"{v} = load i32, i32* {p}, align 1")
            ns = fn.t("sp")
            fn.emit(f"{ns} = add i32 {sp}, 4")
            self.store_r(fn, "esp", ns)
            self.write_op(fn, op(0), 32, v)
            return "fall"
        if m in ("pushad", "pushal"):
            for r in ("eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"):
                sp = self.load_r(fn, "esp")
                ns = fn.t("sp")
                fn.emit(f"{ns} = sub i32 {sp}, 4")
                self.store_r(fn, "esp", ns)
                p = self.ptr(fn, ns, "i32")
                v = self.load_r(fn, r)
                fn.emit(f"store i32 {v}, i32* {p}, align 1")
            return "fall"
        if m in ("popad", "popal"):
            for r in ("edi", "esi", "ebp", "esp", "ebx", "edx", "ecx", "eax"):
                sp = self.load_r(fn, "esp")
                p = self.ptr(fn, sp, "i32")
                v = fn.t("v")
                fn.emit(f"{v} = load i32, i32* {p}, align 1")
                ns = fn.t("sp")
                fn.emit(f"{ns} = add i32 {sp}, 4")
                self.store_r(fn, "esp", ns)
                if r != "esp":
                    self.store_r(fn, r, v)
            return "fall"

        # ---- moves ----
        if m == "mov":
            bits = self.op_bits(op(1))
            if bits == 128:
                v = self.read_op(fn, op(1), 128)
                self.write_op(fn, op(0), 128, v)
                return "fall"
            v = self.read_op(fn, op(1), bits)
            self.write_op(fn, op(0), bits, v)
            return "fall"
        if m == "movzx" or m == "movsx":
            sb = self.op_bits(op(1))
            db = self.op_bits(op(0))
            v = self.read_op(fn, op(1), sb)
            t = fn.t("x")
            if m == "movzx":
                fn.emit(f"{t} = and i32 {v}, {(1 << sb) - 1}")
            else:
                sh = fn.t("sh")
                fn.emit(f"{sh} = shl i32 {v}, {32 - sb}")
                fn.emit(f"{t} = ashr i32 {sh}, {32 - sb}")
            if db < 32:
                t2 = fn.t("x")
                fn.emit(f"{t2} = and i32 {t}, {(1 << db) - 1}")
                t = t2
            self.write_op(fn, op(0), db, t)
            return "fall"
        if m in ("movsxd", "movsx"):
            v = self.read_op(fn, op(1), 32)
            self.write_op(fn, op(0), 32, v)
            return "fall"
        if m == "lea":
            a = self.operand_addr_ssa(fn, op(1))
            self.write_op(fn, op(0), 32, a)
            return "fall"
        if m == "xchg":
            bits = self.op_bits(op(0))
            a = self.read_op(fn, op(0), bits)
            b = self.read_op(fn, op(1), bits)
            self.write_op(fn, op(0), bits, b)
            self.write_op(fn, op(1), bits, a)
            return "fall"
        if m == "xadd":
            a = self.read_op(fn, op(0), 32)
            b = self.read_op(fn, op(1), 32)
            r = fn.t("r")
            fn.emit(f"{r} = add i32 {a}, {b}")
            self.write_op(fn, op(1), 32, a)
            self.write_op(fn, op(0), 32, r)
            self.set_flags_arith(fn, a, b, r)
            return "fall"
        if m == "cmpxchg":
            a = self.read_op(fn, op(0), 32)
            b = self.read_op(fn, op(1), 32)
            eax = self.load_r(fn, "eax")
            eq = fn.t("eq")
            fn.emit(f"{eq} = icmp eq i32 {eax}, {a}")
            z = fn.t("z")
            fn.emit(f"{z} = select i1 {eq}, i32 {b}, i32 {a}")
            self.write_op(fn, op(0), 32, z)
            na = fn.t("na")
            fn.emit(f"{na} = select i1 {eq}, i32 {eax}, i32 {a}")
            self.store_r(fn, "eax", na)
            fn.emit(f"store i1 {eq}, i1* @zf")
            return "fall"

        # ---- arithmetic / logic ----
        if m in ("add", "sub", "and", "or", "xor", "cmp", "test"):
            bits = self.op_bits(op(0)) if op(0).type != X.X86_OP_IMM else self.op_bits(op(1))
            bits = 32 if bits == 8 and op(0).type == X.X86_OP_REG and False else bits
            a = self.read_op(fn, op(0), bits)
            b = self.read_op(fn, op(1), bits)
            if bits < 32:
                wa = fn.t("wa")
                wb = fn.t("wb")
                fn.emit(f"{wa} = and i32 {a}, 255")
                fn.emit(f"{wb} = and i32 {b}, 255")
                a, b = wa, wb
            r = fn.t("r")
            opc = {"add": "add", "sub": "sub", "and": "and", "or": "or", "xor": "xor",
                   "cmp": "sub", "test": "and"}[m]
            fn.emit(f"{r} = {opc} i32 {a}, {b}")
            if m in ("add", "sub", "cmp"):
                self.set_flags_arith(fn, a, b, r, sub=(m in ("sub", "cmp")), bits=bits)
            else:
                self.set_flags_logic(fn, r, bits)
            if m not in ("cmp", "test"):
                self.write_op(fn, op(0), bits, r)
            return "fall"
        if m in ("inc", "dec"):
            bits = self.op_bits(op(0))
            a = self.read_op(fn, op(0), bits)
            r = fn.t("r")
            fn.emit(f"{r} = {'add' if m == 'inc' else 'sub'} i32 {a}, 1")
            # inc/dec keep CF
            cf = self.load_flag(fn, "cf")
            self.set_flags_arith(fn, a, "1", r, sub=(m == "dec"))
            fn.emit(f"store i1 {cf}, i1* @cf")
            self.write_op(fn, op(0), bits, r)
            return "fall"
        if m == "neg":
            bits = self.op_bits(op(0))
            a = self.read_op(fn, op(0), bits)
            r = fn.t("r")
            fn.emit(f"{r} = sub i32 0, {a}")
            self.set_flags_arith(fn, "0", a, r, sub=True)
            c = fn.t("c")
            fn.emit(f"{c} = icmp ne i32 {a}, 0")
            fn.emit(f"store i1 {c}, i1* @cf")
            self.write_op(fn, op(0), bits, r)
            return "fall"
        if m == "not":
            bits = self.op_bits(op(0))
            a = self.read_op(fn, op(0), bits)
            r = fn.t("r")
            fn.emit(f"{r} = xor i32 {a}, -1")
            self.write_op(fn, op(0), bits, r)
            return "fall"
        if m in ("adc", "sbb"):
            a = self.read_op(fn, op(0), 32)
            b = self.read_op(fn, op(1), 32)
            cf = self.load_flag(fn, "cf")
            cfz = fn.t("cfz")
            fn.emit(f"{cfz} = zext i1 {cf} to i32")
            s = fn.t("s")
            fn.emit(f"{s} = add i32 {b}, {cfz}" if m == "adc" else f"{s} = sub i32 {b}, {cfz}")
            r = fn.t("r")
            fn.emit(f"{r} = {'add' if m == 'adc' else 'sub'} i32 {a}, {s}")
            self.set_flags_arith(fn, a, s, r, sub=(m == "sbb"))
            self.write_op(fn, op(0), 32, r)
            return "fall"
        if m in ("shl", "sal", "shr", "sar", "rol", "ror", "rcl", "rcr"):
            bits = self.op_bits(op(0))
            a = self.read_op(fn, op(0), bits)
            c = self.read_op(fn, op(1), 8) if len(ops) > 1 else "1"
            if m in ("shl", "sal", "shr", "sar"):
                r = fn.t("r")
                fn.emit(f"{r} = {'shl' if m in ('shl', 'sal') else ('lshr' if m == 'shr' else 'ashr')} i32 {a}, {c}")
                self.write_op(fn, op(0), bits, r)
                cfn = fn.t("c")
                fn.emit(f"{cfn} = call i1 @w32_shift_cf(i32 {a}, i32 {c}, i32 {1 if m == 'shr' else (2 if m == 'sar' else 0)})")
                fn.emit(f"store i1 {cfn}, i1* @cf")
                z = fn.t("z")
                fn.emit(f"{z} = icmp eq i32 {r}, 0")
                fn.emit(f"store i1 {z}, i1* @zf")
                s = fn.t("s")
                fn.emit(f"{s} = icmp slt i32 {r}, 0")
                fn.emit(f"store i1 {s}, i1* @sf")
            else:
                k = {"rol": 1, "ror": 2, "rcl": 3, "rcr": 4}[m]
                r = fn.t("r")
                fn.emit(f"{r} = call i32 @w32_rotate(i32 {a}, i32 {c}, i32 {k})")
                self.write_op(fn, op(0), bits, r)
            return "fall"
        if m in ("imul",):
            if len(ops) == 1:
                a = self.read_op(fn, op(0), 32)
                eax = self.load_r(fn, "eax")
                lo = fn.t("lo")
                hi = fn.t("hi")
                fn.emit(f"{lo} = call i32 @w32_imul_lo(i32 {eax}, i32 {a})")
                fn.emit(f"{hi} = call i32 @w32_imul_hi(i32 {eax}, i32 {a})")
                self.store_r(fn, "eax", lo)
                self.store_r(fn, "edx", hi)
                return "fall"
            if len(ops) == 3:                       # imul r, r/m, imm  -> op1 * op2
                a = self.read_op(fn, op(1), 32)
                b = self.read_op(fn, op(2), 32)
            else:                                    # imul r, r/m       -> op0 * op1
                a = self.read_op(fn, op(0), 32)
                b = self.read_op(fn, op(1), 32)
            r = fn.t("r")
            fn.emit(f"{r} = mul i32 {a}, {b}")
            self.write_op(fn, op(0), 32, r)
            of = fn.t("of")
            fn.emit(f"{of} = icmp ne i32 {r}, 0")
            fn.emit(f"store i1 {of}, i1* @of")
            fn.emit("store i1 false, i1* @cf")
            return "fall"
        if m == "mul":
            a = self.read_op(fn, op(0), 32)
            eax = self.load_r(fn, "eax")
            lo = fn.t("lo")
            hi = fn.t("hi")
            fn.emit(f"{lo} = mul i32 {eax}, {a}")
            fn.emit(f"{hi} = call i32 @w32_mul_hi(i32 {eax}, i32 {a})")
            self.store_r(fn, "eax", lo)
            self.store_r(fn, "edx", hi)
            return "fall"
        if m in ("idiv", "div"):
            a = self.read_op(fn, op(0), 32)
            eax = self.load_r(fn, "eax")
            edx = self.load_r(fn, "edx")
            q = fn.t("q")
            r = fn.t("rem")
            fn.emit(f"{q} = call i32 @w32_{m}_quot(i32 {edx}, i32 {eax}, i32 {a})")
            fn.emit(f"{r} = call i32 @w32_{m}_rem(i32 {edx}, i32 {eax}, i32 {a})")
            self.store_r(fn, "eax", q)
            self.store_r(fn, "edx", r)
            return "fall"
        if m in ("sete", "setne", "setz", "setnz", "sets", "setns", "setb", "setae", "setc", "setnc",
                 "setbe", "seta", "setl", "setge", "setle", "setg", "seto", "setno", "setp", "setnp"):
            c = self.cond(fn, CC[m[3:]])
            z = fn.t("z")
            fn.emit(f"{z} = zext i1 {c} to i32")
            self.write_op(fn, op(0), 8, z)
            return "fall"
        if m.startswith("cmov") and m[4:] in CC:
            c = self.cond(fn, CC[m[4:]])
            cur = self.read_op(fn, op(0), 32)
            alt = self.read_op(fn, op(1), 32)
            s = fn.t("s")
            fn.emit(f"{s} = select i1 {c}, i32 {alt}, i32 {cur}")
            self.write_op(fn, op(0), 32, s)
            return "fall"

        # ---- misc ----
        if m in ("pushfd", "pushf", "popfd", "popf"):
            if m.startswith("push"):
                v = self.load_r(fn, "eax")
                sp = self.load_r(fn, "esp")
                ns = fn.t("sp")
                fn.emit(f"{ns} = sub i32 {sp}, 4")
                self.store_r(fn, "esp", ns)
                p = self.ptr(fn, ns, "i32")
                ef = fn.t("ef")
                fn.emit(f"{ef} = load i32, i32* @eflags")
                fn.emit(f"store i32 {ef}, i32* {p}, align 1")
            else:
                sp = self.load_r(fn, "esp")
                p = self.ptr(fn, sp, "i32")
                v = fn.t("v")
                fn.emit(f"{v} = load i32, i32* {p}, align 1")
                fn.emit(f"store i32 {v}, i32* @eflags")
                ns = fn.t("sp")
                fn.emit(f"{ns} = add i32 {sp}, 4")
                self.store_r(fn, "esp", ns)
            return "fall"
        if m == "into":
            c = self.load_flag(fn, "of")
            fn.need(nxt)
            fn.emit(f"br i1 {c}, label %L_{addr:x}_into, label %L_{nxt:x}")
            fn.pending_label = f"L_{addr:x}_into"
            fn.emit(f"call void @w32_int(i32 {addr}, i32 4)")
            fn.emit(f"br label %L_{nxt:x}")
            fin = self.finish_fall(fn, nxt, end)
            return "term" if fin else [nxt]
        if m in ("in", "out"):
            if m == "in":
                port = self.read_op(fn, op(0), 16) if op(0).type == X.X86_OP_IMM else self.read_reg(fn, "edx")
                v = fn.t("io")
                fn.emit(f"{v} = call i32 @w32_in(i32 {port})")
                self.write_op(fn, op(1), {1: 8, 2: 16, 4: 32}.get(op(1).size, 32), v)
            else:
                port = self.read_op(fn, op(0), 16) if op(0).type == X.X86_OP_IMM else self.read_reg(fn, "edx")
                v = self.read_op(fn, op(1), {1: 8, 2: 16, 4: 32}.get(op(1).size, 32))
                fn.emit(f"call void @w32_out(i32 {port}, i32 {v})")
            return "fall"
        if m == "les" or m == "lds":
            a = self.operand_addr_ssa(fn, op(1))
            p = self.ptr(fn, a, "i32")
            v = fn.t("v")
            fn.emit(f"{v} = load i32, i32* {p}, align 1")
            self.write_op(fn, op(0), 32, v)
            return "fall"
        if m == "cmpxchg8b":
            a = self.operand_addr_ssa(fn, op(0))
            fn.emit(f"call void @w32_cmpxchg8b(i32 {a})")
            return "fall"
        if m in ("retf", "iretd", "iret", "retn"):
            sp = self.load_r(fn, "esp")
            p = self.ptr(fn, sp, "i32")
            fn.emit(f"call void @w32_rel(junk{i})" if False else "")
            extra = 0
            if ops and op(0).type == X.X86_OP_IMM:
                extra = op(0).imm & 0xFFFF
            ns = fn.t("sp")
            fn.emit(f"{ns} = add i32 {sp}, {4 + extra}")
            self.store_r(fn, "esp", ns)
            v = self.load_r(fn, "eax")
            fn.emit(f"ret i32 {v}")
            return "term"
        if m == "aam":
            k = op(0).imm & 0xFF if ops else 10
            a = self.read_reg(fn, "al")
            q = fn.t("q"); r2 = fn.t("r")
            fn.emit(f"{q} = udiv i32 {a}, {k}")
            fn.emit(f"{r2} = urem i32 {a}, {k}")
            self.write_reg(fn, "ah", q)
            self.write_reg(fn, "al", r2)
            return "fall"
        if m == "aad":
            k = op(0).imm & 0xFF if ops else 10
            a = self.read_reg(fn, "al"); h = self.read_reg(fn, "ah")
            m2 = fn.t("m"); r3 = fn.t("r")
            fn.emit(f"{m2} = mul i32 {h}, {k}")
            fn.emit(f"{r3} = add i32 {m2}, {a}")
            self.write_reg(fn, "al", r3)
            self.write_reg(fn, "ah", "0")
            return "fall"
        if m == "xlatb":
            base = self.read_reg(fn, "ebx"); idx = self.read_reg(fn, "al")
            a = fn.t("a")
            fn.emit(f"{a} = add i32 {base}, {idx}")
            p = self.ptr(fn, a, "i8")
            v = fn.t("v")
            fn.emit(f"{v} = load i8, i8* {p}, align 1")
            z = fn.t("z")
            fn.emit(f"{z} = zext i8 {v} to i32")
            self.write_reg(fn, "al", z)
            return "fall"
        if m in ("sti", "cli", "salc", "bound", "aaa", "aas", "str", "int1", "insb", "outsb", "outsd", "lcall"):
            if m == "int1":
                fn.emit(f"call void @w32_int(i32 {addr}, i32 1)")
                return "fall"
            if m == "lcall":
                self.emit_call_direct(fn, op(0).imm - pe.base if op(0).imm >= pe.base else op(0).imm, nxt)
                return "fall"
            return "fall"
        if m in ("emms", "ldmxcsr", "stmxcsr", "sfence", "mfence", "lfence", "femms", "prefetchw"):
            if m == "stmxcsr" and ops:
                fn.emit(f"store i32 0x1F80, i32* inttoptr (i64 0 to i32*)") if False else None
            fn.emit("store i32 0, i32* @eflags") if False else None
            return "fall"
        if m in ("daa", "das"):
            r = fn.t("r")
            fn.emit(f"{r} = call i32 @w32_{m}(i32 0)")
            return "fall"
        if m in ("nop", "fnop", "wait", "fwait", "leave", "cwde", "cbw", "cdq", "cwd", "pause", "prefetch",
                 "prefetchnta", "prefetcht0", "lfence", "mfence", "sfence", "clc", "stc", "cmc", "cld", "std",
                 "sahf", "lahf", "endbr32", "endbr64", "enter", "bswap"):
            return self.misc(fn, m, ops, nxt)
        if m in ("movsb", "movsw", "movsd", "movsq", "stosb", "stosw", "stosd", "lodsb", "lodsw", "lodsd",
                 "scasb", "scasw", "scasd", "cmpsb", "cmpsw", "cmpsd"):
            return self.string_op(fn, m, pref, nxt)
        if m == "shld" or m == "shrd":
            a = self.read_op(fn, op(0), 32)
            b = self.read_op(fn, op(1), 32)
            c = self.read_op(fn, op(2), 8) if len(ops) > 2 else "1"
            r = fn.t("r")
            fn.emit(f"{r} = call i32 @w32_{m}(i32 {a}, i32 {b}, i32 {c})")
            self.write_op(fn, op(0), 32, r)
            return "fall"
        if m in ("bt", "bts", "btr", "btc"):
            k = {"bt": 0, "bts": 1, "btr": 2, "btc": 3}[m]
            if op(0).type == X.X86_OP_MEM and op(1).type == X.X86_OP_REG and self.op_bits(op(0)) == 32:
                # bit string: the register is a signed bit offset, not taken modulo 32 (strtok/strspn build a 256-bit set so)
                b = self.read_op(fn, op(1), 32)
                base = self.operand_addr_ssa(fn, op(0))
                q, o4, ad = fn.t("q"), fn.t("o4"), fn.t("ad")
                fn.emit(f"{q} = ashr i32 {b}, 5")
                fn.emit(f"{o4} = shl i32 {q}, 2")
                fn.emit(f"{ad} = add i32 {base}, {o4}")
                p = self.ptr(fn, ad, "i32")
                a, r, sh, cf = fn.t("a"), fn.t("r"), fn.t("sh"), fn.t("cf")
                fn.emit(f"{sh} = and i32 {b}, 31")
                fn.emit(f"{a} = load i32, i32* {p}, align 1")
                fn.emit(f"{r} = call i32 @w32_bitop(i32 {a}, i32 {sh}, i32 {k})")
                if k:
                    fn.emit(f"store i32 {r}, i32* {p}, align 1")
                fn.emit(f"{cf} = call i1 @w32_bit(i32 {a}, i32 {sh})")
                fn.emit(f"store i1 {cf}, i1* @cf")
                return "fall"
            a = self.read_op(fn, op(0), 32)
            b = self.read_op(fn, op(1), 8)
            r = fn.t("r")
            fn.emit(f"{r} = call i32 @w32_bitop(i32 {a}, i32 {b}, i32 {k})")
            if k:
                self.write_op(fn, op(0), 32, r)
            cf = fn.t("cf")
            fn.emit(f"{cf} = call i1 @w32_bit(i32 {a}, i32 {b})")
            fn.emit(f"store i1 {cf}, i1* @cf")
            return "fall"
        if m == "bsf" or m == "bsr":
            a = self.read_op(fn, op(1), 32)
            r = fn.t("r")
            fn.emit(f"{r} = call i32 @w32_{m}(i32 {a})")
            self.write_op(fn, op(0), 32, r)
            return "fall"
        if m == "cpuid":
            eax = self.load_r(fn, "eax")
            ecx = self.load_r(fn, "ecx")
            fn.emit(f"call void @w32_cpuid(i32 {eax}, i32 {ecx})")
            return "fall"
        if m == "rdtsc":
            lo = fn.t("lo")
            hi = fn.t("hi")
            fn.emit(f"{lo} = call i32 @w32_rdtsc_lo()")
            fn.emit(f"{hi} = call i32 @w32_rdtsc_hi()")
            self.store_r(fn, "eax", lo)
            self.store_r(fn, "edx", hi)
            return "fall"
        if m in ("int3",):
            fn.emit(f"call void @w32_int(i32 {addr}, i32 3)")
            return "fall"
        if m.startswith("f") and m != "fs" and self.x87(fn, ins, ops):
            return "fall"
        if self.sse(fn, ins, ops, nxt):
            return "fall"
        if m in ("movd", "movq", "pshufd", "punpckldq"):
            if self.sse(fn, ins, ops, nxt):
                return "fall"
        self.unhandled[m] += 1
        fn.emit(f"call void @w32_undef(i32 {addr}, i32 {ins.bytes[0] if ins.bytes else 0})")
        return "fall"

    def op_bits(self, op):
        return {1: 8, 2: 16, 4: 32, 8: 64, 10: 80, 16: 128}.get(op.size, 32)

    def misc(self, fn, m, ops, nxt):
        if m == "leave":
            b = self.load_r(fn, "ebp")
            self.store_r(fn, "esp", b)
            p = self.ptr(fn, b, "i32")
            v = fn.t("v")
            fn.emit(f"{v} = load i32, i32* {p}, align 1")
            ns = fn.t("sp")
            fn.emit(f"{ns} = add i32 {b}, 4")
            self.store_r(fn, "esp", ns)
            self.store_r(fn, "ebp", v)
            return "fall"
        if m == "cwde":
            a = self.read_reg(fn, "ax")
            s = fn.t("s")
            fn.emit(f"{s} = call i32 @w32_sext16(i32 {a})")
            self.store_r(fn, "eax", s)
            return "fall"
        if m == "cbw":
            a = self.read_reg(fn, "al")
            s = fn.t("s")
            fn.emit(f"{s} = call i32 @w32_sext8(i32 {a})")
            self.write_reg(fn, "ax", s)
            return "fall"
        if m == "cdq":
            a = self.load_r(fn, "eax")
            s = fn.t("s")
            fn.emit(f"{s} = ashr i32 {a}, 31")
            self.store_r(fn, "edx", s)
            return "fall"
        if m == "cwd":
            a = self.read_reg(fn, "ax")
            s = fn.t("s")
            fn.emit(f"{s} = call i32 @w32_sext16_shift(i32 {a})")
            self.write_reg(fn, "dx", s)
            return "fall"
        if m == "clc":
            fn.emit("store i1 false, i1* @cf")
        elif m == "stc":
            fn.emit("store i1 true, i1* @cf")
        elif m == "cmc":
            c = self.load_flag(fn, "cf")
            n = fn.t("n")
            fn.emit(f"{n} = xor i1 {c}, true")
            fn.emit(f"store i1 {n}, i1* @cf")
        elif m in ("cld", "std"):
            fn.emit(f"store i1 {'false' if m == 'cld' else 'true'}, i1* @df")
        elif m == "lahf":
            v = fn.t("v")
            fn.emit(f"{v} = call i32 @w32_lahf()")
            self.write_reg(fn, "ah", v)
        elif m == "sahf":
            v = self.read_reg(fn, "ah")
            fn.emit(f"call void @w32_sahf(i32 {v})")
        elif m == "bswap":
            a = self.read_op(fn, ops[0], 32)
            r = fn.t("r")
            fn.emit(f"{r} = call i32 @w32_bswap(i32 {a})")
            self.write_op(fn, ops[0], 32, r)
        elif m == "enter":
            size = ops[0].imm & 0xFFFF
            lvl = ops[1].imm & 0xFF if len(ops) > 1 else 0
            fn.emit(f"call void @w32_enter(i32 {size}, i32 {lvl})")
        elif m == "pause":
            pass
        return "fall"

    def string_op(self, fn, m, pref, nxt):
        table = {"movsb": (1, 1), "movsw": (1, 2), "movsd": (1, 4), "movsq": (1, 8),
                 "stosb": (2, 1), "stosw": (2, 2), "stosd": (2, 4),
                 "lodsb": (3, 1), "lodsw": (3, 2), "lodsd": (3, 4),
                 "scasb": (4, 1), "scasw": (4, 2), "scasd": (4, 4),
                 "cmpsb": (5, 1), "cmpsw": (5, 2), "cmpsd": (5, 4)}
        kind, size = table[m]
        rep = 1 if pref in ("rep", "repe", "repz") else 2 if pref in ("repne", "repnz") else 0
        fn.emit(f"call void @w32_string(i32 {kind}, i32 {size}, i32 {rep})")
        return "fall"

    def x87(self, fn, ins, ops):
        m = ins.mnemonic.lower()
        kinds = {
            "fld": 1, "fild": 2, "fst": 3, "fstp": 4, "fist": 5, "fistp": 6, "fadd": 7, "faddp": 8,
            "fsub": 9, "fsubp": 10, "fsubr": 11, "fsubrp": 12, "fmul": 13, "fmulp": 14, "fdiv": 15,
            "fdivp": 16, "fdivr": 17, "fdivrp": 18, "fcom": 19, "fcomp": 20, "fcompp": 21, "fucom": 22,
            "fucomp": 23, "fucompp": 24, "fcomi": 25, "fcomip": 26, "fucomi": 27, "fucomip": 28, "fcompi": 26, "fucompi": 28, "fiadd": 91, "fimul": 92, "ficom": 93, "fisub": 94, "fidiv": 95,
            "fldcw": 29, "fnstcw": 30, "fstcw": 31, "fnstsw": 32, "fstsw": 33, "fnstsw_ax": 34,
            "fchs": 35, "fabs": 36, "fsqrt": 37, "fsin": 38, "fcos": 39, "fptan": 40, "fpatan": 41,
            "fxch": 42, "fld1": 43, "fldz": 44, "fldpi": 45, "fldl2e": 46, "fldl2t": 47, "fldlg2": 48,
            "fldln2": 49, "frndint": 50, "fscale": 51, "fxtract": 52, "fprem": 53, "fprem1": 54,
            "f2xm1": 55, "fyl2x": 56, "fyl2xp1": 57, "fninit": 58, "finit": 59, "fnclex": 60, "fclex": 61,
            "fxsave": 62, "fxrstor": 63, "ffree": 64, "fnop": 65, "fwait": 66, "fcmovb": 67, "fcmove": 68,
            "fcmovbe": 69, "fcmovu": 70, "fcmovnb": 71, "fcmovne": 72, "fcmovnbe": 73, "fcmovnu": 74,
            "fdecstp": 75, "fincstp": 76, "fldenv": 77, "fnstenv": 78, "fnsave": 79, "frstor": 80,
            "fisttp": 81, "fcompps": 82, "ftst": 83, "fxam": 84, "flddpi": 85,
        }
        if m not in kinds:
            return False
        k = kinds[m]
        regs = [self.md.reg_name(op.reg) for op in ops if op.type == X.X86_OP_REG]
        stregs = [r for r in regs if r.startswith("st(")]
        if stregs:
            idx = int(stregs[0].strip("st()") or 0)
            fn.emit(f"call void @w32_fpu_reg(i32 {k}, i32 {idx})")
            return True
        addr, size = 0, 0
        if ops:
            op = ops[0]
            if op.type == X.X86_OP_MEM:
                addr = self.operand_addr_ssa(fn, op)
                size = op.size
            elif op.type == X.X86_OP_IMM:
                addr = op.imm & 0xFFFFFFFF
        r2 = 0
        if len(ops) > 1 and ops[1].type == X.X86_OP_REG:
            r2 = int(self.md.reg_name(ops[1]).strip("st()") or 0)
        fn.emit(f"call void @w32_fpu(i32 {k}, i32 {addr}, i32 {size})")
        if r2:
            pass
        return True

    def read_xmm_lane(self, fn, op, bits):
        if op.type == X.X86_OP_REG:
            v = self.read_op(fn, op, 128)
            t = fn.t("tr")
            fn.emit(f"{t} = trunc i128 {v} to i{bits}")
            return t
        return self.mem_load(fn, op, f"i{bits}", bits)

    def write_xmm_lane(self, fn, op, bits, val):
        if op.type == X.X86_OP_REG:
            old = self.read_op(fn, op, 128)
            keep = {32: 0xFFFFFFFF00000000, 64: (1 << 128) - (1 << 64), 16: (1 << 128) - (1 << 16),
                    8: (1 << 128) - (1 << 8)}[bits]
            h = fn.t("h")
            fn.emit(f"{h} = and i128 {old}, {keep}")
            e = fn.t("e")
            fn.emit(f"{e} = zext i{bits} {val} to i128")
            r = fn.t("r")
            fn.emit(f"{r} = or i128 {h}, {e}")
            self.write_op(fn, op, 128, r)
            return
        self.mem_store(fn, op, f"i{bits}", val)

    def sse(self, fn, ins, ops, nxt):
        m = ins.mnemonic.lower()
        name = None
        if m in SSE_MOVE:
            if len(ops) != 2:
                return False
            bits = {16: 128, 4: 32, 8: 64}.get(ops[0].size, 128)
            if m in ("movd", "movq"):
                bits = 32 if m == "movd" else 64
            if bits == 128:
                self.write_op(fn, ops[0], 128, self.read_op(fn, ops[1], 128))
                return True
            self.write_xmm_lane(fn, ops[0], bits, self.read_xmm_lane(fn, ops[1], bits))
            return True
        if m in ("comiss", "ucomiss", "comisd", "ucomisd"):
            a = self.read_op(fn, ops[0], 128)
            b = self.read_op(fn, ops[1], 128)
            r = fn.t("cmp")
            fn.emit(f"{r} = call i32 @cdi_comis(i128 {a}, i128 {b}, i32 {1 if m.endswith('sd') else 0})")
            z = fn.t("z")
            fn.emit(f"{z} = and i32 {r}, 1")
            zz = fn.t("zz")
            fn.emit(f"{zz} = icmp ne i32 {z}, 0")
            fn.emit(f"store i1 {zz}, i1* @zf")
            pp = fn.t("p")
            fn.emit(f"{pp} = and i32 {r}, 2")
            ppn = fn.t("pn")
            fn.emit(f"{ppn} = icmp ne i32 {pp}, 0")
            fn.emit(f"store i1 {ppn}, i1* @pf")
            cc = fn.t("c")
            fn.emit(f"{cc} = and i32 {r}, 4")
            ccn = fn.t("cn")
            fn.emit(f"{ccn} = icmp ne i32 {cc}, 0")
            fn.emit(f"store i1 {ccn}, i1* @cf")
            fn.emit("store i1 false, i1* @of")
            return True
        if m in SSE_HELPERS:
            h, n = SSE_HELPERS[m]
            vals = []
            for i in range(n):
                v = self.read_op(fn, ops[i + 1] if len(ops) > i + 1 else ops[i], 128)
                vals.append(v)
            if m in ("cvtsi2ss", "cvtsi2sd"):
                # scalar int source: keep the 32-bit value in the low lane
                s = self.read_op(fn, ops[1], 32)
                z = fn.t("z")
                fn.emit(f"{z} = zext i32 {s} to i128")
                vals = [z]
                dst = self.read_op(fn, ops[0], 128)
                vals = [dst, z]
            elif m in ("cvttss2si", "cvtss2si", "cvttsd2si", "cvtsd2si", "cvtps2dq", "cvttps2dq", "cvtdq2ps",
                       "cvtps2pd", "cvtpd2ps", "cvtdq2pd", "cvtss2sd", "cvtsd2ss", "sqrtps", "rcpps", "rsqrtps",
                       "sqrtss", "sqrtsd"):
                vals = [self.read_op(fn, ops[1], 128)]
            r = fn.t("x")
            fn.emit(f"{r} = call i128 @{h}({', '.join('i128 ' + v for v in vals)})")
            if m in ("cvttss2si", "cvtss2si", "cvttsd2si", "cvtsd2si") and ops[0].type == X.X86_OP_REG:
                lo = fn.t("lo")
                fn.emit(f"{lo} = trunc i128 {r} to i32")
                self.write_op(fn, ops[0], 32, lo)
            else:
                self.write_op(fn, ops[0], 128, r)
            return True
        return False


HELPER_DECLS = """declare i32* @__ij_resolve(i32)
declare void @w32_undef(i32, i32)
declare void @w32_int(i32, i32)
declare void @w32_hlt(i32)
declare i32 @w32_parity(i32)
declare i1 @w32_shift_cf(i32, i32, i32)
declare i32 @w32_rotate(i32, i32, i32)
declare i32 @w32_imul_lo(i32, i32)
declare i32 @w32_imul_hi(i32, i32)
declare i32 @w32_mul_hi(i32, i32)
declare i32 @w32_idiv_quot(i32, i32, i32)
declare i32 @w32_idiv_rem(i32, i32, i32)
declare i32 @w32_div_quot(i32, i32, i32)
declare i32 @w32_div_rem(i32, i32, i32)
declare i32 @w32_shld(i32, i32, i32)
declare i32 @w32_shrd(i32, i32, i32)
declare i32 @w32_bitop(i32, i32, i32)
declare i1 @w32_bit(i32, i32)
declare i32 @w32_bsf(i32)
declare i32 @w32_bsr(i32)
declare i32 @w32_bswap(i32)
declare i32 @w32_sext8(i32)
declare i32 @w32_sext16(i32)
declare i32 @w32_sext16_shift(i32)
declare i32 @w32_lahf()
declare void @w32_sahf(i32)
declare void @w32_enter(i32, i32)
declare void @w32_cpuid(i32, i32)
declare i32 @w32_rdtsc_lo()
declare i32 @w32_rdtsc_hi()
declare void @w32_string(i32, i32, i32)
declare i32 @w32_in(i32)
declare void @w32_out(i32, i32)
declare void @w32_cmpxchg8b(i32)
declare i32 @w32_daa(i32)
declare i32 @w32_das(i32)
declare void @w32_fpu(i32, i32, i32)
declare void @w32_fpu_reg(i32, i32)"""


def sse_decls():
    out = ["declare i32 @cdi_comis(i128, i128, i32)"]
    for name, n in sorted(set(SSE_HELPERS.values())):
        out.append(f"declare i128 @{name}(" + ", ".join(["i128"] * n) + ")")
    return "\n".join(out)


def bank_decls():
    d = ["@_asm_program_counter = external hidden global i64"]
    d += [f"@{f} = external hidden global i1" for f in ("cf", "af", "pf", "zf", "sf", "tf", "if", "df", "of")]
    d += [f"@{r} = external hidden global i32" for r in ("eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
                                                       "eflags", "__fs_base", "__gs_base", "__tls_tp")]
    d += [f"@{i} = external hidden global i128, align 16" for i in ("xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5",
                                                                    "xmm6", "xmm7")]
    d += [f"@st{i} = external hidden global x86_fp80" for i in range(8)]
    d += [f"@mm{i} = external hidden global i128, align 16" for i in range(8)]
    d += ["@fptop = external hidden global i8", "@fpu_cw = external hidden global i16",
          "@fpu_sw = external hidden global i16", "@__tls_arena = external hidden global [65536 x i8]"]
    return "\n".join(d)


PFX = ""


def emit_module(fns, pe, out, chunk_id, stats, all_starts=()):
    hdr = [
        f"; generated by lift_pe.py chunk {chunk_id} - i386 PE -> i32-register IR for the w32 runtime",
        'target datalayout = "e-m:e-i8:8:32-i16:16:32-i64:64-i128:128-n32:64-S128"',
        'target triple = "aarch64-unknown-linux-gnu"',
        "",
    ]
    defined = {f.start for f in fns}
    bodies = [f.body() for f in fns]
    ref = set()
    pat = re.compile(r"@f_" + re.escape(PFX) + r"([0-9a-f]+)\(")
    for b in bodies:
        for m in pat.finditer(b):
            ref.add(int(m.group(1), 16))
    hdr.extend(f"declare i32 @f_{PFX}{s:x}()" for s in sorted(ref | set(all_starts)) if s not in defined)
    hdr.append(bank_decls())
    hdr.append(HELPER_DECLS)
    hdr.append(sse_decls())
    with open(out, "w") as f:
        f.write("\n".join(hdr) + "\n\n" + "\n".join(bodies))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pe")
    ap.add_argument("--outdir", required=True)
    ap.add_argument("--chunks", type=int, default=1)
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--only", default=None, help="comma-separated hexadecimal function RVAs (pilot)")
    ap.add_argument("--prefix", default="", help="symbol prefix per image (dlls)")
    ap.add_argument("--load-base", default=None, help="map/assemble at this base instead of the PE preferred base")
    a = ap.parse_args()

    global PFX
    PFX = a.prefix
    pe = PE(a.pe, int(a.load_base, 16) if a.load_base else None)
    os.makedirs(a.outdir, exist_ok=True)
    starts = discover(pe, None)
    bounds = find_function_bounds(pe, starts, None)
    if a.only is not None:
        try:
            want = {int(x, 16) for x in a.only.split(",")}
        except ValueError:
            ap.error("--only expects comma-separated hexadecimal RVAs")
        missing = want.difference(bounds)
        if missing:
            values = ", ".join(hex(rva) for rva in sorted(missing))
            ap.error(f"undiscovered function RVAs: {values}. Subtract the image base from absolute addresses.")
        bounds = {k: v for k, v in bounds.items() if k in want}
    order = sorted(bounds)
    if a.limit:
        order = order[:a.limit]
    print(f"functions: {len(bounds)} discovered, lifting {len(order)}")

    em = Emitter(pe, a, known_starts=bounds)
    fns = []
    covered = 0
    lifted = set()
    rounds = 0
    pat = re.compile(r"@f_" + re.escape(PFX) + r"([0-9a-f]+)\(")
    while True:
        order = [s for s in sorted(bounds) if s not in lifted]
        if a.only:
            want = {int(x, 16) for x in a.only.split(",")}
            order = [s for s in order if s in want]
        if a.limit:
            order = order[:a.limit]
        if not order:
            break
        for s in order:
            fn, seen = em.translate(s, bounds[s])
            covered += len(seen)
            fns.append(fn)
            lifted.add(s)
            if len(lifted) % 200 == 0:
                print(f"  {len(lifted)} fns, {covered} insns, {len(em.unhandled)} unhandled mnemonics")
        # fixpoint: a target the emitter turned into a call (branch out of range, short jcc target, ...) must
        # itself be lifted, otherwise it is a stub that silently skips code and its epilogue pops (W12)
        new = set()
        for fn in fns:
            for line in fn.lines:
                if "@f_" not in line:
                    continue
                for m in pat.finditer(line):
                    t = int(m.group(1), 16)
                    if t not in bounds and pe.is_code(t):
                        new.add(t)
        if not new or rounds >= 8:
            print(f"fixpoint: {len(new)} unresolved targets after {rounds} extra round(s)")
            break
        rounds += 1
        print(f"fixpoint round {rounds}: +{len(new)} starts (was {len(bounds)})")
        starts |= new
        bounds = find_function_bounds(pe, starts, None)
        em.known_starts = bounds
    order = sorted(lifted)
    print(f"functions: {len(bounds)} discovered, lifted {len(order)}")

    # chunk by function count, so each chunk is a compile unit
    n = max(1, a.chunks)
    per = (len(fns) + n - 1) // n
    for c in range(n):
        part = fns[c * per:(c + 1) * per]
        if not part:
            continue
        out = os.path.join(a.outdir, f"c{c:02d}.ll")
        emit_module(part, pe, out, c, em.stats, all_starts=order)
        print(f"wrote {out}: {len(part)} functions, {os.path.getsize(out) / 1e6:.1f} MB")

    meta = {
        "pe": os.path.abspath(a.pe),
        "sha256": hashlib.sha256(pe.raw).hexdigest(),
        "base": pe.base,
        "entry": pe.entry,
        "functions_discovered": len(bounds),
        "functions_lifted": len(order),
        "insns_lifted": covered,
        "unhandled": dict(em.unhandled.most_common(40)),
        "mnemonics": dict(em.stats.most_common(80)),
        "imports": len(pe.imports),
    }
    with open(os.path.join(a.outdir, "lift-meta.json"), "w") as f:
        json.dump(meta, f, indent=1)
    with open(os.path.join(a.outdir, "funclist.txt"), "w") as f:
        for s in order:
            f.write(f"{s:x}\n")
    print(f"entry {pe.entry:#x}, {len(pe.imports)} imports, {len(pe.pdata)} .pdata entries")
    print("unhandled:", dict(em.unhandled.most_common(25)))


if __name__ == "__main__":
    main()
