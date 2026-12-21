"""Run profile scripts in a temporary tree with no device access."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

HERE = Path(__file__).resolve().parent


class IntegrationTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.package = self.root / "data/events210/tidesense-uvc"
        self.binary = self.package / "bin/tidesense_uvc"

    def write(self, path, data):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(data)
        path.chmod(0o755)

    def test_pwm_and_encoder_arguments(self):
        script = (HERE / "run.sh").read_text().split('case "${1:-status}" in')[0]
        script = script.replace("state=/run/tidesense-uvc", 'state="$base/state"')
        script += '\nmkdir "$state"\ncheck_events210\nstart_producer events210 1 /mock/video 1024\n'
        self.write(self.package / "run.sh", script)
        self.write(self.package / "fsin_pwm.sh", "#!/bin/sh\nexit 0\n")
        self.write(self.binary, '''#!/bin/sh
set -eu
[ "$TIDESENSE_SOC_PWM" = 1 ]
[ -x "$TIDESENSE_PWM_HELPER" ]
echo "$*" > "$LOG"
while [ "$1" != --ready-file ]; do shift; done
touch "$2"
''')
        log = self.root / "arguments"
        subprocess.run([self.package / "run.sh"], check=True, timeout=5,
                       env=dict(os.environ, LOG=str(log), EVENTS210_EXPOSURE_US="900",
                                EVENTS210_QUALITY="28"))
        args = log.read_text()
        for pair in ("--mode events210", "--quality 28", "--exposure-us 900",
                     "--master right", "--maxpacket 1024"):
            self.assertIn(pair, args)
        self.assertNotIn("--phase", args)

    def test_file_capture_uses_same_sync_and_defaults(self):
        self.write(self.package / "run.sh", (HERE / "run.sh").read_text())
        self.write(self.package / "fsin_pwm.sh", "#!/bin/sh\nexit 0\n")
        self.write(self.binary, '''#!/bin/sh
set -eu
[ "$TIDESENSE_SOC_PWM" = 1 ]
[ -x "$TIDESENSE_PWM_HELPER" ]
echo "$*"
''')
        result = subprocess.check_output([self.package / "run.sh", "capture", "test.mjpg", "20", "events210"],
                                         text=True, env={})
        self.assertIn("--mode events210", result)
        self.assertIn("--capture test.mjpg --frames 20 --quality 30 --exposure-us 500", result)

    def test_boot_capable_checks_profile_before_network_deferral(self):
        run = self.package / "run.sh"
        self.write(run, (HERE / "run.sh").read_text())
        self.write(self.binary, '#!/bin/sh\n[ "$1" = --describe ] && [ "$2" = events210 ]\n')
        subprocess.run([run, "boot-capable"], check=True)
        self.assertNotEqual(subprocess.run([run, "boot-capable", "events210"], capture_output=True).returncode, 0)
        self.write(self.package / "fsin_pwm.sh", "#!/bin/sh\nexit 0\n")
        subprocess.run([run, "boot-capable", "events210"], check=True)
        self.write(self.package / "survey.sh", "#!/bin/sh\nexit 0\n")
        self.assertNotEqual(subprocess.run([run, "boot-capable", "events50"]).returncode, 0)
