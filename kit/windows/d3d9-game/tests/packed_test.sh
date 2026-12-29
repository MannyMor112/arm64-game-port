#!/usr/bin/env bash
# packed_test.sh [TARGET..] - src/inline/packed.c against the plain C versions in src/helpers32.c: every operation, both widths, random and
# edge operands, all shift counts. ARM64 runs under qemu-user. Needs the toolchain container.
set -euo pipefail
cd "$(dirname "$0")/.."; d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
ops=$(grep -oE '^(OP|WIDE|SHIFT|UNPCK|PACK|F)\([a-z]+' src/inline/packed.c | sed 's/.*(//' ; grep -oE '\) +(OP|WIDE|SHIFT)\([a-z]+' src/inline/packed.c | sed 's/.*(//'); ops=$(echo "$ops" | sort -u)
{ echo '#include <stdint.h>'; echo '#include <stdio.h>'; echo '#include <string.h>'; echo 'typedef __int128 i128;'
  for o in $ops; do echo "i128 cdi_n_$o(i128, i128, uint32_t); i128 new_$o(i128, i128, uint32_t);"; done
  echo 'static uint64_t s = 88172645463325252ull; static uint64_t rnd(void) { s ^= s << 13; s ^= s >> 7; return s ^= s << 17; }'
  echo 'static i128 val(void) { uint16_t w[8]; static const uint16_t e[] = {0, 1, 0x7f, 0x80, 0xff, 0x100, 0x7fff, 0x8000, 0x8001, 0xffff, 0xff80, 0x8080};'
  echo '  for (int i = 0; i < 8; i++) { uint64_t r = rnd(); w[i] = r & 0x30000 ? (uint16_t)r : e[(r >> 20) % 12]; } i128 v; memcpy(&v, w, 16); return v; }'
  echo 'static int bad; typedef i128 (*fn)(i128, i128, uint32_t);'
  echo 'static void t(const char *nm, fn a, fn b) { int sh = nm[1] == 0x73 && (nm[2] == 0x6c || nm[2] == 0x72); for (uint32_t n = 8; n <= 16; n += 8) for (int i = 0; i < 20000; i++) {'
  echo '  i128 x = val(), y = sh ? (i128)(i & 1 ? (uint64_t)(i / 2 % 70) : rnd()) : val(); if (n == 8) { x = (uint64_t)x; y = (uint64_t)y; }'
  echo '  if (a(x, y, n) != b(x, y, n)) { printf("DIFFERENT %s n=%u\n", nm, n); bad++; break; } } }'
  echo 'int main(void) { int k = 0;'; for o in $ops; do echo "t(\"$o\", cdi_n_$o, new_$o); k++;"; done; echo 'printf("%d operations, %d different\n", k, bad); return bad != 0; }'
} > "$d/t.c"
# the reference part of helpers32.c alone
{ echo '#include <stdint.h>'; echo '#include <string.h>'; echo 'typedef __int128 i128;'; sed -n '/^#define PI_SAT/,/^PI_PACK(packssdw/p' src/helpers32.c; } > "$d/ref.c"
sed 's/cdi_n_##nm/new_##nm/' src/inline/packed.c > "$d/new.c"
for t in ${@:-x86_64-linux-gnu aarch64-linux-gnu}; do
    sed -E 's/__attribute__\(\(always_inline\)\)//' "$d/new.c" > "$d/n.c"
    clang --target=$t -O2 -static -fuse-ld=lld "$d/t.c" "$d/ref.c" "$d/n.c" -o "$d/t_$t"
    case $t in aarch64*) r=qemu-aarch64-static;; *) r=;; esac
    echo "$t: $($r "$d/t_$t")"
done
