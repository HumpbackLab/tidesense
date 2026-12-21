#!/bin/sh
# Add UVC to the existing SDK RNDIS gadget. Never replace the RNDIS function.
set -eu
# Dropbear non-login sessions omit /sbin; ifconfig and SDK devmem helpers live there.
PATH=/sbin:/usr/sbin:/bin:/usr/bin${PATH:+:$PATH}
export PATH
base=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
state=/run/tidesense-uvc
gadget=/tmp/usb/usb_gadget/cvitek
func=$gadget/functions/uvc.tidesense
config=$gadget/configs/c.1
log=$base/uvc.log
phase_result=/run/tidesense-uvc-phase.result
switch=/run/tidesense-uvc-switch.lock
vi_module=/mnt/system/ko/cv181x_vi.ko
vi_sysfs=/sys/module/cv181x_vi
fail() { echo "TideSense UVC: $*" >&2; exit 1; }
read_pid() {
 [ -f "$state/pid" ] || return 1
 pid=$(cat "$state/pid")
 case "$pid" in ''|*[!0-9]*) return 1 ;; esac
 [ -r "/proc/$pid/comm" ] && [ "$(cat "/proc/$pid/comm")" = tidesense_uvc ]
}
remove_uvc() {
 [ ! -L "$config/uvc.tidesense" ] || rm "$config/uvc.tidesense" || return 1
 if [ -d "$func" ]; then
  for p in streaming/class/fs/h streaming/class/hs/h streaming/class/ss/h \
           control/class/fs/h control/class/ss/h streaming/header/h/m; do
   [ ! -L "$func/$p" ] || rm "$func/$p" || return 1
  done
  [ ! -d "$func/streaming/mjpeg/m/400p" ] || rmdir "$func/streaming/mjpeg/m/400p" || return 1
  [ ! -d "$func/streaming/mjpeg/m" ] || rmdir "$func/streaming/mjpeg/m" || return 1
  [ ! -d "$func/streaming/header/h" ] || rmdir "$func/streaming/header/h" || return 1
  [ ! -d "$func/control/header/h" ] || rmdir "$func/control/header/h" || return 1
  rmdir "$func"
 fi
}
stop_producer() {
 if read_pid; then
  kill "$pid" || return 1
  stop_wait=0
  while kill -0 "$pid" 2>/dev/null; do
   stop_wait=$((stop_wait+1)); [ "$stop_wait" -lt 15 ] || return 1
   sleep 1
  done
 fi
 [ ! -d "$state" ] || rm -f "$state/pid" "$state/ready"
}
restore() {
 stop_producer || { echo "TideSense UVC: capture process did not stop; inspect $log" >&2; return 1; }
 [ ! -d /run/tidesense-pwm-fsin ] || "$base/fsin_pwm.sh" stop || return 1
 if [ -f "$state/switched" ]; then
  bound_udc=$(cat "$gadget/UDC") || return 1
  [ -z "$bound_udc" ] || echo '' > "$gadget/UDC" || return 1
 fi
 remove_uvc || return 1
 if [ -f "$state/switched" ]; then
  for p in idProduct bDeviceClass bDeviceSubClass bDeviceProtocol; do
   cat "$state/$p" > "$gadget/$p" || return 1
  done
  cat "$state/product" > "$gadget/strings/0x409/product" || return 1
  # Retain the inbox RNDIS6 match across both modes. Restoring the SDK's empty
  # sub-ID makes Windows discard the driver selected for the composite mode.
  echo 5162001 > "$gadget/functions/rndis.usb0/os_desc/interface.rndis/sub_compatible_id" || return 1
  cat "$state/UDC" > "$gadget/UDC" || return 1
  ifconfig usb0 192.168.123.99 netmask 255.255.255.0 up || return 1
 fi
 if [ -f "$state/restore_vi" ]; then
  [ ! -d "$vi_sysfs" ] || rmmod cv181x_vi || return 1
  insmod "$vi_module" || return 1
 fi
 rm -rf "$state"
}
start_producer() {
 producer_mode=$1; producer_sync=$2; producer_video=$3; producer_packet=$4
 shift 4
 phase_plan=
 case "$producer_mode" in
  400p50|400p50-ae|events50) phase_plan=${1:-} ;;
 esac
 set -- --mode "$producer_mode" --ini "$base/sensor_cfg.ini" --device "$producer_video" \
  --ready-file "$state/ready" --maxpacket "$producer_packet"
 if [ "$producer_sync" = 1 ]; then
  set -- "$@" --master right
 fi
 if [ -n "$phase_plan" ]; then set -- "$@" --phase-plan "$phase_plan"; fi
 wait_phase=0
 if [ "$producer_mode" = events50 ] && [ -n "$phase_plan" ]; then
  set -- "$@" --phase-ready-file "$state/phase-ready"
  wait_phase=1
 fi
 if [ "$producer_mode" = events210 ]; then
  set -- "$@" --quality "${EVENTS210_QUALITY:-30}" --exposure-us "${EVENTS210_EXPOSURE_US:-500}"
 fi
 case "$producer_mode" in
  480p180|400p210)
   export TIDESENSE_SOC_PWM=1 TIDESENSE_PWM_HELPER="$base/fsin_pwm.sh"
   ;;
  events210) unset TIDESENSE_SOC_PWM TIDESENSE_PWM_HELPER ;;
 esac
 nohup "$base/bin/tidesense_uvc" "$@" </dev/null >>"$log" 2>&1 &
 producer=$!
 echo "$producer" > "$state/pid"
 if [ -n "${TIDESENSE_UVC_PREPARED:-}" ]; then
  producer_wait=0
  while [ ! -f "$TIDESENSE_UVC_PREPARED" ]; do
   kill -0 "$producer" 2>/dev/null || return 1
   producer_wait=$((producer_wait+1)); [ "$producer_wait" -lt 15 ] || return 1
   sleep 1
  done
  return 0
 fi
 wait_producer
}
wait_producer() {
 producer_wait=0
 while [ ! -f "$state/ready" ] || { [ "$wait_phase" = 1 ] && [ ! -f "$state/phase-ready" ]; }; do
  kill -0 "$producer" 2>/dev/null || return 1
  producer_wait=$((producer_wait+1)); [ "$producer_wait" -lt 15 ] || return 1
  sleep 1
 done
}
check_events210() {
 [ -x "$base/bin/tidesense_uvc" ] || fail 'Incomplete events210 package'
 quality=${EVENTS210_QUALITY:-30}
 exposure=${EVENTS210_EXPOSURE_US:-500}
 case "$quality:$exposure" in *[!0-9:]*|*:*:*) fail 'Use numeric JPEG quality and exposure' ;; esac
 [ "$quality" -ge 1 ] && [ "$quality" -le 99 ] || fail 'JPEG quality must be 1..99'
 [ "$exposure" -ge 50 ] && [ "$exposure" -le 4500 ] || fail 'Exposure must be 50..4500 us'
}
start_impl() {
 mode=$1
 [ "$mode" != events210 ] || check_events210
 shift
 sensor_sync=${TIDESENSE_UVC_SENSOR_SYNC:-0}
 if [ "$mode" != 400p40 ]; then sensor_sync=1; fi
 mkdir "$state" || fail "already active or switching; use status/stop"
 # shellcheck disable=SC2154
 trap 'rc=$?; trap - EXIT; if [ "$rc" -ne 0 ]; then restore; fi; exit "$rc"' EXIT
 if [ ! -d "$gadget" ] || [ ! -d "$config/rndis.usb0" ]; then fail "expected SDK RNDIS gadget (rndis.usb0)"; fi
 for f in "$gadget"/functions/*; do
  [ "${f##*/}" = rndis.usb0 ] || fail "unexpected gadget function: $f"
 done
 [ -x "$base/bin/tidesense_uvc" ] || fail "missing capture binary"
 descriptor=$("$base/bin/tidesense_uvc" --describe "$mode") || fail "unknown mode: $mode"
 read -r width height interval usb_interval max_frame <<EOF
$descriptor
EOF
 printf '%s\n' "$mode" > "$state/mode"
 printf '%s\n' "$sensor_sync" > "$state/sensor_sync"
 case "$mode" in
  400p50|400p50-ae|events50) if [ "$#" -gt 0 ]; then : > "$state/phase_lock"; fi ;;
 esac
 fe_only=$(cat "$vi_sysfs/parameters/tidesense_fe_only" 2>/dev/null || :)
 maxpacket=3072
 [ "$mode" != events50 ] || maxpacket=2048
 case "$mode" in
  480p180|400p210|events210) maxpacket=1024 ;;
  *) [ "$fe_only" != Y ] || fail "load the VI driver with the ISP path enabled" ;;
 esac
 if [ ! -r /sys/module/dwc2/parameters/gadget_desc_dma ] ||
    [ "$(cat /sys/module/dwc2/parameters/gadget_desc_dma)" != N ]; then
  fail "load the matching dwc2.ko with gadget_desc_dma=0 before starting UVC"
 fi
 # Verify kernel capability before disconnecting the debug connection.
 capable=0
 for d in /sys/bus/iio/devices/iio:device*; do
  [ -f "$d/name" ] || continue
  [ "$(cat "$d/name")" = sc7u22 ] || continue
  [ -f "$d/in_accel_sampling_frequency_available" ] || continue
  [ "$sensor_sync" = 0 ] || [ -w "$d/events/in_count0_change_rising_en" ] || continue
  case " $(cat "$d/in_accel_sampling_frequency_available") " in *' 400 '*) capable=1 ;; esac
 done
 [ "$capable" = 1 ] || fail "install the matching 200/400Hz and FSIN kernel first"
 if [ "$maxpacket" = 1024 ] && [ "$fe_only" != Y ]; then
  [ "$fe_only" = N ] && [ -f "$vi_module" ] ||
   fail "install the VI driver with front-end RAW8 support first"
  [ "$(cat "$vi_sysfs/refcnt")" = 0 ] || fail "VI is in use; stop other camera programs"
  rmmod cv181x_vi || fail "cannot release the ISP VI module"
  touch "$state/restore_vi"
  # Per-frame VI_INFO/VI_DBG logging can emit hundreds of kernel messages per
  # second in RAW mode; retain error, warning and notice diagnostics.
  insmod "$vi_module" tidesense_fe_only=1 vi_log_lv=7 || fail "cannot load front-end VI"
 fi
 for p in idProduct bDeviceClass bDeviceSubClass bDeviceProtocol UDC; do cat "$gadget/$p" > "$state/$p"; done
 cat "$gadget/strings/0x409/product" > "$state/product"
 if [ -z "$(cat "$state/UDC")" ]; then
  [ -n "${TIDESENSE_BOOT_UDC:-}" ] || fail "RNDIS gadget must already be bound"
  echo "$TIDESENSE_BOOT_UDC" > "$state/UDC"
 fi
 touch "$state/saved"
 # Prepare and validate every attribute while RNDIS is still connected.
 mkdir "$func"
 # Let the profile switch own USB binding. Stopping the producer must not
 # disconnect RNDIS before the gadget has been restored or switched.
 echo 1 > "$func/keep_connected"
 echo "$usb_interval" > "$func/streaming_interval"
 echo "$maxpacket" > "$func/streaming_maxpacket"
 mkdir "$func/streaming/mjpeg/m"
 mkdir "$func/streaming/mjpeg/m/400p"
 frame=$func/streaming/mjpeg/m/400p
 echo "$width" > "$frame/wWidth"; echo "$height" > "$frame/wHeight"
 echo "$max_frame" > "$frame/dwMaxVideoFrameBufferSize"
 echo "$interval" > "$frame/dwFrameInterval"
 echo "$interval" > "$frame/dwDefaultFrameInterval"
 echo 1000000 > "$frame/dwMinBitRate"
 echo "$((max_frame * 8 * 10000000 / interval))" > "$frame/dwMaxBitRate"
 mkdir "$func/streaming/header/h"
 ln -s "$func/streaming/mjpeg/m" "$func/streaming/header/h/m"
 # High-speed descriptors only. The full-speed bus has insufficient bandwidth.
 ln -s "$func/streaming/header/h" "$func/streaming/class/hs/h"
 mkdir "$func/control/header/h"
 # This SDK's processing-unit descriptor has the UVC 1.0 (11-byte) layout.
 echo 0x0100 > "$func/control/header/h/bcdUVC"
 echo 1000000 > "$func/control/header/h/dwClockFrequency"
 ln -s "$func/control/header/h" "$func/control/class/fs/h"
 ln -s "$func/control/header/h" "$func/control/class/ss/h"
 # Only streaming negotiation is implemented; advertise no camera/ISP controls.
 echo 0 > "$func/control/terminal/camera/default/bmControls"
 echo 0 > "$func/control/processing/default/bmControls"
 # Do not let early UVC class requests race sensor and encoder startup.
 export TIDESENSE_UVC_PREPARED="$state/camera-ready"
 start_producer "$mode" "$sensor_sync" "$state/video" "$maxpacket" "$@" || fail "camera startup failed; see $log"
 touch "$state/switched"
 if [ -n "$(cat "$gadget/UDC")" ]; then echo '' > "$gadget/UDC"; fi
 # Keep the existing RNDIS identity/driver and its host network configuration.
 echo 0xef > "$gadget/bDeviceClass"
 echo 2 > "$gadget/bDeviceSubClass"
 echo 1 > "$gadget/bDeviceProtocol"
 echo 'TideSense Stereo + IMU' > "$gadget/strings/0x409/product"
 echo 5162001 > "$gadget/functions/rndis.usb0/os_desc/interface.rndis/sub_compatible_id"
 ln -s "$func" "$config/uvc.tidesense"
 cat "$state/UDC" > "$gadget/UDC"
 video=
 for d in /sys/class/video4linux/video*; do
  [ -f "$d/function_name" ] || continue
  if [ "$(cat "$d/function_name")" = uvc.tidesense ]; then video=/dev/${d##*/}; fi
 done
 [ -n "$video" ] || fail "UVC output node missing"
 ln -s "$video" "$state/video"
 ifconfig usb0 192.168.123.99 netmask 255.255.255.0 up
 wait_producer || fail "capture startup failed; see $log"
 echo "UVC $mode + RNDIS ready: $video, SSH 192.168.123.99; log $log"
 trap - EXIT
}
set_phase_result() {
 printf '%s\n' "$1" > "$phase_result.tmp"
 mv -f "$phase_result.tmp" "$phase_result"
}

fit_phase_plan() {
 "$base/bin/tidesense_uvc" --fit-phase "$1/survey.bin" "$1/register.bin" "$2"
}

fit_wide_phase() {
 echo "No lock from high-rate strip; retrying with full-frame survey" >&2
 "$base/survey.sh" "$1/survey.bin" 850 "$1/register.bin" 400p50 --meter-wide &&
  fit_phase_plan "$1" "$2"
}

start_phase_fallback() {
 "$base/run.sh" _profile-start "$1" "$2" || return 1
 # Keep the lock request separate from the active lock after a failed fit.
 if [ "$3" = 400p50-ae ] || [ "$3" = events50 ]; then : > "$state/phase-requested"; fi
 set_phase_result fallback
}

queue_phase() {
 [ -x "$base/survey.sh" ] || fail 'Phase survey helper is missing'
 mkdir "$switch" 2>/dev/null || fail "switch already running"
 trap 'rmdir "$switch"' EXIT
 set_phase_result measuring
 nohup "$base/run.sh" _phase-auto "${1:-400p50}" </dev/null >>"$log" 2>&1 &
 trap - EXIT
 echo '{"applying":true}'
}

phase_status() {
 live_profile=
 if [ -f "$state/ready" ] && read_pid; then
  live_profile=$(cat "$state/mode")
  case "$live_profile" in events50|400p40|400p50|400p50-ae|800p60|480p180|400p210|events210) ;; *) live_profile= ;; esac
  if [ "$live_profile" != events50 ] && [ -f "$state/phase_lock" ]; then live_profile=$live_profile-lock; fi
 fi
 phase_status=$(cat "$phase_result" 2>/dev/null || :)
 case "$phase_status" in measuring|locked|fallback|failed) ;; *) phase_status=idle ;; esac
 if [ "$phase_status" = locked ] && [ "$live_profile" != 400p50-lock ] && [ "$live_profile" != 400p50-ae-lock ]; then
  if [ "$live_profile" != events50 ]; then phase_status=idle
  elif [ ! -f "$state/phase-ready" ]; then phase_status=failed
  fi
 fi
 printf '{"live_profile":"%s","phase_status":"%s"}\n' "$live_profile" "$phase_status"
}

case "${1:-status}" in
 apply-profile)
  [ "$#" -eq 2 ] || fail 'Usage: run.sh apply-profile events50|events210'
  case "$2" in
   events50) queue_phase events50 ;;
   events210)
    check_events210
    mkdir "$switch" 2>/dev/null || fail 'USB switch or measurement is already running'
    trap 'rmdir "$switch"' EXIT
    set_phase_result measuring
    nohup "$base/run.sh" _events210 </dev/null >>"$log" 2>&1 &
    trap - EXIT
    echo '{"applying":true}'
    ;;
   *) fail 'Unknown event profile' ;;
  esac
  ;;
 _events210)
  trap 'rc=$?; trap - EXIT
   if [ "$rc" != 0 ]; then set_phase_result failed; fi
   rmdir "$switch"; exit "$rc"' EXIT
  sleep 1
  previous=
  if [ -d "$state" ]; then
   previous=$(cat "$state/mode")
   previous_sync=$(cat "$state/sensor_sync")
   restore
  fi
  if "$base/run.sh" _profile-start events210 1; then
   set_phase_result idle
  else
   if [ -n "$previous" ] && [ "$previous" != events210 ] && [ ! -d "$state" ]; then
    "$base/run.sh" _profile-start "$previous" "$previous_sync" ||
     fail 'events210 startup and previous profile recovery failed'
   fi
   fail 'events210 startup failed; check uvc.log'
  fi
  ;;
 apply-auto)
  [ "$#" -eq 1 ] || fail 'apply-auto takes no arguments'
  mkdir "$switch" 2>/dev/null || fail 'USB switch or measurement is already running'
  trap 'rmdir "$switch"' EXIT
  set_phase_result measuring
  nohup "$base/run.sh" _auto </dev/null >>"$log" 2>&1 &
  trap - EXIT
  echo '{"applying":true}'
  ;;
 _auto)
  trap 'rc=$?; trap - EXIT
   if [ "$(cat "$phase_result" 2>/dev/null)" = measuring ]; then set_phase_result failed; fi
   rmdir "$switch"; exit "$rc"' EXIT
  sleep 1
  previous=400p40; previous_sync=1
  if [ -d "$state" ]; then
   previous=$(cat "$state/mode"); previous_sync=$(cat "$state/sensor_sync")
   restore
  fi
  if (start_impl 400p50-ae); then
   set_phase_result idle
  else
   (TIDESENSE_UVC_SENSOR_SYNC=$previous_sync; start_impl "$previous") || fail 'Automatic exposure and fallback failed'
   set_phase_result fallback
   fail 'Automatic exposure startup failed; previous profile restored'
  fi
  ;;
 meter-light|meter-status|_meter-light)
  [ -r "$base/light_meter.sh" ] || fail 'Optical metering helper is missing'
  . "$base/light_meter.sh"
  case "$1" in
   meter-light) shift; lm_queue "$@" ;;
   meter-status)
    if [ -f "$lm_status" ]; then cat "$lm_status"; else echo '{"state":"idle"}'; fi
    ;;
   _meter-light) shift; lm_run "$@" ;;
  esac
  ;;
 boot-capable)
  [ -x "$base/bin/tidesense_uvc" ] || exit 1
  # Older startup scripts only ask whether the application is installed.
  [ "$#" -gt 1 ] || exit 0
  case "$2" in
   events210) check_events210 ;;
   events50|400p50-ae-lock) [ -x "$base/survey.sh" ] || exit 1 ;;
   400p50-ae) ;;
   *) exit 1 ;;
  esac
  "$base/bin/tidesense_uvc" --describe "${2%-lock}" >/dev/null
  ;;
 boot)
  # Called after the SDK probes RNDIS and before its first UDC bind.
  profile=${2:-}
  case "$profile" in events210|events50|400p50-ae|400p50-ae-lock) ;; *) exit 1 ;; esac
  set -- /sys/class/udc/*
  [ "$#" -eq 1 ] && [ -e "$1" ] || exit 1
  TIDESENSE_BOOT_UDC=${1##*/}; export TIDESENSE_BOOT_UDC
  export TIDESENSE_UVC_SENSOR_SYNC=1
  ln -s "$gadget/functions/rndis.usb0" "$config/rndis.usb0"
  if [ "$profile" = 400p50-ae-lock ] || [ "$profile" = events50 ]; then
   mkdir "$switch" || fail "USB switch in progress"
   set_phase_result measuring
   "$base/run.sh" _phase-auto "${profile%-lock}"
  else
   (start_impl "$profile")
  fi
  ;;
 phase-status) phase_status ;;
 apply-phase-ae)
  [ "$#" -eq 1 ] || fail "apply-phase-ae takes no arguments"
  queue_phase 400p50-ae
  ;;
 apply-phase)
  [ "$#" -eq 1 ] || fail 'apply-phase takes no arguments'
  queue_phase
  ;;
 _phase-auto)
  phase_mode=${2:-400p50}
  case "$phase_mode" in 400p50|400p50-ae|events50) ;; *) fail "Invalid phase profile" ;; esac
  work=
  trap 'rc=$?; trap - EXIT; set +e
   if [ "$(cat "$phase_result" 2>/dev/null)" = measuring ]; then set_phase_result failed; fi
   if [ -n "$work" ]; then
    if [ "$(cat "$phase_result" 2>/dev/null)" != locked ]; then
     mkdir -p "$base/phase-last-failure"
     for name in survey.bin survey.bin.status register.bin plan; do
      rm -f "$base/phase-last-failure/$name"
      [ ! -f "$work/$name" ] || cp "$work/$name" "$base/phase-last-failure/$name"
     done
     echo "Phase diagnostics: $base/phase-last-failure" >&2
    fi
    rm -f "$work"/survey.bin "$work"/survey.bin.status "$work"/register.bin "$work"/plan
    rmdir "$work"
   fi
   rmdir "$switch"
   exit "$rc"' EXIT
  sleep 1
  previous=400p40; previous_sync=1
  if [ -d "$state" ]; then
   if [ ! -f "$state/phase_lock" ]; then
    previous=$(cat "$state/mode")
    previous_sync=$(cat "$state/sensor_sync")
   fi
   restore
  fi
  case "$phase_mode" in 400p50-ae|events50) previous=$phase_mode ;; esac
  work=$(mktemp -d "$base/.phase-auto.XXXXXX")
  retry_wide() {
   [ -x "$base/bin/tidesense_phase_meter" ] && [ -s "$work/register.bin" ] || return 1
   # The 32-row strip can miss illuminated parts of the scene.
   rm -f "$work/survey.bin" "$work/survey.bin.status" "$work/register.bin" "$work/plan"
   fit_wide_phase "$work" "$work/plan"
  }
  if { "$base/survey.sh" "$work/survey.bin" 850 "$work/register.bin" 400p50 --meter &&
       fit_phase_plan "$work" "$work/plan" || retry_wide; } &&
     "$base/run.sh" _profile-start "$phase_mode" 1 "$work/plan"; then
   set_phase_result locked
   echo "UVC $phase_mode phase lock active"
  elif start_phase_fallback "$previous" "$previous_sync" "$phase_mode"; then
   echo "Phase measurement failed; restored $previous" >&2
  else
   set_phase_result failed
   fail 'Phase measurement and UVC fallback failed'
  fi
  ;;
 _profile-start)
  mode=$2
  TIDESENSE_UVC_SENSOR_SYNC=$3
  shift 3
  (start_impl "$mode" "$@")
  ;;
 start|stop)
  # USB re-enumeration drops SSH. Keep the entire switch/rollback detached.
  action=$1
  if [ "$action" = start ]; then
   if [ -f /run/tidesense-uvc-deferred ]; then
    rm -f /run/tidesense-uvc-deferred
    if "$base/run.sh" boot "${2:-}" >>"$log" 2>&1; then exit 0; fi
    # Always restore SSH if camera initialization or phase fallback fails.
    if [ -z "$(cat "$gadget/UDC")" ]; then
     # The SDK start command creates this link itself. An early camera
     # failure can leave the prelinked RNDIS function unbound.
     if [ -L "$config/rndis.usb0" ]; then rm "$config/rndis.usb0"; fi
     /etc/run_usb.sh start
    fi
    ifconfig usb0 192.168.123.99 netmask 255.255.255.0 up
    fail "boot capture failed; RNDIS restored; see $log"
   fi
   [ "$#" -le 3 ] || fail "Usage: run.sh start [MODE] [PHASE_PLAN]"
   [ ! -d "$state" ] || fail "already active; use status/stop"
   if [ "${2:-}" = events50 ]; then
    [ "$#" -eq 2 ] || fail 'events50 measures its own phase plan'
    queue_phase events50
    exit 0
   fi
   if [ "${2:-}" = 400p50-ae-lock ]; then
    queue_phase 400p50-ae
    exit 0
   fi
   if [ "${2:-}" = 400p50-lock ]; then
    [ "$#" -eq 2 ] || fail '400p50-lock measures its own phase plan'
    queue_phase
    exit 0
   fi
   if [ "$#" -eq 3 ]; then
    case "$2" in 400p50) ;; *) fail 'Phase plan needs 400p50' ;; esac
    [ -r "$3" ] || fail 'Phase plan is missing'
   else
    set -- "$action" "${2:-400p40}"
   fi
   [ "$2" != events210 ] || check_events210
   "$base/bin/tidesense_uvc" --describe "$2" >/dev/null || fail "unknown mode: $2"
  else
   [ "$#" -eq 1 ] || fail "stop takes no arguments"
  fi
  mkdir "$switch" 2>/dev/null || fail "switch already running"
  shift
  nohup "$base/run.sh" "_$action" "$@" </dev/null >>"$log" 2>&1 &
  echo "USB $action scheduled; connection may reconnect. Log: $log"
  ;;
 _start|_stop)
  trap 'rmdir "$switch"' EXIT
  if [ "$1" = _start ]; then
   # start_impl has a rollback trap; run in a subshell to retain this lock trap.
   shift
   (start_impl "$@")
  else
   [ -d "$state" ] || fail "UVC mode is not active"
   restore
   echo 'RNDIS-only mode restored'
  fi
  set_phase_result idle
  ;;
 status)
  if read_pid; then echo "UVC process $pid; RNDIS 192.168.123.99"; else echo 'UVC process stopped'; fi
  [ ! -d "$switch" ] || echo 'USB switch in progress'
  [ ! -f "$state/ready" ] || echo "UVC ready: $(cat "$state/mode" 2>/dev/null || echo 400p40)"
  ;;
 capture)
  [ "$#" -eq 3 ] || [ "$#" -eq 4 ] || fail "Usage: run.sh capture OUTPUT.mjpg FRAME_COUNT [MODE]"
  if [ "${4:-}" = events210 ]; then
   check_events210
   unset TIDESENSE_SOC_PWM TIDESENSE_PWM_HELPER
   exec "$base/bin/tidesense_uvc" --mode events210 --master right --ini "$base/sensor_cfg.ini" --capture "$2" --frames "$3" \
    --quality "$quality" --exposure-us "$exposure"
  fi
  exec "$base/bin/tidesense_uvc" --mode "${4:-400p40}" --ini "$base/sensor_cfg.ini" --capture "$2" --frames "$3"
  ;;
 *) fail "Usage: $0 start [MODE] | apply-profile events50|events210 | phase-status | stop | status | capture OUTPUT.mjpg FRAME_COUNT [MODE]" ;;
esac
