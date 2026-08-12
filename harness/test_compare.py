#!/usr/bin/env python3
"""Focused self-checks for screenshot diff artifact lifecycle."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from PIL import Image

from word_harness.compare import compare_images


class CompareImagesTest(unittest.TestCase):
    def test_passing_rerun_removes_stale_diff(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            actual = root / "actual.png"
            golden = root / "golden.png"
            diff = root / "actual.diff.png"
            Image.new("RGB", (2, 2), (255, 255, 255)).save(actual)
            Image.new("RGB", (2, 2), (0, 0, 0)).save(golden)

            failed = compare_images(actual, golden, diff_path=diff)
            self.assertFalse(failed.matches)
            self.assertTrue(diff.exists())

            Image.open(golden).save(actual)
            passed = compare_images(actual, golden, diff_path=diff)

            self.assertTrue(passed.matches)
            self.assertFalse(diff.exists())
            self.assertIsNone(passed.diff_path)


if __name__ == "__main__":
    unittest.main()
