"""Check UVC restoration after measurement without switching real USB or cameras."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


HERE = Path(__file__).resolve().parent
JOB = "a" * 32


class LightMeterRestoreTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.state = self.base / "state"
        self.state.mkdir()
        for name, content in (("mode", "400p50-ae"), ("sensor_sync", "1"), ("ready", "")):
            (self.state / name).write_text(content)
        (self.base / "switch").mkdir()
        self.job = self.base / "light-meter" / JOB
        self.job.mkdir(parents=True)
        (self.base / "bin").mkdir()
        source = (HERE / "run.sh").read_text()
        for path, name in (("/run/tidesense-uvc", "state"),
                           ("/run/tidesense-uvc-switch.lock", "switch"),
                           ("/run/tidesense-uvc-phase.result", "phase"),
                           ("/tmp/usb/usb_gadget/cvitek", "gadget")):
            source = source.replace(f"={path}\n", f'="$base/{name}"\n')
        dispatch = 'case "${1:-status}" in'
        stubs = '''
sleep() { :; }
read_pid() { [ -f "$state/ready" ]; }
stop_producer() { rm -f "$state/ready"; }
remove_uvc() {
 case "${FAIL_REMOVE:-}" in
  always) return 1 ;;
  once)
   if [ ! -f "$base/remove-failed" ]; then
    : > "$base/remove-failed"
    return 1
   fi ;;
 esac
}
start_impl() {
 if [ "$1" = events210 ] && [ "${FAIL_FAST:-}" = yes ]; then exit 1; fi
 mkdir "$state"
 echo "$1" > "$state/mode"
 echo "$TIDESENSE_UVC_SENSOR_SYNC" > "$state/sensor_sync"
 : > "$state/ready"
 if [ "$#" -gt 1 ]; then : > "$state/phase_lock"; : > "$state/phase-ready"; fi
}
'''
        self.write_script("run.sh", source.replace(dispatch, stubs + dispatch, 1))
        meter = (HERE / "light_meter.sh").read_text()
        (self.base / "light_meter.sh").write_text(
            meter.replace("lm_status=/run/tidesense-light-meter.json", 'lm_status="$base/meter.json"'))
        self.write_script("survey.sh", '''#!/bin/sh
printf '%s\\n' "$5" > "$1"
echo registration > "$3"
''')
        self.write_script("bin/tidesense_uvc", '''#!/bin/sh
[ "$1" = --fit-phase ] || exit 1
case "$(cat "$2")" in
 --meter) [ "$FIT_HIGH" = yes ] || exit 1 ;;
 --meter-wide) [ "$FIT_WIDE" = yes ] || exit 1 ;;
 *) exit 1 ;;
esac
echo plan > "$4"
''')

    def write_script(self, name, source):
        file = self.base / name
        file.write_text(source)
        file.chmod(0o755)

    def measure(self, initial_lock=None, high="no", wide="yes"):
        if initial_lock:
            (self.state / initial_lock).touch()
        subprocess.run([str(self.base / "run.sh"), "_meter-light", JOB], check=True,
                       env=dict(os.environ, FIT_HIGH=high, FIT_WIDE=wide), capture_output=True, text=True)
        status = json.loads((self.base / "meter.json").read_text())
        self.assertEqual(status["state"], "complete")
        self.assertEqual((self.job / "survey.bin").read_text().strip(), "--meter")
        self.assertFalse((self.base / "switch").exists())
        return status["restored_profile"]

    def test_fast_events_switch_and_recovery(self):
        run = str(self.base / "run.sh")
        for fail in (True, False):
            (self.base / "switch").mkdir(exist_ok=True)
            (self.base / "phase").write_text("measuring")
            result = subprocess.run([run, "_events210"], capture_output=True,
                                    env=dict(os.environ, FAIL_FAST="yes" if fail else "no"))
            self.assertEqual(result.returncode != 0, fail, result.stderr)
            status = json.loads(subprocess.check_output([run, "phase-status"]))
            self.assertEqual(status["live_profile"], "400p50-ae" if fail else "events210")
            self.assertEqual(status["phase_status"], "failed" if fail else "idle")
            self.assertFalse((self.base / "switch").exists())
            self.assertFalse((self.state / "phase_lock").exists())

    def test_fast_events_reject_invalid_settings_before_switch(self):
        self.write_script("fsin_pwm.sh", "#!/bin/sh\nexit 0\n")
        (self.base / "switch").rmdir()
        for key, value in [("EVENTS210_QUALITY", "0"), ("EVENTS210_EXPOSURE_US", "4501")]:
            result = subprocess.run([self.base / "run.sh", "apply-profile", "events210"],
                                    env=dict(os.environ, **{key: value}), capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse((self.base / "switch").exists())
            self.assertTrue((self.state / "ready").exists())

    def test_events_phase_status(self):
        run = str(self.base / "run.sh")
        subprocess.run([run, "_phase-auto", "events50"], check=True,
                       env=dict(os.environ, FIT_HIGH="yes"), capture_output=True)
        def status():
            return json.loads(subprocess.check_output([run, "phase-status"]))
        self.assertEqual(status(), dict(live_profile="events50", phase_status="locked"))
        (self.state / "phase-ready").unlink()
        self.assertEqual(status()["phase_status"], "failed")

    def test_events_fallback_keeps_event_output(self):
        (self.state / "mode").write_text("events50")
        self.assertEqual(self.measure("phase_lock", wide="no"), "events50")
        self.assertTrue((self.state / "phase-requested").exists())

    def test_active_lock_restores_without_extra_capture_when_first_fit_succeeds(self):
        self.assertEqual(self.measure("phase_lock", high="yes"), "400p50-ae-lock")
        self.assertFalse((self.job / "relock").exists())

    def test_active_lock_retries_with_full_frame_data(self):
        self.assertEqual(self.measure("phase_lock"), "400p50-ae-lock")
        self.assertEqual((self.job / "relock/survey.bin").read_text().strip(), "--meter-wide")
        self.assertTrue((self.state / "phase_lock").exists())

    def test_previous_fallback_retries_pending_lock(self):
        subprocess.run([str(self.base / "run.sh"), "_phase-auto", "400p50-ae"], check=True,
                       env=dict(os.environ, FIT_HIGH="no", FIT_WIDE="no"), capture_output=True, text=True)
        self.assertTrue((self.state / "phase-requested").exists())
        (self.base / "switch").mkdir()
        self.assertEqual(self.measure(high="yes"), "400p50-ae-lock")

    def test_failed_fits_keep_automatic_exposure_and_preserve_lock_request(self):
        self.assertEqual(self.measure("phase_lock", wide="no"), "400p50-ae")
        self.assertTrue((self.state / "phase-requested").exists())
        self.assertEqual((self.base / "phase").read_text().strip(), "fallback")

    def test_automatic_exposure_with_lock_off_does_not_lock(self):
        self.assertEqual(self.measure(high="yes"), "400p50-ae")
        self.assertFalse((self.job / "plan").exists())
        self.assertFalse((self.state / "phase-requested").exists())

    def test_partial_teardown_failure_restores_locked_uvc(self):
        (self.state / "phase_lock").touch()
        result = subprocess.run([str(self.base / "run.sh"), "_meter-light", JOB],
                                env=dict(os.environ, FAIL_REMOVE="once", FIT_WIDE="yes"),
                                capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        status = json.loads((self.base / "meter.json").read_text())
        self.assertEqual(status["state"], "failed")
        self.assertEqual(status["restored_profile"], "400p50-ae-lock")
        self.assertTrue((self.state / "ready").exists())
        self.assertTrue((self.state / "phase_lock").exists())
        self.assertFalse((self.base / "switch").exists())

    def test_measurement_can_retry_after_failed_teardown(self):
        (self.state / "phase_lock").touch()
        result = subprocess.run([str(self.base / "run.sh"), "_meter-light", JOB],
                                env=dict(os.environ, FAIL_REMOVE="always"),
                                capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        status = json.loads((self.base / "meter.json").read_text())
        self.assertEqual(status["error"], "restore_failed")
        self.assertFalse((self.state / "ready").exists())
        self.assertFalse((self.base / "switch").exists())
        (self.base / "switch").mkdir()
        self.assertEqual(self.measure(high="yes"), "400p50-ae-lock")


if __name__ == "__main__":
    unittest.main()
