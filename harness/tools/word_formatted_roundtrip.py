#!/usr/bin/env python3
"""Verify formatted Word content survives Save As and a fresh-process Open."""

from __future__ import annotations

import argparse
import sys
import tempfile
import time
from pathlib import Path

from PIL import Image, ImageChops


HARNESS_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HARNESS_DIR))

from word_harness.driver import WordDriver  # noqa: E402


FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
FILE_SAVE_AS = (40, 101)
PANE_CROP = (20, 64, 995, 730)
BCM_INDENT = 908
BCM_LEFT = 1332
BCM_CENTER = 1355
BCM_RIGHT = 1380


def menu_command(driver: WordDriver, item: tuple[int, int]) -> None:
    driver.click(*FILE_MENU)
    driver.wait_idle()
    driver.click(*item)
    driver.wait_idle()


def wait_for_file(path: Path, timeout: float = 8.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if path.exists() and path.stat().st_size > 512:
            return
        time.sleep(0.05)
    raise AssertionError(f"Save As did not create {path}")


def pane_image(driver: WordDriver, path: Path) -> Image.Image:
    driver.wait_idle()
    # The insertion caret blinks independently of the engine's idle state.
    # Sample across a full blink interval and retain the pane with the least
    # dark ink, which is the caret-off phase.  This keeps exact pixel equality
    # focused on document rendering rather than cursor timing.
    samples: list[tuple[int, Image.Image]] = []
    for sample_index in range(4):
        sample_path = path.with_name(
            f"{path.stem}-{sample_index}{path.suffix}")
        driver.screenshot(sample_path)
        with Image.open(sample_path) as screenshot:
            pane = screenshot.convert("RGB").crop(PANE_CROP)
        dark_pixels = sum(
            1 for red, green, blue in pane.get_flattened_data()
            if red < 80 and green < 80 and blue < 80
        )
        samples.append((dark_pixels, pane))
        time.sleep(0.2)
    return min(samples, key=lambda sample: sample[0])[1]


def document_extent(driver: WordDriver) -> int:
    driver.key("a", mods="ctrl")
    driver.wait_idle()
    state = driver.state()
    if state["fIns"] != 0:
        raise AssertionError(f"Select All did not select a range: {state}")
    driver.key("right")
    driver.wait_idle()
    return state["docCpMac"]


def assert_constructs(driver: WordDriver, positions: dict[str, int]) -> dict:
    props = {name: driver.props(cp) for name, cp in positions.items()}
    if not props["bold"]["bold"]:
        raise AssertionError(f"bold run lost formatting: {props['bold']}")
    if not props["italic"]["italic"]:
        raise AssertionError(
            f"italic run lost formatting: {props['italic']}; all={props}")
    if props["center"]["alignment"] != 1:
        raise AssertionError(f"center paragraph not centered: {props['center']}")
    if props["right"]["alignment"] != 2:
        raise AssertionError(f"right paragraph not right-aligned: {props['right']}")
    if props["indent"]["leftIndentTwips"] <= 0:
        raise AssertionError(f"indented paragraph has no indent: {props['indent']}")
    return props


def insertion_cp(driver: WordDriver) -> int:
    driver.wait_idle()
    state = driver.state()
    if not state["fIns"] or state["cpFirst"] != state["cpLim"]:
        raise AssertionError(f"expected collapsed insertion point: {state}")
    return state["cpFirst"]


def locate_constructs(driver: WordDriver) -> dict[str, int]:
    extent = driver.state()["docCpMac"]
    codes = [driver.props(cp)["charCode"] for cp in range(extent)]
    haystack = bytes(code if 0 <= code < 256 else 0 for code in codes)
    markers = {
        "bold": b"bold persisted words",
        "center": b"Centered paragraph",
        "right": b"Right aligned paragraph",
        "indent": b"Indented final paragraph",
        "italic": b"italic persisted words",
    }
    positions = {}
    for name, marker in markers.items():
        cp = haystack.find(marker)
        if cp < 0:
            raise AssertionError(f"could not locate {name} marker in document")
        positions[name] = cp
    if haystack.count(b"\t") < 2:
        raise AssertionError("document did not retain both tab characters")
    return positions


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--headed", action="store_true")
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="word-formatted-roundtrip-") as tmp:
        temp_dir = Path(tmp)
        document = temp_dir / "FORMATTED.DOC"
        before_path = temp_dir / "before.bmp"
        after_path = temp_dir / "after.bmp"

        first = WordDriver(args.binary, headless=not args.headed)
        try:
            first.start()
            text = "Plain first paragraph."
            first.type_text(text)
            first.type_text("\r")
            text = "Second paragraph: "
            first.type_text(text)
            first.key("b", mods="ctrl")
            insertion_cp(first)
            text = "bold persisted words"
            first.type_text(text)
            first.key("b", mods="ctrl")
            first.type_text(" then plain.")
            first.type_text("\r")
            first.wait_idle()

            first.exec_bcm(BCM_CENTER)
            first.wait_idle()
            insertion_cp(first)
            text = "Centered paragraph with a tab:\tcenter stop."
            first.type_text(text)
            first.type_text("\r")
            first.wait_idle()

            first.exec_bcm(BCM_RIGHT)
            first.wait_idle()
            insertion_cp(first)
            text = "Right aligned paragraph."
            first.type_text(text)
            first.type_text("\r")
            first.wait_idle()

            first.exec_bcm(BCM_LEFT)
            first.wait_idle()
            first.type_text("Styled run: ")
            first.key("i", mods="ctrl")
            insertion_cp(first)
            text = "italic persisted words"
            first.type_text(text)
            first.key("i", mods="ctrl")
            first.type_text(" then plain.")
            first.type_text("\r")
            first.wait_idle()

            # Keep PNest as the final paragraph. This isolates formatted
            # persistence from the separately diagnosed paragraph-split bug
            # that currently strips PNest when a following CR is inserted.
            first.exec_bcm(BCM_INDENT)
            first.wait_idle()
            insertion_cp(first)
            first.type_text(
                "Indented final paragraph with\ttabbed continuation.")
            first.wait_idle()

            positions = locate_constructs(first)
            before_props = assert_constructs(first, positions)

            menu_command(first, FILE_SAVE_AS)
            first.type_text(str(document))
            first.key("return")
            wait_for_file(document)
            first.wait_idle()
            saved_positions = locate_constructs(first)
            saved_props = assert_constructs(first, saved_positions)
            if saved_props != before_props:
                raise AssertionError(
                    "formatted properties changed during Save As: "
                    f"before={before_props}, saved={saved_props}"
                )
            saved_extent = document_extent(first)
        finally:
            first.stop()

        reopened = WordDriver(args.binary, headless=not args.headed)
        try:
            reopened.start()
            menu_command(reopened, FILE_OPEN)
            reopened.type_text(str(document))
            reopened.key("return")
            reopened.wait_idle()
            reopened.ping()
            reopened_extent = document_extent(reopened)
            reopened_positions = locate_constructs(reopened)
            after_props = assert_constructs(reopened, reopened_positions)
            before = pane_image(reopened, before_path)
        finally:
            reopened.stop()

        # Compare two independently opened renderings.  The live editing
        # surface is intentionally incremental and can contain stale pixels
        # outside its dirty region; it is not a stable baseline for the full
        # document repaint exercised by Open.
        verified = WordDriver(args.binary, headless=not args.headed)
        try:
            verified.start()
            menu_command(verified, FILE_OPEN)
            verified.type_text(str(document))
            verified.key("return")
            verified.wait_idle()
            verified.ping()
            verified_extent = document_extent(verified)
            verified_positions = locate_constructs(verified)
            verified_props = assert_constructs(verified, verified_positions)
            after = pane_image(verified, after_path)
        finally:
            verified.stop()

        if reopened_extent != saved_extent:
            raise AssertionError(
                f"document extent changed across fresh Open: "
                f"saved={saved_extent}, reopened={reopened_extent}"
            )

        if after_props != before_props:
            raise AssertionError(
                "formatted properties changed across fresh Open: "
                f"before={before_props}, after={after_props}"
            )

        if verified_extent != reopened_extent or verified_props != after_props:
            raise AssertionError(
                "formatted document changed between independent Opens: "
                f"first_extent={reopened_extent}, second_extent={verified_extent}, "
                f"first_props={after_props}, second_props={verified_props}"
            )

        difference = ImageChops.difference(before, after)
        different_pixels = sum(
            1 for pixel in difference.get_flattened_data()
            if pixel != (0, 0, 0)
        )
        dark_pixels = sum(
            1 for red, green, blue in after.get_flattened_data()
            if red < 80 and green < 80 and blue < 80
        )
        if dark_pixels < 200:
            raise AssertionError(
                f"reopened document pane has too little rendered ink: "
                f"{dark_pixels} dark pixels"
            )
        if different_pixels != 0:
            raise AssertionError(
                f"formatted document rendering changed across fresh Open: "
                f"{different_pixels} pane pixels differ"
            )

        print(
            "word_formatted_roundtrip: PASS "
            f"(extent={saved_extent}, dark_pixels={dark_pixels}, "
            "pane_diff_pixels=0)"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
