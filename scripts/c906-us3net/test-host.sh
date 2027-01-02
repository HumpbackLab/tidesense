#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
if (( $# > 1 )) || [[ $# == 1 && $1 != --qemu ]]; then
    echo "usage: $0 [--qemu]" >&2
    exit 2
fi
sdk=$(cd "$(dirname "$0")/../.." && pwd)
out=${US3_TEST_OUT:-"$sdk/install/c906-us3net-tests"}
mkdir -p "$out"
flags=(-std=c++14 -Wall -Wextra -Werror -O2)
checks=(-fsanitize=address,undefined -fno-sanitize-recover=all -no-pie)
"${CXX:-g++}" "${flags[@]}" "${checks[@]}" -isystem "$sdk/cvi_mpi/include" \
    -isystem "$sdk/osdrv/interdrv/rtos_cmdqu" -isystem "$sdk/cviruntime/include" \
    "$sdk/scripts/c906-us3net"/{test_host,host}.cpp \
    -Wl,--wrap=ioctl,--wrap=flock,--wrap=close,--wrap=open -o "$out/test-session"
"$out/test-session"
src="$sdk/scripts/vio-depth/test_us3net_io.cpp"
"${CXX:-g++}" "${flags[@]}" "${checks[@]}" "$src" -o "$out/test-io"
"$out/test-io"
if [[ ${1:-} == --qemu ]]; then
    tool=$sdk/host-tools/gcc/arm-gnu-toolchain-11.3.rel1-x86_64-aarch64-none-linux-gnu/bin
    "$tool/aarch64-none-linux-gnu-g++" "${flags[@]}" -mcpu=cortex-a53 -static "$src" -o "$out/test-io-a53"
    qemu-aarch64 "$out/test-io-a53"
fi
