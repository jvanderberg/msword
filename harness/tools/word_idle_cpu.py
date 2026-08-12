#!/usr/bin/env python3
"""Fail if an otherwise idle WORD1 process returns to a busy-spin loop."""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
import time
from pathlib import Path

HARNESS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HARNESS))

from word_harness.driver import WordDriver


def process_cpu_seconds(pid: int) -> float:
    value = subprocess.check_output(
        ["/bin/ps", "-p", str(pid), "-o", "time="], text=True).strip()
    match = re.fullmatch(r"(?:(\d+)-)?(?:(\d+):)?(\d+):(\d+(?:\.\d+)?)",
                         value)
    if match is None:
        raise AssertionError(f"cannot parse ps CPU time {value!r}")
    days, hours, minutes, seconds = match.groups(default="0")
    return (int(days) * 86400 + int(hours) * 3600 + int(minutes) * 60 +
            float(seconds))


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--seconds", type=float, default=4.0)
    parser.add_argument("--max-percent", type=float, default=20.0)
    args = parser.parse_args()
    if args.seconds < 1.0:
        parser.error("--seconds must be at least 1")
    if not 0.0 < args.max_percent <= 100.0:
        parser.error("--max-percent must be in (0, 100]")

    driver = WordDriver(args.binary.resolve(), headless=True)
    try:
        driver.start()
        driver.wait_idle()
        assert driver.process is not None
        pid = driver.process.pid
        cpu_start = process_cpu_seconds(pid)
        wall_start = time.monotonic()
        time.sleep(args.seconds)
        wall_elapsed = time.monotonic() - wall_start
        cpu_elapsed = process_cpu_seconds(pid) - cpu_start
        driver.ping()  # Low CPU must not come at the cost of a wedged pump.
    finally:
        driver.stop()

    percent = max(0.0, cpu_elapsed) / wall_elapsed * 100.0
    if percent > args.max_percent:
        raise AssertionError(
            f"idle CPU {percent:.1f}% exceeds {args.max_percent:.1f}% "
            f"({cpu_elapsed:.2f}s CPU / {wall_elapsed:.2f}s wall)")
    print(f"PASS idle_cpu={percent:.1f}% cpu_seconds={cpu_elapsed:.2f} "
          f"wall_seconds={wall_elapsed:.2f} pid={pid}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
