#!/usr/bin/env bash
# make-appimage.sh — build HolyPHP-<version>-x86_64.AppImage.
#
#   bash packaging/linux/make-appimage.sh
#
# Requires: a Linux x86_64 machine (or WSL), internet access on first run
# (downloads appimagetool, cached in build/), and a standalone repo-root `hphp`
# binary — built automatically if missing (packaging/linux/build-linux.sh).
#
# What ships inside:
#   AppRun                       launcher + `install` wizard mode
#   usr/bin/hphp                 self-hosted standalone compiler (runtime + stdlib embedded)
#   hphp.desktop, hphp.png       desktop integration for AppImageLauncher
#
# No GCC is required when compiling programs — only binutils (ld) and libc6-dev.
set -euo pipefail
cd "$(dirname "$0")/../.."          # repo root

VERSION=2.0.0
ARCH=x86_64
APPDIR=packaging/linux/AppDir
OUT=packaging/linux/out/HolyPHP-$VERSION-$ARCH.AppImage
TOOL=build/appimagetool-$ARCH.AppImage

# Rebuild unless ./hphp is a standalone Linux build of exactly this version
# carrying a valid HPHPRT01 runtime + stdlib trailer.
if ! { [ -x ./hphp ] \
    && ./hphp --version 2>/dev/null | grep -qF "$VERSION" \
    && python3 scripts/embed-bundle.py --check ./hphp >/dev/null 2>&1; }; then
    bash packaging/linux/build-linux.sh
fi
./hphp --version 2>/dev/null | grep -qF "$VERSION" || { echo "error: Linux build failed or is not $VERSION"; exit 1; }
python3 scripts/embed-bundle.py --check ./hphp || { echo "error: ./hphp is missing a valid HPHPRT01 standalone bundle"; exit 1; }

# fetch appimagetool once
if [ ! -x "$TOOL" ]; then
    mkdir -p build
    echo "downloading appimagetool (one-time, cached)..."
    curl -fsSL -o "$TOOL" \
      "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-$ARCH.AppImage"
    chmod +x "$TOOL"
fi

# stage the AppDir
mkdir -p "$APPDIR/usr/bin"
cp hphp "$APPDIR/usr/bin/hphp"
chmod 755 "$APPDIR/AppRun" "$APPDIR/usr/bin/hphp"
# a Windows checkout may have CRLF line endings; appimagetool rejects them
sed -i 's/\r$//' "$APPDIR/hphp.desktop" "$APPDIR/AppRun"

# icon (any 256x256 png works; skip gracefully if absent)
if [ -f packaging/linux/hphp.png ]; then
    cp packaging/linux/hphp.png "$APPDIR/hphp.png"
    cp packaging/linux/hphp.png "$APPDIR/.DirIcon"
else
    echo "note: packaging/linux/hphp.png missing — AppImage will have no icon"
fi

mkdir -p "$(dirname "$OUT")"
# Extract the embedded type2 runtime from appimagetool (cached in build/) so
# appimagetool never needs a second network fetch to build offline.
RUNTIME="build/runtime-$ARCH"
if [ ! -f "$RUNTIME" ]; then
    python3 -c '
import struct, sys
data = open(sys.argv[1], "rb").read()
e_shoff = struct.unpack_from("<Q", data, 40)[0]
e_shentsize, e_shnum = struct.unpack_from("<HH", data, 58)
elf_end = e_shoff + e_shentsize * e_shnum
assert data[elf_end:elf_end+4] == b"hsqs", "unexpected appimagetool layout"
open(sys.argv[2], "wb").write(data[:elf_end])
' "$TOOL" "$RUNTIME"
fi
# --appimage-extract-and-run so the tool works even on distros without FUSE
APPIMAGE_EXTRACT_AND_RUN=1 "$TOOL" --no-appstream --runtime-file "$RUNTIME" "$APPDIR" "$OUT"

echo ""
echo "built: $OUT"
echo ""
echo "use it two ways:"
echo "  zero-install:   chmod +x $(basename "$OUT") && ./$(basename "$OUT") run hello.hphp"
echo "  install wizard: ./$(basename "$OUT") install      # adds to PATH, checks ld/libc6-dev"
echo "  undo:           ./$(basename "$OUT") uninstall"
