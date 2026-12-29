#!/usr/bin/env bash
# build-selfhost-win64.sh — Cross-bootstrap the native self-hosted Windows
# compiler (build/hphp.exe) using the pure-HolyPHP zero-C11 / zero-msvcrt Win64
# runtime, attach its standalone HPHPRT01 PE32+ bundle (build/hphp-standalone.exe),
# and verify Windows-on-Windows self-compilation (build/hphp-win-stage2.exe) under Wine.
set -euo pipefail
cd "$(dirname "$0")/.."

ROOT="$(pwd)"
STAGE2="$ROOT/build/hphp-stage3"
if [[ ! -x "$STAGE2" ]]; then
    STAGE2="$ROOT/build/hphp-stage2"
fi
PURE_WIN="$ROOT/build/runtime-pure/hphp_rt_pure_win64.obj"
RT_WIN="$ROOT/build/runtime-lib-win64"
OUT_EXE="$ROOT/build/hphp.exe"
STANDALONE_EXE="$ROOT/build/hphp-standalone.exe"
WIN_STAGE2_EXE="$ROOT/build/hphp-win-stage2.exe"
HPHP_OPT="${HPHP_OPT:--O1}"
WINE_BIN="${WINE_BIN:-wine}"
REBUILD_RT=0

for arg in "$@"; do
    case "$arg" in
        --rebuild-runtime) REBUILD_RT=1 ;;
        --compiler=*) STAGE2="${arg#*=}" ;;
        *)
            echo "usage: bash scripts/build-selfhost-win64.sh [--rebuild-runtime] [--compiler=PATH]" >&2
            exit 2
            ;;
    esac
done

if [[ ! -x "$STAGE2" ]]; then
    echo "build-selfhost-win64: missing $STAGE2 (run scripts/build-selfhost.sh first)" >&2
    exit 1
fi
if [[ ! -x /usr/bin/x86_64-w64-mingw32-ld ]]; then
    echo "build-selfhost-win64: missing /usr/bin/x86_64-w64-mingw32-ld" >&2
    exit 1
fi

check_win64_imports() {
    local exe="$1"
    local dlls
    dlls="$(x86_64-w64-mingw32-objdump -p "$exe" | awk '/DLL Name:/{print $3}')"
    if [[ -z "$dlls" ]]; then
        echo "build-selfhost-win64: ERROR: could not read DLL imports from $exe" >&2
        exit 1
    fi
    while IFS= read -r d; do
        local dl
        dl="$(echo "$d" | tr '[:upper:]' '[:lower:]')"
        case "$dl" in
            kernel32.dll|ws2_32.dll|advapi32.dll) ;;
            *)
                echo "build-selfhost-win64: ERROR: forbidden DLL import '$d' in $exe" >&2
                echo "$dlls" >&2
                exit 1
                ;;
        esac
    done <<< "$dlls"
    echo "  OK DLL imports ($exe): $(echo "$dlls" | tr '\n' ' ')"
}

if [[ "$REBUILD_RT" == "1" || ! -f "$PURE_WIN" ]]; then
    echo "=== [0/3] Build pure-HolyPHP Win64 runtime -> $PURE_WIN ==="
    HPHP="$STAGE2" bash "$ROOT/scripts/build-pure-runtime.sh" --win64
else
    echo "=== [0/3] Pure Win64 runtime already present ($PURE_WIN) ==="
fi

TMP="$(mktemp -d /tmp/hphp_win_selfhost.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

# Strict zero-GCC, zero-as PATH containing only POSIX essentials + mingw ld
CLEAN="$TMP/bin"
mkdir -p "$CLEAN"
for tool in sh bash cat cp mv rm mkdir rmdir chmod ln dirname basename realpath uname env printf echo grep sed awk tr wc head tail cut sort uniq touch stat mktemp find ls which id; do
    if p="$(command -v "$tool" 2>/dev/null)"; then
        ln -sf "$p" "$CLEAN/$tool"
    fi
done
ln -sf /usr/bin/x86_64-w64-mingw32-ld "$CLEAN/x86_64-w64-mingw32-ld"

if PATH="$CLEAN" command -v gcc >/dev/null 2>&1 || \
   PATH="$CLEAN" command -v as >/dev/null 2>&1 || \
   PATH="$CLEAN" command -v x86_64-w64-mingw32-gcc >/dev/null 2>&1; then
    echo "build-selfhost-win64: ERROR: CLEAN PATH leaked gcc/as" >&2
    exit 1
fi

echo "=== [1/3] Cross-compile src/hphp/main.hphp -> build/hphp.exe (pure-rt zero-C11/zero-msvcrt, HPHP_OPT=$HPHP_OPT) ==="
t0=$(date +%s%3N)
PATH="$CLEAN" HPHP_NO_CACHE=1 HPHP_OPT="$HPHP_OPT" HPHP_WIN64_PURE_RT_OBJ="$PURE_WIN" \
    "$STAGE2" build "src/hphp/main.hphp" --target=windows -o "$OUT_EXE"
t1=$(date +%s%3N)
ms1=$((t1 - t0))
sz1=$(stat -c%s "$OUT_EXE")
sha1=$(sha256sum "$OUT_EXE" | awk '{print $1}')
file "$OUT_EXE" | grep -q "PE32+ executable.*x86-64.*MS Windows" || {
    echo "build-selfhost-win64: ERROR: $OUT_EXE is not a PE32+ x86-64 executable" >&2
    exit 1
}
check_win64_imports "$OUT_EXE"
printf "  OK build/hphp.exe (%d bytes, %d ms, sha256=%s)\n" "$sz1" "$ms1" "$sha1"

echo "=== [2/3] Attach HPHPRT01 Win64 standalone bundle -> build/hphp-standalone.exe ==="
EMBED_ARGS=("$OUT_EXE" --pure-rt-obj "$PURE_WIN" --out "$STANDALONE_EXE")
if [[ -d "$RT_WIN" && -f "$RT_WIN/libhphp_std.a" ]]; then
    EMBED_ARGS+=(--rt-dir "$RT_WIN")
else
    EMBED_ARGS+=(--pure-only)
fi
python3 "$ROOT/scripts/embed-bundle.py" "${EMBED_ARGS[@]}"
python3 "$ROOT/scripts/embed-bundle.py" "$STANDALONE_EXE" --check

echo "=== [3/3] Win-on-Win self-compile under Wine: build/hphp.exe -> build/hphp-win-stage2.exe ==="
t2=$(date +%s%3N)
WINEDEBUG=-all HPHP_NO_CACHE=1 HPHP_OPT="$HPHP_OPT" HPHP_WORK_DIR="$TMP/work" \
    HPHP_WIN64_PURE_RT_OBJ="$PURE_WIN" \
    HPHP_WIN_LD=/usr/bin/x86_64-w64-mingw32-ld \
    "$WINE_BIN" "$OUT_EXE" build "src/hphp/main.hphp" --target=windows -o "$WIN_STAGE2_EXE"
t3=$(date +%s%3N)
ms2=$((t3 - t2))
sz2=$(stat -c%s "$WIN_STAGE2_EXE")
sha2=$(sha256sum "$WIN_STAGE2_EXE" | awk '{print $1}')
file "$WIN_STAGE2_EXE" | grep -q "PE32+ executable.*x86-64.*MS Windows" || {
    echo "build-selfhost-win64: ERROR: $WIN_STAGE2_EXE is not a PE32+ x86-64 executable" >&2
    exit 1
}
check_win64_imports "$WIN_STAGE2_EXE"
printf "  OK build/hphp-win-stage2.exe (%d bytes, %d ms, sha256=%s)\n" "$sz2" "$ms2" "$sha2"

echo ""
echo "=== Windows Self-Hosting Bootstrap Summary ==="
printf "  hphp.exe:             %10d bytes  %6d ms  sha256=%s\n" "$sz1" "$ms1" "$sha1"
printf "  hphp-win-stage2.exe:  %10d bytes  %6d ms  sha256=%s\n" "$sz2" "$ms2" "$sha2"
if [[ "$sha1" == "$sha2" ]]; then
    echo "PASS: Bit-for-bit Windows self-host fixed-point verified (zero-C11, zero-msvcrt, sha256(hphp.exe) == sha256(hphp-win-stage2.exe))"
else
    echo "DIFF: sha256(hphp.exe) != sha256(hphp-win-stage2.exe)" >&2
    exit 1
fi
