#!/usr/bin/env python3
"""Offline tests for riemann.watch(): a fake `fetch` stands in for the real binary.

Run (inside python/):  python3 test_watch.py
"""
import json
import os
import stat
import sys
import tempfile
import time
import unittest

import riemann

FAKE = r'''#!/usr/bin/env python3
import json, os, sys
args = sys.argv[1:]
mode = os.environ.get("FAKE_MODE", "ok")
open(os.environ["FAKE_LOG"], "w").write(json.dumps({"argv": args, "has_key": "RIEMANN_KEY" in os.environ}))
def out(o): sys.stdout.write(json.dumps(o, separators=(",", ":")) + "\n"); sys.stdout.flush()
if mode == "fail":
    sys.stderr.write("key fingerprint: abcd\nerror: HTTP 403: key revoked\n"); sys.exit(1)
if mode == "silent":
    sys.stdin.read(); sys.exit(0)
if "-snapshot" in args: out({"type": "snapshot", "version": 5, "data": [{"id": 1}]})
out({"type": "ready", "version": 5})
if mode == "die_later":
    out({"type": "change", "version": 6, "upsert": [{"id": 2}]})
    sys.stderr.write("error: HTTP 403: key revoked\n"); sys.exit(1)
out({"type": "change", "version": 6, "upsert": [{"id": 2, "name": "novo"}], "removed": [{"id": 1}]})
sys.stdin.read()  # stays alive until the parent closes our stdin (-exit-on-stdin-eof)
open(os.environ["FAKE_LOG"] + ".exited", "w").write("1")
'''


class WatchTests(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.bin = os.path.join(self.d, "fake-fetch")
        with open(self.bin, "w") as f:
            f.write(FAKE)
        os.chmod(self.bin, os.stat(self.bin).st_mode | stat.S_IXUSR)
        self.log = os.path.join(self.d, "log.json")
        os.environ.update(RIEMANN_FETCH=self.bin, FAKE_LOG=self.log, FAKE_MODE="ok")

    def argv(self):
        with open(self.log) as f:
            return json.load(f)

    def test_events_in_order_and_key_not_in_argv(self):
        with riemann.watch("ak_a.b", "http://srv") as w:
            self.assertEqual(w.next(5), {"type": "ready", "version": 5})
            ev = w.next(5)
            self.assertEqual(ev["upsert"], [{"id": 2, "name": "novo"}])
            self.assertEqual(ev["removed"], [{"id": 1}])
            self.assertIsNone(w.next(0.2))  # nothing new: timeout gives None
        a = self.argv()
        self.assertEqual(a["argv"][:4], ["-watch", "-server", "http://srv", "-exit-on-stdin-eof"])
        self.assertTrue(a["has_key"])
        self.assertNotIn("ak_a.b", " ".join(a["argv"]))

    def test_snapshot_comes_before_ready_and_is_not_lost(self):
        with riemann.watch("ak_a.b", snapshot=True) as w:
            self.assertEqual([w.next(5)["type"] for _ in range(3)], ["snapshot", "ready", "change"])
        self.assertIn("-snapshot", self.argv()["argv"])

    def test_since_is_passed(self):
        with riemann.watch("ak_a.b", since=41):
            pass
        a = self.argv()["argv"]
        self.assertEqual(a[a.index("-since") + 1], "41")

    def test_last_is_passed_and_refuses_conflicts(self):
        with riemann.watch("ak_a.b", last=True):
            pass
        self.assertIn("-last", self.argv()["argv"])
        with self.assertRaises(riemann.RiemannError):
            riemann.watch("ak_a.b", last=True, snapshot=True)
        with self.assertRaises(riemann.RiemannError):
            riemann.watch("ak_a.b", last=True, since=3)

    def test_for_loop_ends_after_close(self):
        w = riemann.watch("ak_a.b")
        seen = []
        for ev in w:
            seen.append(ev["type"])
            if ev["type"] == "change":
                w.close()
        self.assertEqual(seen, ["ready", "change"])

    def test_close_stops_the_child_and_is_idempotent(self):
        w = riemann.watch("ak_a.b")
        w.close()
        w.close()
        self.assertEqual(w._p.poll(), 0)
        self.assertTrue(os.path.exists(self.log + ".exited"))

    def test_startup_failure_raises_with_the_real_message(self):
        os.environ["FAKE_MODE"] = "fail"
        with self.assertRaises(riemann.RiemannError) as c:
            riemann.watch("ak_a.b")
        self.assertIn("HTTP 403: key revoked", str(c.exception))
        self.assertNotIn("fingerprint", str(c.exception))

    def test_startup_timeout(self):
        os.environ["FAKE_MODE"] = "silent"
        t = time.time()
        with self.assertRaises(riemann.RiemannError) as c:
            riemann.watch("ak_a.b", timeout=0.5)
        self.assertIn("timed out", str(c.exception))
        self.assertLess(time.time() - t, 5)

    def test_watcher_that_dies_later_raises_on_next(self):
        os.environ["FAKE_MODE"] = "die_later"
        w = riemann.watch("ak_a.b")
        self.assertEqual(w.next(5)["type"], "ready")
        self.assertEqual(w.next(5)["type"], "change")
        with self.assertRaises(riemann.RiemannError) as c:
            w.next(5)
        self.assertIn("key revoked", str(c.exception))
        w.close()

    def test_argument_errors(self):
        os.environ.pop("RIEMANN_KEY", None)
        with self.assertRaises(riemann.RiemannError):
            riemann.watch()
        with self.assertRaises(riemann.RiemannError):
            riemann.watch("ak_a.b", snapshot=True, since=3)


if __name__ == "__main__":
    unittest.main(verbosity=2)
