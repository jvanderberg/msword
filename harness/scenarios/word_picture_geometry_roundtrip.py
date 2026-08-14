"""Picture scale/crop gestures and their native Save/Open persistence."""

from __future__ import annotations

import struct
from pathlib import Path

from PIL import Image

from word_harness.driver import WordDriver
from word_harness.scenario import ARTIFACTS_DIR


INSERT_MENU = (135, 9)
INSERT_PICTURE = (155, 163)
VIEW_MENU = (92, 9)
VIEW_FULL_MENUS = (112, 145)
FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
FILE_SAVE_AS = (40, 101)
BMP_PATH = Path("/private/tmp/word-picture-geometry.bmp")
DOC_PATH = Path("/private/tmp/word-picture-geometry.doc")


def _write_probe(path: Path) -> None:
    width, height = 96, 64
    stride = (width * 3 + 3) & ~3
    rows = bytearray()
    for stored_y in range(height):
        y = height - 1 - stored_y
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
    bits_offset = 54
    path.write_bytes(
        struct.pack("<2sIHHI", b"BM", bits_offset + len(rows), 0, 0,
                    bits_offset) +
        struct.pack("<IiiHHIIiiII", 40, width, height, 1, 24, 0,
                    len(rows), 0, 0, 0, 0) + rows)


def _replace_dialog_text(driver, text):
    driver.key("a", mods="ctrl")
    driver.type_text(text)
    driver.key("return")
    driver.wait_idle()


def _insert(driver):
    driver.click(*INSERT_MENU)
    driver.wait_idle()
    driver.click(*INSERT_PICTURE)
    driver.wait_idle()
    _replace_dialog_text(driver, str(BMP_PATH))


def _drag(driver, start, end, *, shift=False):
    if shift:
        driver.key("shift", action="down")
    driver.send_batch([
        {"cmd": "mouse", "x": start[0], "y": start[1],
         "button": "left", "action": "down"},
        {"cmd": "mouse", "x": end[0], "y": end[1],
         "button": "left", "action": "move"},
        {"cmd": "mouse", "x": end[0], "y": end[1],
         "button": "left", "action": "up"},
    ])
    if shift:
        driver.key("shift", action="up")
    driver.wait_idle()


def _probe_components(driver, checkpoint):
    path = (ARTIFACTS_DIR / "word_picture_geometry_roundtrip" /
            f"{checkpoint}.bmp")
    driver.screenshot(path)
    image = Image.open(path).convert("RGB")
    pixels = image.load()

    def color(red, green, blue):
        if red > 160 and green < 80 and blue < 80:
            return "red"
        if green > 120 and red < 80 and blue < 100:
            return "green"
        if blue > 150 and red < 80 and green < 130:
            return "blue"
        if red > 180 and green > 150 and blue < 80:
            return "yellow"
        return None

    pending = {
        (x, y)
        for y in range(80, 200)
        for x in range(15, 300)
        if color(*pixels[x, y]) is not None
    }
    components = []
    while pending:
        seed = pending.pop()
        queue = [seed]
        points = [seed]
        while queue:
            x, y = queue.pop()
            for neighbor in ((x - 1, y), (x + 1, y),
                             (x, y - 1), (x, y + 1)):
                if neighbor in pending:
                    pending.remove(neighbor)
                    queue.append(neighbor)
                    points.append(neighbor)
        if len(points) >= 200:
            counts = {name: 0 for name in ("red", "green", "blue", "yellow")}
            for x, y in points:
                counts[color(*pixels[x, y])] += 1
            components.append({
                "bbox": (min(x for x, _ in points), min(y for _, y in points),
                         max(x for x, _ in points) + 1,
                         max(y for _, y in points) + 1),
                "colors": counts,
            })
    components.sort(key=lambda item: item["bbox"])
    if len(components) != 2:
        raise AssertionError(
            f"expected distinct scaled and cropped pictures: {components}")
    return components


def run(scenario):
    original = scenario.driver
    BMP_PATH.unlink(missing_ok=True)
    DOC_PATH.unlink(missing_ok=True)
    _write_probe(BMP_PATH)
    try:
        original.click(*VIEW_MENU)
        original.wait_idle()
        original.click(*VIEW_FULL_MENUS)
        original.wait_idle()
        _insert(original)
        # Select the first picture and Shift-drag its bottom-right handle to
        # scale it to roughly two-thirds size via Word's DragPicFrame path.
        original.click(70, 115)
        original.wait_idle()
        _drag(original, (116, 149), (86, 129), shift=True)

        original.key("end")
        _insert(original)
        # Select the second picture, then drag its right-middle handle left.
        # Without Shift this is an authentic crop, not a scale.
        original.click(140, 120)
        original.wait_idle()
        _drag(original, (182, 120), (128, 120))
        # Clicking outside the picture is required to remove its colored drag
        # handles. Keyboard End can leave a graphics selection active, which
        # makes a pre-save pixel measurement differ from the reopened,
        # unselected rendering by one edge pixel.
        original.click(300, 220)
        original.wait_idle()

        before = _probe_components(original, "formatted")
        scaled, cropped = before
        if scaled["bbox"][2] - scaled["bbox"][0] >= 80:
            raise AssertionError(f"scale gesture did not reduce width: {scaled}")
        if cropped["colors"]["red"] < 500 or cropped["colors"]["green"] < 500:
            raise AssertionError(f"crop removed the retained left half: {cropped}")
        if cropped["colors"]["blue"] or cropped["colors"]["yellow"]:
            raise AssertionError(f"right-half colors survived crop: {cropped}")

        original.click(*FILE_MENU)
        original.wait_idle()
        original.click(*FILE_SAVE_AS)
        original.wait_idle()
        _replace_dialog_text(original, str(DOC_PATH))
        if not DOC_PATH.exists() or DOC_PATH.stat().st_size < 1024:
            raise AssertionError("Save As did not persist picture geometry")
        original.stop()

        reopened = WordDriver(
            original.binary, headless=original.headless,
            startup_timeout=original.startup_timeout, env=original.extra_env)
        try:
            reopened.start()
            reopened.click(*FILE_MENU)
            reopened.wait_idle()
            reopened.click(*FILE_OPEN)
            reopened.wait_idle()
            _replace_dialog_text(reopened, str(DOC_PATH))
            after = _probe_components(reopened, "reopened")
            if after != before:
                raise AssertionError(
                    "scaled/cropped pixels or extents changed across Save/Open: "
                    f"before={before}, after={after}")
        finally:
            reopened.stop()
            scenario.driver = original
    finally:
        BMP_PATH.unlink(missing_ok=True)
        DOC_PATH.unlink(missing_ok=True)
