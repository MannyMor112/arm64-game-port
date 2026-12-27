#!/usr/bin/env bash
# runs the real GogData.java against a fake GOG that expires links, cuts, damages and has a dead server. A few seconds.
set -euo pipefail
cd "$(dirname "$0")"; T=$(mktemp -d); trap 'kill $S 2>/dev/null || true; rm -rf "$T"' EXIT; mkdir -p "$T/src/sub dir" "$T/store"
python3 - "$T" <<'P'
import hashlib, random, sys, zlib
T = sys.argv[1]; r = random.Random(2); m = lambda b: hashlib.md5(b).hexdigest(); L = ["title Test", "product 1"]
def chunks(b, n=100000):
    for i in range(0, len(b), n):
        c = b[i:i + n]; z = zlib.compress(c); open(f"{T}/store/{m(z)}", "wb").write(z); L.append(f"+ {len(z)} {len(c)} {m(z)} {m(c)}")
small = {f"sub dir/s{i}.cfg": r.randbytes(r.randrange(0, 3000)) for i in range(20)}; box = b"".join(small.values())
L.append(f"box {len(box)} .box0"); chunks(box, 20000)
for n, b in {"big.pak": bytes(r.randrange(64) for _ in range(950000)), "sub dir/x y.bin": r.randbytes(300000), "empty.txt": b""}.items(): L.append(f"file {len(b)} {n}"); chunks(b); open(f"{T}/src/{n}", "wb").write(b)
at = 0
for n, b in small.items(): L.append(f"in .box0 {at} {len(b)} {n}"); at += len(b); open(f"{T}/src/{n}", "wb").write(b)
L.append("keep sub dir/s3.cfg")
open(T + "/gogdata.txt", "w").write("\n".join(L) + "\n")
P
PORT=$((20000 + RANDOM % 20000)); python3 gog_server.py $PORT "$T/store" & S=$!
for i in $(seq 50); do curl -s "http://127.0.0.1:$PORT/stats" >/dev/null && break; sleep .1; done
javac -d "$T/c" ../java/org/recomp/data/{Source,GogData}.java GogTest.java
java -cp "$T/c" GogTest "$T/gogdata.txt" "$T/out" "http://127.0.0.1:$PORT"
curl -s "http://127.0.0.1:$PORT/stats" | grep -q '"leak": 0' && echo "ok   account token never sent to the file servers"
diff -r "$T/src" "$T/out" && echo "ok   files are identical, nothing left over"
