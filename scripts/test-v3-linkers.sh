#!/usr/bin/env bash
# test-v3-linkers.sh — Automated HolyPHP 3.0.0 regression tests for:
#   - Zero-toolchain Linux ELF64 build & run (empty PATH, static, W^X, deterministic)
#   - Removed legacy C11 runtime flags (--c-rt, --legacy-c-rt)
#   - Zero-toolchain Win64 PE32+ cross-compile (deterministic, strict DLL whitelist, Wine)
#   - Core CLI commands (--version, doctor, check, doc, fmt, emit)
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
hphp="${HPHP:-$root/hphp}"

if [[ ! -x "$hphp" ]]; then
    echo "test-v3-linkers: compiler not executable: $hphp" >&2
    exit 1
fi

tmp="$(mktemp -d /tmp/hphp_v3_linkers.XXXXXX)"
trap 'rm -rf "$tmp"' EXIT

pass=0
fail=0

ok() {
    echo "PASS: $1"
    pass=$((pass + 1))
}

ko() {
    echo "FAIL: $1" >&2
    if [[ -n "${2:-}" ]]; then
        echo "  detail: $2" >&2
    fi
    fail=$((fail + 1))
}

# Create test fixture program
src="$tmp/hello_v3.hphp"
cat > "$src" <<'PHP'
<?php
fn fib(int $n): int {
    if ($n <= 1) {
        return $n;
    }
    return fib($n - 1) + fib($n - 2);
}

$msg = "HolyPHP-v3:" . fib(10) . ":" . strlen("linker");
echo $msg, "\n";
PHP
expected_out="HolyPHP-v3:55:6"

# ==============================================================================
# 1. Linux ELF64 build & run with strictly EMPTY PATH (zero ld/gcc/as)
# ==============================================================================
lin1="$tmp/app_lin_1"
lin2="$tmp/app_lin_2"

if env PATH="" HPHP_NO_CACHE=1 "$hphp" build --no-cache "$src" -o "$lin1" >"$tmp/lin1.log" 2>&1; then
    ok "linux build succeeds with empty PATH"
else
    ko "linux build succeeds with empty PATH" "$(cat "$tmp/lin1.log")"
fi

if env PATH="" HPHP_NO_CACHE=1 "$hphp" build --no-cache "$src" -o "$lin2" >"$tmp/lin2.log" 2>&1; then
    ok "linux second build succeeds with empty PATH"
else
    ko "linux second build succeeds with empty PATH" "$(cat "$tmp/lin2.log")"
fi

if [[ -x "$lin1" ]]; then
    lin_out="$("$lin1")"
    if [[ "$lin_out" == "$expected_out" ]]; then
        ok "linux built ELF64 executes cleanly ($lin_out)"
    else
        ko "linux built ELF64 executes cleanly" "expected '$expected_out', got '$lin_out'"
    fi
else
    ko "linux built ELF64 is executable" "$lin1 missing or not +x"
fi

if run_out="$(env PATH="" HPHP_NO_CACHE=1 "$hphp" run "$src" 2>"$tmp/run.err")"; then
    if [[ "$run_out" == "$expected_out" ]]; then
        ok "hphp run succeeds with empty PATH ($run_out)"
    else
        ko "hphp run succeeds with empty PATH" "expected '$expected_out', got '$run_out'"
    fi
else
    ko "hphp run succeeds with empty PATH" "$(cat "$tmp/run.err")"
fi

# Inspect ELF64 program headers: static zero-libc, no INTERP, no DYNAMIC, W^X
if [[ -f "$lin1" ]]; then
    phdrs="$(readelf -lW "$lin1")"
    if echo "$phdrs" | grep -q 'LOAD'; then
        ok "ELF64 contains PT_LOAD segments"
    else
        ko "ELF64 contains PT_LOAD segments" "$phdrs"
    fi

    if echo "$phdrs" | grep -Eq '\bINTERP\b|\bDYNAMIC\b'; then
        ko "ELF64 is static zero-libc (no INTERP/DYNAMIC)" "$(echo "$phdrs" | grep -E 'INTERP|DYNAMIC')"
    else
        ok "ELF64 is static zero-libc (no INTERP, no DYNAMIC)"
    fi

    # W^X check: no program header may have both W and E flags (e.g. RWE or WE)
    wx_bad="$(echo "$phdrs" | awk '
        /^[[:space:]]*(LOAD|GNU_STACK|TLS|DYNAMIC|INTERP|NOTE|PHDR)/ {
            # Flags appear between MemSiz (col 6) and Align (last col)
            flags = ""
            for (i = 7; i < NF; i++) flags = flags $i
            if (index(flags, "W") > 0 && index(flags, "E") > 0) print $0
        }
    ')"
    if [[ -n "$wx_bad" ]]; then
        ko "ELF64 enforces W^X (no writable+executable segments)" "$wx_bad"
    else
        ok "ELF64 enforces W^X (no RWE/WE segments)"
    fi
fi

# Deterministic ELF64 output
if [[ -f "$lin1" && -f "$lin2" ]]; then
    sha_lin1="$(sha256sum "$lin1" | awk '{print $1}')"
    sha_lin2="$(sha256sum "$lin2" | awk '{print $1}')"
    if [[ -n "$sha_lin1" && "$sha_lin1" == "$sha_lin2" ]]; then
        ok "ELF64 output is deterministic (sha256=${sha_lin1:0:16}...)"
    else
        ko "ELF64 output is deterministic" "lin1=$sha_lin1 lin2=$sha_lin2"
    fi
fi

# ==============================================================================
# 2. Removed legacy C11 runtime flags (--c-rt and --legacy-c-rt)
# ==============================================================================
for flag in --c-rt --legacy-c-rt; do
    set +e
    msg="$(env PATH="" "$hphp" build "$flag" "$src" -o "$tmp/removed_${flag#--}" 2>&1)"
    rc=$?
    set -e
    if [[ "$rc" -ne 0 ]] && echo "$msg" | grep -qiE 'removed in HolyPHP 3\.0\.0|legacy C11 runtime'; then
        ok "hphp build $flag fails with removal message (exit=$rc)"
    else
        ko "hphp build $flag fails with removal message" "rc=$rc msg=$msg"
    fi
done

# ==============================================================================
# 3. Win64 cross-compile (--target=win64) with strictly EMPTY PATH
# ==============================================================================
win1="$tmp/app_win_1.exe"
win2="$tmp/app_win_2.exe"

if env PATH="" HPHP_NO_CACHE=1 "$hphp" build --target=win64 --no-cache "$src" -o "$win1" >"$tmp/win1.log" 2>&1; then
    ok "win64 build succeeds with empty PATH"
else
    ko "win64 build succeeds with empty PATH" "$(cat "$tmp/win1.log")"
fi

if env PATH="" HPHP_NO_CACHE=1 "$hphp" build --target=win64 --no-cache "$src" -o "$win2" >"$tmp/win2.log" 2>&1; then
    ok "win64 second build succeeds with empty PATH"
else
    ko "win64 second build succeeds with empty PATH" "$(cat "$tmp/win2.log")"
fi

# Deterministic PE32+ output
if [[ -f "$win1" && -f "$win2" ]]; then
    sha_win1="$(sha256sum "$win1" | awk '{print $1}')"
    sha_win2="$(sha256sum "$win2" | awk '{print $1}')"
    if [[ -n "$sha_win1" && "$sha_win1" == "$sha_win2" ]]; then
        ok "PE32+ output is deterministic (sha256=${sha_win1:0:16}...)"
    else
        ko "PE32+ output is deterministic" "win1=$sha_win1 win2=$sha_win2"
    fi
fi

# Verify PE32+ format and strict DLL import whitelist
objdump_bin=""
if command -v objdump >/dev/null 2>&1; then
    objdump_bin="objdump"
elif command -v x86_64-w64-mingw32-objdump >/dev/null 2>&1; then
    objdump_bin="x86_64-w64-mingw32-objdump"
fi

if [[ -f "$win1" && -n "$objdump_bin" ]]; then
    if "$objdump_bin" -f "$win1" 2>/dev/null | grep -qi 'pei-x86-64'; then
        ok "win64 artifact is PE32+ (pei-x86-64)"
    else
        ko "win64 artifact is PE32+ (pei-x86-64)" "$("$objdump_bin" -f "$win1" 2>&1 || true)"
    fi

    dlls="$("$objdump_bin" -p "$win1" 2>/dev/null | awk '/DLL Name:/{print $3}' | sort -u)"
    if [[ -z "$dlls" ]]; then
        ko "win64 PE32+ has expected DLL import table" "no DLL Name entries found"
    else
        bad_dlls="$(echo "$dlls" | grep -Eiv '^(ADVAPI32|KERNEL32|WS2_32)\.dll$' || true)"
        if [[ -n "$bad_dlls" ]]; then
            ko "win64 DLL imports strictly subset of ADVAPI32/KERNEL32/WS2_32" "forbidden: $bad_dlls"
        else
            ok "win64 DLL imports strictly whitelisted ($(echo "$dlls" | tr '\n' ' ' | sed 's/ $//'))"
        fi
    fi
else
    ko "win64 PE32+ inspection" "missing $win1 or objdump"
fi

# Optional Wine execution check
if [[ -f "$win1" ]]; then
    if command -v wine >/dev/null 2>&1; then
        set +e
        wine_raw="$(WINEDEBUG=-all wine "$win1" 2>"$tmp/wine.err")"
        wine_rc=$?
        set -e
        wine_out="$(printf '%s' "$wine_raw" | tr -d '\r')"
        if [[ "$wine_rc" -eq 0 && "$wine_out" == "$expected_out" ]]; then
            ok "win64 PE32+ executes under wine ($wine_out, exit=0)"
        else
            ko "win64 PE32+ executes under wine" "rc=$wine_rc out='$wine_out' err='$(head -n 5 "$tmp/wine.err")'"
        fi
    else
        echo "SKIP: wine not installed; skipping Win64 execution check"
    fi
fi

# ==============================================================================
# 4. CLI commands (--version, doctor, check, doc strlen, fmt, emit)
# ==============================================================================
ver_out="$("$hphp" --version 2>&1)"
if echo "$ver_out" | grep -qE 'HolyPHP 3\.0\.[0-9]+'; then
    ok "CLI --version ($ver_out)"
else
    ko "CLI --version" "got: $ver_out"
fi

if doc_out="$(env PATH="" "$hphp" doctor 2>&1)" && echo "$doc_out" | grep -q 'All checks passed'; then
    ok "CLI doctor succeeds with empty PATH"
else
    ko "CLI doctor succeeds with empty PATH" "$doc_out"
fi

if chk_out="$("$hphp" check "$src" 2>&1)" && echo "$chk_out" | grep -q 'OK'; then
    ok "CLI check accepts valid program"
else
    ko "CLI check accepts valid program" "$chk_out"
fi

bad_src="$tmp/bad_type.hphp"
cat > "$bad_src" <<'PHP'
<?php
fn takes_int(int $x): int {
    return $x + 1;
}
takes_int("not-an-int");
PHP
set +e
bad_chk="$("$hphp" check "$bad_src" 2>&1)"
bad_rc=$?
set -e
if [[ "$bad_rc" -ne 0 ]]; then
    ok "CLI check rejects type error (exit=$bad_rc)"
else
    ko "CLI check rejects type error" "unexpectedly succeeded: $bad_chk"
fi

if strlen_doc="$("$hphp" doc strlen 2>&1)" && echo "$strlen_doc" | grep -q 'fn strlen'; then
    ok "CLI doc strlen returns builtin documentation"
else
    ko "CLI doc strlen returns builtin documentation" "$strlen_doc"
fi

unfmt="$tmp/unfmt.hphp"
cat > "$unfmt" <<'PHP'
<?php
fn bump(int $x): int {
if ($x > 0) {
return $x + 1;
}
return 0;
}
PHP
if fmt_out="$("$hphp" fmt "$unfmt" 2>&1)" && echo "$fmt_out" | grep -q '^        return \$x + 1;$'; then
    ok "CLI fmt indents and formats source code"
else
    ko "CLI fmt indents and formats source code" "$fmt_out"
fi

set +e
"$hphp" fmt --check "$unfmt" >"$tmp/fmt_unfmt.log" 2>&1
unfmt_rc=$?
set -e
if [[ "$unfmt_rc" -ne 0 ]]; then
    ok "CLI fmt --check rejects unformatted file (exit=$unfmt_rc)"
else
    ko "CLI fmt --check rejects unformatted file" "$(cat "$tmp/fmt_unfmt.log")"
fi

if "$hphp" fmt --check "$src" >"$tmp/fmt_check.log" 2>&1; then
    ok "CLI fmt --check passes on formatted file"
else
    ko "CLI fmt --check passes on formatted file" "$(cat "$tmp/fmt_check.log")"
fi

if ir_out="$("$hphp" emit --emit=ir "$src" 2>&1)" && echo "$ir_out" | grep -q 'fn @hp_main'; then
    ok "CLI emit --emit=ir produces HolyPHP IR"
else
    ko "CLI emit --emit=ir produces HolyPHP IR" "$(echo "$ir_out" | head -n 10)"
fi

if asm_out="$("$hphp" emit --emit=asm "$src" 2>&1)" && echo "$asm_out" | grep -q 'hp_main'; then
    ok "CLI emit --emit=asm produces x86-64 assembly"
else
    ko "CLI emit --emit=asm produces x86-64 assembly" "$(echo "$asm_out" | head -n 10)"
fi

echo "=== test-v3-linkers summary: $pass passed, $fail failed ==="
if [[ "$fail" -ne 0 ]]; then
    exit 1
fi
