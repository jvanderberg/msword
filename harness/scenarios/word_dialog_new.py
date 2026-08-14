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

    # Startup may expose the editor before Word's lower-priority status-line
    # cache has completed its first pass.
    d.wait_idle()
    before = _capture(scenario, "pre-dialog")

    d.click(*FILE_MENU)
    d.click(*FILE_NEW_ITEM)
    _settle(scenario)
    scenario.check_screen("new-dialog")

    d.key("escape")
    _settle(scenario)  # uncover repaint may take a beat
    after = _capture(scenario, "post-cancel")
    bbox = ImageChops.difference(before, after).getbbox()
    # The caret timer is intentionally independent of modal-dialog lifetime.
    # Permit only its exact two-pixel insertion rectangle to change; any
    # dialog/chrome/document residue remains a hard pixel failure.
    # Both restored toolbar rows place the document insertion point here in
    # the current 1024x768 layout.  Keep this exact: a popup-region difference
    # must never be mistaken for the caret blink.
    caret_rect = (23, 100, 25, 114)
    caret_only = (bbox is not None and
                  bbox[0] >= caret_rect[0] and bbox[1] >= caret_rect[1] and
                  bbox[2] <= caret_rect[2] and bbox[3] <= caret_rect[3])
    if bbox is not None and not caret_only:
        raise AssertionError(
            f"screen after cancelling New dialog differs from pre-dialog "
            f"screen (diff bbox {bbox})")
    # The golden may contain the opposite phase of the same 2x14 caret. The
    # pre/post comparison above has already proved that no other pixels differ.
    prior_limit = scenario.max_diff_pixels
    scenario.max_diff_pixels = 28
    try:
        scenario.check_screen("after-cancel")
    finally:
        scenario.max_diff_pixels = prior_limit
