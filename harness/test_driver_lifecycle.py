#!/usr/bin/env python3
"""Focused self-checks for Word child-process teardown auditing."""

from __future__ import annotations

import io
import unittest

from word_harness.driver import DriverError, WordDriver


class _Process:
    def __init__(self, poll_result, wait_result, output=b""):
        self._poll_result = poll_result
        self._wait_result = wait_result
        self.returncode = poll_result
        self.stdout = io.BytesIO(output)

    def poll(self):
        return self._poll_result

    def wait(self, timeout=None):
        self.returncode = self._wait_result
        return self.returncode

    def kill(self):
        self.returncode = -9


class _Socket:
    def close(self):
        pass


class DriverLifecycleTest(unittest.TestCase):
    def driver(self, process):
        driver = WordDriver("unused")
        driver.process = process
        driver.sock = _Socket()
        driver.send = lambda command: {"ok": True}
        return driver

    def test_clean_harness_quit_passes(self):
        self.driver(_Process(None, 0)).stop()

    def test_signal_before_teardown_fails(self):
        with self.assertRaisesRegex(DriverError, "rc=-11"):
            self.driver(_Process(-11, -11)).stop()

    def test_clean_preclosed_child_requires_explicit_opt_in(self):
        with self.assertRaisesRegex(DriverError, "before harness teardown"):
            self.driver(_Process(0, 0)).stop()
        self.driver(_Process(0, 0)).stop(allow_already_exited=True)

    def test_sanitizer_marker_fails_even_with_zero_exit(self):
        process = _Process(
            0, 0, b"SUMMARY: AddressSanitizer: heap-buffer-overflow\n")
        with self.assertRaisesRegex(DriverError, "fatal marker"):
            self.driver(process).stop(allow_already_exited=True)

    def test_context_exit_propagates_late_signal(self):
        driver = self.driver(_Process(-11, -11))
        with self.assertRaisesRegex(DriverError, "rc=-11"):
            driver.__exit__(None, None, None)

    def test_context_exit_preserves_existing_scenario_failure(self):
        driver = self.driver(_Process(-11, -11))
        driver.__exit__(AssertionError, AssertionError("scenario"), None)


if __name__ == "__main__":
    unittest.main()
