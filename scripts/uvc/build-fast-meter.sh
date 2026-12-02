#!/usr/bin/env bash
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
sdk=${1:-$(cd "$src/../.." && pwd)}
out=${2:-$sdk/install/soc_sg2002_tidesense_arm64_sd/tidesense-uvc/bin/tidesense_phase_meter}
cc=${CROSS_COMPILE:-$sdk/host-tools/gcc/gcc-linaro-6.3.1-2017.05-x86_64_aarch64-linux-gnu/bin/aarch64-linux-gnu-}gcc
mkdir -p "$(dirname "$out")"
"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror \
 -I "$sdk/cvi_mpi/include" -I "$sdk/cvi_mpi/modules/isp/include/cv181x" \
 -I "$sdk/cvi_mpi/sample/common" -I "$sdk/cvi_mpi/component/isp/sensor/cv182x/ov_ov9281" \
 -I "$sdk/cvi_mpi/component/isp/common" -I "$sdk/cvi_mpi/3rdparty/inih" \
 -I "$sdk/linux_5.10/build/sg2002_tidesense_arm64_sd/usr/include" \
 "$src/fast_meter.c" -o "$out" \
 -Wl,--wrap=CVI_VI_SetDevAttr -Wl,--wrap=CVI_MIPI_SetMipiAttr -Wl,--wrap=CVI_VI_SetChnAttr \
 -Wl,--wrap=CVI_ISP_SensorRegCallBack -Wl,--wrap=SAMPLE_COMM_BIN_ReadParaFrombin \
 -Wl,-Bstatic -Wl,--start-group -L "$sdk/cvi_mpi/lib" -L "$sdk/cvi_mpi/lib/3rd" \
 -lsample -lsys -lvi -lvo -lvpss -lrgn -lgdc -lvenc -lcvi_bin -lcvi_bin_isp \
 -lisp -lisp_algo -lae -laf -lawb -lsns_full -lini \
 -Wl,--end-group -Wl,-Bdynamic -lpthread -lm -ldl -latomic -lrt
