#!/bin/sh
# Own PWM8 only while the high-rate UVC process owns the camera and IIO event.
set -eu
PATH=/sbin:/usr/sbin:/bin:/usr/bin
state=/run/tidesense-pwm-fsin
chip=/sys/class/pwm/pwmchip8
pwm=$chip/pwm0
mux=0x030010a4
case "${1:-}" in
 start)
  case "${2:-}" in 180) period=5555555 ;; 210) period=4761904 ;; *) exit 2 ;; esac
  [ "$(cat /sys/bus/iio/devices/iio:device0/fsin_enable)" = 0 ]
  [ "$(cat /sys/bus/iio/devices/iio:device0/events/in_count0_change_rising_en)" = 1 ]
  mkdir "$state" || exit 1
  trap '"$0" stop || : ' EXIT HUP INT TERM
  old=$(busybox devmem "$mux" 32)
  [ $((old & 7)) = 0 ]
  printf '%s\n' "$old" > "$state/mux"
  [ ! -e "$pwm" ]
  [ -d /sys/module/cv181x_pwm ] || insmod /mnt/system/ko/cv181x_pwm.ko
  [ "$(readlink -f "$chip/device")" = /sys/devices/platform/3062000.pwm ]
  echo 0 > "$chip/export"
  touch "$state/exported"
  echo "$period" > "$pwm/period"
  echo 100000 > "$pwm/duty_cycle"
  echo 0 > "$pwm/count_mode"
  busybox devmem "$mux" 32 "$(((old & ~7) | 4))"
  echo 1 > "$pwm/enable"
  trap - EXIT HUP INT TERM
  ;;
 stop)
  [ -d "$state" ] || exit 0
  if [ -f "$state/exported" ] && [ -e "$pwm/enable" ]; then echo 0 > "$pwm/enable"; fi
  if [ -f "$state/mux" ]; then busybox devmem "$mux" 32 "$(cat "$state/mux")"; fi
  if [ -f "$state/exported" ] && [ -e "$pwm" ]; then echo 0 > "$chip/unexport"; fi
  rm -f "$state/mux" "$state/exported"
  rmdir "$state"
  ;;
 *) exit 2 ;;
esac
