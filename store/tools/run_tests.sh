#!/usr/bin/env bash
# All tests of the store, in groups that run at the same time.
#   run_tests.sh [CATALOG]     CATALOG: docs/store/v1/catalog.json of the site, for the tests that read and draw the real one
# STORE_X86_JAVA: home of an x86-64 JDK 21. Robolectric has no graphics and no SQLite for linux/aarch64, so on an ARM64 host the
# app and screen tests run with it through qemu (QEMU_LD_PREFIX = an x86-64 root). Without it they are skipped, and this script says so.
# One test: java -cp "$(cat app/build/test-classpath.txt)" io.github.mannymor112.store.RunKt CLASS METHOD
set -uo pipefail
cd "$(dirname "$0")/.."
CATALOG=${1:+$(realpath "$1")}
OUT=$PWD/app/build/test-logs; mkdir -p "$OUT"
./gradlew --console=plain -q :app:testClasspath > "$OUT/build.log" 2>&1 || { cat "$OUT/build.log"; exit 1; }
P=io.github.mannymor112.store
CP=$(cat app/build/test-classpath.txt)
COMMON=(-Xmx1200m -XX:+UseSerialGC -Xshare:auto "-Dstore.shots=$PWD/app/build/screens" ${CATALOG:+"-Dstore.catalog=$CATALOG"}
        --add-opens=java.base/java.lang=ALL-UNNAMED --add-opens=java.base/java.util=ALL-UNNAMED)
cd app
pids=(); names=()
start() { local n=$1; shift; "$@" > "$OUT/$n.log" 2>&1 & pids+=($!); names+=("$n"); }
start tool python3 ../tools/test_store.py
start logic java "${COMMON[@]}" -cp "$CP" org.junit.runner.JUnitCore $P.CatalogTest $P.StateTest $P.DownloaderTest
JAVA=java
if [ "$(uname -m)" = aarch64 ]; then JAVA=${STORE_X86_JAVA:+$STORE_X86_JAVA/bin/java}; fi
if [ -n "$JAVA" ]; then
    start app "$JAVA" "${COMMON[@]}" -XX:TieredStopAtLevel=1 -cp "$CP" org.junit.runner.JUnitCore $P.AppTest
    start screens "$JAVA" "${COMMON[@]}" -XX:TieredStopAtLevel=1 -cp "$CP" org.junit.runner.JUnitCore $P.ScreensTest
else echo "app, screens: SKIPPED (set STORE_X86_JAVA)"; fi
bad=0
for i in "${!pids[@]}"; do
    if wait "${pids[$i]}"; then echo "${names[$i]}: $(grep -hE '^(OK|Ran)' "$OUT/${names[$i]}.log" | tail -1)"
    else bad=1; echo "${names[$i]}: FAILED ($OUT/${names[$i]}.log)"; grep -vE '^\s+at (org.junit|org.robolectric|android|java|jdk|kotlin)' "$OUT/${names[$i]}.log" | grep -vE '^(System|java.lang.Throwable: Expl)' | cut -c1-250 | tail -50; fi
done
exit $bad
