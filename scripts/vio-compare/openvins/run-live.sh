#!/bin/sh
set -eu
app=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
run_openvins() {
  if [ -f "$app/native-env.sh" ]; then
    . "$app/native-env.sh"
    export OPENVINS_CAMERA_HELPER="${OPENVINS_CAMERA_HELPER:-$app/bin/schurvins_camera}"
    exec "$app/lib/ld-linux-aarch64.so.1" --library-path "$app/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" "$app/bin/openvins_live" "$@"
  fi
  exec "$app/bin/openvins_live" "$@"
}
if [ "${1:-}" = --help ]; then run_openvins --help; fi
if [ "$#" -lt 4 ] || [ "$#" -gt 5 ]; then
  echo 'Usage: run-live.sh CONFIG.yaml SENSOR.ini auto|/dev/iio:deviceN POSES.csv [FRAMES]' >&2
  exit 2
fi
if [ "$3" = auto ]; then
  SCHUR_IMU_DEVICE=$("$app/bin/prepare-imu.sh")
  export SCHUR_IMU_DEVICE
fi
export OPENVINS_EKF_MA_MODE=original
run_openvins "$@"
