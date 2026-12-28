# ndk_env.sh - Android NDK r27c sysroot with the computer's own clang. ANDROID_HOST_DIR holds android-ndk-r27c/, sdk/ and SDL2-2.30.9/.
A_HOST=${ANDROID_HOST_DIR:-$HOME/android}; [ -d "$A_HOST" ] || A_HOST=${WZ_ANDROID_HOST:-/var/oled/df-build/android}
NDK=$A_HOST/android-ndk-r27c; SR=$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot
RES=$(ls -d "$NDK"/toolchains/llvm/prebuilt/linux-x86_64/lib/clang/* | head -1); BIONIC_ROOT=${BIONIC_ROOT:-$A_HOST/bionic-root}
API=29; LDBFD=${LDBFD:-$(command -v aarch64-linux-gnu-ld.bfd || command -v ld.bfd)}; SDLROOT=${SDLROOT:-$A_HOST/sdl2-arm64}
