#!/bin/sh
# Opt in for this boot. Do not replace the boot image or detach Linux TPU.
set -eu
export PATH=/sbin:/usr/sbin:/bin:/usr/bin
cd "$(dirname "$0")"
case "${1:-}" in
    enable) firmware=cvirtos-reload-us3net.bin ;;
    restore) firmware=cvirtos-reload-base.bin ;;
    *) echo "Usage: $0 enable|restore" >&2; exit 2 ;;
esac
fail() { echo "$*" >&2; exit 1; }
[ -s "$firmware" ] && [ -s cvirtos-reload-base.bin ] || fail 'Both US3Net and base firmware are required'
# Use the same lock as tide_cam and reject legacy firmware sessions.
exec 9>/run/tidesense-camera.lock
flock -n 9 || fail 'Stop VIO, preview and camera capture first'
[ ! -d /run/c906-depth.lock ] && [ -d /sys/module/cv181x_tpu ] || fail 'Linux TPU driver must be active'
[ -e /dev/c906-loader ] || insmod ./c906_loader.ko
check() {
    state=$(./c906-reload status)
    echo "$state"
    case "$state" in *"echo=0 "*"reload=1") ;; *) fail 'C906 online reload unavailable' ;; esac
}
check
marker=/run/tidesense-c906-us3net.ready
rm -f "$marker"
./c906-reload load "./$firmware"
check
if [ "$1" = enable ]; then
    : >"$marker"
fi
