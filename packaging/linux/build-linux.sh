#!/usr/bin/env bash
# build-linux.sh — build the standalone self-hosted `hphp` compiler on Linux.
# Zero C11, zero GCC, zero GNU as, zero external ld.
set -euo pipefail
cd "$(dirname "$0")/../.."

STAGE0=""
if [ -x "./hphp" ]; then
    STAGE0="./hphp"
elif [ -x "build/hphp-stage3" ]; then
    STAGE0="build/hphp-stage3"
else
    echo "build-linux: missing seed compiler (./hphp or build/hphp-stage3)." >&2
    echo "  Download a prebuilt HolyPHP binary from GitHub Releases to bootstrap." >&2
    exit 1
fi

bash scripts/build-selfhost.sh --rebuild-runtime --stage0 "$STAGE0" --install
