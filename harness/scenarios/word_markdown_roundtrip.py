"""Fresh-process Markdown import, formatting, Save As, and reopen coverage."""

from __future__ import annotations

import time
from pathlib import Path

from word_harness.driver import WordDriver


SOURCE = Path("/private/tmp/word-markdown-source.md")
EXPORTED = Path("/private/tmp/word-markdown-export.markdown")
ORDINARY_SAVE_SENTINEL = "Saved again with Command-S"
MARKDOWN = """# Markdown Integration

A **bold** word, an *italic* word, and a [link](https://example.com).

- first item
- second item with `code`
"""
EXPECTED = ("Markdown Integration\r\n\r\nA bold word, an italic word, and a "
            "link (https://example.com).\r\n\r\n- first item\r\n"
            "- second item with code\r\n")


def _new(original: WordDriver) -> WordDriver:
    return WordDriver(original.binary, headless=original.headless,
                      startup_timeout=original.startup_timeout,
                      env=original.extra_env, output_path=original.output_path)


def _open(driver: WordDriver, path: Path) -> None:
    if driver.headless:
        driver.click(17, 9)
        driver.wait_idle()
        driver.click(35, 47)
    else:
        driver.invoke_native_menu("File/Open...")
    driver.wait_idle()
    driver.type_text(str(path))
    driver.key("return")
    driver.wait_idle()
    driver.ping()


def _text(driver: WordDriver, first: int, length: int) -> str:
    return "".join(chr(driver.char_code(cp))
                   for cp in range(first, first + length))


def _save_as(driver: WordDriver, path: Path) -> None:
    driver.key("f12")
    driver.wait_idle()
    for _ in range(100):
        driver.key("backspace")
    driver.type_text(str(path))
    driver.key("return")
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        if path.is_file() and path.stat().st_size > 20:
            driver.wait_idle()
            driver.ping()
            return
        time.sleep(0.05)
    raise AssertionError(f"Markdown Save As did not create {path}")


def run(scenario) -> None:
    original = scenario.driver
    original.stop()
    literal_staging_before = {
        entry.name for entry in Path.cwd().iterdir()
        if entry.name.startswith("C:\\")
    }
    SOURCE.write_text(MARKDOWN, encoding="ascii")
    source_bytes = SOURCE.read_bytes()
    EXPORTED.unlink(missing_ok=True)

    opened = _new(original)
    try:
        opened.start()
        _open(opened, SOURCE)
        if _text(opened, 0, len(EXPECTED)) != EXPECTED:
            raise AssertionError("Markdown syntax was not imported as document text")
        title = opened.state().get("windowTitle", "")
        if SOURCE.name not in title:
            raise AssertionError(f"Markdown real filename missing from title: {title!r}")
        heading = opened.props(0)
        if not heading["bold"] or heading["fontSizeHalfPoints"] != 32:
            raise AssertionError(f"Markdown heading formatting missing: {heading}")
        bold_cp = EXPECTED.index("bold")
        italic_cp = EXPECTED.index("italic")
        if not opened.props(bold_cp)["bold"]:
            raise AssertionError("Markdown bold formatting missing")
        if not opened.props(italic_cp)["italic"]:
            raise AssertionError("Markdown italic formatting missing")
        _save_as(opened, EXPORTED)
        if SOURCE.read_bytes() != source_bytes:
            raise AssertionError("Save As modified the Markdown source")
        saved_title = opened.state().get("windowTitle", "")
        if EXPORTED.name not in saved_title:
            raise AssertionError(
                f"Markdown Save As did not retarget the title: {saved_title!r}")
        literal_staging_after = {
            entry.name for entry in Path.cwd().iterdir()
            if entry.name.startswith("C:\\")
        }
        if literal_staging_after != literal_staging_before:
            raise AssertionError(
                "Markdown bridge leaked a literal DOS staging file into cwd: "
                f"{literal_staging_after - literal_staging_before}")
        exported = EXPORTED.read_text(encoding="ascii", errors="replace")
        for marker in ("**", "*", "bold", "italic", "code"):
            if marker not in exported:
                raise AssertionError(
                    f"Markdown export lost {marker!r}: {exported[:500]!r}")

        # Save As establishes a persistent alias between Word's short DOS
        # staging file and the selected Markdown path.  Prove an ordinary
        # macOS Save uses that alias and converts to Markdown again.
        opened.key("end", mods="ctrl")
        opened.type_text("\r" + ORDINARY_SAVE_SENTINEL)
        opened.key("left")
        opened.key("right")
        opened.wait_idle()
        edited_state = opened.state()
        edited_extent = edited_state["cpFirst"]
        edited_start = max(0, edited_extent - len(ORDINARY_SAVE_SENTINEL) - 8)
        edited_tail = _text(opened, edited_start, edited_extent - edited_start)
        if ORDINARY_SAVE_SENTINEL[:-2] not in edited_tail:
            raise AssertionError(
                f"ordinary-save edit was not inserted: {edited_tail!r}")
        # The headed path invokes the same NSMenuItem whose key equivalent is
        # Command-S. The headless fallback exercises the classic File menu.
        if opened.headless:
            opened.click(17, 9)
            opened.wait_idle()
            opened.click(35, 82)
        else:
            opened.invoke_native_menu("File/Save")
        opened.wait_idle()
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            exported = EXPORTED.read_text(encoding="ascii", errors="replace")
            if ORDINARY_SAVE_SENTINEL in exported:
                break
            time.sleep(0.05)
        else:
            raise AssertionError(
                "ordinary Save did not update the Markdown alias: "
                f"state={opened.state()!r}, document={edited_tail!r}, "
                f"markdown={exported[-160:]!r}")
    finally:
        opened.stop(allow_already_exited=True)

    reopened = _new(original)
    try:
        reopened.start()
        _open(reopened, EXPORTED)
        visible = _text(reopened, 0,
                        min(500, reopened.state()["docCpMac"] - 2))
        if not all(word in visible for word in ("Markdown Integration", "bold",
                                                "italic", "code")):
            raise AssertionError(f"exported Markdown did not reopen: {visible!r}")
        reopened.key("end", mods="ctrl")
        extent = max(0, reopened.state()["docCpMac"] - 2)
        tail_start = max(0, extent - len(ORDINARY_SAVE_SENTINEL) - 8)
        tail = _text(reopened, tail_start, extent - tail_start)
        if ORDINARY_SAVE_SENTINEL not in tail:
            raise AssertionError(f"Command-S Markdown edit did not reopen: {tail!r}")
        if reopened.state()["focusClass"] != "OpusWwd":
            raise AssertionError("fresh Markdown reopen did not restore document focus")
    finally:
        reopened.stop(allow_already_exited=True)
        SOURCE.unlink(missing_ok=True)
        EXPORTED.unlink(missing_ok=True)
    scenario.driver = original
