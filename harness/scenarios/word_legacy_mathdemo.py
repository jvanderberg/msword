"""The pre-nFib Opus math demo imports as live, visibly rendered EQ fields."""

from __future__ import annotations

import hashlib
from pathlib import Path

from PIL import Image

from word_harness.driver import WordDriver
from word_harness.scenario import ARTIFACTS_DIR


REPO = Path(__file__).resolve().parents[2]
DOCUMENT = REPO / "src" / "OpusEtAl" / "cashmere" / "doc" / "mathdemo.doc"
DOCUMENT_SHA256 = "5b65b41488306e85814b4a1dcf4ed2ffdbe513642dbc82949ec38367a7dd2dc7"
FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)


def _open(driver: WordDriver, path: Path = DOCUMENT) -> None:
    if driver.headless:
        driver.click(*FILE_MENU)
        driver.wait_idle()
        driver.click(*FILE_OPEN)
    else:
        driver.invoke_native_menu("File/Open...")
    driver.wait_idle()
    driver.type_text(str(path))
    driver.key("return")
    driver.wait_idle()
    driver.ping()


def run(scenario):
    if hashlib.sha256(DOCUMENT.read_bytes()).hexdigest() != DOCUMENT_SHA256:
        raise AssertionError("the authentic mathdemo.doc corpus file changed")

    # Own a replacement child so this test proves a cold open, not state left
    # behind by another scenario.
    original = scenario.driver
    original.stop()
    saved = Path("/private/tmp/word1-legacy-mathdemo.doc")
    saved.unlink(missing_ok=True)
    driver = WordDriver(
        original.binary,
        headless=original.headless,
        startup_timeout=original.startup_timeout,
        env=original.extra_env,
        output_path=original.output_path,
    )
    try:
        driver.start()
        _open(driver)
        state = driver.state()
        if (state["focusClass"] != "OpusWwd" or state["docCpMac"] != 857 or
                str(DOCUMENT).lower() not in state["windowTitle"].lower()):
            raise AssertionError(f"legacy math demo did not settle: {state}")

        text = "".join(chr(driver.char_code(cp))
                       for cp in range(state["docCpMac"]))
        if text.count("\x13") != 11 or text.count("\x15") != 11:
            raise AssertionError("legacy formulas were not converted to 11 live fields")
        for expected in (
            "\x13EQ \\x\\to\\bo(Mathematical Typesetting with Opus)\x15",
            "Here some examples of what can be done with the  formula features.",
            "Arrays:",
            "\x13EQ \\a(1,12,123)",
            "Fractions:",
            "\x13EQ \\f(top,bottom)\x15",
            "Overstrike:",
            "\x13EQ \\o(b,/)\x15",
        ):
            if expected not in text:
                raise AssertionError(f"legacy math semantic text is missing {expected!r}")
        arrays_cp = text.index("Arrays:")
        if driver.props(arrays_cp)["bold"] != 1:
            raise AssertionError("legacy section-label emphasis was not preserved")

        artifact_dir = ARTIFACTS_DIR / "word_legacy_mathdemo"
        artifact_dir.mkdir(parents=True, exist_ok=True)
        bitmap = artifact_dir / "fresh-open.bmp"
        png = artifact_dir / "fresh-open.png"
        driver.screenshot(bitmap)
        image = Image.open(bitmap).convert("RGB")
        image.save(png)
        bitmap.unlink()
        viewport = image.crop((20, 84, min(995, image.width),
                               min(730, image.height)))
        ink = sum(max(pixel) < 160 for pixel in viewport.getdata())
        formula_area = image.crop((20, 245, min(250, image.width),
                                   min(690, image.height)))
        formula_ink = sum(max(pixel) < 160 for pixel in formula_area.getdata())
        if ink < 8_000 or formula_ink < 1_000:
            raise AssertionError(
                "legacy EQ fields did not visibly render: "
                f"viewport={ink}, formula-area={formula_ink}")

        driver.key("f12")
        driver.wait_idle()
        for _ in range(80):
            driver.key("backspace")
        driver.type_text(str(saved))
        driver.key("return")
        driver.wait_idle()
        if (not saved.is_file() or saved.stat().st_size <= 512 or
                saved.read_bytes()[:2] != b"\x9b\xa5"):
            raise AssertionError("legacy math Save As did not create native DOC")
        if hashlib.sha256(DOCUMENT.read_bytes()).hexdigest() != DOCUMENT_SHA256:
            raise AssertionError("Save As modified the authentic mathdemo.doc")
    finally:
        driver.stop()

    verifier = WordDriver(
        original.binary,
        headless=original.headless,
        startup_timeout=original.startup_timeout,
        env=original.extra_env,
        output_path=original.output_path,
    )
    try:
        verifier.start()
        _open(verifier, saved)
        state = verifier.state()
        text = "".join(chr(verifier.char_code(cp))
                       for cp in range(state["docCpMac"]))
        if (state["focusClass"] != "OpusWwd" or
                text.count("\x13") != 11 or text.count("\x15") != 11 or
                "Fractions:" not in text):
            raise AssertionError("native Save As copy of mathdemo did not reopen")
    finally:
        verifier.stop(allow_already_exited=True)
        saved.unlink(missing_ok=True)
    scenario.driver = original
