#!/usr/bin/env python3
import os
import riemann

os.environ.setdefault("RIEMANN_FETCH", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "bin", "fetch-linux-amd64"))

KEY = "ak_XXXX.XXXX"
SERVER = "http://localhost:8080"

data = riemann.data(KEY, SERVER)
print("rows:", len(data))

for sabor in ("Pepperoni", "Margherita", "Mussarela"):
    precos = [r["preco"] for r in data if r["sabor"] == sabor]
    if precos:
        print(f"media {sabor}: {sum(precos) / len(precos):.2f}")
