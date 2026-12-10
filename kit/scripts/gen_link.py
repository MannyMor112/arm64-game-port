#!/usr/bin/env python3
"""gen_link.py - static "dynamic linker" for lifted x86 images under projects/warzone2100/.
Adapted from projects/dwarf-fortress/scripts/gen_link.py with PIE e_entry handling (+B) and
--profile spike|wz selection + optional img_embed.S generation for self-contained .so/APK builds.

Usage: gen_link.py [--profile spike|wz] [--images img1,img2,...]
"""
import argparse
import collections
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from aaconf import IMPV_BASE, ROOT, TARGETS  # noqa: E402
from elftools.elf.elffile import ELFFile  # noqa: E402
from elftools.elf.relocation import RelocationSection  # noqa: E402

PROFILES = {
    "spike": ["spike"],
    "wz": ["wz", "stdcxx", "gcc_s"],
}
TPOFF_ARENA = 0x8000
RUN = os.path.join(ROOT, "build/run")
GEN = os.path.join(ROOT, "src/gen")

RAW = {
    "__libc_start_main", "__tls_get_addr", "__cxa_finalize", "__cxa_atexit", "__cxa_thread_atexit_impl",
    "atexit", "__printf_chk", "__fprintf_chk", "__sprintf_chk", "__snprintf_chk", "printf", "fprintf", "sprintf",
    "snprintf", "__isoc99_sscanf", "sscanf", "__isoc99_fscanf", "__isoc23_sscanf", "__isoc23_strtol",
    "asprintf", "dprintf", "ov_open_callbacks", "powl",
    "_setjmp", "__longjmp_chk", "_dl_find_object", "dl_iterate_phdr", "__register_frame_info", "__deregister_frame_info",
}
WEAK_ZERO = {
    "_ITM_RU1", "_ITM_RU8", "_ITM_addUserCommitAction", "_ITM_deregisterTMCloneTable", "_ITM_memcpyRnWt",
    "_ITM_memcpyRtWn", "_ITM_registerTMCloneTable", "_ZGTtdlPv", "_ZGTtnam", "__gmon_start__",
}


class Image:
    def __init__(self, name):
        t = TARGETS[name]
        self.name, self.B, self.path = name, t["B"], t["bin"]
        self.data = open(self.path, "rb").read()
        self.elf = ELFFile(open(self.path, "rb"))
        self.loads = [s for s in self.elf.iter_segments() if s["p_type"] == "PT_LOAD"]
        self.lo = self.loads[0]["p_vaddr"] & ~0xfff
        self.hi_file = max(s["p_vaddr"] + s["p_filesz"] for s in self.loads)
        self.hi_mem = max(s["p_vaddr"] + s["p_memsz"] for s in self.loads)
        self.blob = bytearray(self.hi_file - self.lo)
        for s in self.loads:
            v, o, n = s["p_vaddr"], s["p_offset"], s["p_filesz"]
            self.blob[v - self.lo:v - self.lo + n] = self.data[o:o + n]
        tls = [s for s in self.elf.iter_segments() if s["p_type"] == "PT_TLS"]
        self.tls = (tls[0]["p_memsz"], tls[0]["p_align"], tls[0]["p_filesz"], tls[0]["p_vaddr"]) if tls else None
        relro = [s for s in self.elf.iter_segments() if s["p_type"] == "PT_GNU_RELRO"]
        self.relro = (relro[0]["p_vaddr"], relro[0]["p_vaddr"] + relro[0]["p_memsz"]) if relro else None
        self.dynsym = self.elf.get_section_by_name(".dynsym")
        self.syms = list(self.dynsym.iter_symbols())
        vs = self.elf.get_section_by_name(".gnu.version")
        self.hidden_ver = [
            bool(vs.get_symbol(i)["ndx"] if isinstance(vs.get_symbol(i)["ndx"], int) and
                 vs.get_symbol(i)["ndx"] & 0x8000 else False)
            for i in range(len(self.syms))
        ] if vs is not None else [False] * len(self.syms)
        self.defs = {}
        for i, s in enumerate(self.syms):
            if not s.name or s["st_shndx"] == "SHN_UNDEF":
                continue
            if s["st_info"]["bind"] not in ("STB_GLOBAL", "STB_WEAK", "STB_GNU_UNIQUE", "STB_LOOS"):
                continue
            prev = self.defs.get(s.name)
            if prev is None or (prev[3] and not self.hidden_ver[i]):
                self.defs[s.name] = (s["st_value"], s["st_size"], s["st_info"]["type"], self.hidden_ver[i])
        self.dyn = {}
        for sec in self.elf.iter_sections():
            if sec["sh_type"] == "SHT_DYNAMIC":
                for tag in sec.iter_tags():
                    self.dyn.setdefault(tag.entry.d_tag, tag.entry.d_val)
        self.module = 0

    def put64(self, v, val):
        off = v - self.lo
        if not 0 <= off <= len(self.blob) - 8:
            raise ValueError(f"{self.name}: reloc slot 0x{v:x} outside file image")
        struct.pack_into("<Q", self.blob, off, val & 0xFFFFFFFFFFFFFFFF)

    def get(self, v, n):
        off = v - self.lo
        return bytes(self.blob[off:off + n]) if 0 <= off and off + n <= len(self.blob) else None

    def relocs(self):
        for sec in self.elf.iter_sections():
            if isinstance(sec, RelocationSection) and sec["sh_type"] == "SHT_RELA":
                for r in sec.iter_relocations():
                    yield r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--profile", choices=sorted(PROFILES), default="wz")
    ap.add_argument("--images", help="Comma-separated image list overriding --profile")
    args = ap.parse_args()

    order = args.images.split(",") if args.images else list(PROFILES[args.profile])
    reloc_order = list(reversed(order))
    imgs = {n: Image(n) for n in order}

    tls_off, mod_of, nxt, mid = {}, {}, 0, 1
    for n in order:
        im = imgs[n]
        if im.tls:
            memsz, align, filesz, vaddr = im.tls
            al = max(align, 1)
            nxt = (nxt + memsz + al - 1) // al * al
            tls_off[n] = -nxt
            im.module = mid
            mod_of[mid] = n
            mid += 1
    assert nxt < TPOFF_ARENA - 0x100, "static TLS larger than the arena half"

    natives = collections.OrderedDict()
    fixups = []
    stats = collections.Counter()

    def native_index(name, kind):
        if name not in natives:
            natives[name] = (len(natives), kind)
        return natives[name][0]

    def lookup(name):
        for n in order:
            d = imgs[n].defs.get(name)
            if d:
                return n, d
        return None, None

    def sym_target(im, r):
        si = r["r_info_sym"]
        s = im.syms[si]
        if si == 0:
            return ("self", im)
        name = s.name
        if s["st_shndx"] != "SHN_UNDEF" and s["st_info"]["bind"] == "STB_LOCAL":
            return ("lifted", im.B + s["st_value"])
        j, d = lookup(name)
        if d is not None:
            if d[2] == "STT_TLS":
                return ("tls", (j, d[0]))
            return ("lifted", imgs[j].B + d[0])
        if name in WEAK_ZERO or s["st_info"]["bind"] == "STB_WEAK":
            return ("zero", name)
        if s["st_info"]["type"] == "STT_OBJECT" or name in ("stdout", "stderr", "stdin"):
            return ("native_data", name)
        return ("native_func", native_index(name, "func"))

    copy_jobs = []
    for n in reloc_order:
        im = imgs[n]
        for r in im.relocs():
            t = r["r_info_type"]
            slot, add = r["r_offset"], r["r_addend"]
            if t == 8:  # R_X86_64_RELATIVE
                im.put64(slot, im.B + add)
                stats[f"{n}:RELATIVE"] += 1
            elif t in (1, 6, 7):  # 64, GLOB_DAT, JUMP_SLOT
                k, v = sym_target(im, r)
                a = add if t == 1 else 0
                if k == "lifted":
                    im.put64(slot, v + a)
                    stats[f"{n}:sym->lifted"] += 1
                elif k == "native_func":
                    im.put64(slot, IMPV_BASE + 16 * v + a)
                    stats[f"{n}:sym->native_func"] += 1
                elif k == "native_data":
                    im.put64(slot, 0)
                    fixups.append((n, slot, "DLSYM", im.syms[r["r_info_sym"]].name, a, 0))
                    native_index(im.syms[r["r_info_sym"]].name, "data")
                    stats[f"{n}:sym->native_data"] += 1
                elif k == "zero":
                    im.put64(slot, 0)
                    stats[f"{n}:sym->weak0"] += 1
                else:
                    raise SystemExit(f"{n}: unexpected symbol reloc target {k} at 0x{slot:x}")
            elif t == 5:  # COPY
                s = im.syms[r["r_info_sym"]]
                copy_jobs.append((n, slot, s.name, s["st_size"]))
            elif t == 18:  # TPOFF64
                k, v = sym_target(im, r)
                j, val = v if k == "tls" else (n, imgs[n].syms[r["r_info_sym"]]["st_value"])
                im.put64(slot, tls_off[j] + val + add)
                stats[f"{n}:TPOFF64"] += 1
            elif t == 16:  # DTPMOD64
                k, v = sym_target(im, r)
                j = v[0] if k == "tls" else n
                im.put64(slot, imgs[j].module)
                stats[f"{n}:DTPMOD64"] += 1
            elif t == 17:  # DTPOFF64
                k, v = sym_target(im, r)
                val = v[1] if k == "tls" else imgs[n].syms[r["r_info_sym"]]["st_value"]
                im.put64(slot, val + add)
                stats[f"{n}:DTPOFF64"] += 1
            else:
                raise SystemExit(f"{n}: unhandled relocation type {t} at 0x{slot:x}")

    for n, slot, name, size in copy_jobs:
        j = None
        for cand in order[1:]:
            if name in imgs[cand].defs:
                j = cand
                break
        if j is not None:
            v, sz, _, _ = imgs[j].defs[name]
            b = imgs[j].get(v, size)
            if b is None:
                b = bytes(size)
            im_n = imgs[n]
            end = slot - im_n.lo + size
            if end > len(im_n.blob):
                im_n.blob.extend(bytes(end - len(im_n.blob)))
            im_n.blob[slot - im_n.lo:slot - im_n.lo + size] = b
            stats[f"{n}:COPY<-lifted"] += 1
        else:
            fixups.append((n, slot, "COPY", name, 0, size))
            native_index(name, "data")
            stats[f"{n}:COPY<-native"] += 1

    for n in order:
        imgs[n].hi_file = imgs[n].lo + len(imgs[n].blob)
        assert imgs[n].hi_file <= imgs[n].hi_mem
    os.makedirs(RUN, exist_ok=True)
    os.makedirs(GEN, exist_ok=True)
    for n in order:
        open(os.path.join(RUN, f"img_{n}.bin"), "wb").write(imgs[n].blob)

    plt_rows = []
    for n in order:
        for l in open(os.path.join(ROOT, "build/ir", n, "plt-targets.tsv")):
            if l.startswith("#"):
                continue
            stub, _, slot, ty, sym = l.rstrip("\n").split("\t")
            j, d = lookup(sym)
            if d is not None and d[2] in ("STT_FUNC", "STT_GNU_IFUNC"):
                plt_rows.append((int(stub, 16), n, sym, "lifted", imgs[j].B + d[0]))
            elif d is not None:
                raise SystemExit(f"PLT stub for non-function {sym}")
            else:
                k = native_index(sym, "func")
                plt_rows.append((int(stub, 16), n, sym, "raw" if sym in RAW else "native", k))

    S = [
        "/* GENERATED by scripts/gen_link.py - do not edit. */",
        '\t.section cd_x86entry,"ax",%progbits',
    ]

    def adapter(lab, name, k, how):
        S.extend([
            f"\t.globl {lab}",
            f"\t.hidden {lab}",
            f"\t.type {lab}, %function",
            "\t.p2align 4",
            f"{lab}:  /* {name} */",
        ])
        if how == "raw":
            S.append(f"\tb\t__x86raw_{name}")
        else:
            S.extend([
                "\tadrp\tx14, __cd_import_ptrs",
                "\tadd\tx14, x14, :lo12:__cd_import_ptrs",
                f"\tldr\tx14, [x14, #{8 * k}]" if 8 * k < 32760 else f"\tmov\tx15, #{8 * k}\n\tldr\tx14, [x14, x15]",
                f"\tmov\tw15, #{k}" if k < 65536 else f"\tmovz\tw15, #{k & 0xffff}\n\tmovk\tw15, #{(k >> 16) & 0xffff}, lsl #16",
                "\tb\t__cd_x86_call_native",
            ])
        S.append(f"\t.size {lab}, .-{lab}")

    for stub, n, sym, kind, v in plt_rows:
        lab = f"unknown_{stub:x}"
        if kind == "lifted":
            S.extend([
                f"\t.globl {lab}",
                f"\t.hidden {lab}",
                f"\t.type {lab}, %function",
                "\t.p2align 2",
                f"{lab}:  /* {n}: {sym} -> lifted */",
                f"\tb\tfunction_{v:x}",
                f"\t.size {lab}, .-{lab}",
            ])
        else:
            adapter(lab, sym, v, kind)

    S.extend([
        "\t.section .rodata",
        "\t.globl cd_stubtrace_n",
        "\t.hidden cd_stubtrace_n",
        "\t.p2align 2",
        "cd_stubtrace_n: .word 0",
        "\t.globl cd_stubtrace_names",
        "\t.hidden cd_stubtrace_names",
        "cd_stubtrace_names: .byte 0",
        '\t.section cd_x86entry,"ax",%progbits',
    ])

    for name, (k, kind) in natives.items():
        if kind == "func":
            adapter(f"__cd_impv_{k}", name, k, "raw" if name in RAW else "native")

    S += [
        '\t.section .data.rel.ro,"aw",%progbits',
        "\t.p2align 3",
        "\t.globl __df_impv_table",
        "\t.hidden __df_impv_table",
        "__df_impv_table:",
    ]
    for name, (k, kind) in natives.items():
        S.append(f"\t.quad {'__cd_impv_' + str(k) if kind == 'func' else '0'}  /* {k} {name} */")
    S.append('\t.section .note.GNU-stack,"",%progbits')
    open(os.path.join(GEN, "plt_entries.S"), "w").write("\n".join(S) + "\n")

    with open(os.path.join(RUN, "plt-map.tsv"), "w") as f:
        f.write("# stub VMA\timage\timport\tresolution\ttarget (lifted VMA | native index)\n")
        for stub, n, sym, kind, v in plt_rows:
            f.write(f"0x{stub:x}\t{n}\t{sym}\t{kind}\t{hex(v) if kind == 'lifted' else v}\n")
    with open(os.path.join(RUN, "impv.tsv"), "w") as f:
        f.write("# k\tname\tIMPV\tkind\n")
        for name, (k, kind) in natives.items():
            f.write(f"{k}\t{name}\t0x{IMPV_BASE + 16 * k:x}\t{kind}{' raw' if name in RAW else ''}\n")

    # Embedded blob assembly for self-contained .so / APK builds (-DDF_EMBED_IMAGES)
    E_S = [
        "/* GENERATED by scripts/gen_link.py - do not edit. */",
        '\t.section .rodata,"a",%progbits',
    ]
    for i, n in enumerate(order):
        E_S.extend([
            f"\t.globl __wz_img_blob_{i}",
            f"\t.hidden __wz_img_blob_{i}",
            "\t.p2align 4",
            f"__wz_img_blob_{i}:",
            f'\t.incbin "build/run/img_{n}.bin"',
            f"\t.globl __wz_img_blob_{i}_end",
            f"\t.hidden __wz_img_blob_{i}_end",
            f"__wz_img_blob_{i}_end:",
        ])
    E_S.append('\t.section .note.GNU-stack,"",%progbits')
    open(os.path.join(GEN, "img_embed.S"), "w").write("\n".join(E_S) + "\n")

    C = ["/* GENERATED by scripts/gen_link.py - do not edit. */", '#include "../df_rt.h"', ""]
    C.append(f"const int df_nimages = {len(order)};")
    C.append("const struct df_image df_images[] = {")
    for n in order:
        im = imgs[n]
        segs = ", ".join(f"{{0x{s['p_vaddr']:x}, 0x{s['p_memsz']:x}, {s['p_flags']}}}" for s in im.loads)
        rr = f"0x{im.relro[0]:x}, 0x{im.relro[1]:x}" if im.relro else "0, 0"
        ini = im.dyn.get("DT_INIT", 0)
        ia = im.dyn.get("DT_INIT_ARRAY", 0)
        ias = im.dyn.get("DT_INIT_ARRAYSZ", 0)
        fa = im.dyn.get("DT_FINI_ARRAY", 0)
        fas = im.dyn.get("DT_FINI_ARRAYSZ", 0)
        fi = im.dyn.get("DT_FINI", 0)
        C.append(
            f'  {{"{n}", 0x{im.B:x}ULL, 0x{im.lo:x}ULL, 0x{im.hi_file:x}ULL, 0x{im.hi_mem:x}ULL, {len(im.loads)}, '
            f"{{{segs}}}, {rr}, 0x{ini:x}, 0x{ia:x}, {ias}, 0x{fi:x}, 0x{fa:x}, {fas}, "
            f"{tls_off.get(n, 0)}, {im.tls[0] if im.tls else 0}, {im.module}}},"
        )
    C.append("};")
    C.append(f"const uint64_t df_impv_base = 0x{IMPV_BASE:x}ULL;")
    C.append(f"const int df_import_n = {len(natives)};")
    C.append(f"void *__cd_import_ptrs[{max(len(natives), 1)}] CD_HIDDEN;")
    C.append("const char *const df_import_names[] = {")
    C.extend(f'  "{name}",' for name in natives)
    if not natives:
        C.append('  0,')
    C.append("};")
    C.append("const unsigned char df_import_is_func[] = {")
    C.extend(f"  {1 if kind == 'func' else 0}," for name, (k, kind) in natives.items())
    if not natives:
        C.append("  0,")
    C.append("};")
    C.append(f"const unsigned df_fixups_n = {len(fixups)};")
    C.append("const struct df_fixup df_fixups[] = {")
    for n, slot, kind, name, add, size in fixups:
        C.append(f'  {{{order.index(n)}, 0x{imgs[n].B + slot:x}ULL, DF_FIX_{kind}, "{name}", {add}, {size}}},')
    if not fixups:
        C.append("  {0, 0, 0, 0, 0, 0},")
    C.append("};")
    C.append(f"const long df_static_tls_size = {nxt};")
    C.append("/* embedded blobs (only referenced when built with -DDF_EMBED_IMAGES) */")
    C.append("#ifdef DF_EMBED_IMAGES")
    for i in range(len(order)):
        C.append(f"extern const unsigned char __wz_img_blob_{i}[] CD_HIDDEN;")
        C.append(f"extern const unsigned char __wz_img_blob_{i}_end[] CD_HIDDEN;")
    C.append("const struct df_embed_blob df_embed_blobs[] = {")
    for i in range(len(order)):
        C.append(f"  {{ __wz_img_blob_{i}, __wz_img_blob_{i}_end }},")
    C.append("};")
    C.append("#endif")
    C.append("/* raw (lifted-convention) entries, src/x86raw.c */")
    for nm in sorted({r[2] for r in plt_rows if r[3] == "raw"} | {nm for nm, (k, kd) in natives.items() if nm in RAW and kd == "func"}):
        C.append(f"uint64_t __x86raw_{nm}(void);")
    open(os.path.join(GEN, "link_gen.c"), "w").write("\n".join(C) + "\n")

    entry_im = imgs[order[0]]
    e = entry_im.B + entry_im.elf.header["e_entry"]
    H = [
        "/* GENERATED by scripts/gen_link.py - do not edit. */",
        "#pragma once",
        f"#define DF_ENTRY 0x{e:x}ULL",
        f"#define DF_NIMAGES {len(order)}",
        f"#define DF_IMPV_BASE 0x{IMPV_BASE:x}ULL",
        f"#define DF_IMPV_N {len(natives)}",
        f"#define DF_TPOFF_ARENA 0x{TPOFF_ARENA:x}",
        f'#define DF_DEFAULT_IMG_DIR "{RUN}"',
    ]
    open(os.path.join(GEN, "link_gen.h"), "w").write("\n".join(H) + "\n")

    nf = sum(1 for _, (k, kind) in natives.items() if kind == "func")
    print(f"gen_link[{','.join(order)}]: entry=0x{e:x}; images {', '.join(f'{n}:{len(imgs[n].blob)}B' for n in order)}; TLS {tls_off} (static {nxt} B)")
    print(f"  natives: {nf} functions, {len(natives) - nf} data; runtime fixups {len(fixups)}; PLT stubs {len(plt_rows)}")
    print("  " + ", ".join(f"{k}={v}" for k, v in sorted(stats.items())))


if __name__ == "__main__":
    main()
