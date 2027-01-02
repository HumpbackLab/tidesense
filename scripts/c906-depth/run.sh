#!/bin/sh
# Temporary ownership only. No FIP writes, camera service changes or reboot.
set -eu
here=$(CDPATH='' cd "$(dirname "$0")" && pwd)
v=${VIO_DEPTH_DIR:-$here}
cal=${DEPTH_CALIBRATION:-${VIO_DEPTH_DIR:+$v/calibration.yaml}}
cal=${cal:-/mnt/data/schurvins-gcc11-native-dds/schurvins.yaml}
action=${1:-help}
case "$action" in
  check|live) shift ;;
  *) echo "Usage: [C906_DEPTH_MATCHER=sgm|sad] $0 check | live [--no-ros] [--frames N] [--profile CSV]"; exit 2 ;;
esac
export C906_DEPTH_MATCHER="${C906_DEPTH_MATCHER:-sgm}"
case "$C906_DEPTH_MATCHER" in
  sgm|sad) ;;
  *) echo 'C906_DEPTH_MATCHER must be sad or sgm' >&2; exit 2 ;;
esac
[ ! -d /run/tidesense-uvc ] || { echo 'Stop UVC first' >&2; exit 1; }
[ -r "$cal" ] && [ -x "$v/bin/schurvins_camera" ] || { echo 'Missing camera helper or calibration' >&2; exit 1; }
[ -d /sys/module/cv181x_tpu ] && [ -r /mnt/system/ko/cv181x_tpu.ko ] || {
    echo 'Expected normal Linux TPU driver' >&2; exit 1;
}
lock=/run/c906-depth.lock
mkdir "$lock" || exit 1
loader=0 linux_detached=0 bridge=0 loaded=0 tmp=
restore() {
    rc=$?
    trap - EXIT
    trap '' HUP INT TERM
    if [ -n "$tmp" ]; then
        rm -f "$tmp"/pairs "$tmp"/plane.sad "$tmp"/real.sad "$tmp"/plane.sgm "$tmp"/real.sgm && rmdir "$tmp" || rc=1
    fi
    # Leave the lock in place if hardware recovery fails. Reboot in that case.
    if [ "$bridge" = 1 ]; then /sbin/rmmod c906_tpu_bridge || exit 1; fi
    if [ "$loaded" = 1 ]; then "$here/c906-reload" load "$here/cvirtos-reload-base.bin" || exit 1; fi
    if [ "$linux_detached" = 1 ]; then /sbin/insmod /mnt/system/ko/cv181x_tpu.ko || exit 1; fi
    if [ "$loader" = 1 ]; then /sbin/rmmod c906_loader || exit 1; fi
    rmdir "$lock"
    exit "$rc"
}
trap restore EXIT
trap 'exit 130' HUP INT TERM
if [ ! -e /dev/c906-loader ]; then
    /sbin/insmod "$here/c906_loader.ko"
    loader=1
fi
status=$("$here/c906-reload" status)
echo "$status"
case "$status" in *"echo=0 "*"reload=1") ;; *) echo 'C906 bootstrap required' >&2; exit 1 ;; esac
if [ "$action" = check ]; then
    tmp=$(mktemp -d /tmp/c906-depth.XXXXXX)
    "$here/c906_depth_test" capture "$v/bin/schurvins_camera" "$v/sensor_cfg.ini" "$tmp/pairs"
    for mode in sad sgm; do
        echo "reference $mode"
        C906_DEPTH_MATCHER=$mode "$here/c906_depth_test" reference "$here/plane.yaml" "$tmp/plane.$mode" 80
        C906_DEPTH_MATCHER=$mode "$here/c906_depth_test" reference "$cal" "$tmp/real.$mode" 12 "$tmp/pairs"
    done
fi
/sbin/rmmod cv181x_tpu
linux_detached=1
"$here/c906-reload" load "$here/cvirtos-reload-depth.bin"
loaded=1
/sbin/insmod "$here/c906_tpu_bridge.ko"
bridge=1
if [ "$action" = check ]; then
    for mode in sad sgm; do
        echo "compare $mode"
        C906_DEPTH_MATCHER=$mode "$here/c906_depth_test" compare "$here/plane.yaml" "$tmp/plane.$mode" 80
        C906_DEPTH_MATCHER=$mode "$here/c906_depth_test" compare "$cal" "$tmp/real.$mode" 12 "$tmp/pairs"
    done
else
    export SCHUR_IMU_MIDPOINT="${SCHUR_IMU_MIDPOINT:-1}"
    export SCHUR_PIXEL_RESIDUAL="${SCHUR_PIXEL_RESIDUAL:-1}"
    export SCHUR_REGISTER_STEREO_POINTS="${SCHUR_REGISTER_STEREO_POINTS:-1}"
    imu=${SCHUR_IMU_DEVICE:-$("$v/bin/prepare-imu.sh")}
    . "$here/native-env.sh"
    "$here/lib/ld-linux-aarch64.so.1" --library-path "$here/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
        "$here/tidesense_vio_depth" --calibration "$cal" --sensor-ini "$v/sensor_cfg.ini" \
        --camera-helper "$v/bin/schurvins_camera" --imu "$imu" "$@"
fi
