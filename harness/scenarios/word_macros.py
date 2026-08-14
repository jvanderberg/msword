"""Headed acceptance coverage for the original WordBASIC recorder/runtime."""

from __future__ import annotations

import time


MACRO_NAME = "HarnessInsertText"
RECORDED_TEXT = "MACRO_OK"


def _replace_dialog_text(driver, text: str) -> None:
    time.sleep(0.2)
    if driver.state()["focusClass"] != "EDIT":
        raise AssertionError("macro dialog did not focus its name field")
    driver.key("a", mods="ctrl")
    driver.type_text(text)
    driver.key("return")
    driver.wait_idle()


def _assert_document_text(driver, expected: str) -> None:
    state = driver.state()
    codes = [driver.char_code(cp) for cp in range(state["docCpMac"])]
    actual = "".join(chr(code) for code in codes[:len(expected)])
    trailing = codes[len(expected):]
    if (actual != expected or not trailing or
            any(code not in {10, 13} for code in trailing)):
        raise AssertionError(
            f"macro document result was {actual!r} with trailing codes "
            f"{trailing}, expected {expected!r} followed by paragraph marks")


def _clear_document(driver) -> None:
    driver.key("a", mods="ctrl")
    driver.key("backspace")
    driver.wait_idle()
    if driver.state()["docCpMac"] != 1:
        raise AssertionError("could not clear the document between macro runs")


def _run_macro(driver) -> None:
    driver.invoke_native_menu("Macro/Run...")
    _replace_dialog_text(driver, MACRO_NAME)
    _assert_document_text(driver, RECORDED_TEXT)


def _run_macro_from_list(driver) -> None:
    driver.invoke_native_menu("Macro/Run...")
    time.sleep(0.2)
    # The recorder-created macro must be discoverable without retyping its
    # name.  This is the first (and only) process-local user macro.
    driver.click(410, 345)
    driver.key("return")
    driver.wait_idle()
    _assert_document_text(driver, RECORDED_TEXT)


def _open_macro_editor(driver) -> None:
    driver.invoke_native_menu("Macro/Edit...")
    _replace_dialog_text(driver, MACRO_NAME)
    state = driver.state()
    expected_title = f"Global: {MACRO_NAME}"
    if (state["focusClass"] != "OpusWwd" or
            expected_title not in state["windowTitle"]):
        raise AssertionError(f"macro editor did not open correctly: {state}")
    source = "".join(chr(driver.char_code(cp))
                     for cp in range(state["docCpMac"]))
    # Word's macro editor stores reserved words as special display runs, but
    # the procedure name, string argument, and closing keyword remain
    # observable through the document interface.
    for expected in ("MAIN", RECORDED_TEXT, "Sub"):
        if expected not in source:
            raise AssertionError(
                f"macro editor source is missing {expected!r}: {source!r}")


def run(scenario) -> None:
    driver = scenario.driver
    if driver.headless:
        return

    driver.invoke_native_menu("View/Full Menus")
    driver.wait_idle()

    driver.invoke_native_menu("Macro/Record...")
    _replace_dialog_text(driver, MACRO_NAME)
    driver.type_text(RECORDED_TEXT)
    driver.invoke_native_menu("Macro/Stop")
    driver.wait_idle()
    _assert_document_text(driver, RECORDED_TEXT)

    _clear_document(driver)
    _run_macro(driver)

    # A second invocation exercises interpreter teardown and reconstruction,
    # including the segmented name-table compatibility path and native list
    # selection rather than a manually entered name.
    _clear_document(driver)
    _run_macro_from_list(driver)

    # Finally exercise the real WordBASIC source editor.  This used to crash
    # while creating its name handle on ARM64.
    _open_macro_editor(driver)
