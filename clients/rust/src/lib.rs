//! Riemann client: runs the bundled `fetch` binary and returns the decrypted JSON as a `String`.
//!
//! ```no_run
//! let json = riemann::fetch("ak_<auth>.<secret>")?;                              // default server
//! let json = riemann::fetch_from("ak_<auth>.<secret>", "https://my-server")?;
//! let json = riemann::fetch_env()?;                    // RIEMANN_KEY / RIEMANN_SERVER
//! # Ok::<(), riemann::Error>(())
//! ```
mod json;
mod watch;

pub use json::{parse_json, Value};
pub use watch::{watch, watch_last, watch_with, Watcher};

use std::env;
use std::fmt;
use std::io::Read;
use std::path::PathBuf;
use std::process::{Command, Stdio};
use std::thread;
use std::time::{Duration, Instant};

pub const DEFAULT_SERVER: &str = "http://localhost:8080";
const TIMEOUT: Duration = Duration::from_secs(45);

#[derive(Debug)]
pub struct Error(pub String);
impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.0)
    }
}
impl std::error::Error for Error {}

fn os_arch() -> (&'static str, &'static str) {
    let os = if cfg!(target_os = "windows") {
        "windows"
    } else if cfg!(target_os = "macos") {
        "darwin"
    } else {
        "linux"
    };
    let arch = if cfg!(target_arch = "aarch64") { "arm64" } else { "amd64" };
    (os, arch)
}

// RIEMANN_FETCH, or the absolute folders of PATH. Never the current folder: a planted file would get the key.
fn find_binary() -> Result<PathBuf, Error> {
    if let Ok(p) = env::var("RIEMANN_FETCH") {
        if !p.is_empty() {
            return Ok(PathBuf::from(p));
        }
    }
    let (os, arch) = os_arch();
    let ext = if os == "windows" { ".exe" } else { "" };
    for name in [format!("fetch-{os}-{arch}{ext}"), format!("fetch{ext}")] {
        for d in env::split_paths(&env::var_os("PATH").unwrap_or_default()) {
            let p = d.join(&name);
            if d.is_absolute() && is_executable(&p) {
                return Ok(p);
            }
        }
    }
    Err(Error("fetch not found (set RIEMANN_FETCH or put fetch on PATH)".into()))
}

fn is_executable(p: &std::path::Path) -> bool {
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        std::fs::metadata(p).map(|m| m.is_file() && m.permissions().mode() & 0o111 != 0).unwrap_or(false)
    }
    #[cfg(not(unix))]
    {
        p.is_file()
    }
}

/// Returns the decrypted JSON using `key` (server: `RIEMANN_SERVER`, else `http://localhost:8080`).
pub fn fetch(key: &str) -> Result<String, Error> {
    run(Some(key), None)
}

/// Like [`fetch`], but with an explicit server.
pub fn fetch_from(key: &str, server: &str) -> Result<String, Error> {
    run(Some(key), Some(server))
}

/// Key and server taken from the environment (`RIEMANN_KEY` / `RIEMANN_SERVER`).
pub fn fetch_env() -> Result<String, Error> {
    run(None, None)
}

fn run(key: Option<&str>, server: Option<&str>) -> Result<String, Error> {
    run_once(key, server, false)
}

fn credentials(key: Option<&str>, server: Option<&str>) -> Result<(String, String), Error> {
    let key = key
        .map(str::to_owned)
        .or_else(|| env::var("RIEMANN_KEY").ok())
        .filter(|k| !k.is_empty())
        .ok_or_else(|| Error("missing API key: pass it as an argument or set RIEMANN_KEY".into()))?;
    let server = server
        .map(str::to_owned)
        .or_else(|| env::var("RIEMANN_SERVER").ok())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| DEFAULT_SERVER.to_owned());
    Ok((key, server))
}

fn run_once(key: Option<&str>, server: Option<&str>, last: bool) -> Result<String, Error> {
    let (key, server) = credentials(key, server)?;
    let bin = find_binary()?;

    let mut child = Command::new(&bin)
        .arg("-server")
        .arg(&server)
        .args(if last { Some("-last") } else { None })
        .env("RIEMANN_KEY", &key) // key goes through the child's environment, never argv
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| {
            if e.kind() == std::io::ErrorKind::NotFound {
                Error("fetch binary not found (set RIEMANN_FETCH, put it next to the library, in bin/, or on PATH)".into())
            } else {
                Error(format!("could not run fetch: {e}"))
            }
        })?;

    // read stdout and stderr on separate threads: avoids deadlocks when a pipe fills up
    let mut so = child.stdout.take().unwrap();
    let mut se = child.stderr.take().unwrap();
    let t_out = thread::spawn(move || {
        let mut b = Vec::new();
        let _ = so.read_to_end(&mut b);
        b
    });
    let t_err = thread::spawn(move || {
        let mut b = Vec::new();
        let _ = se.read_to_end(&mut b);
        b
    });

    let start = Instant::now();
    let status = loop {
        match child.try_wait() {
            Ok(Some(s)) => break Some(s),
            Ok(None) if start.elapsed() > TIMEOUT => {
                let _ = child.kill();
                let _ = child.wait();
                break None;
            }
            Ok(None) => thread::sleep(Duration::from_millis(10)),
            Err(e) => return Err(Error(format!("failed to wait for fetch: {e}"))),
        }
    };
    let out = t_out.join().unwrap_or_default();
    let err = t_err.join().unwrap_or_default();

    match status {
        None => Err(Error("fetch timed out after 45s".into())),
        Some(s) if !s.success() => {
            let msg = String::from_utf8_lossy(&err).trim().to_owned();
            Err(Error(format!(
                "fetch failed: {}",
                if msg.is_empty() { format!("{s}") } else { msg }
            )))
        }
        Some(_) => String::from_utf8(out).map_err(|_| Error("fetch output is not valid UTF-8".into())),
    }
}

/// CnR `riemann()`: the parsed JSON. An empty key/server means environment/default.
pub fn data(key: &str, server: &str) -> Result<Value, Error> {
    parsed(run_once(non_empty(key), non_empty(server), false)?)
}

/// CnR `riemannLast()`: only the newest record.
pub fn last(key: &str, server: &str) -> Result<Value, Error> {
    parsed(run_once(non_empty(key), non_empty(server), true)?)
}

fn non_empty(s: &str) -> Option<&str> {
    Some(s).filter(|s| !s.is_empty())
}

fn parsed(text: String) -> Result<Value, Error> {
    parse_json(if text.trim().is_empty() { "null" } else { &text })
}
