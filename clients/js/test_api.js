// Offline test of every function, against tools/fake-fetch.py.  node test_api.js
'use strict';
const assert = require('assert');
const path = require('path');
const riemann = require('.');

process.env.RIEMANN_FETCH = path.join(__dirname, '..', 'tools', 'fake-fetch.py');
const K = 'ak_test.ok';

(async () => {
  assert.strictEqual((await riemann.data(K, 's')).length, 2);
  assert(riemann.fetchSync(K, 's').startsWith('['));
  assert.strictEqual((await riemann.last(K, 's')).id, 2);
  let w = await riemann.watch(K, 's', { snapshot: true });
  for (const t of ['snapshot', 'ready', 'change', 'reset']) assert.strictEqual((await w.next(5000)).type, t);
  assert.strictEqual(await w.next(100), null);
  await w.close();
  w = await riemann.watch(K, 's', { since: 41 });
  assert.strictEqual((await w.next(5000)).version, 41);
  let n = 0;
  await w.listen(() => ++n < 2);
  assert.strictEqual(n, 2);
  await w.close();
  w = await riemann.watchLast(K, 's');
  await new Promise((r) => setTimeout(r, 500)); // a slow consumer
  for (let i = 0; i < 2; i++) assert.strictEqual((await w.latest(200)).id, 3);
  await w.close();
  await assert.rejects(riemann.watch('ak_bad.x', 's'), /key revoked/);
  w = await riemann.watch('ak_die.x', 's');
  await w.next(5000);
  await assert.rejects(w.next(5000), /key revoked/);
  await w.close();
  console.log('JavaScript: OK');
})().catch((e) => { console.error(e); process.exitCode = 1; });
