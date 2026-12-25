#!/usr/bin/env bash
# lift the game image and compile the IR chunks two at a time (native clang)
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/ir/exe
python3 scripts/lift_pe.py game/TMNT2.exe --outdir build/ir/exe --chunks 16 --prefix exe_ > build/lift.log
bash scripts/lifted_cc.sh aarch64-linux-gnu build/ir/exe .ll.o "-fPIC" build/ir/exe/c*.ll
echo done; date
