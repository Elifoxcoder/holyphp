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

# Phase 2: Disassembly check for u16/u32 MMIO, port I/O, CPU control ops, MSR/CR/invlpg.
cat > "$tmp/hwops.hphp" <<'PHP'
export fn fs_hw_all(u64 $addr, u64 $val, u16 $port): u64 {
    unsafe {
        u16_set($addr, 1, $val);
        $a = u16_at($addr, 1);
        u32_set($addr, 1, $val);
        $b = u32_at($addr, 1);
        volatile_write_u16($addr, $val);
        $c = volatile_read_u16($addr);
        volatile_write_u32($addr, $val);
        $d = volatile_read_u32($addr);
        outb($port, $val);
        outw($port, $val);
        outl($port, $val);
        io_wait();
        $p1 = inb($port);
        $p2 = inw($port);
        $p3 = inl($port);
        cli();
        sti();
        hlt();
        $t = rdtsc();
        $c0 = read_cr0();
        $c2 = read_cr2();
        $c3 = read_cr3();
        write_cr3($c3);
        invlpg($addr);
        $m = rdmsr(0x1B);
        wrmsr(0x1B, $m);
        return $a + $b + $c + $d + $p1 + $p2 + $p3 + $t + $c0 + $c2 + $c3 + $m;
    }
}
PHP
"$compiler" emit --freestanding --emit=obj "$tmp/hwops.hphp" -o "$tmp/hwops.o"
test -z "$(nm -u "$tmp/hwops.o")"
if nm "$tmp/hwops.o" | grep -Eq ' hp_| hpbi_'; then
    echo "unexpected runtime symbol in hwops.o" >&2
    exit 1
fi
objdump -d "$tmp/hwops.o" > "$tmp/hwops.dis"
for pat in 'movzwq' 'mov +%si,' 'mov +%esi,' 'in +\(%dx\),%al' 'in +\(%dx\),%ax' 'in +\(%dx\),%eax' \
           'out +%al,\(%dx\)' 'out +%ax,\(%dx\)' 'out +%eax,\(%dx\)' \
           'cli' 'sti' 'hlt' 'rdtsc' '%cr0' '%cr2' '%cr3' 'invlpg' 'rdmsr' 'wrmsr'; do
    if ! grep -Eq "$pat" "$tmp/hwops.dis"; then
        echo "missing expected instruction pattern '$pat' in hwops.dis" >&2
        cat "$tmp/hwops.dis" >&2
        exit 1
    fi
done

# Phase 2: Live execution check for rdtsc() in a zero-libc executable.
cat > "$tmp/tsc_test.hphp" <<'PHP'
fn kernel_main(): int {
    unsafe {
        $t1 = rdtsc();
        $t2 = rdtsc();
        if ($t1 != 0 && $t2 >= $t1) {
            return 42;
        }
        return 1;
    }
}
PHP
"$compiler" build "$tmp/tsc_test.hphp" --freestanding -o "$tmp/tsc_test"
set +e
"$tmp/tsc_test"
rc_tsc=$?
set -e
test "$rc_tsc" -eq 42

# Phase 2: Live execution check for unboxed Result<u64, u32> across functions.
cat > "$tmp/result_test.hphp" <<'PHP'
fn make_res(bool $ok, u64 $v): Result<u64, u32> {
    if ($ok) {
        return Ok($v);
    }
    return Err(7);
}

fn kernel_main(): int {
    $a = make_res(true, 35);
    $b = make_res(false, 99);
    if (!result_is_ok($a) || result_is_err($a)) { return 1; }
    if (result_is_ok($b) || !result_is_err($b)) { return 2; }
    $v1 = result_unwrap($a);
    $v2 = result_unwrap_err($b);
    $v3 = result_unwrap_or($b, 10);
    $v4 = result_unwrap_or($a, 100);
    if ($v1 == 35 && $v2 == 7 && $v3 == 10 && $v4 == 35) {
        return 42;
    }
    return 3;
}
PHP
"$compiler" build "$tmp/result_test.hphp" --freestanding -o "$tmp/result_test"
if readelf -lW "$tmp/result_test" | grep -Eq 'INTERP|DYNAMIC'; then
    echo "unexpected dynamic runtime in result_test" >&2
    exit 1
fi
test -z "$(nm -u "$tmp/result_test")"
set +e
"$tmp/result_test"
rc_res=$?
set -e
test "$rc_res" -eq 42

# Phase 2: Live execution check for u16/u32 memory round-trip against .bss buffer.
cat > "$tmp/mem_test.hphp" <<'PHP'
extern fn get_buf(): u64;

export fn kernel_main(): int {
    unsafe {
        $p = get_buf();
        u16_set($p, 1, 0x12345);
        $v16 = u16_at($p, 1);
        if ($v16 != 0x2345) { return 1; }
        u32_set($p, 1, 0x1ABCDEF02);
        $v32 = u32_at($p, 1);
        if ($v32 != 0xABCDEF02) { return 2; }
        return 42;
    }
}
PHP
"$compiler" emit --freestanding --emit=obj "$tmp/mem_test.hphp" -o "$tmp/mem_test.o"
cat > "$tmp/mem_entry.s" <<'ASM'
.global _start
.global get_buf
.extern kernel_main
.bss
.align 16
buf:
    .skip 64
.text
get_buf:
    lea buf(%rip), %rax
    ret
_start:
    call kernel_main
    mov %rax, %rdi
    mov $60, %eax
    syscall
    ud2
ASM
as -o "$tmp/mem_entry.o" "$tmp/mem_entry.s"
ld -m elf_x86_64 -static --no-undefined -e _start -o "$tmp/mem_test" "$tmp/mem_entry.o" "$tmp/mem_test.o"
set +e
"$tmp/mem_test"
rc_mem=$?
set -e
test "$rc_mem" -eq 42

echo "native freestanding tests passed"
