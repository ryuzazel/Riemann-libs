//! Real time: the same features as CnR's riemannWatch / Next / Latest / Listen / Close.
use crate::{credentials, find_binary, parse_json, Error, Value, TIMEOUT};
use std::collections::VecDeque;
use std::io::{BufRead, BufReader};
use std::process::{Child, Command, Stdio};
use std::sync::mpsc::{sync_channel, Receiver, RecvTimeoutError, TryRecvError};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, Instant};

/// A live subscription. Dropping it stops the fetch process.
pub struct Watcher {
    child: Child,
    lines: Receiver<String>,
    pre: VecDeque<String>,
    err: Arc<Mutex<VecDeque<String>>>,
    err_thread: Option<thread::JoinHandle<()>>,
    last_mode: bool,
    latest: Option<String>,
}

/// CnR `riemannWatch()`: only what is new from now on. Returns once subscribed.
pub fn watch(key: &str, server: &str) -> Result<Watcher, Error> {
    watch_with(key, server, false, None)
}

/// `snapshot`: the current data first. `since`: resume after that data version.
pub fn watch_with(key: &str, server: &str, snapshot: bool, since: Option<u64>) -> Result<Watcher, Error> {
    if snapshot && since.is_some() {
        return Err(Error("snapshot and since cannot be used together".into()));
    }
    let mut flags = Vec::new();
    if snapshot {
        flags.push("-snapshot".to_owned());
    }
    if let Some(v) = since {
        flags.extend(["-since".to_owned(), v.to_string()]);
    }
    Watcher::start(key, server, flags, false)
}

/// CnR `riemannWatchLast()`: read it with [`Watcher::latest`].
pub fn watch_last(key: &str, server: &str) -> Result<Watcher, Error> {
    Watcher::start(key, server, vec!["-last".to_owned()], true)
}

fn is_type(line: &str, t: &str) -> bool {
    line.starts_with(&format!("{{\"type\":\"{t}\""))
}

impl Watcher {
    fn start(key: &str, server: &str, flags: Vec<String>, last_mode: bool) -> Result<Watcher, Error> {
        let (key, server) = credentials(crate::non_empty(key), crate::non_empty(server))?;
        let mut child = Command::new(find_binary()?)
            .args(["-watch", "-server", &server, "-exit-on-stdin-eof"])
            .args(&flags)
            .env("RIEMANN_KEY", &key)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .map_err(|e| Error(format!("could not run fetch: {e}")))?;
        let out = BufReader::new(child.stdout.take().unwrap());
        let errs = BufReader::new(child.stderr.take().unwrap());
        let (tx, lines) = sync_channel(1024); // full = fetch waits
        thread::spawn(move || {
            for line in out.lines().map_while(Result::ok) {
                if !line.is_empty() && tx.send(line).is_err() {
                    break;
                }
            }
        });
        let err = Arc::new(Mutex::new(VecDeque::new()));
        let tail = Arc::clone(&err);
        let err_thread = Some(thread::spawn(move || {
            for line in errs.lines().map_while(Result::ok) {
                let mut q = tail.lock().unwrap();
                q.push_back(line);
                if q.len() > 40 {
                    q.pop_front();
                }
            }
        }));
        let mut w = Watcher { child, lines, pre: VecDeque::new(), err, err_thread, last_mode, latest: None };

        let end = Instant::now() + TIMEOUT;
        loop {
            // return only once subscribed
            match w.lines.recv_timeout(end.saturating_duration_since(Instant::now())) {
                Ok(line) => {
                    let ready = is_type(&line, "ready");
                    w.pre.push_back(line);
                    if ready {
                        return Ok(w);
                    }
                }
                Err(RecvTimeoutError::Timeout) => return Err(Error("timed out waiting for the subscription".into())),
                Err(RecvTimeoutError::Disconnected) => return Err(Error(format!("fetch failed: {}", w.last_error()))),
            }
        }
    }

    fn last_error(&mut self) -> String {
        if let Some(t) = self.err_thread.take() {
            let _ = t.join();
        }
        let q = self.err.lock().unwrap();
        if let Some(e) = q.iter().rev().find_map(|l| l.strip_prefix("error: ")) {
            return e.to_owned();
        }
        q.iter()
            .rev()
            .find(|l| !l.is_empty() && !l.starts_with("key fingerprint:") && !l.starts_with("waiting for"))
            .cloned()
            .unwrap_or_else(|| "the fetch process ended unexpectedly".into())
    }

    fn stopped(&mut self) -> Error {
        Error(format!("the watcher stopped: {}", self.last_error()))
    }

    /// Ok(None): nothing within the timeout (`None` timeout waits forever).
    fn recv(&mut self, timeout: Option<Duration>) -> Result<Option<String>, Error> {
        let got = match timeout {
            None => self.lines.recv().map_err(|_| RecvTimeoutError::Disconnected),
            Some(t) => self.lines.recv_timeout(t),
        };
        match got {
            Ok(l) => Ok(Some(l)),
            Err(RecvTimeoutError::Timeout) => Ok(None),
            Err(RecvTimeoutError::Disconnected) => Err(self.stopped()),
        }
    }

    /// Next event; `{type: "idle"}` if nothing arrived within `timeout`.
    pub fn next(&mut self, timeout: Option<Duration>) -> Result<Value, Error> {
        let line = match self.pre.pop_front() {
            Some(l) => Some(l),
            None => self.recv(timeout)?,
        };
        match line {
            Some(l) => parse_json(&l),
            None => Ok(Value::Object(vec![("type".into(), Value::String("idle".into()))])),
        }
    }

    /// Newest record (`watch_last` only); the same one again if nothing newer within `timeout`.
    pub fn latest(&mut self, timeout: Option<Duration>) -> Result<Value, Error> {
        if !self.last_mode {
            return Err(Error("latest() needs a handle from watch_last()".into()));
        }
        let mut found = None;
        for l in self.pre.drain(..).filter(|l| is_type(l, "last")) {
            found = Some(l);
        }
        let end = timeout.map(|t| Instant::now() + t);
        let mut eof = false;
        for _ in 0..4096 {
            // drain what is waiting; block only while there is nothing newer
            let next = match self.lines.try_recv() {
                Ok(l) => Some(l),
                Err(TryRecvError::Disconnected) => {
                    eof = true;
                    None
                }
                Err(TryRecvError::Empty) if found.is_some() => None,
                Err(TryRecvError::Empty) => match self.recv(end.map(|e| e.saturating_duration_since(Instant::now()))) {
                    Ok(l) => l,
                    Err(_) => {
                        eof = true;
                        None
                    }
                },
            };
            match next {
                Some(l) if is_type(&l, "last") => found = Some(l),
                Some(_) => {}
                None => break,
            }
        }
        if found.is_some() {
            self.latest = found;
        } else if eof {
            return Err(self.stopped());
        }
        let line = self.latest.as_ref().ok_or_else(|| Error("no data yet".into()))?;
        Ok(parse_json(line)?.get("record").clone())
    }

    /// Calls `on_event` for every event until it returns false.
    pub fn listen(&mut self, mut on_event: impl FnMut(&Value) -> bool) -> Result<(), Error> {
        loop {
            let ev = self.next(None)?;
            if !on_event(&ev) {
                return Ok(());
            }
        }
    }

    /// Stops the subscription (the same as dropping it).
    pub fn close(self) {}
}

impl Drop for Watcher {
    fn drop(&mut self) {
        drop(self.child.stdin.take()); // -exit-on-stdin-eof: fetch leaves by itself
        let start = Instant::now();
        while matches!(self.child.try_wait(), Ok(None)) {
            if start.elapsed() > Duration::from_secs(2) {
                let _ = self.child.kill();
                let _ = self.child.wait();
                break;
            }
            // keep the pipe moving so a full channel cannot block the child
            while self.lines.try_recv().is_ok() {}
            thread::sleep(Duration::from_millis(10));
        }
    }
}
