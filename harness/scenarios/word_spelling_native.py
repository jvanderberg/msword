"""macOS NSSpellChecker drives Word's original spelling dialog workflows."""

import time


def _wait_for(driver, predicate, message):
    deadline = time.monotonic() + 3.0
    state = driver.state()
    while not predicate(state) and time.monotonic() < deadline:
        time.sleep(0.05)
        state = driver.state()
    if not predicate(state):
        raise AssertionError(f"{message}: {state}")
    return state


def run(scenario):
    d = scenario.driver
    d.type_text("teh qzxwplm correct")
    d.key("home", mods="cmd")
    d.invoke_native_menu("Utilities/Spelling...")
    _wait_for(d, lambda state: state["focusClass"] == "EDIT",
              "Spelling setup dialog did not open")

    # Start a full-document scan. This catches regressions where the legacy
    # dialog tries to validate DOS dictionary paths before NSSpellChecker runs.
    d.click(610, 368)
    first = _wait_for(
        d,
        lambda state: state["focusClass"] == "EDIT" and
        state["cpFirst"] == 0 and state["cpLim"] == 3,
        "full-document spelling scan did not find the first misspelling")
    if first["docCpMac"] < 20:
        raise AssertionError(f"document changed while starting spelling: {first}")

    # Auto-suggest places "the" in Change To; activate Change in Word's
    # original mismatch dialog and require the scan to advance.
    d.click(560, 625)
    _wait_for(
        d,
        lambda state: state["focusClass"] == "EDIT" and
        state["cpFirst"] == 4 and state["cpLim"] == 11,
        "Change did not advance to the next misspelling")

    # Ignore the deliberately unknown second word; the scan should finish and
    # restore focus to the document.
    d.click(641, 523)
    _wait_for(d, lambda state: state["focusClass"] == "OpusWwd",
              "Ignore did not finish the spelling scan")
    changed = "".join(chr(d.char_code(cp)) for cp in range(3))
    if changed != "the":
        raise AssertionError(f"suggested replacement was not applied: {changed!r}")

    d.key("z", mods="cmd")
    d.wait_idle()
    restored = "".join(chr(d.char_code(cp)) for cp in range(3))
    if restored != "teh":
        raise AssertionError(f"spelling Change was not undoable: {restored!r}")

    # Also retain coverage for the selection/F7 entry point.
    d.key("home", mods="cmd")
    for _ in range(3):
        d.key("right", mods="shift")
    d.key("f7")
    _wait_for(d, lambda state: state["focusClass"] == "EDIT",
              "selection spelling dialog did not open")
    d.click(560, 625)
    _wait_for(d, lambda state: state["focusClass"] == "OpusWwd",
              "selection spelling Change did not return to the document")
    selected_change = "".join(chr(d.char_code(cp)) for cp in range(3))
    if selected_change != "the":
        raise AssertionError(
            f"selection spelling replacement failed: {selected_change!r}")
