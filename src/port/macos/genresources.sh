#!/bin/zsh
# Reconstructs the generated Opus build inputs (command tables, dialog CAB
# initializers, cursor/bitmap/figure headers, DIB resources, dialog-check and
# menu-help tables) using the native host tools, on macOS. Mirrors the
# custom-command graph in src/CMakeLists.txt, which targets MSVC/PowerShell.
#
# Usage: src/port/macos/genresources.sh [<repo-root>]
# Produces headers under <build>/macos/generated/original.
set -euo pipefail

ROOT="${1:-$(cd "$(dirname "$0")/../../.." && pwd)}"
cd "$ROOT"
# The legacy host tools (mkcmd/bitapp) have fixed-size path buffers; long
# absolute paths overflow them and trip the stack protector (SIGTRAP). Keep
# every tool argument relative to the repo root, which we chdir into above.
SRC="src"
TOOLS="build/macos/tools"
TOOLS_ABS="$ROOT/build/macos/tools"  # for use inside (cd ...) subshells
GEN="build/macos/generated/original"
GEN_ABS="$ROOT/build/macos/generated/original"  # for use inside (cd ...) subshells
mkdir -p "$GEN/cabi"

LEGACY=(-funsigned-char -std=gnu89 -w
    -Wno-return-mismatch -Wno-implicit-function-declaration -Wno-implicit-int
    -Wno-int-conversion -Wno-incompatible-pointer-types
    -Wno-incompatible-function-pointer-types)
TOOLINC=(-Isrc/OpusEtAl/tools/src -Isrc/port/macos/win32shim/include)

echo "==> building host tools"
mkdir -p "$TOOLS"
cd "$ROOT"
clang src/OpusEtAl/tools/src/mkcmd.c    -o "$TOOLS/mkcmd"  -DOPUS_X64_TOOL ${TOOLINC[@]} -D_stricmp=strcasecmp ${LEGACY[@]}
clang src/OpusEtAl/tools/src/bitapp.c   -o "$TOOLS/bitapp" -DOPUS_X64_TOOL ${TOOLINC[@]} "-Dfcloseall()=fflush(NULL)" ${LEGACY[@]}
clang src/OpusEtAl/tools/src/mkdlg.c    -o "$TOOLS/mkdlg"  -DOPUS_X64_TOOL ${TOOLINC[@]} -Dstrcmpi=strcasecmp ${LEGACY[@]}
clang src/OpusEtAl/tools/src/mergeelx.c -o "$TOOLS/mergeelx" -DOPUS_X64_TOOL ${TOOLINC[@]} ${LEGACY[@]}
clang++ src/port/tools/opus_dibapp_tool.cpp -o "$TOOLS/dibapp" -std=c++20 -w
clang++ src/port/tools/opus_cabi_tool.cpp   -o "$TOOLS/cabi"   -std=c++20 \
    -DWIN -DWIN23 -DCRLF -DNONATIVE -DOPUS_X64 -DNOMINMAX \
    -Isrc/port/macos/win32shim/include -Isrc/port/original -Isrc/Opus/lib -Isrc/Opus -funsigned-char -w

echo "==> SDM CAB initializers"
"$TOOLS/cabi" "$GEN/cabi"

echo "==> command tables (MKCMD)"
cp "$SRC"/Opus/resource/opuscmd.cmd "$SRC"/Opus/resource/keys.cmd "$SRC"/Opus/resource/menus.cmd "$GEN/"
cp "$SRC/Opus/resource/ibcm.rel" "$GEN/IBCM.H"
# MKCMD has fixed-size path buffers (long absolute -s paths overflow and
# trip the stack protector), so feed it a relative dialog path from $GEN.
DLG_REL="$(python3 -c "import os,sys; print(os.path.relpath(sys.argv[1], sys.argv[2]))" "$SRC/Opus/dlg" "$GEN")/"
( cd "$GEN" && "$TOOLS_ABS/mkcmd" -T@13 -s"$DLG_REL" -bcabi/ opuscmd keys menus )

echo "==> cursors + bitmap/figure headers (BITAPP)"
for c in styname mic help cross vertout horzout prvwcrs; do
    "$TOOLS/bitapp" "$SRC/Opus/resource/$c.cur" "$GEN/$c.hc" >/dev/null
done
BITMAPS=(8hdr.hb 8otlpat.hb 8outline.hg 8pageico.hb 8paralig.hg 8ribbon.hg 8rulmark.hg 8rultgls.hg 8scrptpo.hg
    chdr.hb cotlpat.hb coutline.hg cpageico.hb cparalig.hg cribbon.hg crulmark.hg crultgls.hg cscrptpo.hg
    ehdr.hb eotlpat.hb eoutline.hg epageico.hb eparalig.hg eribbon.hg erulmark.hg erultgls.hg escrptpo.hg
    shdr.hb showvis.hb sotlpat.hb soutline.hg spageico.hb sparalig.hg sribbon.hg srulmark.hg srultgls.hg sscrptpo.hg
    vhdr.hb votlpat.hb voutline.hg vpageico.hb vparalig.hg vribbon.hg vrulmark.hg vrultgls.hg vscrptpo.hg
    mopus.hi mword.hi mwhires.hc split.hc column.hc)
for h in ${BITMAPS[@]}; do
    stem="${h%.*}"; ext="${h##*.}"
    case "$ext" in
        hi) s="$SRC/Opus/resource/$stem.ico" ;;
        hc) s="$SRC/Opus/resource/$stem.cur" ;;
        *)  s="$SRC/Opus/resource/$stem.bmp" ;;
    esac
    flag=(); if [[ "$ext" == hg ]]; then flag=(/g); fi
    "$TOOLS/bitapp" ${flag[@]} "$s" "$GEN/$h" >/dev/null
done

echo "==> DIB resources (DIBAPP)"
for d in "$SRC"/Opus/resource/*.dib; do
    "$TOOLS/dibapp" "$d" "$GEN/$(basename "$d" .dib).hb" >/dev/null
done

echo "==> dialog-check tables (MKDLG)"
( cd "$SRC/Opus/dlg" && "$TOOLS_ABS/mkdlg" "@elx.txt" "$GEN_ABS/dlgcheck.h" )

echo "==> menu-help + elx info headers"
python3 "$SRC/port/macos/gen_menuhelp.py" "$GEN/MENUHELP.TXT" "$GEN/menuhelp.h"
python3 "$SRC/port/macos/gen_elxinfo.py" "$SRC/OpusEtAl/tools/src/mergeelx.c" "$GEN/elxinfo.h"

echo "==> generated inputs ready in $GEN"
