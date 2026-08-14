"""Status-line state and numeric-field painting regression."""

import time

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


# Headless tests normally retain the historical no-printer profile so their
# layout goldens stay deterministic. This focused scenario enables the same
# virtual printer advertised by default in the headed macOS application.
DRIVER_ENV = {"WB_PRINTER_DEVICE": "1"}


def _dark_pixels(image, box):
    return sum(1 for pixel in image.crop(box).getdata() if max(pixel) < 100)


def _wait_status(driver, predicate, label):
    deadline = time.monotonic() + 2.0
    state = driver.state()
    while time.monotonic() < deadline and not predicate(state):
        time.sleep(0.05)
        state = driver.state()
    if not predicate(state):
        raise AssertionError(f"status {label} did not settle: {state}")
    return state


def run(scenario):
    d = scenario.driver
    d.type_text("abcd")
    d.wait_idle()
    end = _wait_status(d, lambda state: state["statusColumn"] == 5,
                       "initial fields")

    expected = {
        "statusSection": 1,
        "statusAt": 1440,
        "statusLine": 1,
        "statusColumn": 5,
    }
    actual = {key: end[key] for key in expected}
    if actual != expected:
        raise AssertionError(f"status state did not settle: {end}")

    # The old signed 3/4-bit SI fields made ficIntQ/ficIndexed negative under
    # Clang: state was correct, but integer/toggle paint switch cases were
    # unreachable. Probe the numeric value cells independently of OCR.
    path = ARTIFACTS_DIR / "word_status_line" / "numeric-fields.bmp"
    d.screenshot(path)
    image = Image.open(path).convert("RGB")
    path.unlink()
    probes = {
        "section": (123, 747, 149, 767),
        "line": (370, 747, 405, 767),
        "column": (441, 747, 476, 767),
    }
    missing = {name: _dark_pixels(image, box)
               for name, box in probes.items()
               if _dark_pixels(image, box) == 0}
    if missing:
        raise AssertionError(f"status numeric fields were not painted: {missing}")

    # The final status item is an elastic blank field.  It must be painted
    # with the button-face brush rather than exposing the darker status-window
    # erase brush across the rest of a wide window.
    if image.size != (1024, 768):
        raise AssertionError(f"unexpected status screenshot size: {image.size}")
    footer_pixels = {
        "field face": image.getpixel((200, 756)),
        "inactive toggles": image.getpixel((600, 756)),
        "blank tail": image.getpixel((800, 756)),
        "top highlight": image.getpixel((800, 744)),
    }
    expected_pixels = {
        "field face": (192, 192, 192),
        "inactive toggles": (192, 192, 192),
        "blank tail": (192, 192, 192),
        "top highlight": (255, 255, 255),
    }
    if footer_pixels != expected_pixels:
        raise AssertionError(
            f"status footer shading regressed: {footer_pixels}")

    d.key("left")
    d.wait_idle()
    moved = _wait_status(d, lambda state: state["statusColumn"] == 4,
                         "caret movement")
    if moved["statusColumn"] != 4 or moved["statusColumn"] == end["statusColumn"]:
        raise AssertionError(f"status column did not track the caret: {moved}")

    # Native SDL character delivery must invalidate the engine's line cache
    # just as the original Win16 message filter did.  Multiple Returns catch
    # the former failure mode where the caret moved but the footer froze on
    # Line 2 / the first updated vertical position.
    d.key("end")
    for line in range(2, 6):
        d.key("return")
        d.wait_idle()
        advanced = _wait_status(
            d,
            lambda state, expected=line: (
                state["statusLine"] == expected
                and state["statusColumn"] == 1
            ),
            f"typed Return to line {line}",
        )
        expected_at = 1440 + (line - 1) * 225
        if advanced["statusAt"] != expected_at:
            raise AssertionError(
                f"status vertical position did not advance on line {line}: "
                f"{advanced}")
