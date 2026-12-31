#!/bin/sh
# Copies bin/fetch-* into each library folder (python/bin, js/bin, ...) so a single
# library can be published/distributed (pip, npm, jar...) together with the binaries.
set -e
cd "$(dirname "$0")/.."
for d in python js go rust java scala csharp/Riemann c cpp; do
  mkdir -p "$d/bin"
  cp bin/fetch-* "$d/bin/"
  chmod +x "$d"/bin/fetch-linux-* "$d"/bin/fetch-darwin-* 2>/dev/null || true
  echo "ok: $d/bin"
done
