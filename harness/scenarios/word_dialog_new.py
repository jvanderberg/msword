"""File > New dialog via menu clicks: open, check, Escape to cancel, and
assert the screen returns pixel-exactly to the pre-dialog capture.

Coordinates measured from 1024x768 goldens: "File" menu-bar label centers
at (17,9); with the File menu open, the "New..." item sits at (30,28)
(harness/goldens/word_menus/file-menu.png).
"""

import time

from PIL import Image, ImageChops

from word_harness.scenario import ARTIFACTS_DIR

FILE_MENU = (17, 9)
FILE_NEW_ITEM = (30, 28)


def _settle(scenario, tries=10, delay=0.2):
    """The dialog's buttons appear asynchronously (wait_idle returns before
    the Cancel button is created). Poll until two consecutive captures are
    pixel-identical."""
    d = scenario.driver
    path = ARTIFACTS_DIR / scenario.name / "settle.raw.bmp"
    prev = None
    for _ in range(tries):
        d.screenshot(path)
        cur = Image.open(path).convert("RGB")
        if prev is not None and \
                ImageChops.difference(prev, cur).getbbox() is None:
            break
        prev = cur
        time.sleep(delay)
    path.unlink(missing_ok=True)


def _capture(scenario, label):
    path = ARTIFACTS_DIR / scenario.name / f"{label}.raw.bmp"
    scenario.driver.screenshot(path)
    img = Image.open(path).convert("RGB")
    path.unlink()
    return img


def run(scenario):
    d = scenario.driver

    before = _capture(scenario, "pre-dialog")

    d.click(*FILE_MENU)
    d.click(*FILE_NEW_ITEM)
    _settle(scenario)
    scenario.check_screen("new-dialog")

    d.key("escape")
    _settle(scenario)  # uncover repaint may take a beat
    after = _capture(scenario, "post-cancel")
    bbox = ImageChops.difference(before, after).getbbox()
    if bbox is not None:
        raise AssertionError(
            f"screen after cancelling New dialog differs from pre-dialog "
            f"screen (diff bbox {bbox})")
    scenario.check_screen("after-cancel")
