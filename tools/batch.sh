#!/bin/sh
# usage: tools/batch.sh SET NKEYS "SEED:HH:MM:SS.CC ..."   (each run: stepcmp with random keys)
cd "$(dirname "$0")/.." || exit 1
SET="$1"; N="$2"; shift 2
for spec in $@; do
  seed="${spec%%:*}"; t="${spec#*:}"
  printf '%s seed=%s time=%s: ' "$SET" "$seed" "$t"
  .venv/bin/python tools/stepcmp.py "$(.venv/bin/python tools/randkeys.py "$seed" "$N" "$SET")" --time "$t" --tag "b$seed" 2>&1 | sed -n 2,14p | head -14 | tr '\n' '~' | cut -c1-400
  echo
done
