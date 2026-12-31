#!/usr/bin/env python3
"""Same as last_example.cnr: only the newest record."""
import riemann

KEY = "ak_XXXX.XXXX"
SERVER = "http://localhost:8080"

now = riemann.last(KEY, SERVER)
print(f"newest right now: id={now.get('id')}  {now.get('product')}  price={now.get('price')}")
