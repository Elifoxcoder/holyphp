#!/usr/bin/env bash
# scripts/build-selfhost.sh — Reproducible 3-stage self-hosting bootstrap build
# for the native x86-64 HolyPHP compiler (strictly zero-GCC, zero-as, zero-ld).
#
# Pipeline:
#   1. Build build/hphp-stage1 from src/hphp/main.hphp using Stage 0 (./hphp)
#      (skipped when --fast is given and build/hphp-stage1 already exists).
#   1b. Ensure build/runtime-pure/hphp_rt_pure.o exists (pure HolyPHP, zero C11/libc).
#   2. Build build/hphp-stage2 using build/hphp-stage1 under strict zero-GCC/zero-as/zero-ld PATH.
#   3. Build build/hphp-stage3 using build/hphp-stage2 under strict zero-GCC/zero-as/zero-ld PATH.
#   4. Verify bit-for-bit fixed-point: sha256(build/hphp-stage2) == sha256(build/hphp-stage3)
#      and static zero-libc (no INTERP/DYNAMIC, 0 undefined symbols).
#   5. Attach pure-only HPHPRT01 standalone bundle -> build/hphp-standalone.
#   6. Optionally (--install) install build/hphp-standalone -> ./hphp.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$REPO_ROOT"

FAST=0
REBUILD_RUNTIME=0
DO_INSTALL=0
STAGE0="${STAGE0:-./hphp}"
ENTRY="${COMPILER_ENTRY:-src/hphp/main.hphp}"
STAGE0_OPT="${HPHP_OPT:--O1}"

usage() {
    cat <<'EOF'
usage: scripts/build-selfhost.sh [options]

Options:
  --fast              Reuse existing build/hphp-stage1 if present (skip Stage 0 -> Stage 1)
  --rebuild-runtime   Force rebuilding build/runtime-pure/hphp_rt_pure.o
  --install           Install build/hphp-standalone -> ./hphp after verification
  --stage0 <path>     Stage 0 bootstrap compiler path (default: ./hphp)
  -h, --help          Show this help
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --fast)            FAST=1; shift ;;
        --rebuild-runtime) REBUILD_RUNTIME=1; shift ;;
        --install)         DO_INSTALL=1; shift ;;
        --stage0)          STAGE0="${2:?missing path for --stage0}"; shift 2 ;;
        -h|--help)         usage; exit 0 ;;
        *)                 echo "build-selfhost: unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
done

now_ms() {
    date +%s%3N
}

fmt_ms() {
    local ms="$1"
    printf '%d.%02ds (%d ms)' $((ms / 1000)) $(((ms % 1000) / 10)) "$ms"
}

resolve_bin() {
    local p="$1"
    if [ -x "$p" ]; then
        printf '%s/%s' "$(cd "$(dirname "$p")" && pwd)" "$(basename "$p")"
    elif command -v "$p" >/dev/null 2>&1; then
        command -v "$p"
    else
        printf '%s' "$p"
    fi
}

WORK_TMP="$(mktemp -d "${TMPDIR:-/tmp}/hphp-build-selfhost.XXXXXX")"
trap 'rm -rf "$WORK_TMP"' EXIT

ORIG_PATH="$PATH"
CLEAN_PATH=""

build_clean_path() {
    local bin_dir="$WORK_TMP/clean-bin"
    mkdir -p "$bin_dir"
    # Minimal POSIX tools ONLY — zero GCC, zero as, zero external ld!
    local tools=(
        sh env chmod mkdir rm rmdir mv cp cat dirname basename
        realpath readlink stat uname true false test "[" echo printf pwd id prlimit
    )
    local t p
    for t in "${tools[@]}"; do
        p="$(PATH="$ORIG_PATH" command -v "$t" 2>/dev/null || true)"
        if [ -n "$p" ] && [ -x "$p" ]; then
            ln -sf "$p" "$bin_dir/$t"
        fi
    done

    local forbidden
    for forbidden in gcc cc g++ c++ clang clang++ tcc as gas nasm yasm ld ld.bfd ld.lld x86_64-w64-mingw32-ld x86_64-w64-mingw32-gcc; do
        if [ -e "$bin_dir/$forbidden" ]; then
            echo "build-selfhost: FATAL: forbidden tool '$forbidden' found in sanitized PATH" >&2
            exit 2
        fi
    done
    CLEAN_PATH="$bin_dir"
}

mkdir -p build

S1="build/hphp-stage1"
S2="build/hphp-stage2"
S3="build/hphp-stage3"

# ---- Step 1: Stage 0 -> Stage 1 ---------------------------------------------
dt1=0
if [ "$FAST" -eq 1 ] && [ -x "$S1" ]; then
    echo "=== [1/3] Reusing existing $S1 (--fast) ==="
else
    if [ ! -x "$STAGE0" ]; then
        echo "build-selfhost: ERROR: Stage 0 compiler not found or not executable: $STAGE0" >&2
        exit 1
    fi
    STAGE0_BIN="$(resolve_bin "$STAGE0")"
    echo "=== [1/3] Stage 0 ($STAGE0_BIN) -> $S1 (HPHP_OPT=$STAGE0_OPT) ==="
    t0="$(now_ms)"
    HPHP_OPT="$STAGE0_OPT" HPHP_NO_CACHE=1 "$STAGE0_BIN" build "$ENTRY" -o "$S1"
    t1="$(now_ms)"
    dt1=$((t1 - t0))
    chmod +x "$S1"
    echo "  OK Stage 1 built in $(fmt_ms "$dt1") ($(stat -c%s "$S1") bytes)"
fi

# ---- Step 1b: Pure-HolyPHP zero-libc runtime object -------------------------
PURE_OBJ="build/runtime-pure/hphp_rt_pure.o"
S1_ABS="$(resolve_bin "$S1")"
if [ "$REBUILD_RUNTIME" -eq 1 ] || [ ! -f "$PURE_OBJ" ]; then
    echo "=== [1b/3] Building pure runtime object ($PURE_OBJ) ==="
    t0="$(now_ms)"
    HPHP="$S1_ABS" bash scripts/build-pure-runtime.sh
    t1="$(now_ms)"
    echo "  OK pure runtime built in $(fmt_ms $((t1 - t0)))"
else
    echo "=== [1b/3] Pure runtime object already present ($PURE_OBJ) ==="
fi

# ---- Step 2: Stage 1 -> Stage 2 (zero-GCC, zero-as, zero-ld) ----------------
build_clean_path

echo "=== [2/3] Stage 1 ($S1) -> $S2 (strict zero-GCC, zero-as, zero-ld PATH) ==="
t0="$(now_ms)"
PATH="$CLEAN_PATH" HPHP_NO_CACHE=1 HPHP_OPT="$STAGE0_OPT" "$S1_ABS" build "$ENTRY" -o "$S2"
t1="$(now_ms)"
dt2=$((t1 - t0))
chmod +x "$S2"
echo "  OK Stage 2 built in $(fmt_ms "$dt2") ($(stat -c%s "$S2") bytes)"

# ---- Step 3: Stage 2 -> Stage 3 (zero-GCC, zero-as, zero-ld) ----------------
S2_ABS="$(resolve_bin "$S2")"

echo "=== [3/3] Stage 2 ($S2) -> $S3 (strict zero-GCC, zero-as, zero-ld PATH) ==="
t0="$(now_ms)"
PATH="$CLEAN_PATH" HPHP_NO_CACHE=1 HPHP_OPT="$STAGE0_OPT" "$S2_ABS" build "$ENTRY" -o "$S3"
t1="$(now_ms)"
dt3=$((t1 - t0))
chmod +x "$S3"
echo "  OK Stage 3 built in $(fmt_ms "$dt3") ($(stat -c%s "$S3") bytes)"

# ---- Step 4: Fixed-point & static zero-libc verification --------------------
for bin in "$S2" "$S3"; do
    if readelf -lW "$bin" | grep -Eq 'INTERP|DYNAMIC'; then
        echo "FAIL: $bin contains dynamic INTERP/DYNAMIC segment (expected static zero-libc!)" >&2
        exit 1
    fi
    if [ -n "$(nm -u "$bin" 2>/dev/null || true)" ]; then
        echo "FAIL: $bin has undefined symbols:" >&2
        nm -u "$bin" >&2
        exit 1
    fi
done
sz1="$(stat -c%s "$S1")"
sz2="$(stat -c%s "$S2")"
sz3="$(stat -c%s "$S3")"
h1="$(sha256sum "$S1" | awk '{print $1}')"
h2="$(sha256sum "$S2" | awk '{print $1}')"
h3="$(sha256sum "$S3" | awk '{print $1}')"

echo ""
echo "=== Self-Hosting Bootstrap Summary ==="
if [ "$dt1" -gt 0 ]; then
    printf '  Stage 1: %10d bytes  %s  sha256=%s\n' "$sz1" "$(fmt_ms "$dt1")" "$h1"
else
    printf '  Stage 1: %10d bytes  %-22s  sha256=%s\n' "$sz1" "(reused --fast)" "$h1"
fi
printf '  Stage 2: %10d bytes  %s  sha256=%s\n' "$sz2" "$(fmt_ms "$dt2")" "$h2"
printf '  Stage 3: %10d bytes  %s  sha256=%s\n' "$sz3" "$(fmt_ms "$dt3")" "$h3"

if [ "$h2" != "$h3" ]; then
    echo "" >&2
    echo "FAIL: Stage 2 and Stage 3 binaries are NOT bit-for-bit identical!" >&2
    echo "  hint: cmp -l $S2 $S3 | head -n 20" >&2
    exit 1
fi

echo ""
echo "PASS: Bit-for-bit fixed-point verified (zero-GCC, zero-as, zero-ld, static zero-libc, sha256=$h2)"

# ---- Step 5: Attach pure-only HPHPRT01 standalone bundle --------------------
STANDALONE="build/hphp-standalone"
echo ""
echo "=== Attaching HPHPRT01 standalone bundle -> $STANDALONE ==="
python3 scripts/embed-bundle.py "$S2" --out "$STANDALONE" --pure-rt-obj "$PURE_OBJ" --pure-only --lib-dir "packages/lib"
chmod +x "$STANDALONE"

# ---- Step 6: Optional --install ---------------------------------------------
if [ "$DO_INSTALL" -eq 1 ]; then
    cp -f "$STANDALONE" "./hphp.new"
    chmod +x "./hphp.new"
    mv -f "./hphp.new" "./hphp"
    echo "  Installed standalone $STANDALONE -> ./hphp"
fi
