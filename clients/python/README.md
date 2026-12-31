# Riemann client for Python

Runs the bundled `fetch` binary and returns the decrypted JSON as a `str`. Python 3.8+, standard library only.

## Install

Copy `riemann.py` into your project, or add this folder to `PYTHONPATH`. Keep the top-level `bin/` folder in the project tree (or see [Shipping a single library](../README.md#shipping-a-single-library)).

## Usage

```python
import json
import riemann

raw = riemann.fetch("ak_<auth>.<secret>")                 # default server: http://localhost:8080
raw = riemann.fetch("ak_...", "https://my-server")        # explicit server
raw = riemann.fetch()                                     # RIEMANN_KEY / RIEMANN_SERVER

rows = json.loads(raw)                                    # parsing is up to you
```

## API

```python
riemann.fetch(key=None, server=None, timeout=45) -> str
```

| Parameter | Description |
|-----------|-------------|
| `key` | Full API key (`ak_<auth>.<secret>`). Defaults to `$RIEMANN_KEY`. |
| `server` | Server URL. Defaults to `$RIEMANN_SERVER`, then `http://localhost:8080`. |
| `timeout` | Seconds before giving up (default 45). |

Also exported: `riemann.RiemannError`, `riemann.DEFAULT_SERVER`.

## Errors

Every failure raises `riemann.RiemannError` (a `RuntimeError`); the key is never in the message.

```python
try:
    raw = riemann.fetch("ak_...")
except riemann.RiemannError as e:
    print("failed:", e)
```

## Mesmas funções do CnR

```python
riemann.data(key, server)          # riemann()
riemann.fetch(key, server)         # riemannRaw()
riemann.last(key, server)          # riemannLast()
w = riemann.watch(key, server, snapshot=False, since=None)
w = riemann.watch_last(key, server)
w.next(timeout=1.0)                # riemannNext: None if nothing arrived
w.latest(timeout=1.0)              # riemannLatest
w.listen(on_event)                 # riemannListen: return False to stop
w.close()                          # riemannClose
```

## Testes

`test_riemann`, `test_last` e `test_listen` fazem o mesmo que `Riemann.cnr`, `last_example.cnr` e `watch_example.cnr`. Troque a chave e o host no topo de cada arquivo (KEY = "ak_XXXX.XXXX", SERVER = "http://localhost:8080").

```bash
cd python && python3 test_riemann.py   # test_last.py, test_listen.py, test_api.py
```

`test_api` testa todas as funções sem servidor, com `../tools/fake-fetch.py`. Para rodar todas as linguagens: `../run-offline-tests.sh`.

See the [main README](../README.md) for configuration, binary lookup and troubleshooting.
