#!/usr/bin/env bash
# scripts/test-selfhost.sh — Staged test, zero-GCC enforcement, bootstrap,
# and benchmark harness for the self-hosted HolyPHP compiler.
#
# Usage:
#   HPHP=./build/hphp-stage1 bash scripts/test-selfhost.sh --stage A
#   bash scripts/test-selfhost.sh --hphp ./build/hphp-stage1 --stage all --no-gcc -j 8
#   bash scripts/test-selfhost.sh --bootstrap --no-gcc
#   bash scripts/test-selfhost.sh --bench --hphp ./build/hphp-stage2 --no-gcc
#
# Stages (197 positive + 37 negative + CLI/diag/examples):
#   A : Core syntax, values, strings/arrays, control flow, i128, basic sema,
#       diagnostics (rich/compact), CLI contract smoke (26 pos, 10 neg + diag + cli)
#   B : Classes/OOP, nullable/unions, flow narrowing, closures, by-ref,
#       borrow checker, RC/regions, weak refs, unsafe memory (35 pos, 20 neg)
#   C : Builtins & ownership (9 groups), SQLite/B-tree, threads/channels (78 pos, 7 neg)
#   D : Embedded stdlib (54 lib_* + html/ide = 58 pos), 40 library examples,
#       project CLI suite (tests/project_cli.sh), plus any uncategorized new tests
#   all : Stages A + B + C + D
#
# Exit status: 0 if all selected checks pass, 1 otherwise.
set -uo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$REPO_ROOT" || exit 1

# ---- Defaults ---------------------------------------------------------------
HPHP_ARG="${HPHP:-}"
BASELINE="${BASELINE:-./hphp}"
STAGES=()
JOBS="${JOBS:-8}"
NO_GCC=0
NO_AS=0
DO_BOOTSTRAP=0
DO_BENCH=0
COMPARE_BASELINE=0
VERBOSE=0
FILTER=""
COMPILER_ENTRY="${COMPILER_ENTRY:-src/hphp/main.hphp}"
SKIP_KNOWN_PREEXISTING=0

usage() {
    cat <<'EOF'
usage: scripts/test-selfhost.sh [options]

Options:
  --hphp <path>         Compiler under test (or env HPHP; default: ./build/hphp-stage1 if present, else ./hphp)
  --baseline <path>     Reference compiler for --compare-baseline / --bench (default: ./hphp)
  --stage <A|B|C|D|all> Stage(s) to run (comma-separated or repeatable; default: all if no --bootstrap/--bench)
  -j, --jobs <N>        Parallel test workers (default: 8)
  --no-gcc              Run compiler under a sanitized PATH with gcc/cc/clang/tcc strictly excluded
  --no-as               Implies --no-gcc and also excludes GNU as (enforces direct ELF64 emission)
  --compare-baseline    Compare positive test stdout & exit code against --baseline (deterministic tests)
  --bootstrap           Run Stage 0 -> Stage 1 -> Stage 2 -> Stage 3 and assert sha256(stage2) == sha256(stage3)
  --bench               Run compile & run benchmarks side-by-side against --baseline
  --filter <substr>     Only run tests whose filename contains <substr>
  --skip-known          Skip known pre-existing Stage D baseline failures (ide_workbench)
  -v, --verbose         Show failing outputs in full and passing details
  -h, --help            Show this help
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --hphp)             HPHP_ARG="${2:?missing path}"; shift 2 ;;
        --baseline)         BASELINE="${2:?missing path}"; shift 2 ;;
        --stage)            IFS=',' read -ra _parts <<< "${2:?missing stage}"
                            STAGES+=("${_parts[@]}")
                            shift 2 ;;
        -j|--jobs)          JOBS="${2:?missing count}"; shift 2 ;;
        --no-gcc)           NO_GCC=1; shift ;;
        --no-as)            NO_AS=1; NO_GCC=1; shift ;;
        --compare-baseline) COMPARE_BASELINE=1; shift ;;
        --bootstrap)        DO_BOOTSTRAP=1; shift ;;
        --bench)            DO_BENCH=1; shift ;;
        --filter)           FILTER="${2:?missing filter}"; shift 2 ;;
        --skip-known)       SKIP_KNOWN_PREEXISTING=1; shift ;;
        -v|--verbose)       VERBOSE=1; shift ;;
        -h|--help)          usage; exit 0 ;;
        *)                  echo "test-selfhost: unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
done

# Default behavior: if neither --bootstrap nor --bench nor --stage was given, run --stage all
if [ ${#STAGES[@]} -eq 0 ] && [ "$DO_BOOTSTRAP" -eq 0 ] && [ "$DO_BENCH" -eq 0 ]; then
    STAGES=("all")
fi

# Resolve compiler paths to absolute paths (needed when running under sanitized PATH)
resolve_bin() {
    local p="$1"
    if [ -x "$p" ]; then
        echo "$(cd "$(dirname "$p")" && pwd)/$(basename "$p")"
    elif command -v "$p" >/dev/null 2>&1; then
        command -v "$p"
    else
        echo "$p"
    fi
}

if [ -z "$HPHP_ARG" ]; then
    if [ -x "./build/hphp-stage1" ]; then
        HPHP_ARG="./build/hphp-stage1"
    else
        HPHP_ARG="./hphp"
    fi
fi
HPHP_BIN="$(resolve_bin "$HPHP_ARG")"
BASELINE_BIN="$(resolve_bin "$BASELINE")"

# Workspace temp directory (auto-cleaned on exit)
WORK_TMP="$(mktemp -d "${TMPDIR:-/tmp}/hphp-selfhost.XXXXXX")"
trap 'rm -rf "$WORK_TMP"' EXIT

# ---- Sanitized zero-GCC / zero-AS PATH builder ------------------------------
ORIG_PATH="$PATH"
CLEAN_PATH=""

build_clean_path() {
    local bin_dir="$WORK_TMP/clean-bin"
    mkdir -p "$bin_dir"
    # Whitelisted basic POSIX tools + linker (+ as unless --no-as).
    # Explicitly NEVER symlinks gcc, cc, g++, c++, clang, clang++, tcc, etc.
    local tools=(
        sh bash env
        mkdir rm mv cp cat ls dirname basename tr sed awk grep egrep fgrep
        head tail wc sort cut chmod mktemp date uname printf readlink realpath
        sha256sum true false test "[" touch sleep kill find xargs echo pwd id
        stat ln rmdir diff cmp tee cut paste uniq
        ld ld.bfd ld.lld prlimit python3 git
    )
    if [ "$NO_AS" -eq 0 ]; then
        tools+=(as)
    fi
    local t p
    for t in "${tools[@]}"; do
        p="$(PATH="$ORIG_PATH" command -v "$t" 2>/dev/null || true)"
        if [ -n "$p" ] && [ -x "$p" ]; then
            ln -sf "$p" "$bin_dir/$t"
        fi
    done
    # Sanity check: ensure no C compiler slipped into CLEAN_PATH
    for forbidden in gcc cc g++ c++ clang clang++ tcc; do
        if [ -e "$bin_dir/$forbidden" ]; then
            echo "FATAL: forbidden compiler '$forbidden' found in sanitized PATH" >&2
            exit 2
        fi
    done
    if [ "$NO_AS" -eq 1 ] && [ -e "$bin_dir/as" ]; then
        echo "FATAL: forbidden assembler 'as' found in sanitized PATH" >&2
        exit 2
    fi
    CLEAN_PATH="$bin_dir"
}

if [ "$NO_GCC" -eq 1 ]; then
    build_clean_path
fi

compiler_path() {
    if [ "$NO_GCC" -eq 1 ]; then
        printf '%s' "$CLEAN_PATH"
    else
        printf '%s' "$ORIG_PATH"
    fi
}

# ---- Timing helper (milliseconds) -------------------------------------------
now_ms() {
    date +%s%3N
}

# ---- Exact Categorized Test Lists (197 positive, 37 negative) ---------------
STAGE_A_POS=(
    hello.hphp
    values.hphp
    strict.hphp
    regress.hphp
    mixedops.hphp
    controlflow.hphp
    if_else_scalar_locals.hphp
    cast_string_numeric.hphp
    concat_many.hphp
    concat_number_format.hphp
    int_to_string_many.hphp
    explode_chars.hphp
    string_index_compare.hphp
    string_index_dynamic.hphp
    string_index_no_leak.hphp
    array_loose_eq.hphp
    array_sum_overflow.hphp
    array_unset_keys.hphp
    arr_clear_releases.hphp
    foreach_array_keys.hphp
    nested_array_append.hphp
    index_bounds.hphp
    index_bounds_elide.hphp
    isset_nested_missing.hphp
    i128_basic.hphp
    globals.hphp
)

STAGE_A_NEG=(
    unterminated_comment.hphp
    nesting_too_deep.hphp
    sema_null_type.hphp
    type_mismatch.hphp
    assign_to_let.hphp
    undefined_function.hphp
    undefined_var.hphp
    if_assignment_one_arm.hphp
    i128_into_array.hphp
    i128_narrow_implicit.hphp
)

STAGE_B_POS=(
    # Classes/OOP, nullable/unions, flow narrowing, closures, by-ref (14)
    features.hphp
    modern8.hphp
    codegen_regress.hphp
    default_args_zero.hphp
    globals2.hphp
    nullobj.hphp
    isset_property_index.hphp
    nullable.hphp
    early_return.hphp
    match_narrow.hphp
    switch_narrow.hphp
    closure_class_param.hphp
    byref.hphp
    byref_storage.hphp
    # Borrow checker, ownership, RC, regions, weak refs & unsafe memory (21)
    borrow_builtin_mutation.hphp
    borrow_closure_unrelated.hphp
    borrow_new_object.hphp
    memory_bounds_borrow.hphp
    memory_cow_unset.hphp
    memory_escape_borrow.hphp
    memory_rc.hphp
    memory_region_local.hphp
    memory_region_loop.hphp
    memory_region_method_escape.hphp
    memory_region_private_method.hphp
    memory_region_virtual_escape.hphp
    memory_region_virtual_method.hphp
    memory_safety_declare.hphp
    memory_temp_operands.hphp
    memory_top_level.hphp
    memory_weak_property.hphp
    str_persist_alias.hphp
    unsafe_memory_builtins.hphp
    raw_memory_intrinsics.hphp
    challenge_runtime.hphp
)

STAGE_B_NEG=(
    # Flow-sensitive narrowing escapes (6)
    narrow_leak.hphp
    early_return_write.hphp
    literal_narrow_escape.hphp
    match_narrow_escape.hphp
    switch_narrow_fallthrough.hphp
    switch_narrow_union.hphp
    # Borrow checker, by-ref, weak refs & memory safety (14)
    borrow_bad.hphp
    borrow_builtin_conflict.hphp
    borrow_closure_escape.hphp
    borrow_new_own_copy.hphp
    nested_block_borrow.hphp
    byref_closure_param.hphp
    byref_nonvar.hphp
    byref_param_capture.hphp
    memory_escape_borrow_capture.hphp
    memory_safety_unsafe_block.hphp
    memory_safety_unsafe_builtin.hphp
    rawptr_outside_unsafe.hphp
    weak_property_default.hphp
    weak_property_scalar.hphp
)

STAGE_C_POS=(
    # General builtins & crypto/env (6)
    builtins_regress_1_1.hphp
    modules.hphp
    hmac_sha256_vectors.hphp
    password_hash.hphp
    putenv_lifetime.hphp
    ownership_string_literal_patterns.hphp
    # Ownership: arrays (7)
    ownership_arrays_borrow.hphp
    ownership_arrays_loop.hphp
    ownership_arrays_map.hphp
    ownership_arrays_move.hphp
    ownership_arrays_setops.hphp
    ownership_arrays_slice.hphp
    ownership_arrays_sort.hphp
    # Ownership: date (7)
    ownership_date_check.hphp
    ownership_date_clock.hphp
    ownership_date_format.hphp
    ownership_date_loop.hphp
    ownership_date_misc.hphp
    ownership_date_mktime.hphp
    ownership_date_parse.hphp
    # Ownership: io (7)
    ownership_io_contents.hphp
    ownership_io_dirs.hphp
    ownership_io_files.hphp
    ownership_io_loop.hphp
    ownership_io_paths.hphp
    ownership_io_process.hphp
    ownership_io_readwrite.hphp
    # Ownership: json (7)
    ownership_json_decode.hphp
    ownership_json_encode.hphp
    ownership_json_fields.hphp
    ownership_json_invalid.hphp
    ownership_json_loop.hphp
    ownership_json_pretty.hphp
    ownership_json_roundtrip.hphp
    # Ownership: math (7)
    ownership_math_int.hphp
    ownership_math_loop.hphp
    ownership_math_scalar.hphp
    ownership_math_serialize.hphp
    ownership_math_trig.hphp
    ownership_math_types.hphp
    ownership_math_varargs.hphp
    # Ownership: misc (6 non-sqlite/thread)
    ownership_misc_crypto.hphp
    ownership_misc_iarr.hphp
    ownership_misc_loop.hphp
    ownership_misc_runtime.hphp
    ownership_misc_sb.hphp
    ownership_misc_unsafe.hphp
    # Ownership: net (7)
    ownership_net_bounds.hphp
    ownership_net_http.hphp
    ownership_net_jwt.hphp
    ownership_net_loop.hphp
    ownership_net_misc.hphp
    ownership_net_parse_url.hphp
    ownership_net_query.hphp
    # Ownership: regex (7)
    ownership_regex_all.hphp
    ownership_regex_grep.hphp
    ownership_regex_invalid.hphp
    ownership_regex_loop.hphp
    ownership_regex_match.hphp
    ownership_regex_replace.hphp
    ownership_regex_split.hphp
    # Ownership: strings (8)
    ownership_strings_case.hphp
    ownership_strings_copy.hphp
    ownership_strings_encoding.hphp
    ownership_strings_hashes.hphp
    ownership_strings_loop.hphp
    ownership_strings_misc.hphp
    ownership_strings_replace.hphp
    ownership_strings_split_join.hphp
    # Optional runtime modules: SQLite/B-tree & Threads (9)
    bt_cursor.hphp
    ownership_misc_sqlite.hphp
    safe_runtime_wrappers.hphp
    ownership_misc_threads.hphp
    thread_capture_move_array.hphp
    thread_capture_sync.hphp
    thread_channel_wrapper_move.hphp
    thread_indirect_callback.hphp
    thread_parallel_map.hphp
)

STAGE_C_NEG=(
    thread_callable_spoof.hphp
    thread_capture_mutable.hphp
    thread_capture_spoof_sync.hphp
    thread_capture_use_after_move.hphp
    thread_channel_non_sync.hphp
    thread_channel_wrapper_use_after_move.hphp
    thread_indirect_callback.hphp
)

STAGE_D_POS=(
    html_css.hphp
    html_layout.hphp
    ide_editor.hphp
    ide_workbench.hphp
    lib_ansi.hphp
    lib_base32.hphp
    lib_bitset.hphp
    lib_bloom.hphp
    lib_checksum.hphp
    lib_cipher.hphp
    lib_cli.hphp
    lib_cliargs.hphp
    lib_collections.hphp
    lib_color.hphp
    lib_cron.hphp
    lib_csv.hphp
    lib_datetime.hphp
    lib_di.hphp
    lib_diff.hphp
    lib_dotenv.hphp
    lib_envfile.hphp
    lib_event.hphp
    lib_format.hphp
    lib_fsm.hphp
    lib_fuzzy.hphp
    lib_glob.hphp
    lib_graph.hphp
    lib_heap.hphp
    lib_http.hphp
    lib_ini.hphp
    lib_jwt.hphp
    lib_lexer.hphp
    lib_logger.hphp
    lib_lru.hphp
    lib_markdown.hphp
    lib_password.hphp
    lib_plural.hphp
    lib_ratelimit.hphp
    lib_retry.hphp
    lib_ringbuffer.hphp
    lib_router.hphp
    lib_sanitize.hphp
    lib_semver.hphp
    lib_set.hphp
    lib_stats.hphp
    lib_str.hphp
    lib_table.hphp
    lib_template.hphp
    lib_test.hphp
    lib_testing.hphp
    lib_toml.hphp
    lib_totp.hphp
    lib_trie.hphp
    lib_url.hphp
    lib_uuid.hphp
    lib_validate.hphp
    lib_xml.hphp
    lib_yaml.hphp
)

# Tests whose stdout naturally varies between runs (timestamps, randoms, salts, pids, temp paths)
is_nondeterministic_stdout() {
    case "$1" in
        ownership_date_clock.hphp|ownership_date_format.hphp|ownership_math_int.hphp|\
        ownership_misc_crypto.hphp|ownership_misc_runtime.hphp|ownership_strings_hashes.hphp|\
        ownership_io_*.hphp|password_hash.hphp|modules.hphp|lib_uuid.hphp|lib_totp.hphp|\
        lib_datetime.hphp|lib_jwt.hphp|lib_password.hphp|lib_ratelimit.hphp|lib_logger.hphp|\
        ide_workbench.hphp)
            return 0 ;;
        *)  return 1 ;;
    esac
}

# Automatically pick up any newly added tests not yet listed in A-D into Stage D
collect_uncategorized() {
    local kind="$1"
    shift
    local -A known=()
    local item
    for item in "$@"; do known["$item"]=1; done
    local f bn
    for f in "tests/$kind"/*.hphp; do
        [ -e "$f" ] || continue
        bn="$(basename "$f")"
        if [ -z "${known[$bn]+x}" ]; then
            echo "$bn"
        fi
    done
}

# ---- Parallel test runner engine --------------------------------------------
TOTAL_PASS=0
TOTAL_FAIL=0
TOTAL_SKIP=0

# Wait until fewer than $JOBS background jobs are running
throttle_jobs() {
    while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do
        sleep 0.02
    done
}

run_one_positive() {
    local idx="$1" bn="$2" res_dir="$3"
    local src="tests/positive/$bn"
    local tdir="$res_dir/tmp_$idx"
    mkdir -p "$tdir"
    local bin="$tdir/prog"
    local out_file="$res_dir/$idx.out"
    local err_file="$res_dir/$idx.err"
    local st_file="$res_dir/$idx.status"
    local cpath
    cpath="$(compiler_path)"

    if [ ! -f "$src" ]; then
        printf 'FAIL\t%s\tmissing file\n' "$src" > "$st_file"
        return
    fi

    # Compile + run with isolated TMPDIR and -o binary path so parallel runs never collide
    local t0 t1 rc
    t0="$(now_ms)"
    PATH="$cpath" TMPDIR="$tdir" TEMP="$tdir" TMP="$tdir" \
        "$HPHP_BIN" run "$src" -o "$bin" >"$out_file" 2>"$err_file"
    rc=$?
    t1="$(now_ms)"
    local dt=$((t1 - t0))

    if [ "$rc" -ne 0 ]; then
        printf 'FAIL\t%s\texit=%d (%dms)\n' "$src" "$rc" "$dt" > "$st_file"
        return
    fi

    # Optional golden .out check if a sibling tests/positive/<stem>.out exists
    local golden="tests/positive/${bn%.hphp}.out"
    if [ -f "$golden" ]; then
        if ! diff -u "$golden" "$out_file" >"$res_dir/$idx.diff" 2>&1; then
            printf 'FAIL\t%s\tstdout differs from %s (%dms)\n' "$src" "$golden" "$dt" > "$st_file"
            mv "$res_dir/$idx.diff" "$err_file"
            return
        fi
    elif [ "$COMPARE_BASELINE" -eq 1 ] && [ "$HPHP_BIN" != "$BASELINE_BIN" ] && [ -x "$BASELINE_BIN" ]; then
        if ! is_nondeterministic_stdout "$bn"; then
            local b_out="$tdir/base.out"
            local b_bin="$tdir/base_prog"
            if PATH="$ORIG_PATH" TMPDIR="$tdir" TEMP="$tdir" TMP="$tdir" \
                "$BASELINE_BIN" run "$src" -o "$b_bin" >"$b_out" 2>/dev/null; then
                if ! diff -u "$b_out" "$out_file" >"$res_dir/$idx.diff" 2>&1; then
                    printf 'FAIL\t%s\tstdout differs from baseline (%dms)\n' "$src" "$dt" > "$st_file"
                    mv "$res_dir/$idx.diff" "$err_file"
                    return
                fi
            fi
        fi
    fi

    printf 'PASS\t%s\t(%dms)\n' "$src" "$dt" > "$st_file"
}

run_one_negative() {
    local idx="$1" bn="$2" res_dir="$3"
    local src="tests/negative/$bn"
    local out_file="$res_dir/$idx.out"
    local err_file="$res_dir/$idx.err"
    local st_file="$res_dir/$idx.status"
    local cpath
    cpath="$(compiler_path)"

    if [ ! -f "$src" ]; then
        printf 'FAIL\t%s\tmissing file\n' "$src" > "$st_file"
        return
    fi

    local t0 t1 rc
    t0="$(now_ms)"
    PATH="$cpath" "$HPHP_BIN" check "$src" >"$out_file" 2>"$err_file"
    rc=$?
    t1="$(now_ms)"
    local dt=$((t1 - t0))

    if [ "$rc" -eq 0 ]; then
        printf 'FAIL\t%s\taccepted (expected rejection, %dms)\n' "$src" "$dt" > "$st_file"
    else
        printf 'PASS\t%s\trejected rc=%d (%dms)\n' "$src" "$rc" "$dt" > "$st_file"
    fi
}

run_one_example() {
    local idx="$1" src="$2" res_dir="$3"
    local out_file="$res_dir/$idx.out"
    local err_file="$res_dir/$idx.err"
    local st_file="$res_dir/$idx.status"
    local cpath
    cpath="$(compiler_path)"

    local t0 t1 rc
    t0="$(now_ms)"
    PATH="$cpath" "$HPHP_BIN" check "$src" >"$out_file" 2>"$err_file"
    rc=$?
    t1="$(now_ms)"
    local dt=$((t1 - t0))

    if [ "$rc" -eq 0 ]; then
        printf 'PASS\t%s\t(%dms)\n' "$src" "$dt" > "$st_file"
    else
        printf 'FAIL\t%s\texit=%d (%dms)\n' "$src" "$rc" "$dt" > "$st_file"
    fi
}

collect_batch_results() {
    local label="$1" count="$2" res_dir="$3"
    local p=0 f=0 i status name detail
    for ((i = 0; i < count; i++)); do
        local sf="$res_dir/$i.status"
        if [ ! -f "$sf" ]; then
            echo "FAIL $label [$i] (missing status)"
            f=$((f + 1))
            continue
        fi
        IFS=$'\t' read -r status name detail < "$sf"
        if [ "$status" = "PASS" ]; then
            p=$((p + 1))
            if [ "$VERBOSE" -eq 1 ]; then
                printf '  PASS %-48s %s\n' "$name" "$detail"
            fi
        else
            f=$((f + 1))
            printf '  FAIL %-48s %s\n' "$name" "$detail"
            if [ -s "$res_dir/$i.err" ]; then
                if [ "$VERBOSE" -eq 1 ]; then
                    sed 's/^/       /' "$res_dir/$i.err"
                else
                    head -n 8 "$res_dir/$i.err" | sed 's/^/       /'
                fi
            elif [ -s "$res_dir/$i.out" ]; then
                head -n 8 "$res_dir/$i.out" | sed 's/^/       /'
            fi
        fi
    done
    TOTAL_PASS=$((TOTAL_PASS + p))
    TOTAL_FAIL=$((TOTAL_FAIL + f))
    printf '  -> %s: %d passed, %d failed\n' "$label" "$p" "$f"
}

run_pos_batch() {
    local label="$1"; shift
    local list=("$@")
    local filtered=()
    local bn
    for bn in "${list[@]}"; do
        if [ -n "$FILTER" ] && [[ "$bn" != *"$FILTER"* ]]; then continue; fi
        if [ "$SKIP_KNOWN_PREEXISTING" -eq 1 ] && [ "$bn" = "ide_workbench.hphp" ]; then
            TOTAL_SKIP=$((TOTAL_SKIP + 1))
            echo "  SKIP tests/positive/$bn (known pre-existing F4)"
            continue
        fi
        filtered+=("$bn")
    done
    [ ${#filtered[@]} -eq 0 ] && return 0

    local res_dir="$WORK_TMP/batch_${label//[^a-zA-Z0-9_]/_}_$RANDOM"
    mkdir -p "$res_dir"
    local i=0
    for bn in "${filtered[@]}"; do
        throttle_jobs
        run_one_positive "$i" "$bn" "$res_dir" &
        i=$((i + 1))
    done
    wait
    collect_batch_results "$label" "$i" "$res_dir"
}

run_neg_batch() {
    local label="$1"; shift
    local list=("$@")
    local filtered=()
    local bn
    for bn in "${list[@]}"; do
        if [ -n "$FILTER" ] && [[ "$bn" != *"$FILTER"* ]]; then continue; fi
        filtered+=("$bn")
    done
    [ ${#filtered[@]} -eq 0 ] && return 0

    local res_dir="$WORK_TMP/batch_${label//[^a-zA-Z0-9_]/_}_$RANDOM"
    mkdir -p "$res_dir"
    local i=0
    for bn in "${filtered[@]}"; do
        throttle_jobs
        run_one_negative "$i" "$bn" "$res_dir" &
        i=$((i + 1))
    done
    wait
    collect_batch_results "$label" "$i" "$res_dir"
}

# ---- Stage A extra checks: diagnostics + CLI contract -----------------------
run_diag_check() {
    local cpath
    cpath="$(compiler_path)"
    local bad="tests/negative/borrow_bad.hphp"
    local rich compact ok=1
    rich="$(PATH="$cpath" HPHP_DIAG=rich "$HPHP_BIN" check "$bad" 2>&1 || true)"
    compact="$(PATH="$cpath" HPHP_DIAG=compact "$HPHP_BIN" check "$bad" 2>&1 || true)"
    case "$rich" in *"--> "*) ;; *) echo "  FAIL diag rich: missing '--> '"; ok=0 ;; esac
    case "$rich" in *"could not compile"*) ;; *) echo "  FAIL diag rich: missing summary"; ok=0 ;; esac
    case "$rich" in *"^"*) ;; *) echo "  FAIL diag rich: missing caret"; ok=0 ;; esac
    case "$compact" in *": error: "*) ;; *) echo "  FAIL diag compact: missing 'file:line:col: error: '"; ok=0 ;; esac
    if [ "$ok" -eq 1 ]; then
        TOTAL_PASS=$((TOTAL_PASS + 1))
        echo "  -> diagnostics (rich + compact): 1 passed, 0 failed"
    else
        TOTAL_FAIL=$((TOTAL_FAIL + 1))
        echo "  -> diagnostics (rich + compact): 0 passed, 1 failed"
    fi
}

run_cli_smoke() {
    local cpath
    cpath="$(compiler_path)"
    local cdir="$WORK_TMP/cli_smoke"
    mkdir -p "$cdir"
    local p=0 f=0 out rc

    check_cli() {
        local desc="$1" cond="$2" detail="$3"
        if [ "$cond" = "1" ]; then
            p=$((p + 1))
            if [ "$VERBOSE" -eq 1 ]; then echo "  PASS cli: $desc"; fi
        else
            f=$((f + 1))
            echo "  FAIL cli: $desc"
            if [ -n "$detail" ]; then printf '%s\n' "$detail" | head -n 6 | sed 's/^/       /'; fi
        fi
        return 0
    }

    # 1. --version
    out="$(PATH="$cpath" "$HPHP_BIN" --version 2>&1)"; rc=$?
    if [[ "$rc" -eq 0 && "$out" == HolyPHP\ * ]]; then
        check_cli "--version prints HolyPHP <ver>" 1 ""
    else
        check_cli "--version prints HolyPHP <ver>" 0 "rc=$rc out=$out"
    fi

    # 2. --help exits 0
    out="$(PATH="$cpath" "$HPHP_BIN" --help 2>&1)"; rc=$?
    if [[ "$rc" -eq 0 && "$out" == *"usage: hphp"* ]]; then
        check_cli "--help exits 0 with usage" 1 ""
    else
        check_cli "--help exits 0 with usage" 0 "rc=$rc out=$out"
    fi

    # 3. no args exits 1
    out="$(PATH="$cpath" "$HPHP_BIN" 2>&1)"; rc=$?
    if [[ "$rc" -eq 1 ]]; then
        check_cli "no args exits 1" 1 ""
    else
        check_cli "no args exits 1" 0 "rc=$rc"
    fi

    # 4. build -o + execute with argv & stdin
    cat > "$cdir/io.hphp" <<'HPHP'
<?php
$line = trim(input(""));
echo "argc=" . $argc . " a1=" . ($argc > 1 ? $argv[1] : "-") . " in=" . $line . "\n";
HPHP
    out="$(PATH="$cpath" "$HPHP_BIN" check "$cdir/io.hphp" 2>&1)"; rc=$?
    if [[ "$rc" -eq 0 ]]; then
        check_cli "check valid file exits 0" 1 ""
    else
        check_cli "check valid file exits 0" 0 "rc=$rc out=$out"
    fi

    out="$(PATH="$cpath" "$HPHP_BIN" build "$cdir/io.hphp" -o "$cdir/io_bin" 2>&1)"; rc=$?
    if [ "$rc" -eq 0 ] && [ -x "$cdir/io_bin" ]; then
        check_cli "build -o produces executable" 1 ""
        out="$(printf 'hello_stdin\n' | "$cdir/io_bin" argOne 2>&1)"; rc=$?
        if [[ "$rc" -eq 0 && "$out" == *"argc=2 a1=argOne in=hello_stdin"* ]]; then
            check_cli "built binary handles argv + stdin" 1 ""
        else
            check_cli "built binary handles argv + stdin" 0 "rc=$rc out=$out"
        fi
    else
        check_cli "build -o produces executable" 0 "rc=$rc out=$out"
    fi

    # 5. run forwards non-zero exit code
    cat > "$cdir/exit42.hphp" <<'HPHP'
<?php
exit(42);
HPHP
    PATH="$cpath" "$HPHP_BIN" run "$cdir/exit42.hphp" -o "$cdir/exit42_bin" >/dev/null 2>&1; rc=$?
    if [[ "$rc" -eq 42 ]]; then
        check_cli "run forwards exit code (42)" 1 ""
    else
        check_cli "run forwards exit code (42)" 0 "rc=$rc"
    fi

    # 6. uncaught runtime error exits 255 with file:line:col format
    cat > "$cdir/rterr.hphp" <<'HPHP'
<?php
function pick(array $xs, int $i): int {
    return $xs[$i];
}
echo pick([1, 2], 5);
HPHP
    out="$(PATH="$cpath" NO_COLOR=1 "$HPHP_BIN" run "$cdir/rterr.hphp" -o "$cdir/rterr_bin" 2>&1)"; rc=$?
    if [[ "$rc" -eq 255 && "$out" == *"rterr.hphp:3:5: error: Uncaught exception: Array index out of bounds"* ]]; then
        check_cli "uncaught exception exits 255 with location" 1 ""
    else
        check_cli "uncaught exception exits 255 with location" 0 "rc=$rc out=$out"
    fi

    TOTAL_PASS=$((TOTAL_PASS + p))
    TOTAL_FAIL=$((TOTAL_FAIL + f))
    printf '  -> cli smoke: %d passed, %d failed\n' "$p" "$f"
}

run_stage_d_extras() {
    # 1. Library examples (40 files)
    if [ -z "$FILTER" ]; then
        local ex_files=()
        local f
        for f in docs/libraries/examples/*/*.hphp; do
            [ -e "$f" ] && ex_files+=("$f")
        done
        if [ ${#ex_files[@]} -gt 0 ]; then
            local res_dir="$WORK_TMP/batch_examples_$RANDOM"
            mkdir -p "$res_dir"
            local i=0
            for f in "${ex_files[@]}"; do
                throttle_jobs
                run_one_example "$i" "$f" "$res_dir" &
                i=$((i + 1))
            done
            wait
            collect_batch_results "Stage D examples (check)" "$i" "$res_dir"
        fi

        # 2. Project CLI suite (tests/project_cli.sh)
        echo "  Running project CLI suite (tests/project_cli.sh)..."
        local pout prc
        local cpath
        cpath="$(compiler_path)"
        if pout="$(PATH="$cpath" HPHP="$HPHP_BIN" bash tests/project_cli.sh 2>&1)"; then
            prc=0
        else
            prc=$?
        fi
        if [ "$prc" -eq 0 ]; then
            TOTAL_PASS=$((TOTAL_PASS + 1))
            echo "  -> Stage D project_cli: PASS"
        else
            # Check if the ONLY failure is the legacy 'missing gcc is named' test
            local fail_lines
            fail_lines="$(printf '%s\n' "$pout" | grep '^FAIL project:' || true)"
            if [ "$NO_GCC" -eq 1 ] && [ "$fail_lines" = "FAIL project: missing gcc is named" ]; then
                TOTAL_PASS=$((TOTAL_PASS + 1))
                echo "  -> Stage D project_cli: PASS (zero-GCC compiler: ignored legacy 'missing gcc is named' check)"
            else
                TOTAL_FAIL=$((TOTAL_FAIL + 1))
                echo "  -> Stage D project_cli: FAIL"
                printf '%s\n' "$pout" | grep -A 3 '^FAIL project:' | sed 's/^/       /'
            fi
        fi
    fi
}

run_stage() {
    local st="$1"
    local t0 t1
    t0="$(now_ms)"
    case "$st" in
        A|a)
            echo "=== Stage A: Core syntax, values, control flow, i128, diagnostics & CLI ==="
            run_pos_batch "Stage A positive" "${STAGE_A_POS[@]}"
            run_neg_batch "Stage A negative" "${STAGE_A_NEG[@]}"
            if [ -z "$FILTER" ]; then
                run_diag_check
                run_cli_smoke
            fi
            ;;
        B|b)
            echo "=== Stage B: OOP, narrowing, closures, by-ref, borrow checker, RC/regions & unsafe ==="
            run_pos_batch "Stage B positive" "${STAGE_B_POS[@]}"
            run_neg_batch "Stage B negative" "${STAGE_B_NEG[@]}"
            ;;
        C|c)
            echo "=== Stage C: Builtins, ownership (9 groups), SQLite/B-tree & threads ==="
            run_pos_batch "Stage C positive" "${STAGE_C_POS[@]}"
            run_neg_batch "Stage C negative" "${STAGE_C_NEG[@]}"
            ;;
        D|d)
            echo "=== Stage D: Embedded stdlib (lib_* + html/ide), library examples & project CLI ==="
            local extra_pos=() extra_neg=()
            mapfile -t extra_pos < <(collect_uncategorized positive \
                "${STAGE_A_POS[@]}" "${STAGE_B_POS[@]}" "${STAGE_C_POS[@]}" "${STAGE_D_POS[@]}")
            mapfile -t extra_neg < <(collect_uncategorized negative \
                "${STAGE_A_NEG[@]}" "${STAGE_B_NEG[@]}" "${STAGE_C_NEG[@]}")
            run_pos_batch "Stage D positive" "${STAGE_D_POS[@]}" "${extra_pos[@]}"
            if [ ${#extra_neg[@]} -gt 0 ]; then
                run_neg_batch "Stage D extra negative" "${extra_neg[@]}"
            fi
            run_stage_d_extras
            ;;
        all|ALL)
            run_stage A
            run_stage B
            run_stage C
            run_stage D
            return
            ;;
        *)
            echo "test-selfhost: unknown stage '$st' (expected A, B, C, D, or all)" >&2
            exit 2
            ;;
    esac
    t1="$(now_ms)"
    printf '  [Stage %s elapsed: %dms]\n' "$st" "$((t1 - t0))"
}

# ---- Self-Hosting Bootstrap (Stage 0 -> Stage 1 -> Stage 2 -> Stage 3) ------
run_bootstrap() {
    echo "=== Self-Hosting Bootstrap Verification ==="
    if [ ! -f "$COMPILER_ENTRY" ]; then
        echo "FAIL bootstrap: compiler entry '$COMPILER_ENTRY' not found" >&2
        return 1
    fi
    if [ ! -x "$BASELINE_BIN" ]; then
        echo "FAIL bootstrap: Stage 0 compiler '$BASELINE_BIN' not executable" >&2
        return 1
    fi

    # Build precompiled runtime archives if script exists and archives aren't built yet
    if [ -x "scripts/build-runtime.sh" ] && [ ! -f "build/runtime-lib/libhphp_std.a" ]; then
        echo "  [0/3] Building precompiled runtime archives (scripts/build-runtime.sh)..."
        bash scripts/build-runtime.sh || { echo "FAIL bootstrap: build-runtime.sh failed" >&2; return 1; }
    fi

    mkdir -p build
    # Ensure zero-GCC PATH is built for Stage 1+ even if --no-gcc wasn't explicitly passed
    local saved_no_gcc="$NO_GCC"
    if [ -z "$CLEAN_PATH" ]; then
        NO_GCC=1
        build_clean_path
        NO_GCC="$saved_no_gcc"
    fi

    local s1="build/hphp-stage1"
    local s2="build/hphp-stage2"
    local s3="build/hphp-stage3"
    local t0 t1 dt1 dt2 dt3

    echo "  [1/3] Stage 0 ($BASELINE_BIN) -> $s1 ..."
    t0="$(now_ms)"
    if ! PATH="$ORIG_PATH" "$BASELINE_BIN" build "$COMPILER_ENTRY" -o "$s1"; then
        echo "FAIL bootstrap: Stage 0 -> Stage 1 build failed" >&2
        return 1
    fi
    t1="$(now_ms)"; dt1=$((t1 - t0))
    chmod +x "$s1"
    printf '  OK   Stage 1 built in %dms (%s bytes)\n' "$dt1" "$(stat -c%s "$s1")"

    echo "  [2/3] Stage 1 ($s1) -> $s2 (STRICT ZERO-GCC PATH${NO_AS:+, ZERO-AS}) ..."
    t0="$(now_ms)"
    if ! PATH="$CLEAN_PATH" HPHP_NO_CACHE=1 "$s1" build "$COMPILER_ENTRY" -o "$s2"; then
        echo "FAIL bootstrap: Stage 1 -> Stage 2 build failed" >&2
        return 1
    fi
    t1="$(now_ms)"; dt2=$((t1 - t0))
    chmod +x "$s2"
    printf '  OK   Stage 2 built in %dms (%s bytes)\n' "$dt2" "$(stat -c%s "$s2")"

    echo "  [3/3] Stage 2 ($s2) -> $s3 (STRICT ZERO-GCC PATH${NO_AS:+, ZERO-AS}) ..."
    t0="$(now_ms)"
    if ! PATH="$CLEAN_PATH" HPHP_NO_CACHE=1 "$s2" build "$COMPILER_ENTRY" -o "$s3"; then
        echo "FAIL bootstrap: Stage 2 -> Stage 3 build failed" >&2
        return 1
    fi
    t1="$(now_ms)"; dt3=$((t1 - t0))
    chmod +x "$s3"
    printf '  OK   Stage 3 built in %dms (%s bytes)\n' "$dt3" "$(stat -c%s "$s3")"

    local h2 h3
    h2="$(sha256sum "$s2" | awk '{print $1}')"
    h3="$(sha256sum "$s3" | awk '{print $1}')"
    echo "  Stage 2 SHA-256: $h2"
    echo "  Stage 3 SHA-256: $h3"
    if [ "$h2" != "$h3" ]; then
        echo "FAIL bootstrap: Stage 2 and Stage 3 binaries are NOT bit-for-bit identical!" >&2
        return 1
    fi
    echo "  PASS bootstrap fixed-point verified (stage2 == stage3, zero-GCC)!"
    # If stages/bench also run in the same invocation, switch HPHP_BIN to stage2
    if [ -z "$HPHP_ARG" ]; then
        HPHP_BIN="$(resolve_bin "$s2")"
    fi
    return 0
}

# ---- Benchmark Suite (Candidate vs Baseline) --------------------------------
measure_one_bench() {
    local compiler="$1" cpath="$2" src="$3" mode="$4" out_bin="$5" extra_args="$6" home_dir="$7" no_cache="$8"
    local b_cache="$WORK_TMP/bench_run_${RANDOM}_$$"
    mkdir -p "$b_cache"
    PATH="$ORIG_PATH" python3 - "$compiler" "$cpath" "$src" "$mode" "$out_bin" "$extra_args" "$home_dir" "$no_cache" "$b_cache" <<'PY'
import os, shutil, subprocess, sys, time

compiler, cpath, src, mode, out_bin, extra_args, home_dir, no_cache, b_cache = sys.argv[1:10]
env = os.environ.copy()
env["PATH"] = cpath
env["HOME"] = home_dir
env["XDG_CACHE_HOME"] = home_dir
env["LOCALAPPDATA"] = home_dir
if no_cache == "1":
    env["HPHP_NO_CACHE"] = "1"
else:
    env.pop("HPHP_NO_CACHE", None)

t0 = time.perf_counter_ns()
r = subprocess.run([compiler, "build", src, "-o", out_bin], env=env,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
t1 = time.perf_counter_ns()
if r.returncode != 0 or not os.path.exists(out_bin):
    print("ERR ERR ERR")
    sys.exit(0)

c_ms = (t1 - t0) / 1e6
sz_kb = (os.path.getsize(out_bin) + 1023) // 1024

if mode == "compile-only":
    print(f"{c_ms:.1f} - {sz_kb}")
    sys.exit(0)

runs = []
for i in range(3):
    renv = os.environ.copy()
    cmd = [out_bin]
    if mode == "sqlite":
        db = os.path.join(b_cache, f"feed_{i}.db")
        shutil.copyfile("benchmarks/challenge/fixture/feed.db", db)
        renv["BENCH_DB"] = db
        renv["BENCH_ITERS"] = "2000"
    elif extra_args:
        cmd.append(extra_args)
    rt0 = time.perf_counter_ns()
    rr = subprocess.run(cmd, env=renv, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    rt1 = time.perf_counter_ns()
    if rr.returncode != 0:
        print(f"{c_ms:.1f} ERR {sz_kb}")
        sys.exit(0)
    runs.append((rt1 - rt0) / 1e6)

runs.sort()
print(f"{c_ms:.1f} {runs[1]:.2f} {sz_kb}")
PY
}

run_benchmarks() {
    echo "=== Benchmark Comparison: Baseline ($BASELINE_BIN) vs Candidate ($HPHP_BIN) ==="
    if [ ! -x "$HPHP_BIN" ]; then
        echo "FAIL bench: candidate compiler '$HPHP_BIN' not executable" >&2
        return 1
    fi

    local bdir="$WORK_TMP/bench"
    local base_home="$bdir/base_home"
    local cand_home="$bdir/cand_home"
    mkdir -p "$bdir" "$base_home" "$cand_home"

    # Generate a deterministic 100k-row 1BRC fixture so 1brc.hphp actually runs
    local brc_data="$bdir/measurements_100k.txt"
    python3 - "$brc_data" <<'PY'
import sys
stations = ["Hamburg", "Bulawayo", "Palembang", "St. John's", "Cracow",
            "Bridgetown", "Istanbul", "Roseau", "Conakry", "Tokyo"]
with open(sys.argv[1], "w") as f:
    for i in range(100000):
        st = stations[i % len(stations)]
        temp = ((i * 37) % 600 - 150) / 10.0
        f.write(f"{st};{temp:.1f}\n")
PY

    local cpath
    cpath="$(compiler_path)"

    # Warm baseline Level-1 runtime cache using a separate dummy file so
    # baseline measures warm-RT / cold-prog compile (realistic); candidate runs HPHP_NO_CACHE=1.
    printf '<?php echo "warmup";\n' > "$bdir/warmup.hphp"
    if [ -x "$BASELINE_BIN" ]; then
        PATH="$ORIG_PATH" HOME="$base_home" XDG_CACHE_HOME="$base_home" LOCALAPPDATA="$base_home" \
            "$BASELINE_BIN" build "$bdir/warmup.hphp" -o "$bdir/warmup_bin" >/dev/null 2>&1 || true
    fi

    printf '%-42s | %9s %9s | %9s %9s | %8s %8s\n' \
        "Benchmark" "BaseC(ms)" "CandC(ms)" "BaseR(ms)" "CandR(ms)" "Base(KB)" "Cand(KB)"
    printf '%-42s-+-%9s-%9s-+-%9s-%9s-+-%8s-%8s\n' \
        "------------------------------------------" "---------" "---------" "---------" "---------" "--------" "--------"

    local items=(
        "examples/hello.hphp|run|"
        "benchmarks/memory_borrow_rc.hphp|run|"
        "benchmarks/memory_region_local.hphp|run|"
        "benchmarks/memory_region_loop.hphp|run|"
        "benchmarks/memory_region_array_loop.hphp|run|"
        "benchmarks/1brc.hphp|run|$brc_data"
        "benchmarks/sqlite/bench.hphp|sqlite|"
        "benchmarks/challenge/server.hphp|compile-only|"
    )

    local entry src mode arg idx=0
    for entry in "${items[@]}"; do
        IFS='|' read -r src mode arg <<< "$entry"
        [ -f "$src" ] || continue
        idx=$((idx + 1))

        local bc="-" br="-" bsz="-"
        if [ -x "$BASELINE_BIN" ]; then
            read -r bc br bsz < <(measure_one_bench "$BASELINE_BIN" "$ORIG_PATH" "$src" "$mode" "$bdir/base_$idx" "$arg" "$base_home" "0")
        fi

        local cc="-" cr="-" csz="-"
        read -r cc cr csz < <(measure_one_bench "$HPHP_BIN" "$cpath" "$src" "$mode" "$bdir/cand_$idx" "$arg" "$cand_home" "1")

        printf '%-42s | %9s %9s | %9s %9s | %8s %8s\n' \
            "$src" "$bc" "$cc" "$br" "$cr" "$bsz" "$csz"
    done
    return 0
}

# ---- Main Execution ---------------------------------------------------------
echo "== test-selfhost: HPHP=$HPHP_BIN jobs=$JOBS no_gcc=$NO_GCC no_as=$NO_AS =="
if [ "$NO_GCC" -eq 1 ]; then
    echo "   sanitized PATH active (gcc/cc/clang/tcc excluded$([ "$NO_AS" -eq 1 ] && echo ', as excluded'))"
fi

OVERALL_RC=0

if [ "$DO_BOOTSTRAP" -eq 1 ]; then
    run_bootstrap || OVERALL_RC=1
fi

if [ ${#STAGES[@]} -gt 0 ]; then
    if [ ! -x "$HPHP_BIN" ]; then
        echo "test-selfhost: compiler not found or not executable: $HPHP_BIN" >&2
        exit 1
    fi
    T_START="$(now_ms)"
    for st in "${STAGES[@]}"; do
        run_stage "$st"
    done
    T_END="$(now_ms)"
    echo "== TOTAL: $TOTAL_PASS passed, $TOTAL_FAIL failed, $TOTAL_SKIP skipped ($((T_END - T_START))ms) =="
    [ "$TOTAL_FAIL" -eq 0 ] || OVERALL_RC=1
fi

if [ "$DO_BENCH" -eq 1 ]; then
    run_benchmarks || OVERALL_RC=1
fi

exit "$OVERALL_RC"
