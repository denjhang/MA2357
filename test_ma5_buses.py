"""Boundary tests for the MA5 20 ms capture clock."""

from pathlib import Path
import tempfile
import unittest
import wave

import numpy as np
from compare_ma5_buses import check


class CaptureTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.trace = self.root / "model.s32"

    def capture(self, frames):
        for name in ("dry.s32", "fm.s32"):
            (self.root / name).write_bytes(bytes(frames * 8))
        with wave.open(str(self.root / "ma5u_test.wav"), "wb") as wav:
            wav.setparams((2, 2, 48000, 0, "NONE", ""))
            wav.writeframes(bytes(frames * 4))

    def test_final_sample(self):
        self.capture(1920)
        for n in (961, 1200, 1919, 1920):
            with self.subTest(n=n):
                model = np.zeros((n, 4), dtype="<i4")
                model[-1, 3] = 1
                model.tofile(self.trace)
                result = check(self.root, self.trace, full_score=True)
                self.assertEqual(result["reference_tail"], 1920 - n)
                self.assertEqual(result["model_tail"], 0)
                self.assertEqual(result["dry"]["first_frame"], n - 1)
                self.assertEqual(result["non_fm"]["different_samples"], 1)

    def test_host_dropout_is_not_hidden(self):
        self.capture(1920)
        self.trace.write_bytes(bytes(1920 * 16))
        post = self.root / "post.s16"
        dst = self.root / "model.wav"
        x = np.zeros((1920, 2), dtype="<i2")
        x[960, 1] = -3
        x.tofile(post)
        with wave.open(str(dst), "wb") as w:
            w.setparams((2, 2, 48000, 0, "NONE", ""))
            w.writeframes(x.tobytes())
        result = check(self.root, self.trace, dst)
        self.assertEqual(result["wav_vs_host"]["first_frame"], 960)
        self.assertEqual(result["wav_vs_post"]["different_samples"], 0)
        post.write_bytes(x.tobytes()[:-1])
        with self.assertRaises(ValueError):
            check(self.root, self.trace, dst)

    def test_exact_buses_without_host(self):
        self.capture(1200)
        (self.root / "ma5u_test.wav").unlink()
        self.trace.write_bytes(bytes(1200 * 16))
        report = check(self.root, self.trace, bus_only=True)
        self.assertNotIn("capture_vs_scaled_dry", report)
        self.assertEqual(report["dry"]["different_samples"], 0)
        for frames in (1199, 1201):
            self.trace.write_bytes(bytes(frames * 16))
            with self.assertRaises(ValueError):
                check(self.root, self.trace, bus_only=True)

    def test_wrong_capture_length(self):
        self.trace.write_bytes(bytes(1200 * 16))
        for n in (960, 1200, 1919, 2880):
            self.capture(n)
            with self.assertRaises(ValueError):
                check(self.root, self.trace, full_score=True)
        self.capture(960)
        self.assertEqual(check(self.root, self.trace)["model_tail"], 240)
        self.capture(1920)
        with self.assertRaises(ValueError):
            check(self.root, self.trace)


if __name__ == "__main__":
    unittest.main()
