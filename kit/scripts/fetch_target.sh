#!/usr/bin/env bash
# Acquire and verify Warzone 2100 4.3.3-3 (Debian bookworm amd64) + matching bookworm libstdc++6/libgcc-s1.
# Idempotent and resumable. Never compiles Warzone 2100 source (AGENTS.md rule 1).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEBS="$ROOT/originals/debs"
EXT="$ROOT/originals/extracted"
DBG="$ROOT/originals/dbgsym"
X86LIBS="$ROOT/originals/x86libs"
BUILD="$ROOT/build"

mkdir -p "$DEBS" "$EXT" "$DBG" "$X86LIBS" "$BUILD"

BASE_DEB="https://deb.debian.org/debian/pool/main/w/warzone2100"
BASE_DBG="https://deb.debian.org/debian-debug/pool/main/w/warzone2100"
PKG_IDX_URL="https://deb.debian.org/debian/dists/bookworm/main/binary-amd64/Packages.xz"

dl() {
  local url="$1"
  local dst="$2"
  echo "[fetch] $url -> $dst"
  if [[ -s "$dst" ]]; then
    curl -fSL -C - -o "$dst" "$url" || curl -fSL -o "$dst" "$url"
  else
    curl -fSL -C - -o "$dst.part" "$url" && mv "$dst.part" "$dst"
  fi
}

extract_deb() {
  local deb="$1"
  local dst="$2"
  local data_member
  data_member="$(ar t "$deb" | grep -E '^data\.tar\.' | head -n1)"
  if [[ -z "$data_member" ]]; then
    echo "ERROR: no data.tar.* in $deb" >&2
    exit 1
  fi
  echo "[extract] $deb ($data_member) -> $dst"
  case "$data_member" in
    data.tar.xz)  ar p "$deb" "$data_member" | tar -xJf - -C "$dst" ;;
    data.tar.zst) ar p "$deb" "$data_member" | zstd -dc | tar -xf - -C "$dst" ;;
    data.tar.gz)  ar p "$deb" "$data_member" | tar -xzf - -C "$dst" ;;
    data.tar.bz2) ar p "$deb" "$data_member" | tar -xjf - -C "$dst" ;;
    data.tar)     ar p "$deb" "$data_member" | tar -xf - -C "$dst" ;;
    *) echo "ERROR: unknown archive $data_member" >&2; exit 1 ;;
  esac
}

# 1. Target Warzone 2100 packages
dl "$BASE_DEB/warzone2100_4.3.3-3_amd64.deb" "$DEBS/warzone2100_4.3.3-3_amd64.deb"
dl "$BASE_DEB/warzone2100-data_4.3.3-3_all.deb" "$DEBS/warzone2100-data_4.3.3-3_all.deb"
dl "$BASE_DEB/warzone2100-music_4.3.3-3_all.deb" "$DEBS/warzone2100-music_4.3.3-3_all.deb"
dl "$BASE_DBG/warzone2100-dbgsym_4.3.3-3_amd64.deb" "$DEBS/warzone2100-dbgsym_4.3.3-3_amd64.deb"

# 2. Debian bookworm Packages.xz index (needed for exact libstdc++6, libgcc-s1, and x86-root deps)
dl "$PKG_IDX_URL" "$BUILD/debian-bookworm-Packages.xz"

# 3. Extract target packages (skip if already extracted with sentinel)
if [[ ! -f "$EXT/.stamp_wz_4.3.3-3" ]]; then
  extract_deb "$DEBS/warzone2100_4.3.3-3_amd64.deb" "$EXT"
  extract_deb "$DEBS/warzone2100-data_4.3.3-3_all.deb" "$EXT"
  extract_deb "$DEBS/warzone2100-music_4.3.3-3_all.deb" "$EXT"
  touch "$EXT/.stamp_wz_4.3.3-3"
fi
if [[ ! -f "$DBG/.stamp_dbgsym_4.3.3-3" ]]; then
  extract_deb "$DEBS/warzone2100-dbgsym_4.3.3-3_amd64.deb" "$DBG"
  touch "$DBG/.stamp_dbgsym_4.3.3-3"
fi

# 4. Find & fetch exact Debian bookworm libstdc++6 and libgcc-s1
python3 - "$BUILD/debian-bookworm-Packages.xz" "$DEBS" <<'PY'
import lzma, sys, urllib.request, os

pkg_xz, debs_dir = sys.argv[1], sys.argv[2]
want = {"libstdc++6", "libgcc-s1"}
found = {}
cur = {}
with lzma.open(pkg_xz, "rt", encoding="utf-8", errors="replace") as f:
    for line in f:
        line = line.rstrip("\n")
        if not line:
            pkg = cur.get("Package")
            if pkg in want:
                found[pkg] = cur
            cur = {}
            continue
        if not line.startswith(" ") and ":" in line:
            k, v = line.split(":", 1)
            cur[k.strip()] = v.strip()
    if cur.get("Package") in want:
        found[cur["Package"]] = cur

for pkg in sorted(want):
    info = found[pkg]
    fn = info["Filename"]
    url = "https://deb.debian.org/debian/" + fn
    dst = os.path.join(debs_dir, os.path.basename(fn))
    print(f"[bookworm] {pkg} version={info['Version']} sha256={info['SHA256']} url={url}")
    if not os.path.exists(dst) or os.path.getsize(dst) != int(info["Size"]):
        urllib.request.urlretrieve(url, dst)
PY

if [[ ! -f "$X86LIBS/.stamp_x86libs" ]]; then
  TMPX="$(mktemp -d)"
  trap 'rm -rf "$TMPX"' EXIT
  for deb in "$DEBS"/libstdc++6_*.deb "$DEBS"/libgcc-s1_*.deb; do
    extract_deb "$deb" "$TMPX"
  done
  cp -L "$TMPX"/usr/lib/x86_64-linux-gnu/libstdc++.so.6 "$X86LIBS/libstdc++.so.6"
  if [[ -f "$TMPX/lib/x86_64-linux-gnu/libgcc_s.so.1" ]]; then
    cp -L "$TMPX/lib/x86_64-linux-gnu/libgcc_s.so.1" "$X86LIBS/libgcc_s.so.1"
  else
    cp -L "$TMPX/usr/lib/x86_64-linux-gnu/libgcc_s.so.1" "$X86LIBS/libgcc_s.so.1"
  fi
  touch "$X86LIBS/.stamp_x86libs"
fi

echo "=== SHA256 INVENTORY ==="
sha256sum "$DEBS"/*.deb "$EXT/usr/games/warzone2100" "$X86LIBS/libstdc++.so.6" "$X86LIBS/libgcc_s.so.1"
echo "=== FILE SIZES ==="
ls -lh "$DEBS"/*.deb "$EXT/usr/games/warzone2100" "$X86LIBS/libstdc++.so.6" "$X86LIBS/libgcc_s.so.1"
