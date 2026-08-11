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
    if bbox is not None:
        raise AssertionError(
            f"screen after closing {what} differs from pre-menu screen "
            f"(diff bbox {bbox})")


def run(scenario):
    d = scenario.driver

    for what, (x, y), tag in (("File menu", FILE_MENU, "file"),
                              ("Edit menu", EDIT_MENU, "edit")):
        before = _capture(scenario, f"{tag}-before")
        d.click(x, y)
        scenario.check_screen(f"{tag}-menu")
        d.key("escape")
        scenario.check_screen(f"{tag}-menu-closed")
        after = _capture(scenario, f"{tag}-after")
        _assert_restored(before, after, what)
