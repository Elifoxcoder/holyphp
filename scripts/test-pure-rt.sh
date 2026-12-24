#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
compiler="${HPHP:-$root/build/hphp-native-v3}"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

if [ ! -f "$root/build/runtime-pure/hphp_rt_pure.o" ]; then
    HPHP="$compiler" bash "$root/scripts/build-pure-runtime.sh"
fi

check_match() {
    local name="$1"
    local src="$2"
    local exe_pure="$tmp/${name}_pure"
    local exe_ref="$tmp/${name}_ref"

    "$compiler" build --pure-rt --no-cache "$src" -o "$exe_pure"
    if readelf -lW "$exe_pure" | grep -Eq 'INTERP|DYNAMIC'; then
        echo "pure-rt FAIL ($name): dynamic segment found in $exe_pure" >&2
        exit 1
    fi
    if [ -n "$(nm -u "$exe_pure")" ]; then
        echo "pure-rt FAIL ($name): undefined symbols in $exe_pure" >&2
        nm -u "$exe_pure" >&2
        exit 1
    fi

    "$compiler" build --no-cache "$src" -o "$exe_ref"

    set +e
    "$exe_pure" > "$tmp/${name}_pure.out" 2> "$tmp/${name}_pure.err"
    local rc_pure=$?
    "$exe_ref" > "$tmp/${name}_ref.out" 2> "$tmp/${name}_ref.err"
    local rc_ref=$?
    set -e

    if [ "$rc_pure" -ne "$rc_ref" ]; then
        echo "pure-rt FAIL ($name): exit $rc_pure != ref $rc_ref" >&2
        exit 1
    fi
    if ! diff -u "$tmp/${name}_ref.out" "$tmp/${name}_pure.out"; then
        echo "pure-rt FAIL ($name): stdout mismatch" >&2
        exit 1
    fi
    echo "pure-rt ok: $name (static zero-libc, exit=$rc_pure)"
}

check_match "hello" "$root/tests/positive/hello.hphp"
check_match "concat_many" "$root/tests/positive/concat_many.hphp"
check_match "if_else_scalar_locals" "$root/tests/positive/if_else_scalar_locals.hphp"
check_match "string_index_compare" "$root/tests/positive/string_index_compare.hphp"

# Pure-rt dynamic mixed ops + core builtins (hval_pack 16-byte returns).
cat > "$tmp/pure_dyn.hphp" <<'PHP'
<?php
$g_dyn = 10;
$g_dyn = $g_dyn + 32;
println($g_dyn);
$msg = "hello world";
println(strlen($msg));
println(intdiv(84, 2));
if ($g_dyn > 40 && $g_dyn === 42) {
    println("dyn ok");
}
PHP
check_match "pure_dyn" "$tmp/pure_dyn.hphp"

# Pure-rt comprehensive scalar/string/loop/global/exit test.
cat > "$tmp/pure_smoke.hphp" <<'PHP'
<?php
$g_acc: int = 0;

function add_to(int $x): void {
    global $g_acc;
    $g_acc = $g_acc + $x;
}

function greet(string $who, int $n): string {
    return "hi " . $who . " #" . $n;
}

for ($i = 1; $i <= 5; $i = $i + 1) {
    add_to($i * 2);
}
echo greet("pure-rt", $g_acc);
$s = "abcdef";
echo $s[0] . $s[5] . $s[2];
if ($s === "abcdef" && $s !== "xyz") {
    echo "cmp ok";
}
PHP
check_match "pure_smoke" "$tmp/pure_smoke.hphp"

echo "pure-rt tests passed"
