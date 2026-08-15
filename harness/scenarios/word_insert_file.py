"""Insert > File uses the native picker, preserves formatting, and undoes."""

from __future__ import annotations

from pathlib import Path


REPO = Path(__file__).resolve().parents[2]
SOURCE = REPO / "src" / "OpusEtAl" / "cashmere" / "doc" / "mathdemo.doc"
PREFIX = "Before inserted file: "
EXPECTED_TEXT = "Mathematical Typesetting with Opus"
FORMATTED_TEXT = "Arrays:"


def _invoke_insert_file(driver) -> None:
    if driver.headless:
        # Exercise the archived ampersand path: &Insert, then &File.
        driver.key("i", mods="alt")
        driver.key("f")
    else:
        driver.invoke_native_menu("Insert/File...")
    driver.wait_idle()


def _text(driver, start: int, length: int) -> str:
    return "".join(chr(driver.char_code(cp))
                   for cp in range(start, start + length))


def run(scenario) -> None:
    driver = scenario.driver
    if not SOURCE.is_file():
        raise AssertionError(f"Insert File fixture is missing: {SOURCE}")

    driver.type_text(PREFIX)
    driver.wait_idle()
    before = driver.state()

    _invoke_insert_file(driver)
    driver.type_text(str(SOURCE))
    driver.key("return")
    driver.wait_idle()

    inserted = driver.state()
    if inserted["focusClass"] != "OpusWwd":
        raise AssertionError(f"Insert File did not restore document focus: {inserted}")
    if inserted["docCpMac"] < before["docCpMac"] + 800:
        raise AssertionError(
            f"Insert File did not add the source document: {before} -> {inserted}")
    if "Document1" not in inserted.get("windowTitle", ""):
        raise AssertionError(
            "Insert File incorrectly retargeted the destination document: "
            f"{inserted.get('windowTitle')!r}")

    probe = _text(driver, 0, min(inserted["docCpMac"] - 2, 400))
    if not probe.startswith(PREFIX) or EXPECTED_TEXT not in probe:
        raise AssertionError(f"inserted document text is missing: {probe!r}")

    # MATHDEMO's section labels are bold in the source.
    # Prove Insert File used Word's document-copy path, rather than flattening
    # the selected .doc into unformatted host text.
    label_cp = probe.index(FORMATTED_TEXT)
    if not driver.props(label_cp)["bold"]:
        raise AssertionError("Insert File lost source character formatting")

    driver.key("z", mods="cmd")
    driver.wait_idle()
    undone = driver.state()
    if undone["docCpMac"] != before["docCpMac"]:
        raise AssertionError(
            f"Undo did not remove the inserted file: {inserted} -> {undone}")
    if _text(driver, 0, len(PREFIX)) != PREFIX:
        raise AssertionError("Undo damaged text preceding the inserted file")

    # The native panel's cancel path must unwind the original modal command
    # without changing the destination or retaining keyboard focus.
    before_cancel = driver.state()["docCpMac"]
    _invoke_insert_file(driver)
    driver.key("escape")
    driver.wait_idle()
    cancelled = driver.state()
    if (cancelled["docCpMac"] != before_cancel or
            cancelled["focusClass"] != "OpusWwd"):
        raise AssertionError(f"Insert File cancel did not unwind: {cancelled}")
    driver.type_text("after cancel")
    driver.wait_idle()
    if driver.state()["docCpMac"] <= before_cancel:
        raise AssertionError("document was not editable after Insert File cancel")
