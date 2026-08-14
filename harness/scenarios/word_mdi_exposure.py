"""Multiple MDI documents retain focus and repaint across activation/close."""

import time
from pathlib import Path

from word_harness.driver import DriverError


FILE_MENU = (17, 9)
FILE_NEW = (30, 28)
WINDOW_MENU = (289, 9)
WINDOW_ARRANGE_ALL = (305, 46)
NEW_DIALOG_OK = (578, 305)
FILE_CLOSE = (30, 64)
FILE_SAVE_AS = (40, 101)
DOCUMENT_PATHS = tuple(
    Path(f"/private/tmp/word-mdi-exposure-{index}.doc")
    for index in range(1, 4))


def _state(driver):
    deadline = time.monotonic() + 3.0
    while True:
        driver.wait_idle()
        try:
            return driver.state()
        except DriverError as exc:
            if "document pane not found" not in str(exc) or \
                    time.monotonic() >= deadline:
                raise
            time.sleep(0.02)


def _save_as(driver, path):
    driver.click(*FILE_MENU)
    driver.click(*FILE_SAVE_AS)
    driver.wait_idle()
    driver.type_text(str(path))
    driver.key("return")
    deadline = time.monotonic() + 5.0
    while (not path.exists() or path.stat().st_size <= 512) and \
            time.monotonic() < deadline:
        time.sleep(0.05)
    if not path.exists() or path.stat().st_size <= 512:
        raise AssertionError(f"Save As did not create {path}")
    _state(driver)


def _new_document(driver, text, path):
    driver.click(*FILE_MENU)
    driver.click(*FILE_NEW)
    deadline = time.monotonic() + 3.0
    while _state(driver)["focusClass"] != "EDIT":
        if time.monotonic() >= deadline:
            raise AssertionError("New dialog did not become ready")
        time.sleep(0.02)
    driver.click(*NEW_DIALOG_OK)
    deadline = time.monotonic() + 3.0
    while _state(driver)["focusClass"] != "OpusWwd":
        if time.monotonic() >= deadline:
            raise AssertionError("new document pane did not become active")
        time.sleep(0.02)
    driver.type_text(text)
    driver.key("left")
    driver.key("right")
    state = _state(driver)
    if state["cpFirst"] != len(text) or state["cpLim"] != len(text):
        raise AssertionError(f"new document input did not settle: {state}")
    _save_as(driver, path)


def _activate_document(driver, expected_cp_mac):
    """Cycle real Window commands until the requested document is active."""
    for _ in range(3):
        state = _state(driver)
        if state["docCpMac"] == expected_cp_mac:
            if state["focusClass"] != "OpusWwd":
                raise AssertionError(f"activated document lost focus: {state}")
            return state
        driver.key("f6", mods="ctrl")
    raise AssertionError(
        f"document with cpMac={expected_cp_mac} was not activatable: "
        f"{_state(driver)}")


def _close_active(driver):
    driver.click(*FILE_MENU)
    driver.click(*FILE_CLOSE)
    state = _state(driver)
    driver.wait_idle()
    return state


def _visible_documents(driver, count):
    seen = set()
    for _ in range(count):
        seen.add(_state(driver)["docCpMac"])
        driver.key("f6", mods="ctrl")
    return seen


def run(scenario):
    driver = scenario.driver
    for path in DOCUMENT_PATHS:
        path.unlink(missing_ok=True)
    _state(driver)
    first = "FIRST-ONE"
    second = "SECOND-DOCUMENT-TWO"
    third = "THIRD-DOCUMENT-IS-THE-TOP-WINDOW"
    driver.type_text(first)
    driver.key("left")
    driver.key("right")
    _state(driver)
    _save_as(driver, DOCUMENT_PATHS[0])
    _new_document(driver, second, DOCUMENT_PATHS[1])
    _new_document(driver, third, DOCUMENT_PATHS[2])

    # Newly-created maximized MDI children fully cover their older siblings.
    # The top document remains editable while those covered windows stay live.
    # The top document's insertion point can be captured on either blink
    # phase; permit only its exact 2x14-pixel rectangle.
    prior_limit = scenario.max_diff_pixels
    scenario.max_diff_pixels = 28
    try:
        scenario.check_screen("three-covered")
    finally:
        scenario.max_diff_pixels = prior_limit
    seen = set()
    for _ in range(3):
        state = _state(driver)
        seen.add(state["docCpMac"])
        driver.key("f6", mods="ctrl")
    # Saved native documents retain Word's five protected terminal CPs.
    expected = {len(first) + 5, len(second) + 5, len(third) + 5}
    if seen != expected:
        raise AssertionError(
            f"Ctrl+F6 did not visit all covered documents: "
            f"seen={seen}, expected={expected}")

    _activate_document(driver, len(third) + 5)

    driver.click(*WINDOW_MENU)
    driver.click(*WINDOW_ARRANGE_ALL)
    _state(driver)
    scenario.check_screen("three-exposed")

    # Close a non-top document, then activate and close another survivor.
    # Both operations must expose/repaint the remaining MDI family cleanly.
    _activate_document(driver, len(second) + 5)
    _close_active(driver)
    remaining = _visible_documents(driver, 2)
    if remaining != {len(first) + 5, len(third) + 5}:
        raise AssertionError(
            f"closing middle document left wrong survivors: {remaining}")
    scenario.check_screen("middle-closed")
    _activate_document(driver, len(first) + 5)
    _close_active(driver)

    survivor = _activate_document(driver, len(third) + 5)
    suffix = " SURVIVES"
    driver.type_text(suffix)
    driver.key("left")
    driver.key("right")
    edited = _state(driver)
    expected_cp = len(third) + len(suffix)
    if edited["cpFirst"] != expected_cp or edited["cpLim"] != expected_cp:
        raise AssertionError(
            f"surviving document input/caret did not settle: {edited}")
    driver.key("shift", action="down")
    driver.key("left")
    driver.key("shift", action="up")
    selected = _state(driver)
    if selected["cpLim"] - selected["cpFirst"] != 1 or selected["fIns"]:
        raise AssertionError(
            f"surviving document selection failed: {selected}")
    driver.type_text("!")
    driver.key("left")
    driver.key("right")
    final = _state(driver)
    if final["cpFirst"] != expected_cp or final["docCpMac"] != expected_cp + 5:
        raise AssertionError(
            f"replacement in surviving document failed: {final}; "
            f"pre-edit={survivor}")
    scenario.check_screen("survivor-edited")

    # End with three clean open documents so context teardown exercises the
    # real multi-MDI File Exit path and the driver's clean-exit audit.
    _save_as(driver, DOCUMENT_PATHS[2])
    _new_document(driver, "QUIT-TWO", DOCUMENT_PATHS[0])
    _new_document(driver, "QUIT-THREE", DOCUMENT_PATHS[1])
    if len(_visible_documents(driver, 3)) != 3:
        raise AssertionError("quit fixture did not retain three MDI documents")
    driver.wait_idle()
    driver.ping()
    for path in DOCUMENT_PATHS:
        path.unlink(missing_ok=True)
