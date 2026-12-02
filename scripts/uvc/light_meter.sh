# Sourced by run.sh; shares its USB switch lock and restoration helpers.
lm_status=/run/tidesense-light-meter.json

lm_write() {
 printf '{"id":"%s","state":"%s","stage":"%s","error":"%s","restored_profile":"%s"}\n' \
  "$lm_id" "$1" "$2" "${3:-}" "${lm_restored_profile:-}" > "$lm_status.tmp"
 mv -f "$lm_status.tmp" "$lm_status"
}

lm_queue() {
 [ "$#" -eq 1 ] || fail 'meter-light requires a job ID'
 lm_id=$1
 case "$lm_id" in ''|*[!0-9a-f]*) fail 'Invalid metering ID' ;; esac
 [ "${#lm_id}" -eq 32 ] || fail 'Invalid metering ID length'
 [ -x "$base/bin/tidesense_phase_meter" ] && [ -x "$base/survey.sh" ] ||
  fail 'Install the high-rate optical metering package first'
 mkdir "$switch" 2>/dev/null || fail 'USB switch or light measurement is already running'
 trap 'rmdir "$switch"' EXIT
 mkdir -p "$base/light-meter/$lm_id"
 lm_write running queued
 nohup "$base/run.sh" _meter-light "$lm_id" </dev/null >"$base/light-meter/$lm_id/log" 2>&1 &
 trap - EXIT
 cat "$lm_status"
}

lm_restore() {
 [ "$lm_need_restore" = 1 ] || return 0
 [ ! -d "$state" ] || return 1
 if [ "$lm_locked" = 1 ]; then
  if "$base/bin/tidesense_uvc" --fit-phase "$lm_work/survey.bin" "$lm_work/register.bin" "$lm_work/plan" &&
     "$base/run.sh" _profile-start "$lm_previous" 1 "$lm_work/plan"; then
   set_phase_result locked
   lm_restored_profile=$lm_previous-lock
  else
   # If the light changed, keep USB video available and report the fallback.
   lm_restored_profile=400p40
   [ "$lm_previous" != 400p50-ae ] || lm_restored_profile=400p50-ae
   "$base/run.sh" _profile-start "$lm_restored_profile" 1 || return 1
   set_phase_result fallback
  fi
 else
  "$base/run.sh" _profile-start "$lm_previous" "$lm_sync" || return 1
  lm_restored_profile=$lm_previous
 fi
 lm_need_restore=0
}

lm_run() {
 lm_id=$1
 lm_work=$base/light-meter/$lm_id
 lm_previous= lm_sync=0 lm_locked=0 lm_need_restore=0 lm_restored_profile=
 lm_finished=0
 trap 'rc=$?; trap - EXIT; set +e
  if [ "$lm_finished" != 1 ]; then
   lm_restore
   lm_write failed failed measurement_or_restore_failed
  fi
  rmdir "$switch"
  exit "$rc"' EXIT
 sleep 1
 if [ -d "$state" ]; then
  [ -f "$state/ready" ] && read_pid || fail 'Wait for UVC startup to finish'
  lm_previous=$(cat "$state/mode")
  lm_sync=$(cat "$state/sensor_sync")
  [ ! -f "$state/phase_lock" ] || lm_locked=1
  lm_write running stopping
  restore
  lm_need_restore=1
 fi
 lm_write running capturing
 "$base/survey.sh" "$lm_work/survey.bin" 850 "$lm_work/register.bin" 400p50 --meter ||
  fail 'Optical capture failed; see metering log'
 lm_write running restoring
 lm_restore || fail 'Could not restore the original UVC profile'
 lm_write complete complete
 lm_finished=1
}
