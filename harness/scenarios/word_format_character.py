"""Format > Character CAB defaults, editing, apply, and cancel regression."""

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


def _open_character(driver):
    driver.key("t", mods="alt")
    driver.click(180, 28)
    driver.wait_idle()


def run(scenario):
    d = scenario.driver

    _open_character(d)
    path = ARTIFACTS_DIR / scenario.name / "defaults.bmp"
    d.screenshot(path)
    image = Image.open(path).convert("RGB")
    # The materialized dialog must occupy a substantial gray face in the
    # center.  This catches both the old absent template and the closed-combo
    # white rectangles that used to erase most Character controls.
    center = image.crop((320, 210, 705, 560))
    gray = sum(1 for pixel in center.getdata()
               if 175 <= pixel[0] <= 210 and
               abs(pixel[0] - pixel[1]) < 3 and
               abs(pixel[1] - pixel[2]) < 3)
    if gray < 30000:
        raise AssertionError("Character dialog did not present a complete face")

    # Default insertion formatting must be 10 point and plain.  Apply a
    # concrete change through the dialog and verify the engine CHP, not just
    # the control pixels.
    d.click(349, 379)       # Bold
    d.click(540, 299)       # Points edit portion
    d.type_text("14")
    d.click(646, 267)       # OK
    d.wait_idle()
    d.type_text("X")
    d.wait_idle()
    props = d.props(0)
    if props["charCode"] != ord("X"):
        raise AssertionError(f"Character dialog did not restore editor focus: {props}")
    if props["bold"] != 1 or props["fontSizeHalfPoints"] != 28:
        raise AssertionError(f"Character formatting did not apply: {props}")

    # Apply two more independent flags to selected text.
    # The expanded native toolbar/ruler reserve puts the first document
    # baseline at y=100 (the old compact chrome put it at y=90). Select the
    # rendered X itself, not the ruler's lower border.
    d.click(24, 105, action="down")
    d.click(38, 105, action="move")
    d.click(38, 105, action="up")
    d.wait_idle()
    _open_character(d)
    d.click(349, 403)       # Italic
    d.click(349, 475)       # Underline
    d.click(646, 267)
    d.wait_idle()
    props = d.props(0)
    if props["italic"] != 1 or props["underline"] == 0:
        raise AssertionError(f"selected-text Character flags failed: {props}")

    # Cancel must not commit a visible control change.
    _open_character(d)
    d.click(349, 379)       # visually clear Bold
    d.click(646, 300)       # Cancel
    d.wait_idle()
    if d.props(0)["bold"] != 1:
        raise AssertionError("Character Cancel committed a formatting change")
