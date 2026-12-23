#!/usr/bin/env bash
# Stage Play build inputs that are too large or generated to commit:
#   - aa_data/src/main/assets/data/...  hardlinked copy of originals/data/.../alien-arena (symlinks resolved)
#   - app/src/main/assets/payload.txt   file manifest + payload id (same format as build_apk.sh)
#   - app/src/main/jniLibs/arm64-v8a/   stripped 16 KB-aligned native libraries
# Safe to re-run. Needs projects/alien-arena/originals and projects/alien-arena/build populated.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
PLAY="$(cd "$HERE/.." && pwd)"
ROOT="$(cd "$PLAY/../.." && pwd)"
DATA="$ROOT/originals/data/usr/share/games/alien-arena"
LIBDIR="${AA_PLAY_LIBDIR:-$ROOT/build/android/play16k/lib}"
PACK_DATA="$PLAY/aa_data/src/main/assets/data"
JNI="$PLAY/app/src/main/jniLibs/arm64-v8a"
LIBS="libalienarena.so libSDL2.so libgl4es.so libc++_shared.so libopenal.so libjpeg.so libfreetype.so libpng16.so libogg.so libvorbis.so libvorbisfile.so"

[ -d "$DATA" ] || { echo "Missing data dir: $DATA" >&2; exit 1; }
mkdir -p "$PLAY/app/src/main/assets" "$JNI"

echo "== staging asset-pack data (hardlinks)"
python3 - "$DATA" "$PACK_DATA" <<'PY'
import os, shutil, sys
src, dst = sys.argv[1], sys.argv[2]
if os.path.exists(dst):
    shutil.rmtree(dst)
os.makedirs(dst)
n = linked = copied = 0
total = 0
for dirpath, dirnames, filenames in os.walk(src, followlinks=True):
    dirnames.sort()
    for fn in sorted(filenames):
        if fn.startswith('.'):
            continue
        p = os.path.join(dirpath, fn)
        rel = os.path.relpath(p, src)
        real = os.path.realpath(p)
        if not os.path.isfile(real):
            continue
        out = os.path.join(dst, rel)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        try:
            os.link(real, out)
            linked += 1
        except OSError:
            shutil.copy2(real, out)
            copied += 1
        n += 1
        total += os.path.getsize(real)
print(f"{n} files, {total/1048576:.1f} MiB ({linked} hardlinked, {copied} copied)")
PY

echo "== generating payload.txt"
python3 - "$DATA" "$PLAY/app/src/main/assets/payload.txt" <<'PY'
import hashlib, os, sys
src, out = sys.argv[1], sys.argv[2]
rows = []
for dirpath, dirnames, filenames in os.walk(src, followlinks=True):
    dirnames.sort()
    for fn in sorted(filenames):
        if fn.startswith('.'):
            continue
        p = os.path.join(dirpath, fn)
        if not os.path.isfile(p):
            continue
        rel = os.path.relpath(p, src).replace(os.sep, '/')
        rows.append((rel, os.path.getsize(p)))
rows.sort(key=lambda r: r[0].encode('utf-8'))
body = ''.join(f"{rel}\t{size}\n" for rel, size in rows)
pid = hashlib.sha256(body.encode('utf-8')).hexdigest()[:16]
with open(out, 'w', encoding='utf-8', newline='') as f:
    f.write(f"payload {pid}\n" + body)
print(f"payload {pid}: {len(rows)} files, {sum(s for _,s in rows)/1048576:.1f} MiB")
PY

echo "== staging stripped native libraries (16 KB aligned)"
rm -rf "$JNI"; mkdir -p "$JNI"
for l in $LIBS; do
    [ -f "$LIBDIR/$l" ] || { echo "Missing $LIBDIR/$l (run scripts/build_16k_libs.sh)" >&2; exit 1; }
    strip -o "$JNI/$l" "$LIBDIR/$l"
done
python3 - "$JNI" <<'PY'
import os, sys
from elftools.elf.elffile import ELFFile
d = sys.argv[1]
bad = False
for f in sorted(os.listdir(d)):
    if not f.endswith('.so'): continue
    p = os.path.join(d, f)
    with open(p, 'rb') as fp:
        e = ELFFile(fp)
        aligns = sorted({seg['p_align'] for seg in e.iter_segments() if seg['p_type'] == 'PT_LOAD'})
        machine = e['e_machine']
    ok = aligns == [0x4000] and machine == 'EM_AARCH64'
    print(f"  {f:24s} {os.path.getsize(p):9d} B  LOAD align={','.join(hex(a) for a in aligns)}  {machine}  {'OK' if ok else 'FAIL'}")
    bad |= not ok
if bad: sys.exit(1)
PY
echo "== JNI gate: every Java native method has an exported symbol for this app's package"
python3 "$ROOT/android/check_jni.py" "$JNI" "$PLAY/app/src/main/java" --allow \
    HIDDeviceManager.HIDDeviceRegisterCallback HIDDeviceManager.HIDDeviceReleaseCallback HIDDeviceManager.HIDDeviceConnected \
    HIDDeviceManager.HIDDeviceOpenPending HIDDeviceManager.HIDDeviceOpenResult HIDDeviceManager.HIDDeviceDisconnected \
    HIDDeviceManager.HIDDeviceInputReport HIDDeviceManager.HIDDeviceFeatureReport
echo "stage_inputs: OK"
