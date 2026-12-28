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
    "minss": ("cdi_minss", 2), "maxss": ("cdi_maxss", 2), "sqrtss": ("cdi_sqrtss", 2),
    "addsd": ("cdi_addsd", 2), "subsd": ("cdi_subsd", 2), "mulsd": ("cdi_mulsd", 2), "divsd": ("cdi_divsd", 2),
    "addpd": ("cdi_addpd", 2), "mulpd": ("cdi_mulpd", 2), "subpd": ("cdi_subpd", 2), "divpd": ("cdi_divpd", 2),
    "minsd": ("cdi_minsd", 2), "maxsd": ("cdi_maxsd", 2), "sqrtsd": ("cdi_sqrtsd", 2),
    "cmpltps": ("cdi_cmpltps", 2), "cmpleps": ("cdi_cmpleps", 2), "cmpneps": ("cdi_cmpneps", 2),
    "cmpltss": ("cdi_cmpltss", 2), "cmpless": ("cdi_cmpless", 2), "cmpneqss": ("cdi_cmpneqss", 2),
    "cvtsi2ss": ("cdi_cvtsi2ss_32", 2), "cvtsi2sd": ("cdi_cvtsi2sd_32", 2),
    "cvttss2si": ("cdi_cvttss2si", 1), "cvtss2si": ("cdi_cvtss2si", 1),
    "cvttsd2si": ("cdi_cvttsd2si", 1), "cvtsd2si": ("cdi_cvtsd2si", 1),
    "cvtps2dq": ("cdi_cvtps2dq", 1), "cvttps2dq": ("cdi_cvttps2dq", 1), "cvtdq2ps": ("cdi_cvtdq2ps", 1),
    "cvtps2pd": ("cdi_cvtps2pd", 1), "cvtpd2ps": ("cdi_cvtpd2ps", 1), "cvtdq2pd": ("cdi_cvtdq2pd", 1),
    "cvtss2sd": ("cdi_cvtss2sd", 2), "cvtsd2ss": ("cdi_cvtsd2ss", 2),
    "unpcklps": ("cdi_unpcklps", 2), "unpckhps": ("cdi_unpckhps", 2),
    "shufps": ("cdi_shufps", 2), "unpcklpd": ("cdi_unpcklpd", 2), "unpckhpd": ("cdi_unpckhpd", 2),
    "andpd": ("cdi_andps", 2), "orpd": ("cdi_orps", 2), "xorpd": ("cdi_xorps", 2),
    "cmpeqps": ("cdi_cmpeqps", 2), "cmpeqss": ("cdi_cmpeqss", 2), "rsqrtss": ("cdi_rsqrtss", 2), "rcpss": ("cdi_rcpss", 2),
    "paddq": ("cdi_paddd", 2), "paddusw": ("cdi_paddd", 2), "paddw": ("cdi_paddd", 2), "paddb": ("cdi_paddd", 2),
    "psubw": ("cdi_psubd", 2), "psubb": ("cdi_psubd", 2), "paddsw": ("cdi_paddd", 2),
    "psrlw": ("cdi_psrlw", 2), "psrld": ("cdi_psrld", 2), "psrlq": ("cdi_psrlq", 2), "psrad": ("cdi_psrad", 2),
    "psllw": ("cdi_psllw", 2), "pslld": ("cdi_pslld", 2), "psllq": ("cdi_psllq", 2),
    "pslldq": ("cdi_pslldq", 2), "psrldq": ("cdi_psrldq", 2), "pmulhw": ("cdi_pmulhw", 2),
    "punpcklwd": ("cdi_punpcklwd", 2), "punpckhwd": ("cdi_punpckhwd", 2), "punpcklbw": ("cdi_punpcklbw", 2),
    "psubsb": ("cdi_psubsb", 2), "pcmpgtw": ("cdi_pcmpgtd", 2),
    "packssdw": ("cdi_packssdw", 2), "pshufb": ("cdi_pshufb", 2), "pshuflw": ("cdi_pshuflw", 2),
    "pshufhw": ("cdi_pshufhw", 2), "pshufd": ("cdi_pshufd", 2), "movmskpd": ("cdi_movmskpd", 1), "cmpnless": ("cdi_cmpneqss", 2), "cmpltsd": ("cdi_cmpltsd", 2),
    "cmpnlesd": ("cdi_cmpneqsd", 2), "cmpneqps": ("cdi_cmpneps", 2), "cmpltpd": ("cdi_cmpltps", 2),
    "movmskps": ("cdi_movmskps", 1), "movhlps": ("cdi_movhlps", 2), "movlhps": ("cdi_movlhps", 2),
    "paddd": ("cdi_paddd", 2), "psubd": ("cdi_psubd", 2), "pmuludq": ("cdi_pmuludq", 2),
    "pcmpeqd": ("cdi_pcmpeqd", 2), "pcmpgtd": ("cdi_pcmpgtd", 2), "pand": ("cdi_pand", 2),
    "pandn": ("cdi_pandn", 2), "por": ("cdi_por", 2), "pxor": ("cdi_pxor", 2),
}

# 3DNow! / MMX / packed-integer ops that the generic SSE_HELPERS path does not cover.
MMX_BIN = {
    "pfmul": "cdi_pfmul", "pfadd": "cdi_pfadd", "pfsub": "cdi_pfsub", "pfsubr": "cdi_pfsubr",
    "pfacc": "cdi_pfacc", "pfnacc": "cdi_pfnacc", "pfpnacc": "cdi_pfpnacc",
    "pfrcpit1": "cdi_pfrcpit1", "pfrcpit2": "cdi_pfrcpit2", "pfrsqit1": "cdi_pfrsqit1",
    "pfcmpeq": "cdi_pfcmpeq", "pfcmpge": "cdi_pfcmpge", "pfcmpgt": "cdi_pfcmpgt",
    "pfmax": "cdi_pfmax", "pfmin": "cdi_pfmin",
    "pswapd": "cdi_pswapd", "pfrcp": "cdi_pfrcp", "pfrsqrt": "cdi_pfrsqrt",
    "pi2fd": "cdi_pi2fd", "pf2id": "cdi_pf2id",
    "punpckhdq": "cdi_punpckhdq", "punpckldq": "cdi_punpckldq", "pmaddwd": "cdi_pmaddwd",
    "pmullw": "cdi_pmullw", "packuswb": "cdi_packuswb", "psubsw": "cdi_psubsw",
    "psubq": "cdi_psubq", "pmaxsw": "cdi_pmaxsw",
}
MMX_UNARY = {"pswapd", "pfrcp", "pfrsqrt", "pi2fd", "pf2id"}

# Packed-integer ops: one width-correct helper cdi_n_<op>(a, b, nbytes) serves MMX (8) and XMM (16) forms.
PACKED_INT = set("""packssdw packsswb packuswb paddb paddd paddq paddsb paddsw paddusb paddusw paddw pavgb pavgw pcmpeqb pcmpeqd pcmpeqw pcmpgtb pcmpgtd pcmpgtw pmaddwd pmaxsw pmaxub pminsw pminub pmulhuw pmulhw pmullw pmuludq psadbw pslld pslldq psllq psllw psrad psraw psrld psrldq psrlq psrlw psubb psubd psubq psubsb psubsw psubusb psubusw psubw punpckhbw punpckhdq punpckhqdq punpckhwd punpcklbw punpckldq punpcklqdq punpcklwd""".split())

SSE_MOVE = {"movaps", "movups", "movdqa", "movdqu", "movapd", "movupd", "movss", "movsd", "movd", "movq",
            "movlps", "movhps", "movlpd", "movhpd", "movntps", "movntdq", "movntpd", "movntq"}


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
        _dd = o.DATA_DIRECTORY
        self.reloc_rva = _dd[5].VirtualAddress if len(_dd) > 5 else 0
        self.reloc_size = _dd[5].Size if len(_dd) > 5 else 0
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
        if self.base != self.pref_base:
            self.apply_relocs()
        self.imports = []
        for d in (getattr(self.pe, "DIRECTORY_ENTRY_IMPORT", []) or []):
            dll = d.dll.decode("latin-1", "replace")
            for imp in d.imports:
                self.imports.append({"dll": dll, "name": imp.name.decode("latin-1", "replace") if imp.name else None,
                                     "ordinal": imp.ordinal, "iat": imp.address - self.pref_base})
        self.exports = []
        if hasattr(self.pe, "DIRECTORY_ENTRY_EXPORT") and self.pe.DIRECTORY_ENTRY_EXPORT:
            for s in self.pe.DIRECTORY_ENTRY_EXPORT.symbols:
                if s.address and not s.forwarder:
                    self.exports.append({"name": s.name.decode("latin-1", "replace") if s.name else None,
                                         "rva": s.address, "ordinal": s.ordinal})
        self.tls_callbacks = []
        if hasattr(self.pe, "DIRECTORY_ENTRY_TLS") and self.pe.DIRECTORY_ENTRY_TLS:
            cb = self.pe.DIRECTORY_ENTRY_TLS.struct.AddressOfCallBacks
            if cb:
                a = cb - self.pref_base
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

    def apply_relocs(self):
        """apply IMAGE_REL_BASED_HIGHLOW entries to self.mem when mapped away from the preferred base"""
        delta = (self.base - self.pref_base) & 0xFFFFFFFF
        rva, size = self.reloc_rva, self.reloc_size
        if rva + size > len(self.mem):
            size = max(0, len(self.mem) - rva)
        pos, end = rva, rva + size
        while pos + 8 <= end:
            page = self.u32(pos)
            bsz = self.u32(pos + 4)
            if bsz < 8 or pos + bsz > end:
                break
            for j in range(pos + 8, pos + bsz, 2):
                ent = int.from_bytes(self.mem[j:j + 2], "little")
                if ent >> 12 != 3:
                    continue
                loc = page + (ent & 0xFFF)
                if loc + 4 <= len(self.mem):
                    v = (self.u32(loc) + delta) & 0xFFFFFFFF
                    self.mem[loc:loc + 4] = v.to_bytes(4, "little")
            pos += bsz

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
        t = lc["SEHandlerTable"] - pe.pref_base
        for i in range(lc["SEHandlerCount"]):
            h = pe.u32(t + 4 * i)
            if pe.base <= h < pe.base + pe.image_size:
                h -= pe.base
            if pe.is_code(h):
                starts.add(h)
    # imm32 function pointers (address-taken functions: `push offset f`, `mov reg, offset f`) whose byte before
    # the target is padding/a ret - the E8 scan alone misses these on MSVC CRT startup code
    md2 = Cs(CS_ARCH_X86, CS_MODE_32)
    md2.detail = True
    md2.skipdata = True     # resume after undecodable bytes; without this the scan ends at the first data island
    for lo, hi in pe.code_ranges:
        for ins in md2.disasm(pe.code_bytes(lo, hi - lo), lo):
            if ins.id == 0:
                continue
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
    # MSVC _setjmp3 / longjmp of a static CRT, found by code signature rather than per-game addresses:
    # setjmp3: mov edx,[esp+4]; mov [edx],ebp; ...; mov [edx+20h],'VC20'   longjmp: mov ebx,[esp+4]; mov ebp,[ebx]; mov esi,[ebx+18h]
    pe.setjmp_rva = pe.longjmp_rva = None
    for lo, hi in pe.code_ranges:
        blob = bytes(pe.code_bytes(lo, hi - lo))
        i = blob.find(bytes.fromhex("8b542404892a895a04897a0889720c"))
        if i >= 0 and b"02CV" in blob[i:i + 64]:
            pe.setjmp_rva = lo + i
        i = blob.find(bytes.fromhex("8b5c24048b2b8b7318"))
        if i >= 0:
            pe.longjmp_rva = lo + i
    # imported from a CRT DLL that is lifted too: call [iat], or a call to a `jmp [iat]` thunk, starts a continuation
    for imp in pe.imports:
        if imp["name"] != "_setjmp3":
            continue
        va = (pe.base + imp["iat"]).to_bytes(4, "little"); thunks = set()
        if not hasattr(pe, "sj_cont"):
            pe.sj_cont = set()
        for lo, hi in pe.code_ranges:
            blob = bytes(pe.code_bytes(lo, hi - lo))
            thunks |= {lo + m.start() for m in re.finditer(re.escape(b"\xff\x25" + va), blob)}
            pe.sj_cont |= {lo + m.end() for m in re.finditer(re.escape(b"\xff\x15" + va), blob)}
        for lo, hi in pe.code_ranges:
            blob = bytes(pe.code_bytes(lo, hi - lo))
            for m in re.finditer(b"\xe8", blob):
                q = lo + m.start()
                if q + 5 <= hi and q + 5 + int.from_bytes(blob[m.start() + 1:m.start() + 5], "little", signed=True) in thunks:
                    pe.sj_cont.add(q + 5)
        starts |= pe.sj_cont
        print("imported _setjmp3 continuations", sorted(map(hex, pe.sj_cont)))
    print("setjmp/longjmp", pe.setjmp_rva and hex(pe.setjmp_rva), pe.longjmp_rva and hex(pe.longjmp_rva))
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
                        # MSVC C++ EH prolog helper stores its own return address in the frame and the
                        # unwind path later jumps back to it indirectly; lift that continuation as its own entry
                        if op == 0xE8 and t == pe.setjmp_rva and pe.is_code(p + 5):
                            starts.add(p + 5)
                            if not hasattr(pe, "sj_cont"):
                                pe.sj_cont = set()
                            pe.sj_cont.add(p + 5)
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
                if pe.base <= val < pe.base + pe.image_size:
                    t = val - pe.base
                    if pe.is_code(t):
                        starts.add(t)
            pos += bsz
    # relocation-stripped images have no .reloc table, so discover address-taken code pointers by scanning
    # every byte of every section for dwords that hold code VAs (inline vtables, switch/jump tables at
    # unaligned addresses, immediate function pointers). Only accept targets preceded by padding / a ret
    # so random text bytes that happen to look like a code VA don't split a larger function.
    for s in pe.sections:
        nm = s["name"]
        if nm in (".reloc", ".rsrc", ".idata", ".edata", ".pdata", ".xdata", ".tls"):
            continue
        if s["rva"] >= pe.image_size:
            continue
        lo, hi = s["rva"], min(s["rva"] + s["vsize"], pe.image_size)
        blob = pe.mem[lo:hi]
        for off in range(0, max(0, len(blob) - 3)):
            b0 = blob[off]
            if b0 == 0:
                if off + 4 > len(blob):
                    continue
                val = int.from_bytes(blob[off:off + 4], "little")
                if not val:
                    continue
            else:
                val = int.from_bytes(blob[off:off + 4], "little")
            if not (pe.base <= val < pe.base + pe.image_size):
                continue
            t = val - pe.base
            if not pe.is_code(t) or t in starts:
                continue
            prev = pe.u8(t - 1)
            b = pe.mem[t:t + 4]
            prologue = (b[:3] == b"\x55\x8b\xec" or b[:2] == b"\x53\x8b" or b[:2] == b"\x56\x8b"
                        or b[:2] == b"\x57\x8b" or b[:2] == b"\x55\x89" or b[:2] == b"\x8b\xc1"
                        or b[:3] == b"\x8b\x44\x24" or b[:3] == b"\x8b\x4c\x24" or b[:2] == b"\x8b\xff"
                        or (b[:1] == b"\x6a" and b[2:3] == b"\x68") or b[:2] == b"\x6a\xff")
            if prev in (0xCC, 0xC3, 0x90, 0x00) or prologue:
                starts.add(t)
    # A function can directly follow a tail `jmp` with no padding between them (jmp [edx+50h] ends in 50h), so the
    # byte test above rejects it although a vtable points to it. For aligned dwords in data sections, decode from
    # the preceding start: accept a target on an instruction boundary right after an unconditional jmp or ret.
    import bisect
    srt = sorted(starts)
    code_secs = [c[0] for c in pe.code_ranges]
    md3 = Cs(CS_ARCH_X86, CS_MODE_32)
    md3.skipdata = True
    for s in pe.sections:
        if s["name"] in (".reloc", ".rsrc", ".idata") or s["rva"] in code_secs or s["rva"] >= pe.image_size:
            continue
        for loc in range(s["rva"], min(s["rva"] + s["vsize"], pe.image_size) - 3, 4):
            t = int.from_bytes(pe.mem[loc:loc + 4], "little") - pe.base
            if t in starts or not pe.is_code(t):
                continue
            i = bisect.bisect_right(srt, t) - 1
            if i < 0 or t - srt[i] > 0x4000:
                continue
            prev = None
            for ins in md3.disasm(bytes(pe.mem[srt[i]:t]), srt[i]):
                prev = ins
            if prev is not None and prev.address + prev.size == t and prev.mnemonic in ("jmp", "ret"):
                starts.add(t)
    # switch jump tables: `jmp dword ptr [reg*4 + table]` (FF 24 <sib> disp32) with an absolute table VA in the
    # image. Relocations are stripped, so the raw dword scan above misses most table entries; add every entry
    # as a lifted entry point so the indirect jump can resolve it (the jump reads the dword and calls
    # __ij_resolve, which needs the target to be a lifted start).
    for lo, hi in pe.code_ranges:
        blob = pe.code_bytes(lo, hi - lo)
        for i in range(max(0, len(blob) - 7)):
            if blob[i] != 0xFF or blob[i + 1] != 0x24:
                continue
            sib = blob[i + 2]
            if (sib >> 6) != 2 or ((sib >> 3) & 7) == 4 or (sib & 7) != 5:
                continue
            disp = int.from_bytes(blob[i + 3:i + 7], "little")
            if not (pe.base <= disp < pe.base + pe.image_size):
                continue
            trva = disp - pe.base
            for k in range(4096):   # stops at the first dword that is not a code address; big parsers have 300-case switches
                if trva + 4 * k + 4 > len(pe.mem):
                    break
                v = int.from_bytes(pe.mem[trva + 4 * k:trva + 4 * k + 4], "little")
                t = v - pe.base
                if not (pe.base <= v < pe.base + pe.image_size) or not pe.is_code(t):
                    if k:
                        break
                    continue            # memcpy's alignment switch (index 1..3) has bytes of the previous instruction as entry 0
                starts.add(t)
            for k in range(1, 9):       # memmove's backward copy: neg ecx; jmp [ecx*4 + table], so the entries are below the base
                t = int.from_bytes(pe.mem[trva - 4 * k:trva - 4 * k + 4], "little") - pe.base
                if trva - 4 * k < 0 or not (0 <= t < pe.image_size) or not pe.is_code(t):
                    break
                starts.add(t)
    # computed jump into a run of one-byte string moves (AMD memcpy: neg ecx; add ecx, END; jmp ecx): every byte is an entry
    for lo, hi in pe.code_ranges:
        blob = bytes(pe.code_bytes(lo, hi - lo))
        for r in range(8):
            for m in re.finditer(re.escape(bytes([0x81, 0xC0 + r])) + b"(....)" + re.escape(bytes([0xFF, 0xE0 + r])), blob, re.S):
                t = int.from_bytes(m[1], "little") - pe.base
                if pe.is_code(t):
                    starts.add(t); k = t - 1
                    while pe.is_code(k) and blob[k - lo] in (0xA4, 0xA5) and t - k <= 64:
                        starts.add(k); k -= 1
                    print(f"computed jump at {lo + m.end() - 2:#x}: {t - k} entries below {t:#x}")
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
        if prefix[-1:].isdigit():   # "n2"+37 must not collide with "n"+237
            prefix += "_"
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
        if getattr(self, "is_longjmp", False):         # reached through a pointer or another image: unwind the host stack too
            return (f"define hidden i32 @f_{self.pfx}{self.start:x}() {{\n  %s = load i32, i32* @esp\n"
                    "  %a = add i32 %s, 4\n  %b = add i32 %s, 8\n  %a6 = zext i32 %a to i64\n  %b6 = zext i32 %b to i64\n"
                    "  %ap = inttoptr i64 %a6 to i32*\n  %bp = inttoptr i64 %b6 to i32*\n  %f = load i32, i32* %ap, align 1\n"
                    "  %v = load i32, i32* %bp, align 1\n  call void @w32_guest_longjmp(i32 %f, i32 %v)\n  unreachable\n}\n")
        # a guest loop back-edge to the first instruction must not re-enter the LLVM entry block
        # (its AArch64 prologue saves x30; re-running it clobbers the return address)
        first = f"L_{self.start:x}"
        entry_target = first
        if any(f"%{first}" in l for l in lines[1:]):
            lines = [f"entry_sec_{self.start:x}:", f"  br label %{first}"] + lines
            entry_target = f"entry_sec_{self.start:x}"
        if getattr(self, "sj_cont", False):
            # MSVC setjmp/longjmp: setjmp stores its return address (this continuation) in a guest frame;
            # longjmp restores guest registers/esp and must unwind the host C stack back to this frame.
            # Establish a host setjmp here so w32_guest_longjmp can C-longjmp directly into this C frame.
            sp = self.t("sjsp"); pe_ = self.t("sjpe"); p_ = self.t("sjp")
            fr = self.t("sjfr"); buf = self.t("sjb"); r = self.t("sjr")
            pre = [
                f"entry_sj_{self.start:x}:",
                f"  {sp} = load i32, i32* @esp",
                f"  {pe_} = zext i32 {sp} to i64",
                f"  {p_} = inttoptr i64 {pe_} to i32*",
                f"  {fr} = load i32, i32* {p_}, align 1",
                f"  {buf} = call i8* @w32_setjmp_slot(i32 {fr})",
                f"  {r} = call i32 @_setjmp(i8* {buf})",
                f"  store i32 {r}, i32* @eax",
                f"  br label %{entry_target}",
            ]
            # a tail call would free this C frame while the guest frame that owns the jmp_buf is still live. x86-64 hides it (the return
            # address stays where it was); on AArch64 the saved x30 is overwritten and the function returns to garbage after the longjmp.
            lines = pre + [l.replace("musttail call", "notail call") for l in lines]
        return f"define hidden i32 @f_{self.pfx}{self.start:x}() {{\n" + "\n".join(lines) + "\n}\n"


class Emitter:
    def __init__(self, pe, opts, known_starts=()):
        self.pe = pe
        self.opts = opts
        self.known_starts = set(known_starts)
        self.bounds = dict(known_starts) if isinstance(known_starts, dict) else {}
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
        if re.fullmatch(r"[cdt]r\d+", reg):
            return "0"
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
            mask = 0xFFFF00FF if sh else 0xFFFFFF00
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
        if re.fullmatch(r"[cdt]r\d+", reg):
            return val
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
        if bits < 32:
            rw = fn.t("rw")
            fn.emit(f"{rw} = and i32 {res}, {(1 << bits) - 1}")
            res = rw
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
        pb = fn.t("pb")
        fn.emit(f"{pb} = and i32 {res}, 255")
        pc = fn.t("pc")
        fn.emit(f"{pc} = call i32 @w32_parity(i32 {pb})")
        pf = fn.t("pf")
        fn.emit(f"{pf} = icmp ne i32 {pc}, 0")
        fn.emit(f"store i1 {pf}, i1* @pf")

    def set_flags_arith(self, fn, a, b, res, sub=False, carry_in=0, bits=32):
        """cf/zf/sf/of/pf/af for add(r=+)/sub(r=-)"""
        rw = res
        if bits < 32:
            rw = fn.t("rw")
            fn.emit(f"{rw} = and i32 {res}, {(1 << bits) - 1}")
        t = fn.t("cf")
        # carry: unsigned overflow. For add: wrapped result < a ; for sub: a < b (unsigned)
        if sub:
            fn.emit(f"{t} = icmp ult i32 {a}, {b}")
        else:
            fn.emit(f"{t} = icmp ult i32 {rw}, {a}")
        fn.emit(f"store i1 {t}, i1* @cf")
        z = fn.t("zf")
        fn.emit(f"{z} = icmp eq i32 {rw}, 0")
        fn.emit(f"store i1 {z}, i1* @zf")
        s = fn.t("sf")
        if bits < 32:
            sh = fn.t("h")
            fn.emit(f"{sh} = and i32 {rw}, {1 << (bits - 1)}")
            fn.emit(f"{s} = icmp ne i32 {sh}, 0")
        else:
            fn.emit(f"{s} = icmp slt i32 {rw}, 0")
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
            fn.emit(f"{hr} = and i32 {rw}, {1 << (bits - 1)}")
            fn.emit(f"{sa} = icmp ne i32 {ha}, 0")
            fn.emit(f"{sb} = icmp ne i32 {hb}, 0")
            fn.emit(f"{sr} = icmp ne i32 {hr}, 0")
        else:
            fn.emit(f"{sa} = icmp slt i32 {a}, 0")
            fn.emit(f"{sb} = icmp slt i32 {b}, 0")
            fn.emit(f"{sr} = icmp slt i32 {rw}, 0")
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
        fn.emit(f"{pb} = and i32 {rw}, 255")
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
        # guest code can observe its own return address (SEH prolog/epilog reads it); x86 addresses are image VAs
        va = (self.pe.base + ret_addr) & 0xFFFFFFFF
        fn.emit(f"store i32 {va}, i32* {p}, align 1")

    def emit_call_direct(self, fn, target, ret_addr):
        if target == getattr(self.pe, "longjmp_rva", None):
            # MSVC longjmp helper: restore guest registers/esp and C-longjmp back to the setjmp frame
            sp = self.load_r(fn, "esp")
            p = self.ptr(fn, sp, "i32")
            frame = fn.t("ljf")
            fn.emit(f"{frame} = load i32, i32* {p}, align 1")
            sp2 = fn.t("ljsp")
            fn.emit(f"{sp2} = add i32 {sp}, 4")
            p2 = self.ptr(fn, sp2, "i32")
            rv = fn.t("ljv")
            fn.emit(f"{rv} = load i32, i32* {p2}, align 1")
            fn.emit(f"call void @w32_guest_longjmp(i32 {frame}, i32 {rv})")
            fn.emit("unreachable")
            return True
        self.push_ret(fn, ret_addr)
        r = fn.t("c")
        fn.emit(f"{r} = call i32 @f_{self.opts.prefix}{target:x}()")
        self.store_r(fn, "eax", r)
        return False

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
    def expand_end(self, start, end):
        """a discovered start that lands inside an instruction (blind E8 scan / lax imm32) must not truncate the
        function that owns those bytes: extend end past such false starts (W25)"""
        pe = self.pe
        a = start
        while a < end and pe.is_code(a):
            insns = list(self.md.disasm(pe.code_bytes(a, 16), pe.base + a, 1))
            if not insns:
                break
            nxt = a + insns[0].size
            if a < end < nxt and end in self.known_starts:
                ne = self.bounds.get(end)
                if not ne or ne <= end:
                    break
                end = ne
                continue
            a = nxt
        return end

    def translate(self, start, end):
        pe = self.pe
        end = self.expand_end(start, end)
        fn = Fn(self, start, end, self.opts.prefix)
        fn.sj_cont = start in getattr(pe, "sj_cont", ())
        fn.is_longjmp = start == getattr(pe, "longjmp_rva", None)
        # pre-scan: every in-function branch target is a block start, so a label always exists where a branch lands
        targets = set()
        a = start
        while a < end and pe.is_code(a):
            insns = list(self.md.disasm(pe.code_bytes(a, 16), pe.base + a, 1))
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
                insns = list(self.md.disasm(pe.code_bytes(addr, 16), pe.base + addr, 1))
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
                if self.emit_call_direct(fn, t, nxt):
                    return "term"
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
            if op(0).type == X.X86_OP_MEM or op(1).type == X.X86_OP_MEM:
                mi = 0 if op(0).type == X.X86_OP_MEM else 1
                ri = 1 - mi
                bits = self.op_bits(op(mi))
                b32 = self.read_op(fn, op(ri), bits)
                a = self.operand_addr_ssa(fn, op(mi))
                p = self.ptr(fn, a, f"i{bits}")
                old = fn.t("xo")
                if bits == 32:
                    fn.emit(f"{old} = atomicrmw xchg i32* {p}, i32 {b32} seq_cst")
                    old32 = old
                else:
                    bt = fn.t("bt")
                    fn.emit(f"{bt} = trunc i32 {b32} to i{bits}")
                    fn.emit(f"{old} = atomicrmw xchg i{bits}* {p}, i{bits} {bt} seq_cst")
                    old32 = fn.t("xo32")
                    fn.emit(f"{old32} = zext i{bits} {old} to i32")
                self.write_op(fn, op(ri), bits, old32)
                return "fall"
            bits = self.op_bits(op(0))
            a = self.read_op(fn, op(0), bits)
            b = self.read_op(fn, op(1), bits)
            self.write_op(fn, op(0), bits, b)
            self.write_op(fn, op(1), bits, a)
            return "fall"
        if m == "xadd":
            bits = self.op_bits(op(0))
            if op(0).type == X.X86_OP_MEM:
                b = self.read_op(fn, op(1), bits)
                a = self.operand_addr_ssa(fn, op(0))
                p = self.ptr(fn, a, f"i{bits}")
                if bits == 32:
                    old = fn.t("oa")
                    fn.emit(f"{old} = atomicrmw add i32* {p}, i32 {b} seq_cst")
                    old32 = old
                else:
                    bt = fn.t("bt")
                    fn.emit(f"{bt} = trunc i32 {b} to i{bits}")
                    oldb = fn.t("oa")
                    fn.emit(f"{oldb} = atomicrmw add i{bits}* {p}, i{bits} {bt} seq_cst")
                    old32 = fn.t("oa32")
                    fn.emit(f"{old32} = zext i{bits} {oldb} to i32")
                r = fn.t("r")
                fn.emit(f"{r} = add i32 {old32}, {b}")
                if bits < 32:
                    rm = fn.t("rm")
                    fn.emit(f"{rm} = and i32 {r}, {(1 << bits) - 1}")
                    r = rm
                self.write_op(fn, op(1), bits, old32)
                self.set_flags_arith(fn, old32, b, r, bits=bits)
                return "fall"
            a = self.read_op(fn, op(0), 32)
            b = self.read_op(fn, op(1), 32)
            r = fn.t("r")
            fn.emit(f"{r} = add i32 {a}, {b}")
            self.write_op(fn, op(1), 32, a)
            self.write_op(fn, op(0), 32, r)
            self.set_flags_arith(fn, a, b, r)
            return "fall"
        if m == "cmpxchg":
            if op(0).type == X.X86_OP_MEM:
                bits = self.op_bits(op(0))
                b = self.read_op(fn, op(1), bits)
                a = self.operand_addr_ssa(fn, op(0))
                p = self.ptr(fn, a, f"i{bits}")
                eax = self.load_r(fn, "eax")
                exp = fn.t("ce")
                if bits == 32:
                    fn.emit(f"{exp} = add i32 {eax}, 0")
                    res = fn.t("cx")
                    fn.emit(f"{res} = cmpxchg i32* {p}, i32 {exp}, i32 {b} seq_cst seq_cst")
                    old = fn.t("co")
                    ok = fn.t("ok")
                    fn.emit(f"{old} = extractvalue {{ i32, i1 }} {res}, 0")
                    fn.emit(f"{ok} = extractvalue {{ i32, i1 }} {res}, 1")
                    fn.emit(f"store i1 {ok}, i1* @zf")
                    self.store_r(fn, "eax", old)
                else:
                    fn.emit(f"{exp} = and i32 {eax}, {(1 << bits) - 1}")
                    nt = fn.t("nt")
                    fn.emit(f"{nt} = trunc i32 {b} to i{bits}")
                    res = fn.t("cx")
                    fn.emit(f"{res} = cmpxchg i{bits}* {p}, i{bits} {exp}, i{bits} {nt} seq_cst seq_cst")
                    oldb = fn.t("co")
                    ok = fn.t("ok")
                    old = fn.t("co32")
                    fn.emit(f"{oldb} = extractvalue {{ i{bits}, i1 }} {res}, 0")
                    fn.emit(f"{ok} = extractvalue {{ i{bits}, i1 }} {res}, 1")
                    fn.emit(f"{old} = zext i{bits} {oldb} to i32")
                    fn.emit(f"store i1 {ok}, i1* @zf")
                    self.write_reg(fn, {8: "al", 16: "ax"}.get(bits, "eax"), old)
                return "fall"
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
                fn.emit(f"{wa} = and i32 {a}, {(1 << bits) - 1}")
                fn.emit(f"{wb} = and i32 {b}, {(1 << bits) - 1}")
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
            self.set_flags_arith(fn, a, "1", r, sub=(m == "dec"), bits=bits)
            fn.emit(f"store i1 {cf}, i1* @cf")
            self.write_op(fn, op(0), bits, r)
            return "fall"
        if m == "neg":
            bits = self.op_bits(op(0))
            a = self.read_op(fn, op(0), bits)
            r = fn.t("r")
            fn.emit(f"{r} = sub i32 0, {a}")
            self.set_flags_arith(fn, "0", a, r, sub=True, bits=bits)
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
            bits = self.op_bits(op(0))
            a = self.read_op(fn, op(0), bits)
            b = self.read_op(fn, op(1), bits)
            mask = (1 << bits) - 1
            wa = fn.t("wa"); wb = fn.t("wb")
            fn.emit(f"{wa} = and i32 {a}, {mask}")
            fn.emit(f"{wb} = and i32 {b}, {mask}")
            a, b = wa, wb
            cf = self.load_flag(fn, "cf")
            cfz = fn.t("cfz")
            fn.emit(f"{cfz} = zext i1 {cf} to i32")
            sum_b = fn.t("s")
            fn.emit(f"{sum_b} = add i32 {b}, {cfz}")
            rfull = fn.t("r")
            fn.emit(f"{rfull} = {'add' if m == 'adc' else 'sub'} i32 {a}, {sum_b}")
            r = fn.t("rw")
            if bits < 32:
                fn.emit(f"{r} = and i32 {rfull}, {mask}")
            else:
                fn.emit(f"{r} = add i32 {rfull}, 0")
            a64 = fn.t("a64"); b64 = fn.t("b64"); cf64 = fn.t("cf64")
            fn.emit(f"{a64} = zext i32 {a} to i64")
            fn.emit(f"{b64} = zext i32 {b} to i64")
            fn.emit(f"{cf64} = zext i32 {cfz} to i64")
            if m == "adc":
                s1 = fn.t("su"); s2 = fn.t("su")
                fn.emit(f"{s1} = add i64 {a64}, {b64}")
                fn.emit(f"{s2} = add i64 {s1}, {cf64}")
                cfv = fn.t("cf")
                fn.emit(f"{cfv} = icmp ugt i64 {s2}, {mask}")
            else:
                sb64 = fn.t("sb")
                fn.emit(f"{sb64} = add i64 {b64}, {cf64}")
                cfv = fn.t("cf")
                fn.emit(f"{cfv} = icmp ult i64 {a64}, {sb64}")
            fn.emit(f"store i1 {cfv}, i1* @cf")
            zf = fn.t("zf"); fn.emit(f"{zf} = icmp eq i32 {r}, 0"); fn.emit(f"store i1 {zf}, i1* @zf")
            as_ = fn.t("as"); bs_ = fn.t("bs")
            if bits < 32:
                ash_ = fn.t("ash"); bsh_ = fn.t("bsh")
                a32_ = fn.t("a32"); b32_ = fn.t("b32")
                shamt = 32 - bits
                fn.emit(f"{ash_} = shl i32 {a}, {shamt}")
                fn.emit(f"{a32_} = ashr i32 {ash_}, {shamt}")
                fn.emit(f"{bsh_} = shl i32 {b}, {shamt}")
                fn.emit(f"{b32_} = ashr i32 {bsh_}, {shamt}")
                fn.emit(f"{as_} = sext i32 {a32_} to i64")
                fn.emit(f"{bs_} = sext i32 {b32_} to i64")
            else:
                fn.emit(f"{as_} = sext i32 {a} to i64")
                fn.emit(f"{bs_} = sext i32 {b} to i64")
            if m == "adc":
                o1 = fn.t("os"); o2 = fn.t("os")
                fn.emit(f"{o1} = add i64 {as_}, {bs_}")
                fn.emit(f"{o2} = add i64 {o1}, {cf64}")
            else:
                o1 = fn.t("os"); o2 = fn.t("os")
                fn.emit(f"{o1} = sub i64 {as_}, {bs_}")
                fn.emit(f"{o2} = sub i64 {o1}, {cf64}")
            lo_ = fn.t("lo"); hi_ = fn.t("hi"); ov = fn.t("ov")
            half = 1 << (bits - 1)
            fn.emit(f"{hi_} = icmp slt i64 {o2}, {-half}")
            fn.emit(f"{lo_} = icmp sgt i64 {o2}, {half - 1}")
            fn.emit(f"{ov} = or i1 {hi_}, {lo_}")
            fn.emit(f"store i1 {ov}, i1* @of")
            sf_ = fn.t("sf")
            if bits < 32:
                sh_ = fn.t("sh")
                fn.emit(f"{sh_} = and i32 {r}, {half}")
                fn.emit(f"{sf_} = icmp ne i32 {sh_}, 0")
            else:
                fn.emit(f"{sf_} = icmp slt i32 {r}, 0")
            fn.emit(f"store i1 {sf_}, i1* @sf")
            pb = fn.t("pb"); pc = fn.t("pc"); pf = fn.t("pf")
            fn.emit(f"{pb} = and i32 {r}, 255")
            fn.emit(f"{pc} = call i32 @w32_parity(i32 {pb})")
            fn.emit(f"{pf} = icmp ne i32 {pc}, 0")
            fn.emit(f"store i1 {pf}, i1* @pf")
            # AF: carry/borrow out of bit 3
            an = fn.t("an"); bn = fn.t("bn"); afv = fn.t("af")
            fn.emit(f"{an} = and i32 {a}, 15")
            fn.emit(f"{bn} = and i32 {b}, 15")
            if m == "adc":
                av = fn.t("av")
                fn.emit(f"{av} = add i32 {an}, {bn}")
                fn.emit(f"{afv} = add i32 {av}, {cfz}")
                afc = fn.t("afc")
                fn.emit(f"{afc} = icmp ugt i32 {afv}, 15")
            else:
                av = fn.t("av")
                fn.emit(f"{av} = add i32 {bn}, {cfz}")
                afc = fn.t("afc")
                fn.emit(f"{afc} = icmp ult i32 {an}, {av}")
            fn.emit(f"store i1 {afc}, i1* @af")
            self.write_op(fn, op(0), bits, r)
            return "fall"
        if m in ("shl", "sal", "shr", "sar", "rol", "ror", "rcl", "rcr"):
            bits = self.op_bits(op(0))
            a = self.read_op(fn, op(0), bits)
            c = self.read_op(fn, op(1), 8) if len(ops) > 1 else "1"
            if m in ("shl", "sal", "shr", "sar"):
                r = fn.t("r")
                k = 0 if m in ("shl", "sal") else (1 if m == "shr" else 2)
                fn.emit(f"{r} = call i32 @w32_shift(i32 {a}, i32 {c}, i32 {k}, i32 {bits})")
                self.write_op(fn, op(0), bits, r)
            else:
                k = {"rol": 1, "ror": 2, "rcl": 3, "rcr": 4}[m]
                r = fn.t("r")
                fn.emit(f"{r} = call i32 @w32_rotate(i32 {a}, i32 {c}, i32 {k}, i32 {bits})")
                self.write_op(fn, op(0), bits, r)
            return "fall"
        if m in ("imul",):
            if len(ops) == 1:
                bits = self.op_bits(op(0))
                if bits == 8:
                    a = self.read_op(fn, op(0), 8)
                    eax = self.load_r(fn, "eax")
                    al = fn.t("al"); fn.emit(f"{al} = and i32 {eax}, 255")
                    asx = fn.t("as"); fn.emit(f"{asx} = call i32 @w32_sext8(i32 {a})")
                    als = fn.t("als"); fn.emit(f"{als} = call i32 @w32_sext8(i32 {al})")
                    lo = fn.t("lo")
                    fn.emit(f"{lo} = call i32 @w32_imul_lo(i32 {als}, i32 {asx})")
                    ax = fn.t("ax"); fn.emit(f"{ax} = and i32 {lo}, 65535")
                    self.write_reg(fn, "ax", ax)
                    s16 = fn.t("s16"); fn.emit(f"{s16} = call i32 @w32_sext16(i32 {ax})")
                    s8 = fn.t("s8"); fn.emit(f"{s8} = call i32 @w32_sext8(i32 {ax})")
                    ov = fn.t("ov"); fn.emit(f"{ov} = icmp ne i32 {s16}, {s8}")
                    fn.emit(f"store i1 {ov}, i1* @of")
                    fn.emit(f"store i1 {ov}, i1* @cf")
                    return "fall"
                if bits == 16:
                    a = self.read_op(fn, op(0), 16)
                    eax = self.load_r(fn, "eax")
                    axin = fn.t("ax"); fn.emit(f"{axin} = and i32 {eax}, 65535")
                    asx = fn.t("as"); fn.emit(f"{asx} = call i32 @w32_sext16(i32 {a})")
                    bsx = fn.t("bs"); fn.emit(f"{bsx} = call i32 @w32_sext16(i32 {axin})")
                    lo = fn.t("lo")
                    fn.emit(f"{lo} = call i32 @w32_imul_lo(i32 {bsx}, i32 {asx})")
                    ax = fn.t("axr"); fn.emit(f"{ax} = and i32 {lo}, 65535")
                    dx = fn.t("dxr"); fn.emit(f"{dx} = lshr i32 {lo}, 16")
                    dxm = fn.t("dxm"); fn.emit(f"{dxm} = and i32 {dx}, 65535")
                    self.write_reg(fn, "ax", ax)
                    self.write_reg(fn, "dx", dxm)
                    sx16 = fn.t("s16"); fn.emit(f"{sx16} = call i32 @w32_sext16(i32 {ax})")
                    ov = fn.t("ov"); fn.emit(f"{ov} = icmp ne i32 {sx16}, {lo}")
                    fn.emit(f"store i1 {ov}, i1* @of")
                    fn.emit(f"store i1 {ov}, i1* @cf")
                    return "fall"
                a = self.read_op(fn, op(0), 32)
                eax = self.load_r(fn, "eax")
                lo = fn.t("lo")
                hi = fn.t("hi")
                fn.emit(f"{lo} = call i32 @w32_imul_lo(i32 {eax}, i32 {a})")
                fn.emit(f"{hi} = call i32 @w32_imul_hi(i32 {eax}, i32 {a})")
                self.store_r(fn, "eax", lo)
                self.store_r(fn, "edx", hi)
                sx = fn.t("sx"); ov = fn.t("ov")
                fn.emit(f"{sx} = ashr i32 {lo}, 31")
                fn.emit(f"{ov} = icmp ne i32 {hi}, {sx}")
                fn.emit(f"store i1 {ov}, i1* @of")
                fn.emit(f"store i1 {ov}, i1* @cf")
                return "fall"
            bits = self.op_bits(op(0))
            if len(ops) == 3:                       # imul r, r/m, imm  -> op1 * op2
                a = self.read_op(fn, op(1), bits)
                b = self.read_op(fn, op(2), bits)
            else:                                    # imul r, r/m       -> op0 * op1
                a = self.read_op(fn, op(0), bits)
                b = self.read_op(fn, op(1), bits)
            if bits == 8:
                asx = fn.t("as"); fn.emit(f"{asx} = call i32 @w32_sext8(i32 {a})")
                bsx = fn.t("bs"); fn.emit(f"{bsx} = call i32 @w32_sext8(i32 {b})")
                lo = fn.t("lo"); fn.emit(f"{lo} = call i32 @w32_imul_lo(i32 {asx}, i32 {bsx})")
                r8 = fn.t("r8"); fn.emit(f"{r8} = and i32 {lo}, 255")
                self.write_op(fn, op(0), 8, r8)
                sx8 = fn.t("sx8"); fn.emit(f"{sx8} = call i32 @w32_sext8(i32 {r8})")
                ov = fn.t("ov"); fn.emit(f"{ov} = icmp ne i32 {lo}, {sx8}")
            elif bits == 16:
                asx = fn.t("as"); fn.emit(f"{asx} = call i32 @w32_sext16(i32 {a})")
                bsx = fn.t("bs"); fn.emit(f"{bsx} = call i32 @w32_sext16(i32 {b})")
                lo = fn.t("lo"); fn.emit(f"{lo} = call i32 @w32_imul_lo(i32 {asx}, i32 {bsx})")
                r16 = fn.t("r16"); fn.emit(f"{r16} = and i32 {lo}, 65535")
                self.write_op(fn, op(0), 16, r16)
                sx16 = fn.t("sx16"); fn.emit(f"{sx16} = call i32 @w32_sext16(i32 {r16})")
                ov = fn.t("ov"); fn.emit(f"{ov} = icmp ne i32 {lo}, {sx16}")
            else:
                r = fn.t("r")
                fn.emit(f"{r} = mul i32 {a}, {b}")
                self.write_op(fn, op(0), 32, r)
                hi = fn.t("hi")
                fn.emit(f"{hi} = call i32 @w32_imul_hi(i32 {a}, i32 {b})")
                sx = fn.t("sx")
                fn.emit(f"{sx} = ashr i32 {r}, 31")
                ov = fn.t("ov"); fn.emit(f"{ov} = icmp ne i32 {hi}, {sx}")
            fn.emit(f"store i1 {ov}, i1* @of")
            fn.emit(f"store i1 {ov}, i1* @cf")
            return "fall"
        if m == "mul":
            bits = self.op_bits(op(0))
            if bits == 8:
                b = self.read_op(fn, op(0), 8)
                eax = self.load_r(fn, "eax")
                a = fn.t("a"); fn.emit(f"{a} = and i32 {eax}, 255")
                p = fn.t("p"); fn.emit(f"{p} = mul i32 {a}, {b}")
                ax = fn.t("ax"); fn.emit(f"{ax} = and i32 {p}, 65535")
                self.write_reg(fn, "ax", ax)
                hi = fn.t("hi"); fn.emit(f"{hi} = lshr i32 {p}, 8")
                ov = fn.t("ov"); fn.emit(f"{ov} = icmp ne i32 {hi}, 0")
                fn.emit(f"store i1 {ov}, i1* @of")
                fn.emit(f"store i1 {ov}, i1* @cf")
                return "fall"
            if bits == 16:
                b = self.read_op(fn, op(0), 16)
                eax = self.load_r(fn, "eax")
                a = fn.t("a"); fn.emit(f"{a} = and i32 {eax}, 65535")
                p = fn.t("p"); fn.emit(f"{p} = mul i32 {a}, {b}")
                ax = fn.t("ax"); fn.emit(f"{ax} = and i32 {p}, 65535")
                dx = fn.t("dx"); fn.emit(f"{dx} = lshr i32 {p}, 16")
                dxm = fn.t("dxm"); fn.emit(f"{dxm} = and i32 {dx}, 65535")
                self.write_reg(fn, "ax", ax)
                self.write_reg(fn, "dx", dxm)
                ov = fn.t("ov"); fn.emit(f"{ov} = icmp ne i32 {dx}, 0")
                fn.emit(f"store i1 {ov}, i1* @of")
                fn.emit(f"store i1 {ov}, i1* @cf")
                return "fall"
            a = self.read_op(fn, op(0), 32)
            eax = self.load_r(fn, "eax")
            lo = fn.t("lo")
            hi = fn.t("hi")
            fn.emit(f"{lo} = mul i32 {eax}, {a}")
            fn.emit(f"{hi} = call i32 @w32_mul_hi(i32 {eax}, i32 {a})")
            self.store_r(fn, "eax", lo)
            self.store_r(fn, "edx", hi)
            ov = fn.t("ov")
            fn.emit(f"{ov} = icmp ne i32 {hi}, 0")
            fn.emit(f"store i1 {ov}, i1* @of")
            fn.emit(f"store i1 {ov}, i1* @cf")
            return "fall"
        if m in ("idiv", "div"):
            bits = self.op_bits(op(0))
            if bits == 8:
                a = self.read_op(fn, op(0), 8)
                eax = self.load_r(fn, "eax")
                axv = fn.t("ax"); fn.emit(f"{axv} = and i32 {eax}, 65535")
                q = fn.t("q"); r = fn.t("rem")
                fn.emit(f"{q} = call i32 @w32_{m}8_quot(i32 {axv}, i32 {a})")
                fn.emit(f"{r} = call i32 @w32_{m}8_rem(i32 {axv}, i32 {a})")
                self.write_reg(fn, "al", q)
                self.write_reg(fn, "ah", r)
                return "fall"
            if bits == 16:
                a = self.read_op(fn, op(0), 16)
                eax = self.load_r(fn, "eax")
                edx = self.load_r(fn, "edx")
                axv = fn.t("ax"); fn.emit(f"{axv} = and i32 {eax}, 65535")
                dxv = fn.t("dx"); fn.emit(f"{dxv} = and i32 {edx}, 65535")
                q = fn.t("q"); r = fn.t("rem")
                fn.emit(f"{q} = call i32 @w32_{m}16_quot(i32 {dxv}, i32 {axv}, i32 {a})")
                fn.emit(f"{r} = call i32 @w32_{m}16_rem(i32 {dxv}, i32 {axv}, i32 {a})")
                self.write_reg(fn, "ax", q)
                self.write_reg(fn, "dx", r)
                return "fall"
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
            w = 4 if m.endswith("d") else 2         # 66 9C / 66 9D move SP by 2 and leave EFLAGS bits 16-31 alone
            sp = self.load_r(fn, "esp")
            ns = fn.t("sp")
            if m.startswith("push"):
                fn.emit(f"{ns} = sub i32 {sp}, {w}")
                self.store_r(fn, "esp", ns)
                ef = fn.t("ef")
                fn.emit(f"{ef} = call i32 @w32_pack_flags()")
                p = self.ptr(fn, ns, f"i{8 * w}")
                if w == 2:
                    e16 = fn.t("ef"); fn.emit(f"{e16} = trunc i32 {ef} to i16"); ef = e16
                fn.emit(f"store i{8 * w} {ef}, i{8 * w}* {p}, align 1")
            else:
                p = self.ptr(fn, sp, f"i{8 * w}")
                v = fn.t("v")
                fn.emit(f"{v} = load i{8 * w}, i{8 * w}* {p}, align 1")
                if w == 2:
                    lo = fn.t("v"); fn.emit(f"{lo} = zext i16 {v} to i32")
                    old = fn.t("v"); fn.emit(f"{old} = call i32 @w32_pack_flags()")
                    hi = fn.t("v"); fn.emit(f"{hi} = and i32 {old}, -65536")
                    v = fn.t("v"); fn.emit(f"{v} = or i32 {lo}, {hi}")
                fn.emit(f"call void @w32_unpack_flags(i32 {v})")
                fn.emit(f"{ns} = add i32 {sp}, {w}")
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
        # movsd/cmpsd with operands are SSE scalar-double instructions, not string ops (a5/a7 string forms also
        # show implicit ES:[EDI],[ESI] memory operands in capstone, so distinguish by having an XMM operand)
        if m in ("movsd", "cmpsd") and ops and any(o.type == X.X86_OP_REG for o in ops):
            pass
        elif m in ("movsb", "movsw", "movsd", "movsq", "stosb", "stosw", "stosd", "lodsb", "lodsw", "lodsd",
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
            z = fn.t("z")
            fn.emit(f"{z} = icmp eq i32 {a}, 0")
            fn.emit(f"store i1 {z}, i1* @zf")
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
            "fisttp": 81, "fcompps": 82, "ftst": 83, "fxam": 84, "flddpi": 85, "fsincos": 86,
            "ficomp": 96, "fisubr": 97, "fidivr": 98, "fbld": 99, "fbstp": 100,
        }
        if m not in kinds:
            return False
        k = kinds[m]
        regs = [self.md.reg_name(op.reg) for op in ops if op.type == X.X86_OP_REG]
        stregs = [r for r in regs if r.startswith("st(")]
        if stregs:
            if len(stregs) >= 2:
                # Two explicit ST operands: FXCH / FCMOVcc list [st0, st(i)]; the DC-form arithmetic
                # ops (fadd/fmul/fsub/fsubr/fdiv/fdivr st(i), st(0)) write st(i) in place, unlike
                # the single-operand D8 forms (st0, st(i)).  Kinds 101..106 are the DC forms.
                if m == "fxch" or m.startswith("fcmov"):
                    idx = int(stregs[-1].strip("st()") or 0)
                else:
                    dc = {"fadd": 101, "fmul": 102, "fsub": 103, "fsubr": 104, "fdiv": 105, "fdivr": 106}.get(m)
                    if dc:
                        k = dc
                    idx = int(stregs[0].strip("st()") or 0)
            else:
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
        if m in ("fnstsw", "fstsw") and ops and ops[0].type == X.X86_OP_REG:
            fn.emit("call void @w32_fpu(i32 34, i32 0, i32 0)")
            return True
        r2 = 0
        if len(ops) > 1 and ops[1].type == X.X86_OP_REG:
            r2 = int(self.md.reg_name(ops[1]).strip("st()") or 0)
        fn.emit(f"call void @w32_fpu(i32 {k}, i32 {addr}, i32 {size})")
        if r2:
            pass
        return True

    def read_xmm_lane(self, fn, op, bits, high=False):
        if op.type == X.X86_OP_REG:
            v = self.read_op(fn, op, 128)
            if high:
                sh = fn.t("sh")
                fn.emit(f"{sh} = lshr i128 {v}, {bits}")
                v = sh
            t = fn.t("tr")
            fn.emit(f"{t} = trunc i128 {v} to i{bits}")
            return t
        return self.mem_load(fn, op, f"i{bits}", bits)

    def sse_src(self, fn, op, bits):
        """second source as i128; scalar memory forms read only their own width (no overread past a page)"""
        if op.type == X.X86_OP_REG or bits == 128:
            return self.read_op(fn, op, 128)
        v = self.mem_load(fn, op, f"i{bits}", bits)
        z = fn.t("sz")
        fn.emit(f"{z} = zext i{bits} {v} to i128")
        return z

    def read_mm_lane(self, fn, op):
        """read an MMX register (low 64 bits) or an m64 operand as an i64"""
        if op.type == X.X86_OP_REG:
            v = self.read_op(fn, op, 128)
            t = fn.t("mt")
            fn.emit(f"{t} = trunc i128 {v} to i64")
            return t
        return self.mem_load(fn, op, "i64", 64)

    def write_xmm_lane(self, fn, op, bits, val, high=False, zero_upper=False):
        if op.type == X.X86_OP_REG:
            e = fn.t("e")
            fn.emit(f"{e} = zext i{bits} {val} to i128")
            if high:
                sh = fn.t("sh")
                fn.emit(f"{sh} = shl i128 {e}, {bits}")
                e = sh
            if zero_upper:
                self.write_op(fn, op, 128, e)
                return
            old = self.read_op(fn, op, 128)
            keep = {32: (1 << 128) - (1 << 32), 64: (1 << 128) - (1 << 64),
                    16: (1 << 128) - (1 << 16), 8: (1 << 128) - (1 << 8)}[bits]
            if high:
                keep = (1 << bits) - 1
            h = fn.t("h")
            fn.emit(f"{h} = and i128 {old}, {keep}")
            r = fn.t("r")
            fn.emit(f"{r} = or i128 {h}, {e}")
            self.write_op(fn, op, 128, r)
            return
        self.mem_store(fn, op, f"i{bits}", val)

    def read_mmx64(self, fn, op):
        if op.type == X.X86_OP_REG:
            v = self.read_op(fn, op, 128)
            t = fn.t("m64")
            fn.emit(f"{t} = trunc i128 {v} to i64")
            return t
        return self.mem_load(fn, op, "i64", 64)

    def write_mmx64(self, fn, op, val):
        if op.type == X.X86_OP_REG:
            z = fn.t("mz")
            fn.emit(f"{z} = zext i64 {val} to i128")
            self.write_op(fn, op, 128, z)
        else:
            self.mem_store(fn, op, "i64", val)

    def sse_mmx(self, fn, ins, ops):
        m = ins.mnemonic.lower()
        if m in PACKED_INT and len(ops) == 2 and ops[0].type == X.X86_OP_REG:
            dst, src = ops
            if self.md.reg_name(dst.reg).startswith("xmm"):
                a, n = self.read_op(fn, dst, 128), 16
                b = self.read_op(fn, src, 128)
                r = fn.t("pi")
                fn.emit(f"{r} = call i128 @cdi_n_{m}(i128 {a}, i128 {b}, i32 {n})")
                self.write_op(fn, dst, 128, r)
            else:
                vals = []
                for o in (dst, src):
                    if o.type == X.X86_OP_IMM:
                        vals.append(str(o.imm & 0xFF))
                        continue
                    v = self.read_mmx64(fn, o)
                    z = fn.t("pz"); fn.emit(f"{z} = zext i64 {v} to i128"); vals.append(z)
                r = fn.t("pi")
                fn.emit(f"{r} = call i128 @cdi_n_{m}(i128 {vals[0]}, i128 {vals[1]}, i32 8)")
                t = fn.t("p64"); fn.emit(f"{t} = trunc i128 {r} to i64")
                self.write_mmx64(fn, dst, t)
            return True
        if m in MMX_BIN:
            h = MMX_BIN[m]
            dst = ops[0]
            dname = self.md.reg_name(dst.reg) if dst.type == X.X86_OP_REG else ""
            is_xmm = dname.startswith("xmm")
            src = ops[1] if len(ops) > 1 else ops[0]
            if is_xmm:
                a = self.read_op(fn, dst, 128)
                b = self.read_op(fn, src, 128)
                r = fn.t("x")
                hx = h + "_x"
                if m in MMX_UNARY:
                    fn.emit(f"{r} = call i128 @{hx}(i128 {b})")
                else:
                    fn.emit(f"{r} = call i128 @{hx}(i128 {a}, i128 {b})")
                self.write_op(fn, dst, 128, r)
            else:
                b = self.read_mmx64(fn, src)
                r = fn.t("x64")
                if m in MMX_UNARY:
                    fn.emit(f"{r} = call i64 @{h}(i64 {b})")
                else:
                    a = self.read_mmx64(fn, dst)
                    fn.emit(f"{r} = call i64 @{h}(i64 {a}, i64 {b})")
                self.write_mmx64(fn, dst, r)
            return True
        if m == "pextrw" and len(ops) == 3:
            src = ops[1]
            is_mm = src.type == X.X86_OP_REG and self.md.reg_name(src.reg).startswith("mm")
            v = self.read_op(fn, src, 128)
            if is_mm:
                t = fn.t("pk"); fn.emit(f"{t} = trunc i128 {v} to i64")
                z = fn.t("pz"); fn.emit(f"{z} = zext i64 {t} to i128"); v = z
            imm = ops[2].imm & 7
            r = fn.t("pr")
            fn.emit(f"{r} = call i32 @cdi_pextrw(i128 {v}, i32 {imm})")
            self.write_op(fn, ops[0], 32, r)
            return True
        if m == "pmovmskb" and len(ops) == 2:
            src = ops[1]
            is_mm = src.type == X.X86_OP_REG and self.md.reg_name(src.reg).startswith("mm")
            v = self.read_op(fn, src, 128)
            r = fn.t("pm")
            fn.emit(f"{r} = call i32 @cdi_pmovmskb(i128 {v}, i32 {8 if is_mm else 16})")
            self.write_op(fn, ops[0], 32, r)
            return True
        if m == "pinsrw" and len(ops) == 3:
            dst, src = ops[0], ops[1]
            dname = self.md.reg_name(dst.reg) if dst.type == X.X86_OP_REG else ""
            is_mm = dname.startswith("mm")
            imm = ops[2].imm & 7
            if src.type == X.X86_OP_MEM:
                sv = self.mem_load(fn, src, "i16", 16)
                sv32 = fn.t("ps"); fn.emit(f"{sv32} = zext i16 {sv} to i32"); sv = sv32
            else:
                sv = self.read_op(fn, src, 32)
                sw = fn.t("psw"); fn.emit(f"{sw} = and i32 {sv}, 65535"); sv = sw
            if is_mm:
                d64 = self.read_mmx64(fn, dst)
                dz = fn.t("pdz"); fn.emit(f"{dz} = zext i64 {d64} to i128")
                r = fn.t("pins")
                fn.emit(f"{r} = call i128 @cdi_pinsrw(i128 {dz}, i32 {sv}, i32 {imm})")
                t = fn.t("p64"); fn.emit(f"{t} = trunc i128 {r} to i64")
                self.write_mmx64(fn, dst, t)
            else:
                dv = self.read_op(fn, dst, 128)
                r = fn.t("pins")
                fn.emit(f"{r} = call i128 @cdi_pinsrw(i128 {dv}, i32 {sv}, i32 {imm})")
                self.write_op(fn, dst, 128, r)
            return True
        return False

    def sse(self, fn, ins, ops, nxt):
        m = ins.mnemonic.lower()
        name = None
        if self.sse_mmx(fn, ins, ops):
            return True
        if m in SSE_MOVE:
            if len(ops) != 2:
                return False
            dst, src = ops[0], ops[1]
            if m in ("movss", "movsd"):
                bits = 32 if m == "movss" else 64
            elif m in ("movd", "movq", "movntq"):
                bits = 32 if m == "movd" else 64
            elif m in ("movlps", "movlpd", "movhps", "movhpd"):
                bits = 64
            else:
                bits = 128
            if bits == 128:
                self.write_op(fn, dst, 128, self.read_op(fn, src, 128))
                return True
            high = m in ("movhps", "movhpd")
            # memory->xmm scalar loads clear the unused upper lanes on x86
            zero_upper = (dst.type == X.X86_OP_REG and src.type != X.X86_OP_REG
                          and m in ("movss", "movsd", "movd", "movq")) or (
                          dst.type == X.X86_OP_REG and m in ("movd", "movq"))     # movd/movq zero-extend from registers too
            self.write_xmm_lane(fn, dst, bits, self.read_xmm_lane(fn, src, bits, high),
                                high=high, zero_upper=zero_upper)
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
            fn.emit("store i1 false, i1* @sf")
            return True
        fc = re.fullmatch(r"cmp(eq|lt|le|unord|neq|nlt|nle|ord)([ps][sd])", m)
        if fc and len(ops) == 2:
            pred = ("eq", "lt", "le", "unord", "neq", "nlt", "nle", "ord").index(fc[1])
            va, vb = self.read_op(fn, ops[0], 128), self.sse_src(fn, ops[1], {"ss": 32, "sd": 64}.get(fc[2], 128))
            r = fn.t("fc")
            fn.emit(f"{r} = call i128 @cdi_fcmp(i128 {va}, i128 {vb}, i32 {pred}, i32 {('ps', 'ss', 'pd', 'sd').index(fc[2])})")
            self.write_op(fn, ops[0], 128, r)
            return True
        ci = re.fullmatch(r"cvt(t?)s([sd])2si", m)
        if ci and len(ops) == 2:
            v = self.sse_src(fn, ops[1], 64 if ci[2] == "d" else 32)
            r = fn.t("ci")
            fn.emit(f"{r} = call i32 @cdi_f2i(i128 {v}, i32 {int(ci[2] == 'd')}, i32 {int(bool(ci[1]))})")
            self.write_op(fn, ops[0], 32, r)
            return True
        if m in ("shufps", "shufpd", "pshufd", "pshuflw", "pshufhw") and len(ops) >= 3 and ops[2].type == X.X86_OP_IMM:
            imm = ops[2].imm & 0xff
            r = fn.t("x")
            if m in ("shufps", "shufpd"):
                a = self.read_op(fn, ops[0], 128)
                b = self.read_op(fn, ops[1], 128)
                fn.emit(f"{r} = call i128 @cdi_{m}_imm(i128 {a}, i128 {b}, i32 {imm})")
            else:
                src = self.read_op(fn, ops[1], 128)
                fn.emit(f"{r} = call i128 @cdi_{m}_imm(i128 {src}, i32 {imm})")
            self.write_op(fn, ops[0], 128, r)
            return True
        if m in ("cvtps2pi", "cvttps2pi") and len(ops) == 2:
            s = self.read_xmm_lane(fn, ops[1], 64)
            r = fn.t("x")
            fn.emit(f"{r} = call i128 @cdi_{m}(i64 {s})")
            self.write_op(fn, ops[0], 128, r)
            return True
        if m == "cvtpi2ps" and len(ops) == 2:
            d = self.read_op(fn, ops[0], 128)
            s = self.read_mm_lane(fn, ops[1])
            r = fn.t("x")
            fn.emit(f"{r} = call i128 @cdi_cvtpi2ps(i128 {d}, i64 {s})")
            self.write_op(fn, ops[0], 128, r)
            return True
        if m == "pshufw" and len(ops) >= 3 and ops[2].type == X.X86_OP_IMM:
            imm = ops[2].imm & 0xff
            s = self.read_mm_lane(fn, ops[1])
            r = fn.t("x")
            fn.emit(f"{r} = call i128 @cdi_pshufw_imm(i64 {s}, i32 {imm})")
            self.write_op(fn, ops[0], 128, r)
            return True
        if m in SSE_HELPERS:
            h, n = SSE_HELPERS[m]
            if m in ("cvtsi2ss", "cvtsi2sd"):
                # scalar int source: keep the 32-bit value in the low lane
                s = self.read_op(fn, ops[1], 32)
                z = fn.t("z")
                fn.emit(f"{z} = zext i32 {s} to i128")
                dst = self.read_op(fn, ops[0], 128)
                vals = [dst, z]
            elif len(ops) >= 3 and ops[2].type == X.X86_OP_IMM:
                # 3-operand form with immediate byte: helpers take (src, imm)
                vals = [self.read_op(fn, ops[1], 128), self.read_op(fn, ops[2], 128)]
            elif n == 2:
                # two-operand form: dest xmm (also the first source) + xmm/m128 source
                w = {"ss": 32, "sd": 64}.get(m[-2:], 128) if not m.startswith("cvt") else {"cvtss2sd": 32, "cvtsd2ss": 64}.get(m, 128)
                vals = [self.read_op(fn, ops[0], 128), self.sse_src(fn, ops[1], w)]
            else:
                src = ops[1] if len(ops) > 1 else ops[0]
                vals = [self.read_op(fn, src, 128)]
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
declare i32 @w32_shift(i32, i32, i32, i32)
declare i32 @w32_rotate(i32, i32, i32, i32)
declare i32 @w32_imul_lo(i32, i32)
declare i32 @w32_idiv8_quot(i32, i32)
declare i32 @w32_idiv8_rem(i32, i32)
declare i32 @w32_div8_quot(i32, i32)
declare i32 @w32_div8_rem(i32, i32)
declare i32 @w32_idiv16_quot(i32, i32, i32)
declare i32 @w32_idiv16_rem(i32, i32, i32)
declare i32 @w32_div16_quot(i32, i32, i32)
declare i32 @w32_div16_rem(i32, i32, i32)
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
declare i32 @w32_pack_flags()
declare void @w32_unpack_flags(i32)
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
declare void @w32_fpu_reg(i32, i32)
declare i8* @w32_setjmp_slot(i32)
declare void @w32_guest_longjmp(i32, i32)
declare i32 @_setjmp(i8*) returns_twice"""


def sse_decls():
    out = ["declare i32 @cdi_comis(i128, i128, i32)"]
    for name, n in sorted(set(SSE_HELPERS.values())):
        out.append(f"declare i128 @{name}(" + ", ".join(["i128"] * n) + ")")
    out.append("declare i128 @cdi_shufps_imm(i128, i128, i32)")
    out.append("declare i128 @cdi_shufpd_imm(i128, i128, i32)")
    for nm in ("pshufd", "pshuflw", "pshufhw"):
        out.append(f"declare i128 @cdi_{nm}_imm(i128, i32)")
    out.append("declare i128 @cdi_pshufw_imm(i64, i32)")
    out.append("declare i128 @cdi_cvtps2pi(i64)")
    out.append("declare i128 @cdi_cvttps2pi(i64)")
    out.append("declare i128 @cdi_cvtpi2ps(i128, i64)")
    out.append("declare i64 @cdi_pswapd(i64)")
    out.append("declare i128 @cdi_pswapd_x(i128)")
    for nm in ("pfrcp", "pfrsqrt", "pi2fd", "pf2id"):
        out.append(f"declare i64 @cdi_{nm}(i64)")
        out.append(f"declare i128 @cdi_{nm}_x(i128)")
    for nm in ("pfmul","pfadd","pfsub","pfsubr","pfacc","pfnacc","pfpnacc","pfrcpit1","pfrcpit2",
               "pfrsqit1","pfcmpeq","pfcmpge","pfcmpgt","pfmax","pfmin"):
        out.append(f"declare i64 @cdi_{nm}(i64, i64)")
        out.append(f"declare i128 @cdi_{nm}_x(i128, i128)")
    for nm in ("punpckhdq","punpckldq","pmaddwd","pmullw","packuswb","psubsw","psubq","pmaxsw"):
        out.append(f"declare i64 @cdi_{nm}(i64, i64)")
        out.append(f"declare i128 @cdi_{nm}_x(i128, i128)")
    for nm in sorted(PACKED_INT):
        out.append(f"declare i128 @cdi_n_{nm}(i128, i128, i32)")
    out.append("declare i128 @cdi_fcmp(i128, i128, i32, i32)")
    out.append("declare i32 @cdi_f2i(i128, i32, i32)")
    out.append("declare i32 @cdi_pextrw(i128, i32)")
    out.append("declare i32 @cdi_pmovmskb(i128, i32)")
    out.append("declare i128 @cdi_pinsrw(i128, i32, i32)")
    return "\n".join(out)


def bank_decls(used=()):
    d = ["@_asm_program_counter = linkonce_odr hidden thread_local global i64 0"]
    d += [f"@{f} = linkonce_odr hidden thread_local global i1 false" for f in ("cf", "af", "pf", "zf", "sf", "tf", "if", "df", "of")]
    d += [f"@{r} = linkonce_odr hidden thread_local global i32 0" for r in ("eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
                                                       "eflags", "__fs_base", "__gs_base", "__tls_tp")]
    d += [f"@{i} = linkonce_odr hidden thread_local global i128 0, align 16" for i in ("xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5",
                                                                    "xmm6", "xmm7")]
    d += [f"@st{i} = linkonce_odr hidden thread_local global x86_fp80 0xK00000000000000000000" for i in range(8)]
    d += [f"@mm{i} = linkonce_odr hidden thread_local global i128 0, align 16" for i in range(8)]
    d += ["@fptop = linkonce_odr hidden thread_local global i8 0", "@fpu_cw = linkonce_odr hidden thread_local global i16 895",
          "@fpu_sw = linkonce_odr hidden thread_local global i16 0", "@__tls_arena = linkonce_odr hidden thread_local global [65536 x i8] zeroinitializer"]
    if used:
        d = [x for x in d if x.split(" =")[0][1:] in used]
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
    used = set()
    for b in bodies:
        used.update(re.findall(r"@([A-Za-z_][A-Za-z0-9_]*)\b", b))
    hdr.append(bank_decls(used))
    hdr.append(HELPER_DECLS)
    hdr.append(sse_decls())
    with open(out, "w") as f:
        f.write("\n".join(hdr) + "\n\n" + "\n".join(bodies))


def emit_chunk_stream(out, defined_list, used, all_starts, all_refs, chunk_id, part_path):
    """Stream one chunk from its spooled function bodies: same header as emit_module, low peak memory."""
    defined = set(defined_list)
    hdr = [
        f"; generated by lift_pe.py chunk {chunk_id} - i386 PE -> i32-register IR for the w32 runtime",
        'target datalayout = "e-m:e-i8:8:32-i16:16:32-i64:64-i128:128-n32:64-S128"',
        'target triple = "aarch64-unknown-linux-gnu"',
        "",
    ]
    hdr.extend(f"declare i32 @f_{PFX}{x:x}()" for x in sorted((set(all_starts) | all_refs) - defined))
    hdr.append(bank_decls(used))
    hdr.append(HELPER_DECLS)
    hdr.append(sse_decls())
    with open(out, "w") as f:
        f.write("\n".join(hdr) + "\n\n")
        with open(part_path) as pf:
            while True:
                b = pf.read(1 << 20)
                if not b:
                    break
                f.write(b)


def main():
    import gc
    gc.disable()   # 233k Fn objects with ~7M line strings: cyclic GC passes cost minutes and collect nothing
    ap = argparse.ArgumentParser()
    ap.add_argument("pe")
    ap.add_argument("--outdir", required=True)
    ap.add_argument("--chunks", type=int, default=1)
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--only", default=None, help="comma-separated hex start addresses (pilot)")
    ap.add_argument("--prefix", default="", help="symbol prefix per image (dlls)")
    ap.add_argument("--entry", default="", help="comma-separated hex addresses that must be function entries (coroutine starts)")
    ap.add_argument("--load-base", default=None, help="map/assemble at this base instead of the PE preferred base")
    a = ap.parse_args()

    global PFX
    PFX = a.prefix
    pe = PE(a.pe, int(a.load_base, 16) if a.load_base else None)
    os.makedirs(a.outdir, exist_ok=True)
    starts = discover(pe, None)
    starts |= {int(x.split('+')[1], 16) if '+' in x else int(x, 16) - pe.base for x in a.entry.split(',') if x}
    bounds = find_function_bounds(pe, starts, None)
    if a.only:
        want = {int(x, 16) for x in a.only.split(",")}
        missing = want.difference(bounds)
        if missing:
            ap.error("undiscovered function RVAs: " + ", ".join(hex(v) for v in sorted(missing)))
        bounds = {k: v for k, v in bounds.items() if k in want}
    order = sorted(bounds)
    if a.limit:
        order = order[:a.limit]
    print(f"functions: {len(bounds)} discovered, lifting {len(order)}")

    em = Emitter(pe, a, known_starts=bounds)
    n = max(1, a.chunks)
    spool_dir = os.path.join(a.outdir, "spool")
    os.makedirs(spool_dir, exist_ok=True)
    for old in os.listdir(spool_dir):
        if old.endswith(".part"):
            os.remove(os.path.join(spool_dir, old))
    spool = [open(os.path.join(spool_dir, f"c{c:02d}.part"), "w") for c in range(n)]
    defs = [[] for _ in range(n)]
    used_by = [set() for _ in range(n)]
    all_refs = set()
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
            body = fn.body()
            cid = len(lifted) % n
            spool[cid].write(body)
            spool[cid].write("\n")
            defs[cid].append(s)
            used_by[cid].update(re.findall(r"@([A-Za-z_][A-Za-z0-9_]*)\b", body))
            for m in pat.finditer(body):
                all_refs.add(int(m.group(1), 16))
            lifted.add(s)
            if len(lifted) % 200 == 0:
                print(f"  {len(lifted)} fns, {covered} insns, {len(em.unhandled)} unhandled mnemonics", flush=True)
        # fixpoint: a target the emitter turned into a call (branch out of range, short jcc target, ...) must
        # itself be lifted, otherwise it is a stub that silently skips code and its epilogue pops (W12)
        new = {t for t in all_refs if t not in bounds and pe.is_code(t)}
        if not new or rounds >= 40:
            print(f"fixpoint: {len(new)} unresolved targets after {rounds} extra round(s)")
            break
        rounds += 1
        print(f"fixpoint round {rounds}: +{len(new)} starts (was {len(bounds)})")
        starts |= new
        bounds = find_function_bounds(pe, starts, None)
        em.known_starts = set(bounds)
        em.bounds = bounds
    order = sorted(lifted)
    for f in spool:
        f.close()
    print(f"functions: {len(bounds)} discovered, lifted {len(order)}")

    # chunks were filled round-robin while streaming; write header + concatenate each spool part
    for c in range(n):
        if not defs[c]:
            continue
        out = os.path.join(a.outdir, f"c{c:02d}.ll")
        part_path = os.path.join(spool_dir, f"c{c:02d}.part")
        emit_chunk_stream(out, defs[c], used_by[c], order, all_refs, c, part_path)
        print(f"wrote {out}: {len(defs[c])} functions, {os.path.getsize(out) / 1e6:.1f} MB")
        os.remove(part_path)
    try:
        os.rmdir(spool_dir)
    except OSError:
        pass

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
