# Word for Windows 1.1a → native macOS port — status

_Checkpoint: 2026-08-11. Branch `sudden-deer`._

Native macOS port of Microsoft Word 1.1a ("Opus"), built from the
jmarshall23/msword x64 source by re-implementing the Win32 platform layer
against SDL2. The engine (original C) is authoritative and unchanged in
spirit; all adaptation lives at the port boundary.

## TL;DR of where we are

- **Engine: 190/190 translation units compile** under clang on macOS, plus
  the 19-file `opus_x64_runtime` layer. `libopus_engine.a` builds.
- **`WORD1` links** (native arm64) against the SDL2 backend + weak stub
  layer.
- **WORD IS EDITING TEXT (2026-08-11).** Full boot into the main message
  loop; the `word_smoke` harness scenario types two paragraphs into the
  real engine and validates screenshots against blessed goldens
  (`harness/goldens/word_smoke/`). Deterministic across rebuilds.
- **Word LOOKS like Word (commits 9b1e4e4, cddc804):** menu bar
  (File…Help), document text at correct 10pt Normal metrics, status line
  at the bottom, clean Win3.x vertical scrollbar. Real font enumeration,
  GetClipBox, silent Yield; printer DC opt-in via `WB_PRINTER_DEVICE=1`
  (authentically shifts line-format metrics — enable + re-bless goldens
  deliberately).
- **Next:** menu dropdown mouse tracking + nonclient-bar hit-testing
  (wb_input.c offsets), ribbon/toolbar area, remaining boot stubs
  (AdjustWindowRect, LoadImage/icons, SetWindowsHook). Watch for more
  Win16-serialized property blobs like stStsh1 (see below).

## How to build & run

```sh
# one-time: regenerate the engine's derived resource headers
./src/port/macos/genresources.sh

# configure + build
cmake -S src/port/macos -B build/macos
cmake --build build/macos --target WORD1 -j8

# run headless (no window; software framebuffer only)
WORD_HEADLESS=1 ./build/macos/WORD1
# WB_TRACE=1 adds backend window/GDI trace lines to stderr.

# engine compile probe (190/190):
python3 src/port/macos/check_engine_compile.py

# backend smoke test (draws + screenshots, must pass):
cmake --build build/macos --target word_backend_selftest -j8
./build/macos/word_backend_selftest

# look-and-feel harness (validates screenshots vs goldens):
python3 harness/run_tests.py --binary build/macos/word_stub   # stub: passes
python3 harness/run_tests.py --binary build/macos/WORD1 --only word --bless
#   ^ the word_smoke scenario is staged; bless once WORD1 renders.
```

## Architecture / where things live

- `src/port/macos/win32shim/include/` — hand-written `windows.h` (+ shims:
  `direct.h`, `windowsx.h`, `shellapi.h`, `commdlg.h`, `malloc.h`). The
  honest inventory of the Win32 surface Word uses.
- `src/port/macos/backend/` — the SDL2 backend:
  - `wb_window.c` — HWND table, class registry, window tree, DCs,
    Get/SetWindowLong (incl. cbWndExtra slots), UpdateWindow/BeginPaint.
  - `wb_message.c` — FIFO message queue, GetMessage/PeekMessage/Dispatch,
    SDL + **driver-protocol** event translation.
  - `wb_gdi.c` — SelectObject/PatBlt/BitBlt/StretchBlt/lines/shapes/clip/
    SaveDC, stock objects, GetDeviceCaps.
  - `wb_text.c` — SDL2_ttf text, CreateFont*, TextOut/ExtTextOut, metrics.
  - `wb_input.c` — SDL key/mouse → WM_* with hit-testing.
  - `wb_menu.c` — full USER menu model; per-window GetSystemMenu.
  - `wb_user2.c` — scrollbars, ScrollDC/Window, clipboard, DIB bitmaps,
    text/paint/input queries.
  - `wb_lowmem.c` — **32-bit handle registry** (see gotcha #2).
  - `win32_stubs.c` — weak defaults for all 245 shim functions; memory/
    file/string/profile/time implemented for real over POSIX.
  - `win32_stubs2.c` — the Win16 names never prototyped in the shim
    (charset/rect/atoms real; handle creators return dummy handles; K&R
    zero stubs otherwise).
  - `wb_main.c` — `main()` → `OpusOriginalWinMain`; SIGSEGV/TRAP backtrace
    handler (the debug-loop tool).
- `src/port/macos/driver/` — `word_driver.{h,c}` JSON-over-Unix-socket
  control channel + `bmp_write.h`. Shared by the stub app and WORD1.
- `harness/` — Python look-and-feel harness (driver client, golden diff,
  scenarios, `drive.py` REPL). `stub_smoke` passes; `word_smoke` staged.
- `src/port/macos/link_symbol_inventory.md` — categorization of the link
  symbols (produced during integration).

## Hard-won gotchas (READ before touching these)

1. **`-fms-extensions` is mandatory** to compile the engine: `struct PAP`
   uses an MSVC anonymous-struct member. It took the clean-compile count
   from 90 → 147.
2. **Win64's 32-bit-handle invariant is load-bearing.** The engine passes
   USER/GDI handles through K&R implicit-`int` declarations, which truncate
   64-bit pointers on LP64. Apple Silicon can't map memory below 4GB
   (fixed page-zero; `-pagezero_size` → SIGKILL), so the backend hands out
   small **registry handles** (`0x0001xxx0`) at every API boundary and
   decodes them on entry (`wb_lowmem.c`; the `*FromHandle` validators
   decode, all handle returns + wndproc hwnd args encode via `WBH()`).
3. **Any Win32 function that returns a handle MUST be prototyped** in
   `windows.h` — an implicit declaration truncates the return to 32 bits.
   This was the single most common startup-crash cause.
4. **The legacy host tools (mkcmd/bitapp) have fixed-size path buffers;**
   long absolute paths overflow them → SIGTRAP. `genresources.sh` keeps
   all tool args relative.
5. **ld64 layering:** `WORD1` force-loads BOTH `opus_engine` and
   `word_backend` so strong backend symbols always beat the weak stub
   layer. Stubs live in libraries, never in the executable's direct
   sources. If a `[stub] Foo` logs when a real `Foo` exists, this is why.
6. `OemToAnsi`/`AnsiToOem` must be overlap-safe (Word normalizes paths in
   place). Stub handle-creators must return **dereferenceable** dummy
   handles (zeroed memory → magic-check rejects cleanly, no fault).
7. `opus_modern_formats.cpp` (DOCX/PDF export) is **excluded** on macOS —
   needs Windows OPC COM (`msopc.h`). Its entry points are stubbed.
8. **`LONG` is 32-bit (`typedef int`), never `long`.** Windows is LLP64;
   the engine casts its 16-byte `struct RC`/`struct PT` to `RECT*`/`POINT*`
   constantly, so an 8-byte LONG makes every such API call a 16-byte stack
   buffer overflow. This masqueraded as an "infinite repaint loop" (the
   overflow clobbered a paint-loop counter). Pointer-sized things use
   `LONG_PTR`/`LPARAM`, which stay 64-bit.

## SOLVED (2026-08-11): the status-line "repaint loop" + eidSessionComplex

Both symptoms had one root cause each; both are gotcha-class:

1. **`LONG` must be 32-bit (gotcha #8).** The shim had `typedef long LONG`
   (8 bytes on LP64). The engine casts `struct RC` (4 × int, 16 bytes) to
   `LPRECT` everywhere (`GetClientRect((LPRECT)prc)` in
   `SetRectIsi3`, and dozens more RC↔RECT / PT↔POINT casts). With 8-byte
   LONG fields, RECT was 32 bytes, so every such call **wrote 16 bytes past
   the stack struct** — in `StatLineWndProc`'s WM_PAINT it clobbered the
   loop variable `isi`, making the bounded 26-iteration paint loop spin
   forever. It was never a paint-validation bug; UpdateWindow/BeginPaint
   semantics were fine. Fix: `typedef int LONG` (matches real Windows
   LLP64, which the x64 fork was built for). One knock-on: `LWholeFromNum`
   is declared `extern long` in engine .c files — its ourmath.h decl and
   mathapi.c def now say `long` explicitly.
2. **`eidSessionComplex` was FCreateMw failing on the system menu.**
   `FCreateMw` (open.c:502) converts the SC_TASKLIST ("Switch To...") item
   to "&Next Window" via `ChangeMenu(..., MF_CHANGE)`; the backend's
   default system menu didn't have that item, so the conversion failed →
   `FailExit` → "Cannot open window; too many open". Fix: `GetSystemMenu`
   is now truly **per-window** (`WBWindow.sysmenu`) and builds the exact
   Win3.x shape FCreateMw's 1987 "major assumptions" comment expects:
   Restore/Move/Size/Minimize/Maximize/sep/Close/sep/Switch To (SC_TASKLIST).

## Decision: Wine as a reference (2026-08-11)

**Use Wine (`dlls/user32`, `dlls/gdi32`, `dlls/kernel32`) as a
DOCUMENTATION / semantics reference only — never copy code.**

- Rationale: Wine is the authoritative source for exact Win32 API
  contracts (return values, error codes, flag interactions, paint/validate
  ordering, DIB parsing, clipboard/menu semantics) — precisely the "what
  does this return in edge case X" questions that block startup.
- Constraint: Wine is **LGPL-2.1+**. This is a non-commercial portfolio
  project; copying implementation bodies would impose LGPL obligations and
  is out of scope. Reading Wine to understand correct behavior and writing
  our own small SDL2-tuned implementation is clean; pasting is not.
- Practice: keep the hand-rolled backend (small, tuned to the ~30 functions
  Word actually exercises); pull up the specific Wine function only when a
  stub's wrong behavior blocks progress. Do not attempt a Wine-based
  rewrite — its server/X11/NT layering doesn't lift out.
