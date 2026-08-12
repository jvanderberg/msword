"""Known-unported feature commands stay disabled and cannot crash WORD1."""

VIEW_MENU = (92, 9)
UTILITIES_MENU = (236, 9)


def _try_disabled(driver, menu, item_y):
    driver.click(*menu)
    driver.click(menu[0] + 20, item_y)
    driver.ping()
    # Disabled items leave their popup open; close it before the next check.
    driver.key("escape")


def run(scenario):
    driver = scenario.driver

    _try_disabled(driver, VIEW_MENU, 27)       # Outline
    _try_disabled(driver, UTILITIES_MENU, 27)  # Spelling
    _try_disabled(driver, UTILITIES_MENU, 46)  # Thesaurus

    driver.type_text("Editing remains responsive")
    driver.wait_idle()
