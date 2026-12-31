#!/bin/sh
# Requires scalac (Scala 3 or 2.13) and java. Run: ./run-test.sh [TestRiemann|TestLast|TestListen|TestApi]
set -e
cd "$(dirname "$0")"
OUT=/tmp/riemann-scala; rm -rf "$OUT"; mkdir -p "$OUT"
scalac -d "$OUT" src/main/scala/Riemann.scala test/*.scala
scala -cp "$OUT" "${1:-TestRiemann}"
