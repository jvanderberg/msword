"""Search, repeat-search, replace-all, confirmation, and undo regression."""

import time


SOURCE = "alpha beta alpha gamma"
REPLACED = "omega beta omega gamma"


def _document_prefix(driver, length):
    return "".join(chr(driver.char_code(cp)) for cp in range(length))


def _open_replace(driver):
    if driver.headless:
        driver.click(51, 9)
        driver.click(70, 140)
    else:
        driver.invoke_native_menu("Edit/Replace...")
    time.sleep(0.15)
    driver.wait_idle()
    if driver.state()["focusClass"] != "EDIT":
        raise AssertionError("Replace dialog did not focus its Search field")


def _open_search(driver):
    if driver.headless:
        driver.click(51, 9)
        driver.click(70, 124)
    else:
        driver.invoke_native_menu("Edit/Search...")
    time.sleep(0.15)
    driver.wait_idle()
    if driver.state()["focusClass"] != "EDIT":
        raise AssertionError("Search dialog did not open")


def run(scenario):
    d = scenario.driver
    d.type_text(SOURCE)
    d.key("home", mods="cmd")

    # Command-F must open the reconstructed Search dialog. Its default button
    # locates the first match, while Word's Shift-F4 binding finds the next.
    _open_search(d)
    # Build "alpha" by clicking between the l and h in "alha". This proves
    # the generic EDIT control honors mouse caret placement rather than always
    # appending or selecting the complete field.
    d.type_text("alha")
    d.click(335, 367)
    d.wait_idle()
    d.type_text("p")
    d.key("return")
    d.wait_idle()
    first = d.state()
    if (first["cpFirst"], first["cpLim"]) != (0, 5):
        raise AssertionError(f"Search missed the first occurrence: {first}")
    d.key("f4", mods="shift")
    d.wait_idle()
    second = d.state()
    if (second["cpFirst"], second["cpLim"]) != (11, 16):
        raise AssertionError(f"Repeat Search missed the next occurrence: {second}")

    # Replace All: clicking the second edit is significant coverage for the
    # backend edit-control focus/caret path. Disable confirmation and require
    # one undo operation to restore the complete change-all transaction.
    d.key("home", mods="cmd")
    _open_replace(d)
    d.key("a", mods="cmd")
    d.type_text("alpha")
    d.key("tab")
    d.wait_idle()
    d.key("a", mods="cmd")
    d.type_text("omega")
    d.click(575, 442)  # Confirm Changes: on -> off
    d.wait_idle()
    d.click(669, 326)  # Replace
    d.wait_idle()
    actual = _document_prefix(d, len(REPLACED))
    if actual != REPLACED:
        raise AssertionError(f"Replace All produced {actual!r}")
    d.key("z", mods="cmd")
    d.wait_idle()
    if _document_prefix(d, len(SOURCE)) != SOURCE:
        raise AssertionError("Replace All was not undoable as one operation")

    # Confirm Changes is deliberately a second modal dialog in the original
    # application. Enter activates Yes, advances to the next match, and ends
    # after the final replacement.
    d.key("home", mods="cmd")
    _open_replace(d)
    d.click(669, 326)
    time.sleep(0.2)
    d.wait_idle()
    confirmed = d.state()
    if (confirmed["focusClass"] != "BUTTON" or
            (confirmed["cpFirst"], confirmed["cpLim"]) != (0, 5)):
        raise AssertionError(f"Replace confirmation did not find a match: {confirmed}")
    d.key("return")
    d.wait_idle()
    next_match = d.state()
    if (next_match["focusClass"] != "BUTTON" or
            (next_match["cpFirst"], next_match["cpLim"]) != (11, 16)):
        raise AssertionError(f"confirmation did not advance: {next_match}")
    d.key("return")
    d.wait_idle()
    if (_document_prefix(d, len(REPLACED)) != REPLACED or
            d.state()["focusClass"] != "OpusWwd"):
        raise AssertionError("confirmed replacement did not finish correctly")

    # The complete confirmation session is one undo transaction. This is
    # deliberately exercised after Replace All + Undo above because stale
    # per-match replacement ranges used to make Command-Z unsafe.
    d.key("z", mods="cmd")
    d.wait_idle()
    restored = _document_prefix(d, len(SOURCE))
    if restored != SOURCE:
        raise AssertionError(f"confirmed replacement undo was incorrect: {restored!r}")
