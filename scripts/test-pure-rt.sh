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
check_match "borrow_new_object" "$root/tests/positive/borrow_new_object.hphp"
check_match "contracts_flow_and_methods" "$root/tests/positive/contracts_flow_and_methods.hphp"
check_match "nullable" "$root/tests/positive/nullable.hphp"

# Pure-rt OOP test: class constructor, fields, method dispatch.
cat > "$tmp/pure_oop.hphp" <<'PHP'
<?php
class Point {
    public int $x;
    public int $y;
    public function __construct(int $x, int $y) {
        $this->x = $x;
        $this->y = $y;
    }
    public function dist_sq(): int {
        return $this->x * $this->x + $this->y * $this->y;
    }
}
$p = new Point(3, 4);
println($p->dist_sq());
$p->x = 5;
println($p->x . "," . $p->y);
PHP
check_match "pure_oop" "$tmp/pure_oop.hphp"

# Pure-rt arrays & maps test: literal, push, index read/write, count, map literal.
cat > "$tmp/pure_arrays.hphp" <<'PHP'
<?php
$a = [10, 20, 30];
$a[] = 40;
$a[1] = 25;
println(count($a));
println($a[0] + $a[1] + $a[2] + $a[3]);
$m = ["a" => 1, "b" => 2];
$m["c"] = 3;
println(count($m));
println($m["a"] + $m["b"] + $m["c"]);
PHP
check_match "pure_arrays" "$tmp/pure_arrays.hphp"

# Pure-rt core string builtins test.
cat > "$tmp/pure_strings.hphp" <<'PHP'
<?php
$s = "  Hello, HolyPHP!  ";
$t = trim($s);
println($t);
println(strtolower($t));
println(strtoupper($t));
println(substr($t, 7, 7));
println(substr($t, -8));
println(substr($t, 0, -1));
println(strpos($t, "Holy"));
if (strpos($t, "missing") === false) { println("no-pos"); }
if (str_contains($t, "HolyPHP")) { println("contains"); }
if (str_starts_with($t, "Hello")) { println("starts"); }
if (str_ends_with($t, "!")) { println("ends"); }
println(intval("  -42xyz"));
$acc = "a";
$acc .= "b";
$acc .= "c";
println($acc);
PHP
check_match "pure_strings" "$tmp/pure_strings.hphp"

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
