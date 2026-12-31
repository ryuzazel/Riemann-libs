//! Medias de preco por sabor. Run: cargo run --example test_riemann
const KEY: &str = "ak_XXXX.XXXX";
const SERVER: &str = "http://localhost:8080";

fn main() -> Result<(), riemann::Error> {
    if std::env::var_os("RIEMANN_FETCH").is_none() {
        std::env::set_var("RIEMANN_FETCH", concat!(env!("CARGO_MANIFEST_DIR"), "/../bin/fetch-linux-amd64"));
    }

    let data = riemann::data(KEY, SERVER)?;
    let rows = data.items();
    println!("rows: {}", rows.len());

    for sabor in ["Pepperoni", "Margherita", "Mussarela"] {
        let precos: Vec<f64> = rows
            .iter()
            .filter(|r| r.get("sabor").as_str() == Some(sabor))
            .filter_map(|r| r.get("preco").as_f64())
            .collect();
        if !precos.is_empty() {
            println!("media {sabor}: {:.2}", precos.iter().sum::<f64>() / precos.len() as f64);
        }
    }
    Ok(())
}
