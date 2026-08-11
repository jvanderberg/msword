"""First look-and-feel scenario for the real WORD1 binary.

Run with:
  python3 harness/run_tests.py --binary build/macos/WORD1 --only word --bless
"""


def run(scenario):
    d = scenario.driver

    scenario.check_screen("startup")

    d.type_text("The quick brown fox jumps over the lazy dog")
    scenario.check_screen("typed")

    d.key("return")
    d.type_text("Second paragraph.")
    scenario.check_screen("second-paragraph")
