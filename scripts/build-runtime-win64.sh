#!/usr/bin/env bash
# build-runtime-win64.sh — precompile the HolyPHP C runtime into Win64 COFF
# static archives (build/runtime-lib-win64/*.a) for the self-hosted native
# x86-64 compiler targeting Windows (--target=windows).
set -euo pipefail
cd "$(dirname "$0")/.."

CC=${CC:-x86_64-w64-mingw32-gcc}
AR=${AR:-x86_64-w64-mingw32-ar}
NM=${NM:-x86_64-w64-mingw32-nm}

RT_DIR="src/hphpc/runtime"
OUT_DIR="${HPHP_WIN64_RUNTIME_LIB_DIR:-build/runtime-lib-win64}"
OBJ_DIR="$OUT_DIR/obj"
mkdir -p "$OUT_DIR" "$OBJ_DIR"

COMMON_FLAGS=(
    -O3
    -ffunction-sections
    -fdata-sections
    -std=c11
    -I"$RT_DIR"
    -include "$RT_DIR/hphp_ext.h"
)

echo "build-runtime-win64: compiling Win64 runtime objects into $OBJ_DIR..."

# 1. Core runtime (single-threaded & multi-threaded + ABI shims + threads)
$CC "${COMMON_FLAGS[@]}" -DHP_RUNTIME_NO_THREADS -c "$RT_DIR/hphp_rt.c"  -o "$OBJ_DIR/hphp_rt_st.o"
$CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_rt.c"  -o "$OBJ_DIR/hphp_rt_mt.o"
$CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_abi.c" -o "$OBJ_DIR/hphp_abi.o"
$CC "${COMMON_FLAGS[@]}"                         -c "$RT_DIR/hphp_thr.c" -o "$OBJ_DIR/hphp_thr.o"

# 2. Standard builtins + UI/WV2 (plus cpuinfo.o from MinGW libgcc if present)
$CC "${COMMON_FLAGS[@]}" -c "$RT_DIR/hphp_std.c" -o "$OBJ_DIR/hphp_std.o"
$CC "${COMMON_FLAGS[@]}" -c "$RT_DIR/hphp_ui.c"  -o "$OBJ_DIR/hphp_ui.o"
$CC "${COMMON_FLAGS[@]}" -c "$RT_DIR/hphp_wv2.c" -o "$OBJ_DIR/hphp_wv2.o"
LIBGCC_A=$($CC -print-libgcc-file-name)
STD_EXTRAS=()
if $AR t "$LIBGCC_A" | grep -q '^cpuinfo\.o$'; then
    (cd "$OBJ_DIR" && $AR x "$LIBGCC_A" cpuinfo.o)
    STD_EXTRAS+=("$OBJ_DIR/cpuinfo.o")
fi

# 3. Optional epoll / io_uring transport (compiles stub or WinSock path if supported)
HAS_URING=0
if $CC "${COMMON_FLAGS[@]}" -c "$RT_DIR/hphp_uring.c" -o "$OBJ_DIR/hphp_uring.o" 2>"$OBJ_DIR/uring_err.log"; then
    HAS_URING=1
    rm -f "$OBJ_DIR/uring_err.log"
else
    echo "build-runtime-win64: note: hphp_uring.c skipped on Win64 ($(head -n 2 "$OBJ_DIR/uring_err.log" | tr '\n' ' '))"
fi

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
)

if [[ ! -f "$OBJ_DIR/sqlite3.o" || "$SQLITE_C" -nt "$OBJ_DIR/sqlite3.o" || \
      "$SQLITE_H" -nt "$OBJ_DIR/sqlite3.o" || "$SQLITE_BTREE" -nt "$OBJ_DIR/sqlite3.o" ]]; then
    echo "build-runtime-win64: compiling vendored sqlite3 + hp_btree..."
    cat "$SQLITE_C" "$SQLITE_BTREE" > "$OBJ_DIR/sqlite3_all.c"
    $CC -O3 -ffunction-sections -fdata-sections -std=c11 -fno-strict-aliasing \
        -I"$(dirname "$SQLITE_H")" "${SQLITE_DEFS[@]}" \
        -c "$OBJ_DIR/sqlite3_all.c" -o "$OBJ_DIR/sqlite3.o"
fi
$CC "${COMMON_FLAGS[@]}" -I"$(dirname "$SQLITE_H")" \
    -c "$RT_DIR/hphp_sqlite.c" -o "$OBJ_DIR/hphp_sqlite.o"

# 5. Archive static libraries
rm -f "$OUT_DIR"/libhphp_*.a
$AR rcs "$OUT_DIR/libhphp_rt_st.a"  "$OBJ_DIR/hphp_rt_st.o" "$OBJ_DIR/hphp_abi.o"
$AR rcs "$OUT_DIR/libhphp_rt_mt.a"  "$OBJ_DIR/hphp_rt_mt.o" "$OBJ_DIR/hphp_thr.o" "$OBJ_DIR/hphp_abi.o"
$AR rcs "$OUT_DIR/libhphp_std.a"    "$OBJ_DIR/hphp_std.o"   "$OBJ_DIR/hphp_ui.o"  "$OBJ_DIR/hphp_wv2.o" "${STD_EXTRAS[@]}"
if [[ "$HAS_URING" -eq 1 ]]; then
    $AR rcs "$OUT_DIR/libhphp_uring.a" "$OBJ_DIR/hphp_uring.o"
fi
$AR rcs "$OUT_DIR/libhphp_sqlite.a" "$OBJ_DIR/hphp_sqlite.o" "$OBJ_DIR/sqlite3.o"

echo "build-runtime-win64: archive sizes:"
for a in "$OUT_DIR"/libhphp_*.a; do
    printf "  %-20s %10s bytes\n" "$(basename "$a")" "$(stat -c%s "$a")"
done
if $NM -u "$OBJ_DIR/hphp_abi.o" | grep -qE '__u?(div|mod)ti3'; then
    echo "build-runtime-win64: ERROR: hphp_abi.o references libgcc ti3 symbols!" >&2
    exit 1
fi
echo "build-runtime-win64: OK"
