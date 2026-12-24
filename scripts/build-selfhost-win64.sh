#!/usr/bin/env bash
# build-selfhost-win64.sh — Cross-bootstrap the native self-hosted Windows
# compiler (build/hphp.exe), attach its standalone HPHPRT01 PE32+ bundle
# (build/hphp-standalone.exe), and verify Windows-on-Windows self-compilation
# (build/hphp-win-stage2.exe) under Wine.
set -euo pipefail
cd "$(dirname "$0")/.."

ROOT="$(pwd)"
STAGE2="$ROOT/build/hphp-stage2"
RT_WIN="$ROOT/build/runtime-lib-win64"
OUT_EXE="$ROOT/build/hphp.exe"
STANDALONE_EXE="$ROOT/build/hphp-standalone.exe"
WIN_STAGE2_EXE="$ROOT/build/hphp-win-stage2.exe"
HPHP_OPT="${HPHP_OPT:--O1}"
WINE_BIN="${WINE_BIN:-wine}"

if [[ ! -x "$STAGE2" ]]; then
    echo "build-selfhost-win64: missing $STAGE2 (run scripts/build-selfhost.sh first)" >&2
    exit 1
fi
for a in libhphp_rt_mt.a libhphp_rt_st.a libhphp_sqlite.a libhphp_std.a libhphp_uring.a; do
    if [[ ! -f "$RT_WIN/$a" ]]; then
        echo "build-selfhost-win64: missing $RT_WIN/$a (run scripts/build-runtime-win64.sh first)" >&2
        exit 1
    fi
done

if [[ ! -x /usr/bin/x86_64-w64-mingw32-ld ]]; then
    echo "build-selfhost-win64: missing /usr/bin/x86_64-w64-mingw32-ld" >&2
    exit 1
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

echo "=== [1/3] Cross-compile src/hphp/main.hphp -> build/hphp.exe (strict zero-GCC PATH, HPHP_OPT=$HPHP_OPT) ==="
t0=$(date +%s%3N)
PATH="$CLEAN" HPHP_NO_CACHE=1 HPHP_OPT="$HPHP_OPT" HPHP_WIN64_RT_DIR="$RT_WIN" \
    "$STAGE2" build "src/hphp/main.hphp" --target=windows -o "$OUT_EXE"
t1=$(date +%s%3N)
ms1=$((t1 - t0))
sz1=$(stat -c%s "$OUT_EXE")
sha1=$(sha256sum "$OUT_EXE" | awk '{print $1}')
file "$OUT_EXE" | grep -q "PE32+ executable.*x86-64.*MS Windows" || {
    echo "build-selfhost-win64: ERROR: $OUT_EXE is not a PE32+ x86-64 executable" >&2
    exit 1
}
printf "  OK build/hphp.exe (%d bytes, %d ms, sha256=%s)\n" "$sz1" "$ms1" "$sha1"

echo "=== [2/3] Attach HPHPRT01 Win64 standalone bundle -> build/hphp-standalone.exe ==="
python3 "$ROOT/scripts/embed-bundle.py" "$OUT_EXE" --rt-dir "$RT_WIN" --out "$STANDALONE_EXE"
python3 "$ROOT/scripts/embed-bundle.py" "$STANDALONE_EXE" --check

echo "=== [3/3] Win-on-Win self-compile under Wine: build/hphp.exe -> build/hphp-win-stage2.exe ==="
t2=$(date +%s%3N)
WINEDEBUG=-all HPHP_NO_CACHE=1 HPHP_OPT="$HPHP_OPT" HPHP_WORK_DIR="$TMP/work" \
    HPHP_WIN64_RT_DIR="$RT_WIN" \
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
printf "  OK build/hphp-win-stage2.exe (%d bytes, %d ms, sha256=%s)\n" "$sz2" "$ms2" "$sha2"

echo ""
echo "=== Windows Self-Hosting Bootstrap Summary ==="
printf "  hphp.exe:             %10d bytes  %6d ms  sha256=%s\n" "$sz1" "$ms1" "$sha1"
printf "  hphp-win-stage2.exe:  %10d bytes  %6d ms  sha256=%s\n" "$sz2" "$ms2" "$sha2"
if [[ "$sha1" == "$sha2" ]]; then
    echo "PASS: Bit-for-bit Windows self-host fixed-point verified (sha256(hphp.exe) == sha256(hphp-win-stage2.exe))"
else
    echo "DIFF: sha256(hphp.exe) != sha256(hphp-win-stage2.exe)" >&2
    exit 1
fi
