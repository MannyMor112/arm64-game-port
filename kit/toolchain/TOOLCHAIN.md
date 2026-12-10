# Toolchain: chocolate-doom x86-64 -> ARM64 recompilation

Set up 2026-11-29 on Ubuntu 24.04.5 LTS x86_64, 4 vCPU, 15 GB RAM, ~60 GB free disk. Before this, the host had clang 18
only. Every tool below was verified by running the command shown. The checks are repeated by
`scripts/setup_toolchain.sh` (the "VERIFY" section).

Reproduce everything with: `projects/chocolate-doom/scripts/setup_toolchain.sh` (run it as root; it is idempotent).
- I ran it twice. The first run was warm (all steps skipped, 21/21 checks PASS, 5 s). The second was a **clean run** with
  `tools/` emptied and `lld-14` removed with apt beforehand. That run reinstalled lld-14 through apt, downloaded and
  checked every tarball, rebuilt mini_lifter, and passed 21/21 checks in 60 s. Logs are in `tools/logs/`
  (`setup_run_clean.log`, `setup_run1.log`, `apt_initial.log`).
- Flags: `--no-apt`, `--no-pip`, `--verify-only`.
- `tools/` is gitignored and holds about 2.2 GB: RetDec 1.5 GB, bootlin 396 MB, downloads 279 MB.

## Summary
| Tool | Version | Path | Status |
|---|---|---|---|
| qemu-user (static) | 8.2.2 (apt `qemu-user-static`) | `/usr/bin/qemu-aarch64-static`, `/usr/bin/qemu-x86_64-static`; aliases `tools/bin/qemu-aarch64`, `tools/bin/qemu-x86_64` | verified |
| qemu-user (static), earlier project's binaries | 7.2.0-1 (multiarch release) | `tools/qemu-7.2.0-1/qemu-{aarch64,x86_64}-static` | verified |
| aarch64 cross gcc/g++ + glibc sysroot (apt) | gcc 13.3.0, glibc 2.39 | `/usr/bin/aarch64-linux-gnu-{gcc,g++}`, sysroot `/usr/aarch64-linux-gnu` | verified |
| aarch64 cross toolchain (bootlin, what repo scripts hard-code) | `aarch64--glibc--stable-2024.05-1`, gcc 13.3.0, glibc 2.39 | `tools/aarch64--glibc--stable-2024.05-1/`, sysroot `.../aarch64-buildroot-linux-gnu/sysroot` | verified |
| LLVM/clang/lld 14 | 14.0.6 (apt) | `/usr/bin/clang-14`, `clang++-14`, `llvm-as-14`, `llc-14`, `opt-14`, `llvm-split-14`, `ld.lld-14`, ... | verified |
| RetDec | v5.0 (commit 53e55b4, built 2022-12-08) | `tools/retdec/{bin,include,lib,share}`; symlinks `tools/include`, `tools/lib` | verified (`--help`, `--version`) |
| mini_lifter | built from `src/mini_lifter.cpp`, unchanged | `tools/bin/mini_lifter` (source copy: `scripts/mini_lifter.cpp`) | verified (lifts a raw blob to LLVM IR) |
| Python: capstone, pyelftools, lief, unicorn | 5.0.9 (module reports 5.0.7), 0.33, 1.0.0, 2.1.4 | site-packages of `/usr/local/bin/python3` (3.13.18) | verified (imports and a smoke call) |
| Android NDK | - | - | skipped (not needed yet) |

No blockers. Nothing failed to install.

---

## 1. qemu-user
**Install (apt, system-wide):**
```
apt-get update
DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends qemu-user-static
```
Result: qemu 8.2.2 (`1:8.2.2+ds-0ubuntu1.18`), static-pie builds at `/usr/bin/qemu-*-static`. The package does not
install plain `qemu-aarch64` / `qemu-x86_64` names. The script creates `tools/bin/qemu-aarch64` and
`tools/bin/qemu-x86_64` as symlinks to the static builds.

**The earlier project's exact binaries (multiarch v7.2.0-1), also installed:**
```
curl -fsSL -O https://github.com/multiarch/qemu-user-static/releases/download/v7.2.0-1/qemu-aarch64-static
curl -fsSL -O https://github.com/multiarch/qemu-user-static/releases/download/v7.2.0-1/qemu-x86_64-static
# sha256 aarch64 dce64b2dc6b005485c7aa735a7ea39cb0006bf7e5badc28b324b2cd0c73d883f
# sha256 x86_64  7132ffd39aef71c26d3344cc0c7dffc530e10e3e720c58c8279a97ef6fdd7784
install -m755 qemu-*-static tools/qemu-7.2.0-1/
```
These are downloaded to `tools/downloads/qemu-multiarch/` and installed in `tools/qemu-7.2.0-1/` as statically linked
binaries. They report `qemu-aarch64 version 7.2.0 (Debian 1:7.2+dfsg-1~bpo11+2)`. Older repo scripts look for
`/tmp/qemu-aarch64-static` or `../../tools/qemu-aarch64-static`. Point those at one of these binaries.

**Verify:**
```
aarch64-linux-gnu-gcc -static -O2 hello.c -o hello_c_static && qemu-aarch64-static ./hello_c_static
  -> "hello from aarch64 C", rc 0
gcc -O2 hello.c -o hello_x86 && qemu-x86_64-static ./hello_x86      -> rc 0
tools/qemu-7.2.0-1/qemu-x86_64-static ./hello_x86                    -> rc 0
```
Dynamic aarch64 binaries also ran under both qemu versions with `-L <sysroot>` (section 2). binfmt_misc is not used:
always call qemu explicitly.

## 2. aarch64 Linux cross compiler + glibc sysroot
**Install (apt):**
```
DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
  gcc-aarch64-linux-gnu g++-aarch64-linux-gnu libc6-dev-arm64-cross
```
Result: `aarch64-linux-gnu-gcc` and `-g++` 13.3.0 (Ubuntu 13.3.0-6ubuntu2~24.04.1). The glibc 2.39 sysroot is
`/usr/aarch64-linux-gnu` (`lib/ld-linux-aarch64.so.1`, `lib/libc.so.6`, `lib/libstdc++.so.6.0.33`).

**Also installed: bootlin `aarch64--glibc--stable-2024.05-1`.** `scripts/link.sh`, `compile_*.sh`, `rebuild_all.sh`
and `parity_ci.sh` hard-code `tools/aarch64--glibc--stable-2024.05-1/bin/aarch64-buildroot-linux-gnu-*`.
```
curl -fsSL -O https://toolchains.bootlin.com/downloads/releases/toolchains/aarch64/tarballs/aarch64--glibc--stable-2024.05-1.tar.xz
# sha256 b0fad860eb94b503a56d66ca8b9ba06d2d4826943e37ebd1d7217423f6ea5bb2 (matches bootlin's .sha256 file)
tar -xJf aarch64--glibc--stable-2024.05-1.tar.xz -C tools/
(cd tools/aarch64--glibc--stable-2024.05-1 && ./relocate-sdk.sh)
```
This gives gcc 13.3.0 (Buildroot 2021.11-12449) and glibc 2.39 (Buildroot). The sysroot is
`tools/aarch64--glibc--stable-2024.05-1/aarch64-buildroot-linux-gnu/sysroot`, and its libstdc++ is 6.0.32.

**Verify** (all printed the expected line, rc 0):
```
aarch64-linux-gnu-gcc -O2 hello.c   -o hello_c   && qemu-aarch64-static -L /usr/aarch64-linux-gnu ./hello_c
aarch64-linux-gnu-g++ -O2 hello.cpp -o hello_cpp && qemu-aarch64-static -L /usr/aarch64-linux-gnu ./hello_cpp
  -> "hello from aarch64 C++" (std::vector<std::string> + iostream)
$BL/bin/aarch64-buildroot-linux-gnu-gcc / -g++ ... && tools/qemu-7.2.0-1/qemu-aarch64-static -L $BL/aarch64-buildroot-linux-gnu/sysroot ./bl_hello_{c,cpp}
qemu 8.2 + bootlin binaries and qemu 7.2 + apt binaries: also rc 0
```
Pass the sysroot of the toolchain that linked the binary to `-L`. Both sysroots have glibc 2.39, but they ship
different libstdc++ builds.

## 3. LLVM / clang 14
**Install (apt):** this worked on the first try, so the official 14.0.0 tarball was not needed.
```
DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends clang-14 llvm-14 lld-14
```
Result: Ubuntu clang 14.0.6 (`1:14.0.6-19build4`). Every LLVM 14 tool is in `/usr/bin` with a `-14` suffix:
`llvm-as-14`, `llvm-dis-14`, `llc-14`, `opt-14`, `llvm-split-14`, `llvm-link-14`, `llvm-objcopy-14`, `ld.lld-14`, and so on.
`llvm-14-dev` (headers) was **not** installed on purpose. mini_lifter must compile against RetDec's bundled
LLVM 8 headers, and having the LLVM 14 headers available as well could cause header conflicts.

**Verify:**
```
# typed.ll:  define i64 @f(i64* %p) { %v = load i64, i64* %p  ret i64 %v }
llvm-as-14 typed.ll -o typed.bc                                -> OK (llvm-dis shows `define i64 @f(i64* %p)`)
clang-14 --target=aarch64-linux-gnu -c typed.ll -o typed.o     -> OK; objdump: `ldr x0, [x0]; ret`
# lifted-style link: typed.o + typed_main.o (typed-pointer printf caller), -no-pie -Ttext-segment=0x40000000
aarch64-linux-gnu-gcc -no-pie -Wl,-Ttext-segment=0x40000000 typed.o typed_main.o -o typed_bin
qemu-aarch64-static -L /usr/aarch64-linux-gnu ./typed_bin      -> "f(&g)=42"; readelf: LOAD at 0x40000000 (same with bootlin gcc)
clang++-14 --target=aarch64-linux-gnu -fuse-ld=lld hello.cpp   -> runs under qemu
```
clang-14 prints `warning: overriding the module target triple` for IR without an aarch64 triple. Silence it with
`-Wno-override-module`.

**Note on clang 18:** clang 18 **did** accept both `typed.ll` and the decoder IR from the mini_lifter test, because LLVM
17+ auto-upgrades typed-pointer syntax. So these small samples do not reproduce the skill's claim that "clang 18
cannot parse it". The claim may still hold for constructs in the full lifted corpus. This was not tested. Use clang-14
as the skill says, and do not switch to clang 18 without re-testing on real chunks.

## 4. RetDec v5.0 + mini_lifter
**Install (official prebuilt, Linux x86_64 asset):**
```
curl -fsSL -O https://github.com/avast/retdec/releases/download/v5.0/RetDec-v5.0-Linux-Release.tar.xz
# 189,259,788 bytes, sha256 e5a7dd82987ff52b8c714892277d0b1d0190ab778c03036d01eb69c7658ab1a5
mkdir -p tools/retdec && tar -xJf RetDec-v5.0-Linux-Release.tar.xz -C tools/retdec
ln -sfn retdec/include tools/include ; ln -sfn retdec/lib tools/lib   # paths used by the skill's build line
```
The archive unpacks to `bin/` (retdec-decompiler, fileinfo, unpacker, tests ...), `include/retdec/...` (with RetDec's
bundled **LLVM 8.0.0** headers in `include/retdec/llvm`), `lib/` (55 static `libretdec-*.a`, including
`libretdec-LLVM*.a`) and `share/retdec`. Runtime deps (ldd): libcrypto.so.3, libz, libstdc++. All were already present.
The GitHub MCP tool could not read the avast/retdec repo (only this project's repo is allowed). A plain curl over
HTTPS through the proxy worked, with no TLS changes.

**Verify RetDec:**
```
tools/retdec/bin/retdec-decompiler --help     -> prints "Mandatory arguments: INPUT_FILE ..."
tools/retdec/bin/retdec-decompiler --version  -> "RetDec version : v5.0, Commit hash : 53e55b4b26e9..., Build date : 2022-12-08"
```
A full decompilation was not run. It is not needed for the decoder-only path.

**Build mini_lifter.** It compiled and linked unchanged. `scripts/mini_lifter.cpp` is an exact copy of `src/mini_lifter.cpp`
(`diff -q` clean), and `src/` was not touched.
```
apt-get install -y libssl-dev zlib1g-dev     # link deps (libssl-dev was installed; zlib1g-dev was already present)
clang++-14 -std=c++17 -O1 -Itools/include -Itools/include/retdec -fno-rtti \
  scripts/mini_lifter.cpp -o tools/bin/mini_lifter \
  -Wl,--start-group tools/lib/*.a -Wl,--end-group -lcrypto -lssl -lz -lpthread -ldl
```
This takes about 7 s and produces a 23 MB binary. Compared with the skill's line, I added `-lz -lpthread -ldl` (harmless)
and `-O1`.

**Verify mini_lifter** (usage: `mini_lifter <slice.bin> <vma-hex> <funclist> <out.ll>`; funclist lines are
`<name> <start-hex> <end-hex>`):
```
# blob.c: add3(a,b,c); call_ind(fp,x) = fp(x,2,3)*5 (indirect call); loop_sum(p,n)
gcc -O1 -fno-pic -fcf-protection=none -c blob.c && objcopy -O binary --only-section=.text blob.o blob.bin   # 79 bytes
nm -S -> blob.funcs:  add3 401000 401008 / call_ind 401008 401027 / loop_sum 401027 40104f
tools/bin/mini_lifter blob.bin 0x401000 blob.funcs blob.dec.ll
  -> rc 0, "functions: 3 ... decoder: unchanged, functions in module: 10" (in 0.01 s)
  -> blob.dec.ll: define i64 @add3() / @call_ind() / @loop_sum(); 25 `; 0x<addr>` markers (one per instruction);
     register globals (@rsp, @rax, @rdi, flags @zf/@cf/...); `store volatile ... @_asm_program_counter` per insn
llvm-as-14 blob.dec.ll                                          -> OK
clang-14 --target=aarch64-linux-gnu -O0 -c blob.dec.ll          -> OK (T add3, T call_ind, ...)
```
Observations for the lifting phase:
- **The end address in the funclist is exclusive.** With inclusive ends (`start+size-1`), the decoder also produced extra
  1-byte functions `@function_401007` and `@function_401026`. `relift_decoder.py` copies `endAddr` from the RetDec config
  JSON. Check which convention the chocolate-doom configs use.
- The indirect `call *%rax` at 0x40101c is emitted as a **bare PC marker with no call**. This is the "decoder drops
  indirect calls" behaviour, and it is why Pass B (`inject_passes.py`) exists. Expect this for every indirect call or jump.
- `scripts/relift_decoder.py` hard-codes OpenTTD paths (`build/openttd`, `analysis/openttd-chunks.json`,
  `tools/bin/mini_lifter` relative to the repo root). It must be adapted before use here. It was not run.

## 5. Python packages
**Install:**
```
python3 -m pip install capstone pyelftools lief unicorn
```
capstone and pyelftools were already installed. lief 1.0.0 and unicorn 2.1.4 were newly installed. The Python is
`/usr/local/bin/python3` 3.13.18, which is not apt-managed, so a global pip install is fine. pip prints its usual
"running as root" warning. unicorn was added because skill 01 lists it.

**Verify:**
```
python3 -I -c 'import capstone, elftools, lief, unicorn; ...'
  -> capstone 5.0.7 (pip says 5.0.9; capstone's __version__ string lags), pyelftools 0.33, lief 1.0.0-d05b3499b, unicorn 2.1.4
capstone disasm of ff d0 48 8d 04 80 c3 -> ['call rax', 'lea rax, [rax + rax*4]', 'ret']
pyelftools on hello_cpp -> EM_AARCH64, 29 sections; lief on hello_x86 -> ARCH.X86_64, imports incl. __libc_start_main
```

## 6. Android NDK
Skipped, as instructed. It is not needed until phase 5 (skill reference 07).

## Failures and workarounds
- The GitHub MCP release lookup for avast/retdec was denied by session repo policy. Workaround: a direct HTTPS download
  of the release asset with curl, which worked through the proxy.
- The first typed-IR test file had a string length typo (`[12 x i8]` for an 11-byte string), which made clang-14 report an
  error. This was my mistake, not a tool problem. I fixed the test file.
- My first funclist generator used `awk strtonum`, but this mawk does not support it. I replaced it with `python3 -I`.
- No other failures. No TLS or proxy problems. apt, pip, github.com and toolchains.bootlin.com were all reachable.

## Directory layout (`projects/chocolate-doom/tools/`, gitignored)
```
bin/mini_lifter, bin/qemu-aarch64 -> /usr/bin/qemu-aarch64-static, bin/qemu-x86_64 -> ...
retdec/{bin,include,lib,share}   include -> retdec/include   lib -> retdec/lib
aarch64--glibc--stable-2024.05-1/
qemu-7.2.0-1/qemu-{aarch64,x86_64}-static
downloads/{retdec,bootlin,qemu-multiarch}/   (original archives, sha256-checked)
verify/   (hello.c/.cpp, typed*.ll, blob.c and their build outputs; regenerated by the setup script)
logs/     (apt and setup-script logs)
```
