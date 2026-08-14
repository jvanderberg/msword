"""Fresh-process semantic/render coverage for the bounded PC Word 3 importer."""

from __future__ import annotations

import hashlib
from pathlib import Path

from PIL import Image, ImageChops

from word_harness.driver import WordDriver
from word_harness.scenario import ARTIFACTS_DIR


REPO = Path(__file__).resolve().parents[2]
FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
FIXTURES = {
    "fldtypes.doc": {
        "path": REPO / "src/OpusEtAl/cashmere/doc/fldtypes.doc",
        "sha256": "4480e9390a04c8977e78e951017c3441c3d7483871da6b9b50d75773781d2477",
        "cp_mac": 19618,
        "checks": {
            0: "Opus Fields Summary",
            1163: "=:  Numeric Expression",
            19585: "named marco",
        },
        "controls": {19: 13, 20: 10, 268: 9, 15073: 12, 19614: 12},
        "formatting": {
            0: {"bold": 0, "italic": 0, "underline": 0,
                "fontSizeHalfPoints": 28, "alignment": 0,
                "leftIndentTwips": 0, "rightIndentTwips": 0,
                "firstLineIndentTwips": 0},
            1862: {"bold": 0, "italic": 0, "underline": 1,
                   "fontSizeHalfPoints": 20},
            18347: {"leftIndentTwips": 1440, "rightIndentTwips": 0,
                    "firstLineIndentTwips": 432},
        },
    },
    "srchtest.doc": {
        "path": REPO / "src/OpusEtAl/cashmere/doc/srchtest.doc",
        "sha256": "9e579e0b948b5c8f12ae9ae12ceb2a6a210561123f008021ccacfa6f9cb7a16f",
        "cp_mac": 22091,
        "checks": {
            0: "Opus Search and Replace Testing",
            935: "SEARCH",
            12851: "REPLACE",
            22059: "hopefully not break it",
        },
        "controls": {31: 13, 32: 10, 72: 2, 4780: 9, 3461: 12,
                     22087: 12},
        "formatting": {
            0: {"bold": 1, "italic": 0, "underline": 0,
                "fontSizeHalfPoints": 24, "alignment": 0,
                "leftIndentTwips": 0, "rightIndentTwips": 0,
                "firstLineIndentTwips": 0},
            735: {"bold": 0, "italic": 0, "underline": 1,
                  "fontSizeHalfPoints": 20},
            374: {"leftIndentTwips": 720, "rightIndentTwips": 0,
                  "firstLineIndentTwips": 0},
            4768: {"leftIndentTwips": 1440, "rightIndentTwips": 0,
                   "firstLineIndentTwips": 0},
        },
    },
}


def _open(driver: WordDriver, path: Path) -> None:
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


def _text(driver: WordDriver, start: int, length: int) -> str:
    return "".join(chr(driver.char_code(cp))
                   for cp in range(start, start + length))


def _image(driver: WordDriver, name: str) -> Image.Image:
    directory = ARTIFACTS_DIR / "word_pc_word3_import"
    directory.mkdir(parents=True, exist_ok=True)
    path = directory / f"{name}.bmp"
    driver.screenshot(path)
    image = Image.open(path).convert("RGB").crop((20, 84, 995, 730)).copy()
    path.unlink()
    return image


def _new_driver(original: WordDriver) -> WordDriver:
    return WordDriver(
        original.binary,
        headless=original.headless,
        startup_timeout=original.startup_timeout,
        env=original.extra_env,
        output_path=original.output_path,
    )


def run(scenario) -> None:
    original = scenario.driver
    original.stop()
    for name, profile in FIXTURES.items():
        source = profile["path"]
        source_hash = hashlib.sha256(source.read_bytes()).hexdigest()
        if source_hash != profile["sha256"]:
            raise AssertionError(
                f"{name} authentic source hash changed: {source_hash}")
        saved = Path("/private/tmp") / f"word1-pcword3-{name}"
        saved.unlink(missing_ok=True)
        driver = _new_driver(original)
        try:
            driver.start()
            _open(driver, source)
            state = driver.state()
            if (state["focusClass"] != "OpusWwd" or
                    state["docCpMac"] != profile["cp_mac"] or
                    str(source).lower() not in state["windowTitle"].lower()):
                raise AssertionError(f"{name} import profile changed: {state}")
            for cp, expected in profile["checks"].items():
                actual = _text(driver, cp, len(expected))
                if actual != expected:
                    raise AssertionError(
                        f"{name} text mismatch at CP {cp}: {actual!r}")
            for cp, expected in profile["controls"].items():
                actual = driver.char_code(cp)
                if actual != expected:
                    raise AssertionError(
                        f"{name} control mismatch at CP {cp}: {actual}")
            for cp, expected in profile["formatting"].items():
                props = driver.props(cp)
                actual = {key: props.get(key) for key in expected}
                if actual != expected:
                    raise AssertionError(
                        f"{name} formatting mismatch at CP {cp}: "
                        f"expected {expected}, got {props}")

            home = _image(driver, f"{Path(name).stem}-home")
            home_ink = sum(max(pixel) < 160 for pixel in home.getdata())
            if home_ink < 1000:
                raise AssertionError(f"{name} rendered blank ({home_ink} dark pixels)")
            driver.key("pagedown")
            driver.wait_idle()
            advanced = driver.state()
            page = _image(driver, f"{Path(name).stem}-page-down")
            changed = sum(pixel != (0, 0, 0) for pixel in
                          ImageChops.difference(home, page).getdata())
            if advanced["cpFirst"] <= 0 or changed < 1000:
                raise AssertionError(
                    f"{name} did not progress/repaint: {advanced}, {changed} pixels")

            driver.key("f12")
            driver.wait_idle()
            for _ in range(80):
                driver.key("backspace")
            driver.type_text(str(saved))
            driver.key("return")
            driver.wait_idle()
            if (not saved.is_file() or saved.stat().st_size <= 512 or
                    saved.read_bytes()[:2] != b"\x9b\xa5"):
                raise AssertionError(f"{name} Save As did not create a native DOC")
            if hashlib.sha256(source.read_bytes()).hexdigest() != source_hash:
                raise AssertionError(f"{name} source file was modified")
        finally:
            driver.stop(allow_already_exited=True)

        verifier = _new_driver(original)
        try:
            verifier.start()
            _open(verifier, saved)
            expected = profile["checks"][0]
            if (_text(verifier, 0, len(expected)) != expected or
                    verifier.state()["focusClass"] != "OpusWwd"):
                raise AssertionError(f"native Save As copy of {name} did not reopen")
            expected_props = profile["formatting"][0]
            reopened_props = verifier.props(0)
            if any(reopened_props.get(key) != value
                   for key, value in expected_props.items()):
                raise AssertionError(
                    f"native Save As formatting changed for {name}: "
                    f"{reopened_props}")
        finally:
            verifier.stop(allow_already_exited=True)
            saved.unlink(missing_ok=True)
    scenario.driver = original
