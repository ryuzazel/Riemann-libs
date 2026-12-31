// Same as watch_example.cnr.  node test_listen.js   (RIEMANN_MAX_EVENTS=N stops after N events)
'use strict';
const riemann = require('.');

const KEY = 'ak_XXXX.XXXX';
const SERVER = 'http://localhost:8080';

let left = Number(process.env.RIEMANN_MAX_EVENTS || 0);
const show = (label, r) => console.log(`  ${label} id=${r.id}  ${r.product}  price=${r.price}`);

(async () => {
  const w = await riemann.watch(KEY, SERVER);
  console.log('subscribed, waiting for changes...');
  try {
    await w.listen((ev) => {
      if (ev.type === 'change') {
        console.log(`version ${ev.version}: ${ev.upsert.length} new/changed, ${ev.removed.length} removed`);
        ev.upsert.forEach((r) => show('NEW/CHANGED ', r));
        ev.removed.forEach((r) => show('REMOVED     ', r));
      }
      if (ev.type === 'reset') console.log('the data was replaced as a whole: download again if you need it');
      return left === 0 || --left > 0; // false stops listening
    });
  } finally {
    await w.close();
  }
})().catch((e) => { console.error('error:', e.message); process.exitCode = 1; });
