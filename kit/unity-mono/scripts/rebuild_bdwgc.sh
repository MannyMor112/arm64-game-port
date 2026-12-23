#!/usr/bin/env bash
# rebuild_bdwgc.sh linux|bionic - reconfigure Boehm GC inside the configured Unity Mono tree with the options Unity's own
# build.pl uses, then relink Mono. Without them (thread-local alloc on) every exiting managed thread is unregistered twice
# (Mono's detach + Boehm's pthread_create wrapper) and the second pass walks destroyed free lists -> SIGSEGV.
set -euo pipefail; cd "$(dirname "$0")/.."; P=$PWD
case $1 in linux) D=${MONO_SRC:?set MONO_SRC to a checkout of the Unity Mono fork at the tag of your engine version};; bionic) . android/ndk_env.sh; cd "$P"; D=$P/build/mono-bionic/src;; *) exit 2;; esac
cd "$D/external/bdwgc"
eval "set -- $(./config.status --config)"
A=(); for a; do case $a in --enable-parallel-mark|--disable-parallel-mark|*thread-local-alloc*|*no-threads-discovery*|*ignore-dynamic*|*dont-register-main*) ;; *) A+=("$a");; esac; done
./configure "${A[@]}" --disable-parallel-mark --enable-thread-local-alloc=no --enable-no-threads-discovery=yes --enable-ignore-dynamic-loading=yes --enable-dont-register-main-static-data=yes
command grep "THREAD_LOCAL\|PARALLEL\|DISCOVERY\|IGNORE_DYN\|DONT_REG" include/config.h
make clean >/dev/null; make -j2
cd "$D/mono"; find . -name "libmono*boehm*.la" -o -name "libmonobdwgc*.la" | xargs rm -fv; rm -f mini/.libs/libmono*boehm* mini/.libs/libmonobdwgc*
make -j2 -C mini  # not the unit tests (need sgen)
find "$D/mono/mini/.libs" -name "*.so" -exec ls -la {} \;
