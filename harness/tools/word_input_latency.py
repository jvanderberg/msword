#!/usr/bin/env python3
"""Exercise sustained editing and bound input-to-settled-state latency."""

from __future__ import annotations

import argparse
import statistics
import sys
import time
from pathlib import Path

HARNESS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HARNESS))

from word_harness.driver import WordDriver


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--batches", type=int, default=40)
    parser.add_argument("--max-p95-ms", type=float, default=500.0)
    args = parser.parse_args()
    if args.batches < 5:
        parser.error("--batches must be at least 5")

    driver = WordDriver(args.binary.resolve(), headless=True)
    durations: list[float] = []
    expected = 0
    try:
        driver.start()
        for index in range(args.batches):
            token = f"{index:02d}-abcdefghij "
            started = time.monotonic()
            driver.type_text(token)
            driver.wait_idle()
            durations.append((time.monotonic() - started) * 1000.0)
            expected += len(token)
        state = driver.state()
        driver.ping()
    finally:
        driver.stop()

    if not state["fIns"] or state["cpFirst"] != state["cpLim"]:
        raise AssertionError(f"expected a collapsed insertion caret; state={state}")
    if state["cpFirst"] < expected:
        raise AssertionError(
            f"settled caret CP {state['cpFirst']}, expected at least {expected}; "
            f"state={state}")
    ordered = sorted(durations)
    p95 = ordered[max(0, int(len(ordered) * 0.95) - 1)]
    if p95 > args.max_p95_ms:
        raise AssertionError(
            f"input p95 {p95:.1f}ms exceeds {args.max_p95_ms:.1f}ms; "
            f"median={statistics.median(durations):.1f}ms "
            f"max={max(durations):.1f}ms")
    print(f"PASS batches={args.batches} chars={expected} "
          f"median_ms={statistics.median(durations):.1f} p95_ms={p95:.1f} "
          f"max_ms={max(durations):.1f}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
