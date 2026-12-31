# Riemann client for Node.js

Runs the bundled `fetch` binary and returns the decrypted JSON as a string. Node.js 16+, no dependencies, TypeScript types included.

## Install

```bash
node -e "console.log(require('/path/to/clients/js'))"     # use it in place
```

Or `npm install /path/to/clients/js`. An installed copy no longer sits next to the shared `bin/`, so run [`tools/vendor-bin.sh`](../README.md#shipping-a-single-library) first (it copies the binaries into `js/bin`), or set `RIEMANN_FETCH`.

## Usage

```js
const { fetch, fetchSync } = require("riemann-client");   // or require("./js")

const raw = await fetch("ak_<auth>.<secret>");              // default server: http://localhost:8080
const raw2 = await fetch("ak_...", "https://my-server");    // explicit server
const raw3 = await fetch();                                 // RIEMANN_KEY / RIEMANN_SERVER
const raw4 = fetchSync("ak_...");                           // synchronous variant

const rows = JSON.parse(raw);                               // parsing is up to you
```

> `fetch` here shadows the browser/Node global `fetch` only if you destructure it like above. Rename on import if you also use the global: `const { fetch: riemannFetch } = require(...)`.

## API

```ts
fetch(key?: string, server?: string): Promise<string>
fetchSync(key?: string, server?: string): string
DEFAULT_SERVER: string
```

`key` defaults to `$RIEMANN_KEY`; `server` to `$RIEMANN_SERVER`, then `http://localhost:8080`. Timeout: 45 s.

## Errors

`fetch` rejects (and `fetchSync` throws) an `Error` with a readable message; the key is never included.

```js
try {
  const raw = await fetch("ak_...");
} catch (e) {
  console.error("failed:", e.message);
}
```

## Mesmas funções do CnR

```js
await data(key, server)            // riemann()
await fetch(key, server)           // riemannRaw()
await last(key, server)            // riemannLast()
const w = await watch(key, server, { snapshot, since });
const l = await watchLast(key, server);
await w.next(1000)                 // riemannNext: null if nothing arrived
await l.latest(1000)               // riemannLatest
await w.listen(onEvent)            // riemannListen: return false to stop
await w.close()                    // riemannClose
```

## Testes

`test_riemann`, `test_last` e `test_listen` fazem o mesmo que `Riemann.cnr`, `last_example.cnr` e `watch_example.cnr`. Troque a chave e o host no topo de cada arquivo (KEY = "ak_XXXX.XXXX", SERVER = "http://localhost:8080").

```bash
cd js && node test_riemann.js   # test_last.js, test_listen.js, test_api.js
```

`test_api` testa todas as funções sem servidor, com `../tools/fake-fetch.py`. Para rodar todas as linguagens: `../run-offline-tests.sh`.

See the [main README](../README.md) for configuration, binary lookup and troubleshooting.
