//! Same as watch_example.cnr. RIEMANN_MAX_EVENTS=N stops after N events. Run: cargo run --example test_listen
const KEY: &str = "ak_XXXX.XXXX";
const SERVER: &str = "http://localhost:8080";

fn show(label: &str, r: &riemann::Value) {
    println!("  {label} id={}  {}  price={}", r.get("id"), r.get("product"), r.get("price"));
}

fn main() -> Result<(), riemann::Error> {
    let mut left: u32 = std::env::var("RIEMANN_MAX_EVENTS").ok().and_then(|v| v.parse().ok()).unwrap_or(0);
    let mut w = riemann::watch(KEY, SERVER)?;
    println!("subscribed, waiting for changes...");
    w.listen(|ev| {
        match ev.get("type").as_str() {
            Some("change") => {
                let (up, gone) = (ev.get("upsert").items(), ev.get("removed").items());
                println!("version {}: {} new/changed, {} removed", ev.get("version"), up.len(), gone.len());
                up.iter().for_each(|r| show("NEW/CHANGED ", r));
                gone.iter().for_each(|r| show("REMOVED     ", r));
            }
            Some("reset") => println!("the data was replaced as a whole: download again if you need it"),
            _ => {}
        }
        if left == 0 {
            return true;
        }
        left -= 1;
        left > 0 // false stops listening
    })
}
