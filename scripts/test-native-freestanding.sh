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

# Multi-module emit --freestanding --emit=obj with export fn, extern fn, u64/u8,
# inline raw memory / volatile builtins, and //@ in / //@ out contracts.
cat > "$tmp/helper.hphp" <<'PHP'
//@ in $x > 0 && $x < 100
//@ out $return >= 2 && $return <= 200
export fn fs_helper_double(u64 $x): u64 {
    return $x * 2;
}
PHP
"$compiler" emit --freestanding --emit=obj "$tmp/helper.hphp" -o "$tmp/helper.o"
nm -g "$tmp/helper.o" | grep -q ' T fs_helper_double$'
if nm "$tmp/helper.o" | grep -Eq ' hp_| hpbi_'; then
    echo "unexpected runtime symbol in helper.o" >&2
    exit 1
fi

cat > "$tmp/mod.hphp" <<'PHP'
//@ in $x > 0 && $x < 100
extern fn fs_helper_double(u64 $x): u64;

//@ in $addr > 0
export fn fs_rw_byte(u64 $addr, u8 $v): u8 {
    unsafe {
        volatile_write_u8($addr, $v);
        return volatile_read_u8($addr);
    }
}

export fn fs_call_ext(): u64 {
    return fs_helper_double(21);
}
PHP
"$compiler" emit --freestanding --emit=obj "$tmp/mod.hphp" -o "$tmp/mod.o"
nm -g "$tmp/mod.o" | grep -q ' T fs_rw_byte$'
nm -g "$tmp/mod.o" | grep -q ' T fs_call_ext$'
nm -g "$tmp/mod.o" | grep -q ' U fs_helper_double$'
if nm "$tmp/mod.o" | grep -Eq ' hp_| hpbi_'; then
    echo "unexpected runtime symbol in mod.o" >&2
    exit 1
fi

"$compiler" emit --freestanding --emit=asm "$tmp/mod.hphp" -o "$tmp/mod.s"
test -s "$tmp/mod.s"
"$compiler" emit --freestanding --emit=ir "$tmp/mod.hphp" -o "$tmp/mod.ir"
grep -q 'fn export @fs_rw_byte' "$tmp/mod.ir"

# Check mode rejects top-level statements and accepts freestanding functions.
"$compiler" check --freestanding "$tmp/mod.hphp" > "$tmp/log" 2>&1
cat > "$tmp/script_stmt.hphp" <<'PHP'
$x = 1;
PHP
if "$compiler" check --freestanding "$tmp/script_stmt.hphp" > "$tmp/log" 2>&1; then
    echo "freestanding check unexpectedly accepted top-level statement" >&2
    exit 1
fi

# Negative contract check under emit --freestanding.
cat > "$tmp/bad_contract.hphp" <<'PHP'
//@ in $x > 0
extern fn need_pos(u64 $x): u64;

export fn call_bad(u64 $x): u64 {
    return need_pos($x);
}
PHP
if "$compiler" emit --freestanding --emit=obj "$tmp/bad_contract.hphp" -o "$tmp/bad.o" > "$tmp/log" 2>&1; then
    echo "unproven contract unexpectedly accepted in freestanding emit" >&2
    exit 1
fi
grep -q 'contract' "$tmp/log"

# Negative hosted runtime check under emit --freestanding --emit=obj.
if "$compiler" emit --freestanding --emit=obj "$tmp/runtime.hphp" -o "$tmp/runtime.o" > "$tmp/log" 2>&1; then
    echo "hosted runtime unexpectedly accepted in freestanding emit obj" >&2
    exit 1
fi
grep -q 'unsupported runtime symbol' "$tmp/log"

# Link two freestanding ELF64 objects produced by the self-hosted compiler and execute.
cat > "$tmp/main_ext.hphp" <<'PHP'
//@ in $x > 0 && $x < 100
extern fn fs_helper_double(u64 $x): u64;

export fn kernel_main(): u64 {
    return fs_helper_double(21);
}
PHP
"$compiler" emit --freestanding --emit=obj "$tmp/main_ext.hphp" -o "$tmp/main_ext.o"
cat > "$tmp/entry.s" <<'ASM'
.global _start
.extern kernel_main
.text
_start:
    call kernel_main
    mov %rax, %rdi
    mov $60, %eax
    syscall
    ud2
ASM
as -o "$tmp/entry.o" "$tmp/entry.s"
ld -m elf_x86_64 -static --no-undefined -e _start -o "$tmp/linked" "$tmp/entry.o" "$tmp/main_ext.o" "$tmp/helper.o"
set +e
"$tmp/linked"
rc2=$?
set -e
test "$rc2" -eq 42

echo "native freestanding tests passed"
