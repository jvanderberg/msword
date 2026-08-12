#!/usr/bin/env python3
"""Guard native-word bulk moves across width-sensitive engine paths."""

from __future__ import annotations

import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[3]
SOURCES = [
    "src/Opus/wordtech/select.c",
    "src/Opus/wordtech/selectsp.c",
    "src/Opus/wordtech/selecttb.c",
    "src/Opus/wordtech/curskeys.c",
    "src/Opus/wordtech/fetch1.c",
    "src/Opus/wordtech/fetch2.c",
    "src/Opus/wordtech/disp2.c",
    "src/Opus/wordtech/disp3.c",
    "src/Opus/wordtech/disptbl.c",
    "src/Opus/wordtech/layout.c",
    "src/Opus/wordtech/layout1.c",
    "src/Opus/wordtech/layout2.c",
    "src/Opus/wordtech/layoutap.c",
    "src/Opus/wordtech/scroll.c",
    "src/Opus/wordtech/pagevw.c",
    "src/Opus/wordtech/format.c",
    "src/Opus/wordtech/insert.c",
    "src/Opus/wwact.c",
    "src/Opus/cmdwnd.c",
    "src/Opus/splitter.c",
    "src/Opus/statline.c",
    "src/Opus/CLIPBORD.C",
    "src/Opus/CLIPBRD2.C",
    "src/Opus/DDESRVR.C",
    "src/Opus/FIELDCMD.C",
    "src/Opus/ddeclnt.c",
    "src/Opus/ddesub.c",
    "src/Opus/dialog1.c",
    "src/Opus/dialog2.c",
    "src/Opus/dialog3.c",
    "src/Opus/dialog4.c",
    "src/Opus/dlgdoc.c",
    "src/Opus/dlghyph.c",
    "src/Opus/dlglook1.c",
    "src/Opus/dlglook2.c",
    "src/Opus/dlgmisc.c",
    "src/Opus/dlgopen.c",
    "src/Opus/dlgrec.c",
    "src/Opus/dlgtable.c",
    "src/Opus/fieldclc.c",
    "src/Opus/fieldcr.c",
    "src/Opus/fieldfmt.c",
    "src/Opus/fieldpic.c",
    "src/Opus/fieldprs.c",
    "src/Opus/fieldsc2.c",
    "src/Opus/fieldsp.c",
    "src/Opus/fieldspc.c",
    "src/Opus/res.c",
    "src/Opus/SYSCHG.C",
    "src/Opus/FILE2.C",
	"src/Opus/initwin.c",
    "src/Opus/filecvt.c",
    "src/Opus/filewin.c",
    "src/Opus/open.c",
    "src/Opus/openrare.c",
    "src/Opus/save.c",
    "src/Opus/savetext.c",
    "src/Opus/formatsp.c",
    "src/Opus/style.c",
    "src/Opus/stylesub.c",
    "src/Opus/wordtech/savefast.c",
    "src/Opus/wordtech/stysubs.c",
    "src/Opus/wordtech/tablecmd.c",
    "src/Opus/wordtech/tableins.c",
    "src/Opus/wordtech/tablesub.c",
    "src/Opus/wordtech/fetchtb.c",
    "src/Opus/wordtech/prl.c",
]


def calls(source: str, name: str) -> list[str]:
    return re.findall(rf"\b{name}\s*\([^;]*;", source, re.DOTALL)


def normalized_size(call: str) -> bool:
    return (
        re.search(r"/\s*sizeof\s*\(\s*int\s*\)", call) is not None
        or "CwFromCch" in call
    )


def main() -> int:
    failures: list[str] = []
    combined = ""
    for relative in SOURCES:
        path = ROOT / relative
        source = path.read_text()
        combined += source
        for name in ("blt", "SetWords"):
            for call in calls(source, name):
                if "sizeof" in call and not normalized_size(call):
                    failures.append(
                        f"{relative}: byte sizeof reaches native-word {name}: "
                        f"{' '.join(call.split())}"
                    )
        for call in calls(source, "HAllocateCw"):
            if "sizeof" in call:
                failures.append(
                    f"{relative}: byte sizeof reaches word allocation: "
                    f"{' '.join(call.split())}"
                )

    expected_history_shift = re.compile(
        r"blt\s*\(\s*&rgselsInsert\[1\]\s*,"
        r"\s*&rgselsInsert\[0\]\s*,\s*cwSELS\s*\*"
        r"\s*\(iselsInsertMax\s*-\s*1\)\s*\)",
        re.MULTILINE,
    )
    if len(expected_history_shift.findall(combined)) != 1:
        failures.append("selection history must shift with cwSELS * (N - 1)")

    cab_word_copy = re.compile(
        r"bltb\s*\([^;]*ciag\s*\*\s*sizeof\s*\(\s*WORD\s*\)\s*\)",
        re.DOTALL,
    )
    dialog_sources = (
        (ROOT / "src/Opus/dialog1.c").read_text()
        + (ROOT / "src/Opus/dialog2.c").read_text()
    )
    if len(cab_word_copy.findall(dialog_sources)) != 2:
        failures.append("both PRB/CAB directions must copy ciag 16-bit words")
    if re.search(r"\bblt\s*\([^;]*\bciag\b", dialog_sources, re.DOTALL):
        failures.append("16-bit CAB argument count still reaches native-word blt")
    if "DialogCabWordMustBeTwoBytes[(sizeof(WORD) == 2) ? 1 : -1]" not in dialog_sources:
        failures.append("CAB bridge compile-time WORD-width guard is missing")

    style_source = (ROOT / "src/Opus/stylesub.c").read_text()
    style_vote_source = (ROOT / "src/Opus/wordtech/stysubs.c").read_text()
    if re.search(
        r"SetBytes\s*\(\s*mpstccstc\s*,\s*0xff\s*,\s*sizeof\s*\(\s*mpstccstc\s*\)\s*\)",
        style_source,
    ) is None:
        failures.append("style dependency byte map must be initialized by byte size")
    if re.search(r"SetWords\s*\(\s*mpstccstc\b", style_source):
        failures.append("style dependency byte map still reaches native-word fill")
    if re.search(
        r"SetBytes\s*\(\s*rggrpvote\s*,\s*0\s*,\s*cfoo\s*\*\s*ifooMac\s*\)",
        style_vote_source,
    ) is None:
        failures.append("style vote byte array must be initialized by byte count")
    if re.search(r"SetWords\s*\(\s*rggrpvote\b", style_vote_source):
        failures.append("style vote byte array reaches native-word fill")

    syschg_source = (ROOT / "src/Opus/SYSCHG.C").read_text()
    canned_font_copy = re.compile(
        r"ppaf->cbPafM1\s*=\s*offset\s*\(\s*PAF\s*,\s*rghps\s*\)\s*\+"
        r"\s*ihpsCannedMax\s*-\s*1\s*;\s*"
        r"bltbx\s*\(\s*\(LPCH\)rghpsCanned\s*,\s*\(LPCH\)ppaf->rghps\s*,"
        r"\s*ihpsCannedMax\s*\)",
        re.DOTALL,
    )
    if canned_font_copy.search(syschg_source) is None:
        failures.append("canned font sizes must copy only the source byte array")
    if re.search(
        r"bltbx\s*\([^;]*rghpsCanned[^;]*cbPafM1\s*=", syschg_source, re.DOTALL
    ):
        failures.append("PAF record length is still used as canned-size copy count")

    heap_source = (ROOT / "src/port/original/opus_x64_heap.h").read_text()
    if re.search(
        r"#define\s+HAllocateCw\(cw\)[^\n]*\(size_t\)\(cw\)\s*\*\s*sizeof\(int\)",
        heap_source,
    ) is None:
        failures.append("OPUS_X64 HAllocateCw must use native-int units")
    if re.search(
        r"#define\s+FChngSizeHCw\(h,\s*cw,\s*shrink\)\s*\\\n"
        r"\s*OpusFChngSizeHCb\([^\n]*\(size_t\)\(cw\)\s*\*\s*sizeof\(int\)",
        heap_source,
    ) is None:
        failures.append("OPUS_X64 FChngSizeHCw must use native-int units")

    word_source = (ROOT / "src/Opus/wordtech/word.h").read_text()
    fixed_word_pack = re.compile(
        r"static\s+__inline\s+void\s+OpusMovePwToPch\([^}]*"
        r"pch\[0\]\s*=\s*\(char\)pb\[0\];[^}]*"
        r"pch\[1\]\s*=\s*\(char\)pb\[1\];",
        re.DOTALL,
    )
    if fixed_word_pack.search(word_source) is None:
        failures.append("OPUS_X64 MovePwToPch must pack exactly two wire bytes")

    wordwin_source = (ROOT / "src/Opus/wordwin.h").read_text()
    if re.search(
        r"#ifdef\s+OPUS_X64[^#]*"
        r"#define\s+FStSame\s*\(\s*st1\s*,\s*st2\s*\)\s*"
        r"!FNeSt\s*\(\s*\(st1\)\s*,\s*\(st2\)\s*\)",
        wordwin_source,
        re.DOTALL,
    ) is None:
        failures.append("OPUS_X64 Pascal-string equality must compare lengths first")

    packed_prl_sources = (
        (ROOT / "src/Opus/dlgtable.c").read_text()
        + (ROOT / "src/Opus/wordtech/tablecmd.c").read_text()
        + (ROOT / "src/Opus/wordtech/tablesub.c").read_text()
    )
    if re.search(r"cch\s*\+=\s*sizeof\s*\(\s*int\s*\)", packed_prl_sources):
        failures.append("packed table PRL length still advances by native int width")

    file2_source = (ROOT / "src/Opus/FILE2.C").read_text()
    initwin_source = (ROOT / "src/Opus/initwin.c").read_text()
    exact_fcb_size = r"sizeof\s*\(\s*struct\s+FCB\s*\)\s*\+\s*st\s*\[\s*0\s*\]\s*-\s*1"
    if re.search(r"cbNew\s*=\s*" + exact_fcb_size, file2_source) is None:
        failures.append("FNameFn must size the variable FCB filename tail in bytes")
    if re.search(
        r"FChngSizeHCb\s*\([^;]*" + exact_fcb_size,
        initwin_source,
        re.DOTALL,
    ) is None:
        failures.append("scratch FCB must reserve its maximum filename tail in bytes")
    if re.search(r"CHAR\s+st\s*\[\s*ichMaxFile\s*\+\s*1\s*\]", initwin_source) is None:
        failures.append("scratch Pascal filename buffer must include its length byte")

    definitions = {
        "cwCA": "src/Opus/wordtech/word.h",
        "cwSELS": "src/Opus/wordtech/word.h",
        "cwDR": "src/Opus/wordtech/disp.h",
        "cwDRF": "src/Opus/wordtech/disp.h",
        "cwLR": "src/Opus/wordtech/layout.h",
        "cwLBS": "src/Opus/wordtech/layout.h",
    }
    for macro, relative in definitions.items():
        header = (ROOT / relative).read_text()
        pattern = rf"#define\s+{macro}\b[^\n]*/\s*sizeof\s*\(\s*int\s*\)"
        if re.search(pattern, header) is None:
            failures.append(f"{macro} is not normalized to native int units")

    if failures:
        raise SystemExit("\n".join(failures))
    print(
        "check_bulk_move_width: PASS "
        f"({len(SOURCES)} paths, selection/CAB/style/file/PRL invariants + 6 macros)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
