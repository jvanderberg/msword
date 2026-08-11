/*
 * Second weak-stub layer: the Win16-era API names the engine calls through
 * implicit declarations (never prototyped in the shim header). Small real
 * implementations where behavior matters (charset helpers, rect geometry,
 * atoms, unsuffixed->A forwarders); log-once zero stubs for the rest.
 *
 * Stubs use unprototyped K&R definitions on purpose: the callers are
 * implicit declarations, so any argument list must be accepted.
 */

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#define WEAK __attribute__((weak))

#define LOG_ONCE()                                            \
    do {                                                      \
        static int logged;                                    \
        if (!logged) {                                        \
            logged = 1;                                       \
            fprintf(stderr, "[stub2] %s\n", __func__);        \
        }                                                     \
    } while (0)

/* ---- charset helpers (Win16 semantics) -------------------------------- */

/* AnsiUpper/AnsiLower: if the high bits are zero the argument is a single
 * character, else a NUL-terminated string modified in place. */
WEAK LPSTR AnsiUpper(LPSTR text) {
    if ((uintptr_t)text <= 0xff) {
        return (LPSTR)(uintptr_t)toupper((int)(uintptr_t)text);
    }
    for (LPSTR p = text; *p; ++p) *p = (CHAR)toupper((unsigned char)*p);
    return text;
}

WEAK LPSTR AnsiLower(LPSTR text) {
    if ((uintptr_t)text <= 0xff) {
        return (LPSTR)(uintptr_t)tolower((int)(uintptr_t)text);
    }
    for (LPSTR p = text; *p; ++p) *p = (CHAR)tolower((unsigned char)*p);
    return text;
}

WEAK LPSTR CharLowerA(LPSTR text) { return AnsiLower(text); }
WEAK LPSTR AnsiNext(LPCSTR p) { return (LPSTR)(*p ? p + 1 : p); }
WEAK LPSTR AnsiPrev(LPCSTR start, LPCSTR p) {
    (void)start;
    return (LPSTR)(p > start ? p - 1 : p);
}
WEAK void AnsiToOem(LPCSTR src, LPSTR dst) { strcpy(dst, src); }
WEAK void OemToAnsi(LPCSTR src, LPSTR dst) { strcpy(dst, src); }

/* ---- rect geometry ----------------------------------------------------- */

WEAK BOOL SetRect(RECT *rc, int l, int t, int r, int b) {
    rc->left = l; rc->top = t; rc->right = r; rc->bottom = b;
    return TRUE;
}
WEAK BOOL InflateRect(RECT *rc, int dx, int dy) {
    rc->left -= dx; rc->right += dx; rc->top -= dy; rc->bottom += dy;
    return TRUE;
}
WEAK BOOL UnionRect(RECT *out, const RECT *a, const RECT *b) {
    out->left = a->left < b->left ? a->left : b->left;
    out->top = a->top < b->top ? a->top : b->top;
    out->right = a->right > b->right ? a->right : b->right;
    out->bottom = a->bottom > b->bottom ? a->bottom : b->bottom;
    return TRUE;
}

/* ---- atoms ------------------------------------------------------------- */

#define ATOM_MAX 64
static char g_atoms[ATOM_MAX][64];

WEAK ATOM GlobalAddAtom(LPCSTR name) {
    int i, free_slot = -1;
    if (name == NULL) return 0;
    for (i = 0; i < ATOM_MAX; ++i) {
        if (g_atoms[i][0] && strcasecmp(g_atoms[i], name) == 0)
            return (ATOM)(0xC000 + i);
        if (!g_atoms[i][0] && free_slot < 0) free_slot = i;
    }
    if (free_slot < 0) return 0;
    snprintf(g_atoms[free_slot], sizeof(g_atoms[0]), "%s", name);
    return (ATOM)(0xC000 + free_slot);
}
WEAK ATOM GlobalFindAtom(LPCSTR name) {
    for (int i = 0; i < ATOM_MAX; ++i)
        if (g_atoms[i][0] && name && strcasecmp(g_atoms[i], name) == 0)
            return (ATOM)(0xC000 + i);
    return 0;
}
WEAK ATOM GlobalDeleteAtom(ATOM atom) {
    int i = (int)atom - 0xC000;
    if (i >= 0 && i < ATOM_MAX) g_atoms[i][0] = '\0';
    return 0;
}
WEAK UINT GlobalGetAtomName(ATOM atom, LPSTR out, int size) {
    int i = (int)atom - 0xC000;
    if (i < 0 || i >= ATOM_MAX || !g_atoms[i][0]) return 0;
    snprintf(out, (size_t)size, "%s", g_atoms[i]);
    return (UINT)strlen(out);
}

/* Registered clipboard formats share the atom table; STRONG so it
 * overrides the zero-returning weak stub in win32_stubs.c (startup fails
 * on a 0 format id). */
UINT RegisterClipboardFormatA(LPCSTR name) {
    return (UINT)GlobalAddAtom(name);
}

WEAK UINT RegisterWindowMessage(LPCSTR name) {
    (void)name;
    static UINT next = 0xC000;
    return next++;
}

/* ---- unsuffixed -> A forwarders (backend provides the A symbols) ------- */

WEAK int MessageBox(HWND h, LPCSTR t, LPCSTR c, UINT u) {
    return MessageBoxA(h, t, c, u);
}
WEAK HCURSOR LoadCursor(HINSTANCE inst, LPCSTR name) {
    return LoadCursorA(inst, name);
}
WEAK int GetClassName(HWND h, LPSTR out, int max) {
    return GetClassNameA(h, out, max);
}
WEAK int GetWindowText(HWND h, LPSTR out, int max) {
    return GetWindowTextA(h, out, max);
}
WEAK BOOL SetWindowText(HWND h, LPCSTR text) { return SetWindowTextA(h, text); }
WEAK LONG_PTR GetWindowLongPtr(HWND h, int i) { return GetWindowLongPtrA(h, i); }
WEAK LONG_PTR SetWindowLongPtr(HWND h, int i, LONG_PTR v) {
    return SetWindowLongPtrA(h, i, v);
}
WEAK LONG GetWindowLong(HWND h, int i) { return (LONG)GetWindowLongPtrA(h, i); }
WEAK LONG SetWindowLong(HWND h, int i, LONG v) {
    return (LONG)SetWindowLongPtrA(h, i, v);
}
WEAK WORD GetWindowWord(HWND h, int i) { return (WORD)GetWindowLongPtrA(h, i); }
WEAK WORD SetWindowWord(HWND h, int i, WORD v) {
    return (WORD)SetWindowLongPtrA(h, i, v);
}

/* ---- handle-returning creators: dummy unique handles ------------------- */
/* Startup treats NULL as failure; hand out distinct opaque values that are
 * only ever passed back to other stubs (SetCursor, DrawIconEx, ...). */

static intptr_t g_next_dummy_handle = 0x51000;

#define STUBH(name)                                            \
    WEAK intptr_t name() {                                     \
        LOG_ONCE();                                            \
        return g_next_dummy_handle += 16;                      \
    }

STUBH(CreateCursor)
STUBH(CreateIcon)
STUBH(CreateMenu)
STUBH(CreateDC)
STUBH(CreateIC)
STUBH(CreateMetaFile)
STUBH(CreateRectRgn)
STUBH(CreateBitmapIndirect)
STUBH(CreatePenIndirect)
STUBH(CreateDIBitmap)
STUBH(LoadIcon)
STUBH(LoadImage)
STUBH(GetSystemMenu)

/* ---- log-once zero stubs (K&R: accept any arguments) ------------------- */

#define STUB0(name)                        \
    WEAK intptr_t name() {                 \
        LOG_ONCE();                        \
        return 0;                          \
    }

STUB0(AddFontResource)
STUB0(AdjustWindowRect)
STUB0(AnyPopup)
STUB0(BringWindowToTop)
STUB0(CloseClipboard)
STUB0(CloseMetaFile)
STUB0(CombineRgn)
STUB0(DefHookProc)
STUB0(DeleteMetaFile)
STUB0(DestroyIcon)
STUB0(DrawIconEx)
STUB0(EmptyClipboard)
STUB0(EnableMenuItem)
STUB0(EndMenu)
STUB0(EnumClipboardFormats)
STUB0(EnumFontsA)
STUB0(EnumMetaFile)
STUB0(EnumWindows)
STUB0(Escape)
STUB0(FillRgn)
STUB0(FindWindow)
STUB0(FlashWindow)
STUB0(GetBitmapBits)
STUB0(GetBkColor)
STUB0(GetCaretBlinkTime)
STUB0(GetCharWidth)
STUB0(GetClipBox)
STUB0(GetClipboardData)
STUB0(GetClipboardFormatName)
STUB0(GetClipboardOwner)
STUB0(GetDoubleClickTime)
STUB0(GetInputState)
STUB0(GetKeyboardState)
STUB0(GetMenuString)
STUB0(GetMessageTime)
STUB0(GetNextWindow)
STUB0(GetObject)
STUB0(GetTextColor)
STUB0(GetTextFace)
STUB0(GetTopWindow)
STUB0(GetUpdateRect)
STUB0(GlobalCompact)
STUB0(GlobalMemoryStatusEx)
STUB0(GlobalWire)
STUB0(GrayString)
STUB0(InSendMessage)
STUB0(InvertRgn)
STUB0(IsClipboardFormatAvailable)
STUB0(IsIconic)
STUB0(LoadLibrary)
STUB0(OpenClipboard)
STUB0(OpenIcon)
STUB0(OpusX64TraceRibbon)
STUB0(PlayMetaFileRecord)
STUB0(RtlCaptureStackBackTrace)
STUB0(ScrollDC)
STUB0(ScrollWindow)
STUB0(SetBitmapBits)
STUB0(SetClipboardData)
STUB0(SetCursorPos)
STUB0(SetMapMode)
STUB0(SetMapperFlags)
STUB0(SetMenu)
STUB0(SetRectRgn)
STUB0(SetScrollPos)
STUB0(SetScrollRange)
STUB0(SetSwapAreaSize)
STUB0(SetWindowsHook)
STUB0(ShowCursor)
STUB0(UnhookWindowsHook)
STUB0(ValidateRect)
STUB0(VkKeyScanA)
STUB0(WaitMessage)
STUB0(WindowFromPoint)
STUB0(Yield)
