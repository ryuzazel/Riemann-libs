#!/usr/bin/env python3
"""Fake `fetch` for offline tests: same flags and output shapes as the real binary, fixed data.

Use it with:  export RIEMANN_FETCH=/path/to/clients/tools/fake-fetch.py
Special keys:  containing "bad" -> fails at once; containing "die" -> fails after subscribing.
"""
import json, os, sys

args = sys.argv[1:]
key = os.environ.get("RIEMANN_KEY", "")

ROWS = [
    {"id": 1, "product": "Cocoa", "price": 10.5, "Cocoa_price": 10, "Coffee_price": 20},
    {"id": 2, "product": "Café \"A\"\n☕", "price": 12, "Cocoa_price": 30, "Coffee_price": 40},
]


def line(o):
    return json.dumps(o, separators=(",", ":")) + "\n"


def emit(*events):
    sys.stdout.write("".join(line(e) for e in events))  # one write: they arrive together
    sys.stdout.flush()


def die(msg):
    sys.stderr.write("key fingerprint: fake\nerror: " + msg + "\n")
    sys.exit(1)


if any("ak_" in a for a in args):
    die("the key must never be passed in argv")
if not key:
    die("no key")
if "bad" in key:
    die("HTTP 403: key revoked")

if "-watch" not in args:
    sys.stdout.write(json.dumps(ROWS[-1] if "-last" in args else ROWS))
    sys.exit(0)

since = int(args[args.index("-since") + 1]) if "-since" in args else None
version = 5 if since is None else since
if "-last" in args:
    emit({"type": "ready", "version": version},
         *[{"type": "last", "version": version + i, "record": {"id": i, "product": "Cocoa", "price": 100 + i}}
           for i in (1, 2, 3)])
else:
    if "-snapshot" in args:
        emit({"type": "snapshot", "version": version, "data": ROWS})
    emit({"type": "ready", "version": version})
    if "die" in key:
        die("HTTP 403: key revoked")
    emit({"type": "change", "version": version + 1, "upsert": [ROWS[1]], "removed": [ROWS[0]], "removed_unknown": 0},
         {"type": "reset", "version": version + 2})
sys.stdin.read()  # -exit-on-stdin-eof
