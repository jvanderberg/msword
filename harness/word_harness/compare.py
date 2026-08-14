"""Golden-image comparison with diff artifacts."""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

from PIL import Image, ImageChops


@dataclass
class CompareResult:
    matches: bool
    diff_pixels: int
    total_pixels: int
    reason: str = ""
    diff_path: Path | None = None
    diff_bbox: tuple[int, int, int, int] | None = None

    @property
    def diff_ratio(self) -> float:
        return self.diff_pixels / max(1, self.total_pixels)


def compare_images(actual_path: Path, golden_path: Path,
                   diff_path: Path | None = None,
                   max_diff_pixels: int = 0,
                   per_channel_tolerance: int = 0,
                   ignore_boxes: tuple[tuple[int, int, int, int], ...] = ()) -> CompareResult:
    """Compare actual against golden. A pixel differs when any channel
    deviates by more than per_channel_tolerance. Writes a red-highlight
    diff image when the comparison fails and diff_path is given."""
    # A diff belongs only to the current comparison. Without clearing the
    # previous artifact, a failing run followed by a passing rerun leaves a
    # convincing but stale *.diff.png beside the successful capture.
    if diff_path is not None:
        diff_path.unlink(missing_ok=True)

    actual = Image.open(actual_path).convert("RGB")
    golden = Image.open(golden_path).convert("RGB")

    if actual.size != golden.size:
        return CompareResult(
            False, actual.size[0] * actual.size[1],
            actual.size[0] * actual.size[1],
            f"size mismatch: actual {actual.size} vs golden {golden.size}")

    diff = ImageChops.difference(actual, golden)
    if per_channel_tolerance > 0:
        diff = diff.point(lambda v: 0 if v <= per_channel_tolerance else 255)
    mask = diff.convert("L").point(lambda v: 255 if v > 0 else 0)
    if ignore_boxes:
        from PIL import ImageDraw
        draw = ImageDraw.Draw(mask)
        for box in ignore_boxes:
            draw.rectangle(box, fill=0)
    diff_pixels = mask.histogram()[255]
    total = actual.size[0] * actual.size[1]

    matches = diff_pixels <= max_diff_pixels
    result = CompareResult(matches, diff_pixels, total)
    if not matches:
        result.diff_bbox = mask.getbbox()
        result.reason = (f"{diff_pixels}/{total} pixels differ "
                         f"(allowed {max_diff_pixels})")
        if diff_path is not None:
            highlight = Image.new("RGB", actual.size, (255, 0, 0))
            overlay = Image.composite(highlight, golden.point(lambda v: v // 3),
                                      mask)
            diff_path.parent.mkdir(parents=True, exist_ok=True)
            overlay.save(diff_path)
            result.diff_path = diff_path
    return result
