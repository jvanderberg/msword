"""Scenario framework: a scenario drives the app as a user and checks
screenshots against goldens stored in harness/goldens/<scenario>/."""

from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path

from .compare import CompareResult, compare_images
from .driver import WordDriver

HARNESS_ROOT = Path(__file__).resolve().parent.parent
GOLDENS_DIR = HARNESS_ROOT / "goldens"
ARTIFACTS_DIR = HARNESS_ROOT / "artifacts"


@dataclass
class CheckOutcome:
    name: str
    result: CompareResult | None
    blessed: bool = False
    missing_golden: bool = False

    @property
    def passed(self) -> bool:
        return self.blessed or (self.result is not None and
                                self.result.matches)


@dataclass
class Scenario:
    name: str
    driver: WordDriver
    bless: bool = False
    tolerance: int = 0
    max_diff_pixels: int = 0
    outcomes: list = field(default_factory=list)

    def check_screen(self, checkpoint: str) -> CheckOutcome:
        """Capture a screenshot and compare with (or bless) the golden."""
        golden = GOLDENS_DIR / self.name / f"{checkpoint}.png"
        actual_dir = ARTIFACTS_DIR / self.name
        actual_bmp = actual_dir / f"{checkpoint}.bmp"
        self.driver.screenshot(actual_bmp)

        from PIL import Image
        actual_png = actual_dir / f"{checkpoint}.png"
        Image.open(actual_bmp).convert("RGB").save(actual_png)
        actual_bmp.unlink()

        if self.bless or not golden.exists():
            if self.bless:
                golden.parent.mkdir(parents=True, exist_ok=True)
                Image.open(actual_png).save(golden)
                outcome = CheckOutcome(checkpoint, None, blessed=True)
            else:
                outcome = CheckOutcome(checkpoint, None, missing_golden=True)
            self.outcomes.append(outcome)
            return outcome

        result = compare_images(
            actual_png, golden,
            diff_path=actual_dir / f"{checkpoint}.diff.png",
            max_diff_pixels=self.max_diff_pixels,
            per_channel_tolerance=self.tolerance,
            # The status footer has its own semantic/ink regression scenario.
            # Exclude it from unrelated document/dialog goldens so Word's
            # idle-time footer repaint cannot make those oracles flaky.
            ignore_boxes=((0, 744, 100000, 100000),))
        outcome = CheckOutcome(checkpoint, result)
        self.outcomes.append(outcome)
        return outcome
