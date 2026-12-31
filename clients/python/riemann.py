"""Riemann client: runs the bundled ``fetch`` binary and returns the decrypted JSON as a string.

    import riemann
    data = riemann.fetch("ak_<auth>.<secret>")          # default server: http://localhost:8080
    data = riemann.fetch("ak_...", "https://my-server")  # explicit server
    data = riemann.fetch()                               # key/server from RIEMANN_KEY / RIEMANN_SERVER

No cryptography is implemented here: decryption happens inside the ``fetch`` binary, on your
machine. The result is returned as-is (a ``str``); parsing is up to you.

Real time (receive only what changes, instead of downloading everything again)::

    for ev in riemann.watch():                 # only what is NEW from now on
        if ev["type"] == "change":
            print(ev["upsert"], ev["removed"])

    w = riemann.watch(snapshot=True)           # the full current data first, then the changes
    w = riemann.watch(since=41)                # resume after data version 41 (nothing is missed)
    for ev in riemann.watch(last=True):        # only the NEWEST record (last in the list), not the list
        print(ev["record"])                    # ev["type"] == "last": once now, again each time it changes
    ev = w.next(timeout=1.0)                   # None if nothing happened within 1 s
    w.close()

Events are dicts: ``{"type":"ready"}``, ``{"type":"snapshot","version","data"}``,
``{"type":"change","version","upsert":[records],"removed":[records]}`` and ``{"type":"reset","version"}``
(the data was replaced as a whole). Keep the ``version`` of the last event you handled and pass it as
``since=`` after a restart.
"""
import collections
import json
import os
import platform
import queue
import subprocess
import sys
import threading

__all__ = ["fetch", "data", "last", "watch", "watch_last", "Watcher", "RiemannError", "DEFAULT_SERVER"]

DEFAULT_SERVER = "http://localhost:8080"


class RiemannError(RuntimeError):
    """Raised when the key is missing, the binary cannot be found/run, or ``fetch`` fails."""


def _os_arch():
    s = {"linux": "linux", "win32": "windows", "darwin": "darwin"}.get(sys.platform)
    if s is None:
        s = "windows" if sys.platform.startswith(("cygwin", "msys")) else sys.platform
    m = platform.machine().lower()
    a = {"x86_64": "amd64", "amd64": "amd64", "aarch64": "arm64", "arm64": "arm64"}.get(m, m)
    return s, a


def _find_binary():
    """RIEMANN_FETCH, or the absolute folders of PATH. Never the current folder: a planted file would get the key."""
    env = os.environ.get("RIEMANN_FETCH")
    if env:
        return env
    s, a = _os_arch()
    ext = ".exe" if s == "windows" else ""
    for name in (f"fetch-{s}-{a}{ext}", "fetch" + ext):
        for d in os.environ.get("PATH", "").split(os.pathsep):
            p = os.path.join(d, name)
            if os.path.isabs(d) and os.path.isfile(p) and os.access(p, os.X_OK):
                return p
    raise RiemannError("fetch not found (set RIEMANN_FETCH or put fetch on PATH)")


def fetch(key=None, server=None, timeout=45, *, _extra=()):
    """Return the decrypted JSON as a ``str``.

    :param key: full API key (``ak_<auth>.<secret>``). Defaults to ``$RIEMANN_KEY``.
    :param server: server URL. Defaults to ``$RIEMANN_SERVER``, then ``http://localhost:8080``.
    :param timeout: seconds before giving up (``fetch`` may wait up to 30 s for the key to be unlocked).
    :raises RiemannError: on any failure. The key never appears in the message.
    """
    key = key or os.environ.get("RIEMANN_KEY")
    if not key:
        raise RiemannError("missing API key: pass it as an argument or set RIEMANN_KEY")
    server = server or os.environ.get("RIEMANN_SERVER") or DEFAULT_SERVER
    env = dict(os.environ, RIEMANN_KEY=key)  # key goes through the child's environment, never argv
    try:
        r = subprocess.run([_find_binary(), "-server", server, *_extra], env=env, capture_output=True,
                           timeout=timeout)
    except subprocess.TimeoutExpired:
        raise RiemannError(f"fetch timed out after {timeout}s")
    except OSError as e:
        raise RiemannError(f"could not run fetch: {e.strerror or e}")
    if r.returncode != 0:
        err = r.stderr.decode("utf-8", "replace").strip() or f"exit code {r.returncode}"
        raise RiemannError(f"fetch failed: {err}")
    return r.stdout.decode("utf-8")


def data(key=None, server=None):
    """CnR ``riemann()``: the parsed JSON (:func:`fetch` is ``riemannRaw()``)."""
    return json.loads(fetch(key, server) or "null")


def last(key=None, server=None):
    """CnR ``riemannLast()``: only the newest record, once. The list is not downloaded."""
    return json.loads(fetch(key, server, _extra=("-last",)))


_EOF = object()


class Watcher:
    """A live subscription. Iterate it (``for ev in w``), or call :meth:`next` with a timeout.

    Always :meth:`close` it (or use ``with``): that stops the ``fetch`` child process.
    """

    def __init__(self, proc):
        self._p = proc
        self._q = queue.Queue()
        self._pre = collections.deque()  # raw lines read while waiting for "ready", delivered first
        self._err = collections.deque(maxlen=40)
        self._closed = False
        self._last_mode = False
        self._latest = None  # newest "last" line delivered by latest()
        self._threads = [threading.Thread(target=self._read_out, daemon=True),
                         threading.Thread(target=self._read_err, daemon=True)]
        for t in self._threads:
            t.start()

    def _read_out(self):
        for line in self._p.stdout:
            line = line.strip()
            if line:
                self._q.put(line)
        self._threads[1].join(timeout=1)  # have the reason (stderr) before reporting the end
        self._q.put(_EOF)

    def _read_err(self):
        for line in self._p.stderr:
            self._err.append(line.rstrip())

    def _last_error(self):
        lines = [l for l in self._err if l and not l.startswith(("key fingerprint:", "waiting for"))]
        for l in reversed(lines):
            if l.startswith("error: "):
                return l[7:]
        return " | ".join(lines) or "the fetch process ended unexpectedly"

    def _next_raw(self, timeout):
        if self._pre:
            return self._pre.popleft()
        try:
            item = self._q.get(timeout=timeout)
        except queue.Empty:
            return None
        if item is _EOF:
            self._q.put(_EOF)  # keep answering the same way if called again
            if self._closed:
                raise StopIteration
            raise RiemannError(f"the watcher stopped: {self._last_error()}")
        return item

    def next(self, timeout=None):
        """Return the next event (a dict), or ``None`` if nothing arrived within ``timeout`` seconds.

        :raises RiemannError: if the subscription stopped (for example the key was revoked).
        """
        raw = self._next_raw(timeout)
        return None if raw is None else json.loads(raw)

    def latest(self, timeout=None):
        """Newest record (``watch_last`` only). Waits for a newer one and returns the most recent; if none
        arrives within ``timeout`` seconds, returns the same record again."""
        if not self._last_mode:
            raise RiemannError("latest() needs a handle from watch_last()")
        found, wait, failure = None, timeout, None
        for _ in range(4096):  # drain what is waiting; block only while there is nothing newer
            try:
                raw = self._next_raw(0 if found else wait)
            except RiemannError as e:
                failure = e
                break
            if raw is None:
                break
            if raw.startswith('{"type":"last"'):
                found = raw
        if found:
            self._latest = found
        elif failure:
            raise failure
        if self._latest is None:
            raise RiemannError("no data yet")
        return json.loads(self._latest)["record"]

    def listen(self, on_event):
        """Call ``on_event(ev)`` for every event until it returns ``False``."""
        for ev in self:
            if on_event(ev) is False:
                return

    def __iter__(self):
        return self

    def __next__(self):
        return self.next()

    def close(self):
        """Stop watching and make sure no child process is left behind. Safe to call twice."""
        self._closed = True
        try:
            self._p.stdin.close()  # fetch -exit-on-stdin-eof leaves by itself
        except OSError:
            pass
        try:
            self._p.wait(timeout=2)
        except subprocess.TimeoutExpired:
            self._p.kill()
            self._p.wait()
        for t in self._threads:  # they end at EOF, now that the child is gone
            t.join(timeout=2)
        for f in (self._p.stdout, self._p.stderr):
            try:
                f.close()
            except OSError:
                pass

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


def watch(key=None, server=None, snapshot=False, since=None, timeout=45, last=False):
    """Subscribe to changes and return a :class:`Watcher`, already subscribed (the ``ready`` event is the first one).

    :param snapshot: send the full current data first (event ``snapshot``), then the changes.
    :param since: resume after this data version instead of "now" (cannot be combined with ``snapshot``).
    :param last: only the NEWEST record (the last one in the list), without downloading the list. Events are
        ``{"type":"last","version","record":{...}}``: one now, and another each time the newest record changes.
        Not together with ``snapshot`` or ``since``.
    :param timeout: seconds to wait for the subscription (``fetch`` may wait up to 30 s for the key to be unlocked).
    :raises RiemannError: if the key is missing/revoked, the server is unreachable or too old, etc.
    """
    key = key or os.environ.get("RIEMANN_KEY")
    if not key:
        raise RiemannError("missing API key: pass it as an argument or set RIEMANN_KEY")
    if snapshot and since is not None:
        raise RiemannError("snapshot and since cannot be used together")
    if last and (snapshot or since is not None):
        raise RiemannError("last cannot be combined with snapshot or since")
    server = server or os.environ.get("RIEMANN_SERVER") or DEFAULT_SERVER
    args = [_find_binary(), "-watch", "-server", server, "-exit-on-stdin-eof"]
    if snapshot:
        args.append("-snapshot")
    if since is not None:
        args += ["-since", str(int(since))]
    if last:
        args.append("-last")
    env = dict(os.environ, RIEMANN_KEY=key)  # key goes through the child's environment, never argv
    try:
        proc = subprocess.Popen(args, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True, encoding="utf-8")
    except OSError as e:
        raise RiemannError(f"could not run fetch: {e.strerror or e}")
    w = Watcher(proc)
    w._last_mode = last
    pending = []  # raw lines read before "ready" (the snapshot, with snapshot=True): kept for the caller
    try:
        while True:
            try:
                raw = w._next_raw(timeout)
            except (RiemannError, StopIteration):
                raise RiemannError(f"fetch failed: {w._last_error()}")
            if raw is None:
                raise RiemannError(f"timed out after {timeout}s waiting for the subscription")
            pending.append(raw)
            if raw.startswith('{"type":"ready"'):
                break
    except BaseException:
        w.close()
        raise
    w._pre.extend(pending)
    return w


def watch_last(key=None, server=None):
    """CnR ``riemannWatchLast()``: read it with :meth:`Watcher.latest`."""
    return watch(key, server, last=True)
