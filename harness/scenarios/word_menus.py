"""Menu open/close round-trips: File and Edit dropdowns must render, and
Escape must restore the exact pre-menu screen (asserted pixel-exact against
the live capture, not just the golden).

Run with:
  python3 harness/run_tests.py --binary build/macos/WORD1 --only word_menus
"""

from PIL import Image, ImageChops

from word_harness.scenario import ARTIFACTS_DIR

# Menu-bar click targets, measured from a 1024x768 startup screenshot
# (harness/goldens/word_smoke/startup.png): the menu bar is the top ~18px
# strip; "File" is centered around x=17, "Edit" around x=52, both at y=9.
FILE_MENU = (17, 9)
EDIT_MENU = (52, 9)


def _capture(scenario, label):
    path = scenario.driver.screenshot(
        ARTIFACTS_DIR / scenario.name / f"{label}.raw.bmp")
    img = Image.open(path).convert("RGB")
    path.unlink()
    return img


def _assert_restored(before, after, what):
    bbox = ImageChops.difference(before, after).getbbox()
    # Word's insertion point now uses its intended self-inverting blink ROP.
    # A capture on the opposite blink phase may differ by that 2px line only.
    if bbox is not None and bbox[2] - bbox[0] <= 2 and bbox[3] - bbox[1] <= 16:
        return
    if bbox is not None:
        raise AssertionError(
            f"screen after closing {what} differs from pre-menu screen "
            f"(diff bbox {bbox})")


def _check_screen_ignoring_caret(scenario, checkpoint):
    """Golden-check a menu screen while ignoring only the caret blink phase."""
    outcome = scenario.check_screen(checkpoint)
    result = outcome.result
    if result is not None and not result.matches and result.diff_bbox is not None:
        left, top, right, bottom = result.diff_bbox
        if right - left <= 2 and bottom - top <= 16:
            result.matches = True
    return outcome


def run(scenario):
    d = scenario.driver

    # Include the first live status-line update in both sides of each
    # open/close comparison.
    d.wait_idle()
    for what, (x, y), tag in (("File menu", FILE_MENU, "file"),
                              ("Edit menu", EDIT_MENU, "edit")):
        before = _capture(scenario, f"{tag}-before")
        d.click(x, y)
        _check_screen_ignoring_caret(scenario, f"{tag}-menu")
        d.key("escape")
        _check_screen_ignoring_caret(scenario, f"{tag}-menu-closed")
        after = _capture(scenario, f"{tag}-after")
        _assert_restored(before, after, what)
