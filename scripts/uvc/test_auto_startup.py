"""Startup profile migration; no USB or camera hardware is touched."""
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


class AutoStartupTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        source = (Path(__file__).parent/'S99z_tidesense_startup').read_text()
        source = source.replace('/mnt/data/tide-configurator', str(self.root/'settings'))
        self.script = self.root/'startup.sh'
        self.script.write_text(source)

    def run_script(self, *args, check=True):
        return subprocess.run(['sh', str(self.script), *args], check=check, capture_output=True, text=True)

    def test_new_ae_profile_is_saved(self):
        result = json.loads(self.run_script('configure', 'uvc', '400p50-ae', 'pose', '192.168.123.99', '192.168.123.2', '0').stdout)
        self.assertEqual(result['uvc_profile'], '400p50-ae')
        self.assertIn('uvc_profile=400p50-ae', (self.root/'settings/startup.conf').read_text())

    def test_legacy_short_exposure_profile_migrates_on_read_and_save(self):
        self.run_script('configure', 'uvc', '400p50-lock', 'pose', '192.168.123.99', '192.168.123.2', '0')
        path = self.root/'settings/startup.conf'
        self.assertIn('uvc_profile=400p50-ae', path.read_text())
        path.write_text(path.read_text().replace('400p50-ae', '400p50-lock'))
        self.assertEqual(json.loads(self.run_script('settings').stdout)['uvc_profile'], '400p50-ae')

    def test_other_profiles_are_preserved_and_invalid_profile_rejected(self):
        for name in ['800p60', '400p40', '480p180', '400p210']:
            result = self.run_script('configure', 'uvc', name, 'pose', '192.168.123.99', '192.168.123.2', '0')
            self.assertEqual(json.loads(result.stdout)['uvc_profile'], name)
        self.assertNotEqual(self.run_script('configure', 'uvc', 'invalid', 'pose', '192.168.123.99', '192.168.123.2', '0', check=False).returncode, 0)


if __name__ == '__main__':
    unittest.main()
