#!/usr/bin/env bash
# run.sh [col_touch.c] - gesture recognition statistics (one second, no game). Headers: ../src after copying the overlay into a project, or kit/src here.
cd "$(dirname "$0")/../.."; f=$(realpath "${1:-src/col_touch.c}"); mkdir -p build/tests/gen; K=../src; [ -f src/df_rt.h ] && K=src; [ -f src/gen/link_gen.h ] || : > build/tests/gen/link_gen.h
gcc -O2 -w -Isrc -I$K -Ibuild/tests -I$K/x11inc -DTOUCH_C="\"$f\"" tests/touch/gestures.c -o build/tests/gestures -lm -lpthread && build/tests/gestures
