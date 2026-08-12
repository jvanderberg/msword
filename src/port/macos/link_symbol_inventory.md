# Link symbol inventory — opus_engine (macOS)

Generated from a `-force_load` link probe of `build/macos/libopus_engine.a`
(`clang probe.c -Wl,-force_load,libopus_engine.a`), 2026-08-10.

- Undefined symbols before this pass: **560**
- Undefined symbols after adding the missing engine sources: **413**
- Sources added to `opus_engine` (src/port/macos/CMakeLists.txt): **15** of the
  17 Opus files present in the Windows `opus_original_engine` target but
  missing from `opus_engine_sources.cmake`:
  CLIPBORD.C, CREATE2.C, DDESRVR.C, DLBENUM.C, EDIT.C, FIELDCMD.C, FILE2.C,
  LOADFONT.C, PIC2.C, RTFIN.C, RTFOUT.C, RTFRARE.C, SCREEN2.C, SPELL.C,
  SYSCHG.C.
  New shim constants added to `win32shim/include/windows.h`: TEXTCAPS `TC_*`
  bits, `RASTER_FONTTYPE`/`DEVICE_FONTTYPE`/`TRUETYPE_FONTTYPE`, `RC_*`
  RASTERCAPS bits, and `META_*` metafile record codes.

## (a) Win32/Win16 API — to be provided by the backend (362 symbols)

These have no definition anywhere in the repo's C/C++ sources (or only a
Win16 legacy one, see notes); the macOS backend must implement them.

    AcquireSRWLockExclusive           AcquireSRWLockShared              AddFontResource                   AdjustWindowRect
    AdjustWindowRectEx                AnsiLower                         AnsiNext                          AnsiPrev
    AnsiToOem                         AnsiUpper                         AnyPopup                          AppendMenuA
    AppendMenuW                       Beep                              BeginPaint                        BitBlt
    BringWindowToTop                  CallNextHookEx                    CallWindowProcA                   CallWindowProcW
    CharLowerA                        CharUpperBuffA                    CheckMenuItem                     ClientToScreen
    CloseClipboard                    CloseHandle                       CloseMetaFile                     CombineRgn
    CommDlgExtendedError              CopyFileA                         CreateBitmap                      CreateCaret
    CreateCompatibleBitmap            CreateCompatibleDC                CreateCursor                      CreateDC
    CreateDIBitmap                    CreateDirectoryA                  CreateFileA                       CreateFontIndirect
    CreateFontIndirectW               CreateIC                          CreateIcon                        CreateMenu
    CreateMetaFile                    CreatePatternBrush                CreatePen                         CreatePenIndirect
    CreatePopupMenu                   CreateRectRgn                     CreateSolidBrush                  CreateWindow
    CreateWindowExA                   CreateWindowExW                   DefHookProc                       DefWindowProcA
    DefWindowProcW                    DeleteDC                          DeleteFileA                       DeleteMenu
    DeleteMetaFile                    DeleteObject                      DestroyCaret                      DestroyIcon
    DestroyMenu                       DestroyWindow                     DispatchMessage                   DispatchMessageA
    DrawEdge                          DrawIconEx                        DrawMenuBar                       DrawTextW
    Ellipse                           EmptyClipboard                    EnableMenuItem                    EnableWindow
    EndMenu                           EndPaint                          EnumChildWindows                  EnumClipboardFormats
    EnumFontFamiliesExA               EnumFontsA                        EnumMetaFile                      EnumThreadWindows
    EnumWindows                       Escape                            ExcludeClipRect                   ExtTextOut
    FileTimeToDosDateTime             FileTimeToLocalFileTime           FillRect                          FillRgn
    FindClose                         FindFirstFileA                    FindNextFileA                     FindWindow
    FindWindowExW                     FlashWindow                       FormatMessageA                    FrameRect
    FreeLibrary                       GetActiveWindow                   GetAncestor                       GetAsyncKeyState
    GetBitmapDimensionEx              GetBkColor                        GetCapture                        GetCaretBlinkTime
    GetCharWidth                      GetClassName                      GetClassNameA                     GetClassNameW
    GetClientRect                     GetClipBox                        GetClipboardData                  GetClipboardFormatName
    GetClipboardOwner                 GetComboBoxInfo                   GetCurrentDirectoryA              GetCurrentObject
    GetCurrentProcess                 GetCurrentThreadId                GetCursorPos                      GetDC
    GetDeviceCaps                     GetDiskFreeSpaceExA               GetDlgCtrlID                      GetDoubleClickTime
    GetDriveTypeA                     GetEnvironmentVariableA           GetFileAttributesA                GetFileType
    GetFocus                          GetFullPathNameA                  GetInputState                     GetKeyState
    GetKeyboardState                  GetLastError                      GetLocalTime                      GetMenu
    GetMenuItemCount                  GetMenuItemID                     GetMenuState                      GetMenuString
    GetMenuStringW                    GetMessage                        GetMessageA                       GetMessageTime
    GetModuleFileNameA                GetModuleHandleA                  GetModuleHandleW                  GetNextWindow
    GetObject                         GetOpenFileNameA                  GetParent                         GetProcAddress
    GetProcessHeap                    GetProfileIntA                    GetProfileStringA                 GetPropW
    GetSaveFileNameA                  GetStockObject                    GetStringTypeA                    GetSubMenu
    GetSysColor                       GetSysColorBrush                  GetSystemMenu                     GetSystemMetrics
    GetTempFileNameA                  GetTempPathA                      GetTextColor                      GetTextExtentPoint32A
    GetTextFace                       GetTextMetrics                    GetTickCount                      GetTickCount64
    GetTopWindow                      GetUpdateRect                     GetViewportExtEx                  GetViewportOrgEx
    GetWindow                         GetWindowLong                     GetWindowLongPtr                  GetWindowLongPtrA
    GetWindowLongPtrW                 GetWindowRect                     GetWindowText                     GetWindowTextA
    GetWindowTextLengthA              GetWindowTextLengthW              GetWindowTextW                    GetWindowWord
    GlobalAddAtom                     GlobalAlloc                       GlobalCompact                     GlobalDeleteAtom
    GlobalFindAtom                    GlobalFlags                       GlobalFree                        GlobalGetAtomName
    GlobalLock                        GlobalMemoryStatusEx              GlobalReAlloc                     GlobalSize
    GlobalUnlock                      GlobalWire                        GrayString                        HeapAlloc
    HeapCompact                       HeapFree                          HeapReAlloc                       HeapSize
    HideCaret                         InSendMessage                     InflateRect                       InsertMenuA
    InsertMenuW                       IntersectClipRect                 IntersectRect                     InvalidateRect
    InvertRect                        InvertRgn                         IsChild                           IsClipboardFormatAvailable
    IsDialogMessageA                  IsIconic                          IsMenu                            IsWindow
    IsWindowEnabled                   IsWindowVisible                   IsZoomed                          KillTimer
    LineTo                            LoadBitmap                        LoadCursor                        LoadCursorA
    LoadCursorW                       LoadIcon                          LoadImage                         LoadImageW
    LoadLibrary                       LoadLibraryW                      MessageBeep                       MessageBox
    MessageBoxA                       ModifyMenuA                       ModifyMenuW                       MoveFileA
    MoveToEx                          MoveWindow                        MulDiv                            MultiByteToWideChar
    OemToAnsi                         OffsetRect                        OpenClipboard                     OpenFile
    OpenIcon                          OutputDebugStringA                PatBlt                            PeekMessage
    PlayMetaFileRecord                Polygon                           PostMessageA                      PostMessageW
    PostQuitMessage                   PtInRect                          RaiseException                    Rectangle
    RedrawWindow                      RegisterClass                     RegisterClassExA                  RegisterClassExW
    RegisterClipboardFormatA          RegisterWindowMessage             ReleaseCapture                    ReleaseDC
    ReleaseSRWLockExclusive           ReleaseSRWLockShared              RemoveDirectoryA                  RemoveMenu
    RemovePropW                       RestoreDC                         RtlCaptureStackBackTrace          SaveDC
    ScreenToClient                    ScrollDC                          ScrollWindow                      SelectObject
    SendMessageA                      SendMessageW                      SetActiveWindow                   SetBitmapDimensionEx
    SetBkColor                        SetBkMode                         SetCapture                        SetCaretPos
    SetClipboardData                  SetCursor                         SetCursorPos                      SetEnvironmentVariableA
    SetFocus                          SetKeyboardState                  SetLastError                      SetMapMode
    SetMapperFlags                    SetMenu                           SetMenuInfo                       SetMenuItemBitmaps
    SetPixel                          SetPropW                          SetROP2                           SetRect
    SetRectRgn                        SetScrollPos                      SetScrollRange                    SetStretchBltMode
    SetSwapAreaSize                   SetTextColor                      SetTimer                          SetViewportExtEx
    SetViewportOrgEx                  SetWindowExtEx                    SetWindowLong                     SetWindowLongPtr
    SetWindowLongPtrA                 SetWindowLongPtrW                 SetWindowOrgEx                    SetWindowPos
    SetWindowText                     SetWindowTextA                    SetWindowTextW                    SetWindowWord
    SetWindowsHook                    ShellExecuteA                     ShowCaret                         ShowCursor
    ShowWindow                        StretchBlt                        SystemParametersInfoA             TerminateProcess
    TextOut                           TextOutW                          TrackPopupMenu                    TranslateMessage
    UnhookWindowsHook                 UnionRect                         UpdateWindow                      ValidateRect
    VkKeyScanA                        WaitMessage                       WideCharToMultiByte               WindowFromPoint
    WriteFile                         WriteProfileStringA               Yield                             lstrcatA
    lstrcmpW                          lstrcmpiW                         lstrcpyA                          lstrcpyW
    lstrcpynA                         lstrlenA

Notes:
- `FindClose`/`FindFirstFileA`/`FindNextFileA` have a Win16 DOS implementation
  in `src/Opus/asm/file2n.asm`, but on this port they are plain Win32 file
  APIs for the backend.
- `Beep` is Win32 kernel Beep; the app's own `Beep()` in `src/Opus/util2.c`
  is renamed to `OpusBeep` in the x64 build and is already in the library.
- Win16-only entries the backend must still satisfy (even if as no-ops):
  `AnsiUpper/AnsiLower/AnsiNext/AnsiPrev`, `AnsiToOem`/`OemToAnsi`,
  `GlobalWire`, `GlobalCompact`, `SetSwapAreaSize`, `DefHookProc`,
  `SetWindowsHook`/`UnhookWindowsHook`, `GetWindowWord`/`SetWindowWord`,
  `Yield`, `Escape`, `OpenFile`, `_lclose/_llseek/_lread/_lwrite`.

## (a2) C runtime / C++ ABI (13 symbols)

Satisfied by libc/libc++abi once the final executable links against the C++
runtime; no backend work needed.

    __cxa_allocate_exception          __cxa_begin_catch                 __cxa_free_exception              __cxa_guard_abort
    __cxa_guard_acquire               __cxa_guard_release               __cxa_throw                       __gxx_personality_v0
    _lclose                           _llseek                           _lread                            _lwrite
    _stricmp

## (b) Defined in repo sources not yet in the macOS build (38 symbols)

### b1. `src/Opus/CLIPBRD2.C` — excluded, needs a small port (12 symbols)

Blocked by one clang error: lvalue cast `(char *)pchr += pchr->chrm;`
(line 783). Once rewritten, the file compiles (it was fully preprocessed past
that point) and provides:

    CchReadLineExt                    CfNextCf                          FAssureHCbGlob                    FCanWriteCf
    FDIBInMetafile                    FPicRenderable                    FReadExtScrap                     FReadHData
    FReadPict                         FRenderAll                        FRenderFormat                     HDataWriteDocCps

### b2. `src/Opus/GRSPEC.C` — excluded, needs a small port (12 symbols)

Blocked by K&R calls passing `int` where `struct CO` (5:5:5 bitfield color)
is expected: `DistFromCoCo(co, *rgco)` with `int rgco[]` (lines 1058, 1064).
MSVC accepts the 4-byte int/struct pun; clang rejects it. Provides:

    CheckGrAbortWin                   EndGraphics                       FEof                              FcrCalcFltImport
    GetInfoPCX                        GetInfoWin                        HprgbFromVfcStm                   IcoFromCoCcoRgco
    ScaleToTwp                        StmSetTIFF                        WLoadBm                           WSwappedFromStm

### b3. `src/port/original/opus_modern_formats.cpp` — excluded (Windows OPC COM) (13 symbols)

DOCX/PDF import-export. Requires `msopc.h`/COM; per the existing CMake note,
link stubs for these belong in the backend:

    OpusModernClearPendingDocxFormattingOpusModernDocxToTextFile          OpusModernGetPendingDocxPage      OpusModernGetPendingDocxParagraph
    OpusModernGetPendingDocxRun       OpusModernPathIsDocx              OpusModernPendingDocxParagraphCountOpusModernPendingDocxRunCount
    OpusModernRtfFileToDocx           OpusPdfSnapshotAddParagraph       OpusPdfSnapshotAddRun             OpusPdfSnapshotBegin
    OpusPdfSnapshotExportDialog

### b4. `src/port/original/opus_original_startup_probe.cpp` — defines WinMain, deliberately not added (1 symbol)

    OpusX64TraceRibbon

This file is the WORD1 entry point on Windows (Unicode WinMain adapter). It
must become part of the macOS executable target, not the engine library.

## (c) Legacy .asm-only symbols with no C/C++ translation

**None.** Every remaining undefined symbol either is a Win32/Win16 API,
lives in one of the excluded files above, or is C/C++ runtime. All `C_*`
native thunks (C_RtfIn, C_LoadFont, C_FReplace, ...) resolved once RTFIN.C,
LOADFONT.C and EDIT.C were added; the previously undefined globals
(vpspl, vpspv, vsci, vwwClipboard, vmwClipboard, mpidrbbmi*, vbmiEmpty,
vdbmgDevice, dtickCaret, ftcMapDef, hszUserDict, lgcCur, ...) resolved with
SCREEN2.C/SYSCHG.C/CLIPBORD.C/FILE2.C.

## (d) Anything else / unknown

**None.**

## Category totals

| Category | Count |
|---|---|
| (a) Win32/Win16 API for backend | 362 |
| (a2) C runtime / C++ ABI | 13 |
| (b1) CLIPBRD2.C (excluded, small port) | 12 |
| (b2) GRSPEC.C (excluded, small port) | 12 |
| (b3) opus_modern_formats.cpp (excluded, OPC COM) | 13 |
| (b4) startup probe / WinMain (excluded) | 1 |
| (c) asm-only, untranslated | 0 |
| (d) unknown | 0 |
| **Total undefined after this pass** | **413** |
