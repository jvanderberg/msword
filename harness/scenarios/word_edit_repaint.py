"""Editing and line movement must match a clean full document repaint."""

from pathlib import Path

from PIL import Image, ImageChops

from word_harness.scenario import ARTIFACTS_DIR


DOCUMENT = Path("/private/tmp/word-edit-repaint.md")


def _open(driver, document):
    if driver.headless:
        driver.click(17, 9)
        driver.click(35, 47)
    else:
        driver.invoke_native_menu("File/Open...")
    driver.wait_idle()
    driver.type_text(str(document))
    driver.key("return")
    driver.wait_idle()


def _capture(driver, name):
    path = ARTIFACTS_DIR / "word_edit_repaint" / f"{name}.bmp"
    path.parent.mkdir(parents=True, exist_ok=True)
    driver.screenshot(path)
    image = Image.open(path).convert("RGB")
    path.unlink()
    # Compare only the document surface; chrome and status fields can update
    # independently of a document repaint.
    return image.crop((20, 95, image.width - 24, image.height - 48))


def run(scenario):
    driver = scenario.driver
    paragraphs = [
        "# Editing repaint regression",
        "",
        "This document mixes **bold text**, *italic text*, and ordinary text "
        "so Word emits adjacent styled runs while laying out each line.",
        "",
    ]
    for index in range(1, 8):
        paragraphs.extend([
            f"## Section {index}",
            "",
            "A deliberately long paragraph moves through the retained "
            "framebuffer when nearby text is edited. It must not leave "
            "characters at the previous line position or right boundary.",
            "",
        ])
    DOCUMENT.write_text("\n".join(paragraphs), encoding="utf-8")
    try:
        _open(driver, DOCUMENT)
        for _ in range(6):
            driver.wheel(-3)
        driver.wait_idle()
        driver.click(350, 260)
        driver.type_text("EDITED ")
        driver.wait_idle()
        incremental = _capture(driver, "incremental")

        driver.repaint()
        driver.wait_idle()
        complete = _capture(driver, "complete")

        difference = ImageChops.difference(incremental, complete)
        if difference.getbbox() is not None:
            changed = sum(
                pixel != (0, 0, 0) for pixel in difference.getdata())
            raise AssertionError(
                "incremental edit pixels differ from a full repaint; stale "
                f"line content remains (bbox={difference.getbbox()}, "
                f"pixels={changed})")
    finally:
        DOCUMENT.unlink(missing_ok=True)
