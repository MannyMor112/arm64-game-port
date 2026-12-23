#!/usr/bin/env bash
# build_helpers_bc.sh - instruction helpers as LLVM IR with available_externally linkage -> build/ir/helpers.bc (inlined into the
# -O2 chunks by lift_chunks.py; the strong definitions stay in the runtime).
set -euo pipefail; cd "$(dirname "$0")/.."; export PATH=$PWD/tools/bin:$PWD/tools/llvm14-arm64/bin:$PATH; T=build/ir/helpers; mkdir -p $T
for f in intrinsics_rt intrinsics_df intrinsics_col; do clang-14 --target=aarch64-linux-gnu -O2 -fPIC -std=gnu11 -fno-strict-aliasing -Isrc -S -emit-llvm src/$f.c -o $T/$f.ll & done; wait
llvm-link -S $T/intrinsics_rt.ll $T/intrinsics_df.ll $T/intrinsics_col.ll src/intrinsics.ll -o $T/all.ll
python3 -I scripts/helpers_ae.py $T/all.ll $T/ae.ll
llvm-as $T/ae.ll -o $T/new.bc; mv $T/new.bc build/ir/helpers.bc
