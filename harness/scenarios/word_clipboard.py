"""Word's real selection, clipboard, Copy, Cut, and Paste round-trip."""


def _select_right(driver, count):
    driver.key("shift", action="down")
    for _ in range(count):
        driver.key("right")
    driver.key("shift", action="up")


def _document_cp_length(driver):
    driver.key("a", mods="ctrl")
    driver.wait_idle()
    state = driver.state()
    actual = state["cpLim"] - state["cpFirst"]
    if state["fIns"] != 0:
        raise AssertionError(
            f"Select All did not produce a range: {state}")
    driver.key("end")
    return actual


def run(scenario):
    d = scenario.driver
    d.type_text("alpha beta")
    baseline = _document_cp_length(d)

    # Copy the leading word and paste it at the end.
    d.key("home")
    _select_right(d, 5)
    d.key("c", mods="ctrl")
    d.key("end")
    d.type_text(" ")
    d.key("v", mods="ctrl")
    after_copy = _document_cp_length(d)
    if after_copy - baseline != 6:  # one space + five copied characters
        raise AssertionError(
            f"Copy/Paste changed CP length by {after_copy - baseline}, "
            f"expected 6 (baseline={baseline}, after={after_copy})")
    scenario.check_screen("copy-paste")

    # Cut the original leading word; paste the retained clipboard contents
    # again to prove Cut and the second Paste update live engine state.
    d.key("home")
    _select_right(d, 5)
    d.key("x", mods="ctrl")
    d.key("end")
    d.type_text(" ")
    d.key("v", mods="ctrl")
    after_cut = _document_cp_length(d)
    if after_cut - after_copy != 1:  # cut five, append space + paste five
        raise AssertionError(
            f"Cut/Paste net CP change {after_cut - after_copy}, expected 1 "
            f"(before={after_copy}, after={after_cut})")
    scenario.check_screen("cut-paste")
