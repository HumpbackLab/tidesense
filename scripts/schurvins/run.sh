#!/bin/sh
set -eu
app_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
export SCHUR_DEPTH_MODEL="${SCHUR_DEPTH_MODEL:-$app_dir/us3net.cvimodel}"
# Only an explicit firmware switch opts this boot into C906 CPU operators.
if [ -e /run/tidesense-c906-us3net.ready ]; then
  export TIDESENSE_C906_US3NET="${TIDESENSE_C906_US3NET:-1}"
  if [ "$TIDESENSE_C906_US3NET" = 1 ]; then export SCHUR_DEPTH_HZ="${SCHUR_DEPTH_HZ:-20}"; fi
fi
# Retained estimator fixes; explicit environment overrides remain available.
export SCHUR_IMU_MIDPOINT="${SCHUR_IMU_MIDPOINT:-1}"
export SCHUR_PIXEL_RESIDUAL="${SCHUR_PIXEL_RESIDUAL:-1}"
export SCHUR_REGISTER_STEREO_POINTS="${SCHUR_REGISTER_STEREO_POINTS:-1}"
case "${1:-}" in
  --vio) imu_device=${3:-} ;;
  --vio-smoke) imu_device=${2:-} ;;
  --imu-test) imu_device=${2:-} ;;
  *) imu_device= ;;
esac
if [ "$imu_device" = auto ]; then
  SCHUR_IMU_DEVICE=$("$app_dir/bin/prepare-imu.sh")
  export SCHUR_IMU_DEVICE
fi
if [ "${1:-}" = --imu-test ]; then
  shift
  exec "$app_dir/bin/schurvins_imu_test" "$@"
fi
if [ -x "$app_dir/lib/ld-linux-aarch64.so.1" ]; then
  exec "$app_dir/lib/ld-linux-aarch64.so.1" --library-path "$app_dir/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" "$app_dir/bin/schurvins_stereo" "$@"
fi
exec "$app_dir/bin/schurvins_stereo" "$@"
