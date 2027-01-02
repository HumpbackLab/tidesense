#!/usr/bin/env bash
# Apply the two US3Net hooks to private translation units only. Unsupported
# SDK revisions must fail explicitly instead of silently selecting A53.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
common=$here/../../cviruntime/src/common/cpu_function
out=${1:?specify build directory}
mkdir -p "$out"
tmp=$(mktemp -d "$out/us3-hooks.XXXXXX")
trap 'rm -r "$tmp"' EXIT
cp "$common"/{grid_sampler,interpolation}.cpp "$tmp/"
if ! grep -q 'offload_bilinear(' "$tmp/interpolation.cpp"; then
    patch -s -f -F0 -p4 -d "$tmp" -i "$here/cpu-hooks.patch"
fi
for src in grid_sampler.cpp interpolation.cpp; do
    if ! grep -q 'offload_bilinear(' "$tmp/$src"; then
        echo "Incompatible cviruntime CPU function: $src" >&2
        exit 1
    fi
    if ! cmp -s "$tmp/$src" "$out/$src"; then
        mv "$tmp/$src" "$out/$src"
    fi
done
