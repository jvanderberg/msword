"""Native Help menu commands backed by the in-process macOS help panels."""

from __future__ import annotations

from pathlib import Path

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


def _open_and_close(driver, menu_item: str) -> None:
    driver.invoke_native_menu(f"Help/{menu_item}")
    driver.wait_idle()
    state = driver.state()
    if state["focusClass"] != "BUTTON":
        raise AssertionError(f"{menu_item} did not focus its Close button: {state}")
    # The fixed-size panel is centered in the 1024x768 harness window.
    driver.click(720, 513)
    driver.wait_idle()
    if driver.state()["focusClass"] == "BUTTON":
        raise AssertionError(f"{menu_item} help panel did not close")


def run(scenario) -> None:
    driver = scenario.driver
    if driver.headless:
        return

    driver.invoke_native_menu("Help/Index")
    driver.wait_idle()
    state = driver.state()
    if state["focusClass"] != "BUTTON":
        raise AssertionError(f"Help Index did not open: {state}")

    artifact_dir = ARTIFACTS_DIR / "word_help_panels"
    artifact_dir.mkdir(parents=True, exist_ok=True)
    bitmap = artifact_dir / "help-index.bmp"
    png = artifact_dir / "help-index.png"
    driver.screenshot(bitmap)
    Image.open(bitmap).convert("RGB").save(png)
    bitmap.unlink()
    driver.click(720, 513)
    driver.wait_idle()

    _open_and_close(driver, "Keyboard")
