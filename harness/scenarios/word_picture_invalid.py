"""Malformed BMP inputs must fail without inserting data, hanging, or crashing."""

from __future__ import annotations

import struct
import io
import zlib
from pathlib import Path

from PIL import Image


VIEW_MENU = (92, 9)
VIEW_FULL_MENUS = (112, 145)
INSERT_MENU = (135, 9)
INSERT_PICTURE = (155, 163)
ROOT = Path("/private/tmp")


def _file_header(size: int, bits_offset: int = 54) -> bytes:
    return struct.pack("<2sIHHI", b"BM", size, 0, 0, bits_offset)


def _info_header(width: int, height: int, *, bpp: int = 24,
                 colors: int = 0) -> bytes:
    return struct.pack(
        "<IiiHHIIiiII", 40, width, height, 1, bpp, 0, 0, 0, 0, colors, 0
    )


def _write_bad_inputs() -> list[Path]:
    def png_chunk(kind: bytes, payload: bytes) -> bytes:
        return (struct.pack(">I", len(payload)) + kind + payload +
                struct.pack(">I", zlib.crc32(kind + payload) & 0xFFFFFFFF))

    oversized_png = (b"\x89PNG\r\n\x1a\n" +
                     png_chunk(b"IHDR", struct.pack(">IIBBBBB", 20000, 20000,
                                                            8, 2, 0, 0, 0)) +
                     png_chunk(b"IEND", b""))
    jpeg_buffer = io.BytesIO()
    Image.new("RGB", (1, 1), (1, 2, 3)).save(jpeg_buffer, format="JPEG")
    oversized_jpeg = bytearray(jpeg_buffer.getvalue())
    sof = oversized_jpeg.find(b"\xff\xc0")
    if sof < 0:
        raise AssertionError("test JPEG has no baseline SOF marker")
    oversized_jpeg[sof + 5:sof + 9] = struct.pack(">HH", 20000, 20000)
    tiff_buffer = io.BytesIO()
    Image.new("L", (1, 1), 255).save(tiff_buffer, format="TIFF")
    oversized_tiff = bytearray(tiff_buffer.getvalue())
    if oversized_tiff[:4] != b"II*\0":
        raise AssertionError("test TIFF is not little-endian classic TIFF")
    ifd_offset = struct.unpack_from("<I", oversized_tiff, 4)[0]
    entry_count = struct.unpack_from("<H", oversized_tiff, ifd_offset)[0]
    dimensions_patched = 0
    for index in range(entry_count):
        entry = ifd_offset + 2 + index * 12
        tag, value_type, count = struct.unpack_from("<HHI", oversized_tiff,
                                                    entry)
        if tag not in (256, 257) or count != 1:
            continue
        if value_type == 3:
            struct.pack_into("<HH", oversized_tiff, entry + 8, 20000, 0)
        elif value_type == 4:
            struct.pack_into("<I", oversized_tiff, entry + 8, 20000)
        else:
            raise AssertionError(f"unexpected TIFF dimension type {value_type}")
        dimensions_patched += 1
    if dimensions_patched != 2:
        raise AssertionError("test TIFF dimensions were not found")
    cases = {
        "short-header": b"BM",
        "truncated-bits": _file_header(64) + _info_header(96, 64) + b"\0" * 10,
        "truncated-32bpp": (
            _file_header(70) + _info_header(96, 64, bpp=32) + b"\0" * 16
        ),
        "huge-width": _file_header(54) + _info_header(0x7FFFFFFF, 64),
        "oversized-palette": (
            _file_header(54) + _info_header(16, 16, bpp=8,
                                            colors=0xFFFFFFFF)
        ),
        "impossible-offset": _file_header(54, 999) + _info_header(1, 1),
        "malformed-png": b"\x89PNG\r\n\x1a\nnot an image",
        "malformed-jpeg": b"\xff\xd8\xff\xe0not an image",
        "oversized-png": oversized_png,
        "oversized-jpeg": bytes(oversized_jpeg),
        "malformed-tiff": b"II*\0not an image",
        "oversized-tiff": bytes(oversized_tiff),
        # Content sniffing must not let TIFF bytes hidden under another
        # extension bypass the bounded ImageIO conversion boundary.
        "tiff-disguised-bmp": tiff_buffer.getvalue(),
        # A structurally ordinary Win16 WMF header plus EOF record.  Direct
        # WMF Insert is deliberately unsupported on macOS; it must fail before
        # the backend's unimplemented general metafile playback path.
        "unsupported-wmf": (
            struct.pack("<HHHIHIH", 1, 9, 0x0300, 12, 0, 3, 0) +
            struct.pack("<IH", 3, 0)
        ),
    }
    paths = []
    for name, data in cases.items():
        suffix = ".png" if name.endswith("png") else (
            ".jpg" if name.endswith("jpeg") else (
                ".tiff" if name.endswith("tiff") else (
                    ".wmf" if name.endswith("wmf") else ".bmp")))
        path = ROOT / f"word-picture-invalid-{name}{suffix}"
        path.write_bytes(data)
        paths.append(path)
    return paths


def _attempt_insert(driver, path: Path) -> None:
    before = driver.state()
    driver.click(*INSERT_MENU)
    driver.wait_idle()
    driver.click(*INSERT_PICTURE)
    driver.wait_idle()
    driver.key("a", mods="ctrl")
    driver.type_text(str(path))
    driver.key("return")
    driver.wait_idle()
    driver.ping()
    # Import errors may leave the filename dialog available for correction.
    if driver.state()["focusClass"] == "EDIT":
        driver.key("escape")
        driver.wait_idle()
    state = driver.state()
    # The original command may retain its textual IMPORT field on failure;
    # it must not manufacture a picture result or unbounded document data.
    # The authentic failed IMPORT field adds up to 48 bytes of field syntax
    # around the selected path; anything beyond that indicates imported or
    # otherwise unbounded payload data.
    document_growth = state["docCpMac"] - before["docCpMac"]
    if state["dyp"] > 24 or document_growth > len(str(path)) + 48:
        raise AssertionError(f"malformed BMP produced a picture/result: {path}: {state}")
    driver.ping()


def run(scenario):
    driver = scenario.driver
    paths = _write_bad_inputs()
    try:
        driver.click(*VIEW_MENU)
        driver.wait_idle()
        driver.click(*VIEW_FULL_MENUS)
        driver.wait_idle()
        for path in paths:
            _attempt_insert(driver, path)
    finally:
        for path in paths:
            path.unlink(missing_ok=True)
