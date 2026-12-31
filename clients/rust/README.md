# Riemann client for Rust

Runs the bundled `fetch` binary and returns the decrypted JSON as a `String`. Edition 2021, no dependencies.

## Install

In your `Cargo.toml`:

```toml
[dependencies]
riemann = { path = "/path/to/clients/rust" }
```

The library finds the shared `bin/` through its own manifest directory, so a path dependency works out of the box. For other layouts, see [Shipping a single library](../README.md#shipping-a-single-library) or set `RIEMANN_FETCH`.

## Usage

```rust
fn main() -> Result<(), riemann::Error> {
    let raw = riemann::fetch("ak_<auth>.<secret>")?;                     // default server: http://localhost:8080
    // let raw = riemann::fetch_from("ak_...", "https://my-server")?;    // explicit server
    // let raw = riemann::fetch_env()?;                                  // RIEMANN_KEY / RIEMANN_SERVER
    println!("{raw}");                                                  // parsing is up to you (e.g. serde_json)
    Ok(())
}
```

## API

```rust
pub fn fetch(key: &str) -> Result<String, Error>
pub fn fetch_from(key: &str, server: &str) -> Result<String, Error>
pub fn fetch_env() -> Result<String, Error>
pub const DEFAULT_SERVER: &str = "http://localhost:8080";
```

`fetch` uses `RIEMANN_SERVER` (then the default) for the server. `fetch_env` reads both key and server from the environment.

## Errors

`riemann::Error` implements `std::error::Error` and `Display`; the key is never included.

## Mesmas funções do CnR

```rust
riemann::data(key, server)?;                  // riemann()
riemann::fetch_from(key, server)?;            // riemannRaw()
riemann::last(key, server)?;                  // riemannLast()
let mut w = riemann::watch(key, server)?;     // watch_with(key, server, snapshot, since)
let mut l = riemann::watch_last(key, server)?;
w.next(Some(timeout))?;                       // riemannNext: type "idle" on timeout
l.latest(Some(timeout))?;                     // riemannLatest
w.listen(|ev| true)?;                         // riemannListen: false stops
w.close();                                    // riemannClose (also on drop)
```

## Testes

`test_riemann`, `test_last` e `test_listen` fazem o mesmo que `Riemann.cnr`, `last_example.cnr` e `watch_example.cnr`. Troque a chave e o host no topo de cada arquivo (KEY = "ak_XXXX.XXXX", SERVER = "http://localhost:8080").

```bash
cd rust && cargo run --example test_riemann   # test_last, test_listen
cargo test                                     # tests/api.rs
```

`test_api` testa todas as funções sem servidor, com `../tools/fake-fetch.py`. Para rodar todas as linguagens: `../run-offline-tests.sh`.

See the [main README](../README.md) for configuration, binary lookup and troubleshooting.
