#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
. "$here/native-env.sh"
export SCHUR_IMU_MIDPOINT="${SCHUR_IMU_MIDPOINT:-1}"
export SCHUR_PIXEL_RESIDUAL="${SCHUR_PIXEL_RESIDUAL:-1}"
export SCHUR_REGISTER_STEREO_POINTS="${SCHUR_REGISTER_STEREO_POINTS:-1}"
for option in "$@"; do
  if [ "$option" = --help ]; then exec "$here/lib/ld-linux-aarch64.so.1" --library-path "$here/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" "$here/bin/tidesense_vio_depth" "$@"; fi
done
# LiveImu resolves 'auto' through the same helper as the standalone VIO mode.
export SCHUR_IMU_DEVICE="${SCHUR_IMU_DEVICE:-$("$here/bin/prepare-imu.sh")}"
exec "$here/lib/ld-linux-aarch64.so.1" --library-path "$here/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" "$here/bin/tidesense_vio_depth" --calibration "$here/calibration.yaml" --sensor-ini "$here/sensor_cfg.ini" --model "$here/us3net.cvimodel" --camera-helper "$here/bin/schurvins_camera" "$@"
