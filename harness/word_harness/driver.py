"""Client for the Word macOS port driver protocol.

Launches the app with WORD_DRIVER_SOCKET set, connects, and exposes
user-level actions (type, click, key) plus screenshot capture.
"""

from __future__ import annotations

import json
import os
import socket
import subprocess
import tempfile
import time
from pathlib import Path


class DriverError(RuntimeError):
    pass


class WordDriver:
    def __init__(self, binary: str | Path, headless: bool = True,
                 startup_timeout: float = 15.0, env: dict | None = None):
        self.binary = str(binary)
        self.headless = headless
        self.startup_timeout = startup_timeout
        self.extra_env = env or {}
        self.process: subprocess.Popen | None = None
        self.sock: socket.socket | None = None
        self._recv_buffer = b""
        self.socket_path = os.path.join(
            tempfile.mkdtemp(prefix="word-driver-"), "driver.sock")

    # -- lifecycle -----------------------------------------------------

    def start(self) -> "WordDriver":
        env = dict(os.environ)
        env["WORD_DRIVER_SOCKET"] = self.socket_path
        if self.headless:
            env["WORD_HEADLESS"] = "1"
        env.update(self.extra_env)
        self.process = subprocess.Popen(
            [self.binary], env=env,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        deadline = time.time() + self.startup_timeout
        last_error: Exception | None = None
        while time.time() < deadline:
            if self.process.poll() is not None:
                out = (self.process.stdout.read() or b"").decode(
                    "utf-8", "replace")
                raise DriverError(
                    f"app exited during startup (rc={self.process.returncode}):"
                    f"\n{out}")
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
        raise DriverError(f"could not connect to driver socket: {last_error}")

    def stop(self) -> None:
        if self.sock is not None:
            try:
                self.send({"cmd": "quit"})
            except OSError:
                pass
            self.sock.close()
            self.sock = None
        if self.process is not None:
            try:
                self.process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
            self.process = None

    def __enter__(self) -> "WordDriver":
        return self.start()

    def __exit__(self, *exc) -> None:
        self.stop()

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

    # -- user actions --------------------------------------------------

    def ping(self) -> dict:
        return self.send({"cmd": "ping"})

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

    def screenshot(self, path: str | Path) -> Path:
        path = Path(path).absolute()
        path.parent.mkdir(parents=True, exist_ok=True)
        self.wait_idle()
        self.send({"cmd": "screenshot", "path": str(path)})
        return path
