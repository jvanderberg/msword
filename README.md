# Microsoft Word for Windows 1.1a - Native Ports

This project is a fully working native Windows x64 port of Microsoft Word for
Windows 1.1a, whose historical codename was **Opus**. It builds the original
Word source and resources together with modern replacements for the 16-bit
assembly, segmented-memory, and Win16 platform boundaries.

The result is the original Word application and user experience running as a
64-bit Windows executable, with an experimental native Apple Silicon macOS port
in active development. This is not an emulator or a reimplementation using a
modern editor control.

## Windows requirements

- 64-bit Windows
- Visual Studio 2022 with **Desktop development with C++**
- A Windows 10 or Windows 11 SDK installed through Visual Studio
- CMake 3.25 or newer
- PowerShell

## Build and run on Windows

Clone the repository, configure the included CMake preset, and build it from a
PowerShell prompt:

```powershell
git clone https://github.com/jmarshall23/msword.git
Set-Location msword\src

cmake --preset x64-debug
cmake --build --preset x64-debug

& ..\bin\WORD1.exe
```

For an optimized build, use the release preset instead:

```powershell
cmake --preset x64-release
cmake --build --preset x64-release
& ..\bin\WORD1.exe
```

The presets use the Visual Studio 2022 x64 generator. After configuration, the
generated solution can also be opened directly from
`out\MicrosoftWordX64Port.sln`; use `WORD1` as the startup project.

## Build the macOS app

The experimental macOS port targets Apple Silicon and macOS 13 or newer. It
requires CMake 3.25+, the Xcode command-line tools, `curl`, and `dylibbundler`
(`brew install dylibbundler`). From the repository root, generate the original
Word resources, build the pinned macOS-compatible SDL dependencies, and create
the release archive:

```sh
./src/port/macos/genresources.sh
bash src/port/macos/package/build_dependencies.sh build/macos-deps
cmake -S src/port/macos -B build/macos \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$PWD/build/macos-deps"
cmake --build build/macos --target package_macos --parallel 3
```

This produces `dist/Microsoft Word 1.1a.app`, plus
`dist/WORD1-macos-arm64.zip` and its SHA-256 checksum. The ZIP contains the app,
a README, dependency licenses, and these six authentic source-era files under
`Demo Documents/`:

- `README.DOC`, an original Word project document
- `TECHREF.DOC`, a 92-page abridged WordBASIC technical reference containing
  its original embedded Windows metafile
- `CRMANUAL.DOC`, the July 1989 Opus Code Review Manual
- `FLDTYPES.DOC` and `SRCHTEST.DOC`, PC Word 3/DOS documents imported as
  editable text
- `MATHDEMO.DOC`, a pre-release Opus document imported with 11 live equation
  fields

The ZIP also carries the original five-file compatibility corpus under
`Vintage Document Corpus/`. Its older documents now open through bounded
importers, although their obsolete typography tables are not reproduced
exactly. TECHREF's unchanged embedded Microsoft wordmark is visible through
Edit > Header/Footer; the ZIP no longer substitutes a derived image sample.
All documents deliberately remain beside the app; none is copied into the
`.app` bundle. Run the packaged app with:

```sh
open "dist/Microsoft Word 1.1a.app"
```

Headed builds present Word's command hierarchy through the native AppKit menu
bar, including normal Command-key equivalents and the original Word About
dialog. The classic in-window menu is retained only for deterministic headless
tests or when explicitly requested with `WB_CLASSIC_MENU=1`. On Retina
displays, text and screen graphics rasterize at native backing-pixel density
while Word's original logical layout and window dimensions remain unchanged.

The port currently supports normal typing and selection; Command-key editing
shortcuts; font, size, style, paragraph, tab, and character formatting; wheel,
trackpad, scrollbar, and live-resize interaction; Open, Save, and Finder
document drops; Search, Repeat Search, Replace All, and confirmed replacement;
the installed macOS font-family catalog with native bold and italic faces;
Markdown Open, Save As, and subsequent Save with basic heading,
emphasis, list, link, quote, and code formatting; the live status line; native
macOS spelling suggestions; image copy/paste through the system clipboard;
Insert File through the native picker with exact undo; native Page Setup and
Print panels; PDF output; scaled Print Preview; and offline Help Index and
Keyboard panels. Some
historical formats and services remain incomplete; see
`src/port/macos/PORT_STATUS.md` for current compatibility details.

## Test

Run the complete Debug test suite from the repository root:

```powershell
ctest --test-dir .\out -C Debug --output-on-failure
```

Or, when your current directory is `src`:

```powershell
ctest --test-dir ..\out -C Debug --output-on-failure
```

For a release build, replace `Debug` with `Release`. The suite covers the
ported x64 runtime, original Word data structures and command tables, process
startup, and automated UI workflows including typing, selection, formatting,
dialogs, and saving.

On macOS, build the driver-enabled application as above, then run the Word
harness from the repository root:

```sh
python3 harness/run_tests.py --binary build/macos/WORD1 --only word
```

Useful focused checks include the native headed menu and all packaged demo
documents. The demo check opens every manifest entry in a fresh Word process,
requires visible document content, and checks the authentic documents' expected
page and text profiles. A separate headed check opens TECHREF's Footer through
the native macOS menu and verifies that its unchanged embedded WMF wordmark and
trademark text both render, including after closing and reopening the pane:

```sh
python3 harness/run_tests.py --binary build/macos/WORD1 \
  --only word_packaged_demo_documents
python3 harness/run_tests.py --binary build/macos/WORD1 \
  --only word_techref_footer_picture --headed
python3 harness/run_tests.py --binary build/macos/WORD1 \
  --only word_native_macos_menu --headed
python3 harness/run_tests.py --binary build/macos/WORD1 \
  --only word_printing --headed
python3 harness/run_tests.py --binary build/macos/WORD1 \
  --only word_insert_file --headed
```

The lower-level backend and document codec checks can be run directly:

```sh
cmake --build build/macos \
  --target word_backend_selftest opus_doc_codec_test opus_markdown_test --parallel 3
./build/macos/word_backend_selftest
./build/macos/opus_doc_codec_test
./build/macos/opus_markdown_test
```

## Project layout

| Path | Purpose |
| --- | --- |
| `src/Opus/` | Original Microsoft Word/Opus application source and resources |
| `src/OpusEtAl/` | Original supporting tools, libraries, and build inputs |
| `src/OpusProg/` | Historical program documentation |
| `src/port/original/` | x64 compatibility layer, translated routines, and tests |
| `src/port/macos/` | Native macOS Win32 shim, SDL/AppKit backend, and packaging |
| `src/port/tools/` | Native replacements for historical build-time tools |
| `src/cmake/` | Resource and source-generation helpers |
| `harness/` | Deterministic macOS UI scenarios, driver, and screenshot goldens |
| `out/` | CMake cache and generated Visual Studio solution |
| `build/` | Intermediate tools, tests, probes, PDBs, and diagnostics |
| `bin/` | Final executable and runtime files |

`out`, `build`, and `bin` are generated locally during configuration and
compilation.

## How the port works

The original C and resource files remain the authoritative implementation.
The ports add only the platform work needed to build and run that code safely
on current 64-bit systems:

- 16-bit x86 assembly entry points are translated to fixed-width C or C++.
- Segmented and double-indirect memory handles are mapped to an x64-safe native
  runtime.
- Win16-specific startup, messaging, graphics, file, and resource behavior is
  adapted to current Win32 APIs on Windows and to the SDL/AppKit-backed Win32
  shim on macOS.
- Original command, dialog, cursor, bitmap, and other generated assets are
  rebuilt by native host tools as part of the CMake graph.
- Unit, runtime, smoke, and UI tests guard compatibility with the original
  algorithms and application behavior.

CMake inventories the legacy assembly tree but does not compile those modules
into native targets. This keeps the historical implementation available as a
reference while ensuring shipped code is native to AMD64 Windows or arm64
macOS.

## Useful targets

| Target | Description |
| --- | --- |
| `WORD1` | The native x64 Microsoft Word executable |
| `opus_original_engine` | Original Word application engine compiled for x64 |
| `opus_x64_runtime` | Native runtime and translated assembly behavior |
| `opus_word1_ui_test` | Automated end-to-end UI test driver |
| `legacy_sources` | IDE-visible reference collection of the original assembly |

The standalone macOS build also provides `WORD1`, `word_backend_selftest`,
`opus_doc_codec_test`, and `package_macos`; the latter creates the signed app,
ZIP, and checksum described above.

Build a specific target with:

```powershell
cmake --build --preset x64-debug --target WORD1
```

## Contributing

Changes should preserve the original Word behavior while keeping all native
interfaces pointer-width safe. Prefer source-equivalent translations of
historical routines, isolate unavoidable Windows API adaptation at the port
boundary, and add focused tests for newly translated behavior.

## Copyright

The historical source files retain their original Microsoft and third-party
copyright notices. This repository does not currently include a top-level
license file; review the applicable rights before redistributing the source or
binaries.
