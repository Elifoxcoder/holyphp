#!/usr/bin/env bash
# build-runtime.sh — precompile the HolyPHP C runtime into static archives
# for the self-hosted, zero-GCC native x86-64 compiler.
#
# GCC is used ONLY here (at compiler-build time) to produce:
#   build/runtime-lib/libhphp_rt_st.a   (core runtime, single-threaded fast path + ABI shims)
#   build/runtime-lib/libhphp_rt_mt.a   (core runtime, multi-threaded + hphp_thr.c + ABI shims)
#   build/runtime-lib/libhphp_std.a     (standard builtins + UI/WV2 stubs)
#   build/runtime-lib/libhphp_uring.a   (optional epoll / io_uring / stream transport)
#   build/runtime-lib/libhphp_sqlite.a  (optional SQLite 3.54.1 + pure B-tree driver + VFS)
#
# User HolyPHP programs are then linked strictly with /usr/bin/ld --gc-sections
# against these archives — NEVER invoking gcc or cc.
#
# Optional environment knobs:
#   HPHP_MARCH=x86-64-v3        CPU arch target (default: x86-64-v3)
#   HPHP_MTUNE=native           CPU tune target (default: native)
#   HPHP_LTO=1                  LTO partial-link SQLite + hphp_sqlite.c (default: 1)
#   HPHP_PGO_GEN=<dir>          Compile instrumented runtime archives (archives libgcov.a)
#   HPHP_PGO_USE=<dir>          Compile PGO-optimized runtime archives from collected .gcda
#   HPHP_SQLITE_OMIT_JSON=1     Pass -DSQLITE_OMIT_JSON to SQLite build (default: 0)
set -euo pipefail
cd "$(dirname "$0")/.."

CC=${CC:-gcc}
AR=${AR:-ar}
LD=${LD:-/usr/bin/ld}
AS=${AS:-/usr/bin/as}
OBJCOPY=${OBJCOPY:-objcopy}

RT_DIR="src/hphpc/runtime"
OUT_DIR="${HPHP_RUNTIME_LIB_DIR:-build/runtime-lib}"
OBJ_DIR="$OUT_DIR/obj"
mkdir -p "$OUT_DIR" "$OBJ_DIR"

HPHP_MARCH="${HPHP_MARCH:-x86-64-v3}"
HPHP_MTUNE="${HPHP_MTUNE:-native}"
HPHP_LTO="${HPHP_LTO:-1}"
HPHP_LTO_BUNDLE="${HPHP_LTO_BUNDLE:-0}"
HPHP_PGO_GEN="${HPHP_PGO_GEN:-}"
HPHP_PGO_USE="${HPHP_PGO_USE:-}"
HPHP_SQLITE_OMIT_JSON="${HPHP_SQLITE_OMIT_JSON:-0}"

if [[ -n "$HPHP_PGO_GEN" && -n "$HPHP_PGO_USE" ]]; then
    echo "build-runtime: ERROR: HPHP_PGO_GEN and HPHP_PGO_USE are mutually exclusive" >&2
    exit 1
fi

ARCH_FLAGS=(
    -O3
    "-march=${HPHP_MARCH}"
    "-mtune=${HPHP_MTUNE}"
    -mprefer-vector-width=256
    -fno-pic
    -fno-semantic-interposition
    -fno-plt
    -fno-stack-protector
    -fno-asynchronous-unwind-tables
    -fno-unwind-tables
    -fcf-protection=none
    -fno-stack-clash-protection
    -U_FORTIFY_SOURCE
    -fomit-frame-pointer
    -DNDEBUG
    -ffunction-sections
    -fdata-sections
    -std=c11
)

PGO_FLAGS=()
if [[ -n "$HPHP_PGO_GEN" ]]; then
    mkdir -p "$HPHP_PGO_GEN"
    PGO_FLAGS=(-fprofile-generate -fprofile-update=prefer-atomic "-fprofile-dir=${HPHP_PGO_GEN}" -DHP_PGO_GEN_DUMP)
    # Keep profile-gen non-LTO so .gcda instrumentation is fast and clean
    HPHP_LTO=0
    HPHP_LTO_BUNDLE=0
    PGO_LABEL="gen:$HPHP_PGO_GEN"
elif [[ -n "$HPHP_PGO_USE" ]]; then
    PGO_FLAGS=(
        -fprofile-use
        "-fprofile-dir=${HPHP_PGO_USE}"
        -fprofile-partial-training
        -freorder-blocks-and-partition
        -Wno-missing-profile
    )
    PGO_LABEL="use:$HPHP_PGO_USE"
else
    PGO_LABEL="off"
fi

COMMON_FLAGS=(
    "${ARCH_FLAGS[@]}"
    "${PGO_FLAGS[@]}"
    -I"$RT_DIR"
    -include "$RT_DIR/hphp_ext.h"
)

echo "build-runtime: compiling runtime objects into $OBJ_DIR (march=$HPHP_MARCH, lto=$HPHP_LTO, bundle=$HPHP_LTO_BUNDLE, pgo=$PGO_LABEL)..."

# Always verify hphp_abi.o (non-LTO) has ZERO libgcc (__divti3 / __modti3) references
$CC "${ARCH_FLAGS[@]}" -I"$RT_DIR" -include "$RT_DIR/hphp_ext.h" -c "$RT_DIR/hphp_abi.c" -o "$OBJ_DIR/hphp_abi.o"
if nm -u "$OBJ_DIR/hphp_abi.o" | grep -qE '__u?(div|mod)ti3'; then
    echo "build-runtime: ERROR: hphp_abi.o references libgcc ti3 symbols!" >&2
    exit 1
fi

LIBGCC_A=$($CC -print-libgcc-file-name)
(cd "$OBJ_DIR" && $AR x "$LIBGCC_A" cpuinfo.o)

# When generating PGO profiles, bundle libgcov.a members into libhphp_rt_{st,mt}.a
# so zero-GCC /usr/bin/ld links instrumented HolyPHP binaries cleanly!
GCOV_OBJS=()
rm -rf "$OBJ_DIR/gcov"
if [[ -n "$HPHP_PGO_GEN" ]]; then
    LIBGCOV_A=$($CC -print-file-name=libgcov.a)
    if [[ ! -f "$LIBGCOV_A" ]]; then
        echo "build-runtime: ERROR: libgcov.a not found ($LIBGCOV_A)" >&2
        exit 1
    fi
    mkdir -p "$OBJ_DIR/gcov"
    (cd "$OBJ_DIR/gcov" && $AR x "$LIBGCOV_A")
    shopt -s nullglob
    GCOV_OBJS=("$OBJ_DIR"/gcov/*.o)
    shopt -u nullglob
fi

if [[ "$HPHP_LTO_BUNDLE" != "1" ]]; then
    # 1. Core runtime: single-threaded (no thread-mode checks in RC) & multi-threaded
    if [[ "$HPHP_LTO" == "1" ]]; then
        $CC "${COMMON_FLAGS[@]}" -flto=auto -DHP_RUNTIME_NO_THREADS -c "$RT_DIR/hphp_rt.c"  -o "$OBJ_DIR/hphp_rt_st_lto.o"
        $CC "${ARCH_FLAGS[@]}"   -flto=auto -I"$RT_DIR" -include "$RT_DIR/hphp_ext.h" -c "$RT_DIR/hphp_abi.c" -o "$OBJ_DIR/hphp_abi_lto.o"
        $CC "${COMMON_FLAGS[@]}" -flto=auto -r -nostdlib -flinker-output=nolto-rel \
            -o "$OBJ_DIR/rt_st_final.o" "$OBJ_DIR/hphp_rt_st_lto.o" "$OBJ_DIR/hphp_abi_lto.o"
        $CC "${COMMON_FLAGS[@]}" -flto=auto -c "$RT_DIR/hphp_rt.c"  -o "$OBJ_DIR/hphp_rt_mt_lto.o"
        $CC "${COMMON_FLAGS[@]}" -flto=auto -c "$RT_DIR/hphp_thr.c" -o "$OBJ_DIR/hphp_thr_lto.o"
        $CC "${COMMON_FLAGS[@]}" -flto=auto -r -nostdlib -flinker-output=nolto-rel \
            -o "$OBJ_DIR/rt_mt_final.o" "$OBJ_DIR/hphp_rt_mt_lto.o" "$OBJ_DIR/hphp_thr_lto.o" "$OBJ_DIR/hphp_abi_lto.o"
        # 2. Standard builtins + UI/WV2 stubs (LTO merged)
        $CC "${COMMON_FLAGS[@]}" -flto=auto -c "$RT_DIR/hphp_std.c" -o "$OBJ_DIR/hphp_std_lto.o"
        $CC "${COMMON_FLAGS[@]}" -flto=auto -c "$RT_DIR/hphp_ui.c"  -o "$OBJ_DIR/hphp_ui_lto.o"
        $CC "${COMMON_FLAGS[@]}" -flto=auto -c "$RT_DIR/hphp_wv2.c" -o "$OBJ_DIR/hphp_wv2_lto.o"
        $CC "${COMMON_FLAGS[@]}" -flto=auto -r -nostdlib -flinker-output=nolto-rel \
            -o "$OBJ_DIR/std_final.o" "$OBJ_DIR/hphp_std_lto.o" "$OBJ_DIR/hphp_ui_lto.o" "$OBJ_DIR/hphp_wv2_lto.o"
    else
        $CC "${COMMON_FLAGS[@]}" -DHP_RUNTIME_NO_THREADS -c "$RT_DIR/hphp_rt.c"  -o "$OBJ_DIR/hphp_rt_st.o"
        $CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_rt.c"  -o "$OBJ_DIR/hphp_rt_mt.o"
        $CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_thr.c" -o "$OBJ_DIR/hphp_thr.o"
        $CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_std.c" -o "$OBJ_DIR/hphp_std.o"
        $CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_ui.c"  -o "$OBJ_DIR/hphp_ui.o"
        $CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_wv2.c" -o "$OBJ_DIR/hphp_wv2.o"
    fi
    # 3. Optional epoll / io_uring transport
    $CC "${COMMON_FLAGS[@]}" -c "$RT_DIR/hphp_uring.c" -o "$OBJ_DIR/hphp_uring.o"
fi

# 4. Optional SQLite 3.54.1 (stock unmodified) + pure B-tree driver + hphp_sqlite.c
SQLITE_H="${HPHP_SQLITE_H:-third_party/sqlite/sqlite3.h}"
SQLITE_C="${HPHP_SQLITE_C:-third_party/sqlite/sqlite3.c}"
SQLITE_BTREE="${HPHP_SQLITE_BTREE:-src/hp_btree.c}"

# Verify unmodified vendored SQLite 3.54.1 amalgamation SHA-256
if [[ "$SQLITE_C" == "third_party/sqlite/sqlite3.c" ]]; then
    EXPECTED_SQLITE_C_SHA256="0c657666d819f261cc4007526ad57e1669de9949df7a8ea847aa284a2bf0ee52"
    ACTUAL_SQLITE_C_SHA256=$(sha256sum "$SQLITE_C" | awk '{print $1}')
    if [[ "$ACTUAL_SQLITE_C_SHA256" != "$EXPECTED_SQLITE_C_SHA256" ]]; then
        echo "build-runtime: ERROR: $SQLITE_C SHA-256 mismatch (got $ACTUAL_SQLITE_C_SHA256, expected $EXPECTED_SQLITE_C_SHA256)" >&2
        exit 1
    fi
fi

SQLITE_DEFS=(
    -DSQLITE_THREADSAFE=2
    -DSQLITE_DEFAULT_MEMSTATUS=0
    -DSQLITE_DEFAULT_LOOKASIDE=512,32
    -DSQLITE_DEFAULT_WAL_SYNCHRONOUS=1
    -DSQLITE_MAX_MMAP_SIZE=0
    -DSQLITE_DQS=0
    -DSQLITE_LIKE_DOESNT_MATCH_BLOBS
    -DSQLITE_MAX_EXPR_DEPTH=0
    -DSQLITE_TEMP_STORE=3
    -DSQLITE_USE_ALLOCA
    -DSQLITE_OMIT_DEPRECATED
    -DSQLITE_OMIT_PROGRESS_CALLBACK
    -DSQLITE_OMIT_SHARED_CACHE
    -DSQLITE_OMIT_LOAD_EXTENSION
    -DSQLITE_OMIT_AUTOINIT
    -DSQLITE_OMIT_UTF16
    -DSQLITE_OMIT_TRACE
    -DSQLITE_OMIT_COMPLETE
    -DSQLITE_OMIT_GET_TABLE
    -DSQLITE_OMIT_TCL_VARIABLE
    -DSQLITE_OMIT_DECLTYPE
    -DSQLITE_OMIT_COMPILEOPTION_DIAGS
    -DHAVE_FDATASYNC=1
    -DHAVE_POSIX_FALLOCATE=1
    -DHAVE_USLEEP=1
)
if [[ "$HPHP_SQLITE_OMIT_JSON" == "1" ]]; then
    SQLITE_DEFS+=(-DSQLITE_OMIT_JSON)
fi

SQLITE_HOT_FLAGS=(
    "${ARCH_FLAGS[@]}"
    "${PGO_FLAGS[@]}"
    -fno-strict-aliasing
)

SQLITE_STAMP="$OBJ_DIR/sqlite3.flags"
SQLITE_SIG="$CC|$HPHP_MARCH|$HPHP_MTUNE|$HPHP_LTO|$HPHP_PGO_GEN|$HPHP_PGO_USE|$HPHP_SQLITE_OMIT_JSON|${SQLITE_DEFS[*]}"
SQLITE_NEED_BUILD=0
if [[ ! -f "$OBJ_DIR/sqlite_final.o" || ! -f "$SQLITE_STAMP" || \
      "$(cat "$SQLITE_STAMP" 2>/dev/null)" != "$SQLITE_SIG" || \
      "$SQLITE_C" -nt "$OBJ_DIR/sqlite_final.o" || \
      "$SQLITE_H" -nt "$OBJ_DIR/sqlite_final.o" || \
      "$SQLITE_BTREE" -nt "$OBJ_DIR/sqlite_final.o" || \
      "$RT_DIR/hphp_sqlite.c" -nt "$OBJ_DIR/sqlite_final.o" ]]; then
    SQLITE_NEED_BUILD=1
fi

if [[ "$HPHP_LTO_BUNDLE" == "1" ]]; then
    echo "build-runtime: whole-runtime LTO bundle (rt_st + std + uring + sqlite 3.54.1)..."
    cat > "$OBJ_DIR/sqlite3_all.c" <<EOF
#include "$(pwd)/$SQLITE_C"
#include "$(pwd)/$SQLITE_BTREE"
EOF
    $CC "${COMMON_FLAGS[@]}" -flto=auto -DHP_RUNTIME_NO_THREADS -c "$RT_DIR/hphp_rt.c"    -o "$OBJ_DIR/b_rt_st.o"
    $CC "${ARCH_FLAGS[@]}"   -flto=auto -I"$RT_DIR" -include "$RT_DIR/hphp_ext.h" -c "$RT_DIR/hphp_abi.c" -o "$OBJ_DIR/b_abi.o"
    $CC "${COMMON_FLAGS[@]}" -flto=auto                         -c "$RT_DIR/hphp_std.c"   -o "$OBJ_DIR/b_std.o"
    $CC "${COMMON_FLAGS[@]}" -flto=auto                         -c "$RT_DIR/hphp_ui.c"    -o "$OBJ_DIR/b_ui.o"
    $CC "${COMMON_FLAGS[@]}" -flto=auto                         -c "$RT_DIR/hphp_wv2.c"   -o "$OBJ_DIR/b_wv2.o"
    $CC "${COMMON_FLAGS[@]}" -flto=auto                         -c "$RT_DIR/hphp_uring.c" -o "$OBJ_DIR/b_uring.o"
    $CC "${COMMON_FLAGS[@]}" -flto=auto -I"$(dirname "$SQLITE_H")" -c "$RT_DIR/hphp_sqlite.c" -o "$OBJ_DIR/b_sqlite.o"
    $CC "${SQLITE_HOT_FLAGS[@]}" -flto=auto -fvisibility=hidden \
        -I"$(dirname "$SQLITE_H")" "${SQLITE_DEFS[@]}" \
        -c "$OBJ_DIR/sqlite3_all.c" -o "$OBJ_DIR/b_sqlite3.o"
    $CC "${SQLITE_HOT_FLAGS[@]}" -flto=auto -r -nostdlib \
        -flinker-output=nolto-rel -Wno-stringop-overread -Wno-stringop-overflow \
        -o "$OBJ_DIR/runtime_bundle.o" \
        "$OBJ_DIR/b_rt_st.o" "$OBJ_DIR/b_abi.o" "$OBJ_DIR/b_std.o" \
        "$OBJ_DIR/b_ui.o" "$OBJ_DIR/b_wv2.o" "$OBJ_DIR/b_uring.o" \
        "$OBJ_DIR/b_sqlite.o" "$OBJ_DIR/b_sqlite3.o"
    if command -v "$OBJCOPY" >/dev/null 2>&1; then
        nm -g --defined-only "$OBJ_DIR/runtime_bundle.o" | awk '{print $3}' \
            | grep -vE '^(sqlite3|hp_bt_.*_impl$)' \
            > "$OBJ_DIR/bundle_keep.syms" || true
        if [[ -s "$OBJ_DIR/bundle_keep.syms" ]]; then
            "$OBJCOPY" --keep-global-symbols="$OBJ_DIR/bundle_keep.syms" "$OBJ_DIR/runtime_bundle.o"
        fi
    fi
    rm -f "$OUT_DIR"/libhphp_*.a
    $AR rcs "$OUT_DIR/libhphp_std.a"    "$OBJ_DIR/runtime_bundle.o" "$OBJ_DIR/cpuinfo.o"
    $AR rcs "$OUT_DIR/libhphp_rt_st.a"
    $AR rcs "$OUT_DIR/libhphp_rt_mt.a"
    $AR rcs "$OUT_DIR/libhphp_uring.a"
    $AR rcs "$OUT_DIR/libhphp_sqlite.a"
else
    if [[ "$SQLITE_NEED_BUILD" == "1" ]]; then
        echo "build-runtime: compiling stock SQLite 3.54.1 + pure hp_btree + hphp_sqlite (lto=$HPHP_LTO)..."
        # Include unmodified sqlite3.c and hp_btree.c in one TU so SQLITE_PRIVATE remains static
        # (internalizing all ~1,170 internal SQLite functions for full IPA/inlining).
        cat > "$OBJ_DIR/sqlite3_all.c" <<EOF
#include "$(pwd)/$SQLITE_C"
#include "$(pwd)/$SQLITE_BTREE"
EOF
        if [[ "$HPHP_LTO" == "1" ]]; then
            # LTO across sqlite3_all.c + hphp_sqlite.c via partial relocatable link (-r -flinker-output=nolto-rel).
            # -fvisibility=hidden on sqlite3_all.c internalizes all sqlite3_* & hp_bt_*_impl symbols so LTO
            # performs full IPA/inlining into hphp_sqlite.c, producing a plain native ELF64 .o that
            # /usr/bin/ld links with ZERO GCC and ZERO LTO plugin!
            $CC "${SQLITE_HOT_FLAGS[@]}" -flto=auto -fvisibility=hidden \
                -I"$(dirname "$SQLITE_H")" "${SQLITE_DEFS[@]}" \
                -c "$OBJ_DIR/sqlite3_all.c" -o "$OBJ_DIR/sqlite3_lto.o"
            $CC "${COMMON_FLAGS[@]}" -flto=auto \
                -I"$(dirname "$SQLITE_H")" \
                -c "$RT_DIR/hphp_sqlite.c" -o "$OBJ_DIR/hphp_sqlite_lto.o"
            if $CC "${SQLITE_HOT_FLAGS[@]}" -flto=auto -r -nostdlib \
                   -flinker-output=nolto-rel -Wno-stringop-overread \
                   -o "$OBJ_DIR/sqlite_final.o" \
                   "$OBJ_DIR/hphp_sqlite_lto.o" "$OBJ_DIR/sqlite3_lto.o"; then
                # Localize all non-HolyPHP symbols so libhphp_sqlite.a exports strictly the hpbi_* / hp_*_t ABI.
                if command -v "$OBJCOPY" >/dev/null 2>&1; then
                    nm -g --defined-only "$OBJ_DIR/sqlite_final.o" | awk '{print $3}' \
                        | grep -E '^(hpbi_|hp_bt_.*_t$|hp_sqlite_.*_t$)' \
                        > "$OBJ_DIR/sqlite_keep.syms" || true
                    if [[ -s "$OBJ_DIR/sqlite_keep.syms" ]]; then
                        "$OBJCOPY" --keep-global-symbols="$OBJ_DIR/sqlite_keep.syms" "$OBJ_DIR/sqlite_final.o"
                    fi
                fi
            else
                echo "build-runtime: LTO partial link unavailable, falling back to non-LTO objects"
                $CC "${SQLITE_HOT_FLAGS[@]}" \
                    -I"$(dirname "$SQLITE_H")" "${SQLITE_DEFS[@]}" \
                    -c "$OBJ_DIR/sqlite3_all.c" -o "$OBJ_DIR/sqlite3.o"
                $CC "${COMMON_FLAGS[@]}" -I"$(dirname "$SQLITE_H")" \
                    -c "$RT_DIR/hphp_sqlite.c" -o "$OBJ_DIR/hphp_sqlite.o"
                $LD -r -o "$OBJ_DIR/sqlite_final.o" "$OBJ_DIR/hphp_sqlite.o" "$OBJ_DIR/sqlite3.o"
            fi
        else
            $CC "${SQLITE_HOT_FLAGS[@]}" \
                -I"$(dirname "$SQLITE_H")" "${SQLITE_DEFS[@]}" \
                -c "$OBJ_DIR/sqlite3_all.c" -o "$OBJ_DIR/sqlite3.o"
            $CC "${COMMON_FLAGS[@]}" -I"$(dirname "$SQLITE_H")" \
                -c "$RT_DIR/hphp_sqlite.c" -o "$OBJ_DIR/hphp_sqlite.o"
            $LD -r -o "$OBJ_DIR/sqlite_final.o" "$OBJ_DIR/hphp_sqlite.o" "$OBJ_DIR/sqlite3.o"
        fi
        printf '%s\n' "$SQLITE_SIG" > "$SQLITE_STAMP"
    fi

    # 5. Archive the 5 static libraries
    rm -f "$OUT_DIR"/libhphp_*.a
    if [[ "$HPHP_LTO" == "1" ]]; then
        $AR rcs "$OUT_DIR/libhphp_rt_st.a"  "$OBJ_DIR/rt_st_final.o" "${GCOV_OBJS[@]}"
        $AR rcs "$OUT_DIR/libhphp_rt_mt.a"  "$OBJ_DIR/rt_mt_final.o" "${GCOV_OBJS[@]}"
        $AR rcs "$OUT_DIR/libhphp_std.a"    "$OBJ_DIR/std_final.o" "$OBJ_DIR/cpuinfo.o"
    else
        $AR rcs "$OUT_DIR/libhphp_rt_st.a"  "$OBJ_DIR/hphp_rt_st.o" "$OBJ_DIR/hphp_abi.o" "${GCOV_OBJS[@]}"
        $AR rcs "$OUT_DIR/libhphp_rt_mt.a"  "$OBJ_DIR/hphp_rt_mt.o" "$OBJ_DIR/hphp_thr.o" "$OBJ_DIR/hphp_abi.o" "${GCOV_OBJS[@]}"
        $AR rcs "$OUT_DIR/libhphp_std.a"    "$OBJ_DIR/hphp_std.o"   "$OBJ_DIR/hphp_ui.o"  "$OBJ_DIR/hphp_wv2.o" "$OBJ_DIR/cpuinfo.o"
    fi
    $AR rcs "$OUT_DIR/libhphp_uring.a"  "$OBJ_DIR/hphp_uring.o"
    $AR rcs "$OUT_DIR/libhphp_sqlite.a" "$OBJ_DIR/sqlite_final.o"
fi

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

# Also test linking with MT (or ST in bundle mode) + uring + sqlite archives (still zero GCC!)
SMOKE_FULL_RT="$OUT_DIR/libhphp_rt_mt.a"
if [[ "$HPHP_LTO_BUNDLE" == "1" ]]; then
    SMOKE_FULL_RT="$OUT_DIR/libhphp_rt_st.a"
fi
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
    "$SMOKE_FULL_RT" \
    --end-group \
    -L/usr/lib/x86_64-linux-gnu -lc -lm \
    /usr/lib/x86_64-linux-gnu/crtn.o

OUT_FULL=$("$SMOKE_DIR/smoke_full")
if [[ "$OUT_FULL" != "zero-gcc ok" ]]; then
    echo "build-runtime: smoke_full FAILED: got '$OUT_FULL'" >&2
    exit 1
fi

echo "build-runtime: zero-GCC link smoke test PASSED (st=$(stat -c%s "$SMOKE_DIR/smoke_st")B, full=$(stat -c%s "$SMOKE_DIR/smoke_full")B, out='$OUT_ST')"
