// Offline tests for watch(): a fake `fetch` stands in for the real binary.   Run (inside js/):  node test_watch.js
'use strict';
const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');

const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'rw-'));
const bin = path.join(dir, 'fake-fetch');
const log = path.join(dir, 'log.json');
fs.writeFileSync(bin, `#!/usr/bin/env node
const fs = require('fs');
const args = process.argv.slice(2);
const mode = process.env.FAKE_MODE || 'ok';
fs.writeFileSync(process.env.FAKE_LOG, JSON.stringify({ argv: args, hasKey: 'RIEMANN_KEY' in process.env }));
const out = (o) => process.stdout.write(JSON.stringify(o) + '\\n');
if (mode === 'fail') { process.stderr.write('key fingerprint: abcd\\nerror: HTTP 403: key revoked\\n'); process.exit(1); }
if (mode === 'silent') { process.stdin.resume(); process.stdin.on('end', () => process.exit(0)); return; }
if (args.includes('-snapshot')) out({ type: 'snapshot', version: 5, data: [{ id: 1 }] });
out({ type: 'ready', version: 5 });
if (mode === 'die_later') { out({ type: 'change', version: 6, upsert: [{ id: 2 }] }); process.stderr.write('error: HTTP 403: key revoked\\n'); process.exit(1); }
out({ type: 'change', version: 6, upsert: [{ id: 2, name: 'novo' }], removed: [{ id: 1 }] });
process.stdin.resume();
process.stdin.on('end', () => { fs.writeFileSync(process.env.FAKE_LOG + '.exited', '1'); process.exit(0); });
`, { mode: 0o755 });
process.env.RIEMANN_FETCH = bin;
process.env.FAKE_LOG = log;
const { watch } = require('./index.js');

const tests = {
  async 'events in order, timeout gives null, key not in argv'() {
    process.env.FAKE_MODE = 'ok';
    const w = await watch('ak_a.b', 'http://srv');
    assert.deepStrictEqual(await w.next(5000), { type: 'ready', version: 5 });
    const ev = await w.next(5000);
    assert.deepStrictEqual(ev.upsert, [{ id: 2, name: 'novo' }]);
    assert.deepStrictEqual(ev.removed, [{ id: 1 }]);
    assert.strictEqual(await w.next(200), null);
    await w.close();
    const a = JSON.parse(fs.readFileSync(log));
    assert.deepStrictEqual(a.argv.slice(0, 4), ['-watch', '-server', 'http://srv', '-exit-on-stdin-eof']);
    assert.ok(a.hasKey);
    assert.ok(!a.argv.join(' ').includes('ak_a.b'));
  },
  async 'snapshot arrives before ready and is not lost'() {
    process.env.FAKE_MODE = 'ok';
    const w = await watch('ak_a.b', undefined, { snapshot: true });
    const types = [];
    for (let i = 0; i < 3; i++) types.push((await w.next(5000)).type);
    assert.deepStrictEqual(types, ['snapshot', 'ready', 'change']);
    await w.close();
  },
  async 'since is passed'() {
    const w = await watch('ak_a.b', undefined, { since: 41 });
    await w.close();
    const a = JSON.parse(fs.readFileSync(log)).argv;
    assert.strictEqual(a[a.indexOf('-since') + 1], '41');
  },
  async 'last is passed and refuses conflicts'() {
    const w = await watch('ak_a.b', undefined, { last: true });
    await w.close();
    assert.ok(JSON.parse(fs.readFileSync(log)).argv.includes('-last'));
    await assert.rejects(watch('ak_a.b', undefined, { last: true, snapshot: true }), /cannot be combined/);
    await assert.rejects(watch('ak_a.b', undefined, { last: true, since: 3 }), /cannot be combined/);
  },
  async 'for await ends after close()'() {
    const w = await watch('ak_a.b');
    const seen = [];
    for await (const ev of w) { seen.push(ev.type); if (ev.type === 'change') await w.close(); }
    assert.deepStrictEqual(seen, ['ready', 'change']);
  },
  async 'close() stops the child and is idempotent'() {
    const w = await watch('ak_a.b');
    await w.close(); await w.close();
    assert.ok(fs.existsSync(log + '.exited'));
  },
  async 'startup failure rejects with the real message'() {
    process.env.FAKE_MODE = 'fail';
    await assert.rejects(watch('ak_a.b'), (e) => /HTTP 403: key revoked/.test(e.message) && !/fingerprint/.test(e.message));
  },
  async 'startup timeout'() {
    process.env.FAKE_MODE = 'silent';
    const t = Date.now();
    await assert.rejects(watch('ak_a.b', undefined, { timeout: 500 }), /timed out/);
    assert.ok(Date.now() - t < 5000);
  },
  async 'a watcher that dies later rejects next()'() {
    process.env.FAKE_MODE = 'die_later';
    const w = await watch('ak_a.b');
    assert.strictEqual((await w.next(5000)).type, 'ready');
    assert.strictEqual((await w.next(5000)).type, 'change');
    await assert.rejects(w.next(5000), /key revoked/);
    await w.close();
  },
  async 'argument errors'() {
    const k = process.env.RIEMANN_KEY; delete process.env.RIEMANN_KEY;
    await assert.rejects(watch(), /missing API key/);
    await assert.rejects(watch('ak_a.b', undefined, { snapshot: true, since: 3 }), /cannot be used together/);
    if (k) process.env.RIEMANN_KEY = k;
  },
};

(async () => {
  let bad = 0;
  for (const [name, fn] of Object.entries(tests)) {
    try { await fn(); console.log('  ok   ' + name); } catch (e) { bad++; console.log('  FAIL ' + name + '\n       ' + (e && e.stack || e)); }
  }
  console.log(bad ? `${bad} failed` : 'all passed');
  process.exit(bad ? 1 : 0);
})();
