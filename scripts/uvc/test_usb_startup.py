"""Run profile scripts in a temporary tree with no device access."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

HERE = Path(__file__).resolve().parent


class UsbStartupTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.package = self.root / "data/tidesense-uvc"
        self.binary = self.package / "bin/tidesense_uvc"

    def write(self, path, data):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(data)
        path.chmod(0o755)

    def test_sensor_ready_precedes_usb_binding(self):
        script = (HERE / "run.sh").read_text().split('case "${1:-status}" in')[0]
        script = script.replace("state=/run/tidesense-uvc", 'state="$base/state"')
        script += '''
mkdir "$state"
export TIDESENSE_UVC_PREPARED="$state/camera-ready"
start_producer 400p50-ae 1 "$state/video" 3072
test -f "$state/camera-ready"
test ! -e "$state/ready"
ln -s /dev/null "$state/video"
wait_producer
test -f "$state/ready"
'''
        self.write(self.package / "run.sh", script)
        self.write(self.binary, '''#!/bin/sh
set -eu
touch "$TIDESENSE_UVC_PREPARED"
while [ "$1" != --device ]; do shift; done
for i in 1 2 3 4 5; do
    if [ -e "$2" ]; then touch "$4"; exit 0; fi
    sleep 1
done
exit 1
''')
        subprocess.run([self.package / "run.sh"], check=True, timeout=10)

    def test_failed_deferred_start_restores_rndis(self):
        # Simulate a camera startup failure after boot prelinks RNDIS.
        script = (HERE / "run.sh").read_text()
        script = script.replace('/run/tidesense-uvc-deferred', '"$base/deferred"')
        script = script.replace('/tmp/usb/usb_gadget/cvitek', '"$base/gadget"')
        script = script.replace('/etc/run_usb.sh start', 'mock_usb_start')
        script = script.replace(' boot)\n', ' boot) exit 1 ;;\n unused)\n')
        script = script.replace('case "${1:-status}" in', '''
mock_usb_start() {
    ln -s "$gadget/functions/rndis.usb0" "$config/rndis.usb0"
    echo restored > "$gadget/UDC"
}
ifconfig() { echo "$*" > "$base/net"; }
case "${1:-status}" in''')
        run = self.package / 'run.sh'
        self.write(run, script)
        gadget = self.package / 'gadget'
        config = gadget / 'configs/c.1'
        config.mkdir(parents=True)
        (gadget / 'functions/rndis.usb0').mkdir(parents=True)
        (config / 'rndis.usb0').symlink_to(gadget / 'functions/rndis.usb0')
        (gadget / 'UDC').touch()
        (self.package / 'deferred').touch()
        result = subprocess.run([run, 'start', '400p50-ae'], capture_output=True, timeout=5)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual((gadget / 'UDC').read_text().strip(), 'restored')
        self.assertIn('usb0 192.168.123.99', (self.package / 'net').read_text())
