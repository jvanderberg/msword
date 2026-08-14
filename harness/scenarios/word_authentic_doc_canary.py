"""Semantic/rendering canary for the admitted Word 1.1a Win16 profile.

The separate ``word_authentic_doc_guard`` scenario proves that nearby but
unverified historical profiles remain rejected. This scenario restarts only
its own processes, then exercises enough of README.DOC to catch
decode-without-display, stale viewport, selection, and event-loop regressions.
"""

from __future__ import annotations

import hashlib
import time
from pathlib import Path

from PIL import Image, ImageChops

from word_harness.driver import WordDriver
from word_harness.scenario import ARTIFACTS_DIR


FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
AUTHENTIC_DOC = (Path(__file__).resolve().parents[2]
                 / "src" / "OpusProg" / "README.DOC")
TITLE_PREFIX = "Additional Information About Microsoft Word"
EXPECTED_CP_MAC = 29708
SAVE_COPY = Path("/private/tmp/word-authentic-readme-copy.doc")


def _text(driver, start, length):
    return "".join(chr(driver.char_code(cp))
                   for cp in range(start, start + length))


def _assert_props(driver, cp, expected):
    props = driver.props(cp)
    actual = {key: props[key] for key in expected}
    if actual != expected:
        raise AssertionError(
            f"authentic properties at cp {cp} are wrong: {props}")


def _open_authentic(driver):
    driver.click(*FILE_MENU)
    driver.wait_idle()
    driver.click(*FILE_OPEN)
    driver.wait_idle()
    driver.type_text(str(AUTHENTIC_DOC))
    driver.key("return")
    driver.wait_idle()
    driver.ping()


def _capture_document(driver, name):
    path = ARTIFACTS_DIR / "word_authentic_doc_canary" / f"{name}.bmp"
    driver.screenshot(path)
    image = Image.open(path).convert("RGB").crop((20, 84, 995, 730)).copy()
    path.unlink()
    ink = sum(1 for red, green, blue in image.getdata()
              if red < 80 and green < 80 and blue < 80)
    if ink < 500:
        raise AssertionError(
            f"authentic document viewport is blank at {name} ({ink} dark pixels)")
    return image


def run(scenario):
    # Keep the caller process untouched; this scenario owns its replacement
    # children and never writes the repository fixture itself.
    original = scenario.driver
    original.stop()
    env = dict(original.extra_env)
    canary = WordDriver(
        original.binary,
        headless=original.headless,
        startup_timeout=original.startup_timeout,
        env=env,
        output_path=original.output_path,
    )
    try:
        canary.start()
        _open_authentic(canary)

        opened = canary.state()
        if opened["docCpMac"] != EXPECTED_CP_MAC or opened["focusClass"] != "OpusWwd":
            raise AssertionError(f"authentic README did not settle: {opened}")

        # Query through the live engine, not the file codec, so this covers
        # piece fetch, CHPX/PAPX application, and the native property layout.
        decoded_title = _text(canary, 0, len(TITLE_PREFIX))
        if decoded_title != TITLE_PREFIX:
            raise AssertionError(
                f"authentic title text decoded incorrectly: {decoded_title!r}")
        for cp in (0, len(TITLE_PREFIX) - 1):
            _assert_props(canary, cp, {
                "bold": 1,
                "italic": 0,
                "underline": 1,
                "fontSizeHalfPoints": 24,
                "alignment": 0,
                "leftIndentTwips": 0,
            })

        # Cross-document checks cover CR/LF paragraph boundaries, body text,
        # emphasis, headings, and indents. README contains no picture character
        # (0x01), so image decode remains outside this admitted profile's claim.
        expected_text = {
            53: "ws\r\nSince the publication of the Microso",
            2960: "\r\nIf you need to modify NORMAL.DOT, use ",
            5000: "to find your file.\r\n\x13autonum\x15\tStart Word",
            10000: "the Paragraph Marks option in the View P",
            20000: "ould not experience difficulty making th",
            29000: "the end of the document before choosing ",
        }
        for cp, text in expected_text.items():
            decoded = _text(canary, cp, len(text))
            if decoded != text:
                raise AssertionError(
                    f"authentic text mismatch at cp {cp}: {decoded!r}")
        for cp, expected in {
            100: {"bold": 1, "italic": 1, "underline": 0,
                  "fontSizeHalfPoints": 20, "alignment": 0,
                  "leftIndentTwips": 0},
            1000: {"bold": 0, "italic": 0, "underline": 0,
                   "fontSizeHalfPoints": 20, "alignment": 0,
                   "leftIndentTwips": 720},
            5000: {"bold": 0, "italic": 0, "underline": 0,
                   "fontSizeHalfPoints": 20, "alignment": 0,
                   "leftIndentTwips": 1080},
            29000: {"bold": 0, "italic": 1, "underline": 0,
                    "fontSizeHalfPoints": 20, "alignment": 0,
                    "leftIndentTwips": 1080},
        }.items():
            _assert_props(canary, cp, expected)

        canary.key("home", mods="ctrl")
        canary.wait_idle()
        home = canary.state()
        if home["cpFirst"] != 0 or home["cpLim"] != 0 or not home["fIns"]:
            raise AssertionError(f"Ctrl+Home did not reach document start: {home}")
        home_image = _capture_document(canary, "home")

        canary.key("pagedown")
        canary.wait_idle()
        page_one = canary.state()
        if (page_one["cpFirst"] <= home["cpFirst"] or
                page_one["cpFirst"] != page_one["cpLim"] or
                page_one["focusClass"] != "OpusWwd"):
            raise AssertionError(f"PageDown did not advance the live viewport: {page_one}")
        page_image = _capture_document(canary, "page-down")
        changed = sum(1 for pixel in ImageChops.difference(
            home_image, page_image).getdata() if pixel != (0, 0, 0))
        if changed < 1000:
            raise AssertionError(
                f"PageDown advanced CP without repainting content ({changed} pixels)")
        # CP0's bold title occupies this top text-line band at Home. It occurs
        # only once in the source document. Exact dark-pixel overlap after the
        # CP2962 scroll catches the old framebuffer glyphs surviving behind a
        # newly formatted, indented line without tying the check to a golden.
        title_band = (0, 20, 600, 36)
        home_title = home_image.crop(title_band)
        page_title = page_image.crop(title_band)
        stale_title_pixels = sum(
            max(before) < 80 and max(after) < 80
            for before, after in zip(home_title.getdata(), page_title.getdata())
        )
        # Normal later text can coincidentally share a few glyph pixels with
        # the title (currently about 234); the broken no-scroll framebuffer
        # preserves more than 1,400 exact dark pixels in this mask.
        if stale_title_pixels > 500:
            raise AssertionError(
                "PageDown left CP0 title glyphs in the repainted viewport "
                f"({stale_title_pixels} matching dark pixels)")

        canary.key("pagedown")
        canary.wait_idle()
        page_two = canary.state()
        if page_two["cpFirst"] <= page_one["cpFirst"]:
            raise AssertionError(
                f"second PageDown did not continue scrolling: {page_two}")

        # Use separate Shift down/up events to cover the physical-key path and
        # prove selection remains responsive after authentic formatting/scroll.
        # A Right command may cross a field display span and therefore advance
        # by more than one underlying CP; assert monotonic extension rather
        # than assuming one display character always equals one file CP.
        canary.key("shift", action="down")
        canary.key("right")
        canary.wait_idle()
        selected_one = canary.state()
        canary.key("right")
        canary.key("shift", action="up")
        canary.wait_idle()
        selected = canary.state()
        first_extent = selected_one["cpLim"] - selected_one["cpFirst"]
        second_extent = selected["cpLim"] - selected["cpFirst"]
        if (first_extent <= 0 or second_extent <= first_extent or
                selected["fIns"] or selected["fHidden"] or
                selected["focusClass"] != "OpusWwd"):
            raise AssertionError(
                "shift-arrow selection failed in authentic document: "
                f"first={selected_one}, second={selected}")

        # Repeated semantic round trips catch an event loop that rendered once
        # and then wedged under the document's formatting load.
        for _ in range(3):
            canary.ping()
            canary.wait_idle()
        canary.key("home", mods="ctrl")
        canary.wait_idle()
        final = canary.state()
        if final["cpFirst"] != 0 or final["cpLim"] != 0 or not final["fIns"]:
            raise AssertionError(f"authentic document stopped responding: {final}")

        # Exercise the real batched event-pump drag path on formatted text as
        # well as the keyboard extension path above. These coordinates span
        # the opening title line in the stable document viewport.
        canary.send_batch([
            {"cmd": "mouse", "x": 28, "y": 107, "button": "left",
             "action": "down"},
            {"cmd": "mouse", "x": 140, "y": 107, "button": "left",
             "action": "move"},
            {"cmd": "mouse", "x": 140, "y": 107, "button": "left",
             "action": "up"},
        ])
        canary.wait_idle()
        mouse_selected = canary.state()
        if (mouse_selected["cpLim"] <= mouse_selected["cpFirst"] or
                mouse_selected["fIns"] or mouse_selected["fHidden"] or
                mouse_selected["focusClass"] != "OpusWwd"):
            raise AssertionError(
                "mouse drag selection failed in authentic document: "
                f"{mouse_selected}")

        # Save As must produce a separate native copy, preserve the historical
        # source byte-for-byte, and reopen without an experimental override.
        source_hash = hashlib.sha256(AUTHENTIC_DOC.read_bytes()).hexdigest()
        SAVE_COPY.unlink(missing_ok=True)
        canary.key("f12")
        canary.wait_idle()
        for _ in range(20):
            canary.key("backspace")
        canary.type_text(str(SAVE_COPY))
        canary.key("return")
        deadline = time.monotonic() + 10.0
        while time.monotonic() < deadline:
            if SAVE_COPY.exists() and SAVE_COPY.stat().st_size > 512:
                break
            time.sleep(0.05)
        if not SAVE_COPY.exists() or SAVE_COPY.stat().st_size <= 512:
            raise AssertionError("authentic Save As copy was not created")
        canary.wait_idle()
        if hashlib.sha256(AUTHENTIC_DOC.read_bytes()).hexdigest() != source_hash:
            raise AssertionError("authentic source fixture changed during Save As")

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
            reopened.type_text(str(SAVE_COPY))
            reopened.key("return")
            reopened.wait_idle()
            copy_state = reopened.state()
            if copy_state["docCpMac"] != EXPECTED_CP_MAC + 2:
                raise AssertionError(
                    f"authentic Save As copy extent changed: {copy_state}")
            if _text(reopened, 0, len(TITLE_PREFIX)) != TITLE_PREFIX:
                raise AssertionError("authentic Save As title text changed")
            _assert_props(reopened, 0, {
                "bold": 1, "italic": 0, "underline": 1,
                "fontSizeHalfPoints": 24, "alignment": 0,
                "leftIndentTwips": 0,
            })
            _assert_props(reopened, 5000, {
                "bold": 0, "italic": 0, "underline": 0,
                "fontSizeHalfPoints": 20, "alignment": 0,
                "leftIndentTwips": 1080,
            })
            _capture_document(reopened, "saved-copy")
        finally:
            reopened.stop()
            SAVE_COPY.unlink(missing_ok=True)
    finally:
        canary.stop()
