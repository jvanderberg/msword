"""Format > Tabs native SDM dialog and authentic tab-stop engine path."""

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


VIEW_MENU = (92, 9)
VIEW_FULL_MENUS = (112, 145)


def _open_tabs(driver):
    driver.key("t", mods="alt")
    driver.click(180, 109)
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
    d.type_text("B")
    d.wait_idle()
    actual = [d.char_code(index) for index in range(3)]
    if actual != [ord("A"), 9, ord("B")]:
        raise AssertionError(f"tab insertion path corrupted text: {actual}")

    # Reopening exercises initialization from a paragraph with an existing
    # tab and catches both the former ruler-wRef crash and malformed CABs.
    _open_tabs(d)
    d.screenshot(ARTIFACTS_DIR / scenario.name / "reopened.bmp")
    if not d.ping()["ok"]:
        raise AssertionError("Tabs dialog was not responsive after reopening")
    d.key("escape")
