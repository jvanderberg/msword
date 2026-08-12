"""Stub pipeline validation: blank scene, typing, clicking, backspace."""


def run(scenario):
    d = scenario.driver

    scenario.check_screen("initial")

    d.type_text("Hello, Word for Mac")
    scenario.check_screen("typed")

    d.click(320, 240)
    d.click(100, 400)
    scenario.check_screen("clicked")

    for _ in range(4):
        d.key("backspace")
    scenario.check_screen("backspaced")
