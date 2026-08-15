"""Ribbon font and point-size dropdown mouse-selection regression."""

from PIL import Image, ImageChops

from word_harness.scenario import ARTIFACTS_DIR


FONT_ARROW = (195, 15)
INSTALLED_FONT_ROW = (100, 70)
SIZE_ARROW = (300, 15)
SIZE_14_ROW = (270, 116)


def _capture(driver, name):
    path = ARTIFACTS_DIR / "word_ribbon_dropdowns" / f"{name}.bmp"
    driver.screenshot(path)
    return Image.open(path).convert("RGB")


def run(scenario):
    driver = scenario.driver
    before = _capture(driver, "before")

    driver.click(*FONT_ARROW)
    opened = _capture(driver, "font-open")
    # The popup occupies the document area below the ribbon.  This comparison
    # caught the original bug: the LISTBOX existed and captured the mouse but
    # was rejected as occluded, leaving this entire region unchanged.
    popup_region = (52, 44, 204, 192)
    if ImageChops.difference(
            before.crop(popup_region), opened.crop(popup_region)).getbbox() is None:
        raise AssertionError("font dropdown popup did not render")

    driver.click(*INSTALLED_FONT_ROW)
    driver.wait_idle()
    selected = _capture(driver, "font-selected")
    font_field = (52, 5, 188, 25)
    if ImageChops.difference(
            before.crop(font_field), selected.crop(font_field)).getbbox() is None:
        raise AssertionError("font dropdown selection did not update its field")

    driver.click(*SIZE_ARROW)
    size_opened = _capture(driver, "size-open")
    size_popup = (254, 44, 310, 240)
    if ImageChops.difference(
            selected.crop(size_popup), size_opened.crop(size_popup)).getbbox() is None:
        raise AssertionError("font-size dropdown popup did not render")

    driver.click(*SIZE_14_ROW)
    driver.wait_idle()
    driver.type_text("X")
    driver.wait_idle()
    props = driver.props(0)
    if props["fontSizeHalfPoints"] != 28:
        raise AssertionError(
            "font-size dropdown did not apply 14 points: "
            f"{props['fontSizeHalfPoints']} half-points")
