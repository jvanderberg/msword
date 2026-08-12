#!/usr/bin/env python3
"""Repeated edit/save/reopen/menu/input soak for the macOS Word port.

Usage:
  python3 harness/tools/word_soak.py --binary build/macos/WORD1 --cycles 20

Each cycle uses a fresh process, validates the complete reopened document via
Ctrl+A and the engine selection bridge, appends rapid text, replaces a held-
Shift selection, invokes unavailable Help, and performs ordinary Save.
Set WORD_SOAK_CYCLES to choose a default cycle count in CI.
"""

from __future__ import annotations

import argparse
import os
import statistics
import sys
import time
from pathlib import Path

HARNESS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HARNESS))

from word_harness.driver import DriverError, WordDriver

FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
FILE_SAVE = (35, 82)
FILE_SAVE_AS = (40, 101)
HELP_MENU = (341, 9)


def wait_for_file(path: Path, timeout: float = 8.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if path.exists() and path.stat().st_size > 512:
            return
        time.sleep(0.05)
    raise AssertionError(f"Save As did not create {path}")


def menu_command(driver: WordDriver, menu: tuple[int, int],
                 command: tuple[int, int]) -> None:
    driver.click(*menu)
    driver.wait_idle()
    driver.click(*command)
    driver.wait_idle()


def open_document(driver: WordDriver, path: Path) -> None:
    menu_command(driver, FILE_MENU, FILE_OPEN)
    driver.type_text(str(path))
    driver.key("return")
    driver.wait_idle()
    driver.ping()


def save_as(driver: WordDriver, path: Path) -> None:
    menu_command(driver, FILE_MENU, FILE_SAVE_AS)
    driver.type_text(str(path))
    driver.key("return")
    wait_for_file(path)
    driver.wait_idle()
    driver.ping()


def select_complete_document(driver: WordDriver) -> dict:
    driver.key("a", mods="ctrl")
    driver.wait_idle()
    state = driver.state()
    driver.key("right")  # collapse a forward Ctrl+A selection at its end
    driver.wait_idle()
    return state


def run(binary: Path, cycles: int, document: Path, stall_trace: bool,
        log_dir: Path | None) -> None:
    document.unlink(missing_ok=True)
    expected = "SOAK"
    previous_extent = None
    previous_growth = 0
    cycle_seconds = []
    for cycle in range(cycles):
        cycle_started = time.monotonic()
        phase = "startup"
        driver = WordDriver(
            binary, headless=True, startup_timeout=20,
            env={"WB_STALL_TRACE": "1"} if stall_trace else None,
            output_path=(log_dir / f"cycle-{cycle:03d}.log")
            if log_dir is not None else None)
        try:
            driver.start()
            if cycle == 0:
                phase = "initial edit/save-as"
                driver.type_text(expected)
                driver.wait_idle()
                save_as(driver, document)
            else:
                phase = "open"
                open_document(driver, document)

            phase = "reopen validation"
            selected_all = select_complete_document(driver)
            actual = selected_all["cpLim"] - selected_all["cpFirst"]
            # Internal CPs include protected terminal section/paragraph marks,
            # whose count can change when a native file is rewritten.  The
            # persisted user text must nevertheless grow by at least the exact
            # token appended during the preceding cycle.
            if (previous_extent is not None and
                    actual < previous_extent + previous_growth):
                raise AssertionError(
                    f"cycle {cycle}: reopened extent {actual}, expected at "
                    f"least {previous_extent + previous_growth}; "
                    f"state={selected_all}")
            previous_extent = actual
            token = f"-{cycle:03d}-abcdefghijklmnopqrstuvwxyz"
            previous_growth = len(token)
            phase = "rapid edit"
            driver.type_text(token)
            expected += token
            driver.wait_idle()

            phase = "selection replacement"
            driver.key("shift", action="down")
            driver.key("left")
            driver.key("left")
            driver.key("left")
            driver.key("shift", action="up")
            driver.wait_idle()
            state = driver.state()
            if state["cpLim"] - state["cpFirst"] != 3:
                raise AssertionError(
                    f"cycle {cycle}: bad Shift selection: {state}")
            driver.type_text("XYZ")
            expected = expected[:-3] + "XYZ"
            driver.wait_idle()

            phase = "unsupported Help"
            menu_command(driver, HELP_MENU, (343, 27))
            driver.ping()
            phase = "ordinary Save: open File menu"
            driver.click(*FILE_MENU)
            driver.wait_idle()
            phase = "ordinary Save: dispatch Save"
            driver.click(*FILE_SAVE)
            driver.wait_idle()
            phase = "ordinary Save: post-save ping"
            driver.ping()
            elapsed = time.monotonic() - cycle_started
            cycle_seconds.append(elapsed)
            print(f"cycle {cycle:03d}: chars={len(expected)} "
                  f"bytes={document.stat().st_size} seconds={elapsed:.3f}",
                  flush=True)
        except (DriverError, BrokenPipeError, OSError):
            process = driver.process
            rc = process.poll() if process is not None else None
            output = ""
            if process is not None and process.stdout is not None and rc is not None:
                output = (process.stdout.read() or b"").decode(
                    "utf-8", "replace")
            elif log_dir is not None:
                log_path = log_dir / f"cycle-{cycle:03d}.log"
                if log_path.exists():
                    output = log_path.read_text(errors="replace")
            raise RuntimeError(
                f"cycle {cycle} phase={phase}: WORD1 connection lost; "
                f"returncode={rc}\n"
                f"--- WORD1 output ---\n{output}")
        finally:
            driver.stop()

    ordered = sorted(cycle_seconds)
    p95 = ordered[min(len(ordered) - 1,
                      max(0, int(len(ordered) * 0.95) - 1))]
    first_window = statistics.mean(cycle_seconds[:min(5, cycles)])
    last_window = statistics.mean(cycle_seconds[-min(5, cycles):])
    print(f"PASS cycles={cycles} chars={len(expected)} "
          f"bytes={document.stat().st_size} "
          f"median_seconds={statistics.median(cycle_seconds):.3f} "
          f"p95_seconds={p95:.3f} first5_seconds={first_window:.3f} "
          f"last5_seconds={last_window:.3f}")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument(
        "--cycles", type=int,
        default=int(os.environ.get("WORD_SOAK_CYCLES", "20")))
    parser.add_argument(
        "--document", type=Path,
        default=Path("/private/tmp/word-long-soak.doc"))
    parser.add_argument("--stall-trace", action="store_true",
                        help="enable narrow driver/pump/wait-idle tracing")
    parser.add_argument("--log-dir", type=Path,
                        help="persist each WORD1 process's combined output")
    args = parser.parse_args()
    run(args.binary.resolve(), args.cycles, args.document, args.stall_trace,
        args.log_dir)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
