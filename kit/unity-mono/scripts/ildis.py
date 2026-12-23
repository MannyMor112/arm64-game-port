#!/usr/bin/env python3
"""ildis.py <dll> <regex>            list matching Type::Method
ildis.py <dll> <regex> -d           disassemble them (IL, names resolved)
ildis.py <dll> <regex> -x           methods whose IL refers to a member/string matching the regex
Read-only view of the shipped managed DLLs; needs `pip install dnfile dncil` (build/venv)."""
import re, sys, dnfile
from dncil.cil.body import CilMethodBody
from dncil.cil.body.reader import CilMethodBodyReaderBase
from dncil.clr.token import Token, StringToken, InvalidToken
class R(CilMethodBodyReaderBase):
    def __init__(s, pe, row): s.pe = pe; s.o = pe.get_offset_from_rva(row.Rva)
    def read(s, n): d = s.pe.get_data(s.pe.get_rva_from_offset(s.o), n); s.o += n; return d
    def tell(s): return s.o
    def seek(s, o): s.o = o; return o
pe = dnfile.dnPE(sys.argv[1]); rx = re.compile(sys.argv[2]); mode = sys.argv[3] if len(sys.argv) > 3 else ''
T = pe.net.mdtables; own = {}; fown = {}
for t in T.TypeDef.rows:
    n = f"{t.TypeNamespace}.{t.TypeName}".lstrip('.')
    for m in t.MethodList: own[m.row_index] = n
    for f in t.FieldList: fown[f.row_index] = n
tabs = {0x01: T.TypeRef, 0x02: T.TypeDef, 0x04: T.Field, 0x06: T.MethodDef, 0x0a: T.MemberRef, 0x2b: T.MethodSpec}
def name(tok):
    if isinstance(tok, StringToken):
        s = pe.net.user_strings.get(tok.rid) if hasattr(pe.net.user_strings, 'get') else pe.net.user_strings.get_us(tok.rid)
        return repr(getattr(s, 'value', s))
    tb = tabs.get(tok.table)
    try: r = tb.rows[tok.rid - 1]
    except Exception: return hex(tok.value)
    if tok.table in (1, 2): return str(r.TypeName)
    if tok.table == 4: return f"{fown.get(tok.rid)}::{r.Name}"
    if tok.table == 6: return f"{own.get(tok.rid)}::{r.Name}"
    if tok.table == 0x0a:
        c = r.Class.row; return f"{getattr(c, 'TypeName', '<spec>')}::{r.Name}"
    if tok.table == 0x2b:
        m = r.Method.row; return f"{own.get(r.Method.row_index) if r.Method.table.number == 6 else getattr(m.Class.row, 'TypeName', '')}::{m.Name}<>"
    return hex(tok.value)
def ops(row):
    for i in CilMethodBody(R(pe, row)).instructions:
        o = i.operand
        if isinstance(o, Token): o = name(o)
        elif hasattr(o, 'index'): o = f"#{o.index}" if not callable(o.index) else o
        yield i.offset, str(i.opcode), o
for k, m in enumerate(T.MethodDef.rows, 1):
    full = f"{own.get(k)}::{m.Name}"
    if mode == '-x':
        if not m.Rva: continue
        try: hit = [str(o) for _, _, o in ops(m) if isinstance(o, str) and rx.search(o)]
        except Exception: continue
        if hit: print(full, sorted(set(hit)))
    elif rx.search(full):
        print(full, [str(p.row.Name) if hasattr(p, 'row') else '' for p in (m.ParamList or [])])
        if mode == '-d' and m.Rva:
            for a, b, c in ops(m): print(f"  {a:04x} {b:12s} {c if c is not None else ''}")
