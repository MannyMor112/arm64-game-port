#!/usr/bin/env python3
"""Fast .eh_frame FDE parser (returns start, end, has_lsda, lsda_va).
pyelftools builds a CFI instruction object for every opcode (very slow for 73k FDEs);
readelf is fast but drops LSDA in the default frames dump. This parser only decodes
the record headers and augmentation data.
"""
import struct


def _uleb(b, p):
    v = 0; s = 0
    while True:
        x = b[p]; p += 1
        v |= (x & 0x7f) << s
        if not (x & 0x80):
            return v, p
        s += 7


def _sleb(b, p):
    v = 0; s = 0
    while True:
        x = b[p]; p += 1
        v |= (x & 0x7f) << s
        s += 7
        if not (x & 0x80):
            if x & 0x40:
                v -= 1 << s
            return v, p


def _enc_val(b, p, enc, pc):
    if enc == 0xff:
        return None, p
    fmt = enc & 0x0f
    app = enc & 0x70
    if fmt == 0x01:
        v, p = _uleb(b, p)
    elif fmt == 0x09:
        v, p = _sleb(b, p)
    elif fmt == 0x02:
        v = struct.unpack_from("<H", b, p)[0]; p += 2
    elif fmt == 0x03:
        v = struct.unpack_from("<I", b, p)[0]; p += 4
    elif fmt == 0x04:
        v = struct.unpack_from("<Q", b, p)[0]; p += 8
    elif fmt == 0x0a:
        v = struct.unpack_from("<h", b, p)[0]; p += 2
    elif fmt == 0x0b:
        v = struct.unpack_from("<i", b, p)[0]; p += 4
    elif fmt == 0x0c:
        v = struct.unpack_from("<q", b, p)[0]; p += 8
    elif fmt == 0x00:
        v = struct.unpack_from("<Q", b, p)[0]; p += 8
    else:
        raise ValueError(f"bad DW_EH_PE fmt {enc:#x}")
    if app == 0x10:
        v += pc
    return v, p


def parse_eh_frame(data, sh_addr):
    """data: bytes of .eh_frame, sh_addr: its virtual address."""
    out = []
    cies = {}
    p = 0
    n = len(data)
    while p + 4 <= n:
        rec = p
        ln = struct.unpack_from("<I", data, p)[0]; p += 4
        if ln == 0:
            break
        if ln == 0xffffffff:
            ln = struct.unpack_from("<Q", data, p)[0]; p += 8
        end = p + ln
        cie_id = struct.unpack_from("<I", data, p)[0]; p += 4
        if cie_id == 0:
            # CIE
            ver = data[p]; p += 1
            aug_start = p
            while data[p] != 0:
                p += 1
            aug = data[aug_start:p].decode("latin1")
            p += 1
            c_align, p = _uleb(data, p)
            d_align, p = _sleb(data, p)
            if ver == 1:
                ret = data[p]; p += 1
            else:
                ret, p = _uleb(data, p)
            fde_enc = 0x00       # DW_EH_PE_absptr default
            lsda_enc = None
            range_enc = 0x00
            has_z = aug.startswith("z")
            if has_z:
                alen, p = _uleb(data, p)
                aend = p + alen
                q = p
                for ch in aug[1:]:
                    if ch == "L":
                        lsda_enc = data[q]; q += 1
                    elif ch == "R":
                        fde_enc = data[q]; q += 1
                    elif ch == "P":
                        penc = data[q]; q += 1
                        _, q = _enc_val(data, q, penc, 0)
                    elif ch == "S":
                        pass
                    else:
                        raise ValueError(f"unknown aug char {ch} in {aug!r}")
                p = aend
            range_enc = fde_enc & 0x0f if fde_enc != 0x00 else 0x00
            cies[rec] = (fde_enc, lsda_enc, range_enc, has_z)
        else:
            # FDE; cie_ptr is offset from the position of the cie_id field
            cie_rec = (p - 4) - cie_id
            fde_enc, lsda_enc, range_enc, has_z = cies[cie_rec]
            start, p = _enc_val(data, p, fde_enc, sh_addr + p)
            rng, p = _enc_val(data, p, (range_enc & 0x0f), 0)
            lsda = None
            # skip augmentation length if FDE augmentation has 'z' (assume same as CIE; detect by lsda_enc)
            # FDE aug data is present when CIE had 'z' (all our binaries do); encoded as uleb length
            if has_z:
                alen, p = _uleb(data, p)
                aend = p + alen
                if lsda_enc is not None and lsda_enc != 0xff:
                    lpc = sh_addr + p
                    lsda, p = _enc_val(data, p, lsda_enc, lpc)
                p = aend
            out.append((start, start + rng, lsda is not None, lsda))
        p = end
    return out
