#!/usr/bin/env bash
# pack-official-libs.sh — pack all non-bundled official libraries into a
# registry store directory and remove any stale bundled-library entries.
#
# Community packages (e.g. webstream) in the target store are never touched.
#
# Usage:
#   bash scripts/pack-official-libs.sh [store_dir] [hphp_bin]
set -euo pipefail
cd "$(dirname "$0")/.."

STORE="${1:-registry/store}"
HPHP="${2:-./hphp}"
if [ ! -x "$HPHP" ] && [ -x "${HPHP}.exe" ]; then
  HPHP="${HPHP}.exe"
fi
[ -x "$HPHP" ] || { echo "pack-official-libs: compiler not found at $HPHP" >&2; exit 1; }

mkdir -p "$STORE"
STORE_ABS="$(cd "$STORE" && pwd)"

TMP_HOME="$(mktemp -d)"
trap 'rm -rf "$TMP_HOME"' EXIT

# Read bundled package names
declare -A BUNDLED=()
if [ -f packages/lib/bundled.txt ]; then
  while IFS= read -r bname || [ -n "$bname" ]; do
    bname="${bname//$'\r'/}"
    bname="${bname%%#*}"
    bname="${bname#"${bname%%[![:space:]]*}"}"
    bname="${bname%"${bname##*[![:space:]]}"}"
    [ -z "$bname" ] && continue
    BUNDLED["$bname"]=1
  done < packages/lib/bundled.txt
fi

# Remove stale bundled entries from the registry store
removed=0
for bname in "${!BUNDLED[@]}"; do
  shopt -s nullglob
  for f in "$STORE_ABS/$bname.hpx" "$STORE_ABS/$bname-"*.hpx "$STORE_ABS/$bname.json"; do
    rm -f "$f"
    removed=$((removed + 1))
  done
  shopt -u nullglob
done

# Pack every non-bundled official package
packed=0
for mf in packages/lib/*/hphp.json; do
  dir="$(dirname "$mf")"
  name="$(basename "$dir")"
  if [ -n "${BUNDLED[$name]:-}" ]; then
    continue
  fi
  rm -rf "$TMP_HOME/cache"
  HPHP_HOME="$TMP_HOME" "$HPHP" pkg pack --dir "$dir" >/dev/null
  # Find the generated .hpx (handles both $HPHP_HOME/cache and $HPHP_HOME/hphp/cache)
  hpx=""
  for cand in "$TMP_HOME"/cache/"$name"-*.hpx "$TMP_HOME"/hphp/cache/"$name"-*.hpx; do
    if [ -f "$cand" ]; then
      hpx="$cand"
      break
    fi
  done
  [ -n "$hpx" ] || { echo "pack-official-libs: failed to pack $name" >&2; exit 1; }
  base="$(basename "$hpx")"
  cp "$hpx" "$STORE_ABS/$base"
  cp "$hpx" "$STORE_ABS/$name.hpx"
  # Write official metadata JSON with tier="official"
  if command -v node >/dev/null 2>&1; then
    node -e '
      const fs = require("fs");
      const m = JSON.parse(fs.readFileSync(process.argv[1], "utf8"));
      const out = {
        name: process.argv[2],
        version: m.version || "1.0.0",
        description: m.description || "",
        author: m.author || "HolyPHP",
        entry: m.entry || (process.argv[2] + ".hphp"),
        tier: "official"
      };
      fs.writeFileSync(process.argv[3], JSON.stringify(out));
    ' "$mf" "$name" "$STORE_ABS/$name.json"
  elif command -v python3 >/dev/null 2>&1; then
    python3 -c '
import json, sys
with open(sys.argv[1], "r", encoding="utf-8") as f:
    m = json.load(f)
out = {
    "name": sys.argv[2],
    "version": m.get("version", "1.0.0"),
    "description": m.get("description", ""),
    "author": m.get("author", "HolyPHP"),
    "entry": m.get("entry") or (sys.argv[2] + ".hphp"),
    "tier": "official",
}
with open(sys.argv[3], "w", encoding="utf-8") as f:
    json.dump(out, f)
' "$mf" "$name" "$STORE_ABS/$name.json"
  else
    echo "pack-official-libs: need node or python3 to emit metadata JSON" >&2
    exit 1
  fi
  packed=$((packed + 1))
done

echo "pack-official-libs ok: $packed official package(s) packed, $removed bundled file(s) cleaned"
