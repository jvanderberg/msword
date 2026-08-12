"""Keyboard editing: caret movement (Home/End), Shift+Left selection with
replacement typing, and Ctrl+B bold. Driver chord syntax: key(k, mods=...)
with "+"-separated mods, e.g. mods="ctrl" or "ctrl+shift" (wb_input.c).

Verified working at commit a3144cf (dialog visuals + keyboard commit);
before that, shift-selection replacement and visible bold did not work.

Run with:
  python3 harness/run_tests.py --binary build/macos/WORD1 --only word_keyboard
"""


def run(scenario):
    d = scenario.driver

    d.type_text("hello world")
    scenario.check_screen("typed")

    d.key("home")
    d.type_text("X")
    scenario.check_screen("home-insert")

    d.key("end")
    d.type_text("Y")
    scenario.check_screen("end-insert")

    # Select the trailing "dY" and type over it.
    d.key("left", mods="shift")
    d.key("left", mods="shift")
    d.type_text("Z")
    scenario.check_screen("select-replace")

    d.key("b", mods="ctrl")
    d.type_text(" BOLD")
    # Leave the inserted run bold, then explicitly end bold insertion mode.
    # That forces a final deterministic ribbon repaint; otherwise the golden
    # races the toggle button's three visual phases (initial, lit, restored)
    # even though the document text is identically bold in every run.
    d.key("b", mods="ctrl")
    d.wait_idle()
    scenario.check_screen("bold")
