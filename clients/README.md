# Riemann clients

Tiny client libraries for **Python, JavaScript, Go, Rust, Java, Scala, C#, C and C++** with one shared contract:

```text
fetch(key?, server?) -> string      # the decrypted JSON, exactly as the server delivered it
```

Pass your API key, get the JSON back. That's it.

```python
import riemann
data = riemann.fetch("ak_<auth>.<secret>")
```

- **Setup:** put `fetch` on your `PATH` (or set `RIEMANN_FETCH` to its full path). The current folder is never searched.
- **No crypto in the libraries.** Each one just runs the `fetch` binary, which decrypts on *your* machine.
- **Raw or parsed.** `fetch` returns the JSON string; `data` / `last` return it already parsed.
- **Safe by default.** The key is handed to `fetch` through its environment, never through command-line arguments (which show up in `ps`), and never appears in error messages.

## Contents

- [Quick start](#quick-start)
- [How it works](#how-it-works)
- [Installation](#installation)
- [Usage](#usage)
- [Configuration](#configuration)
- [Errors](#errors)
- [How the binary is located](#how-the-binary-is-located)
- [Supported platforms](#supported-platforms)
- [Project layout](#project-layout)
- [Running the tests](#running-the-tests)
- [Shipping a single library](#shipping-a-single-library)
- [Troubleshooting](#troubleshooting)
- [Security notes](#security-notes)
- [Status and known limitations](#status-and-known-limitations)
- [License](#license)

## Quick start

1. Install fetch once: `mkdir -p ~/.local/bin && install -m755 bin/fetch-linux-amd64 ~/.local/bin/fetch` (and keep `~/.local/bin` on `PATH`).
2. Make sure your Riemann server is reachable (default: `http://localhost:8080`).
3. Call `fetch` with your **full** API key (`ak_<auth>.<secret>`).

| Language | One-liner | Details |
|----------|-----------|---------|
| Python | `riemann.fetch("ak_...")` | [python/](python/README.md) |
| JavaScript | `await fetch("ak_...")` | [js/](js/README.md) |
| Go | `riemann.Fetch("ak_...")` | [go/](go/README.md) |
| Rust | `riemann::fetch("ak_...")?` | [rust/](rust/README.md) |
| Java | `Riemann.fetch("ak_...")` | [java/](java/README.md) |
| Scala | `Riemann.fetch("ak_...")` | [scala/](scala/README.md) |
| C# | `Client.Fetch("ak_...")` | [csharp/](csharp/README.md) |
| C | `riemann_get("ak_...")` | [c/](c/README.md) |
| C++ | `riemann::fetch("ak_...")` | [cpp/](cpp/README.md) |

To avoid keeping the key in source code, export it and call without arguments:

```bash
export RIEMANN_KEY="ak_<auth>.<secret>"
export RIEMANN_SERVER="https://my-server"   # optional, defaults to http://localhost:8080
```

## How it works

```text
 your code ──► riemann.fetch(key)
                    │  runs:  fetch-<os>-<arch> -server <url>
                    │  env:   RIEMANN_KEY=<key>      (never argv)
                    ▼
              fetch binary ──► talks to the server, decrypts locally
                    │
                    ▼  stdout
              decrypted JSON ──► returned to you as a string
```

If `fetch` exits with an error, its stderr becomes the error message. `fetch` may wait up to 30 s for the provider to unlock your key, so the libraries give it **45 s** before giving up.

## Installation

The libraries are plain source files; there is nothing to download from a package registry. Pick the language you need:

| Language | What to do |
|----------|------------|
| Python | Copy `python/riemann.py` into your project (or add `python/` to `PYTHONPATH`). |
| JavaScript | `require("/path/to/clients/js")`, or `npm install /path/to/clients/js` after running [`tools/vendor-bin.sh`](#shipping-a-single-library). |
| Go | `go.mod`: `require riemann v0.0.0` + `replace riemann => /path/to/clients/go`. |
| Rust | `Cargo.toml`: `riemann = { path = "/path/to/clients/rust" }`. |
| Java | Compile `java/src/riemann/Riemann.java` together with your code. |
| Scala | Compile `scala/src/main/scala/Riemann.scala` together with your code (or use the provided `build.sbt`). |
| C# | `dotnet add reference /path/to/clients/csharp/Riemann/Riemann.csproj` |
| C | Add `c/riemann.c` and `c/riemann.h` to your build. |
| C++ | Add `cpp/riemann.c`, `cpp/riemann.h` and `cpp/riemann.hpp` to your build (C++17). |

Requirements: Python 3.8+, Node.js 16+, Go 1.21+, Rust 2021 edition, Java 11+, Scala 2.13 or 3, .NET 8+, a C99/C11 compiler, C++17.

## Usage

Every library follows the same three forms: **key only**, **key + server**, and **everything from the environment**.

```python
import riemann
riemann.fetch("ak_<auth>.<secret>")                    # key only (default server)
riemann.fetch("ak_...", "https://my-server")           # key + server
riemann.fetch()                                        # RIEMANN_KEY / RIEMANN_SERVER
```

```js
const { fetch, fetchSync } = require("./js");
await fetch("ak_<auth>.<secret>");
await fetch("ak_...", "https://my-server");
fetchSync("ak_...");                                   // synchronous variant
```

```go
riemann.Fetch("ak_<auth>.<secret>")                    // returns (string, error)
riemann.Fetch("ak_...", "https://my-server")
riemann.Fetch("")                                      // key from RIEMANN_KEY
```

```rust
riemann::fetch("ak_<auth>.<secret>")?;                 // Result<String, riemann::Error>
riemann::fetch_from("ak_...", "https://my-server")?;
riemann::fetch_env()?;                                 // RIEMANN_KEY / RIEMANN_SERVER
```

```java
Riemann.fetch("ak_<auth>.<secret>");                   // throws Riemann.RiemannException (unchecked)
Riemann.fetch("ak_...", "https://my-server");
Riemann.fetch();                                       // RIEMANN_KEY / RIEMANN_SERVER
```

```scala
Riemann.fetch("ak_<auth>.<secret>")
Riemann.fetch("ak_...", "https://my-server")
Riemann.fetch()
```

```csharp
using Riemann;
Client.Fetch("ak_<auth>.<secret>");                    // throws RiemannException
Client.Fetch("ak_...", "https://my-server");
Client.Fetch();                                        // RIEMANN_KEY / RIEMANN_SERVER
```

```c
#include "riemann.h"
char *json = riemann_get("ak_<auth>.<secret>");        // NULL on failure; free() the result
if (!json) { fprintf(stderr, "%s\n", riemann_error()); return 1; }
puts(json);
free(json);
/* also: riemann_get_from(key, server), riemann_fetch(key, server, err, errlen) */
```

```cpp
#include "riemann.hpp"
std::string json = riemann::fetch("ak_<auth>.<secret>");   // throws riemann::Error
std::string json = riemann::fetch("ak_...", "https://my-server");
```

The return value is always the raw JSON text. Parse it with your language's JSON library:

```python
import json, riemann
rows = json.loads(riemann.fetch("ak_..."))
```

## Real time: receive only what changes

Available in all nine languages; each folder README lists the function names.

`fetch()` downloads everything. To act on **new data as it arrives** (like a price feed), subscribe instead: the
library keeps a `fetch -watch` process running and hands you one event at a time. Nothing is downloaded again; the
data still stays encrypted on the wire and is decrypted on your machine.

```python
import riemann
for ev in riemann.watch():                      # only what is NEW from now on
    if ev["type"] == "change":
        print(ev["upsert"], ev.get("removed"))  # new/changed records (complete), records that left
```

```js
const { watch } = require("./js");
const w = await watch();                        // resolves once subscribed
for await (const ev of w) if (ev.type === "change") console.log(ev.upsert, ev.removed);
```

```go
w, _ := riemann.Watch("")                       // key from RIEMANN_KEY
defer w.Close()
for { ev, err := w.Next(context.Background()); if err != nil { break }; fmt.Println(ev.Type, ev.Upsert) }
```

```
var h = riemannWatch();                         // CnR: subscribed; only what is NEW
var ev = riemannNext(h, 1000);                  // ev.type == "idle" if nothing happened in 1 s
riemannListen(h, "onEvent");                    // or: calls function onEvent(var ev) for every event; return false to stop
riemannClose(h);
```

| Event | Meaning | Fields |
|-------|---------|--------|
| `ready` | subscribed; nothing after this point is missed (it is always the first event, after the snapshot if requested) | `version` |
| `snapshot` | the full current data (only with `snapshot` / `-snapshot`, and again after a reset) | `version`, `data` |
| `change` | someone changed the data | `version`, `upsert`, `removed`, `removed_unknown` (all three always present: empty lists / 0) |
| `reset` | the data was replaced as a whole: download again if you need the full state | `version` |

Options (same meaning everywhere): `snapshot` sends the full current data first; `since` resumes after a data
version, so a restart loses nothing (keep the `version` of the last event you handled; not together with `snapshot`).
Always close the watcher (`close()`, `with`, `defer`): that stops the `fetch` process; it also stops by itself when
your program ends. If the subscription stops on its own (for example the key was revoked) the next read raises an
error with the reason. Network drops are handled by `fetch`, which reconnects and continues from the same version.

Notes: it only gives fine-grained changes for a dataset that is a **list of objects with a unique `id`**; any other
shape produces a `reset` on every change. A removed record can only be shown if this process saw it (use `snapshot`);
otherwise it is counted in `removed_unknown`. The provider's agent checks its file every `interval` (default 5 s), so
changes reach you within about that time unless the provider lowered it.

### Only the newest record (`last`)

If all you need is **the last record of the list** (the most recent reading of a time series), skip the list and the
change feed: the server returns just that record and you get it decrypted.

```python
for ev in riemann.watch(last=True):             # ev["type"] == "last", ev["record"] is the newest record
    print(ev["record"])                         # once now, then each time the newest record changes
```

```js
const w = await watch(key, server, { last: true });   // events { type: 'last', record }
```

```go
w, _ := riemann.Watch("", riemann.WithLast())          // ev.Type == "last", ev.Record
```

```
var r = riemannLast();                          // CnR: once: the newest record (r.date, r.price, ...)
var h = riemannWatchLast();                     // or keep listening
while (true) { var r = riemannLatest(h); ... }  // waits for a NEWER record; if several arrived you get only the latest
var r = riemannLatest(h, 1000);                 // the same record again if nothing newer within 1000 ms
riemannClose(h);
```

The first read returns the current newest record immediately. Changing an older record does not produce an event
(the newest did not change), and a slow loop never falls behind: it always gets the most recent. "Last" means the last
record **in the file's order**, so the provider should append new records at the end. Not combined with `snapshot` / `since`.
On the command line: `fetch -last` (once) and `fetch -watch -last`.

## Configuration

Everything is optional except the key.

| Setting | Argument | Environment variable | Default |
|---------|----------|----------------------|---------|
| API key (full: `ak_<auth>.<secret>`) | `key` | `RIEMANN_KEY` | — (required) |
| Server URL | `server` | `RIEMANN_SERVER` | `http://localhost:8080` |
| Path to the `fetch` binary | — | `RIEMANN_FETCH` | auto-detected (see below) |

An argument always wins over the environment variable. Java and Scala also accept the system property `-Driemann.fetch=/path/to/fetch`, because the JVM cannot set environment variables for itself.

Changing the server later needs no code change: set `RIEMANN_SERVER`, or pass it as the second argument.

## Errors

All libraries fail loudly with a readable message. The API key is **never** included.

| Language | Failure is reported as |
|----------|------------------------|
| Python | `riemann.RiemannError` (a `RuntimeError`) |
| JavaScript | rejected promise / thrown `Error` |
| Go | non-nil `error` |
| Rust | `Err(riemann::Error)` |
| Java | `Riemann.RiemannException` (unchecked) |
| Scala | `Riemann.RiemannException` |
| C# | `RiemannException` |
| C | `NULL` + message (`riemann_error()` or your `err` buffer) |
| C++ | `riemann::Error` (a `std::runtime_error`) |

Typical messages:

| Message | Meaning |
|---------|---------|
| `missing API key: pass it as an argument or set RIEMANN_KEY` | No key given and `RIEMANN_KEY` is empty. |
| `fetch binary 'fetch-linux-amd64' not found (...)` | No binary was found; see [lookup order](#how-the-binary-is-located). |
| `could not run fetch: ...` | The file exists but cannot be executed (wrong platform, permissions). |
| `fetch failed: <stderr of fetch>` | `fetch` ran and returned an error (bad key, server unreachable, key still locked...). |
| `fetch timed out after 45s` | The call took longer than 45 seconds. |

## How the binary is located

Each library looks for `fetch-<os>-<arch>[.exe]`, where `<os>` is `linux`, `darwin` or `windows` and `<arch>` is `amd64` or `arm64`. The first match wins:

1. `RIEMANN_FETCH` (or `-Driemann.fetch` on the JVM), if set.
2. Next to the library, in its `bin/` folder, and in every `bin/` folder walking up the tree: `../bin`, `../../bin`, … (this is how the shared top-level `bin/` is found).
3. Next to the running executable and in the current directory (plus `./bin`).
4. A binary named `fetch` on your `PATH`.

If the file was extracted without its executable bit (common with zip files), the library restores it automatically on Linux and macOS.

## Supported platforms

| OS | amd64 | arm64 |
|----|:-----:|:-----:|
| Linux | ✅ | ✅ |
| macOS | ✅ | ✅ |
| Windows | ✅ | — |

Integrity checks for the bundled binaries are in [`bin/SHA256SUMS`](bin/SHA256SUMS):

```bash
cd bin && sha256sum -c SHA256SUMS      # macOS: shasum -a 256 -c SHA256SUMS
```

## Project layout

```text
clients/
├── bin/          fetch binaries + SHA256SUMS
├── python/ js/ go/ rust/ java/ scala/ csharp/ c/ cpp/     library + tests
├── tools/        vendor-bin.sh, fake-fetch.py
└── run-offline-tests.sh
```

## Running the tests

Every language has the same tests:

| Test | Same as | Needs |
|------|---------|-------|
| `test_riemann` | `Riemann.cnr` | a real key and host |
| `test_last` | `last_example.cnr` | a real key and host |
| `test_listen` | `watch_example.cnr` | a real key and host |
| `test_api` | every function | nothing (uses `tools/fake-fetch.py`) |

Java, Scala and C# use the names `TestRiemann`, `TestLast`, `TestListen`, `TestApi`; Go uses `riemann_test.go`, `last_test.go`, `listen_test.go`, `api_test.go`.

The key and host are written at the top of each example, as in the CnR files: `ak_XXXX.XXXX` and `DATA_MARKETPLACE`. Replace them with yours. Each language folder's README has the commands.

Everything at once, with no server (Linux/macOS, python3 required):

```bash
./run-offline-tests.sh
```

`test_listen` listens forever; set `RIEMANN_MAX_EVENTS=N` to stop after N events.

## Shipping a single library

The shared `bin/` folder is found by walking up the tree. If you want to distribute **one** library on its own (a pip/npm package, a jar, a vendored folder), copy the binaries into each library folder first:

```bash
sh tools/vendor-bin.sh      # creates python/bin, js/bin, go/bin, rust/bin, java/bin, ...
```

After that, every language folder is self-contained.

## Troubleshooting

**`connection refused` / `dial tcp ... connect: connection refused`**
The server is not running at the configured address. Start it, or set `RIEMANN_SERVER`.

**`fetch binary ... not found`**
Keep the `bin/` folder next to the language folders, run [`tools/vendor-bin.sh`](#shipping-a-single-library), or set `RIEMANN_FETCH` to the full path of the binary.

**`Exec format error` / `could not run fetch`**
The binary does not match your system. Check `uname -sm` and use the matching `fetch-<os>-<arch>` file (or set `RIEMANN_FETCH`).

**`permission denied`**
Run `chmod +x bin/fetch-*` (the libraries try to do this for you).

**macOS: "cannot be opened because the developer cannot be verified"**
macOS can quarantine downloaded unsigned binaries. Clear the flag: `xattr -d com.apple.quarantine bin/fetch-darwin-*`.

**.NET: "You must install or update .NET to run this application"**
The test app targets .NET 8 and rolls forward to newer runtimes (`RollForward=LatestMajor`). Delete `bin/` and `obj/` in `csharp/Riemann.Tests` and run `dotnet run` again.

**The call hangs for a while before failing**
If the provider has not unlocked your key yet, `fetch` waits up to 30 s before giving up; the libraries time out at 45 s.

## Security notes

- The key is passed to the child process **only through its environment** (`RIEMANN_KEY`), never as an argument, so it does not appear in `ps` output.
- Error messages never contain the key.
- Decryption happens inside the `fetch` binary on your machine; the server only receives the `<auth>` half of the key.
- Do not commit real API keys. Prefer `RIEMANN_KEY` from the environment or a secret manager. (The examples only contain placeholders.)
- Verify the bundled binaries with `bin/SHA256SUMS` before using them in production.

## Status and known limitations

- All nine libraries have the same Riemann features as the CnR interpreter: `riemann`, `riemannRaw`, `riemannLast`, `riemannWatch`, `riemannWatchLast`, `riemannNext`, `riemannLatest`, `riemannListen`, `riemannClose`.
- Small differences: on timeout Python returns `None`, JavaScript `null` and Go `ctx.Err()`, where the others (like CnR) return `{"type":"idle"}`. When events are not consumed, CnR reports a full queue after 100,000; Go, Rust, Java, Scala, C#, C and C++ make `fetch` wait instead; Python and JavaScript queue without limit.
- A C/C++ watcher must be used from one thread.
- Tested on Linux amd64 against `tools/fake-fetch.py`, **not against a real server**. Scala was tested with 2.13 and 3.3. The Windows code of C/C++ compiles with MinGW but has not been run. macOS is untested.

## License

MIT (as declared in the package manifests).
