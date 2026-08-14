"""Headed-only AppKit menu structure and Word-command dispatch acceptance."""

from __future__ import annotations

from pathlib import Path

from PIL import Image

from word_harness.scenario import ARTIFACTS_DIR


EXPECTED_TOP_LEVEL = [
    "Microsoft Word", "File", "Edit", "View", "Insert", "Format",
    "Utilities", "Window", "Help",
]


def _items(snapshot, menu_title):
    return next(menu["items"] for menu in snapshot["menus"]
                if menu["title"] == menu_title)


def _item(snapshot, menu_title, item_prefix):
    return next(item for item in _items(snapshot, menu_title)
                if item.get("title", "").startswith(item_prefix))


def run(scenario):
    driver = scenario.driver
    # AppKit is intentionally absent from deterministic headless runs, which
    # retain the classic menu so the legacy tracker remains covered.
    if driver.headless:
        return

    snapshot = driver.native_menu()
    titles = [menu["title"] for menu in snapshot["menus"]]
    if titles != EXPECTED_TOP_LEVEL:
        raise AssertionError(f"wrong native main-menu structure: {titles}")
    if any("&" in item.get("title", "") and item.get("command", 0) != 0
           for menu in snapshot["menus"] for item in menu["items"]):
        raise AssertionError("Win16 mnemonic ampersand leaked into AppKit menu")

    expected_keys = {
        ("File", "New"): "n", ("File", "Open"): "o",
        ("File", "Close"): "w", ("File", "Save"): "s",
        ("File", "Print"): "p", ("Edit", "Undo"): "z",
        ("Edit", "Cut"): "x", ("Edit", "Copy"): "c",
        ("Edit", "Paste"): "v", ("Edit", "Search"): "f",
    }
    for (menu, item), key in expected_keys.items():
        actual = _item(snapshot, menu, item)["key"]
        if actual != key:
            raise AssertionError(
                f"{menu}/{item} has key equivalent {actual!r}, expected {key!r}")
    if any(item.get("title") == "Exit" for item in _items(snapshot, "File")):
        raise AssertionError("Windows Exit command was duplicated in File menu")
    if not _item(snapshot, "Microsoft Word", "About")["enabled"]:
        raise AssertionError("native application About item is disabled")

    # Retain headed visual evidence. In the framebuffer the Font toolbar now
    # begins at y=0; there is no document-embedded File/Edit/... menu strip.
    artifact_dir = ARTIFACTS_DIR / "word_native_macos_menu"
    artifact_dir.mkdir(parents=True, exist_ok=True)
    bitmap = artifact_dir / "window-with-native-menu.bmp"
    png = artifact_dir / "window-with-native-menu.png"
    driver.screenshot(bitmap)
    image = Image.open(bitmap).convert("RGB")
    image.save(png)
    bitmap.unlink()
    if image.getpixel((0, 0))[0] > 220 or image.getpixel((500, 70))[0] < 245:
        raise AssertionError("classic menu space still occupies the document window")

    # Invoke actual NSMenuItem targets, not synthetic keyboard events. A
    # regular mirrored Word item must reach the original formatting dialog.
    driver.invoke_native_menu("Format/Character...")
    driver.wait_idle()
    if driver.state()["focusClass"] not in {"BUTTON", "COMBOBOX", "EDIT"}:
        raise AssertionError(
            "AppKit Format/Character did not dispatch Word's command")
    driver.key("escape")
    driver.wait_idle()

    # The macOS application-menu About item is separately wired back to the
    # original Help/About command rather than AppKit's generic about panel.
    driver.invoke_native_menu("Microsoft Word/About Microsoft Word 1.1a")
    driver.wait_idle()
    if driver.state()["focusClass"] != "BUTTON":
        raise AssertionError("application-menu About did not open Word's dialog")
    driver.key("return")
    driver.wait_idle()
