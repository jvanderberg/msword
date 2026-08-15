"""Original ruler-formatting band semantics and native DOC persistence."""

from __future__ import annotations

import time
from pathlib import Path

from word_harness.driver import WordDriver


STYLE_ARROW = (194, 52)
STYLE_HEADING_1 = (85, 108)
ALIGNMENTS = ((221, 51), (245, 51), (270, 51), (294, 51))
SPACINGS = ((334, 51), (358, 51), (382, 51))
TAB_TYPES = ((482, 51), (506, 51), (530, 51), (554, 51))
TAB_POSITIONS = ((263, 75), (311, 75), (359, 75), (407, 75))
RULER_MODE = (586, 51)
ROUNDTRIP_PATH = Path("/private/tmp/word-ruler-formatting-roundtrip.doc")
FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
FILE_SAVE_AS = (40, 101)


def _drag(driver, start, end):
    if driver.headless:
        # The native-sized ruler reserves eight more parent pixels while the
        # custom ruler track stays put so its lower marker remains unclipped.
        marker_y = {73: 86, 79: 92}
        start = (start[0], marker_y.get(start[1], start[1]))
        end = (end[0], marker_y.get(end[1], end[1]))
    else:
        marker_y = {73: 67, 79: 73}
        start = (start[0], marker_y.get(start[1], start[1]))
        end = (end[0], marker_y.get(end[1], end[1]))
    driver.click(*start, action="down")
    driver.click(*end, action="move")
    driver.click(*end, action="up")
    driver.wait_idle()


def _click(driver, point):
    """Click measured centers in classic-menu or native-menu geometry."""
    if driver.headless:
        classic_y = {
            51: 55,   # Vertically centered Style-row buttons
            52: 56,   # Vertically centered Style combo arrow
            75: 88,   # Horizontal ruler tab band after native sizing
            108: 112, # Heading 1 follows the centered Style combo
        }
        point = (point[0], classic_y.get(point[1], point[1]))
    else:
        native_y = {
            51: 42,   # Vertically centered Style-row buttons
            52: 43,   # Style combo arrow
            75: 70,   # Horizontal ruler tab band
            108: 98,  # Heading 1 in the open Style popup
        }
        point = (point[0], native_y.get(point[1], point[1]))
    driver.click(*point)


def _wait_for_file(path: Path, timeout: float = 5.0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if path.exists() and path.stat().st_size > 512:
            return
        time.sleep(0.05)
    raise AssertionError(f"Save As did not create {path}")


def _assert_fields(driver, cp, expected):
    actual = driver.props(cp)
    mismatches = {
        key: (actual.get(key), value)
        for key, value in expected.items()
        if actual.get(key) != value
    }
    if mismatches:
        raise AssertionError(
            f"paragraph properties at CP {cp} differ: {mismatches}; "
            f"actual={actual}")


def _find_text(driver, text):
    driver.wait_idle()
    needle = list(text.encode("ascii"))
    extent = driver.state()["docCpMac"]
    haystack = [driver.char_code(cp) for cp in range(extent)]
    for cp in range(0, len(haystack) - len(needle) + 1):
        if haystack[cp:cp + len(needle)] == needle:
            return cp
    raise AssertionError(f"could not find {text!r} in document bytes {haystack}")


def _assert_document(driver):
    _assert_fields(driver, _find_text(driver, "STYLE"), {
        "styleCode": 254,
        "bold": 1,
        "underline": 1,
        "fontSizeHalfPoints": 24,
    })
    _assert_fields(driver, _find_text(driver, "CENTER"), {"alignment": 1})
    _assert_fields(driver, _find_text(driver, "SPACING"), {
        "lineSpacingTwips": 480})
    _assert_fields(driver, _find_text(driver, "TABS"), {
        "tabCount": 4,
        "firstTabTwips": 3600,
        "firstTabDescriptor": 0,
        # Four three-bit descriptors: left, center, right, decimal.
        "tabDescriptorSignature": 1672,
    })
    _assert_fields(driver, _find_text(driver, "INDENTS"), {
        "leftIndentTwips": 720,
        "rightIndentTwips": 720,
        "firstLineIndentTwips": 720,
    })


def run(scenario):
    original = scenario.driver
    ROUNDTRIP_PATH.unlink(missing_ok=True)

    original.wait_idle()
    original.type_text("STYLE")
    _click(original, STYLE_ARROW)
    original.wait_idle()
    _click(original, STYLE_HEADING_1)
    original.wait_idle()
    if original.state()["focusClass"] != "OpusWwd":
        raise AssertionError("Style selection did not return document focus")

    # Cancelling a second popup must terminate the ruler's modeless SDM
    # session too.  If focus remains on the combo, all later typing is routed
    # into Style and the document appears hung until Word is force-quit.
    _click(original, STYLE_ARROW)
    original.wait_idle()
    original.key("escape")
    original.wait_idle()
    if original.state()["focusClass"] != "OpusWwd":
        raise AssertionError("Escape left keyboard focus trapped in Style")

    # Mouse-cancelling the popup follows the same path. The captured click is
    # deliberately outside the floating list; it closes the popup and must
    # not leave the combo as the keyboard sink.
    _click(original, STYLE_ARROW)
    original.wait_idle()
    original.click(700, 150)
    original.wait_idle()
    if original.state()["focusClass"] != "OpusWwd":
        raise AssertionError("outside popup click left focus trapped in Style")

    original.key("return")
    original.type_text("CENTER")
    original.wait_idle()
    center_cp = _find_text(original, "CENTER")
    for expected, control in enumerate(ALIGNMENTS):
        _click(original, control)
        original.wait_idle()
        actual_alignment = original.props(center_cp)["alignment"]
        if actual_alignment != expected:
            raise AssertionError(
                f"alignment button {expected} did not reach the engine "
                f"at CP {center_cp} (actual {actual_alignment})")
    # Preserve a non-default state for the file round trip.
    _click(original, ALIGNMENTS[1])

    original.key("return")
    original.type_text("SPACING")
    original.wait_idle()
    spacing_cp = _find_text(original, "SPACING")
    for expected, control in zip((240, 360, 480), SPACINGS):
        _click(original, control)
        original.wait_idle()
        if original.props(spacing_cp)["lineSpacingTwips"] != expected:
            raise AssertionError(
                f"line-spacing button did not apply {expected} twips")

    original.key("return")
    original.type_text("INDENTS")
    original.wait_idle()
    # Upper-left marker is first-line indent; lower-left is paragraph indent;
    # the far-right marker is the right indent. One half inch is 720 twips.
    _drag(original, (24, 73), (72, 73))
    _drag(original, (24, 79), (72, 79))
    _drag(original, (599, 73), (551, 73))

    # Change Ruler Mode skips the table ruler outside a table, so the live
    # ruler cycles normal -> page -> normal and remains responsive.
    indents_cp = _find_text(original, "INDENTS")
    if original.props(indents_cp)["rulerKind"] != 0:
        raise AssertionError("document did not start with the normal ruler")
    _click(original, RULER_MODE)
    original.wait_idle()
    if original.props(indents_cp)["rulerKind"] != 2:
        raise AssertionError("Ruler Mode did not enter page mode")
    _click(original, RULER_MODE)
    original.wait_idle()
    if original.props(indents_cp)["rulerKind"] != 0:
        raise AssertionError("Ruler Mode did not return to normal mode")

    # Add tabs last: the new paragraph inherits the half-inch left indent,
    # so its ruler zero is shifted 48 screen pixels.
    original.key("return")
    original.type_text("TABS")
    original.wait_idle()
    for control, position in zip(TAB_TYPES, TAB_POSITIONS):
        _click(original, control)
        original.wait_idle()
        _click(original, position)
        original.wait_idle()

    _assert_document(original)

    if original.headless:
        original.click(*FILE_MENU)
        original.click(*FILE_SAVE_AS)
    else:
        original.invoke_native_menu("File/Save As...")
    original.wait_idle()
    original.type_text(str(ROUNDTRIP_PATH))
    original.key("return")
    _wait_for_file(ROUNDTRIP_PATH)
    original.wait_idle()
    original.stop()

    reopened = WordDriver(
        original.binary,
        headless=original.headless,
        startup_timeout=original.startup_timeout,
        env=original.extra_env,
    )
    try:
        reopened.start()
        if reopened.headless:
            reopened.click(*FILE_MENU)
            reopened.click(*FILE_OPEN)
        else:
            reopened.invoke_native_menu("File/Open...")
        reopened.wait_idle()
        reopened.type_text(str(ROUNDTRIP_PATH))
        reopened.key("return")
        reopened.wait_idle()
        _assert_document(reopened)
        reopened.ping()
    finally:
        reopened.stop()
        ROUNDTRIP_PATH.unlink(missing_ok=True)
