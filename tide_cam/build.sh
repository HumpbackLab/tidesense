#!/usr/bin/env bash
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
sdk=$(cd "$here/.." && pwd)
default_backend=SG2002
if [[ -f "$sdk/boards/tidesense_nano/preview/camera.c" ]]; then
 default_backend=CV610
fi
backend=${TIDE_CAM_BACKEND:-$default_backend}
case "$backend" in
 CV610)
  cv610_sdk=${TIDE_CAM_SDK_ROOT:-${CV610_SDK_DIR:-$sdk}}
  if [[ ! -f "$cv610_sdk/boards/tidesense_nano/preview/camera.c" ]]; then
   echo 'Set TIDE_CAM_SDK_ROOT or CV610_SDK_DIR to the Hi3516CV610 SDK checkout' >&2
   exit 1
  fi
  build=${TIDE_CAM_BUILD_DIR:-"$cv610_sdk/output/tidesense_nano/tide_cam-build"}
  prefix=${TIDE_CAM_INSTALL_DIR:-"$cv610_sdk/output/tidesense_nano/tide_cam/usr"}
  toolchain=${TIDE_CAM_TOOLCHAIN:-"$here/cmake/cv610-musl.cmake"}
  cmake -S "$here" -B "$build" -DCMAKE_TOOLCHAIN_FILE="$toolchain" \
   -DTIDE_CAM_BACKEND=CV610 -DTIDE_CAM_SDK_ROOT="$cv610_sdk" \
   -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix"
  cmake --build "$build" -j"${JOBS:-4}"
  cmake --install "$build"
  exit
  ;;
 SG2002) ;;
 *) echo 'TIDE_CAM_BACKEND must be SG2002 or CV610' >&2; exit 2 ;;
esac
isp_patch="$here/patches/sg2002-isp-mono.patch"
if patch --dry-run -R -p1 -d "$sdk" <"$isp_patch" >/dev/null 2>&1; then
 : # Already applied.
elif patch --dry-run -p1 -d "$sdk" <"$isp_patch" >/dev/null 2>&1; then
 patch -p1 -d "$sdk" <"$isp_patch"
else
 echo 'Cannot apply SG2002 ISP patch to this SDK tree' >&2
 exit 1
fi
# SDK archive generation uses the repository's supported board configuration.
(
 set +u # SDK envsetup references optional, unset environment variables.
 cd "$sdk"
 source build/envsetup_soc.sh >/dev/null
 defconfig sg2002_tidesense_arm64_sd >/dev/null
 make -C cvi_mpi/modules/isp/cv181x/isp
 make -C cvi_mpi component
 make -C cvi_mpi/sample/common
)
build=${TIDE_CAM_BUILD_DIR:-"$sdk/install/tide_cam-build"}
prefix=${TIDE_CAM_INSTALL_DIR:-"$sdk/install/tide_cam"}
toolchain=${TIDE_CAM_TOOLCHAIN:-"$here/cmake/sg2002-gcc6.cmake"}
cmake -S "$here" -B "$build" -DCMAKE_TOOLCHAIN_FILE="$toolchain" \
 -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix"
cmake --build "$build" -j"${JOBS:-4}"
cmake --install "$build"
