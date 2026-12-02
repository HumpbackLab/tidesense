"""Optical fitting regressions, including noisy bright regions and fast surveys."""
import ctypes
import math
from pathlib import Path
import random
import struct
import subprocess
import tempfile
import unittest


HERE = Path(__file__).resolve().parent


class PhaseMeterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.root = Path(cls.temp.name)
        library = cls.root / "phase-meter.so"
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-shared", "-fPIC", str(HERE / "phase_meter.c"), "-lm", "-o", str(library)], check=True)
        cls.library = ctypes.CDLL(str(library))
        cls.library.ts_phase_fit_files.argtypes = [ctypes.c_char_p] * 3
        cls.library.ts_phase_fit_files.restype = ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def capture(self, name, count, rate, start, noisy=False, dark=False):
        rng = random.Random(42)
        path = self.root / name
        with path.open("wb") as output:
            for index in range(count):
                phase = math.tau * 99.93 * index / rate
                levels = [0] * 24
                if not dark:
                    levels[1] = round(100 * (40 + 3 * math.cos(phase)))
                    if noisy:
                        levels[0] = round(100 * (60 + 12 * math.cos(phase) + rng.uniform(-20, 20)))
                output.write(struct.pack("<Q48H", start + round(index * 1e9 / rate), *levels, *([0] * 24)))
        return path

    def fit(self, survey, registration, plan):
        return self.library.ts_phase_fit_files(*(str(path).encode() for path in (survey, registration, plan)))

    def test_noisy_bright_tile_does_not_hide_a_stable_lamp(self):
        high = self.capture("noisy-survey", 850, 209.7, 1_000_000_000, noisy=True)
        low = self.capture("noisy-registration", 344, 50.31, 7_000_000_000, noisy=True)
        plan = self.root / "noisy-plan"
        self.assertEqual(self.fit(high, low, plan), 0)
        period = int(plan.read_text().split()[2])
        self.assertAlmostEqual(1e9 / period, 99.93, delta=0.004)

    def test_fast_survey_over_2000_samples(self):
        high = self.capture("fast-survey", 3200, 999.0, 1_000_000_000)
        low = self.capture("fast-registration", 344, 50.31, 6_000_000_000)
        self.assertEqual(self.fit(high, low, self.root / "fast-plan"), 0)

    def test_missing_light_and_reversed_captures_are_rejected(self):
        high = self.capture("dark-survey", 850, 209.7, 1_000_000_000, dark=True)
        low = self.capture("dark-registration", 344, 50.31, 7_000_000_000)
        self.assertNotEqual(self.fit(high, low, self.root / "dark-plan"), 0)
        self.assertNotEqual(self.fit(low, high, self.root / "reversed-plan"), 0)


if __name__ == "__main__":
    unittest.main()
