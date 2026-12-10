#!/usr/bin/env bash
# build-runtime.sh — precompile the HolyPHP C runtime into static archives
# for the self-hosted, zero-GCC native x86-64 compiler.
#
# GCC is used ONLY here (at compiler-build time) to produce:
#   build/runtime-lib/libhphp_rt_st.a   (core runtime, single-threaded fast path + ABI shims)
#   build/runtime-lib/libhphp_rt_mt.a   (core runtime, multi-threaded + hphp_thr.c + ABI shims)
#   build/runtime-lib/libhphp_std.a     (standard builtins + UI/WV2 stubs)
#   build/runtime-lib/libhphp_uring.a   (optional epoll / io_uring / stream transport)
#   build/runtime-lib/libhphp_sqlite.a  (optional SQLite + B-tree driver + vendored sqlite3)
#
# User HolyPHP programs are then linked strictly with /usr/bin/ld --gc-sections
# against these archives — NEVER invoking gcc or cc.
set -euo pipefail
cd "$(dirname "$0")/.."

CC=${CC:-gcc}
AR=${AR:-ar}
LD=${LD:-/usr/bin/ld}
AS=${AS:-/usr/bin/as}

RT_DIR="src/hphpc/runtime"
OUT_DIR="${HPHP_RUNTIME_LIB_DIR:-build/runtime-lib}"
OBJ_DIR="$OUT_DIR/obj"
mkdir -p "$OUT_DIR" "$OBJ_DIR"

COMMON_FLAGS=(
    -O3
    -fno-pic
    -ffunction-sections
    -fdata-sections
    -std=c11
    -I"$RT_DIR"
    -include "$RT_DIR/hphp_ext.h"
)

echo "build-runtime: compiling runtime objects into $OBJ_DIR..."

# 1. Core runtime: single-threaded (no thread-mode checks in RC) & multi-threaded
$CC "${COMMON_FLAGS[@]}" -DHP_RUNTIME_NO_THREADS -c "$RT_DIR/hphp_rt.c"  -o "$OBJ_DIR/hphp_rt_st.o"
$CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_rt.c"  -o "$OBJ_DIR/hphp_rt_mt.o"
$CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_abi.c" -o "$OBJ_DIR/hphp_abi.o"
$CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_thr.c" -o "$OBJ_DIR/hphp_thr.o"

# Verify hphp_abi.o has ZERO libgcc (__divti3 / __modti3 / __udivti3 / __umodti3) references
if nm -u "$OBJ_DIR/hphp_abi.o" | grep -qE '__u?(div|mod)ti3'; then
    echo "build-runtime: ERROR: hphp_abi.o references libgcc ti3 symbols!" >&2
    exit 1
fi

# 2. Standard builtins + UI/WV2 stubs (+ cpuinfo.o from libgcc.a for __builtin_cpu_supports)
$CC "${COMMON_FLAGS[@]}" -c "$RT_DIR/hphp_std.c" -o "$OBJ_DIR/hphp_std.o"
$CC "${COMMON_FLAGS[@]}" -c "$RT_DIR/hphp_ui.c"  -o "$OBJ_DIR/hphp_ui.o"
$CC "${COMMON_FLAGS[@]}" -c "$RT_DIR/hphp_wv2.c" -o "$OBJ_DIR/hphp_wv2.o"
LIBGCC_A=$($CC -print-libgcc-file-name)
(cd "$OBJ_DIR" && $AR x "$LIBGCC_A" cpuinfo.o)

# 3. Optional epoll / io_uring transport
$CC "${COMMON_FLAGS[@]}" -c "$RT_DIR/hphp_uring.c" -o "$OBJ_DIR/hphp_uring.o"

# 4. Optional SQLite + vendored amalgamation + B-tree driver
SQLITE_H="${HPHP_SQLITE_H:-third_party/sqlite/sqlite3.h}"
SQLITE_C="${HPHP_SQLITE_C:-third_party/sqlite/sqlite3.c}"
SQLITE_BTREE="${HPHP_SQLITE_BTREE:-src/hp_btree.c}"
SQLITE_DEFS=(
    -DSQLITE_THREADSAFE=2
    -DSQLITE_DEFAULT_MEMSTATUS=0
    -DSQLITE_OMIT_PROGRESS_CALLBACK
    -DSQLITE_OMIT_SHARED_CACHE
    -DSQLITE_OMIT_LOAD_EXTENSION
    -DSQLITE_OMIT_AUTOINIT
    -DSQLITE_OMIT_UTF16
    -DSQLITE_OMIT_TRACE
    -DSQLITE_OMIT_COMPLETE
    -DSQLITE_OMIT_GET_TABLE
    -DSQLITE_OMIT_TCL_VARIABLE
    -DSQLITE_USE_ALLOCA
    -DSQLITE_OMIT_DEPRECATED
    -DSQLITE_OMIT_DECLTYPE
    -DSQLITE_OMIT_COMPILEOPTION_DIAGS
    -DHAVE_FDATASYNC=1
    -DHAVE_USLEEP=1
)

if [[ ! -f "$OBJ_DIR/sqlite3.o" || "$SQLITE_C" -nt "$OBJ_DIR/sqlite3.o" || \
      "$SQLITE_H" -nt "$OBJ_DIR/sqlite3.o" || "$SQLITE_BTREE" -nt "$OBJ_DIR/sqlite3.o" ]]; then
    echo "build-runtime: compiling vendored sqlite3 + hp_btree..."
    cat "$SQLITE_C" "$SQLITE_BTREE" > "$OBJ_DIR/sqlite3_all.c"
    $CC -O3 -fno-pic -ffunction-sections -fdata-sections -std=c11 -fno-strict-aliasing \
        -I"$(dirname "$SQLITE_H")" "${SQLITE_DEFS[@]}" \
        -c "$OBJ_DIR/sqlite3_all.c" -o "$OBJ_DIR/sqlite3.o"
fi
$CC "${COMMON_FLAGS[@]}" -I"$(dirname "$SQLITE_H")" \
    -c "$RT_DIR/hphp_sqlite.c" -o "$OBJ_DIR/hphp_sqlite.o"

# 5. Archive the 5 static libraries
rm -f "$OUT_DIR"/libhphp_*.a
$AR rcs "$OUT_DIR/libhphp_rt_st.a"  "$OBJ_DIR/hphp_rt_st.o" "$OBJ_DIR/hphp_abi.o"
$AR rcs "$OUT_DIR/libhphp_rt_mt.a"  "$OBJ_DIR/hphp_rt_mt.o" "$OBJ_DIR/hphp_thr.o" "$OBJ_DIR/hphp_abi.o"
$AR rcs "$OUT_DIR/libhphp_std.a"    "$OBJ_DIR/hphp_std.o"   "$OBJ_DIR/hphp_ui.o"  "$OBJ_DIR/hphp_wv2.o" "$OBJ_DIR/cpuinfo.o"
$AR rcs "$OUT_DIR/libhphp_uring.a"  "$OBJ_DIR/hphp_uring.o"
$AR rcs "$OUT_DIR/libhphp_sqlite.a" "$OBJ_DIR/hphp_sqlite.o" "$OBJ_DIR/sqlite3.o"

echo "build-runtime: archive sizes:"
for a in libhphp_rt_st.a libhphp_rt_mt.a libhphp_std.a libhphp_uring.a libhphp_sqlite.a; do
    printf "  %-18s %10s bytes\n" "$a" "$(stat -c%s "$OUT_DIR/$a")"
done

# 6. Zero-GCC link smoke test (construct a PATH with NO gcc/cc/clang)
SMOKE_DIR=$(mktemp -d "${TMPDIR:-/tmp}/hphp_rt_smoke.XXXXXX")
trap 'rm -rf "$SMOKE_DIR"' EXIT

mkdir -p "$SMOKE_DIR/bin"
ln -s "$AS" "$SMOKE_DIR/bin/as"
ln -s "$LD" "$SMOKE_DIR/bin/ld"

cat > "$SMOKE_DIR/smoke.s" <<'EOF'
.section .rodata
.balign 8
# Static pre-hashed hstr literal: "zero-gcc ok" (len=11, cap=0, fnv1a=0x225cb519, rc=0xFFFFFFFF)
lit_ok:
    .quad 11
    .quad 0
    .long 0x225cb519
    .long 0xffffffff
    .asciz "zero-gcc ok"

.text
.globl main
main:
    pushq %rbp
    movq %rsp, %rbp
    subq $16, %rsp
    call hp_native_init_args
    call hp_init

    # Test hp_i128_div_rt(100, 7) -> rax=14
    movq $100, %rdi
    xorq %rsi, %rsi
    movq $7, %rdx
    xorq %rcx, %rcx
    call hp_i128_div_rt
    cmpq $14, %rax
    jne .Lfail

    # Test hp_cleanup_mark_rt / hp_cleanup_pop_to_rt
    call hp_cleanup_mark_rt
    movq %rax, %rdi
    call hp_cleanup_pop_to_rt

    # Test atexit (__dso_handle) + hpbi_sha256 & hpbi_json_encode (__cpu_indicator_init / __cpu_model)
    leaq smoke_atexit(%rip), %rdi
    call atexit
    movl $4, %edi
    leaq lit_ok(%rip), %rsi
    call hpbi_sha256
    movl $4, %edi
    leaq lit_ok(%rip), %rsi
    movl $0, %edx
    xorl %ecx, %ecx
    call hpbi_json_encode2

    # Test hp_echo on static .rodata hstr (HV_STR = 4)
    movl $4, %edi
    leaq lit_ok(%rip), %rsi
    call hp_echo
    call hp_echo_newline

    call hp_shutdown
    xorl %eax, %eax
    leave
    ret
smoke_atexit:
    ret
.Lfail:
    movl $1, %eax
    leave
    ret
EOF

# Run assembler + linker with GCC completely absent from PATH
env -i PATH="$SMOKE_DIR/bin" as --64 "$SMOKE_DIR/smoke.s" -o "$SMOKE_DIR/smoke.o"
env -i PATH="$SMOKE_DIR/bin" ld -m elf_x86_64 --gc-sections \
    -dynamic-linker /lib64/ld-linux-x86-64.so.2 \
    -o "$SMOKE_DIR/smoke_st" \
    /usr/lib/x86_64-linux-gnu/crt1.o \
    /usr/lib/x86_64-linux-gnu/crti.o \
    "$SMOKE_DIR/smoke.o" \
    --start-group \
    "$OUT_DIR/libhphp_std.a" \
    "$OUT_DIR/libhphp_rt_st.a" \
    --end-group \
    -L/usr/lib/x86_64-linux-gnu -lc -lm \
    /usr/lib/x86_64-linux-gnu/crtn.o

OUT_ST=$("$SMOKE_DIR/smoke_st")
if [[ "$OUT_ST" != "zero-gcc ok" ]]; then
    echo "build-runtime: smoke_st FAILED: got '$OUT_ST'" >&2
    exit 1
fi

# Also test linking with MT + uring + sqlite archives (still zero GCC!)
env -i PATH="$SMOKE_DIR/bin" ld -m elf_x86_64 --gc-sections \
    -dynamic-linker /lib64/ld-linux-x86-64.so.2 \
    -o "$SMOKE_DIR/smoke_full" \
    /usr/lib/x86_64-linux-gnu/crt1.o \
    /usr/lib/x86_64-linux-gnu/crti.o \
    "$SMOKE_DIR/smoke.o" \
    --start-group \
    "$OUT_DIR/libhphp_std.a" \
    "$OUT_DIR/libhphp_uring.a" \
    "$OUT_DIR/libhphp_sqlite.a" \
    "$OUT_DIR/libhphp_rt_mt.a" \
    --end-group \
    -L/usr/lib/x86_64-linux-gnu -lc -lm \
    /usr/lib/x86_64-linux-gnu/crtn.o

OUT_FULL=$("$SMOKE_DIR/smoke_full")
if [[ "$OUT_FULL" != "zero-gcc ok" ]]; then
    echo "build-runtime: smoke_full FAILED: got '$OUT_FULL'" >&2
    exit 1
fi

echo "build-runtime: zero-GCC link smoke test PASSED (st=$(stat -c%s "$SMOKE_DIR/smoke_st")B, full=$(stat -c%s "$SMOKE_DIR/smoke_full")B, out='$OUT_ST')"
