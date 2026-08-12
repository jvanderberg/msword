"""Caret/CP geometry remains reversible across proportional text and scroll."""

import json
import time

from word_harness.scenario import ARTIFACTS_DIR


LINE = "WiimMW AVATAR To Wa gypqj"
LINE_COUNT = 52


def _settled_state(driver):
    driver.wait_idle()
    return driver.state()


def _wait_cp(driver, expected_cp, label):
    """Wait for InsertLoopCh to close its temporary 32-CP reservation."""
    deadline = time.monotonic() + 2.0
    state = _settled_state(driver)
    while state["cpFirst"] != expected_cp and time.monotonic() < deadline:
        time.sleep(0.01)
        state = _settled_state(driver)
    if state["cpFirst"] != expected_cp or state["cpLim"] != expected_cp:
        raise AssertionError(
            f"{label} did not commit alpha-mode CP {expected_cp}: {state}")
    return state


def _commit_alpha_mode(driver, expected_cp, label):
    """Close Word's 32-CP alpha reservation and restore the insertion point."""
    driver.key("left")
    driver.key("right")
    return _wait_cp(driver, expected_cp, label)


def _same_caret(actual, expected, label, context=None):
    keys = ("cpFirst", "cpLim", "fIns", "xw", "yw", "dyp")
    mismatch = {key: (expected[key], actual[key]) for key in keys
                if actual[key] != expected[key]}
    if mismatch:
        raise AssertionError(
            f"{label} caret drift: {mismatch}; context={context}")


def run(scenario):
    driver = scenario.driver
    rows = []
    checkpoints = {0, 20, 46, LINE_COUNT - 1}

    # Identical proportional lines give exact horizontal invariants while the
    # later lines force Word to scroll the viewport vertically.
    for index in range(LINE_COUNT):
        # This Win16 build stores paragraph marks as CR/LF (two CPs).
        line_start_cp = index * (len(LINE) + 2)
        line_end_cp = line_start_cp + len(LINE)
        driver.type_text(LINE)
        at_end = _commit_alpha_mode(
            driver, line_end_cp, f"line {index} alpha commit")
        if index in checkpoints:
            # Exact navigation checks begin from a committed endpoint.
            driver.key("home")
            at_home = _wait_cp(driver, line_start_cp, f"line {index} Home")
            driver.key("end")
            restored = _wait_cp(
                driver, line_end_cp, f"line {index} repeated End")
            _same_caret(restored, at_end, f"line {index} Home/End")
            if at_home["xw"] >= at_end["xw"]:
                raise AssertionError(
                    f"line {index} lost proportional horizontal span: "
                    f"home={at_home} end={at_end}")

            # Delete/reinsert the final glyph. This exercises the display-line
            # cache without changing the expected CP or final pixel geometry.
            driver.key("shift", action="down")
            driver.key("left")
            driver.key("shift", action="up")
            selected = _settled_state(driver)
            driver.type_text(LINE[-1])
            # Word's original alpha mode reserves a 32-CP quick-insert piece.
            # A state query during that mode can legitimately expose the
            # reservation. Left/Right commits it before comparing.
            reinserted = _commit_alpha_mode(
                driver, line_end_cp, f"line {index} replacement")
            _same_caret(reinserted, at_end, f"line {index} delete/reinsert",
                        {"selected": selected, "reinserted": reinserted})
            if selected["cpLim"] - selected["cpFirst"] != 1 or \
                    selected["fIns"] != 0:
                raise AssertionError(
                    f"line {index} delete selection was lost: "
                    f"end={at_end} selected={selected}")
            rows.append({"line": index, "home": at_home, "end": at_end})
        if index + 1 < LINE_COUNT:
            driver.key("return")

    final_state = _settled_state(driver)
    if not 60 <= final_state["yw"] < 745:
        raise AssertionError(f"caret left viewport after scroll: {final_state}")
    top_y = rows[0]["home"]["yw"]
    bottom_edge = final_state["yw"] + final_state["dyp"]

    def in_pane(state):
        return (top_y <= state["yw"] and
                state["yw"] + state["dyp"] <= bottom_edge)

    # Identical adjacent lines make Up/Down exactly reversible. Repeating this
    # after viewport scroll catches cumulative origin/cache drift.
    for iteration in range(12):
        driver.key("up")
        above = _settled_state(driver)
        driver.key("down")
        returned = _settled_state(driver)
        _same_caret(returned, final_state, f"vertical round trip {iteration}")
        if above["cpFirst"] >= final_state["cpFirst"] or \
                above["xw"] != final_state["xw"]:
            raise AssertionError(
                f"vertical navigation lost desired x at {iteration}: "
                f"above={above} final={final_state}")

    # Page navigation must move CP while keeping the insertion rectangle in
    # the document viewport; absolute CP restoration is checked with Ctrl+End.
    driver.key("pageup")
    page_up = _settled_state(driver)
    if page_up["cpFirst"] >= final_state["cpFirst"] or \
            not in_pane(page_up):
        raise AssertionError(f"PageUp geometry did not scroll: {page_up}")
    driver.key("pagedown")
    page_down = _settled_state(driver)
    if page_down["cpFirst"] <= page_up["cpFirst"] or \
            not in_pane(page_down):
        raise AssertionError(f"PageDown geometry did not scroll: {page_down}")
    driver.key("end", mods="ctrl")
    restored_end = _settled_state(driver)
    # Ctrl+End targets Word's protected terminal paragraph CP. Its three-CP
    # distance from the final visible endpoint is the stable semantic check;
    # exact y is viewport-dependent after PageUp/PageDown.
    if restored_end["cpFirst"] != restored_end["docCpMac"] or \
            restored_end["cpFirst"] != final_state["cpFirst"] + 3 or \
            restored_end["fIns"] != 1 or \
            not in_pane(restored_end):
        raise AssertionError(
            f"Ctrl+End did not reach terminal paragraph: {restored_end}")
    # One logical Left jumps over the protected three-CP terminal paragraph.
    driver.key("left")
    restored_visible = _settled_state(driver)
    if (restored_visible["cpFirst"] != final_state["cpFirst"] or
            restored_visible["cpLim"] != final_state["cpLim"] or
            restored_visible["xw"] != final_state["xw"] or
            restored_visible["dyp"] != final_state["dyp"] or
            not in_pane(restored_visible)):
        raise AssertionError(
            f"visible endpoint geometry drifted after scroll: "
            f"before={final_state} after={restored_visible}")

    artifact = ARTIFACTS_DIR / "word_caret_scroll_stress" / "metrics.json"
    artifact.parent.mkdir(parents=True, exist_ok=True)
    artifact.write_text(json.dumps({
        "line": LINE,
        "rows": rows,
        "final": final_state,
        "page_up": page_up,
        "page_down": page_down,
    }, indent=2) + "\n", encoding="utf-8")
