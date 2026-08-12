#!/usr/bin/env python3
"""Exercise Word text copy/paste through the real macOS pasteboard."""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path


HARNESS_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HARNESS_DIR))

from word_harness.driver import WordDriver  # noqa: E402


def document_length(driver: WordDriver) -> int:
    driver.key("a", mods="ctrl")
    driver.wait_idle()
    state = driver.state()
    if state["fIns"] != 0:
        raise AssertionError(f"Select All did not select a range: {state}")
    length = state["cpLim"] - state["cpFirst"]
    driver.key("end")
    return length


def macos_clipboard_write(text: str) -> None:
    subprocess.run(["pbcopy"], input=text, text=True, check=True)


def macos_clipboard_read() -> str:
    return subprocess.run(
        ["pbpaste"], text=True, check=True, capture_output=True
    ).stdout


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument(
        "--log", type=Path, default=Path("/tmp/word-host-clipboard.log")
    )
    args = parser.parse_args()

    external_text = "macOS-pasteboard-to-Word-314159"
    baseline_text = "Word-to-macOS-pasteboard-271828"

    original_clipboard = macos_clipboard_read()
    try:
        macos_clipboard_write(external_text)
        with WordDriver(
            args.binary, headless=False, output_path=args.log
        ) as driver:
            initial_length = document_length(driver)
            driver.key("v", mods="ctrl")
            pasted_length = document_length(driver)
            if pasted_length - initial_length != len(external_text):
                raise AssertionError(
                    "external paste changed document length by "
                    f"{pasted_length - initial_length}, expected "
                    f"{len(external_text)}"
                )

            # Replace the imported text so the export assertion is independent
            # of any newline/EOP convention in Word's empty document.
            driver.key("a", mods="ctrl")
            driver.type_text(baseline_text)
            driver.key("a", mods="ctrl")
            driver.key("c", mods="ctrl")
            driver.wait_idle()

            exported = macos_clipboard_read()
            if not exported.startswith(baseline_text) or exported[
                len(baseline_text):
            ].strip():
                raise AssertionError(
                    f"Word exported {exported!r}, expected {baseline_text!r} "
                    "plus at most its selected final paragraph mark"
                )
    finally:
        macos_clipboard_write(original_clipboard)

    print(
        "word_host_clipboard: PASS "
        "(macOS pasteboard -> Word and Word -> macOS pasteboard)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
