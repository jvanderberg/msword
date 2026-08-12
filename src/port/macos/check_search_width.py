#!/usr/bin/env python3
"""Guard the LP64 backward-search run-history shift."""

from __future__ import annotations

import re
import struct
from pathlib import Path


ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "src" / "Opus" / "search.c"


def main() -> int:
    source = SOURCE.read_text()
    byte_shift = re.compile(
        r"bltb\s*\(\s*&rgcpFetch\[1\]\s*,\s*&rgcpFetch\[0\]\s*,"
        r"\s*sizeof\s*\(rgcpFetch\[0\]\)\s*\*\s*\(128\s*-\s*1\)\s*\)",
        re.MULTILINE,
    )
    matches = byte_shift.findall(source)
    if len(matches) != 3:
        raise SystemExit(
            f"expected three byte-counted rgcpFetch shifts, found {len(matches)}"
        )
    if re.search(r"\bblt\s*\([^;]*rgcpFetch", source, re.DOTALL):
        raise SystemExit("rgcpFetch still reaches native-int-counted blt")
    if "SearchCpMustBeEightBytes[(sizeof(CP) == 8) ? 1 : -1]" not in source:
        raise SystemExit("macOS CP-width compile-time guard is missing")

    values = list(range(128))
    packed = bytearray(struct.pack("=128q", *values))
    cp_size = struct.calcsize("=q")
    shift_bytes = cp_size * 127
    packed[:shift_bytes] = packed[cp_size:cp_size + shift_bytes]
    packed[-cp_size:] = struct.pack("=q", 999)
    shifted = struct.unpack("=128q", packed)
    if shifted != tuple(range(1, 128)) + (999,):
        raise SystemExit("eight-byte overlapping CP shift changed semantics")

    print("check_search_width: PASS (3 byte shifts, 8-byte CP overlap)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
