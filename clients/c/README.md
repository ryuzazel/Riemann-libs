# Riemann client for C

Runs the bundled `fetch` binary and returns the decrypted JSON as a `malloc`'d string. Two files, no dependencies (POSIX on Linux/macOS; the Windows branch compiles with MinGW but has not been run).

## Install

Add `riemann.c` and `riemann.h` to your build.

## Usage

```c
#include <stdio.h>
#include <stdlib.h>
#include "riemann.h"

int main(void) {
  char *json = riemann_get("ak_<auth>.<secret>");               /* default server: http://localhost:8080 */
  /* char *json = riemann_get_from("ak_...", "https://my-server");   explicit server */
  if (!json) { fprintf(stderr, "error: %s\n", riemann_error()); return 1; }
  puts(json);                                                   /* parsing is up to you */
  free(json);
  return 0;
}
```

## API

```c
char       *riemann_get(const char *key);
char       *riemann_get_from(const char *key, const char *server);
const char *riemann_error(void);
char       *riemann_fetch(const char *key, const char *server, char *err, size_t errlen);
```

- `key` / `server` may be `NULL`: they fall back to `RIEMANN_KEY` / `RIEMANN_SERVER` / the default server.
- The result is allocated with `malloc`; release it with `free`.
- On failure the functions return `NULL`. `riemann_error()` gives the message (per thread, valid until the next call). `riemann_fetch` is the explicit form that writes the message into your own buffer.
- Timeout: 45 s.

## Mesmas funções do CnR

```c
riemann_data(key, server);                    // riemann()
riemann_get_from(key, server);                // riemannRaw()
riemann_last(key, server);                    // riemannLast()
riemann_watcher *w = riemann_watch(key, server, 0 /*snapshot*/, -1 /*since*/);
riemann_watcher *l = riemann_watch_last(key, server);
riemann_next(w, 1000);                        // riemannNext: type "idle" on timeout
riemann_latest(l, 1000);                      // riemannLatest
riemann_listen(w, on_event, user);            // riemannListen: return 0 to stop
riemann_close(w);                             // riemannClose
riemann_json_free(value);                     // every riemann_json* returned
```

## Testes

`test_riemann`, `test_last` e `test_listen` fazem o mesmo que `Riemann.cnr`, `last_example.cnr` e `watch_example.cnr`. Troque a chave e o host no topo de cada arquivo (KEY = "ak_XXXX.XXXX", SERVER = "http://localhost:8080").

```bash
cd c && gcc -o /tmp/t test_riemann.c riemann.c && /tmp/t   # test_last.c, test_listen.c, test_api.c
```

`test_api` testa todas as funções sem servidor, com `../tools/fake-fetch.py`. Para rodar todas as linguagens: `../run-offline-tests.sh`.

See the [main README](../README.md) for configuration, binary lookup and troubleshooting.
