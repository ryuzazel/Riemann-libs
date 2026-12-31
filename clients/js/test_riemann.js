// Medias de preco por sabor.  node test_riemann.js
'use strict';
const riemann = require('.');

process.env.RIEMANN_FETCH ||= require('path').join(__dirname, '..', 'bin', 'fetch-linux-amd64');

const KEY = 'ak_XXXX.XXXX';
const SERVER = 'http://localhost:8080';

(async () => {
  const data = await riemann.data(KEY, SERVER);
  console.log('rows:', data.length);

  for (const sabor of ['Pepperoni', 'Margherita', 'Mussarela']) {
    const precos = data.filter((r) => r.sabor === sabor).map((r) => r.preco);
    if (precos.length) {
      const media = precos.reduce((s, p) => s + p, 0) / precos.length;
      console.log(`media ${sabor}: ${media.toFixed(2)}`);
    }
  }
})().catch((e) => { console.error('error:', e.message); process.exitCode = 1; });
