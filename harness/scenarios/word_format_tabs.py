"""Format > Tabs native SDM dialog and authentic tab-stop engine path."""

import time
from pathlib import Path

from PIL import Image

from word_harness.driver import WordDriver
from word_harness.scenario import ARTIFACTS_DIR


VIEW_MENU = (92, 9)
VIEW_FULL_MENUS = (112, 145)
ROUNDTRIP_PATH = Path("/private/tmp/word-format-tabs-roundtrip.doc")


def _open_tabs(driver):
    if driver.headless:
        driver.key("t", mods="alt")
        driver.click(180, 109)
    else:
        driver.invoke_native_menu("Format/Tabs...")
    driver.wait_idle()


def run(scenario):
    d = scenario.driver
    d.click(*VIEW_MENU)
    d.click(*VIEW_FULL_MENUS)
    d.wait_idle()

    _open_tabs(d)
    path = ARTIFACTS_DIR / scenario.name / "open.bmp"
    d.screenshot(path)
    image = Image.open(path).convert("RGB")
    face = image.crop((300, 275, 725, 490))
    gray = sum(1 for pixel in face.getdata()
               if 175 <= pixel[0] <= 210 and
               abs(pixel[0] - pixel[1]) < 3 and
               abs(pixel[1] - pixel[2]) < 3)
    if gray < 30000:
        raise AssertionError("Tabs dialog template did not materialize")

    # Exercise the Tab Position drop-down itself.  The old coverage typed in
    # the edit half and never opened the list, missing its callback lifetime.
    d.click(410, 342)
    d.ping()

    d.click(360, 342)       # Tab Position edit portion
    d.type_text("1")
    d.click(448, 378)       # Center alignment
    d.click(547, 378)       # dotted leader
    d.click(662, 395)       # Set
    d.click(662, 330)       # OK
    d.wait_idle()

    if d.state()["focusClass"] != "OpusWwd":
        raise AssertionError("Tabs dialog did not restore document focus")
    d.type_text("A")
    d.key("tab")
    d.wait_idle()
    d.type_text("B")
    d.wait_idle()
    document = [d.char_code(index) for index in range(d.state()["docCpMac"])]
    if not any(document[i:i + 3] == [ord("A"), 9, ord("B")]
               for i in range(len(document) - 2)):
        raise AssertionError(f"tab insertion path corrupted text: {document}")

    # Reopening exercises initialization from a paragraph with an existing
    # tab and catches both the former ruler-wRef crash and malformed CABs.
    _open_tabs(d)
    d.screenshot(ARTIFACTS_DIR / scenario.name / "reopened.bmp")
    # With an actual stop present, exercise the formerly untested list popup
    # and every alignment/leader choice before committing again.
    d.click(410, 342)
    d.click(360, 366)
    for point in ((448, 359), (448, 378), (448, 397), (448, 416),
                  (547, 359), (547, 378), (547, 397), (547, 416)):
        d.click(*point)
        d.ping()
    if not d.ping()["ok"]:
        raise AssertionError("Tabs dialog was not responsive after reopening")
    d.click(662, 362)  # Cancel
    d.wait_idle()
    if d.state()["focusClass"] != "OpusWwd":
        raise AssertionError("Tabs Cancel did not restore document focus")

    ROUNDTRIP_PATH.unlink(missing_ok=True)
    if d.headless:
        d.click(17, 9)
        d.click(40, 101)
    else:
        d.invoke_native_menu("File/Save As...")
    d.wait_idle()
    d.type_text(str(ROUNDTRIP_PATH))
    d.key("return")
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline and not ROUNDTRIP_PATH.exists():
        time.sleep(0.05)
    if not ROUNDTRIP_PATH.exists():
        raise AssertionError("Tabs document was not saved")
    d.wait_idle()
    d.stop()

    reopened = WordDriver(
        d.binary,
        headless=d.headless,
        startup_timeout=d.startup_timeout,
        env=d.extra_env,
    )
    try:
        reopened.start()
        if reopened.headless:
            reopened.click(17, 9)
            reopened.click(35, 47)
        else:
            reopened.invoke_native_menu("File/Open...")
        reopened.wait_idle()
        reopened.type_text(str(ROUNDTRIP_PATH))
        reopened.key("return")
        reopened.wait_idle()
        saved = [reopened.char_code(index)
                 for index in range(reopened.state()["docCpMac"])]
        if not any(saved[i:i + 3] == [ord("A"), 9, ord("B")]
                   for i in range(len(saved) - 2)):
            raise AssertionError(
                f"saved tab did not survive file reopen: {saved}")
        _open_tabs(reopened)
        reopened.ping()
        reopened.key("escape")
        reopened.wait_idle()
    finally:
        reopened.stop()
        ROUNDTRIP_PATH.unlink(missing_ok=True)
