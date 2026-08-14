"""First look-and-feel scenario for the real WORD1 binary.

Run with:
  python3 harness/run_tests.py --binary build/macos/WORD1 --only word --bless
"""


def run(scenario):
    d = scenario.driver

    # The live status line is populated by the first idle pass.  Wait for that
    # pass before recording the startup oracle, just as the menu/dialog
    # scenarios do before their first capture.
    d.wait_idle()
    scenario.check_screen("startup")

    d.type_text("The quick brown fox jumps over the lazy dog")
    scenario.check_screen("typed")

    d.key("return")
    d.type_text("Second paragraph.")
    scenario.check_screen("second-paragraph")
