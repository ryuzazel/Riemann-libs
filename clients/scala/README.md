# Riemann client for Scala

Runs the bundled `fetch` binary and returns the decrypted JSON as a `String`. Scala 2.13 or 3, no dependencies (uses only the JDK, Java 11+).

> **Status:** the Scala library has not been compiled in the build environment of this project. Please run the test below to verify it on your machine.

## Install

Compile `src/main/scala/Riemann.scala` together with your code, or use the provided `build.sbt` (`sbt compile`).

## Usage

```scala
import riemann.Riemann

object Main {
  def main(args: Array[String]): Unit = {
    val raw = Riemann.fetch("ak_<auth>.<secret>")                // default server: http://localhost:8080
    // val raw = Riemann.fetch("ak_...", "https://my-server")    // explicit server
    // val raw = Riemann.fetch()                                 // RIEMANN_KEY / RIEMANN_SERVER
    println(raw)                                                 // parsing is up to you
  }
}
```

## API

```scala
def fetch(key: String = null, server: String = null): String
val DefaultServer = "http://localhost:8080"
```

Null or empty arguments fall back to `RIEMANN_KEY` / `RIEMANN_SERVER` / the default server. Timeout: 45 s. Use `-Driemann.fetch=/path/to/fetch` (or `RIEMANN_FETCH`) to point at a specific binary.

## Errors

`Riemann.RiemannException` (a `RuntimeException`) with a readable message; the key is never included.

## Mesmas funções do CnR

```scala
Riemann.data(key, server)                     // riemann()
Riemann.fetch(key, server)                    // riemannRaw()
Riemann.last(key, server)                     // riemannLast()
val w = Riemann.watch(key, server)            // snapshot = true, since = 41
val l = Riemann.watchLast(key, server)
w.next(1000)                                  // riemannNext: type "idle" on timeout
l.latest(1000)                                // riemannLatest
w.listen(ev => true)                          // riemannListen: false stops
w.close()                                     // riemannClose
```

## Testes

`test_riemann`, `test_last` e `test_listen` fazem o mesmo que `Riemann.cnr`, `last_example.cnr` e `watch_example.cnr`. Troque a chave e o host no topo de cada arquivo (KEY = "ak_XXXX.XXXX", SERVER = "http://localhost:8080").

```bash
cd scala && ./run-test.sh TestRiemann   # TestLast, TestListen, TestApi
```

`test_api` testa todas as funções sem servidor, com `../tools/fake-fetch.py`. Para rodar todas as linguagens: `../run-offline-tests.sh`.

See the [main README](../README.md) for configuration, binary lookup and troubleshooting.
