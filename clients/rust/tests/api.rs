//! Offline test of every function, against tools/fake-fetch.py (see ../run-offline-tests.sh).
//! Without RIEMANN_FETCH it uses the fake one by itself.
use std::time::Duration;

#[test]
fn every_function() {
    std::env::set_var("RIEMANN_FETCH", concat!(env!("CARGO_MANIFEST_DIR"), "/../tools/fake-fetch.py"));
    let k = "ak_test.ok";
    let t = |ms| Some(Duration::from_millis(ms));
    assert_eq!(riemann::data(k, "s").unwrap().items().len(), 2);
    assert!(riemann::fetch_from(k, "s").unwrap().starts_with('['));
    assert_eq!(riemann::last(k, "s").unwrap().get("id").as_f64(), Some(2.0));

    let mut w = riemann::watch_with(k, "s", true, None).unwrap();
    for kind in ["snapshot", "ready", "change", "reset"] {
        assert_eq!(w.next(t(5000)).unwrap().get("type").as_str(), Some(kind));
    }
    assert_eq!(w.next(t(100)).unwrap().get("type").as_str(), Some("idle"));
    w.close();

    let mut w = riemann::watch_with(k, "s", false, Some(41)).unwrap();
    assert_eq!(w.next(t(5000)).unwrap().get("version").as_f64(), Some(41.0));
    let mut n = 0;
    w.listen(|_| {
        n += 1;
        n < 2
    })
    .unwrap();
    assert_eq!(n, 2);

    let mut w = riemann::watch_last(k, "s").unwrap();
    std::thread::sleep(Duration::from_millis(500)); // a slow consumer
    for _ in 0..2 {
        assert_eq!(w.latest(t(200)).unwrap().get("id").as_f64(), Some(3.0));
    }

    assert!(riemann::watch("ak_bad.x", "s").err().unwrap().0.contains("key revoked"));
    let mut w = riemann::watch("ak_die.x", "s").unwrap();
    w.next(t(5000)).unwrap();
    assert!(w.next(t(5000)).unwrap_err().0.contains("key revoked"));
}
