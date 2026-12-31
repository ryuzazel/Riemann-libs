# Riemann client for Go

Runs the bundled `fetch` binary and returns the decrypted JSON as a `string`. Go 1.21+, standard library only.

## Install

In your `go.mod`:

```go
require riemann v0.0.0
replace riemann => /path/to/clients/go
```

The library finds the shared `bin/` through the location of its own source files, so it works with `go run` and `go test` as well. For other layouts, see [Shipping a single library](../README.md#shipping-a-single-library) or set `RIEMANN_FETCH`.

## Usage

```go
package main

import (
	"encoding/json"
	"fmt"

	"riemann"
)

func main() {
	raw, err := riemann.Fetch("ak_<auth>.<secret>")                // default server: http://localhost:8080
	// raw, err := riemann.Fetch("ak_...", "https://my-server")    // explicit server
	// raw, err := riemann.Fetch("")                               // RIEMANN_KEY / RIEMANN_SERVER
	if err != nil {
		fmt.Println("failed:", err)
		return
	}

	var rows any
	_ = json.Unmarshal([]byte(raw), &rows)                         // parsing is up to you
	fmt.Println(rows)
}
```

## API

```go
func Fetch(key string, servers ...string) (string, error)
var Timeout = 45 * time.Second
const DefaultServer = "http://localhost:8080"
```

An empty `key` falls back to `$RIEMANN_KEY`. The optional server falls back to `$RIEMANN_SERVER`, then `DefaultServer`. `Timeout` is a package variable you can change.

## Errors

A non-nil `error` with a readable message; the key is never included.

## Mesmas funções do CnR

```go
riemann.Data(key, server)                     // riemann()
riemann.Fetch(key, server)                    // riemannRaw()
riemann.Last(key, server)                     // riemannLast()
w, err := riemann.Watch(key, riemann.WithServer(server))   // WithSnapshot(), WithSince(41)
l, err := riemann.WatchLast(key, riemann.WithServer(server))
w.Next(ctx)                                   // riemannNext: ctx.Err() on timeout
l.Latest(ctx)                                 // riemannLatest
w.Listen(ctx, onEvent)                        // riemannListen: return false to stop
w.Close()                                     // riemannClose
```

## Testes

`test_riemann`, `test_last` e `test_listen` fazem o mesmo que `Riemann.cnr`, `last_example.cnr` e `watch_example.cnr`. Troque a chave e o host no topo de cada arquivo (KEY = "ak_XXXX.XXXX", SERVER = "http://localhost:8080").

```bash
cd go && go test -v -run 'TestRiemann|TestLast$|TestAPI'
RIEMANN_MAX_EVENTS=3 go test -v -timeout 0 -run TestListen
# key/server: helpers_test.go
```

`test_api` testa todas as funções sem servidor, com `../tools/fake-fetch.py`. Para rodar todas as linguagens: `../run-offline-tests.sh`.

See the [main README](../README.md) for configuration, binary lookup and troubleshooting.
