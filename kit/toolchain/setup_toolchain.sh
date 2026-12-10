#!/usr/bin/env bash
# setup_toolchain.sh - install + verify the x86-64 -> ARM64 recompilation toolchain
# for projects/chocolate-doom. Idempotent: re-running skips finished steps and
# re-runs all verifications. Host: Ubuntu 24.04 x86_64, run as root (apt).
#
# Usage: scripts/setup_toolchain.sh [--no-apt] [--no-pip] [--verify-only]
# Installs into  projects/chocolate-doom/tools/  (gitignored) except apt/pip packages.
# Downloads are kept under tools/downloads/<name>/ and SHA-256 checked.
set -euo pipefail

PROJ="${PROJ:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"   # project root (copy of kit/); override with PROJ=
T="$PROJ/tools"
DL="$T/downloads"
W="$T/verify"
DO_APT=1; DO_PIP=1; VERIFY_ONLY=0
for a in "$@"; do
  case "$a" in
    --no-apt) DO_APT=0 ;;
    --no-pip) DO_PIP=0 ;;
    --verify-only) VERIFY_ONLY=1; DO_APT=0; DO_PIP=0 ;;
    *) echo "unknown arg $a" >&2; exit 2 ;;
  esac
done
mkdir -p "$T/bin" "$DL" "$W"
log() { printf '\n== %s\n' "$*"; }

# fetch <url> <dir> <sha256>: download once into its own dir, verify hash.
fetch() {
  local url="$1" dir="$2" sum="$3" f
  f="$dir/$(basename "$url")"
  mkdir -p "$dir"
  if [ ! -f "$f" ] || ! echo "$sum  $f" | sha256sum -c --quiet - 2>/dev/null; then
    rm -f "$f"
    curl -fsSL --retry 3 -o "$f.part" "$url"
    mv "$f.part" "$f"
  fi
  echo "$sum  $f" | sha256sum -c --quiet -
}

RETDEC_URL=https://github.com/avast/retdec/releases/download/v5.0/RetDec-v5.0-Linux-Release.tar.xz
RETDEC_SHA=e5a7dd82987ff52b8c714892277d0b1d0190ab778c03036d01eb69c7658ab1a5
BOOTLIN=aarch64--glibc--stable-2024.05-1
BOOTLIN_URL=https://toolchains.bootlin.com/downloads/releases/toolchains/aarch64/tarballs/$BOOTLIN.tar.xz
BOOTLIN_SHA=b0fad860eb94b503a56d66ca8b9ba06d2d4826943e37ebd1d7217423f6ea5bb2
QEMU72=https://github.com/multiarch/qemu-user-static/releases/download/v7.2.0-1
QEMU72_A64_SHA=dce64b2dc6b005485c7aa735a7ea39cb0006bf7e5badc28b324b2cd0c73d883f
QEMU72_X64_SHA=7132ffd39aef71c26d3344cc0c7dffc530e10e3e720c58c8279a97ef6fdd7784

if [ "$VERIFY_ONLY" = 0 ]; then
# ---------------------------------------------------------------- 1-3: apt
if [ "$DO_APT" = 1 ]; then
  log "apt: qemu-user-static, aarch64 cross gcc/g++ + glibc sysroot, clang/llvm/lld 14, libssl-dev"
  PKGS="qemu-user-static gcc-aarch64-linux-gnu g++-aarch64-linux-gnu libc6-dev-arm64-cross
        clang-14 llvm-14 lld-14 libssl-dev zlib1g-dev openssl xz-utils curl file"
  missing=""
  for p in $PKGS; do dpkg-query -W -f='${Status}' "$p" 2>/dev/null | grep -q "install ok installed" || missing="$missing $p"; done
  if [ -n "$missing" ]; then
    apt-get update
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends $missing
  else
    echo "all apt packages already installed"
  fi
fi

# ---------------------------------------------------------------- 1b: qemu 7.2.0-1 (earlier project's exact binaries)
log "qemu-user-static v7.2.0-1 (multiarch release binaries)"
fetch "$QEMU72/qemu-aarch64-static" "$DL/qemu-multiarch" "$QEMU72_A64_SHA"
fetch "$QEMU72/qemu-x86_64-static"  "$DL/qemu-multiarch" "$QEMU72_X64_SHA"
mkdir -p "$T/qemu-7.2.0-1"
install -m755 "$DL/qemu-multiarch/qemu-aarch64-static" "$DL/qemu-multiarch/qemu-x86_64-static" "$T/qemu-7.2.0-1/"
# convenience names: tools/bin/qemu-{aarch64,x86_64} -> apt 8.2 static builds
ln -sfn /usr/bin/qemu-aarch64-static "$T/bin/qemu-aarch64"
ln -sfn /usr/bin/qemu-x86_64-static  "$T/bin/qemu-x86_64"

# ---------------------------------------------------------------- 2b: bootlin toolchain (what repo scripts hard-code)
log "bootlin $BOOTLIN"
if [ ! -x "$T/$BOOTLIN/bin/aarch64-buildroot-linux-gnu-gcc" ]; then
  fetch "$BOOTLIN_URL" "$DL/bootlin" "$BOOTLIN_SHA"
  tar -xJf "$DL/bootlin/$BOOTLIN.tar.xz" -C "$T"
  (cd "$T/$BOOTLIN" && ./relocate-sdk.sh >/dev/null)
else
  echo "already installed"
fi

# ---------------------------------------------------------------- 4: RetDec v5.0
log "RetDec v5.0 prebuilt"
if [ ! -x "$T/retdec/bin/retdec-decompiler" ]; then
  fetch "$RETDEC_URL" "$DL/retdec" "$RETDEC_SHA"
  mkdir -p "$T/retdec"
  tar -xJf "$DL/retdec/RetDec-v5.0-Linux-Release.tar.xz" -C "$T/retdec"
else
  echo "already installed"
fi
# skill build line uses tools/include and tools/lib
ln -sfn retdec/include "$T/include"
ln -sfn retdec/lib     "$T/lib"

# ---------------------------------------------------------------- 4b: mini_lifter
log "mini_lifter (decoder-only RetDec driver)"
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/mini_lifter.cpp"   # kit/toolchain/mini_lifter.cpp
if [ ! -x "$T/bin/mini_lifter" ] || [ "$SRC" -nt "$T/bin/mini_lifter" ]; then
  clang++-14 -std=c++17 -O1 -I"$T/include" -I"$T/include/retdec" -fno-rtti \
    "$SRC" -o "$T/bin/mini_lifter" \
    -Wl,--start-group "$T"/lib/*.a -Wl,--end-group -lcrypto -lssl -lz -lpthread -ldl
else
  echo "up to date"
fi
# the chunked lift driver (scripts/lift_chunks.py) runs build/tools/mini_lifter_sel (MINI_LIFTER_SELECTED=1 mode)
mkdir -p "$PROJ/build/tools" && ln -sf "$T/bin/mini_lifter" "$PROJ/build/tools/mini_lifter_sel"

# ---------------------------------------------------------------- 5: python
if [ "$DO_PIP" = 1 ]; then
  log "pip: capstone pyelftools lief unicorn"
  python3 -m pip install --disable-pip-version-check -q capstone pyelftools lief unicorn
fi
fi  # VERIFY_ONLY

# ================================================================ verification
log "VERIFY"
FAIL=0
ok()  { echo "PASS  $*"; }
bad() { echo "FAIL  $*"; FAIL=1; }
cd "$W"
SYS=/usr/aarch64-linux-gnu
G="$T/$BOOTLIN/bin/aarch64-buildroot-linux-gnu"
BS="$T/$BOOTLIN/aarch64-buildroot-linux-gnu/sysroot"

cat > hello.c <<'EOF'
#include <stdio.h>
int main(void){ printf("hello from aarch64 C\n"); return 0; }
EOF
cat > hello.cpp <<'EOF'
#include <iostream>
#include <string>
#include <vector>
int main(){ std::vector<std::string> v{"hello","from","aarch64","C++"}; for(auto&s:v) std::cout<<s<<' '; std::cout<<std::endl; return 0; }
EOF
cat > typed.ll <<'EOF'
define i64 @f(i64* %p) {
  %v = load i64, i64* %p
  ret i64 %v
}
EOF
cat > typed_main.ll <<'EOF'
@g = global i64 42
declare i32 @printf(i8*, ...)
@fmt = private constant [11 x i8] c"f(&g)=%ld\0A\00"
declare i64 @f(i64*)
define i32 @main() {
  %r = call i64 @f(i64* @g)
  %s = getelementptr [11 x i8], [11 x i8]* @fmt, i64 0, i64 0
  call i32 (i8*, ...) @printf(i8* %s, i64 %r)
  ret i32 0
}
EOF
cat > blob.c <<'EOF'
long add3(long a, long b, long c) { return a + b + c; }
long call_ind(long (*fp)(long,long,long), long x) { return fp(x, 2, 3) * 5; }
long loop_sum(long *p, long n) { long s = 0; for (long i = 0; i < n; i++) s += p[i]; return s; }
EOF

expect() { # expect <label> <expected-substring> <cmd...>
  local label="$1" want="$2"; shift 2; local out
  if out=$("$@" 2>&1) && grep -qF -- "$want" <<<"$out"; then ok "$label: $(head -1 <<<"$out")"; else bad "$label: $out"; fi
}

# 1. qemu
expect "qemu-aarch64-static version" "version 8.2" qemu-aarch64-static --version
expect "qemu 7.2.0-1 version" "version 7.2.0" "$T/qemu-7.2.0-1/qemu-aarch64-static" --version
aarch64-linux-gnu-gcc -static -O2 hello.c -o hello_c_static
expect "qemu-aarch64 static hello" "hello from aarch64 C" qemu-aarch64-static ./hello_c_static
gcc -O2 hello.c -o hello_x86
expect "qemu-x86_64-static hello" "hello from aarch64 C" qemu-x86_64-static ./hello_x86
expect "qemu-x86_64 7.2 hello" "hello from aarch64 C" "$T/qemu-7.2.0-1/qemu-x86_64-static" ./hello_x86

# 2. cross compilers (apt + bootlin), dynamic, run with -L sysroot
aarch64-linux-gnu-gcc -O2 hello.c -o hello_c
aarch64-linux-gnu-g++ -O2 hello.cpp -o hello_cpp
expect "apt gcc hello.c"   "hello from aarch64 C"   qemu-aarch64-static -L $SYS ./hello_c
expect "apt g++ hello.cpp" "hello from aarch64 C++" qemu-aarch64-static -L $SYS ./hello_cpp
"$G-gcc" -O2 hello.c -o bl_hello_c
"$G-g++" -O2 hello.cpp -o bl_hello_cpp
expect "bootlin gcc hello.c"   "hello from aarch64 C"   "$T/qemu-7.2.0-1/qemu-aarch64-static" -L "$BS" ./bl_hello_c
expect "bootlin g++ hello.cpp" "hello from aarch64 C++" "$T/qemu-7.2.0-1/qemu-aarch64-static" -L "$BS" ./bl_hello_cpp

# 3. LLVM 14 on typed-pointer IR + lifted-style link (-no-pie, -Ttext-segment=0x40000000)
expect "clang-14 version" "clang version 14" clang-14 --version
llvm-as-14 typed.ll -o typed.bc && ok "llvm-as-14 typed.ll" || bad "llvm-as-14 typed.ll"
clang-14 --target=aarch64-linux-gnu -Wno-override-module -c typed.ll -o typed.o && ok "clang-14 aarch64 -c typed.ll" || bad "clang-14 -c typed.ll"
clang-14 --target=aarch64-linux-gnu -Wno-override-module -c typed_main.ll -o typed_main.o
aarch64-linux-gnu-gcc -no-pie -Wl,-Ttext-segment=0x40000000 typed.o typed_main.o -o typed_bin
expect "typed IR linked+run (apt)" "f(&g)=42" qemu-aarch64-static -L $SYS ./typed_bin
"$G-gcc" -no-pie -Wl,-Ttext-segment=0x40000000 typed.o typed_main.o -o bl_typed_bin
expect "typed IR linked+run (bootlin)" "f(&g)=42" "$T/qemu-7.2.0-1/qemu-aarch64-static" -L "$BS" ./bl_typed_bin
clang++-14 --target=aarch64-linux-gnu -fuse-ld=lld hello.cpp -o hello_cpp_clang14
expect "clang++-14 cross C++ (lld)" "hello from aarch64 C++" qemu-aarch64-static -L $SYS ./hello_cpp_clang14

# 4. RetDec + mini_lifter
expect "retdec-decompiler --help" "Mandatory arguments" "$T/retdec/bin/retdec-decompiler" --help
expect "retdec-decompiler --version" "v5.0" "$T/retdec/bin/retdec-decompiler" --version
gcc -O1 -fno-pic -fcf-protection=none -c blob.c -o blob.o
objcopy -O binary --only-section=.text blob.o blob.bin
# funclist: name start end (end EXCLUSIVE; an inclusive end splits off a 1-byte function_<end> piece)
nm -S --defined-only blob.o | python3 -I -c '
import sys
for l in sys.stdin:
    a, s, t, n = l.split()
    if t in "Tt":
        a = 0x401000 + int(a, 16); print(n, "%x" % a, "%x" % (a + int(s, 16)))' > blob.funcs
"$T/bin/mini_lifter" blob.bin 0x401000 blob.funcs blob.dec.ll 2> mini_lifter.stderr || bad "mini_lifter rc=$?"
ndef=$(grep -cE '^define i64 @(add3|call_ind|loop_sum)\(' blob.dec.ll || true)
nmark=$(grep -c '^; 0x' blob.dec.ll || true)
[ "$ndef" = 3 ] && ok "mini_lifter: 3/3 functions, $nmark instruction markers" || bad "mini_lifter: $ndef/3 functions"
llvm-as-14 blob.dec.ll -o blob.dec.bc && ok "llvm-as-14 on mini_lifter IR" || bad "llvm-as-14 on mini_lifter IR"
clang-14 --target=aarch64-linux-gnu -Wno-override-module -O0 -c blob.dec.ll -o blob.dec.o && ok "clang-14 aarch64 -O0 on mini_lifter IR" || bad "clang-14 on mini_lifter IR"

# 5. python
python3 -I -c 'import capstone, elftools, lief, unicorn; print("py ok capstone", capstone.__version__, "pyelftools", elftools.__version__, "lief", lief.__version__, "unicorn", unicorn.__version__)' \
  && ok "python imports" || bad "python imports"

echo
[ "$FAIL" = 0 ] && echo "ALL VERIFICATIONS PASSED" || { echo "SOME VERIFICATIONS FAILED"; exit 1; }
