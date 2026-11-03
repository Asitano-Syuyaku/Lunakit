#!/usr/bin/env python3
"""Exercise replay comparisons through the command-line interface."""

import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest


SCRIPT = pathlib.Path(__file__).resolve().parents[1] / "scripts" / "compare_tas_replays.py"
FRAME = struct.Struct("<hh6f3f4f3f4f3ff???x")


def make_frame(player_x=0.0, cap_visible=False, player_anim=1):
    return FRAME.pack(player_anim, 2, *([0.0] * 6), player_x, 2.0, 3.0,
                      0.0, 0.0, 0.0, 1.0, 4.0, 5.0, 6.0,
                      0.0, 0.0, 0.0, 1.0, 7.0, 8.0, 9.0,
                      0.0, cap_visible, False, False)


class CompareReplaysTest(unittest.TestCase):
    def run_comparison(self, baseline, candidate, *args):
        with tempfile.TemporaryDirectory() as directory:
            first = pathlib.Path(directory) / "baseline"
            second = pathlib.Path(directory) / "candidate"
            first.write_bytes(baseline)
            second.write_bytes(candidate)
            return subprocess.run([sys.executable, str(SCRIPT), str(first), str(second), *args],
                                  capture_output=True, text=True, check=False)

    def test_equal_data_ignores_uninitialized_padding(self):
        frame = make_frame()
        self.assertEqual(len(frame), 104)
        result = self.run_comparison(frame, frame[:-1] + b"\xff")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Different recorded frames: 0", result.stdout)
        self.assertIn("not proof of determinism", result.stdout)

    def test_reports_recorded_field_and_first_frame(self):
        original = make_frame()
        changed = make_frame(player_x=0.0001, cap_visible=True)
        result = self.run_comparison(original * 2, original + changed)
        self.assertEqual(result.returncode, 1)
        self.assertIn("Frame 1:", result.stdout)
        self.assertIn("pTrans:", result.stdout)
        self.assertIn("isCapVisible:", result.stdout)
        self.assertIn("Different recorded frames: 1", result.stdout)

    def test_frame_count_mismatch_is_not_a_match(self):
        result = self.run_comparison(make_frame() * 2, make_frame())
        self.assertEqual(result.returncode, 1)
        self.assertIn("Unmatched frames: 1", result.stdout)

    def test_invalid_or_empty_recording_is_an_error(self):
        for bad in (b"", make_frame() + b"x"):
            with self.subTest(size=len(bad)):
                result = self.run_comparison(bad, make_frame())
                self.assertEqual(result.returncode, 2)
                self.assertIn("not a non-empty sequence", result.stderr)

    def test_output_limit_does_not_change_total(self):
        result = self.run_comparison(make_frame() * 3, make_frame(player_x=1.0) * 3,
                                     "--max-differences", "1")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.count("pTrans:"), 1)
        self.assertIn("Different recorded frames: 3", result.stdout)

    def test_baseline_rules_skip_first_and_allow_only_moon_poses(self):
        left = make_frame(player_x=1) + make_frame(player_anim=139)
        right = make_frame(player_x=9) + make_frame(player_anim=141)
        strict = self.run_comparison(left, right)
        self.assertEqual(strict.returncode, 1)
        relaxed = self.run_comparison(left, right, "--tas-baseline-rules")
        self.assertEqual(relaxed.returncode, 0)
        self.assertIn("Skipped initial frames: 1; allowed moon animation differences: 1", relaxed.stdout)
        for replacement in (make_frame(player_anim=142), make_frame(player_x=1, player_anim=140)):
            result = self.run_comparison(left, make_frame() + replacement, "--tas-baseline-rules")
            self.assertEqual(result.returncode, 1)
            self.assertIn("Frame 1:", result.stdout)

    def test_baseline_rules_require_a_compared_frame(self):
        result = self.run_comparison(make_frame(), make_frame(), "--tas-baseline-rules")
        self.assertEqual(result.returncode, 2)


if __name__ == "__main__":
    unittest.main()
