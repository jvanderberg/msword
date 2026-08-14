"""macOS NSSpellChecker drives Word's original spelling dialog workflow."""

import time


def run(scenario):
    d = scenario.driver
    d.type_text("teh correct")
    d.key("home", mods="cmd")
    d.key("f7")
    state = d.state()
    for _ in range(20):
        if state["focusClass"] != "OpusWwd":
            break
        time.sleep(0.05)
        state = d.state()
    if state["focusClass"] == "OpusWwd":
        raise AssertionError(f"Spelling dialog did not open: {state}")
    # Auto-suggest places "the" in Change To; activate Word's original
    # Change button in the centered legacy dialog.
    d.click(560, 625)
    d.wait_idle()
    if d.state()["focusClass"] != "OpusWwd":
        raise AssertionError("Change did not return focus to the document")
    changed = "".join(chr(d.char_code(cp)) for cp in range(3))
    if changed != "the":
        raise AssertionError(f"suggested replacement was not applied: {changed!r}")

    d.key("z", mods="cmd")
    d.wait_idle()
    restored = "".join(chr(d.char_code(cp)) for cp in range(3))
    if restored != "teh":
        raise AssertionError(f"spelling Change was not undoable: {restored!r}")
