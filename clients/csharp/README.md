# Riemann client for C#

Runs the bundled `fetch` binary and returns the decrypted JSON as a `string`. .NET 8+ (the library targets `net8.0` and works from newer runtimes).

## Install

```bash
dotnet add reference /path/to/clients/csharp/Riemann/Riemann.csproj
```

The library project copies the `fetch-*` binaries from the shared `bin/` into your build/publish output (`<output>/bin`), where the library finds them. If `bin/` is not available at build time, set `RIEMANN_FETCH`.

## Usage

```csharp
using Riemann;

var raw = Client.Fetch("ak_<auth>.<secret>");               // default server: http://localhost:8080
// var raw = Client.Fetch("ak_...", "https://my-server");   // explicit server
// var raw = Client.Fetch();                                // RIEMANN_KEY / RIEMANN_SERVER
Console.WriteLine(raw);                                     // parsing is up to you (System.Text.Json...)
```

## API

```csharp
public static string Fetch(string? key = null, string? server = null)
public const string DefaultServer = "http://localhost:8080";
```

Null or empty arguments fall back to `RIEMANN_KEY` / `RIEMANN_SERVER` / the default server. Timeout: 45 s.

## Errors

`Riemann.RiemannException` with a readable message; the key is never included.

```csharp
try { var raw = Client.Fetch("ak_..."); }
catch (RiemannException e) { Console.Error.WriteLine($"failed: {e.Message}"); }
```

## Mesmas funções do CnR

```csharp
Client.Data(key, server);                     // riemann()
Client.Fetch(key, server);                    // riemannRaw()
Client.Last(key, server);                     // riemannLast()
using var w = Client.Watch(key, server);      // snapshot: true, since: 41
using var l = Client.WatchLast(key, server);
w.Next(1000);                                 // riemannNext: type "idle" on timeout
l.Latest(1000);                               // riemannLatest
w.Listen(ev => true);                         // riemannListen: false stops
w.Dispose();                                  // riemannClose
```

## Testes

`test_riemann`, `test_last` e `test_listen` fazem o mesmo que `Riemann.cnr`, `last_example.cnr` e `watch_example.cnr`. Troque a chave e o host no topo de cada arquivo (KEY = "ak_XXXX.XXXX", SERVER = "http://localhost:8080").

```bash
cd csharp/Riemann.Tests && dotnet run -- riemann   # last, listen, api
```

`test_api` testa todas as funções sem servidor, com `../tools/fake-fetch.py`. Para rodar todas as linguagens: `../run-offline-tests.sh`.

See the [main README](../README.md) for configuration, binary lookup and troubleshooting.
