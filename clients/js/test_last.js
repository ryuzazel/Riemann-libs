// Same as last_example.cnr: only the newest record.  node test_last.js
'use strict';
const riemann = require('.');

const KEY = 'ak_XXXX.XXXX';
const SERVER = 'http://localhost:8080';

(async () => {
  const now = await riemann.last(KEY, SERVER);
  console.log(`newest right now: id=${now.id}  ${now.product}  price=${now.price}`);
})().catch((e) => { console.error('error:', e.message); process.exitCode = 1; });
