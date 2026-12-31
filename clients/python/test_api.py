#!/usr/bin/env python3
"""Offline test of every function, against tools/fake-fetch.py."""
import os
import time

import riemann

os.environ["RIEMANN_FETCH"] = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "fake-fetch.py")
K = "ak_test.ok"

assert len(riemann.data(K, "s")) == 2
assert riemann.fetch(K, "s").startswith("[")
assert riemann.last(K, "s")["id"] == 2
with riemann.watch(K, "s", snapshot=True) as w:
    assert [w.next(5)["type"] for _ in range(4)] == ["snapshot", "ready", "change", "reset"]
    assert w.next(0.1) is None
with riemann.watch(K, "s", since=41) as w:
    assert w.next(5)["version"] == 41
    seen = []
    w.listen(lambda e: seen.append(e) or len(seen) < 2)
    assert len(seen) == 2
with riemann.watch_last(K, "s") as w:
    time.sleep(0.5)  # a slow consumer
    assert [w.latest(0.2)["id"] for _ in range(2)] == [3, 3]
for key in ("ak_bad.x", "ak_die.x"):
    try:
        with riemann.watch(key, "s") as w:
            w.next(5)
            w.next(5)
        raise SystemExit("expected an error")
    except riemann.RiemannError as e:
        assert "key revoked" in str(e)
print("Python: OK")
