#!/usr/bin/env bash
# build-linux.sh — build the standalone self-hosted `hphp` compiler on Linux.
#
#   bash packaging/linux/build-linux.sh
#
# On Linux x86_64, builds the 3-stage bit-for-bit verified self-hosted native
# compiler via scripts/build-selfhost.sh (with runtime static archives and
# standard library embedded in the single ELF binary via HPHPRT01 trailer).
# Falls back to scripts/build.sh (C bootstrap) on non-x86_64 hosts or to
# bootstrap Stage 0 when no prebuilt compiler exists yet.
#
# Output: ./hphp at the repo root (used by make-deb.sh / make-appimage.sh).
set -euo pipefail
cd "$(dirname "$0")/../.."          # repo root

ARCH="$(uname -m)"
if [ "$ARCH" = "x86_64" ] && [ -x "scripts/build-selfhost.sh" ] || [ -f "scripts/build-selfhost.sh" ]; then
    if [ "$ARCH" = "x86_64" ]; then
        STAGE0=""
        if [ -x "./hphp" ]; then
            STAGE0="./hphp"
        elif [ -x "build/hphp-stage2" ]; then
            STAGE0="build/hphp-stage2"
        elif [ -x "build/hphp-stage0-c" ]; then
            STAGE0="build/hphp-stage0-c"
        else
            echo "build-linux: bootstrapping Stage 0 C compiler via scripts/build.sh..."
            bash scripts/build.sh
            STAGE0="./hphp"
        fi
        bash scripts/build-selfhost.sh --rebuild-runtime --stage0 "$STAGE0" --install
        exit 0
    fi
fi

bash scripts/build.sh
