# Riemann client for Java

Runs the bundled `fetch` binary and returns the decrypted JSON as a `String`. Java 11+, no dependencies.

## Install

Compile `src/riemann/Riemann.java` together with your code (or build a jar from it). The class looks for the shared `bin/` by walking up from its own location and from the working directory.

## Usage

```java
import riemann.Riemann;

public class Main {
    public static void main(String[] args) {
        String raw = Riemann.fetch("ak_<auth>.<secret>");               // default server: http://localhost:8080
        // String raw = Riemann.fetch("ak_...", "https://my-server");  // explicit server
        // String raw = Riemann.fetch();                               // RIEMANN_KEY / RIEMANN_SERVER
        System.out.println(raw);                                       // parsing is up to you (Jackson, Gson...)
    }
}
```

## API

```java
public static String fetch()
public static String fetch(String key)
public static String fetch(String key, String server)
public static final String DEFAULT_SERVER = "http://localhost:8080";
```

Null or empty arguments fall back to `RIEMANN_KEY` / `RIEMANN_SERVER` / the default server. Timeout: 45 s.

To point at a specific binary from inside the JVM, use `-Driemann.fetch=/path/to/fetch` (or the `RIEMANN_FETCH` environment variable).

## Errors

`Riemann.RiemannException` (unchecked, extends `RuntimeException`) with a readable message; the key is never included.

## Mesmas funções do CnR

```java
Riemann.data(key, server);                    // riemann()
Riemann.fetch(key, server);                   // riemannRaw()
Riemann.last(key, server);                    // riemannLast()
Riemann.Watcher w = Riemann.watch(key, server);   // watch(key, server, snapshot, since)
Riemann.Watcher l = Riemann.watchLast(key, server);
w.next(1000);                                 // riemannNext: type "idle" on timeout
l.latest(1000);                               // riemannLatest
w.listen(ev -> true);                         // riemannListen: false stops
w.close();                                    // riemannClose
```

## Testes

`test_riemann`, `test_last` e `test_listen` fazem o mesmo que `Riemann.cnr`, `last_example.cnr` e `watch_example.cnr`. Troque a chave e o host no topo de cada arquivo (KEY = "ak_XXXX.XXXX", SERVER = "http://localhost:8080").

```bash
cd java && ./run-test.sh TestRiemann   # TestLast, TestListen, TestApi
```

`test_api` testa todas as funções sem servidor, com `../tools/fake-fetch.py`. Para rodar todas as linguagens: `../run-offline-tests.sh`.

See the [main README](../README.md) for configuration, binary lookup and troubleshooting.
