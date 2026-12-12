#!/bin/sh
# Regla de portabilidad 1 (plan 5.5): nadie fuera de kvalue_kv64.h y
# kvalue_id32.h puede leer .bits de un KValue. Uso: check_bits.sh <raíz>
ROOT="${1:-.}"
HITS=$(grep -rnE '(\.|->)bits\b' "$ROOT" \
        --include='*.c' --include='*.h' --include='*.y' --include='*.yinc' \
        2>/dev/null \
      | grep -v '/kvalue_kv64\.h:' | grep -v '/kvalue_id32\.h:' \
      | grep -v '/out/' | grep -v '/build' \
      | grep -vE ':[0-9]+:\s*(\*|//)')
if [ -n "$HITS" ]; then
    echo "Uso de .bits fuera de kvalue_*.h (prohibido):"
    echo "$HITS"
    exit 1
fi
echo "check_bits: OK"
