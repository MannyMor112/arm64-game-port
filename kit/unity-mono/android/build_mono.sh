#!/usr/bin/env bash
# build_mono.sh - cross-compile Unity's Mono (libmonobdwgc-2.0, MonoPosixHelper, mono-native) for Android arm64.
# Options follow external/buildscripts/build.pl (--androidarch=aarch64). Source: MONO_SRC (Unity fork, commit 7c55ef8).
set -euo pipefail
cd "$(dirname "$0")/.."; . android/ndk_env.sh
SRC=${MONO_SRC:?set MONO_SRC to a checkout of the Unity Mono fork at the tag of your engine version}; D=$PWD/build/mono-bionic/src; W=$PWD/build/mono-bionic/bin; mkdir -p "$D" "$W" build/logs
if [ ! -f "$D/configure" ]; then
    # corefx-bugfix is needed (System.Native); max-page-size 4096: Boehm scans [__data_start,_end), a 16K layout leaves an unmapped hole on 4K pages
    rsync -a --include='/external/corefx-bugfix' --exclude=.git --exclude='*.o' --exclude='*.lo' --exclude='*.la' --exclude='*.a' --exclude=.libs --exclude='/mcs/class' \
      --exclude='/mcs/packages' --exclude='/external/*-*' --exclude='/external/cecil*' --exclude='/external/api*' --exclude='/external/rx' --exclude='/external/ikvm' \
      --exclude=config.status --exclude=config.log --exclude=autom4te.cache "$SRC/" "$D/"
fi
for t in clang clang++; do printf '#!/bin/sh\nexec %s-14 %s "$@"\n' $t "$TGT $ALD -Wl,--defsym=__data_start=__dso_handle -Qunused-arguments" > "$W/$t"; chmod +x "$W/$t"; done
export CC="$W/clang" CXX="$W/clang++" CPP="$W/clang -E" CXXCPP="$W/clang++ -E" LD=ld.lld AR=llvm-ar RANLIB=llvm-ranlib STRIP=llvm-strip NM=llvm-nm
export CFLAGS="-O2 -DANDROID -DPLATFORM_ANDROID -DLINUX -D__linux__ -DHAVE_USR_INCLUDE_MALLOC_H -D_POSIX_PATH_MAX=256 -DS_IWRITE=S_IWUSR -DHAVE_PTHREAD_MUTEX_TIMEDLOCK -fpic -g1 -ffunction-sections -fdata-sections"
export CXXFLAGS="$CFLAGS" CPPFLAGS="$CFLAGS" LDFLAGS="$ALD -Wl,--no-undefined -Wl,--gc-sections -Wl,-z,max-page-size=4096 -ldl -lm -llog -lc"
cd "$D"
[ -f config.status ] || ./configure --host=aarch64-linux-android --enable-unity-define --enable-boehm --with-sgen=no --with-libgc=included \
    --disable-mcs-build --disable-nls --disable-dtrace --without-mono-aot --disable-executables --disable-parallel-mark --disable-shared-handles \
    --with-sigaltstack=no --with-tls=pthread --disable-visibility-hidden --disable-btls mono_cv_uscore=yes
make -j"${JOBS:-2}" -C external/bdwgc; make -j"${JOBS:-2}" -C mono; make -j"${JOBS:-2}" -C support
