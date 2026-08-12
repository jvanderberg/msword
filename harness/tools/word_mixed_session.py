#!/usr/bin/env python3
"""Long-lived mixed editing/persistence regression in one WORD1 process.

Unlike the focused scenarios, this deliberately accumulates document, input,
menu, selection, and file-I/O state in the same process.  A JSON trace is
updated after every phase so a crash or protocol timeout identifies the last
completed operation.
"""

from __future__ import annotations

import argparse
import json
import statistics
import sys
import time
from pathlib import Path

HARNESS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HARNESS))

from word_harness.driver import WordDriver


FILE_MENU = (17, 9)
EDIT_MENU = (52, 9)
FILE_OPEN = (35, 47)
FILE_SAVE = (35, 82)
FILE_SAVE_AS = (40, 101)


def percentile(values: list[float], fraction: float) -> float:
    ordered = sorted(values)
    return ordered[max(0, int(len(ordered) * fraction) - 1)]


class Trace:
    def __init__(self, path: Path | None):
        self.path = path
        self.started = time.time()
        self.events: list[dict] = []

    def mark(self, cycle: int, phase: str, seconds: float = 0.0,
             state: dict | None = None) -> None:
        event = {"cycle": cycle, "phase": phase,
                 "elapsed_seconds": round(time.time() - self.started, 3),
                 "phase_seconds": round(seconds, 4)}
        if state is not None:
            event["state"] = state
        self.events.append(event)
        if self.path is not None:
            self.path.write_text(json.dumps(self.events, indent=2) + "\n")


def timed(driver: WordDriver, trace: Trace, cycle: int, phase: str,
          operation, include_state: bool = False) -> float:
    started = time.monotonic()
    operation()
    driver.wait_idle()
    driver.ping()
    elapsed = time.monotonic() - started
    trace.mark(cycle, phase, elapsed,
               driver.state() if include_state else None)
    return elapsed


def menu_command(driver: WordDriver, command: tuple[int, int]) -> None:
    driver.click(*FILE_MENU)
    driver.wait_idle()
    driver.click(*command)


def commit_alpha_insert(driver: WordDriver) -> None:
    """Close Word's temporary 32-CP quick-insert reservation.

    Protocol idle and Home/End can run inside InsertLoopCh before EndInsert.
    A Left/Right round trip deterministically commits the piece while
    restoring the visible insertion point.
    """
    driver.key("left")
    driver.key("right")
    driver.wait_idle()


def timed_menu_command(driver: WordDriver, trace: Trace, cycle: int,
                       phase: str, command: tuple[int, int],
                       continuation=None) -> float:
    """Time menu presentation, command dispatch, and command settling.

    Driver mouse/text replies acknowledge queued input, not completion of the
    engine command it triggers.  Keeping the final wait separate localizes a
    slow Save/Open without adding timing hooks to the persistence engine.
    """
    started = time.monotonic()
    step = started
    driver.click(*FILE_MENU)
    now = time.monotonic()
    trace.mark(cycle, f"{phase}-menu-click", now - step)
    step = now
    driver.wait_idle()
    now = time.monotonic()
    trace.mark(cycle, f"{phase}-menu-ready", now - step)
    step = now
    driver.click(*command)
    now = time.monotonic()
    trace.mark(cycle, f"{phase}-dispatch", now - step)
    step = now
    if continuation is not None:
        continuation()
        now = time.monotonic()
        trace.mark(cycle, f"{phase}-input", now - step)
        step = now
    driver.wait_idle()
    now = time.monotonic()
    trace.mark(cycle, f"{phase}-settle", now - step)
    driver.ping()
    elapsed = time.monotonic() - started
    trace.mark(cycle, phase, elapsed, driver.state())
    return elapsed


def wait_for_file(path: Path, timeout: float = 8.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if path.exists() and path.stat().st_size > 512:
            return
        time.sleep(0.05)
    raise AssertionError(f"Save As did not create {path}")


def run(binary: Path, document: Path, cycles: int, reopen_every: int,
        max_p95_ms: float, max_open_settle_ms: float,
        log_dir: Path | None) -> None:
    if log_dir is not None:
        log_dir.mkdir(parents=True, exist_ok=True)
    trace = Trace(log_dir / "mixed-session.json" if log_dir else None)
    app_log = log_dir / "word.log" if log_dir else None
    document.unlink(missing_ok=True)
    driver = WordDriver(binary, headless=True, startup_timeout=20,
                        output_path=app_log)
    expected_chars = len("ABCDEFGHIJ")
    phase_times: list[float] = []
    save_times: list[float] = []
    reopen_count = 0
    try:
        driver.start()
        trace.mark(-1, "started", state=driver.state())
        driver.type_text("ABCDEFGHIJ")
        driver.wait_idle()
        menu_command(driver, FILE_SAVE_AS)
        driver.type_text(str(document))
        driver.key("return")
        wait_for_file(document)
        driver.wait_idle()
        driver.ping()
        trace.mark(-1, "save-as", state=driver.state())

        for cycle in range(cycles):
            token = f"\n{cycle:03d}-abcdefghijklmnopqrstuv-WiWi"

            def edit() -> None:
                commit_alpha_insert(driver)
                driver.key("end", mods="ctrl")
                # Ctrl+End targets Word's protected terminal paragraph; one
                # logical Left returns to the final visible insertion CP.
                driver.key("left")
                driver.type_text(token)
                commit_alpha_insert(driver)
                before_break = driver.state()
                driver.key("return")
                driver.type_text("iii")
                commit_alpha_insert(driver)
                after_break = driver.state()
                cp_advanced = after_break["cpFirst"] > before_break["cpFirst"]
                x_reset = after_break["xw"] < before_break["xw"]
                # Before the viewport fills, a new line moves the caret down.
                # At the bottom edge Word scrolls the document instead and Y
                # remains fixed; CP advance plus horizontal reset is the
                # stable text/layout invariant in both cases.
                if (not cp_advanced or not x_reset or
                        after_break["yw"] < before_break["yw"]):
                    raise AssertionError(
                        "caret did not track line break/text: "
                        f"before={before_break} after={after_break}")
                # Exercise line-local caret navigation without changing text.
                driver.key("home")
                driver.wait_idle()
                at_home = driver.state()
                driver.key("end")
                driver.wait_idle()
                at_end = driver.state()
                if at_home["xw"] >= at_end["xw"]:
                    raise AssertionError(
                        f"Home/End caret geometry is stale: "
                        f"home={at_home} end={at_end}")

            phase_times.append(timed(
                driver, trace, cycle, "edit-caret", edit, include_state=True))
            expected_chars += len(token) + 1 + len("iii")

            def keyboard_select() -> None:
                driver.key("shift", action="down")
                for _ in range(3):
                    driver.key("left")
                driver.key("shift", action="up")
                driver.wait_idle()
                selected = driver.state()
                # At the document end Word includes its protected terminal
                # paragraph position in the selection extent (three visible
                # glyphs therefore report as three or four CPs).
                selected_cps = selected["cpLim"] - selected["cpFirst"]
                if (selected_cps not in (3, 4) or
                        selected["fIns"] != 0):
                    raise AssertionError(
                        f"Shift+Left selection was lost: {selected}")
                driver.type_text("iii")
                commit_alpha_insert(driver)

            phase_times.append(timed(
                driver, trace, cycle, "keyboard-selection",
                keyboard_select, include_state=True))

            def mouse_select() -> None:
                driver.key("home", mods="ctrl")
                # Derive the ABCD boundary from Word's current layout rather
                # than baking in a pixel position from one font mapper.  The
                # macOS port deliberately maps Tms Rmn to Times New Roman, so
                # a fixed endpoint that selected four Arial glyphs can select
                # five Times glyphs even though hit testing is correct.
                for _ in range(4):
                    driver.key("right")
                driver.wait_idle()
                boundary = driver.state()
                if (boundary["cpFirst"] != 4 or
                        boundary["cpLim"] != 4 or
                        boundary["fIns"] != 1):
                    raise AssertionError(
                        f"could not resolve mouse target geometry: {boundary}")
                selected = None
                for _attempt in range(3):
                    driver.key("home", mods="ctrl")
                    driver.wait_idle()
                    origin = driver.state()
                    # Driver selection geometry is pane-local in Y while SDL
                    # mouse coordinates include the 56-pixel document-pane
                    # offset. Derive both endpoints because CP 4 can move to
                    # the next visual line after accumulated editing.
                    start_x = origin["xw"] + 4
                    start_y = origin["yw"] + 56
                    end_y = boundary["yw"] + 56
                    driver.send_batch([
                        {"cmd": "mouse", "x": start_x, "y": start_y,
                         "button": "left", "action": "down"},
                        {"cmd": "mouse", "x": boundary["xw"], "y": end_y,
                         "button": "left", "action": "move"},
                        {"cmd": "mouse", "x": boundary["xw"], "y": end_y,
                         "button": "left", "action": "up"},
                    ])
                    driver.wait_idle()
                    selected = driver.state()
                    if (selected["cpFirst"] == 0 and
                            selected["cpLim"] - selected["cpFirst"] == 4 and
                            selected["fIns"] == 0):
                        break
                if (selected["cpFirst"] != 0 or
                        selected["cpLim"] - selected["cpFirst"] != 4 or
                        selected["fIns"] != 0):
                    raise AssertionError(
                        f"mouse selection was lost: boundary={boundary} "
                        f"selected={selected}")
                # Restore ABCD so the fixed gesture remains valid next cycle.
                driver.type_text("ABCD")
                commit_alpha_insert(driver)
                driver.key("end", mods="ctrl")

            phase_times.append(timed(
                driver, trace, cycle, "mouse-selection",
                mouse_select, include_state=True))

            def menu_roundtrip() -> None:
                menu = FILE_MENU if cycle % 2 == 0 else EDIT_MENU
                driver.click(*menu)
                driver.key("escape")
                driver.wait_idle()
                focused = driver.state()
                if focused["focusClass"] != "OpusWwd":
                    raise AssertionError(
                        f"menu did not restore document focus: {focused}")

            phase_times.append(timed(
                driver, trace, cycle, "menu", menu_roundtrip,
                include_state=True))

            save_times.append(timed_menu_command(
                driver, trace, cycle, "save", FILE_SAVE))

            if reopen_every and (cycle + 1) % reopen_every == 0:
                def enter_open_path() -> None:
                    driver.type_text(str(document))
                    driver.key("return")

                phase_times.append(timed_menu_command(
                    driver, trace, cycle, "open", FILE_OPEN,
                    continuation=enter_open_path))
                reopen_count += 1
                verify_started = time.monotonic()
                persisted = 0
                selected = driver.state()
                # Opening and formatting are asynchronous relative to the
                # driver command queue.  Poll document semantics rather than
                # treating the first empty caret state as a settled Open.
                while time.monotonic() - verify_started < 5.0:
                    driver.key("a", mods="ctrl")
                    driver.wait_idle()
                    selected = driver.state()
                    persisted = selected["cpLim"] - selected["cpFirst"]
                    if persisted >= expected_chars:
                        break
                    driver.key("end", mods="ctrl")
                    time.sleep(0.05)
                if persisted < expected_chars:
                    raise AssertionError(
                        f"Open recovered only {persisted} chars; expected at "
                        f"least {expected_chars}; state={selected}")
                driver.key("end", mods="ctrl")
                driver.wait_idle()
                trace.mark(cycle, "open-verified",
                           time.monotonic() - verify_started,
                           driver.state())

            print(
                f"cycle {cycle:03d}: chars={expected_chars} "
                f"bytes={document.stat().st_size} "
                f"save_ms={save_times[-1] * 1000.0:.1f}", flush=True)
    finally:
        driver.stop()

    p95_ms = percentile(phase_times, 0.95) * 1000.0
    if p95_ms > max_p95_ms:
        raise AssertionError(
            f"mixed-operation p95 {p95_ms:.1f}ms exceeds "
            f"{max_p95_ms:.1f}ms")
    open_settles_ms = [
        event["phase_seconds"] * 1000.0 for event in trace.events
        if event["phase"] == "open-settle"
    ]
    if open_settles_ms and max(open_settles_ms) > max_open_settle_ms:
        raise AssertionError(
            f"Open settle {max(open_settles_ms):.1f}ms exceeds "
            f"{max_open_settle_ms:.1f}ms")
    print(
        f"PASS cycles={cycles} chars={expected_chars} "
        f"bytes={document.stat().st_size} reopens={reopen_count} "
        f"operation_median_ms={statistics.median(phase_times) * 1000.0:.1f} "
        f"operation_p95_ms={p95_ms:.1f} "
        f"save_median_ms={statistics.median(save_times) * 1000.0:.1f} "
        f"save_max_ms={max(save_times) * 1000.0:.1f}" +
        (f" open_settle_max_ms={max(open_settles_ms):.1f}"
         if open_settles_ms else ""))


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--document", type=Path,
                        default=Path("/private/tmp/word-mixed-session.doc"))
    parser.add_argument("--cycles", type=int, default=30)
    parser.add_argument("--reopen-every", type=int, default=10)
    # A phase intentionally bundles several user actions and idle barriers;
    # this bounds accumulated UI latency without pretending it is a single
    # keystroke measurement (word_input_latency.py covers that separately).
    parser.add_argument("--max-p95-ms", type=float, default=2000.0)
    parser.add_argument("--max-open-settle-ms", type=float, default=1500.0,
                        help="maximum post-Open repaint/semantic idle time")
    parser.add_argument("--log-dir", type=Path)
    args = parser.parse_args()
    if args.cycles < 1:
        parser.error("--cycles must be positive")
    if args.reopen_every < 0:
        parser.error("--reopen-every cannot be negative")
    run(args.binary.resolve(), args.document, args.cycles,
        args.reopen_every, args.max_p95_ms, args.max_open_settle_ms,
        args.log_dir)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
