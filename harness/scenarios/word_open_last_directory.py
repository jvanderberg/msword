"""File > Open remembers directories that were visited or used successfully."""

from __future__ import annotations

import shutil
import tempfile
from pathlib import Path


FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
REPO = Path(__file__).resolve().parents[2]


def _open_dialog(driver):
    driver.click(*FILE_MENU)
    driver.wait_idle()
    driver.click(*FILE_OPEN)
    driver.wait_idle()


def _replace_edit_text(driver, text: str):
    # The compatibility edit is append-oriented. Clear any filename inherited
    # from the current document before entering the next path or basename.
    for _ in range(128):
        driver.key("backspace")
    driver.type_text(text)


def _open_basename(driver, basename: str):
    _open_dialog(driver)
    _replace_edit_text(driver, basename)
    driver.key("return")
    driver.wait_idle()
    state = driver.state()
    if state["focusClass"] != "OpusWwd" or state["docCpMac"] < 20:
        raise AssertionError(
            f"Open did not resolve {basename!r} in the remembered directory: "
            f"{state}")


def run(scenario):
    driver = scenario.driver
    root = Path(tempfile.mkdtemp(prefix="word-open-dir-", dir="/private/tmp"))
    visited = root / "visited"
    used = root / "used"
    visited.mkdir()
    used.mkdir()
    try:
        shutil.copyfile(REPO / "src/OpusProg/README.DOC",
                        visited / "visited.doc")
        shutil.copyfile(REPO / "src/OpusProg/techref.doc",
                        used / "used-absolute.doc")
        shutil.copyfile(REPO / "src/OpusProg/README.DOC",
                        used / "used-relative.doc")

        # Successfully navigate to a directory, cancel, then prove the next
        # Open starts there by accepting only a basename.
        _open_dialog(driver)
        _replace_edit_text(driver, str(visited))
        driver.key("return")
        driver.key("escape")
        driver.wait_idle()

        # A nonexistent typed directory is rejected in place and must not
        # displace the last location that was actually visited.
        _open_dialog(driver)
        _replace_edit_text(driver, str(root / "does-not-exist"))
        driver.key("return")
        driver.key("escape")
        driver.wait_idle()
        _open_basename(driver, "visited.doc")

        # A successful absolute Open updates the remembered directory too,
        # even though Word replaces the CAB path with a staging-file alias.
        _open_dialog(driver)
        _replace_edit_text(driver, str(used / "used-absolute.doc"))
        driver.key("return")
        driver.wait_idle()
        _open_basename(driver, "used-relative.doc")
    finally:
        shutil.rmtree(root, ignore_errors=True)
