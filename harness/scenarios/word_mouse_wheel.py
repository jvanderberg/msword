"""Mouse-wheel input scrolls Word's pre-WM_MOUSEWHEEL document view."""

from PIL import Image, ImageChops

from word_harness.scenario import ARTIFACTS_DIR


def _capture(driver, name):
    path = ARTIFACTS_DIR / "word_mouse_wheel" / f"{name}.bmp"
    driver.screenshot(path)
    return Image.open(path).convert("RGB")


def run(scenario):
    driver = scenario.driver
    # One transport command creates enough distinct paragraphs to put the
    # insertion point at the bottom of a scrolled document.
    for start in (0, 32):
        text = "\r".join(
            f"Wheel integration line {index:02d}"
            for index in range(start, start + 32)) + "\r"
        driver.type_text(text)
        # Drain the finite Win32 message queue before the next bulk command.
        driver.wait_idle()
    state = driver.state()
    if state["docCpMac"] < 1600 or state["yw"] > 735:
        raise AssertionError(f"wheel fixture did not populate document: {state}")

    # Leave a stable selection rather than a blinking insertion caret.
    driver.key("left", mods="shift")
    driver.wait_idle()
    driver.click(500, 300, action="move")
    before = _capture(driver, "before")
    driver.wheel(3)
    driver.wait_idle()
    after = _capture(driver, "after")
    document = (30, 110, 990, 735)
    if ImageChops.difference(
            before.crop(document), after.crop(document)).getbbox() is None:
        raise AssertionError("mouse wheel did not change the document viewport")

    # The scrollbar thumb is now around 70% down its track. Capture while the
    # button is still held: a release-only implementation moves the outline
    # but leaves document pixels unchanged until mouse-up.
    driver.click(1016, 514, action="down")
    driver.click(1016, 300, action="move")
    live_path = (ARTIFACTS_DIR / "word_mouse_wheel" /
                 "thumbtrack-live.bmp").absolute()
    live_path.parent.mkdir(parents=True, exist_ok=True)
    driver.send({"cmd": "screenshot", "path": str(live_path)})
    driver.click(1016, 300, action="up")
    live = Image.open(live_path).convert("RGB")
    if ImageChops.difference(
            after.crop(document), live.crop(document)).getbbox() is None:
        raise AssertionError("scrollbar thumb did not scroll before release")
