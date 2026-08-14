"""macOS Command accelerators and classic ampersand menu mnemonics."""


def run(scenario):
    d = scenario.driver

    # Command-Z must enter Word through its native Ctrl-based keymap and undo
    # a real edit, not merely produce (or suppress) a printable character.
    d.type_text("command undo")
    d.wait_idle()
    before_undo = d.state()["docCpMac"]
    d.key("z", mods="cmd")
    d.wait_idle()
    after_undo = d.state()["docCpMac"]
    if after_undo >= before_undo:
        raise AssertionError(
            f"Command-Z did not undo typing: {before_undo} -> {after_undo}")

    # Refill the document, use Command-A, then invoke Edit > &Copy solely by
    # its Option/Alt mnemonic sequence.  Command-V proves that the mnemonic
    # selected the actual menu command and that another Command accelerator
    # travels through the same native mapping.
    d.type_text("menu mnemonic copy")
    d.key("a", mods="cmd")
    d.wait_idle()
    selected = d.state()
    selection_length = selected["cpLim"] - selected["cpFirst"]
    if selected["fIns"] != 0 or selection_length <= 0:
        raise AssertionError(f"Command-A did not select the document: {selected}")

    d.key("e", mods="alt")       # &Edit
    d.key("c")                   # &Copy
    d.wait_idle()
    d.key("end")
    d.wait_idle()
    before_paste = d.state()["docCpMac"]
    d.type_text(" ")
    d.key("v", mods="cmd")
    d.wait_idle()
    after_paste = d.state()["docCpMac"]
    if after_paste - before_paste <= 1:
        raise AssertionError(
            "Option-E, C did not invoke Copy or Command-V did not paste: "
            f"document extent {before_paste} -> {after_paste}")
