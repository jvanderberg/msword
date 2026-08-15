#pragma once

/*
 * Internal state for the SDL2 backend of the Word macOS port.
 *
 * All Win32 "windows" are records in an in-process table drawing into one
 * shared 32-bit framebuffer surface; HWND/HDC/HGDIOBJ values are pointers
 * to the structs below (the shim's handle types are opaque pointers).
 */

#include <SDL.h>
#include <SDL_ttf.h>
#include <windows.h>

/* Private synchronous message used by the macOS drop bridge. lParam is an
 * absolute UTF-8 host path valid for the duration of SendMessage. */
#define WM_OPUS_OPEN_DROPPED_FILE (WM_APP + 0x352)

#ifdef __cplusplus
extern "C" {
#endif

/* ---- handle tags ------------------------------------------------------- */

#define WB_MAGIC_WINDOW 0x574E4457u /* 'WNDW' */
#define WB_MAGIC_DC 0x57424443u     /* 'WBDC' */
#define WB_MAGIC_GDI 0x57424F42u    /* 'WBOB' */

typedef enum WBObjType {
    WB_OBJ_PEN = 1,
    WB_OBJ_BRUSH,
    WB_OBJ_FONT,
    WB_OBJ_BITMAP,
    WB_OBJ_ICON
} WBObjType;

typedef struct WBGdiObj {
    unsigned magic; /* WB_MAGIC_GDI */
    WBObjType type;
    int stock; /* stock objects are never freed */
    /* pen */
    int pen_style;
    int pen_width;
    COLORREF color; /* pen or brush color */
    /* brush */
    int brush_null;             /* NULL_BRUSH / hollow */
    struct WBGdiObj *pattern;   /* owned pattern-brush bitmap copy, or NULL */
    /* font */
    LOGFONT lf;
    /* bitmap */
    SDL_Surface *surface; /* owned, for WB_OBJ_BITMAP */
} WBGdiObj;

#define WB_DC_SAVE_MAX 16

typedef struct WBDCState {
    WBGdiObj *pen, *brush, *font, *bitmap;
    COLORREF text_color, bk_color;
    int bk_mode, rop2, stretch_mode;
    DWORD mapper_flags;
    SDL_Rect clip; /* in target-surface coordinates */
    int org_x, org_y;
    int pos_x, pos_y; /* current position for MoveTo/LineTo */
    int map_mode;
    int window_org_x, window_org_y, window_ext_x, window_ext_y;
    int viewport_org_x, viewport_org_y, viewport_ext_x, viewport_ext_y;
} WBDCState;

typedef struct WBDC {
    unsigned magic; /* WB_MAGIC_DC */
    int is_screen;  /* target is the shared framebuffer */
    struct WBWindow *hwnd; /* for GetDC/BeginPaint DCs, may be NULL */
    SDL_Surface *target;   /* screen surface or selected bitmap surface */
    WBDCState s;
    WBDCState saved[WB_DC_SAVE_MAX];
    int save_count;
    /* Adjacent Word style runs are emitted separately. Legacy layout can
     * place the following run before a trailing space's raster cell when a
     * substituted macOS font is wider than the original printer metric. */
    int text_space_valid, text_space_y, text_space_end;
    int text_space_logical_end;
    /* Printer DCs render a complete page through the software GDI. */
    int is_printer;
    int print_band_active;
} WBDC;

#define WB_WND_TEXT_MAX 260

typedef struct WBWindow {
    unsigned magic; /* WB_MAGIC_WINDOW */
    /* Per-window extra data (WNDCLASS cbWndExtra); Word stores heap handles
     * here (Get/SetWindowLong with byte offsets >= 0). */
    LONG_PTR extra[8];
    struct WBWindow *next; /* creation-order list */
    struct WBWindow *parent;
    struct WBWndClass *cls;
    WNDPROC wndproc;
    DWORD style, ex_style;
    int id;
    RECT rect; /* screen coordinates; client == window (no nonclient area) */
    int visible;
    int enabled;
    LONG_PTR userdata;
    char text[WB_WND_TEXT_MAX];
    int dirty;
    RECT dirty_rect; /* screen coordinates */
    int erase_pending;
    int destroyed;
    struct WBMenu *sysmenu; /* lazily created per-window system menu */
    struct WBMenu *menu;    /* menu bar set via SetMenu, or NULL */
} WBWindow;

typedef struct WBWndClass {
    struct WBWndClass *next;
    char name[64];
    UINT style;
    WNDPROC wndproc;
    HBRUSH background;
} WBWndClass;

typedef struct WBTimer {
    WBWindow *hwnd;
    UINT_PTR id;
    UINT elapse;
    TIMERPROC proc;
    Uint32 next_due;
    int active;
} WBTimer;

#define WB_TIMER_MAX 32
#define WB_QUEUE_MAX 1024

typedef struct WBCaret {
    WBWindow *hwnd;
    int w, h, x, y;
    int exists, shown;
} WBCaret;

typedef struct WBState {
    int initialized;
    int headless;
    SDL_Window *window;
    SDL_Surface *screen; /* SDL_PIXELFORMAT_RGBA32 framebuffer */
    int screen_w, screen_h;
    /* Physical pixels per Win32 logical pixel for the shared screen DC.
     * Memory DCs remain 1x. */
    int render_scale;
    int minimized; /* SDL top-level minimization state */
    WBWindow *windows;   /* creation-order singly linked list */
    WBWndClass *classes;
    WBWindow *focus, *capture, *active;
    int cursor_x, cursor_y; /* screen coordinates, including synthetic input */
    MSG queue[WB_QUEUE_MAX];
    int q_head, q_tail;
    int quit_posted;
    int quit_code;
    WBTimer timers[WB_TIMER_MAX];
    WBCaret caret;
    int wait_idle_pending;
    Uint32 wait_idle_since;       /* tick when wait_idle was requested */
    Uint32 wait_idle_clean_since; /* tick when queue+windows first went clean */
    int present_dirty;
    /* Cocoa can enqueue hundreds of one-pixel resize notifications while
     * its bottom-corner tracking loop owns the main run loop.  Remember the
     * newest native size and limit the expensive Word relayout/full repaint
     * path to display cadence. */
    int live_resize_w, live_resize_h;
    Uint32 live_resize_last_tick;
    int live_resize_tick_valid;
} WBState;

extern WBState g_wb;

/* ---- shared helpers ---------------------------------------------------- */

void WBEnsureInit(void);
SDL_Surface *WBScreen(void);
int WBRenderScale(const WBDC *dc);
Uint32 WBMapColor(SDL_Surface *s, COLORREF c);
int WBIsWindowHandle(HANDLE h);
WBWindow *WBWindowFromHandle(HWND h); /* NULL if invalid/destroyed */
WBDC *WBDCFromHandle(HDC h);

static inline int WBLogicalX(const WBDC *dc, int x) {
    if (dc->s.map_mode == MM_ANISOTROPIC && dc->s.window_ext_x != 0)
        return dc->s.org_x + dc->s.viewport_org_x +
            (int)(((long long)x - dc->s.window_org_x) * dc->s.viewport_ext_x /
                  dc->s.window_ext_x);
    return dc->s.org_x + x;
}
static inline int WBLogicalY(const WBDC *dc, int y) {
    if (dc->s.map_mode == MM_ANISOTROPIC && dc->s.window_ext_y != 0)
        return dc->s.org_y + dc->s.viewport_org_y +
            (int)(((long long)y - dc->s.window_org_y) * dc->s.viewport_ext_y /
                  dc->s.window_ext_y);
    return dc->s.org_y + y;
}
static inline int WBLogicalDX(const WBDC *dc, int dx) {
    if (dc->s.map_mode == MM_ANISOTROPIC && dc->s.window_ext_x != 0)
        return (int)((long long)dx * dc->s.viewport_ext_x / dc->s.window_ext_x);
    return dx;
}
static inline int WBLogicalDY(const WBDC *dc, int dy) {
    if (dc->s.map_mode == MM_ANISOTROPIC && dc->s.window_ext_y != 0)
        return (int)((long long)dy * dc->s.viewport_ext_y / dc->s.window_ext_y);
    return dy;
}
WBGdiObj *WBObjFromHandle(HGDIOBJ h);

/* Low-4GB arena for handle-bearing structs (Win64 handles fit in 32 bits;
 * the engine truncates them through implicit-int K&R declarations). */
void *WBLowAlloc(size_t size);
void *WBHandleEncode(void *ptr);
void *WBHandleDecode(void *handle);
void WBHandleRelease(void *ptr);
void WBLowFree(void *block);
WBWndClass *WBFindClass(const char *name);
WBWndClass *WBRegisterClass(const char *name, UINT style, WNDPROC proc,
                            HBRUSH background);
/* Built-in USER control classes (wb_controls.c). */
void WBRegisterBuiltinControls(void);
/* Escape pressed while a combo dropdown popup is open: close-and-cancel
 * (sends CBN_KILLFOCUS like click-outside).  Returns 1 if one was closed. */
int WBComboCancelDropdown(void);

/* Effective-visibility (self and ancestors) */
int WBWindowVisible(const WBWindow *w);
/* True when a later/topmost sibling family completely covers the pending
 * paint rectangle. The dirty state is retained for a later exposure. */
int WBWindowFullyOccluded(const WBWindow *w);
/* Deepest visible window containing screen point, or NULL. */
WBWindow *WBHitTest(int x, int y);
/* A non-composited popup/hidden/destroyed window stopped covering this
 * screen-space rectangle. Invalidate every visible layer which contributes
 * to it so the retained framebuffer is rebuilt bottom-to-top. */
void WBExposeRect(const RECT *screen_rect);

/* DC construction (screen DC clipped to a window, or memory DC). */
WBDC *WBCreateScreenDC(WBWindow *w);
void WBDestroyDC(WBDC *dc);

/* Native macOS printing bridge (wb_print.m). */
void WBMacPrintPaperPixels(int *width, int *height);
void WBMacPrintBegin(const char *title);
void WBMacPrintAddPage(const void *rgba, int width, int height, int pitch);
int WBMacPrintEnd(void);
void WBMacPrintAbort(void);
int WBMacRunPageLayout(void);
/* Installed-font discovery and LOGFONT family/style resolution (wb_fonts.m).
 * Family names use LOGFONTA's Windows-1252 encoding; paths are UTF-8. */
int WBMacFontFamilyCount(void);
int WBMacFontFamilyAt(int index, char *name, size_t name_size,
                      BYTE *pitch_and_family);
int WBMacResolveFont(const char *family, int bold, int italic,
                     char *path, size_t path_size,
                     int *native_bold, int *native_italic);
int WBGdiObjectIsSelected(const WBGdiObj *object);
/* Shift live cached DCs of w and its descendants after a window move. */
void WBRebaseWindowDCs(WBWindow *w, int dx, int dy);

/* Message queue */
int WBPostMessage(WBWindow *w, UINT msg, WPARAM wp, LPARAM lp);
int WBQueueEmpty(void);
void WBQueuePurgeWindow(HWND hwnd);

/* Pump one iteration of SDL + driver + timers; present if needed.
 * block!=0 waits a few ms when nothing happened. */
void WBPumpOnce(int block);
void WBPresent(void);
/* Scale the logical framebuffer into a window backing surface and optionally
 * composite the logical caret. Exposed for the headless Retina regression. */
int WBPresentToSurface(SDL_Surface *destination, int draw_caret);

/* Live-window resize (SDL resized/size-changed or driver "resize"): recreate
 * the framebuffer, resize the top-level OpusApp window (WM_SIZE), refresh
 * cached screen DCs, and synchronously paint/present the resized frame.
 * No-op when headless (goldens stay 1024x768). */
void WBResizeScreen(int w, int h);
/* Record a native live-resize observation. Returns nonzero when the caller
 * should relay it immediately; the queued SDL handler always flushes the
 * latest observation so the release frame is exact. */
int WBNoteLiveResize(int w, int h, Uint32 now);
int WBIsLatestLiveResize(int w, int h);
/* Validate/canonicalize a Finder/SDL file drop and send it through Word's
 * ordinary document-open implementation. Exposed for the backend selftest. */
int WBOpenDroppedFile(const char *path);

/* Menu bar rendering (wb_menu.c). Draws the classic Win3.x bar strip at the
 * top of w's rect if w has a menu; no-op otherwise. */
#define WB_MENU_BAR_H 19
void WBDrawMenuBarForWindow(struct WBWindow *w);
/* Headed macOS builds publish the HMENU model through AppKit's process-wide
 * menu bar. Headless runs deliberately retain the framebuffer menu so the
 * deterministic harness can exercise the legacy tracker. */
int WBUseNativeMenu(void);
void WBMacNativeMenuSet(struct WBWindow *owner, struct WBMenu *menu);
void WBMacNativeMenuSync(void);
int WBMacNativeMenuSnapshot(char *json, size_t capacity);
int WBMacNativeMenuInvokePath(const char *path);
/* Decode+validate an HMENU (NULL if invalid). */
struct WBMenu *WBMenuResolve(HMENU h);
/* Nonclient menu-bar height of w (0 for children / menu-less windows).
 * The client area of a menued top-level window starts below the bar. */
static inline int WBMenuBarHeight(const WBWindow *w) {
    return (w != NULL && w->menu != NULL && (w->style & WS_CHILD) == 0)
               ? (WBUseNativeMenu() ? 0 : WB_MENU_BAR_H)
               : 0;
}

/* Menu mouse tracking (wb_menu.c). Coordinates are screen coordinates.
 * WBMenuTrackBegin opens the popup for the bar item under screen_x (sends
 * WM_INITMENU/WM_INITMENUPOPUP synchronously). While active, ALL mouse
 * input must be routed to WBMenuTrackHandleMouse (returns 1 = consumed).
 * Selecting an enabled item restores the pixels under the popup and posts
 * WM_COMMAND to the owner window. */
int WBMenuTrackActive(void);
void WBMenuTrackBegin(struct WBWindow *w, int screen_x);
int WBMenuTrackHandleMouse(UINT msg, int x, int y);
void WBMenuTrackCancel(void);
/* Keyboard access: Alt tap (ch == 0) or Alt+mnemonic (ch = lowercase char)
 * activates; WBMenuTrackHandleKey consumes keys while tracking is active. */
void WBMenuKeyboardActivate(struct WBWindow *w, int ch);
int WBMenuTrackHandleKey(int vk);

/* True while the backend common file dialog owns its nested modal message
 * loop. Word's outer FIdle loop cannot run until that dialog closes. */
int WBCommonDialogActive(void);

/* Native macOS pasteboard image bridge (wb_clipboard.m).  The byte buffer
 * returned by WBMacPasteboardCopyDIB is malloc-owned by the caller. */
int WBMacPasteboardChangeCount(void);
unsigned char *WBMacPasteboardCopyDIB(size_t *size);
int WBMacPasteboardWriteDIB(const void *bytes, size_t size);
void WBMacPasteboardClear(void);

/* Dump the framebuffer as a 24-bit BMP; returns 1 on success. */
int WBScreenshot(const char *path);

/* Fonts (wb_text.c) */
TTF_Font *WBResolveFont(const WBGdiObj *font_obj); /* never NULL after init */
void WBDrawTextRun(WBDC *dc, int x, int y, const char *utf8, int nbytes,
                   const RECT *opaque_rect, UINT eto_options);
int WBMeasureText(WBDC *dc, const char *utf8, int nbytes, SIZE *out);

/* Input (wb_input.c): translate SDL/driver events into posted messages. */
void WBHandleSDLEvent(const SDL_Event *ev);
/* Queue-synchronous key state: called when a WM_KEYDOWN/WM_KEYUP is removed
 * from the queue so GetKeyState reflects state as of the message being
 * processed (Word checks modifiers with GetKeyState during key dispatch). */
void WBKeyStateDequeue(UINT message, WPARAM vk);
void WBHandleDriverEvent(void *driver_event /* WordDriverEvent* */);
/* Word clears selCur.fHidden and selCur.fUpdateRibbon as its FIdle display
 * work completes. The driver uses those product-level states to settle
 * multi-stage commands and formatting controls. */
int WBDriverEngineSettled(void);

/* Process-local legacy hook chain (Win16 SetWindowsHook API). */
LRESULT WBDispatchHook(int type, int code, WPARAM wParam, LPARAM lParam);

/* Rect helpers (internal; the exported Win32 ones live in the stub layer
 * unless implemented here). */
static inline int WBRectIntersect(RECT *out, const RECT *a, const RECT *b) {
    RECT r;
    r.left = a->left > b->left ? a->left : b->left;
    r.top = a->top > b->top ? a->top : b->top;
    r.right = a->right < b->right ? a->right : b->right;
    r.bottom = a->bottom < b->bottom ? a->bottom : b->bottom;
    if (r.left >= r.right || r.top >= r.bottom) {
        out->left = out->top = out->right = out->bottom = 0;
        return 0;
    }
    *out = r;
    return 1;
}

#ifdef __cplusplus
}
#endif
