"""Insert a BMP, render it, save it, and reopen it in a fresh Word process."""

from __future__ import annotations

import struct
from pathlib import Path

from PIL import Image

from word_harness.driver import WordDriver
from word_harness.scenario import ARTIFACTS_DIR


VIEW_MENU = (92, 9)
VIEW_FULL_MENUS = (112, 145)
INSERT_MENU = (135, 9)
INSERT_PICTURE = (155, 163)
FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
FILE_SAVE_AS = (40, 101)

BMP_PATH = Path("/private/tmp/word-picture-roundtrip.bmp")
TOP_DOWN_BMP_PATH = Path("/private/tmp/word-picture-roundtrip-top-down.bmp")
PNG_PATH = Path("/private/tmp/word-picture-roundtrip.png")
JPEG_PATH = Path("/private/tmp/word-picture-roundtrip.jpg")
TIFF_PATH = Path("/private/tmp/word-picture-roundtrip.tiff")
BMP32_PATH = Path("/private/tmp/word-picture-roundtrip-32.bmp")
DOC_PATH = Path("/private/tmp/word-picture-roundtrip.doc")


def _write_probe_bmp(path: Path, *, top_down: bool = False) -> None:
    """Write a deterministic 96x64 24-bpp bitmap with four color blocks."""
    width, height = 96, 64
    stride = (width * 3 + 3) & ~3
    rows = bytearray()
    for stored_y in range(height):
        y = stored_y if top_down else height - 1 - stored_y
        row = bytearray()
        for x in range(width):
            if x < 3 or x >= width - 3 or y < 3 or y >= height - 3:
                rgb = (0, 0, 0)
            elif y < height // 2:
                rgb = (220, 20, 20) if x < width // 2 else (20, 80, 220)
            else:
                rgb = (20, 180, 60) if x < width // 2 else (245, 205, 20)
            row.extend((rgb[2], rgb[1], rgb[0]))
        row.extend(b"\0" * (stride - width * 3))
        rows.extend(row)

    bits_offset = 14 + 40
    file_size = bits_offset + len(rows)
    file_header = struct.pack("<2sIHHI", b"BM", file_size, 0, 0, bits_offset)
    info_header = struct.pack(
        "<IiiHHIIiiII", 40, width, -height if top_down else height,
        1, 24, 0, len(rows), 0, 0, 0, 0
    )
    path.write_bytes(file_header + info_header + rows)


def _write_probe_bmp32(path: Path) -> None:
    """Write the same probe as an uncompressed 32-bpp bottom-up BGRX DIB."""
    width, height = 96, 64
    rows = bytearray()
    for stored_y in range(height):
        y = height - 1 - stored_y
        for x in range(width):
            if x < 3 or x >= width - 3 or y < 3 or y >= height - 3:
                rgb = (0, 0, 0)
            elif y < height // 2:
                rgb = (220, 20, 20) if x < width // 2 else (20, 80, 220)
            else:
                rgb = (20, 180, 60) if x < width // 2 else (245, 205, 20)
            rows.extend((rgb[2], rgb[1], rgb[0], 0))
    bits_offset = 14 + 40
    file_header = struct.pack(
        "<2sIHHI", b"BM", bits_offset + len(rows), 0, 0, bits_offset)
    info_header = struct.pack(
        "<IiiHHIIiiII", 40, width, height, 1, 32, 0, len(rows),
        0, 0, 0, 0)
    path.write_bytes(file_header + info_header + rows)


def _assert_probe_visible(driver: WordDriver, checkpoint: str,
                          *, copies: int = 1) -> list[tuple[int, int, int, int]]:
    artifact = ARTIFACTS_DIR / "word_picture_roundtrip" / f"{checkpoint}.bmp"
    driver.screenshot(artifact)
    image = Image.open(artifact).convert("RGB")
    pixels = list(image.getdata())
    counts = {
        "red": sum(r > 160 and g < 80 and b < 80 for r, g, b in pixels),
        "green": sum(g > 120 and r < 80 and b < 100 for r, g, b in pixels),
        "blue": sum(b > 150 and r < 80 and g < 130 for r, g, b in pixels),
        "yellow": sum(r > 180 and g > 150 and b < 80 for r, g, b in pixels),
    }
    if min(counts.values()) < 300 * copies:
        raise AssertionError(f"embedded picture is not visibly rendered: {counts}")

    # Global color totals alone do not prove repeated pictures retained their
    # individual layout: one sufficiently large image (or several pictures
    # collapsed at the same origin) can satisfy those totals. Find connected
    # components in the distinctive four-color payload and require one
    # independently visible extent per inserted picture.
    def is_probe(red: int, green: int, blue: int) -> bool:
        return ((red > 160 and green < 80 and blue < 80) or
                (green > 120 and red < 80 and blue < 100) or
                (blue > 150 and red < 80 and green < 130) or
                (red > 180 and green > 150 and blue < 80))

    probe_pixels = {
        (x, y)
        for y in range(60, min(image.height, 250))
        for x in range(15, min(image.width, 800))
        if is_probe(*image.getpixel((x, y)))
    }
    components = []
    while probe_pixels:
        seed = probe_pixels.pop()
        pending = [seed]
        points = [seed]
        while pending:
            x, y = pending.pop()
            for neighbor in ((x - 1, y), (x + 1, y),
                             (x, y - 1), (x, y + 1)):
                if neighbor in probe_pixels:
                    probe_pixels.remove(neighbor)
                    pending.append(neighbor)
                    points.append(neighbor)
        if len(points) >= 300:
            components.append((
                min(x for x, _ in points), min(y for _, y in points),
                max(x for x, _ in points) + 1, max(y for _, y in points) + 1,
            ))
    components.sort()
    if len(components) != copies:
        raise AssertionError(
            f"expected {copies} independently visible pictures, found "
            f"{len(components)}: {components}; colors={counts}")
    return components


def _replace_dialog_text(driver: WordDriver, text: str) -> None:
    driver.key("a", mods="ctrl")
    driver.type_text(text)
    driver.key("return")
    driver.wait_idle()


def _insert_picture(driver: WordDriver, path: Path) -> None:
    driver.click(*INSERT_MENU)
    driver.wait_idle()
    driver.click(*INSERT_PICTURE)
    driver.wait_idle()
    _replace_dialog_text(driver, str(path))


def run(scenario):
    original = scenario.driver
    BMP_PATH.unlink(missing_ok=True)
    TOP_DOWN_BMP_PATH.unlink(missing_ok=True)
    PNG_PATH.unlink(missing_ok=True)
    JPEG_PATH.unlink(missing_ok=True)
    TIFF_PATH.unlink(missing_ok=True)
    BMP32_PATH.unlink(missing_ok=True)
    DOC_PATH.unlink(missing_ok=True)
    _write_probe_bmp(BMP_PATH)
    _write_probe_bmp(TOP_DOWN_BMP_PATH, top_down=True)
    _write_probe_bmp32(BMP32_PATH)
    probe = Image.open(BMP_PATH).convert("RGB")
    probe.save(PNG_PATH, format="PNG")
    probe.save(JPEG_PATH, format="JPEG", quality=95, subsampling=0)
    probe.save(TIFF_PATH, format="TIFF", compression="packbits")

    original.click(*VIEW_MENU)
    original.wait_idle()
    original.click(*VIEW_FULL_MENUS)
    original.wait_idle()
    # Repeated insertion exercises distinct staging files and picture records;
    # the middle image uses the signed-height top-down DIB representation.
    _insert_picture(original, BMP_PATH)
    _insert_picture(original, TOP_DOWN_BMP_PATH)
    _insert_picture(original, PNG_PATH)
    _insert_picture(original, JPEG_PATH)
    _insert_picture(original, TIFF_PATH)
    _insert_picture(original, BMP32_PATH)
    inserted = original.state()
    if inserted["docCpMac"] < 190 or inserted["focusClass"] == "EDIT":
        raise AssertionError(f"Insert Picture did not finish: {inserted}")
    inserted_boxes = _assert_probe_visible(original, "inserted", copies=6)

    original.click(*FILE_MENU)
    original.wait_idle()
    original.click(*FILE_SAVE_AS)
    original.wait_idle()
    _replace_dialog_text(original, str(DOC_PATH))
    if not DOC_PATH.exists() or DOC_PATH.stat().st_size < 1024:
        raise AssertionError("Save As did not persist the picture document")
    original.stop()

    reopened = WordDriver(
        original.binary,
        headless=original.headless,
        startup_timeout=original.startup_timeout,
        env=original.extra_env,
    )
    try:
        reopened.start()
        reopened.click(*FILE_MENU)
        reopened.wait_idle()
        reopened.click(*FILE_OPEN)
        reopened.wait_idle()
        _replace_dialog_text(reopened, str(DOC_PATH))
        opened = reopened.state()
        if opened["docCpMac"] < 190 or opened["focusClass"] == "EDIT":
            raise AssertionError(f"saved picture document did not reopen: {opened}")
        reopened_boxes = _assert_probe_visible(reopened, "reopened", copies=6)
        if reopened_boxes != inserted_boxes:
            raise AssertionError(
                "picture extents changed across Save/Open: "
                f"inserted={inserted_boxes}, reopened={reopened_boxes}")
    finally:
        reopened.stop()
        scenario.driver = original
        BMP_PATH.unlink(missing_ok=True)
        TOP_DOWN_BMP_PATH.unlink(missing_ok=True)
        PNG_PATH.unlink(missing_ok=True)
        JPEG_PATH.unlink(missing_ok=True)
        TIFF_PATH.unlink(missing_ok=True)
        BMP32_PATH.unlink(missing_ok=True)
        DOC_PATH.unlink(missing_ok=True)
