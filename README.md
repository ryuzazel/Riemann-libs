<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/logo-dark.png">
  <img src="assets/logo-light.png" alt="Riemann-libs logo" width="180">
</picture>

# Riemann-libs

**Sell live data that the marketplace itself cannot read, and consume it from the language you already use.**

![Encryption](https://img.shields.io/badge/data-AES--256--GCM-2ea043)
![Key exchange](https://img.shields.io/badge/keys-ML--KEM--768-8957e5)
![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20macOS%20%7C%20Windows-0969da)
![Clients](https://img.shields.io/badge/clients-10%20languages-ff7a45)

</div>

---

## Contents

- [Overview](#overview)
- [How it works](#how-it-works)
- [Seller Kit](#seller-kit)
- [Clients](#clients)
- [Real-time updates](#real-time-updates)
- [Configuration](#configuration)
- [Troubleshooting](#troubleshooting)
- [Security](#security)
- [Project layout](#project-layout)
- [Status and limitations](#status-and-limitations)

---

## Overview

Riemann-libs has two halves.

| Part | Who it is for | What it does |
|---|---|---|
| [`SellerKit/`](SellerKit/) | **Providers**, who sell data | An agent that watches your `data.json`, encrypts it on your machine and uploads it |
| [`clients/`](clients/) | **Buyers**, who consume data | A `fetch` binary and small libraries that return the decrypted JSON |

### Highlights

- **Encrypted before upload.** The marketplace only stores ciphertext.
- **Only changes travel.** With a list of records that have unique ids, the agent sends just the difference.
- **Live feeds.** Buyers can subscribe to changes or follow only the newest record.
- **No crypto in your code.** The libraries run `fetch`, which decrypts locally.

---

## How it works

```mermaid
flowchart LR
    D[data.json] --> A[Seller agent<br/>encrypts]
    A -->|ciphertext| M[(Marketplace)]
    M -->|ciphertext| F[fetch<br/>decrypts]
    F -->|JSON| C[Your code]
```

1. The provider edits `data.json`.
2. The agent encrypts it with **AES-256-GCM** and uploads it.
3. Each buyer receives the decryption key through post-quantum encryption (**ML-KEM-768**).
4. The buyer's `fetch` binary downloads and decrypts the data on the buyer's machine.

---

## Seller Kit

### What is inside

There is one folder per platform: `seller-kit-<os>-<arch>`.

| File | Purpose |
|---|---|
| `agent` / `agent.exe` | Keeps running and uploads your data |
| `data.json` | Your data. The file you edit day to day |
| `Info.md` | Your public product page |
| `config.yml` | Server, seller key and sync settings |
| `README.md` | The kit's own guide |

| System | Folder |
|---|---|
| Linux x86-64 | `seller-kit-linux-amd64` |
| Linux ARM64 | `seller-kit-linux-arm64` |
| macOS Intel | `seller-kit-darwin-amd64` |
| macOS Apple Silicon | `seller-kit-darwin-arm64` |
| Windows x86-64 | `seller-kit-windows-amd64` |

### Quick start

1. Create your store on the marketplace and get your `sk_...` key.
2. Edit `data.json` and `Info.md`.
3. Start the agent:

```bash
export RIEMANN_SELLER_KEY="sk_..."
export RIEMANN_SERVER="https://data.example.com"
./agent data.json
```

Environment variables keep the key out of your shell's process list. You can also use flags:

```bash
./agent -server https://data.example.com -key sk_... /path/to/data.json
```

Or fill in `config.yml` and run `./agent` (or `./agent -dir /path/to/folder`). Stop it with `Ctrl+C`.

### The data file

Use a **list of objects**, each with a unique identifier:

```json
[
  { "id": 1, "product": "Coffee", "price": 2.5 },
  { "id": 2, "product": "Cocoa",  "price": 6.0 }
]
```

| Your file | What happens |
|---|---|
| List with unique ids | Only new, changed and removed records are sent |
| Any other shape | The whole file is uploaded on every change |
| Invalid JSON | The edit is ignored and the last good version stays online |

Append new records **at the end** so that "newest record" subscriptions work as expected.

### config.yml

```yaml
server:
  url: "https://data.example.com"
  seller_key: "sk_YOUR_KEY_HERE"   # never commit a real one

sync:
  interval: "5s"
  data_file: "data.json"
  id_field: "id"
  info_file: "Info.md"
```

| Field | Meaning |
|---|---|
| `server.url` | Marketplace address |
| `server.seller_key` | Your upload key |
| `sync.interval` | How often the file is checked: `500ms`, `10s`, `5m`, `2h`. Minimum `100ms` |
| `sync.data_file` | Name of the data file |
| `sync.id_field` | Field that identifies each record |
| `sync.info_file` | Name of the product page file |

### How uploading works

1. The agent remembers the last version the marketplace confirmed.
2. When `data.json` changes, it computes the difference.
3. It sends the compressed difference with a hash of the expected result.
4. The marketplace applies and checks it. If anything does not match, the whole file is sent again.

### Your product page

`Info.md` is Markdown, shown to **everyone browsing the catalogue**. It is **not encrypted**. Describe the source, update frequency, fields, an example and a contact.

- Limit: 256 KB, UTF-8.
- Raw HTML is shown as text.
- Deleting the file removes the page from the catalogue.

### Keys and access

- `e2e.key` is created on first run. It is your **master secret**.
- If you lose it, the agent creates a new one, re-encrypts and re-issues access.
- Keep the agent **running**: it is what unlocks new buyers.
- When a buyer is revoked or expires, the agent switches to a new data key so they cannot read new data.

---

## Clients

### Install `fetch`

```bash
mkdir -p ~/.local/bin
install -m755 clients/bin/fetch-linux-amd64 ~/.local/bin/fetch

export RIEMANN_KEY="ak_<auth>.<secret>"
export RIEMANN_SERVER="https://data.example.com"
```

Pick the binary for your system, and keep `~/.local/bin` on your `PATH`.

### Languages

| Language | Requirement | Call |
|---|---|---|
| [Python](clients/python/) | 3.8+ | `riemann.fetch()` |
| [JavaScript](clients/js/) | Node.js 16+ | `await fetch()` |
| [Go](clients/go/) | 1.21+ | `riemann.Fetch("")` |
| [Rust](clients/rust/) | edition 2021 | `riemann::fetch_env()?` |
| [Java](clients/java/) | 11+ | `Riemann.fetch()` |
| [Scala](clients/scala/) | 2.13 or 3 | `Riemann.fetch()` |
| [C#](clients/csharp/) | .NET 8+ | `Client.Fetch()` |
| [C](clients/c/) | C99 | `riemann_get("ak_...")` |
| [C++](clients/cpp/) | C++17 | `riemann::fetch("ak_...")` |
| [CnR](clients/cnr/) | CnR interpreter | `riemann("ak_...", server)` |

```python
import json
import riemann  # clients/python on PYTHONPATH

rows = json.loads(riemann.fetch())
print(len(rows), "records")
```

```js
const { fetch } = require("./clients/js");

const rows = JSON.parse(await fetch()); // inside an async function
```

---

## Real-time updates

Subscribe instead of downloading everything again.

```python
import riemann

for ev in riemann.watch():
    if ev["type"] == "change":
        print(ev["upsert"], ev["removed"])
```

| Event | Meaning |
|---|---|
| `ready` | Subscription is active |
| `snapshot` | Full current data, when requested |
| `change` | Records added, changed or removed |
| `reset` | The data was replaced; download it again |

Need only the latest reading?

```python
for ev in riemann.watch(last=True):
    print(ev["record"])
```

Use `since` with the last `version` you handled to resume after a restart. Always close watchers. Updates arrive at roughly the provider's sync interval.

---

## Configuration

| Setting | Environment variable | Default |
|---|---|---|
| Buyer key | `RIEMANN_KEY` | required |
| Server | `RIEMANN_SERVER` | `http://localhost:8080` |
| Path to `fetch` | `RIEMANN_FETCH` | auto-detected |

---

## Troubleshooting

| Problem | What to do |
|---|---|
| `connection refused` | Check that the server is running and the address is right |
| `the server rejected the seller_key` | Check your `sk_...` key |
| `fetch binary ... not found` | Set `RIEMANN_FETCH` to its full path |
| `Exec format error` | Use the binary that matches `uname -sm` |
| `permission denied` | `chmod +x clients/bin/fetch-*` |
| macOS blocks the binary | Verify the checksum, then `xattr -d com.apple.quarantine <file>` |
| The call hangs, then fails | The provider may not have unlocked your key; check that their agent is running |

---

## Security

> [!WARNING]
> Never commit `sk_...` keys, `ak_...` keys or `e2e.key`. If one is published, revoke or rotate it.

- The server receives only the `<auth>` half of a buyer key.
- Libraries pass the key to `fetch` through the environment, not command-line arguments.
- Error messages do not include the key.
- Verify the client binaries before production use:

```bash
cd clients/bin && sha256sum -c SHA256SUMS   # macOS: shasum -a 256 -c SHA256SUMS
```

---

## Project layout

```text
Riemann-libs/
├── SellerKit/
│   └── seller-kit-<os>-<arch>/   agent, config.yml, data.json, Info.md
└── clients/
    ├── bin/                      fetch binaries and SHA256SUMS
    ├── python/ js/ go/ rust/ java/ scala/ csharp/ c/ cpp/ cnr/
    ├── tools/                    vendor-bin.sh, fake-fetch.py
    └── run-offline-tests.sh
```

Run the offline tests (Linux or macOS, Python 3 and the language toolchains):

```bash
cd clients && ./run-offline-tests.sh
```

---

## Status and limitations

- Client libraries were tested on Linux amd64 against a fake `fetch`, **not a real server**. macOS is untested, and the C/C++ Windows code has not been run.
- The CnR examples need the interpreter, whose build requires files not included in this repository.
- A C/C++ watcher must be used from a single thread.

## License

The client package manifests declare **MIT**.