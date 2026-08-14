"""A real event-pump batch still performs drag selection and replacement."""


def run(scenario):
    d = scenario.driver

    d.type_text("ABCDEFGHIJ")
    d.send_batch([
        {"cmd": "mouse", "x": 28, "y": 104, "button": "left",
         "action": "down"},
        {"cmd": "mouse", "x": 65, "y": 104, "button": "left",
         "action": "move"},
        {"cmd": "mouse", "x": 65, "y": 104, "button": "left",
         "action": "up"},
    ])

    # This checks the document selection itself: replacing a successful drag
    # removes BCD.  A pixel-only assertion could pass with stale highlighting.
    d.type_text("X")
    scenario.check_screen("drag-replace")
