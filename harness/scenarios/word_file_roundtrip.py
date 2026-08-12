"""Save a native document and reopen it through the real file dialogs.

This deliberately restarts Word between Save As and Open.  It catches both
file-cache/flush bugs and serialization bugs that an in-process check misses.

Run with:
  python3 harness/run_tests.py --binary build/macos/WORD1 \
      --only word_file_roundtrip
"""

from __future__ import annotations

import time
from pathlib import Path

from word_harness.driver import WordDriver


FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
FILE_SAVE = (35, 82)
FILE_SAVE_AS = (40, 101)
SENTINEL = "FIB CROSS PAGE ROUNDTRIP"
ROUNDTRIP_PATH = Path("/private/tmp/word-file-roundtrip.doc")


def _wait_for_file(path: Path, timeout: float = 5.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if path.exists() and path.stat().st_size > 512:
            return
        time.sleep(0.05)
    raise AssertionError(f"Save As did not create {path}")


def run(scenario):
    original = scenario.driver
    ROUNDTRIP_PATH.unlink(missing_ok=True)

    original.type_text(SENTINEL)
    original.wait_idle()

    # A cancelled common dialog must return keyboard focus to the exact
    # document pane, not merely reactivate the top-level application window.
    original.click(*FILE_MENU)
    original.wait_idle()
    original.click(*FILE_OPEN)
    original.wait_idle()
    original.key("escape")
    original.wait_idle()
    original.type_text("?")

    original.click(*FILE_MENU)
    original.wait_idle()
    original.click(*FILE_SAVE_AS)
    original.wait_idle()
    original.type_text(str(ROUNDTRIP_PATH))
    original.key("return")
    _wait_for_file(ROUNDTRIP_PATH)

    # A successful copy is insufficient: the historical failure crashed on
    # the first repaint after Save As.  Exercise that repaint and the normal
    # Save command before restarting.
    original.wait_idle()
    original.ping()
    original.type_text("!")
    original.wait_idle()
    original.click(*FILE_MENU)
    original.wait_idle()
    original.click(*FILE_SAVE)
    original.wait_idle()
    original.ping()
    original.stop()

    reopened = WordDriver(
        original.binary,
        headless=original.headless,
        startup_timeout=original.startup_timeout,
        env=original.extra_env,
    )
    try:
        reopened.start()
        reopened.click(*FILE_MENU)
        reopened.wait_idle()
        reopened.click(*FILE_OPEN)
        reopened.wait_idle()
        reopened.type_text(str(ROUNDTRIP_PATH))
        reopened.key("return")
        reopened.wait_idle()
        opened = reopened.state()
        expected_extent = len(SENTINEL) + 2  # '?' before Save As, '!' before Save
        if opened["docCpMac"] < expected_extent:
            raise AssertionError(
                "wait_idle returned before File Open installed the document: "
                f"docCpMac={opened['docCpMac']}, expected at least "
                f"{expected_extent}; state={opened}")

        # Prove accepted-dialog focus restoration through document semantics:
        # append Q, select it with held Shift+Left, and replace it with Z.
        reopened.key("end")
        reopened.type_text("Q")
        reopened.key("shift", action="down")
        reopened.key("left")
        reopened.key("shift", action="up")
        reopened.type_text("Z")
        reopened.wait_idle()
        reopened.ping()

        # Use the ordinary Scenario golden machinery, but point it at the
        # fresh process only for this checkpoint.
        scenario.driver = reopened
        scenario.check_screen("reopened")

        # Opening File after a native document reload exercises SetAppMenu's
        # dynamic recent-file cache.  Its 0xfffd marker is a signed Win16
        # pseudo-command, never a byte offset into the symbol table. Keep this
        # after the visual checkpoint so menu focus/caret blink cannot perturb
        # an otherwise unrelated golden.
        reopened.click(*FILE_MENU)
        reopened.wait_idle()
        reopened.key("escape")
        reopened.wait_idle()
        reopened.ping()
    finally:
        scenario.driver = original
        reopened.stop()
        ROUNDTRIP_PATH.unlink(missing_ok=True)
