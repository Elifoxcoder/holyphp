#!/usr/bin/env bash
# test-pure-rt-win64.sh — Verify pure-HolyPHP zero-C11 / zero-msvcrt Windows x86-64
# runtime binaries compiled with --target=windows (default pure-rt) under Wine.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
compiler="${HPHP:-$root/build/hphp-stage3}"
wine_bin="${WINE_BIN:-wine}"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

if [[ ! -x "$compiler" ]]; then
    echo "test-pure-rt-win64: missing compiler $compiler" >&2
    exit 1
fi
if [[ ! -f "$root/build/runtime-pure/hphp_rt_pure_win64.obj" ]]; then
    HPHP="$compiler" bash "$root/scripts/build-pure-runtime.sh" --win64
fi

tests=(
    hello
    concat_many
    if_else_scalar_locals
    string_index_compare
    borrow_new_object
    nullable
    match_narrow
    explode_multi_let
    closure_class_param
    borrow_closure_unrelated
    foreach_array_keys
    array_unset_keys
    nested_array_append
    controlflow
    putenv_lifetime
    ownership_json_roundtrip
    ownership_json_decode
    ownership_json_encode
    ownership_arrays_move
    ownership_arrays_map
    ownership_arrays_sort
    ownership_date_clock
    ownership_io_files
    ownership_io_dirs
    ownership_io_process
    ownership_net_http
    ownership_misc_sqlite
    safe_runtime_wrappers
    bt_cursor
    hmac_sha256_vectors
    password_hash
    php_stdlib_arrays_filter_hash
    php_stdlib_ctype_json_random
    php_stdlib_m2_zlib
    php_stdlib_strings_math
    php_stdlib_m3_xml
    php_stdlib_m3_http_streams
    php_stdlib_m4_openssl
    thread_parallel_map
    thread_channel_wrapper_move
    challenge_runtime
)

pass=0
fail=0

for t in "${tests[@]}"; do
    src="$root/tests/positive/${t}.hphp"
    if [[ ! -f "$src" ]]; then
        echo "SKIP (missing): $t"
        continue
    fi
    exe_w="$tmp/${t}.exe"
    exe_l="$tmp/${t}_linux"
    if ! HPHP_WIN64_PURE_RT_OBJ="$root/build/runtime-pure/hphp_rt_pure_win64.obj" \
        "$compiler" build --target=windows --no-cache "$src" -o "$exe_w" >"$tmp/${t}.build.log" 2>&1; then
        echo "FAIL build win64: $t"
        cat "$tmp/${t}.build.log" >&2
        fail=$((fail + 1))
        continue
    fi
    # Verify zero forbidden DLL imports
    dlls="$(x86_64-w64-mingw32-objdump -p "$exe_w" | awk '/DLL Name:/{print tolower($3)}')"
    bad_dll="$(echo "$dlls" | grep -Ev '^(kernel32|ws2_32|advapi32)\.dll$' || true)"
    if [[ -n "$bad_dll" ]]; then
        echo "FAIL forbidden DLLs in $t: $bad_dll"
        fail=$((fail + 1))
        continue
    fi
    # Build Linux pure-rt reference for output parity
    if ! "$compiler" build --no-cache "$src" -o "$exe_l" >"$tmp/${t}.lbuild.log" 2>&1; then
        echo "FAIL build linux: $t"
        cat "$tmp/${t}.lbuild.log" >&2
        fail=$((fail + 1))
        continue
    fi
    rc_w=0
    rc_l=0
    WINEDEBUG=-all "$wine_bin" "$exe_w" >"$tmp/${t}.w.out" 2>"$tmp/${t}.w.err" || rc_w=$?
    "$exe_l" >"$tmp/${t}.l.out" 2>"$tmp/${t}.l.err" || rc_l=$?
    # Normalize CRLF -> LF for comparison
    tr -d '\r' < "$tmp/${t}.w.out" > "$tmp/${t}.w.lf"
    if [[ "$rc_w" != "$rc_l" ]]; then
        echo "FAIL exit code mismatch: $t (win64=$rc_w linux=$rc_l)"
        echo "  win err:" >&2
        head -n 10 "$tmp/${t}.w.err" >&2
        fail=$((fail + 1))
        continue
    fi
    if ! diff -u "$tmp/${t}.l.out" "$tmp/${t}.w.lf" >"$tmp/${t}.diff"; then
        echo "FAIL output mismatch: $t"
        head -n 30 "$tmp/${t}.diff" >&2
        fail=$((fail + 1))
        continue
    fi
    echo "win64 pure-rt ok: $t (zero-msvcrt, exit=$rc_w)"
    pass=$((pass + 1))
done

echo "=== Win64 pure-rt summary: $pass passed, $fail failed ==="
if [[ "$fail" -ne 0 ]]; then
    exit 1
fi
