#!/usr/bin/env bash
# runs the real GameData.java against a server that cuts, refuses, damages and redirects. A few seconds.
set -euo pipefail
cd "$(dirname "$0")"; T=$(mktemp -d); trap 'kill $S 2>/dev/null || true; rm -rf "$T"' EXIT
mkdir -p "$T/src/sub"
python3 - "$T/src" <<'P'
import os, sys, random
r = random.Random(1); d = sys.argv[1]
open(d + '/packed.dat', 'wb').write(bytes(r.randrange(64) for _ in range(900000)))
open(d + '/random.bin', 'wb').write(r.randbytes(400000)); open(d + '/sub/with space.txt', 'w').write('hello ' * 5000); open(d + '/empty.txt', 'w')
P
(cd "$T/src" && python3 -c "
import zipfile
z = zipfile.ZipFile('../g.zip', 'w')
z.write('packed.dat', compress_type=8); z.write('random.bin', compress_type=0); z.write('sub/with space.txt', compress_type=8); z.write('empty.txt')")
PORT=$((20000 + RANDOM % 20000))
python3 ../make_manifest.py "$T/g.zip" "http://127.0.0.1:$PORT/asset" "Test game" --github me/repo > "$T/gamedata.txt"
python3 server.py $PORT "$T/g.zip" & S=$!
for i in $(seq 50); do curl -s "http://127.0.0.1:$PORT/stats" >/dev/null && break; sleep .1; done
javac -d "$T/c" ../java/org/recomp/data/{Source,GameData}.java Test.java
java -cp "$T/c" Test "$T/gamedata.txt" "$T/out"
curl -s "http://127.0.0.1:$PORT/stats" | grep -q "'leak': 0" && echo "ok   token never sent to the second host"
diff -r "$T/src" "$T/out" && echo "ok   files are identical"
