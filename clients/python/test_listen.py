#!/usr/bin/env python3
"""Same as watch_example.cnr. RIEMANN_MAX_EVENTS=N stops after N events."""
import os

import riemann

KEY = "ak_XXXX.XXXX"
SERVER = "http://localhost:8080"

left = int(os.environ.get("RIEMANN_MAX_EVENTS", "0"))


def show(label, r):
    print(f"  {label} id={r.get('id')}  {r.get('product')}  price={r.get('price')}")


def on_event(ev):
    global left
    if ev["type"] == "change":
        print(f"version {ev['version']}: {len(ev['upsert'])} new/changed, {len(ev['removed'])} removed")
        for r in ev["upsert"]:
            show("NEW/CHANGED ", r)
        for r in ev["removed"]:
            show("REMOVED     ", r)
    if ev["type"] == "reset":
        print("the data was replaced as a whole: download again if you need it")
    if left:
        left -= 1
        return left > 0  # False stops listening
    return True


with riemann.watch(KEY, SERVER) as w:
    print("subscribed, waiting for changes...", flush=True)
    w.listen(on_event)
