#!/usr/bin/env python3
"""Focused self-checks for Word child-process teardown auditing."""

from __future__ import annotations

import io
import json
import os
import unittest
from unittest import mock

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


class _ProtocolSocket(_Socket):
    def __init__(self, reply):
        self.reply = json.dumps(reply).encode("utf-8") + b"\n"
        self.sent = b""

    def sendall(self, payload):
        self.sent += payload

    def recv(self, _size):
        reply, self.reply = self.reply, b""
        return reply


class DriverLifecycleTest(unittest.TestCase):
    def driver(self, process):
        driver = WordDriver("unused")
        driver.process = process
        driver.sock = _Socket()
        driver.send = lambda command: {"ok": True}
        return driver

    def test_clean_harness_quit_passes(self):
        driver = self.driver(_Process(None, 0))
        socket_directory = os.path.dirname(driver.socket_path)
        driver.stop()
        self.assertFalse(os.path.exists(socket_directory))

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
        driver = self.driver(process)
        socket_directory = os.path.dirname(driver.socket_path)
        with self.assertRaisesRegex(DriverError, "fatal marker"):
            driver.stop(allow_already_exited=True)
        self.assertFalse(os.path.exists(socket_directory))

    @mock.patch("word_harness.driver.subprocess.Popen")
    def test_start_failure_removes_socket_directory(self, popen):
        popen.return_value = _Process(3, 3, b"startup failed\n")
        driver = WordDriver("unused")
        socket_directory = os.path.dirname(driver.socket_path)
        with self.assertRaisesRegex(DriverError, "startup failed"):
            driver.start()
        self.assertFalse(os.path.exists(socket_directory))

    @mock.patch("word_harness.driver.subprocess.Popen")
    def test_start_timeout_reaps_child_and_removes_socket_directory(
            self, popen):
        process = _Process(None, 0)
        popen.return_value = process
        driver = WordDriver("unused", startup_timeout=0)
        socket_directory = os.path.dirname(driver.socket_path)
        with self.assertRaisesRegex(DriverError, "could not connect"):
            driver.start()
        self.assertEqual(process.returncode, 0)
        self.assertFalse(os.path.exists(socket_directory))

    @mock.patch("word_harness.driver.subprocess.Popen")
    def test_popen_failure_removes_socket_directory(self, popen):
        popen.side_effect = OSError("cannot launch")
        driver = WordDriver("unused")
        socket_directory = os.path.dirname(driver.socket_path)
        with self.assertRaisesRegex(OSError, "cannot launch"):
            driver.start()
        self.assertFalse(os.path.exists(socket_directory))

    @mock.patch("word_harness.driver.subprocess.Popen")
    def test_start_after_stop_recreates_private_socket_directory(self, popen):
        driver = WordDriver("unused")
        original_directory = os.path.dirname(driver.socket_path)
        driver.stop()
        self.assertFalse(os.path.exists(original_directory))

        launched_socket_paths = []

        def exited_process(_argv, **kwargs):
            socket_path = kwargs["env"]["WORD_DRIVER_SOCKET"]
            launched_socket_paths.append(socket_path)
            self.assertTrue(os.path.isdir(os.path.dirname(socket_path)))
            return _Process(3, 3, b"startup failed\n")

        popen.side_effect = exited_process
        driver._recv_buffer = b"stale reply\n"
        driver.returncode = 9
        driver.last_output = "old process output"
        with self.assertRaisesRegex(DriverError, "startup failed"):
            driver.start()

        restarted_directory = os.path.dirname(launched_socket_paths[0])
        self.assertNotEqual(restarted_directory, original_directory)
        self.assertEqual(driver._recv_buffer, b"")
        self.assertEqual(driver.returncode, 3)
        self.assertEqual(driver.last_output, "")
        self.assertFalse(os.path.exists(restarted_directory))

    def test_context_exit_propagates_late_signal(self):
        driver = self.driver(_Process(-11, -11))
        with self.assertRaisesRegex(DriverError, "rc=-11"):
            driver.__exit__(None, None, None)

    def test_context_exit_preserves_existing_scenario_failure(self):
        driver = self.driver(_Process(-11, -11))
        driver.__exit__(AssertionError, AssertionError("scenario"), None)

    def test_repaint_sends_protocol_command(self):
        driver = WordDriver("unused")
        self.addCleanup(
            driver.stop, allow_already_exited=True, raise_on_failure=False)
        driver.sock = _ProtocolSocket({"ok": True})

        driver.repaint()

        self.assertEqual(driver.sock.sent, b'{"cmd": "repaint"}\n')

    def test_wait_idle_surfaces_backend_timeout(self):
        driver = WordDriver("unused")
        self.addCleanup(
            driver.stop, allow_already_exited=True, raise_on_failure=False)
        driver.sock = _ProtocolSocket({
            "ok": False,
            "error": "wait_idle timed out before the application settled",
        })

        with self.assertRaisesRegex(
                DriverError, "timed out before the application settled"):
            driver.wait_idle()


if __name__ == "__main__":
    unittest.main()
