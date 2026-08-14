"""A second File Open must paint immediately over a covered document."""

from pathlib import Path

from PIL import Image, ImageChops

from word_harness.driver import WordDriver
from word_harness.scenario import ARTIFACTS_DIR


ROOT = Path(__file__).resolve().parents[2]
README_DOC = ROOT / "src/OpusProg/README.DOC"
TECHREF_DOC = ROOT / "src/OpusProg/techref.doc"


def _open(driver, document):
    if driver.headless:
        driver.click(17, 9)
        driver.wait_idle()
        driver.click(35, 47)
    else:
        driver.invoke_native_menu("File/Open...")
    driver.wait_idle()
    driver.type_text(str(document))
    driver.key("return")
    driver.wait_idle()


def _capture(driver, name):
    path = ARTIFACTS_DIR / "word_open_repaint" / f"{name}.bmp"
    path.parent.mkdir(parents=True, exist_ok=True)
    driver.screenshot(path)
    image = Image.open(path).convert("RGB")
    path.unlink()
    return image.crop((40, 100, 990, 720))


def run(scenario):
    original = scenario.driver
    _open(original, README_DOC)
    _open(original, TECHREF_DOC)
    if original.state()["docCpMac"] != 141342:
        raise AssertionError("TECHREF did not become the active document")
    sequential = _capture(original, "sequential")
    original.stop()

    fresh = WordDriver(original.binary, headless=original.headless,
                       startup_timeout=original.startup_timeout,
                       env=original.extra_env)
    try:
        fresh.start()
        _open(fresh, TECHREF_DOC)
        expected = _capture(fresh, "fresh")
    finally:
        fresh.stop(allow_already_exited=True)
    scenario.driver = original

    difference = ImageChops.difference(sequential, expected)
    if difference.getbbox() is not None:
        raise AssertionError(
            "new document pixels differ from a fresh open; covered document "
            f"likely painted through (bbox={difference.getbbox()})")
