#!/usr/bin/env python3
"""Repeated ordinary Saves in one WORD1 process, then fresh-process verify.

This complements word_soak.py: the soak restarts on every Save, while this
regression keeps the live FCB/page cache and document identity across enough
growth to cross several 512-byte disk-page boundaries.
"""

from __future__ import annotations

import argparse
import statistics
import sys
import time
from pathlib import Path

HARNESS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HARNESS))

from word_harness.driver import WordDriver

FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
FILE_SAVE = (35, 82)
FILE_SAVE_AS = (40, 101)


def menu_command(driver: WordDriver, command: tuple[int, int]) -> None:
    driver.click(*FILE_MENU)
    driver.wait_idle()
    driver.click(*command)
    driver.wait_idle()


def wait_for_file(path: Path, timeout: float = 8.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if path.exists() and path.stat().st_size > 512:
            return
        time.sleep(0.05)
    raise AssertionError(f"Save As did not create {path}")


def run(binary: Path, document: Path, saves: int,
        log_dir: Path | None) -> None:
    document.unlink(missing_ok=True)
    writer_log = log_dir / "writer.log" if log_dir else None
    verifier_log = log_dir / "verifier.log" if log_dir else None
    writer = WordDriver(binary, headless=True, startup_timeout=20,
                        output_path=writer_log)
    expected_chars = 0
    sizes: list[int] = []
    durations: list[float] = []
    try:
        writer.start()
        seed = "SAME-PROCESS-SAVE"
        writer.type_text(seed)
        expected_chars += len(seed)
        writer.wait_idle()
        menu_command(writer, FILE_SAVE_AS)
        writer.type_text(str(document))
        writer.key("return")
        wait_for_file(document)
        writer.wait_idle()
        writer.ping()

        for index in range(saves):
            # Distinct, readily countable payload.  Eighty characters per
            # iteration drives both document text and serialized structures
            # through several 512-byte pages without making the test slow.
            token = f"\n{index:03d}:" + ("abcdefghijklmnopqrstuvwxyz" * 3)
            writer.type_text(token)
            expected_chars += len(token)
            writer.wait_idle()
            started = time.monotonic()
            menu_command(writer, FILE_SAVE)
            writer.ping()
            elapsed = time.monotonic() - started
            size = document.stat().st_size
            durations.append(elapsed)
            sizes.append(size)
            print(f"save {index:03d}: chars={expected_chars} bytes={size} "
                  f"seconds={elapsed:.3f}", flush=True)
    finally:
        writer.stop()

    if not sizes:
        raise AssertionError("no ordinary Save iterations ran")
    page_span = (max(sizes) // 512) - (min(sizes) // 512)
    if page_span < 2:
        raise AssertionError(
            f"file growth crossed only {page_span} 512-byte boundaries: "
            f"min={min(sizes)} max={max(sizes)}")

    verifier = WordDriver(binary, headless=True, startup_timeout=20,
                          output_path=verifier_log)
    try:
        verifier.start()
        menu_command(verifier, FILE_OPEN)
        verifier.type_text(str(document))
        verifier.key("return")
        verifier.wait_idle()
        verifier.ping()
        verifier.key("a", mods="ctrl")
        verifier.wait_idle()
        state = verifier.state()
        persisted = state["cpLim"] - state["cpFirst"]
        if persisted < expected_chars:
            raise AssertionError(
                f"fresh reopen extent {persisted}, expected at least "
                f"{expected_chars}; state={state}")
    finally:
        verifier.stop()

    print(f"PASS saves={saves} chars={expected_chars} bytes={sizes[-1]} "
          f"page_span={page_span} median_seconds="
          f"{statistics.median(durations):.3f} "
          f"max_seconds={max(durations):.3f}")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--document", type=Path,
                        default=Path("/private/tmp/word-same-process-save.doc"))
    parser.add_argument("--saves", type=int, default=24)
    parser.add_argument("--log-dir", type=Path)
    args = parser.parse_args()
    if args.saves < 1:
        parser.error("--saves must be positive")
    run(args.binary.resolve(), args.document, args.saves, args.log_dir)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
