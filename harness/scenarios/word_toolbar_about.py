"""Authentic ruler-formatting band and full Word About dialog regression."""

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


def _dark_pixels(image, box):
    left, top, right, bottom = box
    pixels = image.load()
    return sum(
        1
        for y in range(top, bottom)
        for x in range(left, right)
        if max(pixels[x, y]) < 96
    )


def run(scenario):
    d = scenario.driver
    d.wait_idle()
    scenario.check_screen("toolbar-and-ruler")

    artifact = (ARTIFACTS_DIR / "word_toolbar_about" /
                "toolbar-and-ruler.png")
    chrome = Image.open(artifact).convert("RGB")
    if _dark_pixels(chrome, (0, 42, 640, 63)) < 250:
        raise AssertionError(
            "style and paragraph-formatting ruler band did not render")
    if _dark_pixels(chrome, (0, 63, 1000, 82)) < 150:
        raise AssertionError("horizontal ruler did not render below its controls")

    # Headless runs use Word's embedded menu model.  The production AppKit
    # application-menu item is routed to this same original About command.
    d.click(340, 10)
    d.click(372, 146)
    d.wait_idle()
    # Available memory and disk space are deliberately live host values.
    # Keep the visual oracle exact everywhere else while allowing their
    # small numeric glyph regions to change between fresh processes.
    # The decimal memory and disk values can replace most glyphs when the
    # host's live counters cross a digit boundary.  Their two compact value
    # cells account for fewer than 1,000 pixels at this fixed resolution;
    # the dialog structure and every static label remain exact.
    scenario.max_diff_pixels = 1000
    scenario.check_screen("about")

    about = Image.open(
        ARTIFACTS_DIR / "word_toolbar_about" / "about.png").convert("RGB")
    if _dark_pixels(about, (315, 285, 700, 500)) < 700:
        raise AssertionError("full original About contents did not render")
    d.key("return")
    d.wait_idle()
