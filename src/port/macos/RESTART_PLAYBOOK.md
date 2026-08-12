# macOS Port Restart Playbook

This is the durable handoff for resuming the port after a Codex/session,
terminal, machine, or agent restart. Read this file and `PORT_STATUS.md`
before changing code.

## Authoritative checkout and safety

- Continue the main-integrated port in
  `/Users/joshv/.paseo/worktrees/0kh9sj1y/serious-dog`.
- The branch is `macos-port-continuation`, based on `origin/main`; merge
  commit `1669c98` folds in the former `porting-approach` history.
- The tree is intentionally very dirty: the macOS port, harness, codec, and
  generated goldens are an in-progress shared change. Never reset, clean,
  checkout, or discard it wholesale.
- Preserve unrelated/unowned files, especially `asdfasdf.doc`.
- Before killing any process, resolve the exact PID with
  `ps -axo pid,lstart,state,command | rg 'WORD1|word_'`. Never use a broad
  `pkill`. At this checkpoint the user-facing app was PID 34493, but a PID is
  only a snapshot and must not be trusted after a restart.
- Isolated harness WORD1 processes may be stopped after identifying them by
  their launch time/driver, but do not replace the user-facing app until the
  consolidated build and tests pass.
- At the 2026-08-12 typography checkpoint PID 34493 was still alive, idle at
  about 0.9% CPU, and had not been replaced. The 08:28/08:35/08:36 macOS
  `WORD1` diagnostic reports are Python-parented processes whose fault
  addresses lie in Sanitizer regions (the 08:28 UUID exactly matches
  `build/macos-asan-recover/WORD1`); they are sanitizer-lane evidence, not
  crashes of PID 34493. Re-resolve both PIDs and binary UUIDs after restart.

## Resume sequence

1. Run `git status --short --branch` and `git diff --check`. Do not normalize
   or revert changes merely because the tree is large.
2. Inspect live agents/processes before spawning or killing anything. If the
   prior agents survived, request their current status and preserve their file
   ownership. If they did not, recreate only the unfinished lanes below.
3. Build the shared checkpoint:

   ```sh
   python3 src/port/macos/check_search_width.py
   python3 src/port/macos/check_bulk_move_width.py
   cmake --build build/macos --target \
     WORD1 word_backend_selftest opus_doc_codec_test opus_modern_path_test -j8
   ./build/macos/word_backend_selftest
   ./build/macos/opus_doc_codec_test
   ./build/macos/opus_modern_path_test
   ```

4. Run focused persistence/rendering tests before the full suite:

   ```sh
   python3 harness/tools/word_formatted_roundtrip.py --binary build/macos/WORD1
   python3 harness/run_tests.py --binary build/macos/WORD1 --only word_file_roundtrip
   python3 harness/run_tests.py --binary build/macos/WORD1 --only word_document_rendering
   python3 harness/run_tests.py --binary build/macos/WORD1 --only word_typography_metrics
   python3 harness/run_tests.py --binary build/macos/WORD1 --only word_authentic_doc_canary
   python3 harness/run_tests.py --binary build/macos/WORD1 --only word_picture_roundtrip
   python3 harness/run_tests.py --binary build/macos/WORD1 --only word_picture_invalid
   python3 harness/run_tests.py --binary build/macos/WORD1 --only word_authentic_doc_guard
   ```

5. When the focused lanes are green, run:

   ```sh
   python3 harness/run_tests.py --binary build/macos/WORD1 --only word
   git diff --check
   ```

The durable pre-integration consolidated baseline is backend selftest PASS,
codec PASS, exact formatted Save/Open PASS, and the full Word harness PASS at
20 scenarios / 32 screenshot checkpoints / 0 failures. Re-establish it after
all active lanes settle because files and screenshot artifacts are shared
between agents.

At the post-main-integration checkpoint, focused menu, picture, malformed
picture, and geometry runs pass. The two 19/20 full runs diagnosed a real
`word_typography_metrics` synchronization defect rather than an unexplained
picture/menu regression: driver input replies acknowledged enqueueing, the
old two-second `wait_idle` cap could report success while Word remained
unsettled, and incremental font growth could leave stale pixels outside the
narrow dirty rectangle. The scenario now waits after every formatting
transition and requests a focused full repaint before its pixel oracle;
backend `wait_idle` uses a ten-second diagnostic cap and returns an error
instead of false success on timeout. The refreshed typography golden was
deliberately reviewed, and 12/12 serial fresh-process focused runs pass.

The next full run kept typography green but exposed a previously masked
`word_file_roundtrip` deadlock at the readiness wait immediately after opening
Save As. Its nested common-dialog loop had clean queues and paints, but could
not clear `selCur.fUpdateRibbon` because Word's outer `FIdle` was suspended
until the dialog returned. `WBDriverEngineSettled` now skips only the stale
document flags while that common dialog is live; normal queue/paint settling
continues, and the full semantic gate resumes when the dialog closes. Build,
backend selftest, lifecycle tests, codec, 190/190 engine compile, and both
width audits pass. Focused round-trip and full 20-scenario verification remain
required; do not claim the current tree has restored 20/20 until they complete.
At this handoff, the remaining blocker is the tool environment rather than a
new code regression: local changes in this worktree are not committed, and the
session could not run the required authentic-harness reruns, `git commit`,
`git push`, or remote build steps after sandbox escalation began failing with
an account usage-limit rejection.

## Current implementation checkpoint

- Selection, caret tracking, clipboard interoperability, Save/Open, formatted
  persistence, document rendering/scrolling, unsupported-command safety, and
  BMP/DIB picture insertion/persistence have durable harness coverage.
- PNG/JPEG/TIFF support is implemented at the macOS Insert Picture boundary
  with
  ImageIO/CoreGraphics. It converts to a bounded 24-bpp BMP and then uses
  Word's verified embedded-DIB path; this is not native PNG/JPEG document
  storage, not external-TIFF document storage, and not general WMF support.
  Preflight rejects dimensions over
  16,384 pixels per axis or 64 million total pixels before decode. Focused
  tests cover BMP, top-down BMP, PNG, JPEG, PackBits TIFF, repeated
  insertion/save/fresh-open, truncated inputs, impossible BMP offsets,
  malformed/oversized metadata, and fail-closed direct WMF Insert. Historical
  external-TIFF picture records are rejected before the widened legacy IFD
  decoder on OPUS_X64; content-sniffed TIFF with a misleading extension is
  rejected at the same pre-decoder boundary.
- `word_picture_geometry_roundtrip` exercises Word's real picture handles:
  Shift-drag scales and an ordinary edge drag crops. It clears the graphics
  selection, then requires exact visible bounds/color counts before Save and
  after a fresh-process Open; the scaled and cropped pictures persist exactly.
- The systematic Win16-width audit has replaced host `sizeof(int)` assumptions
  in PRLs, table/paragraph/picture records, RTF/preview records, foreign
  spreadsheet readers, stream sentinels, and historical file structures. The
  remaining `CheckRgksp` AOB-array allocation was a native-memory variant: its
  historical `sizeof(AOB)/2` word count became a 2x allocation and clear when
  `HAllocateCw`/`SetWords` widened to native ints. It now allocates and clears
  the exact byte size with `HAllocateCb`/`SetBytes`.
- Backward Search's three 128-entry `CP` run-history shifts use overlap-safe
  byte copies. On macOS, `CP` is 8 bytes; the former native-int-counted `blt`
  calls copied 4,064 bytes through a 1,024-byte stack array. Keep the
  translation-unit width assertion and run
  `python3 src/port/macos/check_search_width.py` after search/copy-width edits.
- The bounded native bulk-move audit covers 67 selection, display, layout,
  resource, dialog, clipboard, DDE, field, file/open/save, format, style, and
  table sources. The generic PRB/CAB
  bridges were a live defect: their `ciag` is a count of 16-bit `WORD`s, but
  native-int `blt` copied four bytes per entry. Both directions now use
  `bltb(..., ciag * sizeof(WORD))`. `check_bulk_move_width.py` rejects raw
  byte `sizeof` counts reaching native-word `blt`/`SetWords`, locks the
  selection-history overlap, both CAB directions, the byte-sized style
  dependency/vote arrays, the canned-font source count, the active x64 heap
  word contract, exact byte-sized variable FCB filename tails, fixed two-byte
  table PRL packing, length-first Pascal-string equality, and six struct count
  macros. `FNameFn` and the pre-grown
  scratch FCB now size `sizeof(struct FCB) + st[0] - 1` bytes directly; the
  scratch Pascal buffer is `ichMaxFile + 1` so its length byte plus maximum
  payload fit. The style dependency map must use
  `SetBytes(..., sizeof(array))`:
  its former 128-word fill wrote 512 bytes through a 256-byte array. In
  `FontNameEnum`, `cbPafM1` is a destination-record last-byte value (15), not
  the byte count for the 14-byte `rghpsCanned` source; keep its assignment
  separate from `bltbx(..., ihpsCannedMax)`. Strict-ASan typography and 12
  serial fresh-process smoke/startup runs pass after this fix, with no
  sanitizer/assertion/signal markers. The typography log has only the known
  `LoadLibraryA` and `Escape` stub2 notices.
  At the exact-byte FCB checkpoint, normal and strict-ASan codec/selftests,
  file round-trip, document rendering, and typography metrics all pass. The
  formatted round-trip passes normally; its strict-ASan run is currently
  timing-sensitive and twice lost the center marker (the second time before
  Save, proving that occurrence was not serialization loss). The authentic
  canary's semantic driver now uses a character-only query for source text and
  an atomic, paragraph-contextualized CHP query for formatting. Do not rebuild
  text strings through repeated `props(cp)` calls: `FetchCp` is stateful and
  that pattern can associate a run boundary with stale paragraph properties.
  The verified CP-100 baseline is bold+italic, no underline, 20 half-points.
  A subsequent strict-ASan three-document MDI Save As exposed why exact FCB
  sizing matters: `FStSame` used the first Pascal filename's length for a raw
  compare even when the stored variable-sized FCB name was shorter. This was
  a latent read past the shorter string, not missing allocation padding.
  OPUS_X64 `FStSame` now delegates to `FNeSt`, which compares length bytes
  first and only compares payload when they match. The complete strict-ASan/
  UBSan MDI scenario now passes four checkpoints and audited teardown with
  three open documents; strict-ASan codec, backend selftest, and file
  round-trip also pass with no sanitizer/runtime/signal markers.
- The generic property layer is an active width boundary. `dnsprm[].b` is a
  byte/bit location in a Win16 packed property structure, not automatically a
  valid offset in widened native `CHP`/`PAP`/`SEP`/`TAP`. A live `spraWord`
  apply bug was found copying two bytes into four-byte native paragraph ints;
  for example README's signed `sprmPDxaLeft1 = -720` became `+64816`. The
  apply path now assigns signed/unsigned native values semantically. The
  generic read and set accessors now also map every live `spraBit`,
  `spraByte`, and `spraWord` CHP/PAP/SEP/TAP sprm to its named native field;
  they no longer add `dnsprm[].b` to a widened native structure. Both headless
  and headed formatted Save/Open round trips pass after this class fix.
- Historical FIB, PLCBTE, FKP, SED, PGD, FLD, BKF/BKL, STTBF, STSH/ESTCP,
  DOP, ASSOC, WSS, CLX/PCD, and synthetic MTM/KME decoding have strict codec
  coverage. Tagged Win16 readers are integrated for the corresponding engine
  structures while native macOS-produced documents retain their native path.

## Authentic-document canary and gate

Normal UI Open must remain fail-closed for the historical 384-byte-header
format until the canary renders correctly. `FNativeFormat` admits it only when
the test process explicitly sets:

```sh
WORD_EXPERIMENTAL_WIN16_OPEN=1
```

Never set this variable for the user-facing app. Semantic STSH CHPX/PAPX/PHE
widening removed the style-application crash. The apparent nondeterministic
file-page-cache crash was a stale fast-PLC write: `PutPlcLast` ignores its
source/index-looking macro arguments and writes through global state populated
by a preceding `GetPlc`; the Win16 PLC constructor had no such `GetPlc` and
could reuse an expired stack record. It now uses explicit `PutPlc`.

After that fix, two independent normal-build batches each completed 12/12
fresh experimental opens without a crash. `src/OpusProg/README.DOC` constructs
29,708 editable CPs and visibly renders its real title, body, indents, rules,
fonts, and emphasis. CP 0..23 decode as `Additional Information A` with the
expected bold/underline 12-point properties. Shift+Right selection and mouse
drag work; PageDown moves to CP 2962 and renders later content; Ctrl+Home
returns to CP 0. One backend repaint defect remains under active repair: after
PageDown, the unique CP0 title used to remain painted above CP2962 content.
That defect is fixed. Word scrolls a short source band near the bottom to a
destination near the top, so the displacement can be larger than the source
height; the backend incorrectly constrained the destination to the source
rectangle and silently skipped the copy. `ScrollDC`/`ScrollWindow` now keep
source and clip rectangles separate, and `GetUpdateRect(..., TRUE)` also
performs the requested class-background erase before validation. The
production gate stays closed only on the strict sanitizer blocker below.

The durable `word_authentic_doc_canary` scenario now passes and asserts the
title bytes/properties, visible ink, PageDown repaint, two-step keyboard
selection, Ctrl+Home, and repeated responsiveness. A further 12/12 fresh
process batch passed Open, PageDown to CP 2962, Ctrl+Home, and Shift+Right.
Strict debug ASan cleared the startup/property/PLC lifetime errors but then
terminated on a debug assertion trap during Open. A release-semantics ASan
build showed that the invalid `HsttbPropeFromStsh` branch was live
`C_ApplyPrlSgc` applying Win16 `dnsprm[].b` offsets directly to widened native
properties. Routing its word, byte, and bit cases through the semantic native
property setter advances authentic Open through document creation. The next
ASan report was a backend pattern-brush use-after-free: Word creates its
lit-button brush and immediately deletes the source bitmap, as the Win32
contract permits. `CreatePatternBrush` now owns a surface snapshot and a
backend selftest deletes the source before verifying the copied 2x2 pattern.

With that lifetime fix, release ASan reached authentic PageDown and reported a
stack overread in `RSBSmartUpdate`: the sole malformed `FNeRgw` caller divided
the widened RECT size by Win16 `WORD`, producing eight, while `FNeRgw` expects
native `int` elements. The call now uses `cwRC` (four coordinates), with an
assertion tying that count to the native RECT byte size. A full release-ASan
`word_authentic_doc_canary` subsequently passed authentic Open, title property
queries and rendering, two PageDowns, two-step Shift+Right selection, repeated
driver round trips, Ctrl+Home, and batched mouse-drag selection without a
sanitizer report. Keep the
production gate closed until the consolidated gate review; the previously
known authentic interaction sanitizer blockers are cleared.

The semantic Win16 CHPX/PAPX/PHE widening and bounded rendering/interaction
canary are complete. On 2026-08-12 the strict debug-ASan build passed one
focused run followed by 12/12 fresh-process serial runs of the complete
authentic Open/interaction canary, with no sanitizer, assertion, signal,
stub, or startup-warning markers in the twelve logs. This clears the strict
sanitizer criterion. Keep the production gate closed until the orchestrator's
consolidated focused/full-suite and log review deliberately approves it. That
review is now complete: rebuilt backend/codec tests, the normal authentic
canary, and the full 17-scenario/27-checkpoint Word harness all pass. Enabling
historical files in normal UI Open is nevertheless a broad admission change;
the safety review requires explicit user approval before replacing the
`WORD_EXPERIMENTAL_WIN16_OPEN=1` opt-in with default-on behavior.

## Typography metrics checkpoint

- Logical font faces are no longer collapsed into one proportional Arial
  cache entry. `Tms Rmn`/Times/Roman map to Times New Roman, Arial/Helv/Swiss
  map to Arial, and Courier/fixed faces map to Courier New. On current macOS,
  regular, bold, italic, and bold-italic requests use the corresponding native
  style files; the regular-family/system fallbacks use SDL_ttf synthetic style
  only when a native styled file is unavailable.
- The font cache key is `(size, bold, italic, family)`. Preserve the family in
  that key: omitting it makes equal-sized Times, Arial, and Courier requests
  alias whichever font was opened first.
- Descenders were clipped because SDL_ttf may round `TTF_FontAscent()` and
  `TTF_FontDescent()` so their sum is one pixel shorter than
  `TTF_FontHeight()` and the `TTF_Render*` surface. Word clips `ExtTextOut` to
  the reported line box. `GetTextMetrics` now starts with
  `tmHeight = TTF_FontHeight(font)` and assigns the rounding pixel to descent,
  preserving the Win32 invariant `tmHeight == tmAscent + tmDescent` while
  covering the raster actually blitted.
- `word_typography_metrics` is the focused regression. It uses `AVATAR To Wa`
  plus `Hxn`/`gypqj` at 10-point plain/bold/italic and 12/14-point plain,
  checks growing caret/line metrics, asserts descender ink below body ink, and
  records the engine advances in `harness/artifacts/word_typography_metrics/`.
  Its `WB_PRINTER_DEVICE=1` setting is scoped through `DRIVER_ENV` to that
  child process because Word's authentic Grow Font command consults printer
  font availability; do not export it globally or enable it for the
  user-facing app.
- Word supplies `ExtTextOut` with per-character `dx` advances that also define
  caret and selection geometry. The backend intentionally honors those exact
  advances. Do not switch blindly to a whole-run SDL_ttf draw merely to gain
  modern pair kerning: its natural run width can diverge from Word's layout
  and put pixels, caret, and selection out of sync. Any pair-kerning change
  must update the engine layout contract and raster placement together.

Confirmed after the typography fix: `WORD1` and `word_backend_selftest` build,
`word_backend_selftest` passes, and `word_typography_metrics` passes unblessed
(1 scenario / 0 failures). The corrected Times/descender rendering was
visually reviewed and the affected goldens were deliberately refreshed. A
fresh unblessed full run then passed all 20 Word scenarios and 32 screenshot
checkpoints, including document rendering, multi-document exposure/close,
keyboard/mouse selection,
selection/caret geometry, clipboard, file round-trip, menus, smoke, and the
typography regression. The experimental authentic-document canary also passes
serially in both the normal and release-ASan builds; do not run its screenshot
artifact checks concurrently because the processes share artifact paths.

The opt-in `word_win95_toolbar_resource` scenario is a bitmap-resource test,
not a Page View test. The Win95 shell schedules its production Page View
transition 750 ms after startup, so a bare `wait_idle` could land immediately
before or after that timer and produce an 18,518-pixel full-document mismatch.
Keep `WB_WIN95_STARTUP_PAGE_VIEW=0` scoped to that scenario's `DRIVER_ENV`;
do not export it or change production chrome behavior. The isolated checkpoint
passed pixel-exactly in 20 serial normal fresh processes and a strict-ASan
process, and the existing golden was not changed. Backend/resource selftest
and default smoke also pass.

`word_caret_scroll_stress` is a metric-only 52-line proportional-font stress.
It commits Word's original 32-CP alpha insertion reservation on every line,
then checks exact CP/x/y/dyp invariants across Home/End, single-character
selection replacement, 12 post-scroll Up/Down round trips, PageUp/PageDown in
dynamically calibrated pane bounds, and Ctrl+End's protected three-CP terminal
paragraph. Three fresh-process repetitions pass, as do selection/caret (5
checkpoints), document rendering (3), and typography metrics (1). This found no
backend coordinate or cache drift, so it required no production geometry fix.

The strict-ASan File-menu crash in `HpsyFromBcmElg` was a Win16 signed-width
contract. File cache ID `0xfffd` was negative to a 16-bit `int`; widening BCM
made `FLegalBcm` interpret it as byte offset 65,533 into an 11,247-byte symbol
stream. Keep command/pseudo-command classification explicitly signed-16-bit,
and keep `HpsyFromBcmElg` bounds checks on the initial offset and every chain
link. `word_file_roundtrip` now opens File after a fresh-process Open to cover
this exact `SetAppMenu` path. The strict-ASan file round-trip, menus, and
smoke/startup scenarios each pass three serial repetitions without sanitizer
markers.

Harness success includes child teardown, not just the last driver reply.
`WordDriver.stop` records the reaped exit code and output, and fails a clean
scenario if Word had already exited, returns a nonzero/signal status, closes
without acknowledging the harness quit, or emits an ASan/UBSan/signal marker.
`run_tests.py` catches that context-exit failure before printing outcomes.
Restart scenarios remain valid because their explicit `stop()` is itself the
audited intentional shutdown; a scenario that intentionally closes Word must
opt into `allow_already_exited=True`. Run
`python3 harness/test_driver_lifecycle.py` for the synthetic clean-quit,
SIGSEGV, preclosed-process, fatal-log, and context-exit checks.

## Responsiveness and soak checkpoint

Run these serially in isolated child processes; their defaults are bounded and
none requires replacing or terminating the user-facing WORD1 process:

```sh
python3 harness/tools/word_idle_cpu.py --binary build/macos/WORD1 --seconds 5
python3 harness/tools/word_input_latency.py --binary build/macos/WORD1 --batches 60
python3 harness/tools/word_mixed_session.py --binary build/macos/WORD1 \
  --document /private/tmp/word-mixed-session.doc --cycles 20 \
  --reopen-every 5 --log-dir /private/tmp/word-mixed-session-logs
```

The post-typography checkpoint passed at 0.2% idle CPU over 5.15 seconds; 60
edit batches measured 131.6 ms median, 163.0 ms p95, and 373.3 ms maximum. The
20-cycle mixed session persisted 730 characters / 3,425 bytes through four
same-process Opens with no crash, hang, lost input state, exercised stub,
assertion, warning, or error in its app log. Mixed-operation latency was
617.6 ms median / 1,033.5 ms p95. Save was the dominant accumulating cost at
694.7 ms median and 1,000.0 ms maximum; Open reached 1,564.7 ms at the final
730-character checkpoint. Treat full-document Save/Open latency as the next
measured performance bottleneck. Quick-save remains deliberately disabled
until its wire format is audited, so do not trade persistence safety for this
optimization without that prerequisite.

The corrected Times metrics also invalidated one hard-coded mixed-soak mouse
endpoint: x=65 selected `ABCDE` rather than `ABCD`. The tool now walks four
characters with the keyboard, captures Word's live caret x-coordinate, returns
home, and uses that coordinate as the drag target. Keep this geometry-derived
endpoint; a fixed pixel target will regress whenever legitimate face metrics
change.

The mixed-session trace now decomposes Save/Open into menu-click, menu-ready,
command-dispatch, optional dialog-input, and final-settle phases. A bounded
five-cycle run with `WB_STALL_TRACE=1` localized Save totals of 432--618 ms:
the median menu click was about 22 ms, menu readiness 105 ms, dispatch 35 ms,
and the final post-command settle 312 ms. The backend independently reported
249--413 ms `wait_idle` ages for those final Save barriers. The same run's Open
took 982 ms: 28 ms menu click, 95 ms menu-ready, 41 ms dispatch, 4 ms path and
Return input, and 790 ms final settle; the backend measured a matching 776 ms
idle age, followed by 315 ms for the semantic select/extent verification.
Therefore dialog/UI dispatch is not the bottleneck: full-file serialization
plus repaint/settling dominates Save, while document installation/formatting
dominates Open. The fixed 60 ms idle settle floor is measurable but is not the
primary delay. Preserve these phase records in the JSON trace when profiling
future persistence changes.

Set `WORD_PERF_TRACE=1` for optional engine-side phase lines. Save reports
prepare, backup, output creation, serialization/flush, regeneration, and total;
Open reports host-file open, document read, window creation, command finish,
and total. Combine it with `WB_STALL_TRACE=1`, whose wait-idle trace now logs
queue/dirty/engine-settled transitions and the first clean timestamp. These
variables only add stderr diagnostics and must not be set for the user-facing
app.

The deeper two-cycle trace showed that small-document persistence itself is
not slow. Ordinary Saves spent 7 ms in the engine, including 3--4 ms in
serialization/flush. Their queues drained immediately, but the windows stayed
dirty for 192--225 ms; wait-idle then added its final 65 ms quiet window and
replied at 257--290 ms. Open spent 8 ms in `DocOpenStDof`, almost entirely
window creation. Its queue also drained immediately, but repaint stayed dirty
until 635 ms, and Word's semantic selection/ribbon state did not settle until
695 ms; the final quiet window replied at 766 ms. The measured optimization
targets are therefore post-Save repaint and post-Open repaint/semantic idle,
not disk I/O, menu dispatch, or quick-save. Do not reduce the quiet window
without a screenshot/semantic race regression: it accounts for only the final
roughly 65--71 ms and exists to let idle-time ribbon/status repaint complete.

The post-Save repaint target is resolved. Word calls `SetWindowTextA` on its
MDI document child after every ordinary Save, normally with the title already
installed. The backend previously invalidated every child on every call; its
flat framebuffer then propagated that full-client update through the icon bar,
ruler, scrollbars, and document. `SetWindowTextA` now returns immediately when
the normalized text is unchanged. In three isolated runs the final Save settle
fell from the pre-fix 258--298 ms to 82--110 ms, the dirty-window phase fell to
zero, and engine Save remained 6--9 ms. `word_backend_selftest` asserts that an
unchanged child title does not dirty either the child or its descendants while
a changed title still does; `word_smoke` and `word_file_roundtrip` pass. Keep
the Open repaint/semantic-idle path as the remaining persistence latency target.

The Open semantic gate is also decomposed under `WB_STALL_TRACE`: it reports
the selection-hidden and ribbon-update bits separately. A one-Open trace found
repaint clean at 509 ms, `selCur.fHidden` clear at 517 ms, and the consequent
`fUpdateRibbon` clear at 541 ms before the quiet-window reply at 632 ms. A
two-Open bound run showed realistic variability, with final Open settle times
of 869 and 1,022 ms; the slower case stayed dirty for 840 ms, cleared the
selection/ribbon work at 938 ms, and replied at 1,011 ms. This is real ordered
`FIdle` work, not a stale flag: `UpdateAllWws`/paint precedes `TurnOnSelCur`,
which can request the ribbon update. Do not force-clear either bit or reorder
those engine operations. `word_mixed_session.py` now enforces a conservative
`--max-open-settle-ms` ceiling (default 1,500 ms) and prints the observed
maximum. The two-Open regression passed with 1,022.1 ms maximum; backend
selftest also passes. The next safe investigation is why Open invalidates or
repaints for 0.5--0.84 seconds, not bypassing selection/ribbon completion.

That invalidation investigation found no safely removable root invalidator.
With `WORD_PERF_TRACE=1`, `WwPaneWndProc` now reports document-window paint
duration and `FIdle` reports nonzero `UpdateAllWws`, selection-on, and ribbon
durations. In the focused Open run, both the old and newly opened document-pane
`UpdateWindowWw` calls took only 1 ms, while the backend stayed globally dirty
for 664 ms. `WB_TRACE=1` showed the surrounding application, ribbon/iconbar,
SDM controls, status line, desktop, MDI child, ruler, and scrollbar hierarchy
being repainted. File Open of an already-open document deliberately calls
`FCreateMw` again; repeated same-process Opens therefore accumulate document
windows, and the two-Open run grew from 869 to 1,022 ms settle. Removing that
creation or suppressing old-window invalidation would change Word's historical
multi-window behavior. The likely port-level optimization boundary is
occlusion-aware painting/dirty accounting for covered MDI children, but that
belongs in the backend window stack and needs explicit overlapping-window
pixel/activation coverage before modification. Do not optimize the serializer,
document formatter, selection flags, or engine invalidators based on this lag.

That backend optimization is now narrowly implemented. A dirty window or
descendant whose complete update rectangle is contained by a later visible
sibling family keeps its dirty rectangle but is excluded from `WM_PAINT`
synthesis and wait-idle dirty accounting while covered. Partial overlaps still
paint. Raising the covered family uses the existing `BringWindowToTop`
invalidation, exposes the retained update, and repaints before hit testing and
pixels are accepted as settled; hiding/destroying a cover likewise uses the
existing exposure invalidation paths. Backend selftests verify an upper sibling
keeps its white pixels while the covered lower sibling remains dirty, raising
the lower sibling paints gray and changes the hit-test winner, and a partially
covered sibling is never suppressed.

The follow-up real-MDI regression is `word_mdi_exposure`. It creates three
documents, verifies activation while they fully cover one another, arranges
them into exposed bands, closes a middle and then a top document, and proves
typing/selection still work in the survivor. Do not infer USER traversal from
the backend's linked-list direction: the list is bottom-to-top, while
`GW_HWNDNEXT` walks downward and `GW_HWNDPREV` upward in z-order. Arrange All
depends on that distinction. Likewise, this software framebuffer has no
compositor to erase a destroyed window automatically; `DestroyWindow` clears
the retired rectangle to the parent's background, then invalidates only exact
overlaps. Invalidating an ancestor's whole rectangle erases unaffected MDI
siblings before they are scheduled to repaint and is explicitly avoided.
The scenario ends with three clean open documents so harness teardown also
audits the multi-document quit path.

The same two-Open regression that previously measured 869 and 1,022 ms now
passes with a 662.7 ms maximum Open settle (about 35% below the previous worst
case). File round-trip, document rendering, menus, selection/caret, and backend
selftest pass. One first document-rendering run caught an asynchronous typing
checkpoint before the final Return had split line 46; an immediate isolated
rerun passed all three checkpoints, so it was not used to rebless or weaken the
golden.

A separate bounded `WB_TRACE=1` audit of `SetWindowTextA`, `ShowWindow`, and
`MoveWindow` across keyboard and menu scenarios found no repeated state changes
during typing/menu traversal. Startup does issue the identical ruler
`MoveWindow(24,2,987,20,TRUE)` twice. Identical geometry now preserves the
requested repaint but skips redundant `WM_SIZE`/`WM_MOVE` callbacks and zero-
distance cached-DC rebasing. Selftests cover unchanged move/show behavior and
changed geometry/visibility notifications; keyboard (5 checkpoints), menus
(4), smoke (3), and file round-trip pass.

## Parallel lanes at this checkpoint

- Authentic format: semantic Win16 CHPX/PAPX/PHE decoding and the README
  interaction canary are complete. Default admission is deliberately limited
  to the exact verified Word 1.1a profile; unsupported neighboring profiles
  remain fail-closed. The canary must preserve the repository fixture hash,
  Save As only to `/private/tmp/word-authentic-readme-copy.doc`, reopen that
  copy in a fresh default child, and remove it during teardown.
- Memory safety: the release-ASan authentic canary is clean through Open,
  rendering, PageDown, keyboard selection, mouse-drag selection, and Ctrl+Home.
  The strict debug-ASan build also passed 1+12 serial fresh-process complete
  canaries on 2026-08-12 without sanitizer/assertion/signal markers.
  Earlier ASan work
  removed empty-path and scratch Pascal-string startup overreads, a stale PLC
  source, native-property offset corruption, the pattern-brush source-lifetime
  bug, and the `FNeRgw` RECT count mismatch. Keep the minimum 12-fresh-process
  rule after relevant fixes.
- Authentic harness: complete. Keep `word_authentic_doc_canary` paired with
  the default fail-closed `word_authentic_doc_guard` whenever the admission
  predicate or historical decoders change.

For an authentic-format restart, rebuild both `build/macos/WORD1` and the
strict `build/macos-asan/WORD1`, then run `word_authentic_doc_canary` and
`word_authentic_doc_guard` serially against each binary. Each scenario owns
and stops only its child processes; never reuse or terminate the interactive
user instance. Retain strict logs with `--log-dir`, audit sanitizer/UBSan/
signal/stub/startup-warning markers, confirm the README SHA-256 above, and
confirm `/private/tmp/word-authentic-readme-copy.doc` was removed. Admission
may widen only after a new exact FIB/profile has equivalent semantic,
rendering, Save As/source-preservation, default-reopen, normal, strict-ASan,
and adjacent-profile rejection evidence.
- Display invalidation: complete. `GetUpdateRect(..., TRUE)` erases the pending
  dirty client rectangle, and `ScrollDC`/`ScrollWindow` support destinations
  outside the source rectangle while clipping the translated copy. Backend
  selftests cover both contracts. The authentic PageDown canary distinguishes
  the formerly stale title (1,415 overlapping dark pixels) from the fixed
  repaint (234, with a 500-pixel failure threshold). The final
  `word_document_rendering` golden was reblessed because the old image itself
  encoded the same stale pre-scroll top line.
- Images: complete for embedded DIB plus PNG/JPEG/TIFF conversion. General WMF
  playback and historical external-TIFF records remain deliberately
  unsupported and fail closed. Keep the bounded ImageIO conversion and
  invalid-image scenarios in the focused restart suite; no repository-root
  `C:\\W95TEMP\\...` artifacts should remain after a run.
- Orchestration: consolidate builds/tests, audit logs for stubs/asserts, keep
  `PORT_STATUS.md` truthful, and only then relaunch the user-facing binary.

## Working rules for future width fixes

- Native heap structures may use native widths.
- Every PRL, historical stream, foreign-file field, or packed structure must
  name its 8/16/32-bit little-endian wire width explicitly.
- Treat every `dnsprm[sprm].b` use as suspect on `OPUS_X64`: prove it denotes
  a native bit/field, or route it through a semantic accessor. Do not add that
  Win16 offset directly to a widened native property struct.
- Do not globally replace `sizeof(int)`: first prove whether the site is native
  memory or a Win16 byte record.
- Decode historical records into explicit temporary semantic structures, then
  construct native engine objects. Do not overlay packed bytes with native
  structs or copy packed property deltas into widened structs.
- Keep default behavior fail-safe. Experimental admission belongs in isolated,
  timeout-bounded harness processes only.

## Before handing off again

Update this playbook whenever the active blocker, production gate, test count,
or restart commands change. Record evidence and the first failing boundary,
not just a list of edited files.
