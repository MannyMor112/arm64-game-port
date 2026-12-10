#!/usr/bin/env python3
"""pass_eh.py - wrap lifted functions containing C++ catch clauses with @__wz_eh_tramp.

Usage: DF_IMAGE=<wz|stdcxx|gcc_s> pass_eh.py MOD.ll
   or: pass_eh.py --image <wz|stdcxx|gcc_s> MOD.ll
Idempotent: second run prints no-op when @__wz_eh_tramp is already present.
"""
import argparse
import json
import os
import re
import struct
import sys

S = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, S)

from elftools.elf.elffile import ELFFile
from lift_common import verify_write
from stage_a_wz import read_enc_val, read_uleb
from aaconf import IRDIR, TARGETS


def fast_eh_fdes_lsda(bin_path):
    """Parse .eh_frame directly to extract (fstart, fend, lsda_va) without CFI bytecode decoding."""
    with open(bin_path, "rb") as f:
        elf = ELFFile(f)
        eh = elf.get_section_by_name(".eh_frame")
        if eh is None:
            return []
        eh_va = eh["sh_addr"]
        d = eh.data()
    n = len(d)
    pos = 0
    cies = {}
    out = []
    while pos + 4 <= n:
        length = struct.unpack_from("<I", d, pos)[0]
        if length == 0:
            break
        if length == 0xFFFFFFFF:
            length = struct.unpack_from("<Q", d, pos + 4)[0]
            hdr_end = pos + 12
        else:
            hdr_end = pos + 4
        rec_end = hdr_end + length
        cie_id = struct.unpack_from("<I", d, hdr_end)[0]
        p = hdr_end + 4
        if cie_id == 0:
            ver = d[p]
            p += 1
            z = d.index(0, p)
            aug = d[p:z].decode("ascii")
            p = z + 1
            if ver >= 4:
                p += 2
            _, p = read_uleb(d, p)
            while d[p] & 0x80:
                p += 1
            p += 1
            if ver == 1:
                p += 1
            else:
                _, p = read_uleb(d, p)
            fde_enc = 0
            lsda_enc = 0xFF
            has_aug = False
            if aug.startswith("z"):
                has_aug = True
                alen, p = read_uleb(d, p)
                aend = p + alen
                for ch in aug[1:]:
                    if ch == "R":
                        fde_enc = d[p]
                        p += 1
                    elif ch == "L":
                        lsda_enc = d[p]
                        p += 1
                    elif ch == "P":
                        penc = d[p]
                        p += 1
                        _, p = read_enc_val(d, p, penc, eh_va + p)
                p = aend
            cies[pos] = (fde_enc, lsda_enc, has_aug)
        else:
            cie_off = hdr_end - cie_id
            fde_enc, lsda_enc, has_aug = cies[cie_off]
            fstart, p = read_enc_val(d, p, fde_enc, eh_va + p)
            frange, p = read_enc_val(d, p, fde_enc & 0x0F, None)
            if has_aug:
                alen, p = read_uleb(d, p)
                if lsda_enc != 0xFF and alen > 0:
                    lsda, _ = read_enc_val(d, p, lsda_enc, eh_va + p)
                    if lsda:
                        out.append((fstart, fstart + frange, lsda))
        pos = rec_end
    return out


def compute_wrap_vmas(img_name):
    """Return set of rebased VMAs (B + fn_start) for functions needing catch wrappers."""
    tcfg = TARGETS[img_name]
    b_base = tcfg["B"]
    bin_path = tcfg["bin"]
    fdes_lsda = fast_eh_fdes_lsda(bin_path)

    with open(bin_path, "rb") as f:
        elf = ELFFile(f)
        sec = elf.get_section_by_name(".gcc_except_table")
        base_va = sec["sh_addr"] if sec is not None else 0
        data = sec.data() if sec is not None else b""

    catch_starts = set()
    for fstart, _, lsda_va in fdes_lsda:
        off = lsda_va - base_va
        if not (0 <= off < len(data)):
            continue
        pos = off
        lp_enc = data[pos]
        pos += 1
        if lp_enc != 0xFF:
            _, pos = read_enc_val(data, pos, lp_enc, lsda_va + pos)
        tt_enc = data[pos]
        pos += 1
        if tt_enc != 0xFF:
            _, pos = read_uleb(data, pos)
        cs_enc = data[pos]
        pos += 1
        cs_len, pos = read_uleb(data, pos)
        cs_end = pos + cs_len
        while pos < cs_end:
            _, pos = read_enc_val(data, pos, cs_enc, None)
            _, pos = read_enc_val(data, pos, cs_enc, None)
            cs_lp, pos = read_enc_val(data, pos, cs_enc, None)
            cs_act, pos = read_uleb(data, pos)
            if cs_lp and cs_act != 0:
                catch_starts.add(fstart)
                break

    cold_to_parent = {}
    chunks_path = os.path.join(IRDIR, img_name, "chunks.json")
    if os.path.exists(chunks_path):
        plan = json.load(open(chunks_path))
        for ch in plan.get("chunks", []):
            for c_hex, p_hex in ch.get("cold", []):
                cold_to_parent[int(c_hex, 16)] = int(p_hex, 16)

    # AA: functions that call _setjmp get the same native-setjmp frame (x86 longjmp -> interpreter continuation)
    sj = os.path.join(os.path.dirname(IRDIR), "..", "analysis", img_name, "sjlj-funcs.txt")
    sj = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "analysis", img_name, "sjlj-funcs.txt"))
    if os.path.exists(sj):
        for l in open(sj):
            l = l.split("#")[0].strip()
            if l:
                catch_starts.add(int(l, 16))
    return {b_base + cold_to_parent.get(s, s) for s in catch_starts}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--image", default=os.environ.get("DF_IMAGE", "aa"))
    ap.add_argument("mod_ll")
    args = ap.parse_args()

    mod_path = args.mod_ll
    img_name = args.image
    lines = open(mod_path).readlines()

    if any("@__wz_eh_tramp" in l for l in lines):
        print(f"pass_eh: {mod_path}: already wrapped (no-op)")
        return

    wrap_vmas = compute_wrap_vmas(img_name)
    if not wrap_vmas:
        print(f"pass_eh: {mod_path}: 0 catch functions in {img_name} (no-op)")
        return

    def_pat = re.compile(r"^define hidden i64 @function_([0-9a-f]+)\(\) \{\s*$")
    wrapped = []
    out = []
    first_def_idx = None
    first_attr_idx = None

    for line in lines:
        m = def_pat.match(line)
        if m:
            if first_def_idx is None:
                first_def_idx = len(out)
            vma_hex = m.group(1)
            vma = int(vma_hex, 16)
            if vma in wrap_vmas:
                wrapped.append((vma_hex, vma))
                out.append(f"define internal i64 @__eh_body_{vma_hex}() {{\n")
                continue
        if first_attr_idx is None and line.startswith("attributes #"):
            first_attr_idx = len(out)
        out.append(line)

    if not wrapped:
        print(f"pass_eh: {mod_path}: 0 matching catch defines in chunk (total wrap_vmas={len(wrap_vmas)})")
        return

    wrappers = []
    for vma_hex, vma in wrapped:
        wrappers.append(f"define hidden i64 @function_{vma_hex}() {{\n")
        wrappers.append(f"  %r = call i64 @__wz_eh_tramp(i64 ()* @__eh_body_{vma_hex}, i64 {vma})\n")
        wrappers.append("  ret i64 %r\n")
        wrappers.append("}\n\n")

    insert_attr = first_attr_idx if first_attr_idx is not None else len(out)
    out[insert_attr:insert_attr] = wrappers

    decl_line = "declare hidden i64 @__wz_eh_tramp(i64 ()*, i64)\n"
    insert_def = first_def_idx if first_def_idx is not None else 0
    out.insert(insert_def, decl_line)

    verify_write(out, mod_path)
    print(f"pass_eh: {mod_path}: wrapped {len(wrapped)} catch functions (image {img_name}, total wrap_vmas={len(wrap_vmas)})")


if __name__ == "__main__":
    main()
