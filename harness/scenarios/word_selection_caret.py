"""Selection painting and caret/text layout stay synchronized."""

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


def _assert_visible_inversion(before_name, after_name):
    """Prove selection was painted, not merely represented in engine state.

    Word draws selection with DSTINVERT.  Comparing screenshots directly
    makes this regression sensitive to the GDI/presentation path while the
    later replacement assertion remains sensitive to selection semantics.
    """
    root = ARTIFACTS_DIR / "word_selection_caret"
    before = Image.open(root / f"{before_name}.png").convert("RGB")
    after = Image.open(root / f"{after_name}.png").convert("RGB")
    inverted = sum(
        1
        for old, new in zip(before.getdata(), after.getdata())
        if old != new and all(a + b == 255 for a, b in zip(old, new))
    )
    if inverted < 50:
        raise AssertionError(
            f"selection is not visibly inverted ({inverted} pixels)"
        )


def run(scenario):
    d = scenario.driver

    d.type_text("ABCDE")
    d.key("home")
    d.key("right")
    d.key("right")
    scenario.check_screen("caret-middle")

    # Hold Shift across separate arrow events, matching a physical keyboard.
    # This also exercises queue-synchronous GetKeyState rather than relying on
    # the driver's one-command modifier chord helper.
    d.key("shift", action="down")
    d.key("right")
    scenario.check_screen("select-one")
    _assert_visible_inversion("caret-middle", "select-one")
    state = d.state()
    if state["cpLim"] - state["cpFirst"] != 1 or state["fIns"] != 0:
        raise AssertionError(f"engine did not retain one selected char: {state}")
    if state["fHidden"] != 0 or state["focusClass"] != "OpusWwd":
        raise AssertionError(f"selected document pane is not focused: {state}")

    d.key("right")
    scenario.check_screen("select-two")

    d.key("left")
    scenario.check_screen("select-contract")

    d.key("right")
    d.key("shift", action="up")
    d.type_text("X")
    scenario.check_screen("replace-selection")

    # Proportional glyphs and a line break must advance/reset the insertion
    # geometry that the headed renderer uses for its caret.
    before = d.state()
    d.type_text("WiWi")
    proportional = d.state()
    if proportional["xw"] <= before["xw"] or proportional["yw"] != before["yw"]:
        raise AssertionError(f"proportional caret did not advance: {proportional}")
    d.key("return")
    d.type_text("iii")
    next_line = d.state()
    if next_line["yw"] <= proportional["yw"] or next_line["xw"] >= proportional["xw"]:
        raise AssertionError(f"caret did not reset on next line: {next_line}")
    if next_line["dyp"] <= 0:
        raise AssertionError(f"caret has invalid height: {next_line}")
