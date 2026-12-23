# ndk_env.sh - bionic arm64 cross toolchain using preinstalled NDK r27c + clang-14 + lld-14.
_WZROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
A_HOST=${WZ_ANDROID_HOST:-${ANDROID_HOST_DIR:-$HOME/android}}
NDK=${AA_NDK:-$A_HOST/android-ndk-r27c}
SR=$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot
RES=${AA_RESOURCE_DIR:-$A_HOST/clang14-res}
BIONIC_ROOT=${AA_BIONIC_ROOT:-$A_HOST/bionic-root}
LLD_DIR=${AA_LLD_DIR:-$_WZROOT/build/tools}
if [ ! -x "$LLD_DIR/ld.lld" ]; then
  # fallback: any NDK bin directory containing ld.lld (e.g. full NDK install)
  if [ -x "$(${AA_CC:-clang-14} --print-prog-name=ld.lld 2>/dev/null)" ]; then :; fi
  LLD_DIR="$(dirname "$(${AA_CC:-clang-14} --print-prog-name=ld.lld 2>/dev/null || echo ld.lld)")"
fi
API=29
TGT="--target=aarch64-linux-android$API --sysroot=$SR -resource-dir=$RES"
ACC="${AA_CC:-clang-14} $TGT"
ACXX="${AA_CXX:-clang++-14} $TGT"
ALD="-fuse-ld=lld -B$LLD_DIR -rtlib=compiler-rt -unwindlib=none -Wl,-z,max-page-size=16384"
AOUT=${AA_ANDROID_OUT:-$_WZROOT/build/android}
mkdir -p "$AOUT/lib" "$AOUT/obj" "$AOUT/include"
