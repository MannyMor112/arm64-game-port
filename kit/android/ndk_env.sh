# ndk_env.sh - bionic arm64 cross toolchain using preinstalled NDK r27c + clang-14 + lld-14.
_WZROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
A_HOST=${WZ_ANDROID_HOST:-${ANDROID_HOST_DIR:-$HOME/android}}
NDK=$A_HOST/android-ndk-r27c
SR=$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot
RES=$A_HOST/clang14-res
BIONIC_ROOT=$A_HOST/bionic-root
API=29
TGT="--target=aarch64-linux-android$API --sysroot=$SR -resource-dir=$RES"
ACC="clang-14 $TGT"
ACXX="clang++-14 $TGT"
ALD="-fuse-ld=lld -B$_WZROOT/build/tools -rtlib=compiler-rt -unwindlib=none"
AOUT=$_WZROOT/build/android
mkdir -p "$AOUT/lib" "$AOUT/obj" "$AOUT/include"
