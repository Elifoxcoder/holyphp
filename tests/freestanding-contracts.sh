#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
compiler=${HPHP:-./hphp}
dir=tests/freestanding-contracts
"$compiler" emit --freestanding "$dir/valid.hphp" -o /dev/null
for file in "$dir"/bad-*.hphp; do
    if "$compiler" emit --freestanding "$file" -o /dev/null; then
        echo "Unexpected acceptance: $file" >&2
        exit 1
    fi
done
echo "Freestanding contracts: OK"
