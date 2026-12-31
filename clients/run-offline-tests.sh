#!/bin/sh
# Runs every language's API test and the three CnR-like examples against tools/fake-fetch.py.
# No server and no real key needed (python3 runs the fake fetch). Missing toolchains are skipped.
cd "$(dirname "$0")" || exit 1
ROOT=$PWD
export RIEMANN_FETCH="$ROOT/tools/fake-fetch.py" RIEMANN_MAX_EVENTS=3
chmod +x "$RIEMANN_FETCH"
T=$(mktemp -d); FAILED=""

run() { # name, required command, shell script
  if ! command -v "$2" >/dev/null 2>&1; then echo "SKIP  $1 ($2 not found)"; return; fi
  if (cd "$ROOT" && sh -ec "$3") >"$T/log" 2>&1; then echo "OK    $1"
  else echo "FAIL  $1"; tail -20 "$T/log"; FAILED="$FAILED $1"; fi
}

run Python python3 'cd python; for t in api riemann last listen watch; do python3 test_$t.py; done'
run JavaScript node 'cd js; for t in api riemann last listen watch; do node test_$t.js; done'
run Go go 'cd go; go test ./... -count=1'
run Rust cargo 'cd rust; cargo test -q; for t in riemann last listen; do cargo run -q --example test_$t; done'
run Java javac 'cd java; for t in Api Riemann Last Listen; do ./run-test.sh Test$t; done'
run Scala scalac 'cd scala; for t in Api Riemann Last Listen; do ./run-test.sh Test$t; done'
run "C#" dotnet 'cd csharp/Riemann.Tests; for t in api riemann last listen; do dotnet run -- $t; done'
run C gcc "cd c; for t in api riemann last listen; do gcc -o $T/c test_\$t.c riemann.c; $T/c; done"
run C++ g++ "cd cpp; gcc -c riemann.c -o $T/r.o; for t in api riemann last listen; do g++ -std=c++17 test_\$t.cpp $T/r.o -o $T/cpp; $T/cpp; done"

rm -rf "$T"
[ -z "$FAILED" ] || { echo "failed:$FAILED"; exit 1; }
