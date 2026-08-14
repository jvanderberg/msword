"""Client for the Word macOS port driver protocol.

Launches the app with WORD_DRIVER_SOCKET set, connects, and exposes
user-level actions (type, click, key) plus screenshot capture.
"""

from __future__ import annotations

import json
import os
import shutil
import socket
import subprocess
import tempfile
import time
from pathlib import Path


FATAL_OUTPUT_MARKERS = (
    "ERROR: AddressSanitizer",
    "SUMMARY: AddressSanitizer",
    "AddressSanitizer:DEADLYSIGNAL",
    "UndefinedBehaviorSanitizer",
    "runtime error:",
    "=== signal ",
)


class DriverError(RuntimeError):
    pass


class WordDriver:
    def __init__(self, binary: str | Path, headless: bool = True,
                 startup_timeout: float = 15.0, env: dict | None = None,
                 output_path: str | Path | None = None):
        self.binary = str(binary)
        self.headless = headless
        self.startup_timeout = startup_timeout
        self.extra_env = env or {}
        self.output_path = Path(output_path) if output_path is not None else None
        self._output_file = None
        self.process: subprocess.Popen | None = None
        self.sock: socket.socket | None = None
        self._recv_buffer = b""
        self.returncode: int | None = None
        self.last_output = ""
        self._socket_directory = tempfile.mkdtemp(prefix="word-driver-")
        self.socket_path = os.path.join(
            self._socket_directory, "driver.sock")

    # -- lifecycle -----------------------------------------------------

    def start(self) -> "WordDriver":
        if not os.path.isdir(self._socket_directory):
            self._socket_directory = tempfile.mkdtemp(prefix="word-driver-")
            self.socket_path = os.path.join(
                self._socket_directory, "driver.sock")
        self._recv_buffer = b""
        self.returncode = None
        self.last_output = ""
        env = dict(os.environ)
        env["WORD_DRIVER_SOCKET"] = self.socket_path
        if self.headless:
            env["WORD_HEADLESS"] = "1"
        env.update(self.extra_env)
        if self.output_path is not None:
            self.output_path.parent.mkdir(parents=True, exist_ok=True)
            self._output_file = self.output_path.open("wb")
        try:
            self.process = subprocess.Popen(
                [self.binary], env=env,
                stdout=self._output_file or subprocess.PIPE,
                stderr=subprocess.STDOUT)
        except Exception:
            if self._output_file is not None:
                self._output_file.close()
                self._output_file = None
            self._cleanup_socket_directory()
            raise
        deadline = time.time() + self.startup_timeout
        last_error: Exception | None = None
        while time.time() < deadline:
            if self.process.poll() is not None:
                out = ""
                if self.process.stdout is not None:
                    out = (self.process.stdout.read() or b"").decode(
                        "utf-8", "replace")
                error = DriverError(
                    f"app exited during startup (rc={self.process.returncode}):"
                    f"\n{out}")
                self.stop(allow_already_exited=True, raise_on_failure=False)
                raise error
            try:
                self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.sock.connect(self.socket_path)
                self.sock.settimeout(30.0)
                self.ping()
                return self
            except (OSError, DriverError) as exc:
                last_error = exc
                if self.sock is not None:
                    self.sock.close()
                    self.sock = None
                time.sleep(0.1)
        error = DriverError(
            f"could not connect to driver socket: {last_error}")
        self.stop(allow_already_exited=True, raise_on_failure=False)
        raise error

    def _cleanup_socket_directory(self) -> None:
        """Remove only this driver's private temporary socket directory."""
        shutil.rmtree(self._socket_directory, ignore_errors=True)

    def stop(self, allow_already_exited: bool = False,
             raise_on_failure: bool = True) -> None:
        """Request a clean quit, reap the child, and audit its termination.

        Calling ``stop`` while Word is alive is an intentional shutdown (and
        is how restart scenarios work). A process already gone before teardown
        is unexpected unless a scenario explicitly opts into that behavior.
        """
        process = self.process
        exited_before_stop = process is not None and process.poll() is not None
        quit_acknowledged = False
        if self.sock is not None:
            try:
                if not exited_before_stop:
                    self.send({"cmd": "quit"})
                    quit_acknowledged = True
            except (OSError, DriverError):
                # Reap first, then report the actual exit status below.
                pass
            self.sock.close()
            self.sock = None
        if process is not None:
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
            self.returncode = process.returncode
            if process.stdout is not None:
                self.last_output = (process.stdout.read() or b"").decode(
                    "utf-8", "replace")
            self.process = None
        if self._output_file is not None:
            self._output_file.close()
            self._output_file = None
            if self.output_path is not None and self.output_path.exists():
                self.last_output = self.output_path.read_text(
                    encoding="utf-8", errors="replace")

        problems = []
        if process is not None:
            if self.returncode != 0:
                problems.append(f"app exited with rc={self.returncode}")
            elif exited_before_stop and not allow_already_exited:
                problems.append("app exited before harness teardown")
            elif not quit_acknowledged and not allow_already_exited:
                problems.append("app closed without acknowledging harness quit")
        marker = next((item for item in FATAL_OUTPUT_MARKERS
                       if item in self.last_output), None)
        if marker is not None:
            problems.append(f"app output contains fatal marker {marker!r}")
        self._cleanup_socket_directory()
        if problems and raise_on_failure:
            raise DriverError("; ".join(problems))

    def __enter__(self) -> "WordDriver":
        return self.start()

    def __exit__(self, exc_type, exc, traceback) -> None:
        # Preserve an action-time exception as the primary failure. A clean
        # scenario, however, must not hide a crash that arrives during teardown.
        self.stop(raise_on_failure=exc_type is None)

    # -- protocol ------------------------------------------------------

    def send(self, command: dict) -> dict:
        if self.sock is None:
            raise DriverError("not connected")
        self.sock.sendall(json.dumps(command).encode("utf-8") + b"\n")
        while b"\n" not in self._recv_buffer:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise DriverError("driver connection closed")
            self._recv_buffer += chunk
        line, _, self._recv_buffer = self._recv_buffer.partition(b"\n")
        reply = json.loads(line)
        if not reply.get("ok", False):
            raise DriverError(reply.get("error", f"command failed: {command}"))
        return reply

    def send_batch(self, commands: list[dict]) -> list[dict]:
        """Queue several input commands before waiting for their replies.

        Real window systems commonly deliver a short mouse gesture as one
        event-pump batch.  Keeping this distinct from repeated ``send`` calls
        lets scenarios exercise that ordering rather than accidentally
        spacing every event across separate pump turns.
        """
        if self.sock is None:
            raise DriverError("not connected")
        self.sock.sendall(b"".join(
            json.dumps(command).encode("utf-8") + b"\n"
            for command in commands))
        replies = []
        for command in commands:
            while b"\n" not in self._recv_buffer:
                chunk = self.sock.recv(4096)
                if not chunk:
                    raise DriverError("driver connection closed")
                self._recv_buffer += chunk
            line, _, self._recv_buffer = self._recv_buffer.partition(b"\n")
            reply = json.loads(line)
            if not reply.get("ok", False):
                raise DriverError(reply.get(
                    "error", f"command failed: {command}"))
            replies.append(reply)
        return replies

    # -- user actions --------------------------------------------------

    def ping(self) -> dict:
        return self.send({"cmd": "ping"})

    def state(self) -> dict:
        """Return live selection, insertion geometry, and backend focus."""
        return self.send({"cmd": "state"})

    def props(self, cp: int) -> dict:
        """Return character and paragraph properties at document CP."""
        return self.send({"cmd": "props", "cp": cp})

    def char_code(self, cp: int) -> int:
        """Return the raw document character at CP without fetching CHP/PAP."""
        return self.send({"cmd": "char", "cp": cp})["charCode"]

    def exec_bcm(self, bcm: int) -> dict:
        """Execute an allowlisted engine formatting command."""
        return self.send({"cmd": "exec", "bcm": bcm})

    def repaint(self) -> None:
        """Force a complete repaint of the focused application view."""
        self.send({"cmd": "repaint"})

    def native_menu(self) -> dict:
        """Return the live AppKit main-menu structure (headed runs only)."""
        return self.send({"cmd": "native_menu", "action": "snapshot"})

    def invoke_native_menu(self, path: str) -> None:
        """Invoke an AppKit menu item such as ``Edit/Undo`` by title."""
        self.send({"cmd": "native_menu", "action": "invoke", "text": path})

    def wait_idle(self) -> None:
        self.send({"cmd": "wait_idle"})

    def key(self, key: str, mods: str = "", action: str = "press") -> None:
        self.send({"cmd": "key", "key": key, "mods": mods, "action": action})

    def type_text(self, text: str) -> None:
        self.send({"cmd": "text", "text": text})

    def click(self, x: int, y: int, button: str = "left",
              action: str = "click") -> None:
        self.send({"cmd": "mouse", "x": x, "y": y, "button": button,
                   "action": action})

    def wheel(self, notches: int) -> None:
        """Send signed vertical wheel notches at the current pointer."""
        self.send({"cmd": "mouse", "y": notches, "action": "wheel"})

    def screenshot(self, path: str | Path) -> Path:
        path = Path(path).absolute()
        path.parent.mkdir(parents=True, exist_ok=True)
        self.wait_idle()
        self.send({"cmd": "screenshot", "path": str(path)})
        return path
