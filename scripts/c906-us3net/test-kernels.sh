#!/usr/bin/env bash
# Run without a board. --qemu also checks the SDK RV64 and A53 toolchains.
set -euo pipefail
if (( $# > 1 )) || [[ $# == 1 && $1 != --qemu ]]; then
    echo "usage: $0 [--qemu]" >&2
    exit 2
fi
repo=$(cd "$(dirname "$0")/../.." && pwd)
out=${US3_TEST_OUT:-"$repo/install/c906-us3net-tests"}
mkdir -p "$out"
src="$repo/scripts/c906-us3net/test_kernels.c"
flags=(-std=gnu11 -Wall -Wextra -Werror -O2 -ffp-contract=off)
"${CC:-cc}" "${flags[@]}" -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie \
    "$src" -lm -o "$out/test-host"
"$out/test-host"
if [[ ${1:-} == --qemu ]]; then
    gcc="$repo/host-tools/gcc"
    "$gcc/riscv64-linux-x86_64/bin/riscv64-unknown-linux-gnu-gcc" "${flags[@]}" \
        -march=rv64imafdc -mabi=lp64d -static "$src" -lm -o "$out/test-rv64"
    qemu-riscv64 "$out/test-rv64"
    "$gcc/arm-gnu-toolchain-11.3.rel1-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-gcc" \
        "${flags[@]}" -mcpu=cortex-a53 -static "$src" -lm -o "$out/test-a53"
    qemu-aarch64 "$out/test-a53"
fi
