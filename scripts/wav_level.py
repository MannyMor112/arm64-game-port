#!/usr/bin/env python3
"""wav_level.py FILE.wav [--min-loud N] [--threshold DBFS] - loudness per second of a WAV recording (sound-path gate).

Reads the sample format from the WAV header instead of assuming it: PCM int16/int24/int32 and IEEE float32/float64,
plain or WAVE_FORMAT_EXTENSIBLE. (Run 4 lesson T20: openal-soft's wave writer produced float32 and an int16 parser
turned music into constant "noise".) Prints dBFS per second; PASS when at least --min-loud seconds (default 5) are
above --threshold dBFS (default -50). Exit 1 on FAIL or an unreadable file.
Typical use: openal-soft `drivers=wave` (alsoft.conf [wave] file=out.wav) or SDL's `SDL_AUDIODRIVER=disk`.
"""
import math, struct, sys


def read_wav(path):
    raw = open(path, "rb").read()
    if raw[:4] != b"RIFF" or raw[8:12] != b"WAVE":
        raise SystemExit(f"FAIL: {path} is not a RIFF/WAVE file")
    pos, fmt, data = 12, None, None
    while pos + 8 <= len(raw):
        cid, size = raw[pos:pos + 4], struct.unpack("<I", raw[pos + 4:pos + 8])[0]
        body = raw[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt = body
        elif cid == b"data":
            data = body if size != 0xFFFFFFFF and size else raw[pos + 8:]   # streaming writers leave size 0/-1
        pos += 8 + size + (size & 1)
        if size in (0, 0xFFFFFFFF):
            break
    if fmt is None or data is None:
        raise SystemExit(f"FAIL: {path}: missing fmt or data chunk")
    tag, ch, rate, _, _, bits = struct.unpack("<HHIIHH", fmt[:16])
    if tag == 0xFFFE and len(fmt) >= 26:          # EXTENSIBLE: real format in the first 2 bytes of the GUID
        tag = struct.unpack("<H", fmt[24:26])[0]
    return tag, ch, rate, bits, data


def samples(tag, bits, data):
    if tag == 3 and bits == 32:
        n = len(data) // 4; return struct.unpack("<%df" % n, data[:n * 4]), 1.0
    if tag == 3 and bits == 64:
        n = len(data) // 8; return struct.unpack("<%dd" % n, data[:n * 8]), 1.0
    if tag == 1 and bits == 16:
        n = len(data) // 2; return struct.unpack("<%dh" % n, data[:n * 2]), 32768.0
    if tag == 1 and bits == 32:
        n = len(data) // 4; return struct.unpack("<%di" % n, data[:n * 4]), 2147483648.0
    if tag == 1 and bits == 24:
        out = [int.from_bytes(data[i:i + 3], "little", signed=True) for i in range(0, len(data) - 2, 3)]
        return out, 8388608.0
    if tag == 1 and bits == 8:
        return [b - 128 for b in data], 128.0
    raise SystemExit(f"FAIL: unsupported WAV format tag={tag} bits={bits}")


def main():
    a = sys.argv[1:]
    if not a:
        raise SystemExit(__doc__)
    path, min_loud, thr = a[0], 5, -50.0
    if "--min-loud" in a: min_loud = int(a[a.index("--min-loud") + 1])
    if "--threshold" in a: thr = float(a[a.index("--threshold") + 1])
    tag, ch, rate, bits, data = read_wav(path)
    s, full = samples(tag, bits, data)
    per = rate * ch
    db = []
    for k in range(0, len(s), per):
        w = s[k:k + per]
        rms = math.sqrt(sum(float(x) * x for x in w) / max(1, len(w))) / full
        db.append(20 * math.log10(rms) if rms > 0 else -120.0)
    loud = sum(1 for d in db if d > thr)
    kind = {1: "int", 3: "float"}.get(tag, str(tag))
    print(f"wav: {kind}{bits} {ch} ch {rate} Hz, {len(s) / max(1, per):.1f} s, {loud} s above {thr} dBFS, "
          f"peak {max(db) if db else -120:.1f} dBFS")
    print("dBFS/s:", " ".join(f"{d:.0f}" for d in db))
    if loud < min_loud:
        raise SystemExit("FAIL: audio is (nearly) silent")
    print("PASS wav_level")


if __name__ == "__main__":
    main()
