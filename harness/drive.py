#!/usr/bin/env python3
"""Interactively drive a driver-enabled build like a user.

Usage:
  python3 harness/drive.py --binary build/macos/word_stub [--headed]

Commands (one per line):
  type <text>            inject text
  key <name> [mods]      e.g. "key return", "key s ctrl"
  click <x> <y> [button|dblclick]
  move <x> <y>
  shot [path]            screenshot (default harness/artifacts/drive-N.png)
  raw <json>             send a raw protocol line
  quit
"""

from __future__ import annotations

import argparse
import shlex
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from word_harness.driver import WordDriver

ARTIFACTS = Path(__file__).resolve().parent / "artifacts"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", required=True)
    parser.add_argument("--headed", action="store_true")
    args = parser.parse_args()

    shot_index = 0
    with WordDriver(args.binary, headless=not args.headed) as driver:
        print("connected; type 'help' for commands")
        for line in sys.stdin:
            parts = shlex.split(line.strip())
            if not parts:
                continue
            cmd, rest = parts[0], parts[1:]
            try:
                if cmd == "help":
                    print(__doc__)
                elif cmd == "type":
                    driver.type_text(" ".join(rest))
                elif cmd == "key":
                    driver.key(rest[0], rest[1] if len(rest) > 1 else "")
                elif cmd == "click":
                    action = "click"
                    button = "left"
                    if len(rest) > 2:
                        if rest[2] == "dblclick":
                            action = "dblclick"
                        else:
                            button = rest[2]
                    driver.click(int(rest[0]), int(rest[1]), button, action)
                elif cmd == "move":
                    driver.click(int(rest[0]), int(rest[1]), action="move")
                elif cmd == "shot":
                    if rest:
                        path = Path(rest[0])
                    else:
                        shot_index += 1
                        path = ARTIFACTS / f"drive-{shot_index}.bmp"
                    saved = driver.screenshot(path)
                    if saved.suffix == ".bmp":
                        from PIL import Image
                        png = saved.with_suffix(".png")
                        Image.open(saved).convert("RGB").save(png)
                        saved.unlink()
                        saved = png
                    print(f"saved {saved}")
                elif cmd == "raw":
                    import json
                    print(driver.send(json.loads(" ".join(rest))))
                elif cmd == "quit":
                    break
                else:
                    print(f"unknown command: {cmd}")
            except Exception as exc:  # noqa: BLE001
                print(f"error: {exc}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
