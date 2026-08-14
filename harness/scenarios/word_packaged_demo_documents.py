"""Every document shipped beside the macOS app opens and visibly renders."""

from __future__ import annotations

from pathlib import Path

from PIL import Image

from word_harness.driver import WordDriver
from word_harness.scenario import ARTIFACTS_DIR


REPO = Path(__file__).resolve().parents[2]
MANIFEST = REPO / "src" / "port" / "macos" / "package" / "demo_documents.txt"
FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)


def _manifest_documents() -> list[Path]:
    documents = []
    for raw_line in MANIFEST.read_text().splitlines():
        relative = raw_line.strip()
        if relative and not relative.startswith("#"):
            documents.append(REPO / relative)
    if not documents:
        raise AssertionError("the packaged demo manifest is empty")
    return documents


def _open(driver: WordDriver, document: Path) -> None:
    driver.click(*FILE_MENU)
    driver.wait_idle()
    driver.click(*FILE_OPEN)
    driver.wait_idle()
    driver.type_text(str(document))
    driver.key("return")
    driver.wait_idle()
    driver.ping()


def _capture(driver: WordDriver, name: str) -> Image.Image:
    artifact_dir = ARTIFACTS_DIR / "word_packaged_demo_documents"
    artifact_dir.mkdir(parents=True, exist_ok=True)
    bitmap = artifact_dir / f"{name}.bmp"
    png = artifact_dir / f"{name}.png"
    driver.screenshot(bitmap)
    image = Image.open(bitmap).convert("RGB")
    image.save(png)
    bitmap.unlink()
    return image


def _probe_components(image: Image.Image) -> list[tuple[int, int, int, int]]:
    def is_probe(red: int, green: int, blue: int) -> bool:
        return ((red > 160 and green < 80 and blue < 80) or
                (green > 120 and red < 80 and blue < 100) or
                (blue > 150 and red < 80 and green < 130) or
                (red > 180 and green > 150 and blue < 80))

    pending = {
        (x, y)
        for y in range(80, min(image.height, 260))
        for x in range(15, min(image.width, 800))
        if is_probe(*image.getpixel((x, y)))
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
            components.append((
                min(x for x, _ in points), min(y for _, y in points),
                max(x for x, _ in points) + 1,
                max(y for _, y in points) + 1,
            ))
    return sorted(components)


def run(scenario):
    original = scenario.driver
    original.stop()
    image_expectations = {
        "Picture Gallery.doc": 6,
        "Picture Layout.doc": 2,
    }

    for document in _manifest_documents():
        if not document.is_file():
            raise AssertionError(f"packaged demo is missing: {document}")
        driver = WordDriver(
            original.binary,
            headless=original.headless,
            startup_timeout=original.startup_timeout,
            env=original.extra_env,
            output_path=original.output_path,
        )
        try:
            driver.start()
            _open(driver, document)
            state = driver.state()
            if (state["focusClass"] != "OpusWwd" or
                    state["docCpMac"] <= 3):
                raise AssertionError(
                    f"{document.name} did not open as a document: {state}")

            image = _capture(driver, document.stem.lower().replace(" ", "-"))
            expected_pictures = image_expectations.get(document.name)
            if expected_pictures is not None:
                components = _probe_components(image)
                if len(components) != expected_pictures:
                    raise AssertionError(
                        f"{document.name} expected {expected_pictures} visible "
                        f"embedded pictures, found {len(components)}: {components}")
            else:
                viewport = image.crop((20, 84, min(995, image.width),
                                       min(730, image.height)))
                ink = sum(max(pixel) < 160 for pixel in viewport.getdata())
                if ink < 500:
                    raise AssertionError(
                        f"{document.name} opened with a blank viewport "
                        f"({ink} dark pixels)")
        finally:
            driver.stop()
    scenario.driver = original
