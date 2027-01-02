#!/usr/bin/env bash
set -euo pipefail
sdk=$(cd "$(dirname "$0")/../.." && pwd)
app=$sdk/scripts/c906-us3net
out=${1:-"$sdk/install/c906-us3net"}
tool=$sdk/host-tools/gcc/arm-gnu-toolchain-11.3.rel1-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-
tpu=$sdk/install/soc_sg2002_tidesense_arm64_sd/tpu_64bit/cvitek_tpu_sdk
common=$sdk/cviruntime/src/common
mkdir -p "$out"
"$app/prepare-host.sh" "$out/ops"
"${tool}g++" -std=c++14 -mcpu=cortex-a53 -O3 -fno-strict-aliasing -static -DNDEBUG \
  -DCVI_CPU_OFFLOAD -I"$app" -I"$sdk/cviruntime/include" -I"$common" \
  -I"$sdk/cvi_mpi/include" -I"$sdk/osdrv/interdrv/rtos_cmdqu" \
  "$app"/{host,host_bench}.cpp "$out/ops"/{interpolation,grid_sampler}.cpp \
  -Wl,--gc-sections -Wl,--start-group "$tpu/lib"/{libcviruntime-static,libcvikernel-static,libz}.a \
  "$sdk/cvi_mpi/lib/libsys.a" -Wl,--end-group -pthread -ldl -lrt -lm -o "$out/us3_bench"
"${tool}strip" --strip-unneeded "$out/us3_bench"
echo "$out/us3_bench"
