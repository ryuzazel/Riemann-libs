# Riemann no CnR

`riemann()` e nativo do interpretador. O `fetch` pode ser definido no script com `var fetch = "caminho";` (global; relativo a pasta do script).
Sem isso, vale `RIEMANN_FETCH` ou a busca em `../bin`.

**Falta para compilar:** `CnR.cpp` inclui `math_bridge.inc` e `sck/sockets.h`, que nao estao neste pacote.
Coloque os dois nesta pasta (o segundo dentro de `sck/`).

```bash
cd cnr
g++ -std=c++17 -O2 CnR.cpp -o CnR -ldl -lpthread
./CnR test_riemann.cnr
```

Troque `ak_XXXX.XXXX` em `test_riemann.cnr`. Os exemplos `last_example.cnr` e `watch_example.cnr`
leem `RIEMANN_KEY` e `RIEMANN_SERVER` do ambiente.
