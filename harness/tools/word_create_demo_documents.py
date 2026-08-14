#!/usr/bin/env python3
"""Regenerate the two picture-bearing documents shipped in the macOS zip."""

from __future__ import annotations

import argparse
import sys
import tempfile
from pathlib import Path

from PIL import Image

HARNESS = Path(__file__).resolve().parents[1]
REPO = HARNESS.parent
sys.path.insert(0, str(HARNESS))
sys.path.insert(0, str(HARNESS / "scenarios"))

from word_harness.driver import WordDriver  # noqa: E402
import word_picture_geometry_roundtrip as geometry  # noqa: E402
import word_picture_roundtrip as gallery  # noqa: E402


OUTPUT = REPO / "src" / "port" / "macos" / "package" / "demo"


def save_as(driver: WordDriver, path: Path) -> None:
    driver.click(*gallery.FILE_MENU)
    driver.wait_idle()
    driver.click(*gallery.FILE_SAVE_AS)
    driver.wait_idle()
    gallery._replace_dialog_text(driver, str(path))
    if not path.exists() or path.stat().st_size < 1024:
        raise RuntimeError(f"Word did not save {path}")


def enable_full_menus(driver: WordDriver) -> None:
    driver.click(*gallery.VIEW_MENU)
    driver.wait_idle()
    driver.click(*gallery.VIEW_FULL_MENUS)
    driver.wait_idle()


def create_gallery(binary: Path, work: Path, output: Path) -> None:
    bmp = work / "probe.bmp"
    top_down = work / "probe-top-down.bmp"
    bmp32 = work / "probe-32.bmp"
    png = work / "probe.png"
    jpeg = work / "probe.jpg"
    tiff = work / "probe.tiff"
    gallery._write_probe_bmp(bmp)
    gallery._write_probe_bmp(top_down, top_down=True)
    gallery._write_probe_bmp32(bmp32)
    probe = Image.open(bmp).convert("RGB")
    probe.save(png, format="PNG")
    probe.save(jpeg, format="JPEG", quality=95, subsampling=0)
    probe.save(tiff, format="TIFF", compression="packbits")

    with WordDriver(binary) as driver:
        enable_full_menus(driver)
        for picture in (bmp, top_down, png, jpeg, tiff, bmp32):
            gallery._insert_picture(driver, picture)
        save_as(driver, output)


def create_layout(binary: Path, work: Path, output: Path) -> None:
    picture = work / "layout-probe.bmp"
    geometry._write_probe(picture)
    old_picture = geometry.BMP_PATH
    geometry.BMP_PATH = picture
    try:
        with WordDriver(binary) as driver:
            enable_full_menus(driver)
            geometry._insert(driver)
            driver.click(70, 127)
            driver.wait_idle()
            geometry._drag(driver, (116, 161), (86, 141), shift=True)
            driver.key("end")
            geometry._insert(driver)
            driver.click(140, 132)
            driver.wait_idle()
            geometry._drag(driver, (182, 132), (128, 132))
            driver.click(300, 232)
            driver.wait_idle()
            save_as(driver, output)
    finally:
        geometry.BMP_PATH = old_picture


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", type=Path, required=True)
    args = parser.parse_args()
    binary = args.binary.resolve()
    OUTPUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="word-demo-docs-") as temp:
        work = Path(temp)
        gallery_document = work / "Picture Gallery.doc"
        layout_document = work / "Picture Layout.doc"
        create_gallery(binary, work, gallery_document)
        create_layout(binary, work, layout_document)
        # Generate away from the checked-in destinations so rerunning the tool
        # never encounters Word's interactive overwrite-confirmation dialog.
        gallery_document.replace(OUTPUT / gallery_document.name)
        layout_document.replace(OUTPUT / layout_document.name)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
