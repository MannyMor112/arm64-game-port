#!/bin/sh
# Builds the shader converter library and the offline GLES link checker (needs git, cmake, g++, Mesa EGL + GLESv2).
set -e; cd "$(dirname "$0")"
if [ ! -d HLSLcc ]; then
  git clone -q https://github.com/Unity-Technologies/HLSLcc.git
  git -C HLSLcc checkout -q 3ea1fcd6bd0ac445bc078de0bf32f0950188577b   # the commit the patch was made for
  git -C HLSLcc apply "$PWD/hlslcc.patch"
fi
[ -f HLSLcc/build/Makefile ] || cmake -S HLSLcc -B HLSLcc/build -DCMAKE_BUILD_TYPE=Release
make -C HLSLcc/build -j2
g++ -O2 -fPIC -shared -IHLSLcc/include unity_gles.cpp -o new.so -LHLSLcc/build -lhlslcc -Wl,-rpath,'$ORIGIN/HLSLcc/build'
mv new.so libunity_gles.so
gcc -O2 -fPIC -shared link_gles3.c -o liblink_gles3.so -lEGL -lGLESv2
