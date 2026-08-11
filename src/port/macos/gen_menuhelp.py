#!/usr/bin/env python3
"""Reconstruction of the missing GenerateMenuHelpHeader.cmake step.

Converts MKCMD's MENUHELP.TXT (lines of `x,\t"string"`) into menuhelp.h.
Under OPUS_X64, menuhelp.c consumes OPUS_X64_MENU_HELP_STRING(iidstr),
an index into these strings in file order.
"""

import re
import sys


def main(input_path: str, output_path: str) -> int:
    strings = []
    with open(input_path, "r", encoding="latin-1") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith(";"):
                continue
            match = re.match(r'^x,\s*"(.*)"\s*$', line)
            if match is None:
                print(f"gen_menuhelp: unrecognized line: {line!r}",
                      file=sys.stderr)
                return 1
            strings.append(match.group(1))

    with open(output_path, "w", encoding="latin-1") as out:
        out.write("/* Generated from MENUHELP.TXT by gen_menuhelp.py."
                  "  Do Not Edit! */\n\n")
        out.write("static CODE char *opus_x64_rgszMenuHelp[] =\n{\n")
        for text in strings:
            escaped = text.replace("\\", "\\\\").replace('"', '\\"')
            out.write(f'\t"{escaped}",\n')
        out.write("};\n\n")
        out.write("#define OPUS_X64_MENU_HELP_STRING(iidstr) \\\n"
                  "\t(opus_x64_rgszMenuHelp[(iidstr)])\n")
        out.write(f"#define opus_x64_cMenuHelpStrings {len(strings)}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1], sys.argv[2]))
