//! Same as last_example.cnr: only the newest record. Run: cargo run --example test_last
const KEY: &str = "ak_XXXX.XXXX";
const SERVER: &str = "http://localhost:8080";

fn main() -> Result<(), riemann::Error> {
    let now = riemann::last(KEY, SERVER)?;
    println!("newest right now: id={}  {}  price={}", now.get("id"), now.get("product"), now.get("price"));
    Ok(())
}
