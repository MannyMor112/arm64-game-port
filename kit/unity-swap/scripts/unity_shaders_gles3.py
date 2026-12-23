#!/usr/bin/env python3
"""Convert Unity 2021.3 D3D11 Shader objects to the exact layout Unity itself emits for GLES3.

Layout facts (checked against Unity's own Android "unity default resources"):
 - vertex+fragment live in ONE program: progVertex holds it, progFragment is empty, stageCounts is [1];
 - cbuffers are flattened to plain uniforms (instancing cbuffers stay UBOs);
 - each program entry has zeroed stats, a source channel mask and no bind-channel list;
 - parameters are per-variant blobs, fragment cbuffers first.

usage: unity_shaders_gles3.py ORIGINAL.assets TARGET.assets   (TARGET is rewritten in place; matching path_ids)
"""
import collections, ctypes, hashlib, multiprocessing, os, pickle, re, struct, sys
import lz4.block, numpy as np, UnityPy

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CC = ctypes.CDLL(ROOT + "/tools/libunity_gles.so"); LN = ctypes.CDLL(ROOT + "/tools/liblink_gles3.so")
SRC = ctypes.create_string_buffer(4 << 20); REFL = ctypes.create_string_buffer(1 << 20)
ERR = ctypes.create_string_buffer(8192); INFO = ctypes.create_string_buffer(1 << 18)
SZ = ctypes.c_size_t
CC.gles_pair.argtypes = [ctypes.c_char_p, SZ, ctypes.c_char_p, SZ, ctypes.c_uint, ctypes.c_char_p, SZ, ctypes.c_char_p, SZ]
CC.gles_compute.argtypes = [ctypes.c_char_p, SZ, ctypes.c_uint, ctypes.c_char_p, SZ, ctypes.c_char_p, SZ]
VER = 202012090
SEG = 4 << 20
SVT = {0: 3, 1: 2, 2: 1, 3: 3, 4: 2, 5: 19}      # Unity ShaderParamType -> D3D_SHADER_VARIABLE_TYPE
UDIM = {2: 2, 3: 3, 4: 4, 5: 2, 6: 5, 7: 6}      # HLSLCC_TEX_DIMENSION -> UnityEngine.Rendering.TextureDimension
D3DDIM = {2: 4, 3: 8, 4: 9, 5: 5, 6: 10}
al4 = lambda n: (n + 3) & ~3


class R:
    def __init__(s, b): s.b, s.p = b, 0
    def i(s): v, = struct.unpack_from("<i", s.b, s.p); s.p += 4; return v
    def s(s_):
        n = s_.i(); assert 0 <= n <= len(s_.b) - s_.p
        v = s_.b[s_.p:s_.p + n].decode(); s_.p = al4(s_.p + n); return v
    def var(s): n = s.s(); t, r, c, m, a, o = (s.i() for _ in range(6)); return n, t, r, c, m, a, o


def parse_params(b):
    """-> cbs{name:(size,[var],[struct])}, bindings[(name,type,a,b,c)]"""
    r = R(b); assert r.i() == VER; cbs = {}; bind = []
    for _ in range(r.i()):
        n = r.s(); size = r.i(); vs = [r.var() for _ in range(r.i())]; st = []
        for _ in range(r.i()):
            sn = r.s(); off, arr, ssz = r.i(), r.i(), r.i(); st.append((sn, off, arr, ssz, [r.var() for _ in range(r.i())]))
        cbs[n] = (size, vs, st)
    for _ in range(r.i()):
        n = r.s(); t = r.i(); bind.append((n, t, r.i(), r.i(), r.i() if t == 0 else 0))
    assert r.p == len(b), (r.p, len(b)); return cbs, bind


def common_params(nm, c):
    cbs = {}; bind = []
    V = lambda v: (nm[v["m_NameIndex"]], v["m_Type"], 1, v["m_Dim"], 0, v["m_ArraySize"], v["m_Index"])
    M = lambda v: (nm[v["m_NameIndex"]], v["m_Type"], v["m_RowCount"], 4, 1, v["m_ArraySize"], v["m_Index"])
    for b in c["m_ConstantBuffers"]:
        cbs[nm[b["m_NameIndex"]]] = (b["m_Size"], [V(v) for v in b["m_VectorParams"]] + [M(v) for v in b["m_MatrixParams"]],
            [(nm[s["m_NameIndex"]], s["m_Index"], s["m_ArraySize"], s["m_StructSize"],
              [V(v) for v in s["m_VectorMembers"]] + [M(v) for v in s["m_MatrixMembers"]]) for s in b["m_StructParams"]])
    for b in c["m_ConstantBufferBindings"]: bind.append((nm[b["m_NameIndex"]], 1, b["m_Index"], 0, 0))
    for b in c["m_TextureParams"]: bind.append((nm[b["m_NameIndex"]], 0, b["m_Index"], b["m_SamplerIndex"], b["m_Dim"] << 1 | b["m_MultiSampled"]))
    for b in c["m_BufferParams"]: bind.append((nm[b["m_NameIndex"]], 2, b["m_Index"], 0, 0))
    for b in c["m_UAVParams"]: bind.append((nm[b["m_NameIndex"]], 3, b["m_Index"], 0, 0))
    for b in c["m_Samplers"]: bind.append(("", 4, b["sampler"], b["bindPoint"], 0))
    return cbs, bind


def merge(a, b):
    cbs = {k: (v[0], list(v[1]), list(v[2])) for k, v in a[0].items()}
    for k, (sz, vs, st) in b[0].items():
        o = cbs.get(k, (0, [], [])); cbs[k] = (max(sz, o[0]), o[1] + [v for v in vs if v not in o[1]], o[2] + [s for s in st if s not in o[2]])
    return cbs, a[1] + [x for x in b[1] if x not in a[1]]


def declared(prog):
    """{(is_uav, register): (D3D_SRV_DIMENSION, return type)} from the dcl_resource / dcl_uav_typed tokens"""
    w = struct.unpack("<%dI" % (len(prog) // 4), prog[:len(prog) // 4 * 4]); i = 2; out = {}
    D = {1: 1, 2: 2, 3: 4, 4: 6, 5: 8, 6: 9, 7: 3, 8: 5, 9: 7, 10: 10}
    while i < min(len(w), w[1]):
        op = w[i] & 0x7FF; n = w[i + 1] if op == 53 else w[i] >> 24 & 127
        if op in (0x58, 0x9C): out[(op == 0x9C, w[i + 2])] = (D[w[i] >> 11 & 31], w[i + 3] & 15)
        i += max(n, 1)
    return out


def rdef(params, stage, sm5, dcl={}):
    cbs, bind = params; slots = {n: a for n, t, a, _, _ in bind if t == 1}
    cbl = [(n, v) for n, v in cbs.items() if n in slots]; rb = []; ss = set()
    for n, _ in cbl: rb.append((n, 0, 0, 0, 0, slots[n], 1, 0))
    for n, t, a, s, d in bind:
        if t == 0:
            dim = D3DDIM[d >> 1]; dim, ret = dcl.get((False, a), ({4: 6, 5: 7}.get(dim, dim) if d & 1 else dim, 5)); rb.append((n, 2, ret, dim, 0, a, 1, 0))
            if s >= 0 and s not in ss: ss.add(s); rb.append(("sampler" + n, 3, 0, 0, 0, s, 1, 0))
        elif t == 2: rb.append((n, 5, 6, 1, 0, a, 1, 0))
        elif t == 3: dim, ret = dcl.get((True, a), (1, 6)); rb.append((n, 4 if (True, a) in dcl else 6, ret, dim, 0, a, 1, 0))
    for n, t, a, s, d in bind:
        if t == 4 and s not in ss: ss.add(s); rb.append(("sampler_inline%d" % s, 3, 0, 0, 0, s, 1, 0))
    buf = bytearray(28)
    def S(x):
        o = len(buf); buf.extend(x.encode() + b"\0"); buf.extend(b"\0" * (-len(buf) % 4)); return o
    def T(cls, ty, r, c, el, mem=0, moff=0):
        o = len(buf); buf.extend(struct.pack("<6HI", cls, ty, r, c, el, mem, moff)); buf.extend(b"\0" * (20 if sm5 else 0)); return o
    def leaf(v): n, t, r, c, m, a, o = v; return T(3 if m else (1 if c > 1 else 0), SVT[t], r, c, a)
    def size(v):
        n, t, r, c, m, a, o = v; e = 16 * c if m else 4 * c
        return ((al16(e) * (a - 1)) + e) if a > 1 else e
    al16 = lambda n: (n + 15) & ~15
    cr = S("Microsoft (R) HLSL Shader Compiler 10.1"); ro = len(buf); buf.extend(bytes(32 * len(rb)))
    for i, x in enumerate(rb): struct.pack_into("<8I", buf, ro + 32 * i, S(x[0]), *x[1:])
    co = len(buf); buf.extend(bytes(24 * len(cbl))); st = 40 if sm5 else 24
    for i, (n, (sz, vs, sts)) in enumerate(cbl):
        items = []
        for v in vs: items.append((v[6], v[0], size(v), v))
        for s in sts: items.append((s[1], s[0], s[3] * max(1, s[2]), s))
        items.sort(key=lambda x: x[0]); no = S(n); vo = len(buf); buf.extend(bytes(st * len(items)))
        for j, (off, vn, vsz, v) in enumerate(items):
            if len(v) == 7: to = leaf(v)
            else:
                ms = sorted(v[4], key=lambda m: m[6]); mt = [(S(m[0]), leaf(m), m[6]) for m in ms]; mo = len(buf)
                for m in mt: buf.extend(struct.pack("<3I", *m))
                to = T(5, 0, 1, sum(m[2] * m[3] for m in ms), v[2], len(ms), mo)
            struct.pack_into("<6I", buf, vo + st * j, S(vn), off, vsz, 2, to, 0)
        struct.pack_into("<6I", buf, co + 24 * i, no, len(items), vo, sz, 0, 0)
    struct.pack_into("<7I", buf, 0, len(cbl), co, len(rb), ro, stage << 16 | (0x500 if sm5 else 0x400), 0, cr)
    return bytes(buf)


def with_rdef(d, params):
    n, = struct.unpack_from("<I", d, 28); ch = []
    for i in range(n):
        o, = struct.unpack_from("<I", d, 32 + 4 * i); ln, = struct.unpack_from("<I", d, o + 4); ch.append((d[o:o + 4], d[o + 8:o + 8 + ln]))
    tags = [c[0] for c in ch]
    if b"RDEF" in tags: return d
    prog = [c for c in ch if c[0] in (b"SHDR", b"SHEX")][0]; stage = {0: 0xFFFF, 1: 0xFFFE, 5: 0x4353}[struct.unpack_from("<I", prog[1])[0] >> 16]
    ch.insert(0, (b"RDEF", rdef(params, stage, (struct.unpack_from("<I", prog[1])[0] >> 4 & 15) >= 5, declared(prog[1]))))
    out = bytearray(32 + 4 * len(ch))
    for i, (t, p) in enumerate(ch):
        struct.pack_into("<I", out, 32 + 4 * i, len(out)); out += t + struct.pack("<I", len(p)) + p + b"\0" * (-len(p) % 4)
    out[:20] = d[:20]; struct.pack_into("<3I", out, 20, 1, len(out), len(ch)); return bytes(out)


def pstr(s): b = s.encode(); return struct.pack("<I", len(b)) + b + b"\0" * (-len(b) % 4)
def pvar(v): return pstr(v[0]) + struct.pack("<6i", *v[1:])


def out_params(refl):
    """HLSLcc reflection -> Unity GLES parameter blob."""
    cbs = []; bind = []; cur = None; members = []; seen = set()
    def new(n): c = {"n": n, "sz": 0, "v": [], "s": []}; cbs.append(c); return c
    def place(c, r, k, m, a):
        reg = (k if m else 1) if (m or a > 0) else 0; o = c["sz"]
        if reg: o = (o + 15) & ~15; n = 16 * reg * max(1, a)
        else:
            n = 4 * k
            if o // 16 != (o + n - 1) // 16: o = (o + 15) & ~15
        c["sz"] = o + n; return o
    for ln in refl.splitlines():
        f = ln.split("\t")
        if f[0] == "STAGE": glob = None; cur = None; members = []
        elif f[0] == "CB":
            members = []
            if f[1] == "$Globals": cur = glob = glob or new("$Globals")
            else: cur = new(f[1])
        elif f[0] == "V":
            n = f[1]; idx, t, r, k, m, a = map(int, f[2:])
            if cur is None: cur = glob = glob or new("$Globals")
            if t == 0:                                     # SVT_VOID closes a struct; its members came just before
                ms = []; tmp = {"sz": 0}
                for q in cur["pend"]: ms.append(q[:6] + (place(tmp, q[2], q[3], q[4], q[5]),))
                sz = (tmp["sz"] + 15) & ~15; cur["sz"] = (cur["sz"] + 15) & ~15
                cur["s"].append((n, cur["sz"], a, sz, ms)); cur["sz"] += sz * max(1, a); cur["pend"] = []
            else:
                v = (n.split(".")[-1], 0 if t == 3 else 5, r, k, m, a if a > 1 else 0)
                if "." in n: cur.setdefault("pend", []).append(v)
                else: cur["v"].append(v + (place(cur, r, k, m, v[5]),))
        elif f[0] == "CBB": bind.append((f[1], 1, int(f[2]), 0, None)); cur = glob
        elif f[0] == "T":
            if int(f[6]): bind.append((f[1], 3, int(f[2]), 0, None))
            else: bind.append((f[1], 0, int(f[2]), int(f[3]), UDIM[int(f[5])] << 1 | int(f[4])))
        elif f[0] == "B": bind.append((f[1], 3 if int(f[3]) else 2, int(f[2]), 0, None))
    cbs = [c for c in cbs if c["v"] or c["s"]]
    o = struct.pack("<II", VER, len(cbs) + 1) + bytes(16)   # a nameless empty cbuffer always comes first
    for c in cbs:
        vs = [v for v in c["v"] if not v[4]] + [v for v in c["v"] if v[4]]
        o += pstr(c["n"]) + struct.pack("<II", c["sz"], len(vs)) + b"".join(map(pvar, vs)) + struct.pack("<I", len(c["s"]))
        for n, off, a, sz, ms in c["s"]: o += pstr(n) + struct.pack("<4i", off, a, sz, len(ms)) + b"".join(map(pvar, ms))
    o += struct.pack("<I", len(bind))
    for n, t, a, s, d in bind: o += pstr(n) + struct.pack("<3i", t, a, s) + (struct.pack("<i", d) if d is not None else b"")
    return o


def link(src, ver=b"#version 310 es\n", loc=True):
    v, f = src.split(b"\n#endif\n#ifdef FRAGMENT\n"); v = v[len(b"#ifdef VERTEX\n"):]; f = f[:-len(b"\n#endif\n")]
    fix = lambda s: s.replace(b"#version 300 es\n", b"", 1) if loc else s.replace(b"#version 300 es\n", b"", 1).replace(b"UNIFORM_LOCATION 1", b"UNIFORM_LOCATION 0")
    rc = LN.gles_link(ver, fix(v), fix(f), ERR, len(ERR), INFO, len(INFO)); return rc, ERR.value.decode("utf8", "replace").strip()


def pairs(A, B):
    """Combined variants (i,j,keywords) such that best-match on the union picks exactly (i,j) per stage."""
    ka = [frozenset(x["m_KeywordIndices"]) for x in A]; kb = [frozenset(x["m_KeywordIndices"]) for x in B]
    ia = {k: i for i, k in enumerate(ka)}; ib = {k: i for i, k in enumerate(kb)}
    if set(ia) == set(ib): return [(i, ib[k], k) for k, i in ia.items()]
    kws = sorted(set().union(*ia, *ib)); assert len(kws) < 64; bit = {k: 1 << i for i, k in enumerate(kws)}; mk = lambda k: sum(bit[q] for q in k)
    LA, LB = list(ia), list(ib); arr = lambda L: np.array([mk(k) for k in L], np.uint64); MA, MB = arr(LA), arr(LB)
    CA, CB = np.array([len(k) for k in LA]), np.array([len(k) for k in LB])
    def unique_best(E, M, C, i):                           # no other variant in M fits E as well as variant i does
        o = M[C >= C[i]]; o = o[o != M[i]]; ok = np.ones(len(E), bool)
        for c in range(0, len(o), 256): ok[ok] &= ~((o[c:c + 256, None] & ~E[ok]) == 0).any(0)
        return ok
    out = {}; keep = np.zeros((len(LA), len(LB)), bool)
    for i in range(len(LA)): keep[i] = unique_best(MA[i] | MB, MA, CA, i)
    for j in range(len(LB)):
        r = np.nonzero(keep[:, j])[0]; r = r[unique_best(MA[r] | MB[j], MB, CB, j)]
        for i in r: x, y = LA[i], LB[j]; out[x | y] = (ia[x], ib[y], x | y)
    for E in set(ia) | set(ib):                            # ambiguous leftovers: closest stage variant
        if E not in out:
            pick = lambda m: m[E] if E in m else m[max(m, key=lambda k: (2 * len(k & E) - len(k), -len(k)))]
            out[E] = (pick(ia), pick(ib), E)
    return list(out.values())


def program(sub):
    """D3D program entry -> (keywords, dxbc, channel mask)"""
    r = R(sub); assert r.i() == VER; r.p = 24; kw = [r.s() for _ in range(r.i())]; n = r.i(); code = sub[r.p:r.p + n]; r.p = al4(r.p + n)
    i = code.find(b"DXBC"); ln, = struct.unpack_from("<I", code, i + 24); return kw, code[i:i + ln], r.i()


def blob_entries(t, plat):
    i = t["platforms"].index(plat); b = bytes(t["compressedBlob"])
    L = lambda k: t[k][i] if isinstance(t[k][i], list) else [t[k][i]]
    seg = [lz4.block.decompress(b[o:o + c], uncompressed_size=d) for o, c, d in zip(L("offsets"), L("compressedLengths"), L("decompressedLengths"))]
    n, = struct.unpack_from("<I", seg[0]); return [(lambda o, l, g: seg[g][o:o + l])(*struct.unpack_from("<III", seg[0], 4 + 12 * k)) for k in range(n)]


def pack_blob(entries):
    tab = 4 + 12 * len(entries); segs = [bytearray(tab)]; pos = []
    for e in entries:
        if len(segs[-1]) + len(e) > SEG and len(segs[-1]) > tab: segs.append(bytearray())
        pos.append((len(segs[-1]), len(e), len(segs) - 1)); segs[-1] += e
    struct.pack_into("<I", segs[0], 0, len(entries))
    for i, p in enumerate(pos): struct.pack_into("<III", segs[0], 4 + 12 * i, *p)
    comp = [lz4.block.compress(bytes(s), mode="high_compression", store_size=False) for s in segs]; off = []; o = 0
    for c in comp: off.append(o); o += len(c)
    return b"".join(comp), off, [len(c) for c in comp], [len(s) for s in segs]


def no_shadow_lod(src):
    """GLES has no textureLod for cube/array shadow samplers; shadow maps have one mip, so plain texture() is equal."""
    for n in set(re.findall(rb"sampler(?:Cube|2DArray)Shadow (\w+);", src)):
        pat = b"textureLod(" + n + b","; i = src.find(pat)
        while i >= 0:
            q = i + len(pat); d = 1; last = 0
            while d:
                c = src[q:q + 1]; d += (c == b"(") - (c == b")")
                if c == b"," and d == 1: last = q
                q += 1
            src = src[:i] + b"texture(" + n + b"," + src[i + len(pat):last] + src[q - 1:]; i = src.find(pat, i)
    return src


FLIPS = [(b"vec2(0.5, -0.5) + vec2(0.5, 0.5)", b"vec2(0.5, 0.5) + vec2(0.5, 0.5)"), (b"vec2(0.5, -0.5) + vec2(0.0, 1.0)", b"vec2(0.5, 0.5) + vec2(0.0, 0.0)"),
         (b"vec2(1.0, -1.0) + vec2(0.0, 1.0)", b"vec2(1.0, 1.0) + vec2(0.0, 0.0)"),
         (b"vec4(0.5, -0.5, 0.5, -0.5) + vec4(0.0, 1.0, 0.0, 1.0)", b"vec4(0.5, 0.5, 0.5, 0.5) + vec4(0.0, 0.0, 0.0, 0.0)")]
SHADOW = re.compile(rb"(\S+) = unity_LightShadowBias\.x / (\S+);\n(\s+)\1 = min\(\1, 0\.0\);\n\s+\1 = max\(\1, -1\.0\);\n(.*?)(\S+) = min\((\S+), (\S+)\);", re.S)


def gl_conventions(src):
    """Undo what D3D11 baked in: UNITY_UV_STARTS_AT_TOP in full-screen vertex shaders, UNITY_REVERSED_Z in shadow casters."""
    v, sep, f = src.partition(b"\n#ifdef FRAGMENT\n")
    if b"gl_Position.zw = vec2(0.0, 1.0);" in v:           # full-screen triangle/quad
        for a, b in FLIPS: v = v.replace(a, b)
    def shadow(m):
        t, w, ind, mid, d, x, y = m.groups(); z = y if x == w else x
        if w not in (x, y): return m[0]
        return t + b" = unity_LightShadowBias.x / " + w + b";\n" + ind + t + b" = clamp(" + t + b", 0.0, 1.0);\n" + mid + d + b" = max(" + z + b", (-" + w + b"));"
    return depth_conventions(SHADOW.sub(shadow, v) + sep + f)


def depth_conventions(s):
    """More UNITY_REVERSED_Z leftovers, plus precision (DXBC carries none, HLSLcc then guesses mediump)."""
    # mediump is 16-bit on phones: depth textures band, world positions break. Desktop GPUs ignore it, so tests never show it.
    s = re.sub(rb"\bmediump\b", b"highp", s)
    # fog: D3D maps clip z [near,0] to [0,far] as (1 - z/near)*far; GL clip z already is the distance
    s = re.sub(rb"([\w.]+) / _ProjectionParams\.y;", rb"1.0 - \1 / _ProjectionParams.z;", s)
    if b"unity_WorldToShadow" in s and b"_CameraDepthTexture" in s:
        # outside every cascade: D3D pushes z by 1 (= lit); in GL z = 0 already is lit and 1 would be shadowed
        s = re.sub(rb"dot\(\w+, vec4\(1\.0, 1\.0, 1\.0, 1\.0\)\);", b"1.0;", s)
        # zdepth = 1 - zdepth
        s = re.sub(rb"(texture\(_CameraDepthTexture, [\w.]+\)(?:\.x)?;(?:\n(?!.*_CameraDepthTexture).*){0,6}?\n\s+[\w.]+ = )\(-(u_xlat10_\d+(?:\.x)?)\) \+ 1\.0;", rb"\1\2;", s)
    return s


STEREO = {"UNITY_SINGLE_PASS_STEREO", "STEREO_INSTANCING_ON", "STEREO_MULTIVIEW_ON", "STEREO_CUBEMAP_RENDER_ON"}


def translate(job):
    """(vertex dxbc, fragment dxbc) -> ("ok", source, params) | ("translate_fail"|"link_fail", message)"""
    dv, df = job; n = CC.gles_pair(dv, len(dv), df, len(df), 0, SRC, len(SRC), REFL, len(REFL))
    if n < 0: return "translate_fail", "hlslcc %d" % n
    src = gl_conventions(no_shadow_lod(SRC.raw[:n])); refl = REFL.value.decode(); rc, er = link(src)
    return ("link_fail", er[:260]) if rc else ("ok", src, out_params(refl))


CACHE = {}; PENDING = {}
key_of = lambda job: hashlib.sha1(struct.pack("<I", len(job[0])) + job[0] + job[1]).digest()
def cached(job):
    k = key_of(job)
    if k in CACHE: return CACHE[k]
    PENDING[k] = job; return None


def run_pending(path):
    """Translate all queued programs on every core; results persist so reruns are cheap."""
    items = list(PENDING.items()); print("translating", len(items), "programs", flush=True)
    with multiprocessing.get_context("fork").Pool() as pool, open(path, "ab") as f:
        for i, (it, r) in enumerate(zip(items, pool.imap(translate, [j for _, j in items], chunksize=16))):
            CACHE[it[0]] = r; pickle.dump((it[0], r), f)
            if i % 2000 == 1999: f.flush(); print(i + 1, flush=True)
    PENDING.clear()


def load_cache(path):
    if os.path.exists(path):
        with open(path, "rb") as f:
            try:
                while True: k, r = pickle.load(f); CACHE[k] = r
            except EOFError: pass


def convert(t, stats, fails):
    pf = t["m_ParsedForm"]; name = pf["m_Name"]; kwn = pf["m_KeywordNames"]; E = blob_entries(t, 4)
    out = []; index = {}; cache = {}; pc = {}
    def add(b):
        if b not in index: index[b] = len(out); out.append(b)
        return index[b]
    def P(i):
        if i not in pc: pc[i] = parse_params(E[i]) if i >= 0 else ({}, [])
        return pc[i]
    for ss in pf["m_SubShaders"]:
        for p in ss["m_Passes"]:
            p["m_Platforms"] = [9]; V, F = p["progVertex"], p["progFragment"]
            nm = {v: k for k, v in (p["m_NameIndices"].items() if isinstance(p["m_NameIndices"], dict) else p["m_NameIndices"])}
            cv, cf = common_params(nm, V["m_CommonParameters"]), common_params(nm, F["m_CommonParameters"]); tiers = []; ptiers = []
            for ti, (a, b) in enumerate(zip(V["m_PlayerSubPrograms"], F["m_PlayerSubPrograms"])):
                L = []; I = []
                # keep D3D11 programs that really contain code (editor files mix platforms and hold empty entries)
                usable = lambda L, B: [(s, q) for s, q in zip(L, B) if s["m_GpuProgramType"] in (15, 16, 17, 18) and b"DXBC" in E[s["m_BlobIndex"]] and not STEREO & {kwn[k] for k in s["m_KeywordIndices"]}]
                a, b = usable(a, V["m_ParameterBlobIndices"][ti]), usable(b, F["m_ParameterBlobIndices"][ti])
                for i, j, K in (pairs([s for s, _ in a], [s for s, _ in b]) if a and b else []):
                    (x, vp), (y, fp) = a[i], b[j]
                    key = (x["m_BlobIndex"], vp, y["m_BlobIndex"], fp, id(p)); stats["variants"] += 1
                    if key not in cache:
                        cache[key] = None; stats["programs"] += 1
                        _, dv, ch = program(E[x["m_BlobIndex"]]); _, df, _ = program(E[y["m_BlobIndex"]])
                        dv = with_rdef(dv, merge(cv, P(vp))); df = with_rdef(df, merge(cf, P(fp)))
                        r = cached((dv, df))
                        if r is None: stats["pending"] += 1
                        elif r[0] == "ok": stats["ok"] += 1; cache[key] = (r[1], r[2], ch)
                        else: stats[r[0]] += 1; fails[(name, r[1])] += 1
                    c = cache[key]
                    if not c: continue
                    ks = [kwn[k] for k in sorted(K)]
                    pi = add(c[1]); code = struct.pack("<7I", VER, 4, 0, 0, 0, 0, len(ks)) + b"".join(map(pstr, ks)) + struct.pack("<I", len(c[0])) + c[0] + b"\0" * (-len(c[0]) % 4) + struct.pack("<II", c[2], 0)
                    L.append({"m_BlobIndex": add(code), "m_KeywordIndices": sorted(K), "m_ShaderRequirements": (x["m_ShaderRequirements"] | y["m_ShaderRequirements"]) & 0xFEB, "m_GpuProgramType": 4}); I.append(pi)
                tiers.append(L); ptiers.append(I)
            if p["m_Type"] == 0 and not any(tiers): stats["empty_pass"] += 1; fails[(name, "PASS WITHOUT PROGRAM")] += 1
            empty = {k: [] for k in V["m_CommonParameters"]}
            V["m_PlayerSubPrograms"], V["m_ParameterBlobIndices"], V["m_CommonParameters"] = tiers, ptiers, empty
            for k in ("progFragment", "progGeometry", "progHull", "progDomain", "progRayTracing"):
                if k in p: p[k]["m_PlayerSubPrograms"], p[k]["m_ParameterBlobIndices"], p[k]["m_CommonParameters"] = [], [], dict(empty)
            p["m_ProgramMask"] &= 6; p["m_NameIndices"] = []
    comp, off, cl, dl = pack_blob(out)
    t["platforms"], t["offsets"], t["compressedLengths"], t["decompressedLengths"], t["compressedBlob"], t["stageCounts"] = [9], [off], [cl], [dl], comp, [1]
    stats["shaders"] += 1; stats["raw_MB"] += sum(dl) / 1e6; return t


def convert_compute(t, stats, fails):
    """ComputeShader: swap the D3D11 variant (renderer 2) for a GLES 3.1 one (renderer 11, level 3); metadata is unchanged."""
    keep = [v for v in t["variants"] if v["targetRenderer"] == 2]
    for v in keep:
        v["targetRenderer"], v["targetLevel"] = 11, 3; CB = v["constantBuffers"]
        for k in v["kernels"]:
            good = []
            for kw, m in k["variantMap"]:
                stats["kernels"] += 1; code = bytes(m["code"]); d = code[code.find(b"DXBC"):]; cbs = {}; bind = []
                for i, c in zip(m["cbVariantIndices"], m["cbs"]):
                    b = CB[i]; bind.append((c["name"], 1, c["bindPoint"], 0, 0))
                    cbs[c["name"]] = (b["byteSize"], [(q["name"], q["type"], q["rowCount"], q["colCount"], int(q["rowCount"] > 1), q["arraySize"], q["offset"]) for q in b["params"]], [])
                for x in m["textures"]: bind.append((x["name"], 0, x["bindPoint"], x["samplerBindPoint"], max(2, x["texDimension"]) << 1))
                for x in m["inBuffers"]: bind.append((x["name"], 2, x["bindPoint"], 0, 0))
                for x in m["outBuffers"]: bind.append((x["name"], 3, x["bindPoint"], 0, 0))
                for x in m["builtinSamplers"]: bind.append(("", 4, x["sampler"], x["bindPoint"], 0))
                d = with_rdef(d, (cbs, bind)); n = CC.gles_compute(d, len(d), 0, SRC, len(SRC), REFL, len(REFL)); er = "hlslcc %d" % n
                if n >= 0:
                    src = SRC.raw[:n]; rc = LN.gles_link(b"#version 310 es\n", src.replace(b"#version 310 es\n", b"", 1), None, ERR, len(ERR), INFO, len(INFO)); er = ERR.value.decode()[:260] if rc else ""
                if er: stats["kernel_fail"] += 1; fails[(t["m_Name"] + ":" + k["name"], er)] += 1; src = b"#version 310 es\nlayout(local_size_x = 1, local_size_y = 1, local_size_z = 1) in;\nvoid main()\n{\n    return;\n}\n"
                m["code"] = list(src + b"\0") if isinstance(m["code"], list) else src + b"\0"
                good.append((kw, m))
            k["variantMap"] = good
    t["variants"] = keep; return t


def convert_all(shaders, cache_path):
    """[typetree] -> converted typetrees, stats, fails (two passes: queue, then assemble)"""
    import copy
    load_cache(cache_path); st = collections.Counter(); fl = collections.Counter()
    for t in shaders: convert(copy.copy({**t, "m_ParsedForm": copy.deepcopy(t["m_ParsedForm"])}), collections.Counter(), collections.Counter())
    if PENDING: run_pending(cache_path)
    return [convert(t, st, fl) for t in shaders], st, fl


def append_objects(path, items):
    """Big files: append the new objects and repoint their table entries. Everything else keeps its offset,
    so a delta update of the split file stays small."""
    size = os.path.getsize(path)
    with open(path, "r+b") as f:
        meta, _, data_off = struct.unpack(">IQQ", f.read(48)[20:40]); f.seek(0); head = bytearray(f.read(data_off))
        f.seek(size)
        for o, t in items:
            old = struct.pack("<qQI", o.path_id, o.byte_start - data_off, o.byte_size); at = head.find(old)
            assert at > 0 and head.find(old, at + 1) < 0, o.path_id
            new = o.save_typetree(t); f.write(b"\0" * (-f.tell() % 16)); pos = f.tell(); f.write(new)
            struct.pack_into("<qQI", head, at, o.path_id, pos - data_off, len(new))
        end = f.tell(); struct.pack_into(">Q", head, 24, end); f.seek(0); f.write(head)
    print("appended", len(items), "objects:", size, "->", end)


def main():
    dry = "--dry" in sys.argv; orig, target = [a for a in sys.argv[1:] if a != "--dry"][:2]
    src = [o for o in UnityPy.load(orig).objects if o.type.name == "Shader"]
    out, stats, fails = convert_all([o.read_typetree() for o in src], os.environ.get("SHADER_CACHE", ROOT + "/build/shader_cache.pkl")); print(dict(stats))
    for (n, m), c in fails.most_common(): print("FAIL", c, n, "|", m.replace("\n", " / "))
    assert not stats["pending"]
    comp = [o for o in UnityPy.load(orig).objects if o.type.name == "ComputeShader"]; cs = collections.Counter(); cf = collections.Counter()
    out += [convert_compute(o.read_typetree(), cs, cf) for o in comp]; src += comp; print(dict(cs))
    for (n, m), c in cf.most_common(): print("FAIL compute", c, n, "|", m.replace("\n", " / "))
    if dry: return
    env = UnityPy.load(target); dst = {o.path_id: o for o in env.objects if o.type.name in ("Shader", "ComputeShader")}; assert set(dst) == {o.path_id for o in src}
    if os.path.getsize(target) > 64 << 20: return append_objects(target, [(dst[o.path_id], t) for o, t in zip(src, out)])
    for o, t in zip(src, out): dst[o.path_id].save_typetree(t)
    sf = next(iter(env.files.values())); data = sf.save(); tmp = target + ".tmp"
    with open(tmp, "wb") as f: f.write(data)
    os.replace(tmp, target); print("wrote", target, len(data))


if __name__ == "__main__": main()
