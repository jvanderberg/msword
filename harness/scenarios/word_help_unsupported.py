"""Remaining unavailable WinHelp commands fail harmlessly on the macOS port.

Help > Index and Help > Keyboard have in-process macOS implementations.  The
remaining original commands still try to launch WHELP.EXE; selecting those
items must leave the editor alive and responsive instead of following Win16
segmented-pointer assumptions.
"""

import time

from word_harness.driver import DriverError

HELP_MENU = (341, 9)
HELP_ITEMS = (
    ("Active Window", 73),
    ("Tutorial", 100),
    ("Using Help", 118),
)


def _wait_document_state(driver):
    deadline = time.monotonic() + 3.0
    while True:
        driver.wait_idle()
        try:
            return driver.state()
        except DriverError as exc:
            if "document pane not found" not in str(exc) or \
                    time.monotonic() >= deadline:
                raise
            time.sleep(0.02)


def run(scenario):
    driver = scenario.driver
    initial = _wait_document_state(driver)
    for name, y in HELP_ITEMS:
        driver.click(*HELP_MENU)
        driver.click(343, y)
        driver.ping()
        try:
            driver.state()
        except DriverError as exc:
            raise AssertionError(
                f"Help > {name} removed the document pane: {exc}") from exc

    # Prove command failure did not merely leave the process alive but wedge
    # the document input path.
    text = "Still editing after unavailable Help"
    driver.type_text(text)
    # Word's original alpha-mode insertion loop temporarily reserves CPs and
    # can outlive a protocol-level idle acknowledgement.  A navigation round
    # trip commits that reservation before testing the later caret-blink path.
    driver.key("left")
    driver.key("right")
    driver.wait_idle()
    inserted = driver.state()
    expected_cp = initial["cpFirst"] + len(text)
    if (inserted["cpFirst"] != expected_cp or
            inserted["cpLim"] != expected_cp or
            not inserted["fIns"] or
            inserted["focusClass"] != "OpusWwd"):
        raise AssertionError(
            f"Help commands damaged document input state: {inserted}")

    # The historical failure arrived in Blink/FIdle after the scenario had
    # apparently completed.  Stay alive for more than one caret interval and
    # prove both the driver and selection state still respond afterward.
    time.sleep(1.2)
    driver.wait_idle()
    driver.ping()
    settled = driver.state()
    for key in ("cpFirst", "cpLim", "fIns", "xw", "yw", "dyp"):
        if settled[key] != inserted[key]:
            raise AssertionError(
                f"caret state drifted after unavailable Help: "
                f"{key}={settled[key]!r}, expected {inserted[key]!r}")
