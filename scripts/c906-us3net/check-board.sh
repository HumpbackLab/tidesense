#!/bin/sh
# Run after loading cvirtos-reload-us3net.bin and stopping TPU users.
set -eu
if [ "$#" != 2 ]; then
    echo "usage: $0 MODEL.cvimodel NEW_OUTPUT_DIR" >&2
    exit 2
fi
model=$1
out=$2
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
mkdir "$out"
TIDESENSE_C906_US3NET=0 "$here/us3_bench" "$model" 30 "$out/a53.f32"
TIDESENSE_C906_US3NET=1 "$here/us3_bench" "$model" 30 "$out/c906.f32" 2>"$out/c906.log"
cat "$out/c906.log"
# 30 measured iterations plus a single warmup. Equal output alone is
# insufficient because a missing mailbox would select the reference code.
if ! grep -q 'US3Net C906 interp=155 grid=62 ' "$out/c906.log"; then
    echo 'Incomplete offload (expected 155 interpolations and 62 grid samples)' >&2
    exit 1
fi
ref=$(sha256sum < "$out/a53.f32")
candidate=$(sha256sum < "$out/c906.f32")
if [ -z "$ref" ] || [ "$ref" != "$candidate" ]; then
    echo 'Disparities differ, copy both files to the host and run compare.py' >&2
    exit 1
fi
echo 'US3Net C906 full-model parity PASS'
