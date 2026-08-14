"""Font-pair spacing, line-height, and descender-clipping regression."""

import json

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


SIZE_ARROW = (300, 32)
SIZE_12_ROW = (270, 117)
SIZE_14_ROW = (270, 133)
SAMPLE_PREFIX = "AVATAR To Wa "
BODY = "Hxn"
DESCENDERS = "gypqj"

# Word's authentic Grow Font command chooses the next size from printer font
# availability. Scope the port's printer-device opt-in to this child process;
# ordinary scenarios and the user-facing app retain their normal screen setup.
DRIVER_ENV = {"WB_PRINTER_DEVICE": "1"}


def _ink_bounds(image, left, top, right, bottom):
    pixels = image.load()
    points = [
        (x, y)
        for y in range(max(0, top), min(image.height, bottom))
        for x in range(max(0, left), min(image.width, right))
        if max(pixels[x, y]) < 96
    ]
    if not points:
        return None
    return {
        "left": min(x for x, _ in points),
        "top": min(y for _, y in points),
        "right": max(x for x, _ in points) + 1,
        "bottom": max(y for _, y in points) + 1,
    }


def _text_row_bands(image):
    pixels = image.load()
    occupied = []
    # Native toolbar expansion moved the document viewport down: text begins
    # at y=100, while y=85..94 is now the ruler/tick band. Starting at the old
    # coordinate misclassified that ruler ink as the first typography row.
    for y in range(97, min(image.height, 320)):
        if any(max(pixels[x, y]) < 96 for x in range(20, 500)):
            occupied.append(y)
    bands = []
    for y in occupied:
        if not bands or y > bands[-1][1]:
            bands.append([y, y + 1])
        else:
            bands[-1][1] = y + 1
    # Ignore the one-pixel empty-line caret and ruler fragments. Real glyph
    # rows are at least six pixels tall at every size exercised here.
    return [band for band in bands if band[1] - band[0] >= 6]


def _type_sample(driver, label):
    start = driver.state()
    cp_start = start["cpFirst"]
    driver.type_text(SAMPLE_PREFIX)
    driver.wait_idle()
    pair_end = driver.state()
    driver.type_text(BODY)
    driver.wait_idle()
    body_end = driver.state()
    driver.type_text(" ")
    driver.wait_idle()
    desc_start = driver.state()
    driver.type_text(DESCENDERS)
    driver.wait_idle()
    end = driver.state()
    return {
        "label": label,
        "cp": cp_start,
        "cp_end": end["cpFirst"],
        "line_y": end["yw"],
        "caret_height": end["dyp"],
        "pair_advance": pair_end["xw"] - start["xw"],
        "body_left": pair_end["xw"],
        "body_right": body_end["xw"],
        "desc_left": desc_start["xw"],
        "desc_right": end["xw"],
    }


def _set_point_size(driver, row):
    driver.click(*SIZE_ARROW)
    driver.wait_idle()
    driver.click(*row)
    driver.wait_idle()


def run(scenario):
    d = scenario.driver
    rows = []

    rows.append(_type_sample(d, "10pt-plain"))
    d.key("return")
    d.wait_idle()

    d.key("b", mods="ctrl")
    d.wait_idle()
    rows.append(_type_sample(d, "10pt-bold"))
    d.key("b", mods="ctrl")
    d.wait_idle()
    d.key("return")
    d.wait_idle()

    d.key("i", mods="ctrl")
    d.wait_idle()
    rows.append(_type_sample(d, "10pt-italic"))
    d.key("i", mods="ctrl")
    d.wait_idle()
    d.key("return")
    d.wait_idle()

    _set_point_size(d, SIZE_12_ROW)
    rows.append(_type_sample(d, "12pt-plain"))
    d.key("return")
    d.wait_idle()

    _set_point_size(d, SIZE_14_ROW)
    rows.append(_type_sample(d, "14pt-plain"))

    # Do not query CHP through FetchCp here.  FetchCp owns Word's global
    # sequential-fetch cache, so diagnostic property probes can themselves
    # alter the incremental line-layout path this scenario is measuring.
    # The exact golden, per-run advances, ink bounds, and caret heights below
    # jointly verify the requested plain/bold/italic and 10/12/14pt output.
    if not (rows[3]["caret_height"] > rows[0]["caret_height"] and
            rows[4]["caret_height"] > rows[3]["caret_height"]):
        raise AssertionError(
            "font growth did not increase line/caret metrics: "
            f"{[row['caret_height'] for row in rows]}")

    # Keep the caret out of every measured row and make the golden stable.
    d.key("return")
    d.wait_idle()
    d.type_text("END")
    d.wait_idle()
    d.key("left", mods="shift")
    d.wait_idle()
    # Font growth on adjacent lines exercises incremental layout. Repaint the
    # complete tree before the pixel oracle so stale pre-growth glyphs cannot
    # survive outside a narrow dirty rectangle.
    d.repaint()
    d.wait_idle()
    scenario.check_screen("font-pairs-and-descenders")

    artifact_dir = ARTIFACTS_DIR / "word_typography_metrics"
    artifact_dir.mkdir(parents=True, exist_ok=True)
    # Keep raw engine metrics even when a later pixel assertion diagnoses the
    # very clipping regression this scenario is intended to catch.
    (artifact_dir / "metrics.json").write_text(
        json.dumps(rows, indent=2) + "\n", encoding="utf-8")
    image = Image.open(
        artifact_dir / "font-pairs-and-descenders.png").convert("RGB")
    bands = _text_row_bands(image)
    if len(bands) < len(rows):
        raise AssertionError(f"text rows overlap or disappeared: {bands}")
    for row, (top, bottom) in zip(rows, bands):
        row["ink_band"] = {"top": top, "bottom": bottom}
        row["body_ink"] = _ink_bounds(
            image, row["body_left"], top, row["body_right"], bottom)
        row["descender_ink"] = _ink_bounds(
            image, row["desc_left"], top, row["desc_right"], bottom)
        if row["body_ink"] is None or row["descender_ink"] is None:
            raise AssertionError(f"missing typography ink in {row['label']}: {row}")
        # g/y/p/q/j must extend below the same-font H/x/n body. This remains
        # meaningful across faces and point sizes and catches bottom clipping.
        drop = row["descender_ink"]["bottom"] - row["body_ink"]["bottom"]
        row["descender_drop"] = drop
        if drop < 1:
            raise AssertionError(
                f"descenders are clipped in {row['label']}: "
                f"body={row['body_ink']} desc={row['descender_ink']}")

    for current, following in zip(rows, rows[1:]):
        advance = following["line_y"] - current["line_y"]
        current["next_line_advance"] = advance
        if advance < current["caret_height"]:
            raise AssertionError(
                f"line boxes overlap after {current['label']}: "
                f"advance={advance}, height={current['caret_height']}")

    (artifact_dir / "metrics.json").write_text(
        json.dumps(rows, indent=2) + "\n", encoding="utf-8")
