"""Native PDF printing and scaled Print Preview acceptance."""

from __future__ import annotations

import re
import tempfile
import time
from pathlib import Path

from PIL import Image

from word_harness.driver import WordDriver
from word_harness.scenario import ARTIFACTS_DIR


REPO = Path(__file__).resolve().parents[2]
DOCUMENT = REPO / "src/OpusEtAl/cashmere/doc/mathdemo.doc"
PREVIEW_MARKDOWN = """# Preview Alignment

This paragraph and the list below must share the document's left margin.

- A short list item
- A substantially longer list item that exposes accidental centering
- Final item
"""


def _open(driver: WordDriver, document: Path = DOCUMENT) -> None:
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


def run(scenario):
    original = scenario.driver
    original.stop()
    artifact = ARTIFACTS_DIR / "word_printing"
    artifact.mkdir(parents=True, exist_ok=True)
    pdf = artifact / "mathdemo.pdf"
    preview_document = artifact / "preview-alignment.md"
    preview_document.write_text(PREVIEW_MARKDOWN, encoding="ascii")
    pdf.unlink(missing_ok=True)
    env = dict(original.extra_env)
    env.update({
        "WB_PRINTER_DEVICE": "PostScript Printer,PSCRIPT,LPT1:",
        "WB_PRINT_PDF_PATH": str(pdf),
    })
    driver = WordDriver(original.binary, headless=original.headless,
                        startup_timeout=original.startup_timeout, env=env,
                        output_path=original.output_path)
    try:
        driver.start()
        _open(driver)
        if driver.headless:
            driver.click(17, 9)
            driver.wait_idle()
            driver.click(45, 132)
        else:
            driver.invoke_native_menu("File/Print...")
        deadline = time.time() + 20
        while time.time() < deadline and not pdf.exists():
            time.sleep(0.1)
        if not pdf.exists():
            raise AssertionError("Print did not produce a PDF")
        wire = pdf.read_bytes()
        if (not wire.startswith(b"%PDF-") or b"%%EOF" not in wire[-1024:] or
                len(wire) < 10_000):
            raise AssertionError("Print produced an invalid or blank PDF")
        pages = len(re.findall(rb"/Type\s*/Page(?!s)", wire))
        if pages < 1:
            raise AssertionError("printed PDF contains no pages")

        if not driver.headless:
            _open(driver, preview_document)
            list_cp = PREVIEW_MARKDOWN.index("- A short")
            if driver.props(list_cp)["alignment"] != 0:
                raise AssertionError(
                    "Markdown list inherited non-left paragraph alignment")
            driver.invoke_native_menu("File/Print Preview")
            driver.wait_idle()
            time.sleep(1)
            bitmap = artifact / "preview.bmp"
            png = artifact / "preview.png"
            driver.screenshot(bitmap)
            image = Image.open(bitmap).convert("RGB")
            image.save(png)
            bitmap.unlink()
            # A correctly mapped preview has a large white paper rectangle,
            # dark page border, and meaningful ink within that paper.
            paper = image.crop((220, 40, min(800, image.width),
                                min(740, image.height)))
            dark = sum(max(pixel) < 150 for pixel in paper.getdata())
            if dark < 500:
                raise AssertionError("Print Preview rendered blank/unscaled")
            driver.key("escape")
            driver.wait_idle()
            if driver.state()["focusClass"] != "OpusWwd":
                raise AssertionError("Print Preview did not return to editing")
    finally:
        driver.stop()
    scenario.driver = original
