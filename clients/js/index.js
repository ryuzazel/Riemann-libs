// Riemann client (Node.js >= 16): runs the bundled `fetch` binary and returns the decrypted JSON as a string.
//
//   const { fetch } = require('riemann-client');
//   const json = await fetch('ak_<auth>.<secret>');                // default server: http://localhost:8080
//   const json = await fetch('ak_...', 'https://my-server');       // explicit server
//   const json = fetchSync('ak_...');                              // synchronous variant
//
// Real time: receive only what changes, instead of downloading everything again.
//
//   const w = await watch();                         // subscribed; only what is NEW from now on
//   for await (const ev of w) {                      // ev.type: 'ready' | 'snapshot' | 'change' | 'reset'
//     if (ev.type === 'change') console.log(ev.upsert, ev.removed);
//   }
//   const w = await watch(key, server, { snapshot: true });   // full current data first, then the changes
//   const w = await watch(key, server, { since: 41 });        // resume after data version 41
//   const w = await watch(key, server, { last: true });        // only the NEWEST record: events {type:'last', record}
//   const ev = await w.next(1000);                   // null if nothing happened within 1000 ms
//   await w.close();
'use strict';
const cp = require('child_process');
const readline = require('readline');
const fs = require('fs');
const path = require('path');

const DEFAULT_SERVER = 'http://localhost:8080';

function osArch() {
  const s = { linux: 'linux', win32: 'windows', darwin: 'darwin' }[process.platform] || process.platform;
  const a = { x64: 'amd64', arm64: 'arm64' }[process.arch] || process.arch;
  return [s, a];
}

// RIEMANN_FETCH, or the absolute folders of PATH. Never the current folder: a planted file would get the key.
function findBinary() {
  if (process.env.RIEMANN_FETCH) return process.env.RIEMANN_FETCH;
  const [s, a] = osArch();
  const ext = s === 'windows' ? '.exe' : '';
  for (const name of [`fetch-${s}-${a}${ext}`, `fetch${ext}`]) {
    for (const dir of (process.env.PATH || '').split(path.delimiter)) {
      if (!path.isAbsolute(dir)) continue;
      const p = path.join(dir, name);
      try { fs.accessSync(p, fs.constants.X_OK); if (fs.statSync(p).isFile()) return p; } catch (_) { /* next */ }
    }
  }
  throw new Error('fetch not found (set RIEMANN_FETCH or put fetch on PATH)');
}

function prepare(key, server, extra = []) {
  key = key || process.env.RIEMANN_KEY;
  if (!key) throw new Error('missing API key: pass it as an argument or set RIEMANN_KEY');
  server = server || process.env.RIEMANN_SERVER || DEFAULT_SERVER;
  const opts = {
    env: { ...process.env, RIEMANN_KEY: key }, // key goes through the child's environment, never argv
    maxBuffer: 1 << 30, timeout: 45000, encoding: 'utf8', windowsHide: true,
  };
  return [findBinary(), ['-server', server, ...extra], opts];
}

function fail(err, stderr) {
  if (err.code === 'ENOENT') return new Error('fetch binary not found (set RIEMANN_FETCH, put it next to the library, in bin/, or on PATH)');
  if (err.killed || err.signal) return new Error('fetch timed out after 45s');
  const msg = (stderr || '').trim() || `exit code ${err.status ?? err.code}`;
  return new Error(`fetch failed: ${msg}`);
}

/**
 * Resolves with the decrypted JSON as a string. Rejects with an Error on any failure
 * (the key never appears in the message).
 * @param {string} [key] full API key; defaults to $RIEMANN_KEY
 * @param {string} [server] server URL; defaults to $RIEMANN_SERVER, then http://localhost:8080
 * @returns {Promise<string>}
 */
function fetch(key, server, extra) {
  return new Promise((resolve, reject) => {
    const [bin, args, opts] = prepare(key, server, extra); // thrown errors become rejections
    cp.execFile(bin, args, opts, (err, stdout, stderr) => (err ? reject(fail(err, stderr)) : resolve(stdout)));
  });
}

/** Synchronous variant of {@link fetch}; throws on failure. @returns {string} */
function fetchSync(key, server) {
  const [bin, args, opts] = prepare(key, server);
  const r = cp.spawnSync(bin, args, opts);
  if (r.error) throw fail(r.error, '');
  if (r.status !== 0) throw fail({ status: r.status, signal: r.signal }, r.stderr);
  return r.stdout;
}

/**
 * A live subscription. Use `for await (const ev of w)` or `await w.next(timeoutMs)`.
 * Always `close()` it: that stops the `fetch` child process.
 */
class Watcher {
  constructor(child, lastMode = false) {
    this._lastMode = lastMode;
    this._latest = null;       // newest record delivered by latest()
    this._child = child;
    this._queue = [];          // raw JSON lines not delivered yet
    this._waiters = [];        // pending next() calls: {resolve, reject, timer}
    this._err = [];            // last lines of the child's stderr
    this._eof = false;
    this._closed = false;
    this._exited = new Promise((res) => child.once('close', res));
    let endErr;
    const errDone = new Promise((res) => { endErr = res; });
    readline.createInterface({ input: child.stdout }).on('line', (l) => { if (l.trim()) this._push(l); }).on('close', async () => { await errDone; this._eof = true; this._flush(); }); // the reason (stderr) first
    readline.createInterface({ input: child.stderr }).on('line', (l) => { this._err.push(l); if (this._err.length > 40) this._err.shift(); }).on('close', () => endErr());
  }

  _lastError() {
    const lines = this._err.filter((l) => l && !l.startsWith('key fingerprint:') && !l.startsWith('waiting for'));
    for (let i = lines.length - 1; i >= 0; i--) if (lines[i].startsWith('error: ')) return lines[i].slice(7);
    return lines.join(' | ') || 'the fetch process ended unexpectedly';
  }

  _push(line) { this._queue.push(line); this._flush(); }

  _flush() {
    while (this._waiters.length) {
      const w = this._waiters[0];
      if (this._queue.length) { this._waiters.shift(); clearTimeout(w.timer); w.resolve(JSON.parse(this._queue.shift())); }
      else if (this._eof) {
        this._waiters.shift(); clearTimeout(w.timer);
        if (this._closed) w.resolve(undefined); else w.reject(new Error(`the watcher stopped: ${this._lastError()}`));
      } else break;
    }
  }

  /**
   * Resolves with the next event (an object), or `null` if nothing arrived within `timeoutMs`.
   * Rejects if the subscription stopped (for example the key was revoked). Resolves `undefined` after close().
   */
  next(timeoutMs) {
    return new Promise((resolve, reject) => {
      const w = { resolve, reject, timer: null };
      if (timeoutMs !== undefined && timeoutMs !== null) w.timer = setTimeout(() => { this._waiters = this._waiters.filter((x) => x !== w); resolve(null); }, timeoutMs);
      this._waiters.push(w);
      this._flush();
    });
  }

  /**
   * Newest record (watchLast only). Waits for a newer one and resolves with the most recent; if none arrives
   * within `timeoutMs`, resolves with the same record again.
   */
  async latest(timeoutMs) {
    if (!this._lastMode) throw new Error('latest() needs a handle from watchLast()');
    let found = null;
    const take = () => { for (const l of this._queue.splice(0)) if (l.startsWith('{"type":"last"')) found = l; };
    take();
    const end = Date.now() + (timeoutMs ?? 0);
    while (!found) {
      const left = timeoutMs === undefined || timeoutMs === null ? undefined : Math.max(0, end - Date.now());
      const ev = await this.next(left); // rejects if the subscription stopped
      if (!ev) break;
      if (ev.type === 'last') found = JSON.stringify(ev);
      take();
    }
    if (found) this._latest = JSON.parse(found).record;
    if (this._latest === null) throw new Error('no data yet');
    return this._latest;
  }

  /** Calls `onEvent(ev)` (may be async) for every event until it returns false. */
  async listen(onEvent) {
    for (;;) {
      const ev = await this.next();
      if (ev === undefined || (await onEvent(ev)) === false) return;
    }
  }

  [Symbol.asyncIterator]() {
    return { next: async () => { const ev = await this.next(); return ev === undefined ? { done: true, value: undefined } : { done: false, value: ev }; }, return: async () => { await this.close(); return { done: true, value: undefined }; } };
  }

  /** Stops watching; resolves once the child process is gone. Safe to call twice. */
  async close() {
    if (!this._closed) {
      this._closed = true;
      try { this._child.stdin.end(); } catch (_) { /* already closed */ }
      const t = setTimeout(() => this._child.kill('SIGKILL'), 2000); // fetch normally leaves by itself
      await this._exited;
      clearTimeout(t);
    } else await this._exited;
    this._eof = true; this._flush();
  }
}

/**
 * Subscribes to changes. Resolves with a Watcher once subscribed (its first event is `ready`).
 * @param {string} [key] full API key; defaults to $RIEMANN_KEY
 * @param {string} [server] server URL; defaults to $RIEMANN_SERVER, then http://localhost:8080
 * @param {{snapshot?: boolean, since?: number, last?: boolean, timeout?: number}} [options]
 *   snapshot: send the full current data first. since: resume after this data version
 *   (not together with snapshot). last: only the NEWEST record (the last one in the list), without downloading the
 *   list; events are {type:'last', version, record}. timeout: ms to wait for the subscription (default 45000).
 * @returns {Promise<Watcher>}
 */
function watch(key, server, options = {}) {
  return new Promise((resolve, reject) => {
    key = key || process.env.RIEMANN_KEY;
    if (!key) return reject(new Error('missing API key: pass it as an argument or set RIEMANN_KEY'));
    if (options.snapshot && options.since !== undefined && options.since !== null) return reject(new Error('snapshot and since cannot be used together'));
    if (options.last && (options.snapshot || (options.since !== undefined && options.since !== null))) return reject(new Error('last cannot be combined with snapshot or since'));
    server = server || process.env.RIEMANN_SERVER || DEFAULT_SERVER;
    const args = ['-watch', '-server', server, '-exit-on-stdin-eof'];
    if (options.snapshot) args.push('-snapshot');
    if (options.since !== undefined && options.since !== null) args.push('-since', String(Math.trunc(options.since)));
    if (options.last) args.push('-last');
    const child = cp.spawn(findBinary(), args, {
      env: { ...process.env, RIEMANN_KEY: key }, // key goes through the child's environment, never argv
      stdio: ['pipe', 'pipe', 'pipe'], windowsHide: true,
    });
    let settled = false;
    child.once('error', (err) => { if (!settled) { settled = true; reject(err.code === 'ENOENT' ? new Error('fetch binary not found (set RIEMANN_FETCH, put it next to the library, in bin/, or on PATH)') : err); } });
    const w = new Watcher(child, !!options.last);
    const pending = [];   // raw lines before "ready" (the snapshot): handed back to the caller afterwards
    const timeout = options.timeout ?? 45000;
    const timer = setTimeout(() => { if (!settled) { settled = true; w.close().then(() => reject(new Error(`timed out after ${timeout / 1000}s waiting for the subscription`))); } }, timeout);
    const origPush = w._push.bind(w);
    w._push = (line) => {
      if (settled) return origPush(line);
      pending.push(line);
      if (line.startsWith('{"type":"ready"')) { settled = true; clearTimeout(timer); w._push = origPush; pending.forEach(origPush); resolve(w); }
    };
    child.once('close', () => { if (!settled) { settled = true; clearTimeout(timer); reject(new Error(`fetch failed: ${w._lastError()}`)); } });
  });
}

/** CnR riemann(): the parsed JSON (fetch() is riemannRaw()). */
async function data(key, server) { return JSON.parse((await fetch(key, server)) || 'null'); }

/** CnR riemannLast(): only the newest record, once. */
async function last(key, server) { return JSON.parse(await fetch(key, server, ['-last'])); }

/** CnR riemannWatchLast(): read it with watcher.latest(). */
function watchLast(key, server) { return watch(key, server, { last: true }); }

module.exports = { data, last, watchLast, fetch, fetchSync, watch, Watcher, DEFAULT_SERVER };
