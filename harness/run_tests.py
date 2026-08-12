#!/usr/bin/env python3
"""Run look-and-feel scenarios against a driver-enabled build.

Usage:
  python3 harness/run_tests.py --binary build/macos/word_stub
  python3 harness/run_tests.py --binary ... --bless          # update goldens
  python3 harness/run_tests.py --binary ... --only typing
"""

from __future__ import annotations

import argparse
import importlib.util
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from word_harness.driver import WordDriver
from word_harness.scenario import Scenario

SCENARIOS_DIR = Path(__file__).resolve().parent / "scenarios"


def load_scenarios(only: str | None):
    modules = []
    for path in sorted(SCENARIOS_DIR.glob("*.py")):
        if path.name.startswith("_"):
            continue
        if only and only not in path.stem:
            continue
        spec = importlib.util.spec_from_file_location(path.stem, path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        if hasattr(module, "run"):
            modules.append((path.stem, module))
    return modules


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary",
                        help="driver-enabled app binary (required unless --list)")
    parser.add_argument("--bless", action="store_true",
                        help="record current screenshots as goldens")
    parser.add_argument("--only", help="substring filter on scenario names")
    parser.add_argument("--list", action="store_true",
                        help="list available scenarios and exit")
    parser.add_argument("--headed", action="store_true",
                        help="show the app window while running")
    parser.add_argument("--log-dir", type=Path,
                        help="write each scenario's combined app output here")
    args = parser.parse_args()

    if args.list:
        for name, _ in load_scenarios(args.only):
            print(name)
        return 0
    if not args.binary:
        parser.error("--binary is required unless --list is given")

    scenarios = load_scenarios(args.only)
    if not scenarios:
        print("no scenarios matched")
        return 2

    failures = 0
    for name, module in scenarios:
        output_path = args.log_dir / f"{name}.log" if args.log_dir else None
        scenario = None
        try:
            with WordDriver(args.binary, headless=not args.headed,
                            env=getattr(module, "DRIVER_ENV", None),
                            output_path=output_path) as driver:
                scenario = Scenario(
                    name=name, driver=driver, bless=args.bless)
                module.run(scenario)
        except Exception as exc:  # noqa: BLE001 - report and continue
            print(f"FAIL {name}: exception: {exc}")
            failures += 1
            continue
        assert scenario is not None
        for outcome in scenario.outcomes:
            if outcome.blessed:
                print(f"BLESS {name}/{outcome.name}")
            elif outcome.missing_golden:
                print(f"FAIL {name}/{outcome.name}: no golden "
                      f"(run with --bless to record)")
                failures += 1
            elif outcome.passed:
                print(f"PASS {name}/{outcome.name}")
            else:
                print(f"FAIL {name}/{outcome.name}: {outcome.result.reason}"
                      + (f", bbox {outcome.result.diff_bbox}"
                         if outcome.result.diff_bbox else "")
                      + (f" (diff: {outcome.result.diff_path})"
                         if outcome.result.diff_path else ""))
                failures += 1

    print(f"\n{'FAILED' if failures else 'OK'} "
          f"({len(scenarios)} scenario(s), {failures} failure(s))")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
