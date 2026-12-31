# Riemann client for C++

A thin C++17 wrapper (`riemann.hpp`) over the C implementation. Returns the decrypted JSON as a `std::string`.

## Install

Add `riemann.c`, `riemann.h` and `riemann.hpp` to your build. `riemann.c` is plain C, so compile it with a C compiler (or `extern "C"`-aware build system).

## Usage

```cpp
#include <iostream>
#include "riemann.hpp"

int main() {
  try {
    std::string raw = riemann::fetch("ak_<auth>.<secret>");           // default server: http://localhost:8080
    // std::string raw = riemann::fetch("ak_...", "https://my-server");  // explicit server
    // std::string raw = riemann::fetch();                              // RIEMANN_KEY / RIEMANN_SERVER
    std::cout << raw << "\n";                                          // parsing is up to you
  } catch (const riemann::Error &e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}
```

## API

```cpp
namespace riemann {
  struct Error : std::runtime_error { ... };
  std::string fetch(const std::string &key = "", const std::string &server = "");
}
```

Empty arguments fall back to `RIEMANN_KEY` / `RIEMANN_SERVER` / the default server. Timeout: 45 s.

## Errors

`riemann::Error` (a `std::runtime_error`) with a readable message; the key is never included.

## Mesmas funções do CnR

```cpp
riemann::data(key, server);                   // riemann()
riemann::fetch(key, server);                  // riemannRaw()
riemann::last(key, server);                   // riemannLast()
auto w = riemann::watch(key, server);         // (key, server, snapshot, since)
auto l = riemann::watch_last(key, server);
w.next(1000);                                 // riemannNext: type "idle" on timeout
l.latest(1000);                               // riemannLatest
w.listen(on_event);                           // riemannListen: false stops
w.close();                                    // riemannClose (also on destruction)
```

## Testes

`test_riemann`, `test_last` e `test_listen` fazem o mesmo que `Riemann.cnr`, `last_example.cnr` e `watch_example.cnr`. Troque a chave e o host no topo de cada arquivo (KEY = "ak_XXXX.XXXX", SERVER = "http://localhost:8080").

```bash
cd cpp && gcc -c riemann.c -o /tmp/riemann.o && g++ -std=c++17 test_riemann.cpp /tmp/riemann.o -o /tmp/t && /tmp/t
# test_last.cpp, test_listen.cpp, test_api.cpp
```

`test_api` testa todas as funções sem servidor, com `../tools/fake-fetch.py`. Para rodar todas as linguagens: `../run-offline-tests.sh`.

See the [main README](../README.md) for configuration, binary lookup and troubleshooting.
