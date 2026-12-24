#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
compiler="${HPHP:-$root/build/hphp-native-v3}"
out_dir="$root/build/runtime-pure"
out_obj="$out_dir/hphp_rt_pure.o"

mkdir -p "$out_dir"
"$compiler" emit --freestanding --emit=obj "$root/src/runtime/hp_rt.hphp" -o "$out_obj"

undef="$(nm -u "$out_obj")"
if [ -n "$undef" ]; then
    echo "build-pure-runtime: unexpected undefined symbols in $out_obj:" >&2
    echo "$undef" >&2
    exit 1
fi

sz="$(wc -c < "$out_obj")"
echo "build-pure-runtime: ok ($out_obj, ${sz} bytes, 0 undefined symbols)"
