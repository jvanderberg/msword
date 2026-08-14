"""TECHREF's authentic footer table and embedded WMF render through the UI."""

from __future__ import annotations

import hashlib
from pathlib import Path

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


REPO = Path(__file__).resolve().parents[2]
DOCUMENT = REPO / "src" / "OpusProg" / "techref.doc"
SOURCE_SHA256 = "0e42850e5929e15c84b812f4fabae80b8b50f7359ffeef4d1941ea4f9575f600"
FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
FOOTER_ROW = (430, 346)
EDIT_BUTTON = (584, 334)
FOOTER_CLOSE = (503, 486)


def _open(driver) -> None:
    if driver.headless:
        driver.click(*FILE_MENU)
        driver.wait_idle()
        driver.click(*FILE_OPEN)
    else:
        driver.invoke_native_menu("File/Open...")
    driver.wait_idle()
    driver.type_text(str(DOCUMENT))
    driver.key("return")
    driver.wait_idle()


def _open_footer(driver) -> None:
    driver.invoke_native_menu("Edit/Header/Footer...")
    driver.wait_idle()
    driver.click(*FOOTER_ROW)
    driver.click(*EDIT_BUTTON)
    driver.wait_idle()


def _capture_and_assert(driver, name: str) -> None:
    artifacts = ARTIFACTS_DIR / "word_techref_footer_picture"
    artifacts.mkdir(parents=True, exist_ok=True)
    bitmap = artifacts / f"{name}.bmp"
    png = artifacts / f"{name}.png"
    driver.screenshot(bitmap)
    image = Image.open(bitmap).convert("RGB")
    image.save(png)
    bitmap.unlink()

    # The authentic footer occupies the lower split pane: trademark text at
    # left and TECHREF's neutral-gray Microsoft wordmark in the second cell.
    footer = image.crop((15, 500, min(620, image.width), min(565, image.height)))
    dark = sum(max(pixel) < 100 for pixel in footer.getdata())
    gray = sum(
        70 <= red <= 190 and abs(red - green) <= 4 and abs(green - blue) <= 4
        for red, green, blue in footer.getdata()
    )
    if dark < 350 or gray < 1_000:
        raise AssertionError(
            "TECHREF footer text/wordmark did not visibly render: "
            f"dark={dark}, gray={gray}")


def run(scenario):
    driver = scenario.driver
    source_hash = hashlib.sha256(DOCUMENT.read_bytes()).hexdigest()
    if source_hash != SOURCE_SHA256:
        raise AssertionError(f"authentic TECHREF fixture changed: {source_hash}")

    _open(driver)
    state = driver.state()
    # Headed SDL/AppKit starts background pagination lazily, so its status-line
    # page count may still be unavailable here; the exact body extent is not.
    if state["docCpMac"] != 141342 or (
            driver.headless and state["statusPageCount"] != 92):
        raise AssertionError(f"TECHREF semantic profile changed: {state}")

    # AppKit menus do not exist in the headless backend. The headed pass below
    # intentionally uses the same native menu and Header/Footer dialog a user
    # uses, rather than a test-only image extraction hook.
    if driver.headless:
        return

    _open_footer(driver)
    if driver.state()["docCpMac"] != 120:
        raise AssertionError("Footer display subdocument was not selected")
    _capture_and_assert(driver, "fresh-open")

    driver.click(*FOOTER_CLOSE)
    driver.wait_idle()
    _open_footer(driver)
    if driver.state()["docCpMac"] != 120:
        raise AssertionError("Footer did not survive close and reopen")
    _capture_and_assert(driver, "reopened")

    if hashlib.sha256(DOCUMENT.read_bytes()).hexdigest() != SOURCE_SHA256:
        raise AssertionError("viewing TECHREF modified the authentic source")
