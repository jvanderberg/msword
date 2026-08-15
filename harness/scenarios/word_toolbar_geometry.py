"""Toolbar rows reserve complete native-control height at Retina density.

This deliberately does not compare against a blessed screenshot.  It checks
the live toolbar/ruler boundaries and the clear pixels below both combo rows,
so reblessing a clipped image cannot make the regression pass.
"""

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


FACE = (192, 192, 192)
WHITE = (255, 255, 255)


def _all_color(image, y, color, left=0, right=1009):
    return all(image.getpixel((x, y)) == color for x in range(left, right))


def run(scenario):
    driver = scenario.driver
    # Headless mode deliberately retains the 21-pixel classic menu strip;
    # this regression describes the native-menu packaged application.
    if driver.headless:
        return
    driver.wait_idle()
    artifact_dir = ARTIFACTS_DIR / scenario.name
    artifact_dir.mkdir(parents=True, exist_ok=True)
    path = artifact_dir / "unclipped-toolbar.png"
    driver.screenshot(path)
    image = Image.open(path).convert("RGB")
    # The driver wire format is BMP regardless of the requested suffix.
    # Re-encode the retained artifact so it is an actual viewable PNG.
    image.save(path)

    if image.size != (1024, 768):
        raise AssertionError(f"unexpected toolbar capture size: {image.size}")

    # The Font row occupies 27 visible pixels. Controls are vertically
    # centered in the port's four additional pixels instead of being pinned
    # to the top with all of the padding below them.
    if not all(_all_color(image, y, FACE, 0, 1009)
               for y in range(0, 3)):
        raise AssertionError("Font toolbar contents are pinned to the top")
    if not _all_color(image, 25, FACE, 0, 1009):
        raise AssertionError("Font toolbar has no lower padding")
    if not all(_all_color(image, y, FACE, 380, 605)
               for y in (3, 4, 22, 23, 24, 25)):
        raise AssertionError("Font icon buttons are not vertically centered")
    if not _all_color(image, 26, WHITE) or not _all_color(image, 27, FACE):
        raise AssertionError("Font/Style toolbar boundary is clipped or moved")

    # The Style controls are likewise centered in the enlarged row. The ruler
    # track keeps its established position so its lower marker is not clipped.
    if not all(_all_color(image, y, FACE) for y in range(27, 32)):
        raise AssertionError("Style toolbar contents are pinned to the top")
    if not all(_all_color(image, y, FACE, 210, 600)
               for y in range(49, 55)):
        raise AssertionError("Style icon buttons are not vertically centered")
    if not _all_color(image, 54, FACE):
        raise AssertionError("Style toolbar is overwritten by the ruler")
    if _all_color(image, 55, FACE) or _all_color(image, 56, FACE):
        raise AssertionError("horizontal ruler did not begin below Style row")

    # The ruler's bottom rule is at y=74, followed by the document at y=76.
    dark_at_bottom = sum(
        1 for x in range(0, 1009)
        if max(image.getpixel((x, 74))) < 96
    )
    if dark_at_bottom < 900 or not _all_color(image, 76, WHITE):
        raise AssertionError("ruler/document boundary has invalid geometry")
