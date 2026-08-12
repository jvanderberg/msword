#!/usr/bin/env python3
"""Sweep-compile the Opus engine translation units with clang on macOS.

Mirrors the real src/CMakeLists.txt: the same source list, the same per-file
COMPILE_DEFINITIONS, and the LANGUAGE C overrides for the .C files. This is
the canonical "how far does the engine compile?" probe for the macOS port,
independent of the (still Windows-only) CMake build.

Usage:
  python3 src/port/macos/check_engine_compile.py [--verbose] [--errors]
"""

from __future__ import annotations

import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
CMAKE = ROOT / "src" / "CMakeLists.txt"
GEN = ROOT / "build" / "macos" / "generated" / "original"

INCLUDES = [
    GEN,
    ROOT / "src/port/macos/win32shim/include",
    ROOT / "src/port/original",
    ROOT / "src/Opus/wordtech",
    ROOT / "src/Opus/lib",
    ROOT / "src/Opus/dlg",
    ROOT / "src/Opus/resource",
    ROOT / "src/Opus",
]
BASE_DEFS = ["WIN", "WIN23", "CRLF", "NONATIVE", "OPUS_X64", "NOMINMAX"]
WARN_SILENCE = [
    "-w", "-Wno-return-mismatch", "-Wno-implicit-function-declaration",
    "-Wno-implicit-int", "-Wno-int-conversion",
    "-Wno-incompatible-pointer-types",
    "-Wno-incompatible-function-pointer-types",
]


def engine_sources() -> list[str]:
    text = CMAKE.read_text()
    m = re.search(r"add_library\(opus_original_engine STATIC\n(.*?)\n\)",
                  text, re.DOTALL)
    if not m:
        sys.exit("could not find opus_original_engine source list")
    files = []
    for line in m.group(1).splitlines():
        line = line.strip()
        if line and (line.endswith(".c") or line.endswith(".cpp")):
            files.append(line)
    return files


def per_file_defs() -> dict[str, list[str]]:
    """Parse COMPILE_DEFINITIONS from set_source_files_properties blocks."""
    text = CMAKE.read_text()
    result: dict[str, list[str]] = {}
    for m in re.finditer(
            r"set_source_files_properties\((.*?)PROPERTIES\s+"
            r"COMPILE_DEFINITIONS\s+([^\)]+)\)", text, re.DOTALL):
        files = m.group(1).split()
        defs = m.group(2).strip().strip('"').replace(";", " ").split()
        for f in files:
            result.setdefault(f, []).extend(defs)
    return result


def force_c() -> set[str]:
    text = CMAKE.read_text()
    m = re.search(r"set_source_files_properties\(([^\)]*?)PROPERTIES "
                  r"LANGUAGE C\)", text, re.DOTALL)
    return set(m.group(1).split()) if m else set()


def compile_one(rel: str, extra_defs: list[str], as_c: bool) -> tuple[str, bool, str]:
    src = ROOT / "src" / rel
    is_cpp = rel.endswith(".cpp") and not as_c
    std = "-std=gnu++17" if is_cpp else "-std=gnu89"
    cmd = ["clang", "-c", str(src), "-o", "/dev/null", std,
           "-funsigned-char", "-fms-extensions", *WARN_SILENCE, "-ferror-limit=3"]
    for inc in INCLUDES:
        cmd += ["-I", str(inc)]
    for d in BASE_DEFS + extra_defs:
        cmd.append(f"-D{d}")
    proc = subprocess.run(cmd, capture_output=True, text=True)
    return rel, proc.returncode == 0, proc.stderr


def main() -> int:
    verbose = "--verbose" in sys.argv
    show_errors = "--errors" in sys.argv
    sources = engine_sources()
    defs = per_file_defs()
    cfiles = force_c()

    tasks = [(f, defs.get(f, []), f in cfiles) for f in sources]
    with ThreadPoolExecutor(max_workers=8) as pool:
        results = list(pool.map(lambda t: compile_one(*t), tasks))

    ok = [r for r in results if r[1]]
    fail = [r for r in results if not r[1]]

    if verbose or show_errors:
        for rel, passed, err in sorted(fail):
            first = next((l for l in err.splitlines() if "error:" in l), "")
            print(f"FAIL {rel} :: {first.split('error:')[-1].strip()[:80]}")

    if show_errors:
        cats: dict[str, int] = {}
        for _, _, err in fail:
            for l in err.splitlines():
                if "error:" in l:
                    key = re.sub(r"'[^']*'", "'X'",
                                 l.split("error:")[-1].strip())[:60]
                    cats[key] = cats.get(key, 0) + 1
                    break
        print("\n=== first-error histogram ===")
        for key, n in sorted(cats.items(), key=lambda kv: -kv[1]):
            print(f"{n:4d}  {key}")

    print(f"\nengine compile: {len(ok)}/{len(results)} clean, "
          f"{len(fail)} failing")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
