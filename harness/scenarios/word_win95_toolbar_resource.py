"""The opt-in Word 95 chrome renders its embedded RT_BITMAP toolbar."""

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


# This scenario isolates embedded toolbar bitmap rendering. The production
# Win95 shell deliberately enters Page View on a 750 ms post-startup timer;
# racing that unrelated transition made the galley-view golden depend on
# total startup duration. Other Win95 scenarios retain the production mode.
DRIVER_ENV = {
    "WB_WIN95_CHROME": "1",
    "WB_WIN95_STARTUP_PAGE_VIEW": "0",
}


def run(scenario):
    driver = scenario.driver
    driver.wait_idle()
    scenario.check_screen("toolbar-resource")
    image = Image.open(
        ARTIFACTS_DIR / "word_win95_toolbar_resource" /
        "toolbar-resource.png").convert("RGB")
    # The resource-backed buttons occupy the two toolbar bands. A blank gray
    # fallback cannot produce this mix of black glyphs and blue icon pixels.
    band = image.crop((0, 18, 800, 82))
    black = sum(red < 32 and green < 32 and blue < 32
                for red, green, blue in band.getdata())
    blue = sum(blue > 100 and blue > red * 2 and blue > green * 2
               for red, green, blue in band.getdata())
    if black < 600 or blue < 40:
        raise AssertionError(
            f"Word 95 toolbar bitmap did not render (black={black}, blue={blue})")
