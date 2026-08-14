"""Headed coverage for authored WordBASIC language features."""

from __future__ import annotations

import time


MACRO_NAME = "HarnessLanguageCoverage"
EXPECTED = "ABA:MACSICY!WWSD"
OPERATOR_MACRO_NAME = "HarnessOperatorCoverage"
OPERATOR_EXPECTED = "LAVON"
PROCEDURE_MACRO_NAME = "HarnessProcedureCoverage"
PROCEDURE_EXPECTED = "P[Q]"
SOURCE_LINES = (
    "x = 2 + 3 * 4",
    "If x = 14 Then",
    "For i = 1 To 3",
    "If i = 2 Then",
    'Insert "B"',
    "Else",
    'Insert "A"',
    "End If",
    "Next i",
    "End If",
    'Insert ":" + Left$(UCase$("macro"), 3) + '
    'Right$("BASIC", 3) + Mid$("XYZ", 2, 1) + Chr$(33)',
    "count = 0",
    "While count < 2",
    'Insert "W"',
    "count = count + 1",
    "Wend",
    "Select Case count",
    "Case 2",
    'Insert "S"',
    "Case Else",
    'Insert "X"',
    "End Select",
    "Dim values(3)",
    "values(1) = 5",
    "values(2) = 7",
    "If values(1) + values(2) = 12 Then",
    'Insert "D"',
    "End If",
)


def _replace_dialog_text(driver, text: str) -> None:
    time.sleep(0.2)
    if driver.state()["focusClass"] != "EDIT":
        raise AssertionError("macro dialog did not focus its name field")
    driver.key("a", mods="ctrl")
    driver.type_text(text)
    driver.key("return")
    driver.wait_idle()


def _document_text(driver) -> str:
    state = driver.state()
    return "".join(chr(driver.char_code(cp))
                   for cp in range(state["docCpMac"]))


def run(scenario) -> None:
    driver = scenario.driver
    if driver.headless:
        return

    driver.invoke_native_menu("View/Full Menus")
    driver.wait_idle()
    driver.invoke_native_menu("Macro/Edit...")
    _replace_dialog_text(driver, MACRO_NAME)

    state = driver.state()
    if (state["focusClass"] != "OpusWwd" or
            f"Global: {MACRO_NAME}" not in state["windowTitle"]):
        raise AssertionError(f"macro editor did not open correctly: {state}")

    # A new macro opens with the insertion point inside Word's generated
    # Sub MAIN / End Sub wrapper.  Returning after each line lets the real
    # macro editor tokenize and format the source as a user would enter it.
    for line in SOURCE_LINES:
        driver.type_text(line)
        driver.key("return")
        driver.wait_idle()

    driver.invoke_native_menu("File/Close")
    time.sleep(0.5)
    driver.wait_idle()

    driver.key("a", mods="ctrl")
    driver.key("backspace")
    driver.wait_idle()
    if driver.state()["docCpMac"] != 1:
        raise AssertionError("could not clear the document before macro run")

    driver.invoke_native_menu("Macro/Run...")
    _replace_dialog_text(driver, MACRO_NAME)
    actual = _document_text(driver)
    if (not actual.startswith(EXPECTED) or
            any(ch not in "\r\n" for ch in actual[len(EXPECTED):])):
        raise AssertionError(
            f"WordBASIC language result was {actual!r}, expected "
            f"{EXPECTED!r} followed by paragraph marks")

    # Keep these independent so the scenario also documents WordBASIC's
    # small expression-complexity limit while still covering every operator.
    driver.invoke_native_menu("Macro/Edit...")
    _replace_dialog_text(driver, OPERATOR_MACRO_NAME)
    for line in (
            'If Len("word") = 4 Then', 'Insert "L"', "End If",
            'If Asc("A") = 65 Then', 'Insert "A"', "End If",
            'If Val("12") = 12 Then', 'Insert "V"', "End If",
            'If 7 Mod 4 = 3 Then', 'Insert "O"', "End If",
            'If Not 0 Then', 'Insert "N"', "End If",
    ):
        driver.type_text(line)
        driver.key("return")
        driver.wait_idle()
    driver.invoke_native_menu("File/Close")
    time.sleep(0.5)
    driver.wait_idle()
    driver.key("a", mods="ctrl")
    driver.key("backspace")
    driver.wait_idle()
    driver.invoke_native_menu("Macro/Run...")
    _replace_dialog_text(driver, OPERATOR_MACRO_NAME)
    actual = _document_text(driver)
    if (not actual.startswith(OPERATOR_EXPECTED) or
            any(ch not in "\r\n"
                for ch in actual[len(OPERATOR_EXPECTED):])):
        raise AssertionError(
            f"WordBASIC operator result was {actual!r}, expected "
            f"{OPERATOR_EXPECTED!r} followed by paragraph marks")

    # Procedures live outside the generated MAIN wrapper.  Exercise both a
    # typed Sub argument and a string-returning Function in a second macro.
    driver.invoke_native_menu("Macro/Edit...")
    _replace_dialog_text(driver, PROCEDURE_MACRO_NAME)
    for line in ('Emit "P"', 'Insert Decorate$("Q")'):
        driver.type_text(line)
        driver.key("return")
        driver.wait_idle()
    driver.key("end", mods="ctrl")
    driver.key("return")
    for line in (
            "Sub Emit(s$)",
            "Insert s$",
            "End Sub",
            "Function Decorate$(s$)",
            'Decorate$ = "[" + s$ + "]"',
            "End Function",
    ):
        driver.type_text(line)
        driver.key("return")
        driver.wait_idle()
    driver.invoke_native_menu("File/Close")
    time.sleep(0.5)
    driver.wait_idle()

    driver.key("a", mods="ctrl")
    driver.key("backspace")
    driver.wait_idle()
    driver.invoke_native_menu("Macro/Run...")
    _replace_dialog_text(driver, PROCEDURE_MACRO_NAME)
    actual = _document_text(driver)
    if (not actual.startswith(PROCEDURE_EXPECTED) or
            any(ch not in "\r\n"
                for ch in actual[len(PROCEDURE_EXPECTED):])):
        raise AssertionError(
            f"WordBASIC procedure result was {actual!r}, expected "
            f"{PROCEDURE_EXPECTED!r} followed by paragraph marks")
