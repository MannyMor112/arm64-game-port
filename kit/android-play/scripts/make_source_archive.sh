#!/usr/bin/env bash
# Build aa-source-buildN.tar.gz: corresponding source for Play build N (GPL-2.0-or-later).
# Contains this project's sources + Android/Play project + lifted LLVM IR + image blobs,
# third-party source tarballs (exact versions used) and the Debian Alien Arena source package.
# Usage: bash scripts/make_source_archive.sh [output.tar.gz]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
N=$(sed -n 's/^ *versionCode *=* *\([0-9]*\).*/\1/p' android/play/app/build.gradle)
[ -n "$N" ] || { echo "no versionCode in build.gradle" >&2; exit 1; }
OUT="${1:-$ROOT/build/aa-source-build$N.tar.gz}"
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
TOP="$STAGE/alien-arena-recomp-7.71.3-build$N"
mkdir -p "$TOP"/{ir/aa/c00,ir/aa/c01,blobs,third_party,debian-source,play/legal/licenses}

# Project sources (same layout as the public source repository), excluding local/staged files
rsync -a \
  --exclude 'build/' --exclude 'originals/' --exclude 'tools/' --exclude 'ir/' --exclude '.git/' \
  --exclude '__pycache__/' --exclude '*.pyc' --exclude '*.o' \
  --exclude 'android/play/.gradle/' --exclude 'android/play/build/' \
  --exclude 'android/play/app/build/' --exclude 'android/play/aa_data/build/' \
  --exclude 'android/play/keystore/' --exclude 'android/play/keystore.properties' \
  --exclude 'android/play/app/src/main/jniLibs/' \
  --exclude 'android/play/aa_data/src/main/assets/' \
  --exclude 'android/play/app/src/main/assets/payload.txt' \
  --exclude 'android/play/local.properties' \
  README.md COPYING PROJECT_STATE.md DEVLOG.md RETRO.md imports.txt analysis oracle scripts src android "$TOP/"

# Lifted LLVM IR and analysis metadata (not committed: ~100 MB text)
for c in c00 c01; do
  cp -a "build/ir/aa/$c/final.ll" "build/ir/aa/$c/chain.log" "build/ir/aa/$c/funclist.txt" \
        "build/ir/aa/$c/defines.tsv" "build/ir/aa/$c/metrics-O1.json" "$TOP/ir/aa/$c/" 2>/dev/null || true
  for f in globals-needed.txt intrinsics-needed.txt jt-labels.tsv jt-report.json merge-groups.tsv modules.tsv noreturn.txt; do
    [ -f "build/ir/aa/$c/$f" ] && cp "build/ir/aa/$c/$f" "$TOP/ir/aa/$c/" || true
  done
done
cp -a build/ir/aa/chunks.json build/ir/aa/code.bin build/ir/aa/plt-targets.tsv build/ir/aa/noreturn-fns.txt "$TOP/ir/aa/"
cp -a build/run/img_aa.bin "$TOP/blobs/"

# Third-party source tarballs (exact versions, verified by build_16k_libs.sh hashes)
cp -a build/android/play-deps/src/*.tar.gz "$TOP/third_party/"
# Debian Alien Arena engine source package (read-only reference + GPL source)
cp -a build/android/play-deps/debian-source/* "$TOP/debian-source/"

# Legal notices (full texts)
cp -a android/play/legal/licenses/. "$TOP/play/legal/licenses/"
cp -a android/play/legal/LICENSES.md android/play/legal/PRIVACY_POLICY.md "$TOP/play/legal/"

# Checksums of everything except the SHA256SUMS file itself
( cd "$TOP" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS )
tar -C "$STAGE" -czf "$OUT" "$(basename "$TOP")"
echo "wrote $OUT ($(du -h "$OUT" | cut -f1), $(sha256sum "$OUT" | cut -d' ' -f1))"
