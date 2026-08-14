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
    if driver.headless:
        driver.click(*FILE_MENU)
        driver.wait_idle()
        driver.click(*FILE_OPEN)
    else:
        driver.invoke_native_menu("File/Open...")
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


def _assert_authentic_techref(document: Path, state: dict) -> None:
    """Pin the shipped file to the original Word 1.1a picture-bearing doc.

    TECHREF's sole picture character is in its header subdocument.  Its CHPX
    points at an actual 3.5K Windows metafile, rather than a generated color
    probe.  This structural check prevents the authentic sample quietly being
    replaced with one of the synthetic picture fixtures.
    """
    wire = document.read_bytes()
    u16 = lambda offset: int.from_bytes(wire[offset:offset + 2], "little")
    u32 = lambda offset: int.from_bytes(wire[offset:offset + 4], "little")
    if (u16(0) != 0xA59B or u16(2) != 33 or u16(4) != 0x2090 or
            not (u16(10) & 0x0008)):
        raise AssertionError("TECHREF is not the authentic picture-bearing Word 1.1a file")
    if state["statusPageCount"] != 92 or state["docCpMac"] != 141342:
        raise AssertionError(f"TECHREF semantic profile changed: {state}")

    fc_min = u32(24)
    text_and_headers = u32(52) + u32(56) + u32(60)
    picture_cps = [index for index, value in
                   enumerate(wire[fc_min:fc_min + text_and_headers])
                   if value == 0x01]
    if picture_cps != [141456]:
        raise AssertionError(f"TECHREF picture character changed: {picture_cps}")

    # The last CHPX FKP assigns the picture character a 12-byte CHP whose
    # low 24-bit fcPic is 141860. The PIC header is 46 bytes, followed by a
    # standard WMF header (type=1, header-size=9, version=0x0100).
    picture_fc = 141860
    if wire[picture_fc + 46:picture_fc + 52] != b"\x01\x00\x09\x00\x00\x01":
        raise AssertionError("TECHREF's original embedded Windows metafile is missing")


def _assert_visible_techref_logo(image: Image.Image, state: dict) -> None:
    """The derived sample must visibly show TECHREF's historical wordmark."""
    if state["docCpMac"] != 287:
        raise AssertionError(f"TECHREF logo sample profile changed: {state}")
    viewport = image.crop((20, 80, min(650, image.width),
                           min(350, image.height)))
    gray_logo_pixels = sum(
        70 <= red <= 180 and abs(red - green) < 4 and abs(green - blue) < 4
        for red, green, blue in viewport.getdata()
    )
    if gray_logo_pixels < 10_000:
        raise AssertionError(
            "TECHREF's authentic Microsoft wordmark is not visibly rendered: "
            f"{gray_logo_pixels} gray pixels")


def run(scenario):
    original = scenario.driver
    original.stop()
    documents = _manifest_documents()
    expected_names = {"README.DOC", "techref.doc", "crmanual.doc",
                      "TECHREF Logo Sample.doc"}
    if {document.name for document in documents} != expected_names:
        raise AssertionError(
            "user-facing demos must be the authentic corpus plus its clearly "
            "labeled visible-image sample: "
            f"{documents}")
    for document in documents:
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

            if document.name.lower() == "techref.doc":
                _assert_authentic_techref(document, state)
                title = state.get("windowTitle", "")
                if ("techref.doc" not in title.lower() or
                        "d000" in title.lower() or "w95temp" in title.lower()):
                    raise AssertionError(
                        f"TECHREF caption leaked its staging alias: {title!r}")
            if document.name.lower() == "crmanual.doc":
                if (state["statusPageCount"] != 9 or
                        state["docCpMac"] != 14634):
                    raise AssertionError(
                        f"CRMANUAL semantic profile changed: {state}")

            image = _capture(driver, document.stem.lower().replace(" ", "-"))
            if document.name == "TECHREF Logo Sample.doc":
                _assert_visible_techref_logo(image, state)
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
