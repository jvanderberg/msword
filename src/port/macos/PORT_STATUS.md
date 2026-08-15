# Word for Windows 1.1a → native macOS port — status

_Checkpoint: 2026-08-15. The port has been folded onto `origin/main` in
worktree `serious-dog`; continuation branch `macos-port-continuation`._

Native macOS port of Microsoft Word 1.1a ("Opus"), built from the
jmarshall23/msword x64 source by re-implementing the Win32 platform layer
against SDL2. The engine (original C) is authoritative and unchanged in
spirit; all adaptation lives at the port boundary.

## TL;DR of where we are

- **Font and Print Preview checkpoint:** the font-family controls enumerate
  compatible families installed on macOS through AppKit and resolve each
  family/style to its native CoreText font file, while preserving Word's
  classic aliases and synthetic-style fallback. Print Preview now shapes a
  styled run once before mapping it to Word's anisotropic preview width, which
  removes the former per-character spacing artifacts. Markdown imports set
  paragraph alignment explicitly, and closing the native Preview window now
  dismisses Preview without quitting Word.

- **Native print checkpoint:** Word's original formatter now renders stable
  paper-sized printer surfaces through its `STARTDOC`/`NEXTBAND`/`ENDDOC`
  lifecycle, with AppKit providing the native Print and Page Setup panels.
  Deterministic PDF output is covered by a focused harness scenario. Print
  Preview implements the anisotropic GDI mapping that the original preview
  engine requires. A 64-bit table-callback truncation shared by printing and
  preview was fixed and authentic table-bearing README.DOC now previews
  without crashing. The same checkpoint adds native image clipboard exchange
  and a working Insert File picker/import/undo workflow.

- **Current release-candidate checkpoint:** the expanded 37-scenario Word
  matrix completes from a clean optimized build without crashes or behavioral
  exceptions. Thirty-four legacy screenshot assertions still differ only in
  known, intentionally changed native toolbar/chrome pixels and need refreshed
  goldens. Focused fresh-process semantic tests pass for every packaged demo,
  both legacy importers, and TECHREF's headed AppKit Header/Footer workflow.
  The toolbar parents now
  reserve the native controls' full height; an independent pixel-boundary test
  prevents clipped screenshots from being accepted as baselines. Repeated
  ruler tabs no longer corrupt memory, and their packed Win16 records survive
  optimized Save/Open round trips. Classic popup snapshots restore opaquely
  from the pre-initialization framebuffer, eliminating popup-shaped paint
  traces. Open captions resolve staging aliases back to the real host path.
  Additional fresh-process coverage exercises the authentic PC Word 3/DOS and
  pre-release Opus corpus importers. The r10 release ZIP adds bounded Markdown
  Open/Save, offline Index/Keyboard help, and throttled exact-final-frame live
  resize. The r11 follow-up prevents covered documents from painting through
  a newly opened file, corrects styled-run spacing in README.DOC, flattens
  inactive footer fields, fills ruler markers, and registers `.md` and
  `.markdown` as editable macOS document types. It is signed, dependency-
  audited, and pins SHA-256
  `2d85be3b15c66fb652d9d811cef3f793a5e1c8ad6ea7e9660f6cf70671502836`.

- **Main integration checkpoint:** merge commit `1669c98` combines the macOS
  port and macOS release-artifact CI on top of `origin/main`. The follow-up
  fixes the native MUD copy width and Win16 separator signedness in the long
  menu rebuild, restores the complete Insert menu, permits bounded `.BMP`
  staging, and updates picture harness targets to the actual long-menu rows.
  Picture insertion/persistence, scaling/cropping persistence, malformed
  picture rejection, formatted fresh-open comparison, backend/codec/path
  selftests, 190/190 engine compilation, and both width audits pass. The
  authentic README remains SHA-256
  `7ad64da7b6dd365dcecf34941fd316cb4d239173c795a80dc133d0b39f2d649e`.
  Two serial full-harness attempts each passed 19/20 scenarios and exposed a
  `word_typography_metrics` synchronization defect (one golden delta, then a
  missed italic toggle). Driver input acknowledgements confirmed enqueueing,
  not completion, while the old two-second `wait_idle` cap incorrectly
  replied success even when Word had not settled. The harness now places idle
  barriers after formatting transitions, backend timeouts fail truthfully
  with a ten-second diagnostic cap, and the typography pixel oracle requests
  a focused full repaint after incremental layout. The corrected golden was
  deliberately reviewed and refreshed; 12/12 serial fresh-process focused
  typography runs pass. The subsequent full run kept typography green but
  truthfully exposed a separate Save As modal-idle deadlock: the nested common
  dialog cannot run Word's outer `FIdle` while it awaits a path. The backend
  now bypasses only that unreachable document semantic gate while a common
  dialog is active, retaining queue/paint settling. The focused fresh-process
  Save/Open round-trip and the complete 22-scenario / 32-checkpoint Word
  harness pass on the continuation branch. The menu scenario now treats the
  insertion caret's documented 2x14 blink-phase delta consistently for both
  open and closed menu captures; this removed a 28-pixel harness-only flake.

- **Engine: 190/190 translation units compile** under clang on macOS, plus
  the 19-file `opus_x64_runtime` layer. `libopus_engine.a` builds.
- **`WORD1` links** (native arm64) against the SDL2 backend + weak stub
  layer.
- **Formal `.app` packaging is available:** the `package_macos` target creates
  an ad-hoc-signed, self-contained Apple Silicon app with a macOS 13 minimum,
  generated icon, native SDL2/SDL2_ttf libraries, and no Homebrew runtime
  references. It
  also creates a checksummed ZIP whose sibling `Demo Documents/` directory
  contains six verified authentic source-era documents. A separate `Vintage
  Document Corpus/` directory preserves the original five-file corpus
  unchanged. Its PC Word 3/DOS documents import as editable text, and the
  pre-release Opus math demo imports with 11 live equation fields; obsolete
  typography tables are not yet reproduced exactly. TECHREF's own unchanged
  header WMF replaces the former derived viewing sample. No document is stored
  in the app.
  CI builds pinned SDL sources and publishes the ZIP and checksum. The packaged
  executable completes smoke and Save/Open scenario behavior, but native SDL2
  rasterizes 1,822 static chrome/text pixels differently from the existing
  sdl2-compat goldens; a dedicated native-SDL visual baseline remains follow-up
  work rather than silently blessing renderer-specific changes.
- **Native-density Retina rendering is implemented:** headed windows opt into
  SDL high-DPI backing surfaces. Word, input, layout metrics, screenshots, and
  the headless oracle remain in logical coordinates, while screen GDI
  primitives and SDL_ttf glyphs rasterize directly into the physical backing
  pixels. This replaces the first presentation-only prototype, which merely
  enlarged the 1x raster and left text fuzzy. A headed probe measures a
  1024x768 logical window with a 2048x1536 render/backing surface. The backend
  selftest asserts unchanged logical font metrics, native subpixel detail (not
  uniform duplicated 2x2 cells), fallback scaling, and caret geometry. The
  complete 33-scenario 1x oracle passes; focused forced-2x
  menu, selection/caret, scrolling, document, and MDI runs complete with only
  the expected renderer-pixel differences. Set `WB_PRESENT_TRACE=1` to log the
  live backing scale.
- **Native interaction gaps in the ribbon, resize, and scrolling are fixed:**
  font and point-size combo popups now use the top-level window as their owner,
  keeping their listboxes above the later-created document pane; the focused
  harness selects Courier and applies 14 pt through the real mouse path.
  Interactive `SDL_WINDOWEVENT_RESIZED` notifications are handled from an SDL
  event watch during Cocoa's modal edge-drag loop. Expensive Retina framebuffer
  recreation and full Word relayout/paint are capped at 30 Hz, superseded
  one-pixel events are discarded, and the exact newest size is always painted
  on release. Wheel and trackpad deltas (including natural-scroll
  direction and fractional accumulation) route through Word's custom vertical
  `OpusRSB` contract at three lines per notch. macOS thumb drags emit and handle
  `SB_THUMBTRACK`; the integration scenario captures the document while the
  button is still held and proves the viewport has already moved.
- **macOS application shortcuts and classic menu mnemonics are wired:** SDL's
  left/right Command modifiers feed Word's original Ctrl-based accelerator
  table, so Command-Z/A/C/X/V and the rest of the engine's assigned shortcuts
  retain their normal command legality and undo behavior. Physical Control
  remains compatible, including when both modifiers overlap. Option/Alt plus
  a top-level `&` mnemonic opens that menu, and the next mnemonic selects its
  popup command. Backend and engine-level regressions cover physical
  Command-Z, real undo, Command-A/V, Option-E, and Edit's `&Copy` command.
- **Headed macOS builds use the native application menu bar:** Word's original
  `HMENU` remains the command/state authority, while an AppKit bridge mirrors
  its hierarchy, enabled/check state, and Command-key equivalents into the
  system menu bar and dispatches the same `WM_COMMAND` messages. The embedded
  Win16 menu remains available for headless regression tests and through the
  explicit `WB_CLASSIC_MENU=1` compatibility switch. The application-menu
  About item now invokes Word's original About command instead of AppKit's
  generic panel. Its complete archived dialog shows product/version/copyright,
  conventional and expanded memory, math co-processor, and disk-space rows;
  corrected 64-bit CAB handle offsets restore every string, and native macOS
  VM statistics supply the live free-memory value.
- **The complete original ruler-formatting band is restored:** the x64 template
  had moved its Style selector, alignment, spacing, indentation, tab, and ruler
  mode controls to x=4096 on the assumption that an optional Word 95 toolbar
  would mirror them. Production macOS deliberately keeps that overlay off, so
  the controls were invisible and the ruler was compressed. The original
  Win3 positions are active again, with native-sized parent rows and the ruler
  scale immediately below. A non-golden geometry regression requires the
  complete lower bevel and padding of both toolbar rows; focused visual
  regressions lock the two-level chrome and expanded About dialog.
- **Format Character and Format Tabs are operational and regression-tested:**
  the reconstructed Character dialog now opens with sane Times Roman 10-point
  defaults, presents editable font/size controls and grouped style choices,
  and applies real engine formatting to typed and selected text. The Tabs
  dialog no longer dereferences a missing Win16 ruler or uses placeholder SDM
  data; Set, Clear, Clear All, alignment, leader, OK, and Cancel flow through
  Word's original tab engine. An empty editable Tab Position list cannot open
  a zero-row captured popup, repeated ruler insertion preserves its move count,
  and explicit 16-bit packing keeps tab positions/descriptors intact in
  optimized Save/Open round trips. Focus returns to the document after either
  modal dialog.
- **Search and Replace are operational:** reconstructed native dialogs retain
  Word's original search engine, Whole Word, case matching, direction, Repeat
  Search, Replace All, and per-match Yes/No confirmation workflow. Corrected
  shared control IDs keep Search and Replace CAB fields distinct. Native edit
  controls now take focus and place the insertion point on mouse clicks, modal
  Tab/Shift-Tab navigation traverses enabled fields, and a focused scenario
  verifies both replacement modes plus undo for Replace All.
- **Popup teardown repaints exposed content:** hiding or destroying child and
  popup windows invalidates the newly exposed area, combo lists repaint their
  owner on close, and classic menus restore an opaque pre-initialization
  framebuffer snapshot while Word's outer update loop is suspended. Editable
  combos accept keyboard
  input and radio groups now honor Win16 `WS_GROUP` boundaries.
- **Spelling uses the native macOS service:** `NSSpellChecker` supplies word
  detection, suggestions, learned words, and ignored words to Word's original
  Spelling dialog and Change/Ignore/Add/Undo workflow. The focused scenario
  corrects `teh` to `the` and verifies Command-Z restores it. Thesaurus stays
  disabled: macOS exposes definitions but no public synonym-replacement API,
  and the historical thesaurus DLL/data engine is absent, so the port does not
  pretend that definitions are equivalent to Word's thesaurus operation.
- **The bottom status line now paints and tracks its live fields:** Clang
  treated Word's 3/4-bit field identifiers as signed, turning numeric and
  indexed status items into negative switch values. The metadata is now
  explicitly unsigned; Section, At, Line, Column, and toggle fields render,
  and Column follows caret movement. The macOS fallback retains already-known
  section/column values when printer-dependent pagination is unavailable, and
  the driver waits for the lower-priority status update before screenshots.
- **Headed windows accept Finder `.doc` drops:** SDL file-drop payloads are
  canonicalized and validated, modal/unsupported/oversized drops are rejected,
  and valid documents enter Word's ordinary `DocOpenStDof` path with normal
  activation, focus, MRU, and Open auto-macro behavior.
- **File Open remembers its last successful directory:** visiting a valid
  directory survives Cancel, a successful absolute Open updates the location,
  and a failed navigation does not displace it. Save As keeps independent
  history. A focused regression covers navigation, cancellation, invalid
  paths, absolute opens, and subsequent basename-only opens.
- **Markdown Open and Save are integrated with the real file dialogs:** `.md`
  and `.markdown` import headings, emphasis, lists, quotes, links, and code as
  editable Word text and formatting. Save As exports through Word's RTF path,
  retargets the live title/alias, and subsequent ordinary Saves continue to
  update Markdown without modifying the original source. Fresh-process headed
  and headless tests cover import, Save As, Save, independent reopen, title,
  formatting, source preservation, and temporary-file cleanup.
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
- **Font-family and vertical metrics now match the requested layout.** The
  macOS mapper resolves `Tms Rmn`/Times/Roman to Times New Roman,
  Arial/Helv/Swiss to Arial, and Courier/fixed faces to Courier New, including
  native regular/bold/italic/bold-italic files where available. Its cache key
  includes family as well as size/style, so an earlier Arial request cannot
  poison a same-sized Times request. Descender clipping came from reporting
  rounded ascent plus descent when that sum was one pixel shorter than both
  `TTF_FontHeight()` and the rendered surface. `GetTextMetrics` now describes
  the full raster while preserving `tmHeight == tmAscent + tmDescent`.
  `word_typography_metrics` passes unblessed and covers font-pair strings,
  10-point plain/bold/italic, 12/14-point growth, line/caret height, and
  `Hxn` versus `gypqj` descender ink. It scopes `WB_PRINTER_DEVICE=1` to its
  own child process for authentic Grow Font behavior. Word still supplies
  per-character `dx` advances, so whole-run SDL_ttf kerning must not be
  substituted independently of engine layout/caret geometry.
  After deliberate review/reblessing of the corrected Times pixels, a fresh
  unblessed full harness run passes 22 Word scenarios and 32 screenshot
  checkpoints.
- **Real headed selection is working in the current tree.** Physical
  Shift+Arrow modifier ordering, SDL focus loss/gain, mouse drag replay,
  visible DSTINVERT highlighting, selection replacement, and proportional
  caret/text geometry now have regressions. The crucial headed-only fix was
  preserving pixel alpha during raster operations: inverting alpha made the
  selection correct in framebuffer captures but transparent in the SDL
  window.
- **Save As, Save, and Open round-trip through a fresh WORD1 process.** The
  flat-host FIB is 768 bytes while Word's cache pages remain 512 bytes, so
  FIB I/O now advances through the file scanner instead of blitting across
  independently allocated pages. Save As flushes rather than closing the
  live document FCB, quick-save is disabled pending a wire-format-safe port,
  and file-dialog accept/cancel restores the exact document-pane focus.
  A repeated-save crash/hot loop at the third 512-byte cache page is fixed:
  the `OpenFile` shim now honors `OF_REOPEN`'s saved `OFSTRUCT` path, the
  engine receives a short DOS `C:\W95TEMP\` rather than host `TMPDIR`, and
  deleted temporary names are never immediately reused. Two independent
  20-cycle fresh-process soaks persisted 624 characters with stable sub-one-
  second cycle times and crossed the former deterministic cycle-11 failure.
  A same-process regression now performs Save As followed by 24 ordinary
  Saves, persists 2,009 characters across four serialized 512-byte
  boundaries, and verifies the result by reopening it in a fresh process.
  `harness/tools/word_mixed_session.py` additionally keeps one process alive
  across typing/caret navigation, keyboard and mouse selection, menu focus,
  ordinary Saves, and periodic same-process Opens. A 20-cycle run persisted
  730 expected characters in 3,425 bytes through four Opens. Mixed-operation
  latency was 617.6 ms median / 1,033.5 ms p95; full Save was the dominant
  accumulating cost at 694.7 ms median and 1,000.0 ms maximum, while the final
  Open reached 1,564.7 ms. The run had no crash, hang, lost input state, or
  runtime stub/error. Quick-save remains disabled until its wire format is
  audited. The tool now derives its four-character mouse-drag endpoint from
  Word's current caret geometry because the corrected Times mapping moved the
  old Arial-specific fixed pixel boundary.
  The mixed trace now splits menu click/readiness, dispatch, dialog input, and
  final settle. A five-cycle `WB_STALL_TRACE=1` profile measured 432--618 ms
  Saves with only about 22 ms median menu click, 105 ms menu readiness, and
  35 ms dispatch; the post-command settle dominated at 312 ms median. Open
  took 982 ms, of which 790 ms was final document installation/formatting
  settle and only 4 ms was path/Return input. Backend idle ages independently
  matched these final waits. This rules out dialog dispatch and the 60 ms
  settle floor as the primary bottleneck; persistence work and subsequent
  document formatting/repaint are the measured targets.
  Optional `WORD_PERF_TRACE=1` engine timing and `WB_STALL_TRACE=1` transition
  timing refine that result. In a bounded two-cycle run, each full Save used
  only 7 ms inside the engine (3--4 ms serialization/flush), while repaint
  remained dirty for 192--225 ms before the final 65 ms quiet window. Open
  used 8 ms in `DocOpenStDof`, then remained dirty until 635 ms and semantically
  unsettled until 695 ms before replying at 766 ms. Queues drained immediately.
  This localizes the real costs to asynchronous repaint and, for Open,
  selection/ribbon completion; disk I/O and the quiet-window floor are not the
  primary bottlenecks.
  The ordinary-Save repaint is now fixed at its USER boundary. Word restores
  the MDI document caption after every Save, even when the caption text is
  unchanged; `SetWindowTextA` used to invalidate the whole child in that case,
  which recursively dirtied the icon bar, ruler, scrollbars, and document.
  Treating an identical caption as the Win32 no-op it is removed that repaint:
  three isolated post-fix runs measured 82--110 ms final Save settle versus
  258--298 ms before, with zero dirty-window phase and 6--9 ms engine Saves.
  The backend selftest locks the unchanged-title/no-invalidation behavior;
  the standard smoke and fresh-process file round-trip scenarios also pass.
  Semantic-state tracing shows the final Open ordering is genuine: repaint
  became clean at 509 ms, selection visibility completed at 517 ms, and its
  ribbon update completed at 541 ms. A two-Open run measured 869 and 1,022 ms
  settles; the slower repaint stayed dirty for 840 ms and semantic idle
  completed at 938 ms. The mixed-session regression now bounds this explicitly
  with `--max-open-settle-ms` (1,500 ms default) and passed at 1,022.1 ms
  maximum. Forcing `fHidden`/`fUpdateRibbon` clear would skip real `FIdle`
  work; the next safe target is excessive Open invalidation/repaint scope.
  Further timing rules out document formatting itself: old and new document-
  pane `UpdateWindowWw` paints were only 1 ms each while the global dirty state
  lasted 664 ms. Existing window tracing shows the application/chrome/MDI
  hierarchy repainting, and opening an already-open document intentionally
  creates another MDI window, so repeated Opens increase the repaint set. No
  engine invalidation was removed because that would alter historical multi-
  window behavior. The remaining safe optimization boundary is backend
  occlusion-aware paint/dirty handling for covered MDI children, guarded by
  overlapping-window activation and pixel regressions.
  The backend now defers dirty paints only when a later visible sibling family
  fully contains the update rectangle. It retains the dirty region for normal
  repaint on exposure/raise; partial overlaps are never suppressed. Pixel and
  hit-test selftests cover covered, raised, and partially covered siblings.
  The prior two-Open 1,022 ms maximum falls to 662.7 ms (about 35%), while file
  round-trip, document rendering, menus, selection/caret, and backend tests
  pass.
  Multi-document activation/exposure is now covered end to end by
  `word_mdi_exposure`: three named MDI documents are exercised while fully
  covered, cycled with Ctrl+F6, tiled with Window > Arrange All, closed from
  the middle/top of the stack, edited and selected in the survivor, then
  recreated as three clean open documents for audited process teardown.
  This found that the backend's bottom-to-top list was exposed through
  `GW_HWNDNEXT`/`GW_HWNDPREV`/`GW_HWNDFIRST`/`GW_HWNDLAST` in the opposite
  USER z-order direction, so Word's Arrange All stopped after the active
  document. Traversal now follows USER order and backend selftests lock the
  raised-sibling behavior. Destroying a tiled MDI child also left its pixels
  in the software framebuffer; `DestroyWindow` now clears only the vanished
  rectangle to its parent's background and invalidates exact intersections,
  preserving the unaffected survivors. Normal regression and clean
  three-document quit pass; strict-ASan validation is temporarily blocked by
  the separately owned FCB filename-width overflow in Save As.
  A separate `WB_TRACE=1` audit found no repeated text/show state changes in
  keyboard/menu traversal, but startup issued the same ruler
  `MoveWindow(24,2,987,20,TRUE)` twice. Identical geometry now keeps requested
  repaint semantics while skipping redundant move/size callbacks and cached-DC
  rebasing. Selftests cover no-op and changed geometry/visibility behavior;
  keyboard, menus, smoke, and file round-trip pass.
  The opt-in Win95 toolbar resource golden is now isolated from the shell's
  intentional delayed Page View transition. The shell schedules Page View
  750 ms after startup; depending on total startup time, the resource-only
  scenario captured either galley view or a centered page (18,518 changed
  pixels across the document, while the toolbar bitmap itself was healthy).
  `WB_WIN95_STARTUP_PAGE_VIEW=0` is honored only as an explicit macOS test
  opt-out, and only this resource scenario sets it. Production Win95 chrome
  retains delayed Page View. Twenty serial fresh processes matched the
  existing golden pixel-exactly; no golden was reblessed.
  The driver idle barrier now waits on Word's own `selCur.fHidden` completion
  state: Open leaves the selection hidden until the new document is installed
  and `FIdle` calls `TurnOnSelCur`. This closes the transient post-Open state
  race without an Open-specific sleep. Driver state exposes `docCpMac`, and
  the fresh-process round-trip asserts the loaded extent immediately after
  the single idle barrier.
- **Responsiveness and failure safety improved.** Presentation is throttled
  to a 16 ms display cadence and caret frames are emitted only on blink-phase
  changes. Empty active-loop `PeekMessage` polls now use the backend's bounded
  5 ms pump wait: a headed idle process dropped from 98.8--99.7% CPU to
  0.2--0.4%, while the full input/selection harness and save stress tests
  remain green. `harness/tools/word_idle_cpu.py` makes the idle ceiling and a
  post-sample responsiveness ping repeatable;
  `harness/tools/word_input_latency.py` sustains edit/settle batches and
  validates collapsed-caret progress. The post-typography 60-batch checkpoint
  measured 131.6 ms median / 163.0 ms p95 (373.3 ms maximum), while a five-
  second idle sample used 0.2% CPU. Help > Index and Help > Keyboard now open
  useful offline in-process panels; the remaining unavailable WinHelp commands
  fail harmlessly. Known-unported
  Outline/Thesaurus/Hyphenation entry points are disabled at the
  common command gate rather than entering partially ported code.
- **Host clipboard interoperability is live and crash-safe.** Headed Word
  imports external macOS pasteboard text as `CF_TEXT`, and Copy exports
  Word's delayed-rendered text through SDL to other macOS applications. The
  headed-only crash was an LP64 ABI bug in the original K&R renderer chain:
  `HDataWriteDocCps`/`HWriteText`/`HWritePict` implicitly returned `int`,
  truncating the rendered `HGLOBAL` before `SetClipboardData`. Their handle
  return types (and the link renderer's) are now explicit, while the backend
  bounds host export by `GlobalSize`. `harness/tools/word_host_clipboard.py`
  verifies both directions through the real `pbcopy`/`pbpaste` pasteboard and
  restores the user's prior clipboard afterward.
- **Document rendering is now exercised directly.** The
  `word_document_rendering` scenario checks proportional long-line wrapping,
  mixed plain/bold paragraph layout, 48 inserted lines of viewport scrolling,
  live caret/selection geometry, and nonblank document-pane pixels throughout
  the scroll. `harness/tools/word_formatted_roundtrip.py` goes further: it
  creates a three-paragraph plain/bold/plain document, uses the real Save As
  UI, restarts Word, uses the real Open UI, and requires identical document
  extent and pixel-identical pane rendering after reopen (currently 1,410 dark
  glyph pixels and zero changed pane pixels in both headless and headed runs).
  This verifies the port's synthetic-document edit/layout/save path; it is not
  yet a claim that historical Word 1.x documents paginate correctly, because
  the authentic fixed-width file-format gate remains closed during the audit
  below.
- **Experimental authentic rendering and repaint now have a bounded canary.**
  With its opt-in scoped to the test child only, `word_authentic_doc_canary`
  opens `src/OpusProg/README.DOC`, verifies its 29,708-CP document and title
  properties, checks visible ink and keyboard selection, pages down to later
  content, returns home, and probes responsiveness. The stale-title PageDown
  defect was a `ScrollDC` source/destination error: a short source band may be
  translated farther than its own height, but the backend wrongly clipped the
  destination to that source rectangle and skipped the copy. Source and clip
  rectangles are now independent; `GetUpdateRect(..., TRUE)` also honors its
  erase contract. Backend selftests cover both cases. The rendering golden was
  refreshed because its old final checkpoint encoded the same stale top line.
  The strict debug-ASan canary passed one focused run plus 12/12 serial
  fresh-process runs on 2026-08-12, without sanitizer, assertion, signal,
  stub, or startup-warning markers in the twelve logs. This clears the former
  sanitizer blocker. The orchestrator's consolidated backend/codec, normal
  canary, and full 17-scenario/27-checkpoint harness review also passes. The
  default authentic-open gate remains closed only because promoting a new
  historical format into normal UI Open requires explicit user approval.
- **Embedded BMP/DIB, PNG, JPEG, and TIFF pictures now pass an end-to-end round
  trip.** The real
  Insert Picture command presents its original SDM filename dialog, stages a
  host image under a Win16-safe DOS path, imports it through the original
  engine, and renders the embedded pixels. PNG, JPEG, and TIFF are decoded
  only at this macOS UI boundary with the system ImageIO/CoreGraphics frameworks and
  converted to deterministic 24-bpp BMP; the document still stores Word's
  original DIB representation. ImageIO dimensions are inspected before decode,
  with a 16,384-pixel per-axis and 64-megapixel ceiling, and allocation
  exceptions are contained at the C boundary. The macOS path recognizes Word's private
  `BuildMFRecordForDIB` metafile envelope and draws its DIB through the native
  `CreateDIBitmap`/`StretchBlt` backend; general WMF playback remains
  incomplete. The `word_picture_roundtrip` scenario repeatedly inserts a
  deterministic four-color BMP, a signed-height top-down BMP, PNG, JPEG,
  PackBits TIFF, and
  an uncompressed 32-bpp BGRX BMP;
  verifies their visible pixels; saves the document; restarts Word; opens it
  through the real File Open UI; and verifies the pixels again.
  `word_picture_invalid` covers truncated headers/bits, impossible offsets,
  oversized dimensions/palettes, malformed PNG/JPEG/TIFF, oversized
  PNG/JPEG/TIFF metadata, and direct WMF rejection. Both import and
  rendering validate dimensions, row-stride arithmetic, palette/header size,
  and available payload before decoding. Newly inserted TIFF becomes embedded
  DIB data; historical external-TIFF records are rejected on OPUS_X64 before
  the legacy decoder because its 12-byte IFD entries do not match widened
  native `DEN`. TIFF bytes hidden under a misleading extension are likewise
  rejected before that decoder. General WMF playback also remains
  unsupported: direct WMF Insert fails closed, and only Word's private validated
  `BuildMFRecordForDIB`/`META_STRETCHDIB` envelope is rendered.
  `word_picture_geometry_roundtrip` additionally uses the real picture handles
  to scale and crop two pictures, then requires exact visible bounds and color
  counts after Save and a fresh-process Open.
- **Current regression checkpoint:** backend selftest passes, including the
  SDL focus/modifier, headed-alpha, window traversal/lookup, icon, minimized
  state, live resize, combo popup stacking/selection, wheel routing, and
  ruler-edge cases. The complete Word harness run passes 22
  scenarios / 32 golden screenshot checkpoints plus inserted/reopened picture
  pixel assertions, including document wrapping,
  formatting and scrolling, keyboard and mouse
  selection, selection/caret geometry, Copy/Cut/Paste through Word's real
  clipboard path, file save/reopen, Help safety, and unsupported-command
  safety. Per-scenario runtime logs contain no exercised `[stub]`, `[stub2]`,
  or startup-warning lines.
  `word_caret_scroll_stress` adds a metric-only 52-line proportional-font
  stress: every line commits Word's original 32-CP alpha insertion reservation,
  then exact CP/x/y/dyp invariants cover repeated Home/End, single-character
  selection replacement, 12 Up/Down round trips after vertical scrolling,
  PageUp/PageDown within dynamically calibrated pane bounds, and Ctrl+End's
  protected three-CP terminal paragraph. It passes three fresh-process
  repetitions; existing selection/caret (5 checkpoints), document rendering
  (3), and typography metrics (1) also pass. No backend coordinate/cache drift
  was found, so no production geometry change was made.
- **Serialization checkpoint (2026-08-12):** `WriteFib` now emits the packed
  314-byte little-endian Win16 FIB and `FetchFib` decodes it before touching
  native struct offsets. Files from earlier macOS development builds retain
  a host-layout compatibility read path. A byte-level codec test fixes the
  historical offsets and the fresh-process Save/Open regression passes.
  Other tables written by the engine still need a width-by-width audit, and
  new host files retain the 768-byte reserved pre-text header. Default Open
  now admits one verified historical profile only: the repository Word 1.1a
  Win16 README signature (`fcMin=384`, FIB 33/back 25, product 0x20b0,
  locale 2, non-template/non-complex, and no footnote/macro/annotation,
  command, or CLX payload). Nearby historical variants remain fail-closed;
  `word_authentic_doc_guard` mutates the product signature and proves there is
  no plain-text fallback. The canary verifies cross-document raw text,
  CHPX/PAPX, repaint/scroll, keyboard and mouse selection, then Save As to a
  separate path, source SHA-256 preservation, and fresh default reopen.
  Four serial fresh-process runs pass in both normal and strict debug-ASan;
  retained strict logs contain no sanitizer, UBSan, signal, stub, or startup-
  warning marker. The source remains SHA-256
  `7ad64da7b6dd365dcecf34941fd316cb4d239173c795a80dc133d0b39f2d649e`.
- **Win16 width-audit checkpoint (2026-08-12):** recurring LP64 failures are
  now handled as classes instead of isolated crashes. Fixed-width
  little-endian decoders cover historical file structures, while live engine
  fixes remove host-`sizeof(int)` assumptions from paragraph, tab, table,
  section, picture, WKS/BIFF, and Multiplan byte records. Segmented-pointer
  arithmetic, handle returns, and signed byte sentinels have explicit x64-safe
  paths. The audit rule is: native heap structures may use native widths, but
  every PRL, historical stream, or foreign-file field must name its 8/16/32-bit
  wire width explicitly. The `CheckRgksp` native AOB array now uses exact byte
  allocation/clearing; its Win16 `sizeof(AOB)/2` idiom allocated and cleared
  twice the required storage after `HAllocateCw` widened to native ints.
  Backward Search's three full run-history shifts now use byte-counted,
  overlap-safe `bltb`: on macOS `CP` is 8 bytes, so the former
  `blt(..., sizeof(CP) * 127)` copied 4,064 bytes through a 1,024-byte stack
  array because `blt` interprets its count as native `int` elements. The
  translation unit asserts the macOS `CP` width, and
  `check_search_width.py` locks all three sites plus the overlap semantics.
  A follow-up native bulk-move audit now covers 67 selection, display, layout,
  resource, dialog, clipboard, DDE, field, file/open/save, format, style, and
  table paths. The first 21 paths had no
  further unsafe instance: raw `sizeof` clears are
  normalized by `sizeof(int)`, widened structures use `cwCA`/`cwSELS`/`cwDR`/
  `cwDRF`/`cwLR`/`cwLBS`, and insertion-selection history shifts by
  `cwSELS * (N - 1)`. The dialog pass found both generic PRB/CAB bridges
  advancing 16-bit `WORD *` arrays while passing `ciag` directly to
  native-int-counted `blt`; macOS therefore copied twice the intended bytes.
  Both directions now use `bltb(..., ciag * sizeof(WORD))`.
  The expanded pass also fixed a 256-byte style dependency map that was filled
  as 128 native `int` words (a 512-byte stack write), and a scalable-font PAF
  copy that used the 15-byte destination record length to read a 14-byte
  `rghpsCanned` source. The style map now uses `SetBytes` with its exact array
  size; `FontNameEnum` assigns `cbPafM1` separately and copies exactly
  `ihpsCannedMax` source bytes.
  `check_bulk_move_width.py` makes these invariants structural regressions and
  also locks the active OPUS_X64 native-int heap units, fixed two-byte table
  PRL packing, length-first Pascal-string equality, the `ichMaxFile + 1`
  scratch Pascal buffer, and exact byte-sized variable FCB filename tails.
  `FNameFn` and scratch initialization now reserve
  `sizeof(struct FCB) + st[0] - 1` bytes without depending on either Win16 or
  native word units.
  At this checkpoint normal and strict-ASan codec/selftests, file round-trip,
  document rendering, and typography metrics pass. The formatted persistence
  probe passes normally; two strict-ASan attempts lost the center marker, with
  the second failing before Save, which classifies that occurrence as command/
  harness timing rather than file serialization. Authentic semantic probes
  now separate raw character fetch from formatting fetch and establish the
  target paragraph before decoding CHP. This removes query-order cache
  contamination and fixes the stable CP-100 baseline at bold+italic, 10 pt.
  A strict-ASan three-document MDI Save As then exposed a latent companion
  bug: `FStSame` sized a raw compare from the first Pascal filename even when
  the stored exact-sized FCB filename was shorter. This was an unsafe equality
  primitive, not a need for allocation slack. OPUS_X64 now routes `FStSame`
  through `FNeSt`, whose length-byte check short-circuits before any payload
  compare. The full strict-ASan/UBSan MDI scenario subsequently passes all four
  checkpoints and clean audited teardown with three open documents; strict-
  ASan codec, backend selftest, and file round-trip also pass without
  sanitizer/runtime/signal markers.
  The original structural invariants remain enforced. Earlier strict-ASan
  keyboard/mouse selection, rendering, New dialog, clipboard, and
  live Format Paragraph dispatch all pass with empty runtime logs. After the
  font-size fix, strict-ASan typography passed and 12 serial fresh-process
  smoke/startup runs passed with no sanitizer/assertion/signal markers; the
  typography log contains only the existing `LoadLibraryA`/`Escape` stub2
  notices.
  File-menu cache markers exposed another Win16-width boundary: `0xfffd` was
  negative to the original 16-bit `int`, but native `BCM` widening made
  `FLegalBcm` treat it as symbol-table byte offset 65,533 and read beyond the
  11,247-byte table. Command legality now classifies BCMs through signed
  16-bit semantics, while `HpsyFromBcmElg` rejects both an out-of-range initial
  offset and out-of-range chain links. `word_file_roundtrip` explicitly opens
  File after fresh-process Open to cover `SetAppMenu`; strict-ASan file
  round-trip, menus, and smoke/startup each pass three serial repetitions with
  no sanitizer marker.
  Remaining command/menu/keymap tables are deliberately
  not changed mechanically: macOS-produced documents currently write a native
  layout, while authentic Win16 input needs tagged MTM/KME decoders before it
  can be admitted safely. Obsolete absolute-selector debugger probes are
  disabled on x64.
- **Authentic-file audit (2026-08-12):** the first downstream mismatch is
  PLCBTE. On disk it is `(iMac + 1)` 32-bit CP boundaries followed by `iMac`
  16-bit page numbers; the host reader currently assumes 64-bit CP and
  32-bit PN. README's 28-byte CHPX PLCBTE therefore contains four entries,
  while native `HplcReadPlcf` computes one. `OpusDecodeWin16Plcbte` now
  decodes the exact README fixture with bounds/shape validation. Isolated FKP
  accessors now validate the 512-byte page, read FC32 boundaries and doubled
  run-property offsets, and bounds-check CHPX byte lengths/PAPX word lengths;
  tests use README's exact pages 59 and 63. No engine cache overlay consumes
  them yet, and the safe gate remains closed. After PLCBTE/FKP integration,
  `OpusDecodeWin16Plcfsed` now handles the next table in isolation: CP32
  boundaries plus six-byte SED records (16-bit flags/fn and FC32 `fcSepx`),
  with exact README bytes and malformed/capacity/descending-boundary tests.
  `OpusDecodeWin16Plcfpgd` now covers README's exact 200-byte page table:
  fifteen CP32 boundaries and fourteen ten-byte PGDs, including the packed
  status/break flags, unsigned `lnn`/`pgn`, and signed `cl`/`dcpDepend`.
  Capacity, shape, and descending-boundary cases fail closed. In the actual
  `DocReadFnPpnFib` order, README's next populated unsupported table is
  `OpusDecodeWin16Plcffld` now covers README's `PlcffldMom` (cb=172): 29
  CP32 boundaries and 28 two-byte FLD markers, preserving raw marker/data
  bytes and decoding the dirty/result/lock/private/nested bits. A reusable
  bounds-checked `OpusDecodeWin16PlcHeader` validates the common CP32 PLC
  shape and is also fixture-tested against CP-only `Plcfhdd` (`0,39,45`).
  Bookmark PLC coverage now follows: README's `Plcfbkf` (fc=36698, cb=40)
  is seven CP32 boundaries plus six packed two-byte BKF records. The explicit
  decoder widens each Win16 `int16 ibkl` without overlaying the host's
  four-byte `int`; its exact CPs/indices and malformed/capacity/descending
  cases are tested. README's CP-only `Plcfbkl` (fc=36738, cb=28) is decoded
  through the generic PLC helper with the same fail-closed coverage.
  Continuing in `DocReadFnPpnFib` order after the bookmark block, both glossary
  tables are empty and the next populated unsupported structure is README's
  `Sttbfffn` (fc=36437, cb=12). `OpusDecodeWin16Sttbf` now validates the packed
  16-bit total byte count and every byte-counted record, returning fixed-width
  payload offsets/lengths rather than overlaying the host `STTB`. The exact
  single-record font fixture (`00 54 6d 73 52 6d 6e 00 00`) plus declared-size,
  truncated-record, and destination-capacity failures are covered. The earlier
  `Sttbfbkmk` within the bookmark block remains a byte-oriented table to audit
  before integration. README's 297-byte style sheet is now covered by one
  bounded fixed-tail checkpoint: `OpusDecodeWin16StshEstcp` validates the
  Win16 `int16 cstcStd`, all three variable style-rule STTBF extents and their
  `0xff` null entries, then decodes the final two-byte `ESTCP` PL without a
  native overlay. The exact fixture yields `cstcStd=14`, STTBF offsets/sizes
  `2/39`, `41/54`, and `95/162`, plus nineteen ESTCP records at byte 259;
  short blocks, malformed variable records, count mismatches, and undersized
  destinations fail closed. README has no print environment and the next
  populated fixed-width structure consumed by `DocReadFnPpnFib` is its 66-byte
  DOP (fc=36796). The isolated
  `OpusDecodeWin16Dop` now decodes all four packed option words, Win16-sized
  page measurements, timestamps, and signed/unsigned summary fields from the
  exact fixture, with strict record-size and destination validation. No DOP
  engine overlay has been replaced, and the authentic-open gate remains
  closed.
- **Bounded authentic-open plan:** (1) widen decoded PLCBTE CP/PN values into
  a native PLC through a dedicated reader; (2) tag historical-wire FCBs and
  replace direct FKP struct overlays in CHP/PAP lookup with the tested
  format-aware accessors; (3) add a generic CP32 PLC reader plus per-record
  SED/PGD/FLD/etc. wire decoders; (4) audit and decode each later FIB-target
  PLC/STTB structure reached by `DocReadFnPpnFib`;
  only then run README end-to-end and remove the rejection gate.
- **Window/UI checkpoint:** cursor position/warping and point hit-testing,
  `GetWindow`, Z-order-correct `GetTopWindow`, recursive `EnumChildWindows`,
  `FindWindow`, wide class names,
  minimized-state queries, classic two-layer `DrawEdge`, and safe icon
  load/draw/destroy behavior, a process-local legacy hook chain, real
  `SetMapperFlags`, blocking `WaitMessage`, and backend-correct identity
  semantics for `AdjustWindowRect`/`AdjustWindowRectEx` (SDL has no OS-owned
  non-client area) are implemented and covered by backend tests.
  `BringWindowToTop` now performs a stable z-order raise in the backend's
  creation-order window list, retaining descendant/owned-popup order and
  repainting the changed stack; hit testing and `GetWindow` traversal are
  regression-tested after the raise. `MessageBeep` now acknowledges Word's
  asynchronous attention cue successfully without initializing host audio or
  blocking headed/headless validation. A 20-cycle Save/Open soak crossed the
  former cache boundary with both old fallback traces absent from every
  persisted process log. The focused
  `harness/tools/word_window_geometry.py` regression exercises that geometry
  through Word's real Save As dialog path. A per-scenario runtime-log audit
  across startup, editing/selection, menus, Help failure, disabled commands,
  and Save/Open/restart found `GetTopWindow` as the only remaining live USER
  stub; the real implementation removes it from the focused round-trip log.
- **Modern-format dispatch checkpoint:** the full DOCX/PDF implementation
  remains Windows-only because it depends on OPC/COM, but the shared SDM
  runtime's case-insensitive `.docx` path classifier is now linked as a
  strong, platform-neutral implementation on macOS. This removes the
  misleading `[stub] OpusModernPathIsDocx` fallback from Open/Save dispatch;
  an isolated regression covers null, empty, DOS, mixed-case, and false-
  suffix paths.
- **Next blockers:** finish the remaining Win16 on-disk structure audit,
  continuing with byte-oriented bookmark/font/style tables; re-enable
  quick-save only after that work;
  replace remaining boot/UI stubs (notably resource decoding); and
  continue real-headed soak testing for long-session hangs,
  crashes, and input latency. Outline, thesaurus, and hyphenation remain
  deliberately unavailable. Spelling uses macOS `NSSpellChecker` through
  Word's original scan, suggestion, Ignore, Change, Add, and Undo workflow.

  The weak K&R fallbacks in `win32_stubs2.c` are not an active menu or
  clipboard collision: `word_backend` is force-loaded before the stub archive,
  the final executable resolves the strong implementations, and focused menu
  plus Copy/Cut/Paste scenarios pass. Do not remove those fallbacks as a menu
  fix without evidence from the final linked image or an exercised-stub log.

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

# reproducible release app + ZIP (requires dylibbundler):
bash src/port/macos/package/build_dependencies.sh build/macos-deps
cmake -S src/port/macos -B build/macos-release \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$PWD/build/macos-deps"
cmake --build build/macos-release --target package_macos --parallel 3
# outputs: dist/Microsoft Word 1.1a.app and dist/WORD1-macos-arm64.zip

# engine compile probe (190/190):
python3 src/port/macos/check_engine_compile.py

# backend smoke test (draws + screenshots, must pass):
cmake --build build/macos --target word_backend_selftest -j8
./build/macos/word_backend_selftest

# historical 314-byte Win16 FIB layout + encode/decode round-trip:
cmake --build build/macos --target opus_doc_codec_test -j8
./build/macos/opus_doc_codec_test

# platform-neutral DOCX path dispatch (the OPC/COM converter remains absent):
cmake --build build/macos --target opus_modern_path_test -j8
./build/macos/opus_modern_path_test

# Word engine/harness regression suite (validates screenshots vs goldens):
python3 harness/run_tests.py --binary build/macos/WORD1 --only word

# focused high-risk regressions:
python3 harness/run_tests.py --binary build/macos/WORD1 --only word_selection_caret
python3 harness/run_tests.py --binary build/macos/WORD1 --only word_mouse_selection
python3 harness/run_tests.py --binary build/macos/WORD1 --only word_file_roundtrip
python3 harness/run_tests.py --binary build/macos/WORD1 --only word_document_rendering
python3 harness/run_tests.py --binary build/macos/WORD1 --only word_typography_metrics
python3 harness/run_tests.py --binary build/macos/WORD1 --only word_authentic_doc_canary
python3 harness/run_tests.py --binary build/macos/WORD1 --only word_help_unsupported
python3 harness/run_tests.py --binary build/macos/WORD1 --only word_unsupported_commands

# headed host pasteboard interoperability (restores prior clipboard):
python3 harness/tools/word_host_clipboard.py --binary build/macos/WORD1

# performance and persistence regressions:
python3 harness/tools/word_idle_cpu.py --binary build/macos/WORD1
python3 harness/tools/word_input_latency.py --binary build/macos/WORD1
python3 harness/tools/word_same_process_save.py --binary build/macos/WORD1
python3 harness/tools/word_soak.py --binary build/macos/WORD1 --cycles 20
python3 harness/tools/word_mixed_session.py --binary build/macos/WORD1 --cycles 20
python3 harness/tools/word_formatted_roundtrip.py --binary build/macos/WORD1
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
  scenarios, `drive.py` REPL). The real `WORD1` suite includes editing,
  menus/dialogs, selection/caret, mouse selection, file round-trip, and
  unsupported-command crash-safety coverage.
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
7. `opus_modern_formats.cpp` (DOCX/PDF import/export) is **excluded** on
   macOS — it needs Windows OPC COM (`msopc.h`). Conversion/export entry
   points remain stubbed, but the platform-neutral `OpusModernPathIsDocx`
   classifier is built separately so Open/Save dispatch does not hit a stub.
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
