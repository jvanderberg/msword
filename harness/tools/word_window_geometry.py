#!/usr/bin/env python3
"""Exercise common-dialog window geometry through Word's real Save As path."""

from __future__ import annotations

import sys
import time
from pathlib import Path

HARNESS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HARNESS))

from word_harness.driver import WordDriver


def main() -> int:
    binary = (Path(sys.argv[1]) if len(sys.argv) > 1 else
              Path("build/macos/WORD1")).resolve()
    document = Path("/private/tmp/word-window-geometry.doc")
    output = Path("/private/tmp/word-window-geometry.log")
    document.unlink(missing_ok=True)
    output.unlink(missing_ok=True)

    driver = WordDriver(binary, headless=True, output_path=output)
    try:
        driver.start()
        driver.type_text("WINDOW GEOMETRY")
        driver.wait_idle()
        driver.click(17, 9)       # File
        driver.wait_idle()
        driver.click(40, 101)     # Save As
        driver.wait_idle()
        driver.type_text(str(document))
        driver.key("return")
        deadline = time.monotonic() + 8.0
        while time.monotonic() < deadline:
            if document.exists() and document.stat().st_size > 512:
                break
            time.sleep(0.05)
        else:
            raise AssertionError("Save As did not create a native document")
        driver.wait_idle()
        driver.ping()
    finally:
        driver.stop()
        document.unlink(missing_ok=True)

    trace = output.read_text(errors="replace")
    if "[stub] AdjustWindowRectEx" in trace:
        raise AssertionError("Save As used the AdjustWindowRectEx fallback")
    print("PASS Save As uses backend-safe window geometry semantics")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
