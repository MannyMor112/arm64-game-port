#!/usr/bin/env python3
"""Differential test of the i386 lifter: every distinct instruction form in a PE's code is wrapped in a small
function, lifted to ARM64 with lift_pe.py + helpers32.c, and compared with Unicorn i386 on random inputs.
usage: insn_diff.py <game.exe> [--lo RVA --hi RVA] [--samples N] [--work DIR] [--target TRIPLE]
The lifted side is a separate program, so an x86-64 computer can test the real ARM64 code under qemu-user (the default)
or its own native build (--target x86_64-linux-gnu). Give each run its own --work to run both at once."""
import argparse, collections, math, os, platform, random, re, shutil, struct, subprocess, sys
import capstone, pefile
from capstone import x86 as X
from unicorn import Uc, UcError, UC_ARCH_X86, UC_MODE_32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP

ap = argparse.ArgumentParser()
ap.add_argument("pe"); ap.add_argument("--lo", default="1000"); ap.add_argument("--hi", default="239000")
ap.add_argument("--samples", type=int, default=24); ap.add_argument("--work", default="build/insn")
ap.add_argument("--target", default="aarch64-linux-gnu")
a = ap.parse_args()
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.dirname(here); W = a.work
os.makedirs(W, exist_ok=True)

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32); md.detail = True; md.skipdata = True
pe = pefile.PE(a.pe); mem = pe.get_memory_mapped_image(); lo, hi = int(a.lo, 16), int(a.hi, 16)
SKIP = re.compile(r"^(j|loop|call|ret|iret|push|pop|int|in$|ins|out|hlt|cli|sti|l[defgs]s|lss|lgdt|lidt|sgdt|sidt|sldt|str|"
                  r"ljmp|lcall|arpl|bound|leave|enter|nop|wait|fwait|pause|rdtsc|cpuid|sys|wrmsr|rdmsr|lock|prefetch|[lsm]fence|clflush|"
                  r"fn?init|fldcw|fn?stcw|fn?save|frstor|fldenv|fn?stenv|fxsave|fxrstor|fn?clex|emms|femms|ud|invd|wbinvd|lar|lsl|"
                  r"ver|clts|smsw|lmsw|salc|xlat|aa|da|into|ldmxcsr|stmxcsr|movst|maskmov|rcp|rsqrt|pf|pi2|pswapd|lldt|ltr|\.byte|"
                  r"fnop|ffree|f(de|in)cstp|cmpxchg8b|rsm|v|xgetbv|getsec|cl[dic]|st[dic]$|xabort|endbr|bnd)")
SIZES = {1: "byte", 2: "word", 4: "dword", 8: "qword", 10: "tbyte", 16: "xmmword"}
R = {4: ["eax", "edx", "ebx"], 2: ["ax", "dx", "bx"], 1: ["al", "dl", "bl"]}
forms = {}
for i in md.disasm(mem[lo:hi], 0x400000 + lo):
    if i.id == 0: continue
    m = i.mnemonic
    if SKIP.match(m) or " " in m or re.match(r"(movs|cmps|stos|lods|scas)[bwd]$", m) and not any(
            o.type == X.X86_OP_REG and "xmm" in i.reg_name(o.reg) for o in i.operands): continue
    if any(o.type == X.X86_OP_REG and i.reg_name(o.reg) in ("cs", "ds", "es", "fs", "gs", "ss", "cr0", "cr2", "cr3", "cr4") or
           o.type == X.X86_OP_REG and re.match(r"[dt]r\d|cr\d", i.reg_name(o.reg)) for o in i.operands): continue
    if i.op_str == "ah" and m in ("div", "idiv"): continue      # AX/AH always overflows: #DE on hardware
    out, n, key = [], 0, []
    for k, o in enumerate(i.operands):
        if o.type == X.X86_OP_REG:
            r = i.reg_name(o.reg)
            if r.startswith("xmm") or re.match(r"mm\d", r): r = ("xmm" if r[0] == "x" else "mm") + str(1 + n)
            elif r.startswith("st"): r = f"st({min(int(r[3]), 3)})" if "(" in r else "st(0)"
            elif r == "cl" and k and m[:3] in ("shl", "shr", "sar", "sal", "rol", "ror", "rcl", "rcr", "shd"): pass
            elif r[-1] == "h" and len(r) == 2: r = ["ah", "dh", "bh"][n]
            else: r = R[o.size][n]
            n += 1; out.append(r)
        elif o.type == X.X86_OP_MEM:
            if m == "lea": out.append(f"[esi+edi*4+0x10]")
            else: out.append(f"{SIZES.get(o.size, 'dword')} ptr [esi+0x10]")
        else:
            v = o.imm & 0xFFFFFFFF
            shift = re.match(r"(sh|sa|ro|rc|ps|bt|pext|pins|shuf|cmp.*[ps][sd])", m)
            out.append(hex(v) if shift else hex(v & {1: 0x7f, 2: 0x7fff}.get(i.operands[0].size, 0x7fffffff)))
            if not shift: key.append("imm"); continue
        key.append(out[-1])
    if m == "fxch": out = out[-1:]
    if m in ("fcompi", "fucompi"): m = m[:-2] + "ip" if False else {"fcompi": "fcomip", "fucompi": "fucomip"}[m]
    forms.setdefault((m, *key), (m + " " + ", ".join(out), i.address, bytes(i.bytes)))
STR = ["rep movsd", "rep movsb", "rep stosd", "rep stosb", "repne scasb", "repe cmpsb", "repe cmpsd", "movsd", "movsb", "movsw", "stosb",
       "stosw", "stosd", "lodsb", "lodsw", "lodsd", "scasb", "scasw", "scasd", "cmpsb", "cmpsw", "repne scasw", "rep movsw", "rep stosw", "repne scasd"]
cases = [(k[0], t, ad, b) for k, (t, ad, b) in forms.items()]
cases += [("str", s, 0, None) for s in STR] + [("str", "std\n" + s + "\ncld", 0, None) for s in STR[:13]]

BASE = 0x31000000; MEMOP = BASE + 0x110
OUTS = BASE + 0x400
def body(m, t, raw):
    p = []; x87 = m.startswith("f") and m not in ("femms",)
    mm = bool(re.search(r"\bmm\d", t)); xm = "xmm" in t.replace("xmmword", "")
    if x87: p += ["fninit", f"fldcw word ptr [{BASE+0x24:#x}]"] + [f"fld qword ptr [{BASE+0x40+8*j:#x}]" for j in range(4)]
    if mm: p += [f"movq mm{j}, qword ptr [{BASE+0x60+8*j:#x}]" for j in (1, 2)]
    if xm: p += [f"movups xmm{j}, xmmword ptr [{BASE+0x70+16*j:#x}]" for j in (1, 2)]
    p += [f"push dword ptr [{BASE+0x20:#x}]", "popfd"]
    p += [f"mov {r}, dword ptr [{BASE+4*j:#x}]" for j, r in enumerate(["eax", "ebx", "ecx", "edx", "esi", "edi"])]
    if (bs := re.match(r"bt[src]? dword ptr \[.*\], (e\w\w)$", t)): p += [f"and {bs[1]}, 0xff"]    # a bit offset beyond the dword, but inside the buffer
    p += [t]
    p += [f"mov dword ptr [{OUTS+4*j:#x}], {r}" for j, r in enumerate(["eax", "ebx", "ecx", "edx", "esi", "edi"])]
    p += ["pushfd", f"pop dword ptr [{OUTS+0x20:#x}]"]
    if x87: p += [f"fnstsw word ptr [{OUTS+0x24:#x}]"] + [f"fstp qword ptr [{OUTS+0x40+8*j:#x}]" for j in range(5)]
    if mm: p += [f"movq qword ptr [{OUTS+0x60+8*j:#x}], mm{j}" for j in (1, 2)] + ["emms"]
    if xm: p += [f"movups xmmword ptr [{OUTS+0x70+16*j:#x}], xmm{j}" for j in (1, 2)]
    return p + ["ret"]

def assemble(cs):
    s = [".intel_syntax noprefix", ".text", "root:"] + [f"call c{i}" for i in range(len(cs))] + ["ret"]
    for i, (m, t, ad, b) in enumerate(cs): s += [".p2align 4, 0xcc", f"c{i}:"] + body(m, t, b)
    open(f"{W}/t.s", "w").write("\n".join(s) + "\n")
    return subprocess.run(["clang", "--target=i686-linux-gnu", "-c", f"{W}/t.s", "-o", f"{W}/t.o", "-ferror-limit=0"], capture_output=True, text=True)
r = assemble(cases)
if r.returncode:                                    # drop forms the assembler rejects, but name them
    src = open(f"{W}/t.s").read().split("\n"); bad = set()
    for m in re.finditer(r"t\.s:(\d+):\d+: error", r.stderr):
        n = int(m[1]) - 1
        while not re.match(r"c\d+:", src[n]): n -= 1
        bad.add(int(src[n][1:-1]))
    print("not assembled:", [cases[i][1] for i in sorted(bad)])
    cases = [c for i, c in enumerate(cases) if i not in bad]
    r = assemble(cases); assert not r.returncode, r.stderr[:2000]
subprocess.check_call(["objcopy", "-O", "binary", "-j", ".text", f"{W}/t.o", f"{W}/t.bin"]) if False else None
import io
# extract .text and symbols from the ELF32 object without needing an x86 binutils
d = open(f"{W}/t.o", "rb").read(); shoff, = struct.unpack_from("<I", d, 32); shn, shstr = struct.unpack_from("<HH", d, 48)
sh = [struct.unpack_from("<10I", d, shoff + 40 * i) for i in range(shn)]
nm = lambda t, o: d[t[4] + o:d.index(b"\0", t[4] + o)].decode()
text = next(s for s in sh if nm(sh[shstr], s[0]) == ".text"); code = bytearray(d[text[4]:text[4] + text[5]])
st = next(s for s in sh if s[1] == 2); syms = {}
for o in range(st[4], st[4] + st[5], 16):
    n, v, sz, inf, oth, shx = struct.unpack_from("<IIIBBH", d, o); syms[nm(sh[st[6]], n)] = v
for s in sh:                                        # apply PC32 relocs if the assembler left any
    if s[1] == 9 and nm(sh[shstr], s[0]) == ".rel.text":
        for o in range(s[4], s[4] + s[5], 8):
            off, info = struct.unpack_from("<II", d, o); v = struct.unpack_from("<IIIBBH", d, st[4] + 16 * (info >> 8))[1]
            struct.pack_into("<i", code, off, struct.unpack_from("<i", code, off)[0] + v - off)
rva = [0x1000 + syms[f"c{i}"] for i in range(len(cases))]
raw = bytes(code) + b"\xcc" * (-len(code) % 0x200)
isz = 0x1000 + (len(raw) + 0xfff & ~0xfff)
hdr = b"MZ" + b"\0" * 58 + struct.pack("<I", 64) + b"PE\0\0" + struct.pack("<HHIIIHH", 0x14C, 1, 0, 0, 0, 0xE0, 0x103)
hdr += struct.pack("<HBBIIIIIIIIIHHHHHHIIIIHHIIIIII", 0x10B, 7, 0, len(raw), 0, 0, 0x1000, 0x1000, isz, 0x400000, 0x1000, 0x200, 4, 0, 0, 0, 4, 0, 0, isz, 0x200, 0, 3, 0, 1 << 20, 4096, 1 << 20, 4096, 0, 16) + b"\0" * 128
hdr += b".text\0\0\0" + struct.pack("<IIIIIIHHI", len(raw), 0x1000, len(raw), 0x200, 0, 0, 0, 0, 0x60000020)
open(f"{W}/t.exe", "wb").write(hdr.ljust(0x200, b"\0") + raw)

lifted = subprocess.run([sys.executable, f"{root}/scripts/lift_pe.py", f"{W}/t.exe", "--outdir", f"{W}/ir", "--chunks", "2"], capture_output=True, text=True)
assert not lifted.returncode, lifted.stderr[-2000:]
print([l for l in lifted.stdout.split("\n") if l.startswith("unhandled")][0])
funcs = {int(l.split()[0], 16) for l in open(f"{W}/ir/funclist.txt") if l.strip()}
miss = [cases[i][1] for i, v in enumerate(rva) if v not in funcs]; assert not miss, miss[:5]
with open(f"{W}/h.c", "w") as f:
    f.write("#include <stdint.h>\n#include <signal.h>\n#include <setjmp.h>\nstatic sigjmp_buf jb; static void hd(int s){(void)s;siglongjmp(jb,1);}\n#include <stdarg.h>\n#include <stdio.h>\nextern __thread volatile uint32_t esp;extern __thread volatile uint8_t fptop;\n"
            "int w32_verbose;  void w32_log(const char*f,...){va_list a;va_start(a,f);vprintf(f,a);puts(\"\");fflush(stdout);} void w32_fatal(const char*f,...){puts(f);__builtin_trap();}\n"
            "int32_t *__ij_resolve(uint32_t t){(void)t;__builtin_trap();} void *w32_setjmp_slot(uint32_t f){return 0;} void w32_guest_longjmp(uint32_t f,uint32_t v){}\n")
    f.write("".join(f"extern int f_{v:x}(void);\n" for v in rva) + "int (*tab[])(void)={" + ",".join(f"f_{v:x}" for v in rva) + "};\n"
            f"int run(int i){{static int once;if(!once){{once=1;signal(SIGSEGV,hd);signal(SIGBUS,hd);signal(SIGTRAP,hd);signal(SIGILL,hd);}}if(sigsetjmp(jb,1))return 1;esp={BASE+0xf00:#x}-4;fptop=0;tab[i]();return 0;}}\n"
            f"#include <sys/mman.h>\nint main(int c,char**v){{unsigned char *p=(void*){BASE:#x}u;if(mmap(p,4096,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0)!=p)return 9;"
            f"FILE*in=fopen(v[1],\"rb\"),*out=fopen(v[2],\"wb\");int i;while(fread(&i,4,1,in)==1){{if(fread(p,1,4096,in)!=4096)return 8;unsigned char k=run(i);fwrite(&k,1,1,out);fwrite(p,1,0x600,out);}}return fclose(out)!=0;}}\n")
objs = []
jobs = []
lc = subprocess.run(["bash", f"{root}/scripts/lifted_cc.sh", a.target, os.path.abspath(W), ".ll.o", "-fPIC", os.path.abspath(f"{W}/ir/c00.ll"), os.path.abspath(f"{W}/ir/c01.ll")], capture_output=True, text=True)
assert not lc.returncode, lc.stderr[-2000:]
objs += [f"{W}/c00.ll.o", f"{W}/c01.ll.o"]
for s in (f"{W}/h.c", f"{root}/src/helpers32.c", f"{W}/g.ll"):
    if s.endswith("g.ll"): open(s, "w").write(subprocess.check_output([sys.executable, f"{root}/scripts/gen_globals32.py"], text=True))
    o = f"{W}/{os.path.basename(s)}.o"; objs.append(o)
    jobs.append(["clang", f"--target={a.target}", "-O1", "-fPIC", "-fno-strict-aliasing", "-w", f"-I{root}/src", "-c", s, "-o", o])
for k in range(0, len(jobs), 2):
    ps = [subprocess.Popen(j) for j in jobs[k:k + 2]]; assert not any(p.wait() for p in ps)
exe = os.path.abspath(f"{W}/runner"); subprocess.check_call(["clang", f"--target={a.target}", "-o", exe, *objs, "-lm"])
arch = a.target.split("-")[0]; run = [exe]
if arch != platform.machine():
    q = shutil.which(f"qemu-{arch}-static") or shutil.which(f"qemu-{arch}"); assert q, f"no qemu-{arch} for {a.target}"; run = [q, exe]
uc = Uc(UC_ARCH_X86, UC_MODE_32); uc.mem_map(BASE, 4096); uc.mem_map(0x400000, isz + 0x1000 & ~0xfff); uc.mem_write(0x401000, raw); uc.mem_map(0x7000000, 4096)

rng = random.Random(1); EDGE = [0, 1, 2, 0x7f, 0x80, 0xff, 0x7fff, 0x8000, 0xffff, 0x7fffffff, 0x80000000, 0xffffffff]
ri = lambda: rng.choice(EDGE) if rng.random() < .35 else rng.getrandbits(32)
rf = lambda: rng.choice([0.0, 1.0, -1.0, 0.5, 2.5, -2.5, 3.5]) if rng.random() < .35 else rng.uniform(-1, 1) * 10 ** rng.randint(-3, 5)
def ext80(v):
    if v == 0: return b"\0" * 10
    fr, e = math.frexp(abs(v)); return struct.pack("<QH", int(fr * 2 ** 64), (e + 16382) | (0x8000 if v < 0 else 0))
CF, PF, AF, ZF, SF, OF = 1, 4, 16, 64, 128, 2048
def fmask(m, cnt):
    if m[:3] in ("shl", "shr", "sar", "sal", "shld", "shrd") or m in ("shld", "shrd"): return CF | PF | ZF | SF | (OF if cnt == 1 else 0)
    if m[:3] in ("rol", "ror", "rcl", "rcr"): return CF | PF | ZF | SF | (OF if cnt == 1 else 0)
    if m in ("mul", "imul"): return CF | OF
    if m in ("div", "idiv"): return 0
    if m in ("bsf", "bsr"): return ZF
    if m[:2] == "bt": return CF
    if m[:5] in ("fcomi", "fucom"): return CF | PF | ZF     # the CPU also clears OF SF AF; Unicorn leaves them as they were
    return CF | PF | ZF | SF | OF
fails = collections.OrderedDict(); ran = 0; skipped = 0; batch = []
for i, (m, t, ad, b) in enumerate(cases):
    fp_int = m.startswith("fi"); size = 4
    mo = re.search(r"(\w+) ptr \[esi", t); size = {v: k for k, v in SIZES.items()}[mo[1]] if mo else 0
    vec_fp = re.search(r"(ps|ss|pd|sd|2si|2pi)$|^cvt", m) and ("mm" in t); dbl = re.search(r"(pd|sd)$|^cvtt?[ps]d", m)
    for s in range(a.samples):
        pg = bytearray(rng.randbytes(4096))
        gp = [ri(), ri(), ri(), ri(), BASE + 0x100, ri()]
        if m == "lea": pass
        if m in ("div", "idiv"):
            gp[3] = 0 if m == "div" else (0xffffffff if gp[0] >> 31 else 0)
            if size == 1 or re.search(r" [abcd][lh]$", t): gp[0] &= 0x7f
            elif size == 2 or re.search(r" [abcd]x$", t): gp[0] &= 0x7fff; gp[3] &= 0
        cnt = gp[2] & 31 if t.endswith("cl") else 1
        mi = re.search(r", 0x([0-9a-f]+)$|, (\d+)$", t)
        if mi: cnt = int(mi[1] or mi[2], 16) & 31
        if m == "str":
            back = t.startswith("std"); gp[4] = BASE + (0x140 if back else 0x100); gp[5] = BASE + (0x240 if back else 0x200); gp[2] = rng.randint(0, 12)
            pg[0x100:0x300] = bytes(rng.choice(b"\0\1") for _ in range(512)); gp[0] = rng.choice([0, 1, 0x100, 0x01010101])
        struct.pack_into("<6I", pg, 0, *gp); struct.pack_into("<I", pg, 0x20, 0x202 | (ri() & (CF | PF | ZF | SF | OF)))
        cw = rng.choice([0x37f, 0x27f, 0xf7f, 0x77f, 0xb7f]) if re.match(r"fist|frnd|fbst", m) else 0x37f
        struct.pack_into("<H", pg, 0x24, cw)
        struct.pack_into("<4d", pg, 0x40, *[rf() for _ in range(4)])
        if m in ("fyl2x", "fsqrt", "fyl2xp1"): struct.pack_into("<d", pg, 0x58, abs(rf()) + .01 if m != "fyl2xp1" else rng.uniform(-.2, .2))
        if m == "f2xm1": struct.pack_into("<d", pg, 0x58, rng.uniform(-1, 1))
        if m == "fscale": struct.pack_into("<d", pg, 0x50, float(rng.randint(-20, 20)) + rng.choice([0, .5]))
        if vec_fp:
            f = "d" if dbl else "f"; n = 32 if f == "d" else 64
            struct.pack_into(f"<{n//(8 if f=='d' else 4)//1}{f}", pg, 0x60, *[rf() for _ in range(n // (8 if f == "d" else 4))])
            struct.pack_into(f"<4{f}" if f == "f" else "<2d", pg, 0x110, *[rf() for _ in range(4 if f == "f" else 2)])
        if re.match(r"cvt(dq|pi|si)", m): pg[0x60:0xa0] = b"".join(struct.pack("<I", ri()) for _ in range(16)); pg[0x110:0x120] = b"".join(struct.pack("<I", ri()) for _ in range(4))
        if re.match(r"ps[rl][lad]", m) and "0x" not in t.split(",")[-1].replace("+0x10", "") or re.match(r"ps[rl]", m):
            c = rng.randint(0, 70); struct.pack_into("<2Q", pg, 0x90, c, 0); struct.pack_into("<Q", pg, 0x70, c); struct.pack_into("<2Q", pg, 0x110, c, 0)
        if m.startswith("f") and size and not fp_int and m not in ("fbld",):
            v = rf(); pg[0x110:0x11a] = {4: struct.pack("<f", v), 8: struct.pack("<d", v), 10: ext80(v)}.get(size, b"").ljust(10, b"\0")
        if m == "fbld": pg[0x110:0x11a] = bytes([rng.randint(0, 9) | rng.randint(0, 9) << 4 for _ in range(9)]) + rng.choice([b"\0", b"\x80"])
        if re.search(r"\bbt[src]?\b", m) and size: gp[0] &= 31; gp[3] &= 31; struct.pack_into("<6I", pg, 0, *gp)
        uc.mem_write(BASE, bytes(pg)); uc.mem_write(BASE + 0xf00 - 4, struct.pack("<I", 0x7000000)); struct.pack_into("<I", pg, 0xf00 - 4, 0x7000000)
        uc.reg_write(UC_X86_REG_ESP, BASE + 0xf00 - 4)
        try: uc.emu_start(0x400000 + rva[i], 0x7000000, count=400)
        except UcError as e: skipped += 1; continue
        ref = bytes(uc.mem_read(BASE, 0x600))
        batch.append((i, s, m, t, ad, cnt, size, gp, bytes(pg), ref))
with open(f"{W}/in.bin", "wb") as f:
    for x in batch: f.write(struct.pack("<i", x[0]) + x[8])
rc = subprocess.call([*run, f"{W}/in.bin", f"{W}/out.bin"]); outb = open(f"{W}/out.bin", "rb").read()
assert rc == 0 and len(outb) == len(batch) * 0x601, f"runner ended with {rc} after {len(outb) // 0x601} of {len(batch)} cases"
for k, (i, s, m, t, ad, cnt, size, gp, pg, ref) in enumerate(batch):
    if True:
        crashed = outb[k * 0x601]; got = outb[k * 0x601 + 1:(k + 1) * 0x601]; ran += 1
        if crashed: fails.setdefault(t.replace("\n", "; "), [0, ad, ["CRASH in native code"], [hex(g) for g in gp]])[0] += 1; continue
        diff = []
        def cmpi(n, o, l):
            if ref[o:o + l] != got[o:o + l]: diff.append(f"{n} want {ref[o:o+l][::-1].hex()} got {got[o:o+l][::-1].hex()}")
        def cmpf(n, o, f, tol):
            x, y = struct.unpack_from("<" + f, ref, o)[0], struct.unpack_from("<" + f, got, o)[0]
            if not (x == y or x != x and y != y or abs(x - y) <= tol * max(abs(x), abs(y), 1e-300)): diff.append(f"{n} want {x!r} got {y!r}")
        for j, r_ in enumerate(["eax", "ebx", "ecx", "edx", "esi", "edi"]):
            if m in ("bsf", "bsr") and not struct.unpack_from("<I", ref, OUTS - BASE + 0x20)[0] & ZF ^ ZF: continue
            cmpi(r_, OUTS - BASE + 4 * j, 4)
        fm = fmask(m, cnt); x, y = (struct.unpack_from("<I", z, OUTS - BASE + 0x20)[0] & fm for z in (ref, got))
        if x != y: diff.append(f"flags want {x:#x} got {y:#x}")
        if m.startswith("f"):
            sr, sg = (struct.unpack_from("<H", z, OUTS - BASE + 0x24)[0] & 0x7d00 & ~(0x200) for z in (ref, got))
            if m in ("fcom", "fcomp", "fcompp", "fucom", "fucomp", "fucompp", "ftst", "ficom", "ficomp", "fxam") : k = 0x7d00
            else: k = 0x3800
            if sr & k != sg & k: diff.append(f"fsw want {sr & k:#x} got {sg & k:#x}")
            depth = 8 - (sr >> 11 & 7) if sr >> 11 & 7 else 0
            for j in range(min(depth, 5)): cmpf(f"st{j}", OUTS - BASE + 0x40 + 8 * j, "d", 1e-13 if m in ("fsin", "fcos", "fptan", "fpatan", "fyl2x", "f2xm1", "fsincos", "fyl2xp1") else 4e-16)
            if size and m.startswith("fst") and size != 10: cmpf("mem", 0x110, "f" if size == 4 else "d", 2e-7 if size == 4 else 4e-16)
            elif size: cmpi("mem", 0x110, size)
        else:
            cmpi("mem", 0x100, 0x200)
            if re.search(r"\bmm\d", t):
                for j in (1, 2): cmpi(f"mm{j}", OUTS - BASE + 0x60 + 8 * j, 8)
            if "xmm" in t:
                for j in (1, 2): cmpi(f"xmm{j}", OUTS - BASE + 0x70 + 16 * j, 16)
        if diff:
            fails.setdefault(t.replace("\n", "; "), [0, ad, diff, [hex(g) for g in gp]])[0] += 1
print(f"{a.target}: {len(cases)} forms, {ran} runs, {skipped} skipped (guest fault), {len(fails)} failing forms")
for t, (n, ad, df, gp) in fails.items(): print(f"FAIL {n:3d}/{a.samples} {t:48s} @{ad:#x} {'; '.join(df)[:230]}")
sys.exit(bool(fails))
