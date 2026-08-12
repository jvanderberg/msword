"""Unverified Win16 profiles remain fail-closed after narrow admission.

README.DOC's exact Word 1.1a non-complex profile is admitted. This scenario
changes only the product field in a temporary copy and proves a nearby but
unverified profile is neither decoded nor silently opened as plain text.
"""

from pathlib import Path


FILE_MENU = (17, 9)
FILE_OPEN = (35, 47)
AUTHENTIC_DOC = (Path(__file__).resolve().parents[2]
                 / "src" / "OpusProg" / "README.DOC")
UNSUPPORTED_COPY = Path("/private/tmp/word-authentic-unsupported-profile.doc")


def run(scenario):
    driver = scenario.driver
    wire = bytearray(AUTHENTIC_DOC.read_bytes())
    wire[4:6] = (0x20b1).to_bytes(2, "little")
    UNSUPPORTED_COPY.write_bytes(wire)
    try:
        driver.type_text("KEEP")
        driver.wait_idle()
        before = driver.state()

        driver.click(*FILE_MENU)
        driver.wait_idle()
        driver.click(*FILE_OPEN)
        driver.wait_idle()
        driver.type_text(str(UNSUPPORTED_COPY))
        driver.key("return")
        driver.wait_idle()
        driver.ping()

        after = driver.state()
        # A plain-text fallback would replace the four-character document with
        # roughly 37K bytes from README.DOC. Rejection leaves the original text.
        if after["cpFirst"] != 4 or after["cpLim"] != 4:
            raise AssertionError(
                "unsupported authentic document was admitted or opened as text: "
                f"before={before}, after={after}"
            )

        driver.type_text("SAFE")
        driver.wait_idle()
        final = driver.state()
        if final["cpLim"] <= after["cpLim"]:
            raise AssertionError(
                f"editor did not remain usable after rejection: {final}")
    finally:
        UNSUPPORTED_COPY.unlink(missing_ok=True)
