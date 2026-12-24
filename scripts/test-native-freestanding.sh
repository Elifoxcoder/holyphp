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

# Check mode rejects non-constant top-level statements and accepts freestanding functions.
"$compiler" check --freestanding "$tmp/mod.hphp" > "$tmp/log" 2>&1
cat > "$tmp/script_stmt.hphp" <<'PHP'
fn helper(): int { return 1; }
$x = helper();
PHP
if "$compiler" check --freestanding "$tmp/script_stmt.hphp" > "$tmp/log" 2>&1; then
    echo "freestanding check unexpectedly accepted non-constant top-level statement" >&2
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

# Phase 3: #[packed] struct exact byte layout, enum backing values, public const,
# and (*Type)$addr pointer field read/write with zero padding & zero heap header.
cat > "$tmp/packed_test.hphp" <<'PHP'
extern fn get_pbuf(): u64;

enum BootMemType: u32 {
    Usable = 1,
    Reserved = 2,
    Framebuffer = 8
}

class BootConstants {
    public const u64 MAGIC = 0x42554646594F5331;
}

#[packed]
class PackedHdr {
    public u8  $a;
    public u16 $b;
    public u32 $c;
    public u64 $d;
}

export fn kernel_main(): int {
    unsafe {
        if (BootMemType::Usable != 1) { return 1; }
        if (BootMemType::Framebuffer != 8) { return 2; }
        if (BootConstants::MAGIC != 0x42554646594F5331) { return 3; }
        $raw = get_pbuf();
        $h = (*PackedHdr)$raw;
        $h->a = 0x5A;
        $h->b = 0x1234;
        $h->c = 0x89ABCDEF;
        $h->d = 0x0102030405060708;
        // Re-verify exact packed offsets (a@0, b@1, c@3, d@7 — 15 bytes total).
        if (u8_at($raw, 0) != 0x5A) { return 4; }
        if (u8_at($raw, 1) != 0x34 || u8_at($raw, 2) != 0x12) { return 5; }
        if (u8_at($raw, 3) != 0xEF || u8_at($raw, 6) != 0x89) { return 6; }
        if (u8_at($raw, 7) != 0x08 || u8_at($raw, 14) != 0x01) { return 7; }
        // Compound narrow update must not clobber adjacent packed fields.
        $h->a += 1;
        $h->b += 2;
        if ($h->a != 0x5B || $h->b != 0x1236) { return 8; }
        if ($h->c != 0x89ABCDEF || $h->d != 0x0102030405060708) { return 9; }
        return 42;
    }
}
PHP
"$compiler" emit --freestanding --emit=obj "$tmp/packed_test.hphp" -o "$tmp/packed_test.o"
if nm "$tmp/packed_test.o" | grep -Eq ' hp_| hpbi_| hpcls_'; then
    echo "unexpected runtime symbol in packed_test.o" >&2
    exit 1
fi
cat > "$tmp/packed_entry.s" <<'ASM'
.global _start
.global get_pbuf
.extern kernel_main
.bss
.align 16
pbuf:
    .skip 64
.text
get_pbuf:
    lea pbuf(%rip), %rax
    ret
_start:
    call kernel_main
    mov %rax, %rdi
    mov $60, %eax
    syscall
    ud2
ASM
as -o "$tmp/packed_entry.o" "$tmp/packed_entry.s"
ld -m elf_x86_64 -static --no-undefined -e _start -o "$tmp/packed_test" "$tmp/packed_entry.o" "$tmp/packed_test.o"
set +e
"$tmp/packed_test"
rc_pack=$?
set -e
test "$rc_pack" -eq 42

# Phase 3: Freestanding .data / .bss constant-initialized globals.
cat > "$tmp/globals_test.hphp" <<'PHP'
$g_base: u64 = 40;
$g_acc: u64 = 0;

fn add_to_acc(u64 $n): void {
    global $g_acc;
    $g_acc = $g_acc + $n;
}

fn kernel_main(): int {
    global $g_base, $g_acc;
    add_to_acc(2);
    return $g_base + $g_acc;
}
PHP
"$compiler" build "$tmp/globals_test.hphp" --freestanding -o "$tmp/globals_test"
if readelf -lW "$tmp/globals_test" | grep -Eq 'INTERP|DYNAMIC'; then
    echo "unexpected dynamic runtime in globals_test" >&2
    exit 1
fi
test -z "$(nm -u "$tmp/globals_test")"
set +e
"$tmp/globals_test"
rc_glob=$?
set -e
test "$rc_glob" -eq 42

# Phase 3: Real ElifoxOS api/boot_info.hphp compiles natively with zero runtime symbols.
if [ -f "$root/../ElifoxOS/api/boot_info.hphp" ]; then
    "$compiler" emit --freestanding --emit=obj "$root/../ElifoxOS/api/boot_info.hphp" -o "$tmp/boot_info.o"
    test -z "$(nm -u "$tmp/boot_info.o")"
    if nm "$tmp/boot_info.o" | grep -Eq ' hp_| hpbi_| hpcls_'; then
        echo "unexpected runtime symbol in boot_info.o" >&2
        exit 1
    fi
fi

# Phase 4: |=, &=, ^=, C-style named enum cast (OsError)$code, Result<T, E> methods,
# 64-bit hex masks (0xFFFFFFFFFFFFFFFF), and 0-operand inline asm barriers.
cat > "$tmp/p4_test.hphp" <<'PHP'
enum OsError: i64 {
    Ok = 0,
    InvalidArg = 22,
    Unknown = 255
}

fn make_err(bool $ok, u64 $v): Result<u64, OsError> {
    if ($ok) {
        return Ok($v);
    }
    $code: i64 = 22;
    return Err((OsError)$code);
}

fn kernel_main(): int {
    $mask: u64 = 0xFFFFFFFFFFFFFFFF;
    $flags: u64 = 1;
    $flags |= 8;
    $flags &= 0x0F;
    $flags ^= 2;
    // 1 | 8 = 9, 9 & 15 = 9, 9 ^ 2 = 11
    if ($flags != 11) { return 1; }
    if (($mask & 0xFF) != 0xFF) { return 2; }

    $r1 = make_err(true, 31);
    $r2 = make_err(false, 0);
    if (!$r1->is_ok() || $r1->is_err()) { return 3; }
    if ($r2->is_ok() || !$r2->is_err()) { return 4; }
    $e: OsError = $r2->unwrap_err();
    if ($e != OsError::InvalidArg) { return 5; }
    $total = $r1->unwrap() + $r2->unwrap_or(11) - $flags;
    // 31 + 11 - 11 = 31; + 11 = 42
    unsafe {
        asm("mfence");
        asm("lfence");
        asm("sfence");
        asm("pause");
    }
    return $total + $flags;
}
PHP
"$compiler" build "$tmp/p4_test.hphp" --freestanding -o "$tmp/p4_test"
if readelf -lW "$tmp/p4_test" | grep -Eq 'INTERP|DYNAMIC'; then
    echo "unexpected dynamic runtime in p4_test" >&2
    exit 1
fi
test -z "$(nm -u "$tmp/p4_test")"
objdump -d "$tmp/p4_test" > "$tmp/p4_test.dis"
for pat in 'mfence' 'lfence' 'sfence' 'pause'; do
    if ! grep -q "$pat" "$tmp/p4_test.dis"; then
        echo "missing expected barrier instruction '$pat' in p4_test.dis" >&2
        exit 1
    fi
done
set +e
"$tmp/p4_test"
rc_p4=$?
set -e
test "$rc_p4" -eq 42

# Phase 5: zero-libc strlen / ord / int division / mutable value params.
cat > "$tmp/p5_test.hphp" <<'PHP'
fn bump(int $n): int {
    $n = $n + 5;
    $n += 1;
    return $n;
}

fn sum_bytes(string $s): int {
    $t = 0;
    $i = 0;
    $n = strlen($s);
    while ($i < $n) {
        $t = $t + ord($s[$i]);
        $i = $i + 1;
    }
    return $t;
}

fn check_str(string $s): int {
    if (strlen($s) != 2) { return 1; }
    if (ord($s[0]) != 65) { return 2; }
    if (ord($s[1]) != 66) { return 3; }
    return 0;
}

fn kernel_main(): int {
    $sr = check_str("AB");
    if ($sr != 0) { return $sr; }
    if (sum_bytes("abc") != 294) { return 4; }
    if (ord("Z") != 90) { return 5; }
    $a = 84;
    $b = 2;
    $q = $a / $b;
    $r = $a % 5;
    if ($q != 42) { return 6; }
    if ($r != 4) { return 7; }
    if (bump(10) != 16) { return 8; }
    return $q;
}
PHP
"$compiler" build "$tmp/p5_test.hphp" --freestanding -o "$tmp/p5_test"
if readelf -lW "$tmp/p5_test" | grep -Eq 'INTERP|DYNAMIC'; then
    echo "unexpected dynamic runtime in p5_test" >&2
    exit 1
fi
test -z "$(nm -u "$tmp/p5_test")"
set +e
"$tmp/p5_test"
rc_p5=$?
set -e
test "$rc_p5" -eq 42
"$compiler" emit --freestanding --emit=obj "$tmp/p5_test.hphp" -o "$tmp/p5_test.o"
if nm "$tmp/p5_test.o" | grep -Eq ' hp_| hpbi_| hpcls_'; then
    echo "unexpected runtime symbol in p5_test.o" >&2
    exit 1
fi

# Phase 5: real ElifoxOS modules must compile to zero-libc objects.
if [ -d "$root/../ElifoxOS" ]; then
    for m in api/boot_info api/v1/syscalls api/v1/hal_iface hal/mmio kernel/klog \
             kernel/mm/pmm kernel/mm/vmm kernel/mm/heap kernel/arch/x86_64/cpu \
             kernel/arch/x86_64/fb_console kernel/main; do
        src="$root/../ElifoxOS/$m.hphp"
        [ -f "$src" ] || continue
        obj="$tmp/eliosmod_$(echo "$m" | tr / _).o"
        "$compiler" emit --freestanding --emit=obj "$src" -o "$obj"
        if nm "$obj" | grep -Eq ' hp_| hpbi_| hpcls_'; then
            echo "unexpected runtime symbol in ElifoxOS module $m" >&2
            exit 1
        fi
    done
fi

if [ -f "$root/../ElifoxOS/api/v1/syscalls.hphp" ]; then
    "$compiler" emit --freestanding --emit=obj "$root/../ElifoxOS/api/v1/syscalls.hphp" -o "$tmp/syscalls.o"
    test -z "$(nm -u "$tmp/syscalls.o")"
    if nm "$tmp/syscalls.o" | grep -Eq ' hp_| hpbi_| hpcls_'; then
        echo "unexpected runtime symbol in syscalls.o" >&2
        exit 1
    fi
fi

# Stufe A: Linux x86-64 syscall0..6 + str_data_ptr (+24 hstr payload) zero-libc test.
cat > "$tmp/syscall_test.hphp" <<'PHP'
fn kernel_main(): int {
    unsafe {
        $msg = "hello syscall\n";
        $w = linux_syscall3(1, 1, str_data_ptr($msg), strlen($msg));
        if ($w != 14) { return 1; }
        $p = linux_syscall6(9, 0, 4096, 3, 34, -1, 0);
        if ($p < 4096 || ($p & 4095) != 0) { return 2; }
        u64_set($p, 0, 0x1122334455667788);
        if (u64_at($p, 0) != 0x1122334455667788) { return 3; }
        if (linux_syscall2(11, $p, 4096) != 0) { return 4; }
        if (linux_syscall6(9, 0, 4096, 3, 0, -1, 0) != -9) { return 5; }   // r10=0, r8=-1 -> EBADF
        if (linux_syscall6(9, 0, 4096, 3, 34, -1, 1) != -22) { return 6; } // r9=1 -> EINVAL
        return 42;
    }
}
PHP
"$compiler" build "$tmp/syscall_test.hphp" --freestanding -o "$tmp/syscall_test"
if readelf -lW "$tmp/syscall_test" | grep -Eq 'INTERP|DYNAMIC'; then
    echo "unexpected dynamic runtime in syscall_test" >&2
    exit 1
fi
test -z "$(nm -u "$tmp/syscall_test")"
set +e
sys_out="$("$tmp/syscall_test")"
rc_sys=$?
set -e
test "$rc_sys" -eq 42
test "$sys_out" = "hello syscall"

# Stufe A: Pure-HolyPHP zero-libc runtime (src/runtime/selftest.hphp).
if [ -f "$root/src/runtime/selftest.hphp" ]; then
    "$compiler" build "$root/src/runtime/selftest.hphp" --freestanding -o "$tmp/rt_selftest"
    if readelf -lW "$tmp/rt_selftest" | grep -Eq 'INTERP|DYNAMIC'; then
        echo "unexpected dynamic runtime in rt_selftest" >&2
        exit 1
    fi
    test -z "$(nm -u "$tmp/rt_selftest")"
    set +e
    "$tmp/rt_selftest" > "$tmp/rt_selftest.out" 2> "$tmp/rt_selftest.err"
    rc_rt=$?
    set -e
    test "$rc_rt" -eq 42
    rm -f /tmp/hphp_rt_selftest_*.txt
fi

echo "native freestanding tests passed"
