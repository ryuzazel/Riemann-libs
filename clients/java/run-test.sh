#!/bin/sh
# Compiles and runs one test (Java 11+): ./run-test.sh [TestRiemann|TestLast|TestListen|TestApi]
set -e
cd "$(dirname "$0")"
OUT=/tmp/riemann-java; rm -rf "$OUT"; mkdir -p "$OUT"
javac -encoding UTF-8 -d "$OUT" src/riemann/Riemann.java test/*.java
java -cp "$OUT" "${1:-TestRiemann}"
