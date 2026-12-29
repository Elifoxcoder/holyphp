#!/usr/bin/env bash
# make-deb.sh — build holyphp_<version>_amd64.deb.
#
#   bash packaging/linux/make-deb.sh
#
# Requires: a Linux machine (or WSL) with dpkg-deb, and a standalone repo-root
# `hphp` binary — built automatically if missing or outdated via
# packaging/linux/build-linux.sh (self-hosted zero-GCC native x86-64 compiler
# with embedded HPHPRT01 runtime + stdlib bundle).
#
# What the package installs:
#   /usr/bin/hphp                               the standalone compiler
#   /usr/lib/holyphp/common-install-wizard.sh   helper for postinst
#   /usr/share/doc/holyphp/README
#   /usr/share/man/man1/hphp.1.gz               manpage
#
# Zero external dependencies are required at install or compile time (no GCC,
# no binutils/ld, no libc6-dev) — pure self-hosted ELF64 linker & runtime.
set -euo pipefail
cd "$(dirname "$0")/../.."          # repo root

VERSION=3.0.1
STAGE=build/holyphp-deb-stage
OUT=packaging/linux/out/holyphp_${VERSION}_amd64.deb

# Rebuild unless ./hphp is a standalone Linux build of exactly this version
# carrying a valid HPHPRT01 runtime + stdlib trailer.
if ! { [ -x ./hphp ] \
    && ./hphp --version 2>/dev/null | grep -qF "$VERSION" \
    && python3 scripts/embed-bundle.py --check ./hphp >/dev/null 2>&1; }; then
    bash packaging/linux/build-linux.sh
fi
./hphp --version 2>/dev/null | grep -qF "$VERSION" || { echo "error: Linux build failed or is not $VERSION"; exit 1; }
python3 scripts/embed-bundle.py --check ./hphp || { echo "error: ./hphp is missing a valid HPHPRT01 standalone bundle"; exit 1; }
command -v dpkg-deb >/dev/null || { echo "error: dpkg-deb not found (need Debian/Ubuntu/WSL)"; exit 1; }

rm -rf "$STAGE"
mkdir -p "$STAGE/DEBIAN" \
         "$STAGE/usr/bin" \
         "$STAGE/usr/lib/holyphp" \
         "$STAGE/usr/share/doc/holyphp" \
         "$STAGE/usr/share/man/man1"

cp hphp "$STAGE/usr/bin/hphp"
cp packaging/linux/common-install-wizard.sh "$STAGE/usr/lib/holyphp/"
cp README.md "$STAGE/usr/share/doc/holyphp/README"
gzip -cn9 packaging/linux/hphp.1 > "$STAGE/usr/share/man/man1/hphp.1.gz"

# maintainer scripts (control, postinst, prerm)
cp packaging/linux/debian/DEBIAN/* "$STAGE/DEBIAN/"

# normalize permissions even under permissive umask (e.g. WSL / containers)
find "$STAGE" -type d -exec chmod 755 {} +
chmod 644 "$STAGE/DEBIAN/control" "$STAGE/usr/share/doc/holyphp/README" "$STAGE/usr/share/man/man1/hphp.1.gz"
chmod 755 "$STAGE/DEBIAN/postinst" "$STAGE/DEBIAN/prerm"
chmod 755 "$STAGE/usr/bin/hphp" "$STAGE/usr/lib/holyphp/common-install-wizard.sh"

# keep Installed-Size in control roughly honest
size_kb=$(du -sk "$STAGE/usr" | cut -f1)
sed -i "s/^Installed-Size: .*/Installed-Size: $size_kb/" "$STAGE/DEBIAN/control"

mkdir -p "$(dirname "$OUT")"
dpkg-deb --build --root-owner-group "$STAGE" "$OUT"

echo ""
echo "built: $OUT"
echo "install it with:   sudo apt install ./$(basename "$OUT")"
echo "  (zero external dependencies: no GCC, no binutils/ld, no libc6-dev)"
echo "then:              hphp run hello.hphp"
