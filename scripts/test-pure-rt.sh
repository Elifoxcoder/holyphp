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
check_match "match_narrow" "$root/tests/positive/match_narrow.hphp"

# Pure-rt foreach over arrays, maps, and strings (56-byte sret iterators).
cat > "$tmp/pure_foreach.hphp" <<'PHP'
<?php
$nums = [10, 20, 30];
$sum = 0;
foreach ($nums as $n) {
    $sum = $sum + $n;
}
println($sum);
$m = ["x" => 2, "y" => 5];
foreach ($m as $k => $v) {
    println($k . "=" . $v);
}
$letters = "";
foreach ("abc" as $ch) {
    $letters .= $ch . "-";
}
println($letters);
PHP
check_match "pure_foreach" "$tmp/pure_foreach.hphp"

# Pure-rt array/string/type builtins test.
cat > "$tmp/pure_builtins.hphp" <<'PHP'
<?php
$parts = explode(",", "one,two,three");
println(count($parts));
println(implode("|", array_reverse($parts)));
println(str_replace("world", "HolyPHP", "hello world world"));
println(chr(65) . ":" . ord("A"));
$a = [1, 2, 3, 4];
println(array_sum($a));
array_push($a, 5);
println(array_pop($a));
println(count($a));
$sl = array_slice($a, 1, 2);
println(implode("-", $sl));
if (in_array(3, $a) && !in_array(99, $a)) { println("in_ok"); }
$m = ["k1" => 10, "k2" => 20];
if (array_key_exists("k1", $m) && !array_key_exists("k9", $m)) { println("key_ok"); }
println(implode(",", array_keys($m)));
println(implode(",", array_values($m)));
if (is_int(42) && is_string("hi") && is_array($a) && is_null(null) && is_bool(true)) {
    println("types_ok");
}
println(strval(123) . ":" . (boolval("1") ? "T" : "F"));
PHP
check_match "pure_builtins" "$tmp/pure_builtins.hphp"

# Pure-rt zero-libc file I/O syscalls test.
cat > "$tmp/pure_file_io.hphp" <<'PHP'
<?php
$p = "/tmp/hphp_pure_rt_io_test.txt";
$n = file_put_contents($p, "hello pure-rt io");
println($n);
println(file_exists($p) ? "exists" : "missing");
println(file_get_contents($p));
println(unlink($p) ? "unlinked" : "fail");
println(file_exists($p) ? "still" : "gone");
PHP
check_match "pure_file_io" "$tmp/pure_file_io.hphp"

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
check_match "explode_multi_let" "$root/tests/positive/explode_multi_let.hphp"

# Pure-rt Milestone 5: iarr, str_repeat, ltrim/rtrim, substr_count, basename/dirname/is_dir, isset/unset, abs/min/max.
cat > "$tmp/pure_m5.hphp" <<'PHP'
<?php
$ia = iarr_new(4);
iarr_set($ia, 0, 10);
iarr_set($ia, 1, 20);
iarr_set($ia, 2, 30);
println(iarr_get($ia, 0) + iarr_get($ia, 1) + iarr_get($ia, 2));
unsafe { iarr_release($ia); }

println(str_repeat("ab", 3));
println("[" . ltrim("  hi  ") . "]");
println("[" . rtrim("  hi  ") . "]");
println(substr_count("abababa", "aba"));
println(dirname("/a/b/c.txt"));
println(basename("/a/b/c.txt", ".txt"));
println(is_dir("/tmp") ? "dir" : "nodir");
println(is_dir("/no_such_dir_xyz") ? "dir" : "nodir");

$m = ["a" => 1, "b" => 2];
println(isset($m["a"]) ? "yes" : "no");
unset($m["a"]);
println(isset($m["a"]) ? "yes" : "no");
println(count($m));

println(abs(-7) . "," . min(3, 9) . "," . max(3, 9));
PHP
check_match "pure_m5" "$tmp/pure_m5.hphp"
check_match "closure_class_param" "$root/tests/positive/closure_class_param.hphp"
check_match "memory_region_local" "$root/tests/positive/memory_region_local.hphp"
check_match "ownership_json_roundtrip" "$root/tests/positive/ownership_json_roundtrip.hphp"

# Pure-rt Milestone 6: capturing closures, by-ref capture, higher-order calls, is_callable.
cat > "$tmp/pure_closures.hphp" <<'PHP'
<?php
$base = 10;
$add = function($x) use ($base) {
    return $x + $base;
};
println(is_callable($add) ? "clo_yes" : "clo_no");
println(is_callable(42) ? "int_yes" : "int_no");
println($add(5));

function apply_twice($fn, $v) {
    return $fn($fn($v));
}
println(apply_twice($add, 2));

$acc = 1;
$bump = function($d) use (&$acc) {
    $acc = $acc + $d;
    return $acc;
};
println($bump(4));
println($bump(5));
println($acc);
PHP
check_match "pure_closures" "$tmp/pure_closures.hphp"

# Pure-rt Milestone 6: array_splice, array_merge, sys_get_temp_dir, json_encode/json_decode.
cat > "$tmp/pure_splice_json.hphp" <<'PHP'
<?php
$a = [1, 2, 3, 4, 5];
$rem = array_splice($a, 1, 2, [20, 30, 40]);
println(implode(",", $rem));
println(implode(",", $a));

$m1 = ["a" => 1, "b" => 2];
$m2 = ["b" => 9, "c" => 3];
$mg = array_merge($m1, $m2);
println($mg["a"] . "," . $mg["b"] . "," . $mg["c"]);
println(sys_get_temp_dir());

$doc = ["ok" => true, "nums" => [1, -2, 3], "msg" => "hi\n\"world\""];
$j = json_encode($doc);
println($j);
$d = json_decode($j, true);
println($d["msg"]);
println($d["nums"][1]);
println(json_encode([1, 2], 1));
PHP
check_match "pure_splice_json" "$tmp/pure_splice_json.hphp"
check_match "controlflow" "$root/tests/positive/controlflow.hphp"
check_match "lib_testing" "$root/tests/positive/lib_testing.hphp"
check_match "ownership_arrays_move" "$root/tests/positive/ownership_arrays_move.hphp"

# Pure-rt Milestone 7: try/catch/finally/rethrow & catching runtime intdiv(1,0).
cat > "$tmp/pure_exceptions.hphp" <<'PHP'
<?php
$log = [];
try {
    $log[] = "a";
    throw "boom";
    $log[] = "unreachable";
} catch ($e) {
    $log[] = "caught:" . $e;
} finally {
    $log[] = "fin1";
}

try {
    try {
        throw "inner";
    } catch ($e1) {
        $log[] = "inner:" . $e1;
        throw "outer:" . $e1;
    } finally {
        $log[] = "fin_in";
    }
} catch ($e2) {
    $log[] = "re:" . $e2;
}

try {
    $x = intdiv(1, 0);
    $log[] = "bad:" . $x;
} catch ($e3) {
    $log[] = "div0_caught";
}

println(implode("|", $log));
PHP
check_match "pure_exceptions" "$tmp/pure_exceptions.hphp"

# Pure-rt Milestone 7: StringBuilder twins, base64/hex/dechex, gettype, str_split/pad, array_fill/unique/shift/unshift, date, fopen/fwrite/fread/fclose.
cat > "$tmp/pure_m7.hphp" <<'PHP'
<?php
$sb = sb_new();
sb_put($sb, "val=");
sb_int($sb, 42);
unsafe { println(sb_take($sb)); }

$b64 = base64_encode("HolyPHP!");
println($b64);
println(base64_decode($b64));
$hx = bin2hex("AB");
println($hx . ":" . hex2bin($hx));
println(dechex(255));
println(gettype(null) . "," . gettype(1) . "," . gettype("s") . "," . gettype([1]) . "," . gettype(true));
println(implode("-", str_split("abcdef", 2)));
println("[" . str_pad("hi", 5, ".") . "]");
println(implode(",", array_fill(0, 3, 7)));
println(implode(",", array_unique([1, 2, 1, 3, 2])));

$q = [10, 20, 30];
println(array_shift($q));
println(array_unshift($q, 5));
println(implode(",", $q));

println(date("Y-m-d H:i:s", 0));

$p = "/tmp/hphp_pure_rt_m7_io.txt";
$fh = fopen($p, "w");
println(fwrite($fh, "stream-ok"));
println(fclose($fh) ? "c1" : "e1");
$fh2 = fopen($p, "r");
println(fread($fh2, 64));
println(fclose($fh2) ? "c2" : "e2");
unlink($p);
PHP
TZ=UTC check_match "pure_m7" "$tmp/pure_m7.hphp"
check_match "contracts_ergonomics" "$root/tests/positive/contracts_ergonomics.hphp"
check_match "isset_nested_missing" "$root/tests/positive/isset_nested_missing.hphp"
check_match "memory_cow_unset" "$root/tests/positive/memory_cow_unset.hphp"
check_match "nested_array_append" "$root/tests/positive/nested_array_append.hphp"
check_match "borrow_builtin_mutation" "$root/tests/positive/borrow_builtin_mutation.hphp"
check_match "switch_narrow" "$root/tests/positive/switch_narrow.hphp"
check_match "ownership_misc_sb" "$root/tests/positive/ownership_misc_sb.hphp"
check_match "ownership_net_bounds" "$root/tests/positive/ownership_net_bounds.hphp"

# Pure-rt Milestone 8: sprintf, urlencode/urldecode, http_build_query, filesize/is_file/pathinfo, checkdate, html_entity_decode, sort/rsort.
cat > "$tmp/pure_m8.hphp" <<'PHP'
<?php
println(sprintf("id=%04d hex=%x name=%.3s", 7, 255, "HolyPHP"));
$enc = urlencode("a b&c=d");
println($enc . "|" . urldecode($enc));
println(http_build_query(["a" => "1 2", "b" => "x"]));
println(html_entity_decode("&lt;a href=&quot;x&quot;&gt;a&amp;b&lt;/a&gt;"));
println((checkdate(2, 29, 2024) ? "leap" : "no") . "," . (checkdate(2, 29, 2023) ? "bad" : "ok"));

$s = [5, 1, 4, 2, 3];
sort($s);
println(implode(",", $s));
rsort($s);
println(implode(",", $s));

$p = "/tmp/hphp_pure_rt_m8_stat.txt";
file_put_contents($p, "12345678");
println(is_file($p) ? "file" : "no");
println(filesize($p));
println(pathinfo($p, 4) . "|" . pathinfo($p, 8));
unlink($p);
PHP
check_match "pure_m8" "$tmp/pure_m8.hphp"
check_match "array_loose_eq" "$root/tests/positive/array_loose_eq.hphp"
check_match "array_sum_overflow" "$root/tests/positive/array_sum_overflow.hphp"
check_match "cast_string_numeric" "$root/tests/positive/cast_string_numeric.hphp"
check_match "codegen_regress" "$root/tests/positive/codegen_regress.hphp"
check_match "concat_number_format" "$root/tests/positive/concat_number_format.hphp"
check_match "explode_chars" "$root/tests/positive/explode_chars.hphp"
check_match "index_bounds" "$root/tests/positive/index_bounds.hphp"
check_match "nullobj" "$root/tests/positive/nullobj.hphp"
check_match "ownership_io_contents" "$root/tests/positive/ownership_io_contents.hphp"
check_match "ownership_json_encode" "$root/tests/positive/ownership_json_encode.hphp"
check_match "ownership_misc_iarr" "$root/tests/positive/ownership_misc_iarr.hphp"
check_match "ownership_net_parse_url" "$root/tests/positive/ownership_net_parse_url.hphp"
check_match "strict" "$root/tests/positive/strict.hphp"
check_match "borrow_two_byref" "$root/tests/positive/borrow_two_byref.hphp"
check_match "mixedops" "$root/tests/positive/mixedops.hphp"
check_match "values" "$root/tests/positive/values.hphp"

# Pure-rt Milestone 10: env overlay, float math, time/sleep/strtotime, crypto/JWT, JSON fields,
# unsafe memory, CLI/argv, streams/paths, strings, higher-order arrays & sorts, debug/serialize.
check_match "hmac_sha256_vectors" "$root/tests/positive/hmac_sha256_vectors.hphp"
check_match "password_hash" "$root/tests/positive/password_hash.hphp"
check_match "putenv_lifetime" "$root/tests/positive/putenv_lifetime.hphp"
check_match "lib_dotenv" "$root/tests/positive/lib_dotenv.hphp"
check_match "lib_cli" "$root/tests/positive/lib_cli.hphp"
check_match "unsafe_memory_builtins" "$root/tests/positive/unsafe_memory_builtins.hphp"
TZ=UTC check_match "ownership_date_parse" "$root/tests/positive/ownership_date_parse.hphp"
TZ=UTC check_match "ownership_date_misc" "$root/tests/positive/ownership_date_misc.hphp"
TZ=UTC check_match "ownership_date_clock" "$root/tests/positive/ownership_date_clock.hphp"
TZ=UTC check_match "ownership_date_loop" "$root/tests/positive/ownership_date_loop.hphp"
check_match "ownership_io_paths" "$root/tests/positive/ownership_io_paths.hphp"
check_match "ownership_io_readwrite" "$root/tests/positive/ownership_io_readwrite.hphp"
check_match "ownership_io_files" "$root/tests/positive/ownership_io_files.hphp"
check_match "ownership_io_loop" "$root/tests/positive/ownership_io_loop.hphp"
check_match "ownership_json_fields" "$root/tests/positive/ownership_json_fields.hphp"
check_match "ownership_net_jwt" "$root/tests/positive/ownership_net_jwt.hphp"
check_match "ownership_math_scalar" "$root/tests/positive/ownership_math_scalar.hphp"
check_match "ownership_math_types" "$root/tests/positive/ownership_math_types.hphp"
check_match "ownership_math_serialize" "$root/tests/positive/ownership_math_serialize.hphp"
check_match "ownership_strings_split_join" "$root/tests/positive/ownership_strings_split_join.hphp"
check_match "ownership_strings_copy" "$root/tests/positive/ownership_strings_copy.hphp"
check_match "ownership_strings_misc" "$root/tests/positive/ownership_strings_misc.hphp"
check_match "ownership_strings_replace" "$root/tests/positive/ownership_strings_replace.hphp"
check_match "ownership_strings_hashes" "$root/tests/positive/ownership_strings_hashes.hphp"
check_match "ownership_misc_crypto" "$root/tests/positive/ownership_misc_crypto.hphp"
check_match "ownership_arrays_loop" "$root/tests/positive/ownership_arrays_loop.hphp"
check_match "ownership_arrays_map" "$root/tests/positive/ownership_arrays_map.hphp"
check_match "ownership_arrays_borrow" "$root/tests/positive/ownership_arrays_borrow.hphp"
check_match "ownership_arrays_slice" "$root/tests/positive/ownership_arrays_slice.hphp"
check_match "ownership_arrays_sort" "$root/tests/positive/ownership_arrays_sort.hphp"
check_match "ownership_arrays_setops" "$root/tests/positive/ownership_arrays_setops.hphp"

# Pure-rt Milestone 11: regex engine, dirs/glob, hashes/baseconv, math/trig/RNG,
# unserialize, ctype, json_validate, raw memory, runtime diagnostics, and i128.
check_match "ownership_regex_match" "$root/tests/positive/ownership_regex_match.hphp"
check_match "ownership_regex_all" "$root/tests/positive/ownership_regex_all.hphp"
check_match "ownership_regex_replace" "$root/tests/positive/ownership_regex_replace.hphp"
check_match "ownership_regex_split" "$root/tests/positive/ownership_regex_split.hphp"
check_match "ownership_regex_grep" "$root/tests/positive/ownership_regex_grep.hphp"
check_match "ownership_regex_loop" "$root/tests/positive/ownership_regex_loop.hphp"
check_match "ownership_regex_invalid" "$root/tests/positive/ownership_regex_invalid.hphp"
check_match "ownership_io_dirs" "$root/tests/positive/ownership_io_dirs.hphp"
check_match "ownership_strings_case" "$root/tests/positive/ownership_strings_case.hphp"
check_match "ownership_strings_encoding" "$root/tests/positive/ownership_strings_encoding.hphp"
check_match "ownership_math_int" "$root/tests/positive/ownership_math_int.hphp"
check_match "ownership_math_trig" "$root/tests/positive/ownership_math_trig.hphp"
TZ=UTC check_match "builtins_regress_1_1" "$root/tests/positive/builtins_regress_1_1.hphp"
check_match "php_stdlib_ctype_json_random" "$root/tests/positive/php_stdlib_ctype_json_random.hphp"
check_match "ownership_misc_unsafe" "$root/tests/positive/ownership_misc_unsafe.hphp"
check_match "ownership_misc_runtime" "$root/tests/positive/ownership_misc_runtime.hphp"
check_match "i128_basic" "$root/tests/positive/i128_basic.hphp"

# Pure-rt Milestone 12: subprocesses (fork/pipe2/execve/wait4), pure-HolyPHP zlib/DEFLATE,
# Cycle-GC + weak-refs, stream sockets, pure-syscall HTTP/1.1 client, mysql_escape.
check_match "ownership_io_process" "$root/tests/positive/ownership_io_process.hphp"
check_match "mini_app_task_engine" "$root/tests/positive/mini_app_task_engine.hphp"
check_match "memory_weak_property" "$root/tests/positive/memory_weak_property.hphp"
check_match "ownership_net_http" "$root/tests/positive/ownership_net_http.hphp"
check_match "ownership_net_misc" "$root/tests/positive/ownership_net_misc.hphp"
check_match "lib_http" "$root/tests/positive/lib_http.hphp"
check_match "modern8" "$root/tests/positive/modern8.hphp"
TZ=UTC check_match "modules" "$root/tests/positive/modules.hphp"

# Pure-rt Milestone 13: genuine zero-libc multithreading (clone/futex/atomics/TLS),
# challenge_runtime helpers, headless UI/HTML canvas & CSS, POSIX/pkg_config/proc/mail.
check_match "ownership_misc_threads" "$root/tests/positive/ownership_misc_threads.hphp"
check_match "thread_capture_move_array" "$root/tests/positive/thread_capture_move_array.hphp"
check_match "thread_indirect_callback" "$root/tests/positive/thread_indirect_callback.hphp"
check_match "thread_capture_sync" "$root/tests/positive/thread_capture_sync.hphp"
check_match "thread_channel_wrapper_move" "$root/tests/positive/thread_channel_wrapper_move.hphp"
check_match "thread_parallel_map" "$root/tests/positive/thread_parallel_map.hphp"
check_match "challenge_runtime" "$root/tests/positive/challenge_runtime.hphp"
check_match "ui_css_cursor" "$root/tests/positive/ui_css_cursor.hphp"
check_match "html_css" "$root/tests/positive/html_css.hphp"
check_match "html_layout" "$root/tests/positive/html_layout.hphp"
check_match "html_view_null_theme" "$root/tests/positive/html_view_null_theme.hphp"
check_match "php_stdlib_config_mail" "$root/tests/positive/php_stdlib_config_mail.hphp"

# Pure-rt Milestone 14: zero-libc self-hosted compiler support (iarr/sb/passthru),
# clipboard (ide_editor), SHA-384/512 + filter + hash suite, LZ77/fixed-Huffman zlib + OB.
check_match "ide_editor" "$root/tests/positive/ide_editor.hphp"
check_match "php_stdlib_arrays_filter_hash" "$root/tests/positive/php_stdlib_arrays_filter_hash.hphp"
check_match "php_stdlib_m2_zlib" "$root/tests/positive/php_stdlib_m2_zlib.hphp"

# Pure-rt Milestone 15: PHP-8 stdlib wave 2 (builtins compat, strings/math/net/pack, DateTime/TimeZone/NOAA sun).
check_match "php_builtins_compat" "$root/tests/positive/php_builtins_compat.hphp"
check_match "php_stdlib_strings_math" "$root/tests/positive/php_stdlib_strings_math.hphp"
TZ=UTC check_match "php_stdlib_m2_date" "$root/tests/positive/php_stdlib_m2_date.hphp"

# Pure-rt Milestone 16: finfo/tokenizer/session, posix/standard, core/SPL/OPcache, HTTP/headers/OB/streams/sockets.
check_match "php_stdlib_m3_finfo_tok_session" "$root/tests/positive/php_stdlib_m3_finfo_tok_session.hphp"
check_match "php_stdlib_m4_posix_standard" "$root/tests/positive/php_stdlib_m4_posix_standard.hphp"
check_match "php_stdlib_m4_core_spl_opcache" "$root/tests/positive/php_stdlib_m4_core_spl_opcache.hphp"
check_match "php_stdlib_m3_http_streams" "$root/tests/positive/php_stdlib_m3_http_streams.hphp"

# Pure-rt Milestone 17: fs/OB/date/mb/posix, standard_utils, curl/mysqli/PDO.
TZ=UTC check_match "php_stdlib_fs_ob_date_mb_posix" "$root/tests/positive/php_stdlib_fs_ob_date_mb_posix.hphp"
check_match "php_stdlib_m3_standard_utils" "$root/tests/positive/php_stdlib_m3_standard_utils.hphp"
check_match "php_stdlib_m4_curl_mysqli_pdo" "$root/tests/positive/php_stdlib_m4_curl_mysqli_pdo.hphp"

# Pure-rt Milestone 18: iconv/mbstring/pcre callbacks, XML/SimpleXML/XMLWriter, OpenSSL FIPS-197 AES/PKI.
check_match "php_stdlib_m2_iconv_mbstring_pcre" "$root/tests/positive/php_stdlib_m2_iconv_mbstring_pcre.hphp"
check_match "php_stdlib_m3_xml" "$root/tests/positive/php_stdlib_m3_xml.hphp"
check_match "php_stdlib_m4_openssl" "$root/tests/positive/php_stdlib_m4_openssl.hphp"

# Pure-rt Milestone 19: pure-HolyPHP SQLite3 file-format & B-tree cursor engine + str_i64_at (0 linkfail!).
check_match "ownership_misc_sqlite" "$root/tests/positive/ownership_misc_sqlite.hphp"
check_match "safe_runtime_wrappers" "$root/tests/positive/safe_runtime_wrappers.hphp"
check_match "bt_cursor" "$root/tests/positive/bt_cursor.hphp"

echo "pure-rt tests passed"
