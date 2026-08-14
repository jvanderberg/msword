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
#include <stdlib.h>
#include <string.h>
#include <mach/mach.h>
#include <sys/sysctl.h>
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
/* Win16 callers routinely pass src == dst (in-place normalization); the
 * OEM and ANSI sets are treated as identical here, so only copy when the
 * buffers differ (memmove: they may also overlap). */
WEAK void AnsiToOem(LPCSTR src, LPSTR dst) {
    if (src != dst) memmove(dst, src, strlen(src) + 1);
}
WEAK void OemToAnsi(LPCSTR src, LPSTR dst) {
    if (src != dst) memmove(dst, src, strlen(src) + 1);
}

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

/* Dummy handles must be dereferenceable: the backend validates handles by
 * reading a magic field, so point them at zeroed memory (magic 0 -> the
 * backend cleanly rejects them instead of faulting). */
static char g_dummy_handles[256][32];
static int g_next_dummy_handle;

#define STUBH(name)                                                     \
    WEAK intptr_t name() {                                              \
        LOG_ONCE();                                                     \
        return (intptr_t)&g_dummy_handles[g_next_dummy_handle++ & 255]; \
    }

STUBH(CreateMetaFile)

WEAK HANDLE LoadImage(HINSTANCE instance, LPCSTR name, UINT type, int cx,
                      int cy, UINT flags) {
    (void)instance; (void)name; (void)type; (void)cx; (void)cy; (void)flags;
    LOG_ONCE();
    return (HANDLE)&g_dummy_handles[g_next_dummy_handle++ & 255];
}
WEAK HANDLE LoadImageA(HINSTANCE instance, LPCSTR name, UINT type, int cx,
                       int cy, UINT flags) {
    return LoadImage(instance, name, type, cx, cy, flags);
}

#define DUMMY_HANDLE() ((void *)&g_dummy_handles[g_next_dummy_handle++ & 255])

WEAK HCURSOR CreateCursor(HINSTANCE inst, int xhot, int yhot, int w, int h,
                          const void *am, const void *xm) {
    /* Silent: cursor visuals are SDL-level; headless doesn't need them. */
    (void)inst; (void)xhot; (void)yhot; (void)w; (void)h; (void)am; (void)xm;
    return (HCURSOR)DUMMY_HANDLE();
}
WEAK HICON CreateIcon(HINSTANCE inst, int w, int h, BYTE planes, BYTE bpp,
                      const BYTE *ab, const BYTE *xb) {
    (void)inst; (void)w; (void)h; (void)planes; (void)bpp; (void)ab; (void)xb;
    LOG_ONCE(); return (HICON)DUMMY_HANDLE();
}
WEAK HRGN CreateRectRgn(int l, int t, int r, int b) {
    (void)l; (void)t; (void)r; (void)b;
    LOG_ONCE(); return (HRGN)DUMMY_HANDLE();
}
WEAK HBITMAP CreateDIBitmap(HDC hdc, const void *hdr, DWORD init,
                            const void *bits, const void *bmi, UINT usage) {
    (void)hdc; (void)hdr; (void)init; (void)bits; (void)bmi; (void)usage;
    LOG_ONCE(); return (HBITMAP)DUMMY_HANDLE();
}
WEAK HANDLE LoadLibraryA(LPCSTR name) { (void)name; LOG_ONCE(); return NULL; }
WEAK HWND FindWindowA(LPCSTR c, LPCSTR t) { (void)c; (void)t; LOG_ONCE(); return NULL; }
WEAK HWND GetTopWindow(HWND h) { (void)h; LOG_ONCE(); return NULL; }
WEAK HWND WindowFromPoint(POINT p) { (void)p; LOG_ONCE(); return NULL; }
WEAK HANDLE GetClipboardData(UINT f) { (void)f; LOG_ONCE(); return NULL; }
/* No hook dispatch in this backend; hand back a dummy non-NULL "hook"
 * so installation looks successful.  Trace-only logging. */
WEAK FARPROC SetWindowsHook(int t, FARPROC p) {
    (void)t; (void)p;
    static int logged;
    if (!logged && getenv("WB_TRACE") != NULL) {
        logged = 1;
        fprintf(stderr, "[stub2] SetWindowsHook (dummy hook)\n");
    }
    return (FARPROC)DUMMY_HANDLE();
}
WEAK LRESULT DefHookProc(int c, WPARAM w, LPARAM l, FARPROC *n) {
    (void)c; (void)w; (void)l; (void)n; LOG_ONCE(); return 0;
}
WEAK HANDLE GlobalWire(HGLOBAL m) { LOG_ONCE(); return (HANDLE)m; }

WEAK HICON LoadIcon(HINSTANCE instance, LPCSTR name) {
    (void)instance; (void)name;
    LOG_ONCE();
    return (HICON)(void *)&g_dummy_handles[g_next_dummy_handle++ & 255];
}
WEAK HICON LoadIconA(HINSTANCE instance, LPCSTR name) {
    return LoadIcon(instance, name);
}

/* CreateDC/CreateIC("DISPLAY", ...): the engine measures screen fonts and
 * metrics through these; hand out a real backend memory DC so SelectObject
 * and text metrics work on it. */
/* Backend creators not declared in the shim header. */
extern HBITMAP CreateBitmap(int width, int height, UINT planes, UINT bpp,
                            const void *bits);

/* Indirect creators: unpack and forward to the real backend creators. */
WEAK HBITMAP CreateBitmapIndirect(const struct tagBITMAP *bm) {
    return CreateBitmap((int)bm->bmWidth, (int)bm->bmHeight,
                        (UINT)bm->bmPlanes, (UINT)bm->bmBitsPixel,
                        bm->bmBits);
}
WEAK HPEN CreatePenIndirect(const LOGPEN *lp) {
    return CreatePen((int)lp->lopnStyle, (int)lp->lopnWidth.x, lp->lopnColor);
}

WEAK HDC CreateDC(LPCSTR driver, LPCSTR device, LPCSTR port, const void *init) {
    (void)driver; (void)device; (void)port; (void)init;
    return CreateCompatibleDC(NULL);
}
WEAK HDC CreateIC(LPCSTR driver, LPCSTR device, LPCSTR port, const void *init) {
    (void)driver; (void)device; (void)port; (void)init;
    return CreateCompatibleDC(NULL);
}

/* ---- log-once zero stubs (K&R: accept any arguments) ------------------- */

#define STUB0(name)                        \
    WEAK intptr_t name() {                 \
        LOG_ONCE();                        \
        return 0;                          \
    }

STUB0(AddFontResource)
STUB0(AnyPopup)
STUB0(CloseClipboard)
STUB0(CloseMetaFile)
STUB0(CombineRgn)
STUB0(DeleteMetaFile)
WEAK BOOL DestroyIcon(HICON icon) {
    (void)icon; LOG_ONCE(); return FALSE;
}
WEAK BOOL DrawIconEx(HDC hdc, int x, int y, HICON icon, int cx, int cy,
                     UINT step, HBRUSH brush, UINT flags) {
    (void)hdc; (void)x; (void)y; (void)icon; (void)cx; (void)cy;
    (void)step; (void)brush; (void)flags; LOG_ONCE(); return FALSE;
}
STUB0(EmptyClipboard)
STUB0(EnableMenuItem)
STUB0(EndMenu)
STUB0(EnumClipboardFormats)
STUB0(EnumMetaFile)
STUB0(EnumWindows)
STUB0(Escape)
STUB0(FillRgn)
STUB0(FlashWindow)
STUB0(GetBitmapBits)
STUB0(GetBkColor)
STUB0(GetCaretBlinkTime)
STUB0(GetCharWidth)
STUB0(GetClipboardFormatName)
STUB0(GetClipboardOwner)
STUB0(GetDoubleClickTime)
STUB0(GetInputState)
STUB0(GetMenuString)
STUB0(GetMessageTime)
STUB0(GetObject)
STUB0(GetTextColor)
STUB0(GetTextFace)
STUB0(GetUpdateRect)
STUB0(GlobalCompact)
WEAK BOOL GlobalMemoryStatusEx(LPMEMORYSTATUSEX status) {
    uint64_t total = 0;
    size_t total_size = sizeof(total);
    vm_size_t page_size = 0;
    vm_statistics64_data_t vm = {0};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (status == NULL || status->dwLength < sizeof(*status) ||
        sysctlbyname("hw.memsize", &total, &total_size, NULL, 0) != 0 ||
        host_page_size(mach_host_self(), &page_size) != KERN_SUCCESS ||
        host_statistics64(mach_host_self(), HOST_VM_INFO64,
                          (host_info64_t)&vm, &count) != KERN_SUCCESS) {
        return FALSE;
    }
    const uint64_t available =
        (uint64_t)(vm.free_count + vm.inactive_count) * page_size;
    status->ullTotalPhys = total;
    status->ullAvailPhys = available;
    status->ullTotalPageFile = total;
    status->ullAvailPageFile = available;
    status->ullTotalVirtual = total;
    status->ullAvailVirtual = available;
    status->ullAvailExtendedVirtual = 0;
    status->dwMemoryLoad = total == 0 ? 0 :
        (DWORD)(((total - (available < total ? available : total)) * 100) /
                total);
    return TRUE;
}
STUB0(GrayString)
STUB0(InSendMessage)
STUB0(InvertRgn)
STUB0(IsClipboardFormatAvailable)
WEAK BOOL IsIconic(HWND hwnd) { (void)hwnd; LOG_ONCE(); return FALSE; }
STUB0(OpenClipboard)
STUB0(OpenIcon)
/* Wide-char window text: STRONG so they override the zero stubs in
 * win32_stubs.c.  The SDM runtime's ValGetTmc reads the ribbon combo text
 * through the W APIs to convert it to a property value; zero stubs made
 * every un-touched ribbon combo read back as value 0 (e.g. committing a
 * Font pick also applied hps 0). */
int GetWindowTextLengthW(HWND hwnd) { return GetWindowTextLengthA(hwnd); }
int GetWindowTextW(HWND hwnd, LPWSTR out, int max) {
    char buf[512];
    int n, i;
    if (out == NULL || max <= 0) {
        return 0;
    }
    n = GetWindowTextA(hwnd, buf, max < (int)sizeof(buf) ? max : (int)sizeof(buf));
    for (i = 0; i < n && i < max - 1; ++i) {
        out[i] = (wchar_t)(unsigned char)buf[i];
    }
    out[i] = 0;
    return i;
}

/* Ribbon/SDM diagnostic trace: stderr when WB_TRACE_RIBBON is set. */
WEAK intptr_t OpusX64TraceRibbon(const char *stage, int message, int tmc,
                                 int a, int b, long cp_first, long cp_lim,
                                 int ins) {
    if (getenv("WB_TRACE_RIBBON") != NULL) {
        fprintf(stderr, "[ribbon] %s msg=%d tmc=%d a=%d b=%d sel=%ld,%ld ins=%d\n",
                stage != NULL ? stage : "", message, tmc, a, b, cp_first,
                cp_lim, ins);
    }
    return 0;
}
STUB0(PlayMetaFileRecord)
STUB0(RtlCaptureStackBackTrace)
STUB0(ScrollDC)
STUB0(ScrollWindow)
STUB0(SetBitmapBits)
STUB0(SetClipboardData)
WEAK BOOL SetCursorPos(int x, int y) {
    (void)x;
    (void)y;
    LOG_ONCE();
    return FALSE;
}
STUB0(SetMapMode)
STUB0(SetMenu)
STUB0(SetRectRgn)
STUB0(SetScrollPos)
STUB0(SetScrollRange)
STUB0(SetSwapAreaSize)
WEAK BOOL UnhookWindowsHook(int type, FARPROC proc) {
    (void)type;
    (void)proc;
    LOG_ONCE();
    return FALSE;
}
STUB0(ValidateRect)

/* Silent no-ops: cursor show-count and window-rect adjustment (client ==
 * window rect in this backend, so AdjustWindowRect is the identity). */
WEAK int ShowCursor(BOOL show) {
    static int count;
    count += show ? 1 : -1;
    return count;
}
WEAK BOOL AdjustWindowRect(RECT *rc, DWORD style, BOOL menu) {
    (void)rc; (void)style; (void)menu;
    return TRUE;
}

/* Yield: called from the engine's idle loops (OurYield/quit paths); a real
 * silent no-op — cooperative multitasking has no meaning here, and logging
 * would spam every idle pass. */
WEAK BOOL Yield(void) { return TRUE; }
