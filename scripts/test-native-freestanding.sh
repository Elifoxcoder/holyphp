#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
compiler="${HPHP:-$root/build/hphp-stage2}"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/ok.hphp" <<'PHP'
fn twice(int $n): int {
    return $n * 2;
}
fn kernel_main(): int {
    $n = 0;
    while ($n < 21) {
        $n = $n + 1;
    }
    return twice($n);
}
PHP
"$compiler" build "$tmp/ok.hphp" --freestanding -o "$tmp/ok"
set +e
"$tmp/ok"
rc=$?
set -e
test "$rc" -eq 42
if readelf -lW "$tmp/ok" | grep -Eq 'INTERP|DYNAMIC'; then
    echo "unexpected dynamic runtime" >&2
    exit 1
fi
test -z "$(nm -u "$tmp/ok")"
cat > "$tmp/missing.hphp" <<'PHP'
fn other(): int { return 0; }
PHP
if "$compiler" build "$tmp/missing.hphp" --freestanding -o "$tmp/missing" > "$tmp/log" 2>&1; then
    echo "missing entry unexpectedly accepted" >&2
    exit 1
fi
grep -q 'kernel_main' "$tmp/log"
cat > "$tmp/runtime.hphp" <<'PHP'
fn kernel_main(): int {
    echo "hosted runtime";
    return 0;
}
PHP
if "$compiler" build "$tmp/runtime.hphp" --freestanding -o "$tmp/runtime" > "$tmp/log" 2>&1; then
    echo "hosted runtime unexpectedly accepted" >&2
    exit 1
fi
grep -q 'unsupported runtime symbol' "$tmp/log"
echo "native freestanding tests passed"
