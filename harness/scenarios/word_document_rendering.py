"""Synthetic document layout: wrapping, paragraphs, formatting, scrolling."""

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


def _document_ink(driver, label):
    path = driver.screenshot(ARTIFACTS_DIR / "word_document_rendering" /
                             f"{label}.probe.bmp")
    image = Image.open(path).convert("RGB")
    # Stay inside the text pane and away from borders/scrollbars. A caret by
    # itself is fewer than 40 dark pixels; visible document glyphs contribute
    # hundreds. This catches a scrolled-but-blank framebuffer independently
    # of the golden image.
    ink = sum(1 for red, green, blue in image.crop((20, 64, 995, 730)).getdata()
              if red < 80 and green < 80 and blue < 80)
    path.unlink()
    return ink


def run(scenario):
    d = scenario.driver
    initial = d.state()

    line = ("The quick brown fox jumps over the lazy dog; "
            "proportional Word rendering must wrap this sentence cleanly. ")
    d.type_text(line * 3)
    d.wait_idle()
    wrapped = d.state()
    if wrapped["cpFirst"] <= initial["cpFirst"] or wrapped["yw"] <= initial["yw"]:
        raise AssertionError(
            f"long text did not wrap onto visual lines: initial={initial} "
            f"wrapped={wrapped}")
    scenario.check_screen("wrapped-text")

    d.key("return")
    d.type_text("Second paragraph: ")
    d.key("b", mods="ctrl")
    d.type_text("bold words")
    d.key("b", mods="ctrl")
    d.type_text(" and plain words.")
    d.wait_idle()
    paragraph = d.state()
    if paragraph["cpFirst"] <= wrapped["cpFirst"] or paragraph["yw"] <= wrapped["yw"]:
        raise AssertionError(
            f"paragraph/caret layout did not advance: wrapped={wrapped} "
            f"paragraph={paragraph}")
    scenario.check_screen("paragraph-formatting")

    # Accumulate enough real engine lines to force viewport scrolling.  Once
    # the caret reaches the bottom, Y should remain in the document pane while
    # CP and visible content continue advancing.
    before_scroll_cp = paragraph["cpFirst"]
    for index in range(48):
        d.key("return")
        d.type_text(f"Rendered line {index:02d}: abcdefghijklmnopqrstuvwxyz")
        d.wait_idle()
        if (index % 12) == 11:
            ink = _document_ink(d, f"scroll-{index + 1}")
            if ink < 100:
                raise AssertionError(
                    f"document framebuffer went blank after {index + 1} "
                    f"inserted lines ({ink} dark pixels)")
    d.wait_idle()
    scrolled = d.state()
    if scrolled["cpFirst"] <= before_scroll_cp + 1000:
        raise AssertionError(f"long document did not advance: {scrolled}")
    if not 60 <= scrolled["yw"] < 745 or scrolled["focusClass"] != "OpusWwd":
        raise AssertionError(f"scrolled caret left the document viewport: {scrolled}")

    # Word's insertion caret is drawn into the Win16 framebuffer and blinks;
    # a golden captured at this point randomly differs by its 2x13 pixels.
    # Select the preceding character to leave a stable, meaningful endpoint
    # marker while preserving all layout/scroll assertions above.
    d.key("left", mods="shift")
    d.wait_idle()
    endpoint = d.state()
    if endpoint["cpLim"] - endpoint["cpFirst"] != 1 or endpoint["fIns"]:
        raise AssertionError(
            f"scrolled endpoint selection did not settle: {endpoint}")
    scenario.check_screen("scrolled-document")
