#!/bin/sh
# Acquire a timed 400p210 lamp survey on the board and restore its UVC profile.
set -eu
PATH=/sbin:/usr/sbin:/bin:/usr/bin${PATH:+:$PATH}
export PATH
fail() { echo "$*" >&2; exit 1; }
base=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
out=$1
frames=${2:-850}
registration=${3:-}
registration_mode=${4:-400p50}
meter=${5:-}
case "$meter" in ''|--meter|--meter-wide) ;; *) fail 'Invalid survey mode' ;; esac
case "$registration_mode" in 400p50) ;; *) fail 'Registration mode must be 400p50' ;; esac
if [ -n "$registration" ]; then
 case "$registration" in /mnt/data/*) ;; *) fail 'Registration output must be under /mnt/data' ;; esac
 [ "$registration" != "$out" ] && [ ! -e "$registration" ] || fail 'Registration output already exists'
fi
case "$out" in /mnt/data/*) ;; *) fail 'Use an absolute output path under /mnt/data' ;; esac
[ ! -e "$out" ] || fail "Output already exists: $out"
state=/run/tidesense-uvc
switch=/run/tidesense-uvc-switch.lock
vi=/sys/module/cv181x_vi
module=/mnt/system/ko/cv181x_vi.ko
[ -f "$module" ] && [ -f "$vi/parameters/tidesense_fe_only" ] || fail 'RAW8 VI support missing'
profile=
sync=0
front_changed=0
resume=0

wait_stopped() {
 tries=0
 while [ -d "$state" ] || [ -d "$switch" ]; do
  tries=$((tries + 1))
  [ "$tries" -lt 32 ] || return 1
  sleep 1
 done
}

restore_vi() {
 if [ "$front_changed" -eq 1 ]; then
  if [ -d "$vi" ]; then rmmod cv181x_vi || return 1; fi
  insmod "$module" || return 1
  front_changed=0
 fi
}

finish() {
 result=$?
 trap - EXIT
 set +e
 restore_vi || result=1
 if [ "$resume" -eq 1 ]; then
  TIDESENSE_UVC_SENSOR_SYNC="$sync" "$base/run.sh" start "$profile" || result=1
 fi
 printf '%s\n' "$result" > "$out.status"
 exit "$result"
}

if [ -n "$meter" ]; then
 [ -d "$switch" ] && [ ! -d "$state" ] && [ -n "$registration" ] || fail 'Metering requires an idle camera and the switch lock'
else
 [ ! -d "$switch" ] || fail 'USB switching is already active'
fi
if [ -d "$state" ]; then
 [ -f "$state/ready" ] || fail 'Wait for the UVC capture to finish starting'
 profile=$(cat "$state/mode")
 sync=$(cat "$state/sensor_sync" 2>/dev/null || echo 0)
fi
trap finish EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
if [ -n "$profile" ]; then
 "$base/run.sh" stop
 resume=1
 wait_stopped || fail 'UVC did not stop'
fi
if [ "$(cat "$vi/parameters/tidesense_fe_only")" != Y ]; then
 [ "$(cat "$vi/refcnt")" = 0 ] || fail 'VI is in use by another camera application'
 rmmod cv181x_vi
 front_changed=1
 insmod "$module" tidesense_fe_only=1
fi
if [ -n "$meter" ]; then
 if [ "$meter" = --meter ] && [ -x "$base/bin/tidesense_phase_meter" ]; then
  # Only the left sensor streams. Measure at ~990 Hz in a 640x32 RAW8 strip;
  # the following final-mode capture calibrates the absolute exposure phase.
  "$base/bin/tidesense_phase_meter" "$out" 3400
 else
  "$base/bin/tidesense_uvc" --mode 400p210 --master right --ini "$base/sensor_cfg.ini" \
   --capture /dev/null --frames "$frames" --phase-meter "$out"
 fi
 restore_vi || fail 'Cannot return VI to ISP mode'
 "$base/bin/tidesense_uvc" --mode "$registration_mode" --master right --ini "$base/sensor_cfg.ini" \
  --capture /dev/null --frames 320 --phase-meter "$registration"
else
 "$base/bin/tidesense_uvc" --mode 400p210 --master right --ini "$base/sensor_cfg.ini" \
  --capture "$out" --frames "$frames" --exposure-us 500
 if [ -n "$registration" ]; then
  restore_vi || fail 'Cannot return VI to ISP mode'
  "$base/run.sh" capture "$registration" 320 "$registration_mode"
 fi
fi
