/*
 * Window management for the SDL2 backend: one real SDL window (unless
 * WORD_HEADLESS=1), all Win32 windows as records drawing into a shared
 * framebuffer. Strong symbols here override the weak stub layer.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wb_internal.h"

#define WBH(p) ((HWND)WBHandleEncode((void *)(p)))
#include "../driver/bmp_write.h"
#include "../driver/word_driver.h"

WBState g_wb;

#define WB_DEFAULT_W 1024
#define WB_DEFAULT_H 768
#define WB_LIVE_RESIZE_INTERVAL_MS 33

/* ---- init / core helpers ---------------------------------------------- */

/* Cocoa runs its own tracking loop while the user drags a window edge.  SDL
 * queues resize events from that loop, but Word's ordinary PeekMessage pump
 * is not guaranteed to regain control until the drag ends.  Event watches
 * run when SDL adds the event, so relay interactive resizes at display
 * cadence.  Relaying every one-pixel notification allocates a Retina-sized
 * framebuffer and fully lays out and paints Word each time; that backlog is
 * the source of the slow, flashing bottom-corner drag.  The queued handler
 * flushes the newest size on release and discards superseded dimensions. */
static int WBLiveResizeEventWatch(void *userdata, SDL_Event *event) {
    (void)userdata;
    if (event != NULL && event->type == SDL_WINDOWEVENT &&
        (event->window.event == SDL_WINDOWEVENT_RESIZED ||
         event->window.event == SDL_WINDOWEVENT_SIZE_CHANGED) &&
        g_wb.window != NULL &&
        event->window.windowID == SDL_GetWindowID(g_wb.window)) {
        int w = (int)event->window.data1;
        int h = (int)event->window.data2;
        if (WBNoteLiveResize(w, h, SDL_GetTicks())) {
            WBResizeScreen(w, h);
            /* Measure the quiet interval from completion, not from the
             * beginning of a potentially expensive Word layout/paint. */
            g_wb.live_resize_last_tick = SDL_GetTicks();
        }
    }
    return 1;
}

int WBNoteLiveResize(int w, int h, Uint32 now) {
    g_wb.live_resize_w = w;
    g_wb.live_resize_h = h;
    if (!g_wb.live_resize_tick_valid ||
        (Sint32)(now - g_wb.live_resize_last_tick) >=
            WB_LIVE_RESIZE_INTERVAL_MS) {
        g_wb.live_resize_last_tick = now;
        g_wb.live_resize_tick_valid = 1;
        return 1;
    }
    return 0;
}

int WBIsLatestLiveResize(int w, int h) {
    return g_wb.live_resize_w == 0 || g_wb.live_resize_h == 0 ||
           (g_wb.live_resize_w == w && g_wb.live_resize_h == h);
}

void WBEnsureInit(void) {
    const char *env;
    if (g_wb.initialized) {
        return;
    }
    g_wb.initialized = 1;
    env = getenv("WORD_HEADLESS");
    g_wb.headless = env != NULL && env[0] == '1';
    if (g_wb.headless) {
        SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    }
    if (SDL_WasInit(SDL_INIT_VIDEO) == 0 && SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "wb: SDL_Init failed: %s\n", SDL_GetError());
    }
    g_wb.screen_w = WB_DEFAULT_W;
    g_wb.screen_h = WB_DEFAULT_H;
    g_wb.render_scale = 1;
    /* Built-in USER control classes (wb_controls.c): minimal Win3.x-style
     * STATIC/BUTTON/EDIT/COMBOBOX/LISTBOX implementations. */
    WBRegisterBuiltinControls();
    if (!g_wb.headless) {
        SDL_Surface *window_surface;
        g_wb.window = SDL_CreateWindow(
            "Microsoft Word", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
            g_wb.screen_w, g_wb.screen_h,
            SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        window_surface = g_wb.window != NULL
                             ? SDL_GetWindowSurface(g_wb.window)
                             : NULL;
        if (window_surface != NULL &&
            window_surface->w >= g_wb.screen_w &&
            window_surface->h >= g_wb.screen_h) {
            int sx = window_surface->w / g_wb.screen_w;
            int sy = window_surface->h / g_wb.screen_h;
            if (sx == sy && sx >= 1 && sx <= 4) {
                g_wb.render_scale = sx;
            }
        }
        SDL_AddEventWatch(WBLiveResizeEventWatch, NULL);
        SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
        SDL_StartTextInput();
    }
    env = getenv("WB_RENDER_SCALE");
    if (env != NULL) {
        int forced_scale = atoi(env);
        if (forced_scale >= 1 && forced_scale <= 4) {
            g_wb.render_scale = forced_scale;
        }
    }
    g_wb.screen = SDL_CreateRGBSurfaceWithFormat(
        0, g_wb.screen_w * g_wb.render_scale,
        g_wb.screen_h * g_wb.render_scale, 32, SDL_PIXELFORMAT_RGBA32);
    if (g_wb.screen != NULL) {
        /* Opaque physical framebuffer. Word still sees logical coordinates;
         * screen GDI maps them to render_scale-sized pixel cells. */
        SDL_SetSurfaceBlendMode(g_wb.screen, SDL_BLENDMODE_NONE);
        SDL_FillRect(g_wb.screen, NULL,
                     SDL_MapRGB(g_wb.screen->format, 255, 255, 255));
    }
    WordDriverInit();
}

SDL_Surface *WBScreen(void) {
    WBEnsureInit();
    return g_wb.screen;
}

int WBRenderScale(const WBDC *dc) {
    return dc != NULL && dc->is_screen && g_wb.render_scale > 1
               ? g_wb.render_scale
               : 1;
}

Uint32 WBMapColor(SDL_Surface *s, COLORREF c) {
    return SDL_MapRGB(s->format, GetRValue(c), GetGValue(c), GetBValue(c));
}

int WBIsWindowHandle(HANDLE h) {
    return h != NULL && *(unsigned *)h == WB_MAGIC_WINDOW;
}

WBWindow *WBWindowFromHandle(HWND h) {
    WBWindow *w = (WBWindow *)WBHandleDecode((void *)h);
    if (w == NULL || w->magic != WB_MAGIC_WINDOW || w->destroyed) {
        return NULL;
    }
    return w;
}

WBDC *WBDCFromHandle(HDC h) {
    WBDC *dc = (WBDC *)WBHandleDecode((void *)h);
    if (dc == NULL || dc->magic != WB_MAGIC_DC) {
        return NULL;
    }
    return dc;
}

WBGdiObj *WBObjFromHandle(HGDIOBJ h) {
    WBGdiObj *o = (WBGdiObj *)WBHandleDecode((void *)h);
    if (o == NULL || o->magic != WB_MAGIC_GDI) {
        return NULL;
    }
    return o;
}

int WBWindowVisible(const WBWindow *w) {
    while (w != NULL) {
        if (!w->visible) {
            return 0;
        }
        w = w->parent;
    }
    return 1;
}

static int WBWindowRectFullyOccluded(const WBWindow *w, const RECT *rect) {
    const WBWindow *root;
    if (w == NULL || rect == NULL || w->parent == NULL) {
        return 0;
    }
    /* Check each ancestor family. A later sibling is above it in this
     * backend's bottom-to-top flat z-list; if that opaque sibling contains
     * the complete dirty rectangle, neither the family root nor any of its
     * descendants can contribute visible pixels. Keep the dirty state so a
     * later raise/hide/destroy exposes and paints it normally. */
    for (root = w; root->parent != NULL; root = root->parent) {
        const WBWindow *t;
        int after_root = 0;
        for (t = g_wb.windows; t != NULL; t = t->next) {
            if (t == root) {
                after_root = 1;
                continue;
            }
            if (!after_root || t->destroyed || !WBWindowVisible(t) ||
                t->parent != root->parent) {
                continue;
            }
            if (t->rect.left <= rect->left &&
                t->rect.top <= rect->top &&
                t->rect.right >= rect->right &&
                t->rect.bottom >= rect->bottom) {
                return 1;
            }
        }
    }
    return 0;
}

int WBWindowFullyOccluded(const WBWindow *w) {
    return w != NULL && w->dirty &&
           WBWindowRectFullyOccluded(w, &w->dirty_rect);
}

/* Port extension used by Word's retained display cache.  UpdateAllWws can
 * call UpdateWw directly, bypassing WM_PAINT synthesis; without this query a
 * covered MDI pane can therefore paint through the active document. */
BOOL WBIsWindowFullyCovered(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    return w != NULL && WBWindowRectFullyOccluded(w, &w->rect);
}

/* The SDL backend has one retained framebuffer rather than a compositor.
 * When a popup disappears, removing it from hit testing is not enough: all
 * visible windows under its old rectangle must repaint their contribution.
 * Keep this screen-space operation shared by ShowWindow(SW_HIDE),
 * DestroyWindow, hand-drawn menus, and popup controls. */
void WBExposeRect(const RECT *screen_rect) {
    WBWindow *w;
    if (screen_rect == NULL) {
        return;
    }
    for (w = g_wb.windows; w != NULL; w = w->next) {
        RECT hit;
        if (w->destroyed || !WBWindowVisible(w) ||
            !WBRectIntersect(&hit, &w->rect, screen_rect)) {
            continue;
        }
        if (w->dirty) {
            if (hit.left < w->dirty_rect.left) w->dirty_rect.left = hit.left;
            if (hit.top < w->dirty_rect.top) w->dirty_rect.top = hit.top;
            if (hit.right > w->dirty_rect.right) w->dirty_rect.right = hit.right;
            if (hit.bottom > w->dirty_rect.bottom)
                w->dirty_rect.bottom = hit.bottom;
        } else {
            w->dirty = 1;
            w->dirty_rect = hit;
        }
        w->erase_pending = 1;
    }
}

BOOL IsIconic(HWND hwnd) {
    WBWindow *window = WBWindowFromHandle(hwnd);
    if (window == NULL || (window->style & WS_CHILD) != 0) {
        return FALSE;
    }
    return g_wb.minimized != 0;
}

WBWindow *WBHitTest(int x, int y) {
    /* Later-created windows sit "on top"; children are created after their
     * parents, so scanning the list and keeping the last visible hit gives
     * the deepest/topmost window. */
    WBWindow *hit = NULL, *w;
    for (w = g_wb.windows; w != NULL; w = w->next) {
        if (w->destroyed || !WBWindowVisible(w)) {
            continue;
        }
        if (x >= w->rect.left && x < w->rect.right && y >= w->rect.top &&
            y < w->rect.bottom) {
            hit = w;
        }
    }
    return hit;
}

static int WBWindowInFamily(const WBWindow *candidate,
                            const WBWindow *ancestor) {
    const WBWindow *w;
    for (w = candidate; w != NULL; w = w->parent) {
        if (w == ancestor) {
            return 1;
        }
    }
    return 0;
}

/* USER's BringWindowToTop changes z-order without changing geometry.  The
 * backend's flat creation-order list is also its paint/hit-test z-order, so
 * move the complete window family to the tail while retaining the family's
 * internal order.  Including descendants is essential: otherwise raising a
 * parent would strand its controls underneath later-created siblings.
 * Top-level popup owners use the same parent link, so owned dialogs follow
 * their owner as they do in USER. */
BOOL BringWindowToTop(HWND hwnd) {
    WBWindow *raised = WBWindowFromHandle(hwnd);
    WBWindow *keep_head = NULL, **keep_tail = &keep_head;
    WBWindow *move_head = NULL, **move_tail = &move_head;
    WBWindow *w, *next;
    RECT affected;
    int have_affected = 0;

    if (raised == NULL) {
        return FALSE;
    }
    for (w = g_wb.windows; w != NULL; w = next) {
        next = w->next;
        w->next = NULL;
        if (WBWindowInFamily(w, raised)) {
            *move_tail = w;
            move_tail = &w->next;
            if (!w->destroyed && WBWindowVisible(w)) {
                if (!have_affected) {
                    affected = w->rect;
                    have_affected = 1;
                } else {
                    if (w->rect.left < affected.left) affected.left = w->rect.left;
                    if (w->rect.top < affected.top) affected.top = w->rect.top;
                    if (w->rect.right > affected.right) affected.right = w->rect.right;
                    if (w->rect.bottom > affected.bottom) affected.bottom = w->rect.bottom;
                }
            }
        } else {
            *keep_tail = w;
            keep_tail = &w->next;
        }
    }
    *keep_tail = move_head;
    g_wb.windows = keep_head != NULL ? keep_head : move_head;

    /* The framebuffer has no retained compositor.  Repaint bottom-to-top
     * across the changed region so pixels and hit testing agree immediately. */
    if (have_affected) {
        for (w = g_wb.windows; w != NULL; w = w->next) {
            RECT hit;
            if (!w->destroyed && WBWindowVisible(w) &&
                WBRectIntersect(&hit, &w->rect, &affected)) {
                w->dirty = 1;
                w->dirty_rect = w->rect;
                w->erase_pending = 1;
            }
        }
        g_wb.present_dirty = 1;
    }
    return TRUE;
}

/* Word uses MessageBeep as an asynchronous user-attention cue after rejected
 * commands.  A process-wide host beep is inappropriate for headless runs and
 * automated soak tests; acknowledge the cue synchronously and let the visual
 * UI state carry the feedback.  This matches the API's success/nonblocking
 * contract without introducing audio-device initialization or UI stalls. */
BOOL MessageBeep(UINT type) {
    (void)type;
    WBEnsureInit();
    return TRUE;
}

/* ---- window classes ---------------------------------------------------- */

WBWndClass *WBFindClass(const char *name) {
    WBWndClass *c;
    for (c = g_wb.classes; c != NULL; c = c->next) {
        if (strcasecmp(c->name, name) == 0) {
            return c;
        }
    }
    return NULL;
}

WBWndClass *WBRegisterClass(const char *name, UINT style, WNDPROC proc,
                            HBRUSH background) {
    WBWndClass *c;
    WBEnsureInit();
    if (name == NULL || (uintptr_t)name < 0x10000) {
        return NULL; /* atom-by-number registration unsupported */
    }
    c = WBFindClass(name);
    if (c == NULL) {
        c = (WBWndClass *)WBLowAlloc(sizeof(*c));
        snprintf(c->name, sizeof(c->name), "%s", name);
        c->next = g_wb.classes;
        g_wb.classes = c;
    }
    c->style = style;
    c->wndproc = proc;
    c->background = background;
    return c;
}

static void WBCopyClassName(char *out, size_t out_size, LPCWSTR name) {
    size_t i = 0;
    if ((uintptr_t)name < 0x10000) {
        snprintf(out, out_size, "#%u", (unsigned)(uintptr_t)name);
        return;
    }
    while (name[i] != 0 && i + 1 < out_size) {
        out[i] = (char)name[i];
        i++;
    }
    out[i] = '\0';
}

ATOM RegisterClassExA(const WNDCLASSEXA *wc) {
    return WBRegisterClass(wc->lpszClassName, wc->style, wc->lpfnWndProc,
                           wc->hbrBackground) != NULL
               ? 1
               : 0;
}

ATOM RegisterClassExW(const WNDCLASSEXW *wc) {
    char name[64];
    if ((uintptr_t)wc->lpszClassName < 0x10000) {
        return 0;
    }
    WBCopyClassName(name, sizeof(name), wc->lpszClassName);
    return WBRegisterClass(name, wc->style, wc->lpfnWndProc,
                           wc->hbrBackground) != NULL
               ? 1
               : 0;
}

/* Win16-style RegisterClass: the engine calls the plain symbol (no macro in
 * the shim header). Signature matches ATOM RegisterClass(const WNDCLASS*). */
ATOM RegisterClassA(const WNDCLASS *wc) {
    return WBRegisterClass(wc->lpszClassName, wc->style, wc->lpfnWndProc,
                           wc->hbrBackground) != NULL
               ? 1
               : 0;
}

ATOM RegisterClass(const WNDCLASS *wc) { return RegisterClassA(wc); }

/* ---- window creation / destruction ------------------------------------ */

HWND CreateWindowExA(DWORD ex_style, LPCSTR cls, LPCSTR title, DWORD style,
                     int x, int y, int w, int h, HWND parent, HMENU menu,
                     HINSTANCE instance, LPVOID param) {
    WBWindow *win, **tail;
    WBWndClass *c;
    WBWindow *par = WBWindowFromHandle(parent);
    CREATESTRUCTA cs;

    (void)instance;
    WBEnsureInit();
    c = cls != NULL && (uintptr_t)cls >= 0x10000 ? WBFindClass(cls) : NULL;
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] CreateWindowExA(cls=%s, style=%lx, parent=%p, rect=%d,%d %dx%d, class %s)\n",
                (cls != NULL && (uintptr_t)cls >= 0x10000) ? cls : "#atom",
                (unsigned long)style, (void *)parent, x, y, w, h,
                c != NULL ? "found" : "MISSING");
    }

    win = (WBWindow *)WBLowAlloc(sizeof(*win));
    win->magic = WB_MAGIC_WINDOW;
    win->parent = par;
    win->cls = c;
    win->wndproc = c != NULL ? c->wndproc : NULL;
    win->style = style;
    win->ex_style = ex_style;
    win->id = (style & WS_CHILD) ? (int)(intptr_t)menu : 0;
    if ((style & WS_CHILD) == 0 && menu != NULL) {
        win->menu = WBMenuResolve(menu);
    }
    win->enabled = (style & WS_DISABLED) == 0;
    if (title != NULL && (uintptr_t)title >= 0x10000) {
        snprintf(win->text, sizeof(win->text), "%s", title);
    }

    if (x == CW_USEDEFAULT) {
        /* Win16/Win32: when x is CW_USEDEFAULT, y carries nCmdShow, not a
         * position. */
        x = 0;
        y = 0;
    }
    if (y == CW_USEDEFAULT) y = 0;
    if (w == CW_USEDEFAULT || w < 0) {
        /* When width is defaulted the height parameter is ignored too. */
        w = g_wb.screen_w;
        h = g_wb.screen_h;
    }
    if (h == CW_USEDEFAULT || h < 0) h = g_wb.screen_h;
    /* Win16 combo templates include the closed field plus reserved dropdown
     * list height in cy.  This backend creates the list as a separate popup;
     * retaining the reserved height on the child window makes its transparent
     * lower area occlude the ruler and neighboring dialog controls. */
    if (win->cls != NULL && strcmp(win->cls->name, "COMBOBOX") == 0 &&
        h > 20) {
        h = 20;
    }
    if (par != NULL && (style & WS_CHILD)) {
        x += (int)par->rect.left;
        y += (int)par->rect.top + WBMenuBarHeight(par);
    }
    win->rect.left = x;
    win->rect.top = y;
    win->rect.right = x + w;
    win->rect.bottom = y + h;
    win->visible = (style & WS_VISIBLE) != 0;

    /* Append (creation order == z-order for hit testing). */
    for (tail = &g_wb.windows; *tail != NULL; tail = &(*tail)->next) {
    }
    *tail = win;

    if (par == NULL) {
        g_wb.active = win;
    }

    memset(&cs, 0, sizeof(cs));
    cs.lpCreateParams = param;
    cs.hwndParent = parent;
    cs.cx = w;
    cs.cy = h;
    cs.x = x;
    cs.y = y;
    cs.style = (LONG)style;
    cs.lpszName = title;
    cs.lpszClass = cls;
    cs.dwExStyle = ex_style;
    if (win->wndproc != NULL) {
        LRESULT cr;
        win->wndproc(WBH(win), WM_NCCREATE, 0, (LPARAM)&cs);
        cr = win->wndproc(WBH(win), WM_CREATE, 0, (LPARAM)&cs);
        if (getenv("WB_TRACE") != NULL && (uintptr_t)cls >= 0x10000) {
            fprintf(stderr, "[trace]   %s WM_CREATE -> %ld\n", cls, (long)cr);
        }
        if (cr == -1) {
            DestroyWindow(WBH(win));
            return NULL;
        }
        win->wndproc(WBH(win), WM_SIZE, SIZE_RESTORED,
                     MAKELPARAM(w, h - WBMenuBarHeight(win)));
    }
    /* Word supplies its initial HMENU directly to CreateWindow. FSetMenu ran
     * before vhwndApp existed and therefore never called the SetMenu shim.
     * Publish that initial model after WM_CREATE, when Word's owner window is
     * fully initialized. Without this, the classic strip is suppressed in a
     * headed build but AppKit has no replacement menu at all. */
    if (par == NULL && win->menu != NULL && WBUseNativeMenu()) {
        WBMacNativeMenuSet(win, win->menu);
    }
    if (win->visible) {
        InvalidateRect(WBH(win), NULL, TRUE);
    }
    return (HWND)WBHandleEncode((void *)(win));
}

HWND CreateWindowExW(DWORD ex_style, LPCWSTR cls, LPCWSTR title, DWORD style,
                     int x, int y, int w, int h, HWND parent, HMENU menu,
                     HINSTANCE instance, LPVOID param) {
    char cls8[64], title8[WB_WND_TEXT_MAX];
    const char *pc = NULL, *pt = NULL;
    if (cls != NULL) {
        if ((uintptr_t)cls < 0x10000) {
            pc = (const char *)cls;
        } else {
            WBCopyClassName(cls8, sizeof(cls8), cls);
            pc = cls8;
        }
    }
    if (title != NULL && (uintptr_t)title >= 0x10000) {
        WBCopyClassName(title8, sizeof(title8), title);
        pt = title8;
    } else {
        pt = (const char *)title;
    }
    return CreateWindowExA(ex_style, pc, pt, style, x, y, w, h, parent, menu,
                           instance, param);
}

/* Win16 CreateWindow: plain symbol used by the engine. */
HWND CreateWindowA(LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w,
                   int h, HWND parent, HMENU menu, HINSTANCE instance,
                   LPVOID param) {
    return CreateWindowExA(0, cls, title, style, x, y, w, h, parent, menu,
                           instance, param);
}

HWND CreateWindow(LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w,
                  int h, HWND parent, HMENU menu, HINSTANCE instance,
                  LPVOID param) {
    return CreateWindowExA(0, cls, title, style, x, y, w, h, parent, menu,
                           instance, param);
}

BOOL DestroyWindow(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBWindow *child;
    int i;
    if (w == NULL) {
        return FALSE;
    }
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] DestroyWindow(%p [%s] \"%s\")\n",
                (void *)hwnd, w->cls != NULL ? w->cls->name : "?", w->text);
    }
    /* Destroy children first. */
    for (child = g_wb.windows; child != NULL; child = child->next) {
        if (child->parent == w && !child->destroyed) {
            DestroyWindow(WBH(child));
        }
    }
    if (w->wndproc != NULL) {
        w->wndproc(hwnd, WM_DESTROY, 0, 0);
        w->wndproc(hwnd, WM_NCDESTROY, 0, 0);
    }
    if (g_wb.focus == w) g_wb.focus = NULL;
    if (g_wb.capture == w) g_wb.capture = NULL;
    if (g_wb.active == w) g_wb.active = NULL;
    if (g_wb.caret.hwnd == w) {
        g_wb.caret.exists = 0;
        g_wb.caret.hwnd = NULL;
    }
    for (i = 0; i < WB_TIMER_MAX; ++i) {
        if (g_wb.timers[i].active && g_wb.timers[i].hwnd == w) {
            g_wb.timers[i].active = 0;
        }
    }
    /* USER semantics: posted messages for a destroyed window are discarded.
     * Without this they sit in the ring forever and the queue never drains
     * (breaks the driver's wait_idle). */
    WBQueuePurgeWindow(hwnd);
    /* Keep the record allocated (handles may still float around) but mark
     * destroyed and unlink from the z-order list. */
    {
        RECT gone = w->rect;
        int was_visible = w->visible;
        w->destroyed = 1;
        w->visible = 0;
        {
            WBWindow **pp;
            for (pp = &g_wb.windows; *pp != NULL; pp = &(*pp)->next) {
                if (*pp == w) {
                    *pp = w->next;
                    break;
                }
            }
        }
        /* USER invalidates whatever the vanished window uncovered.  This
         * backend has no real z-buffer, so repaint every remaining visible
         * window overlapping the freed rect (dialogs, editor, chrome). */
        if (was_visible) {
            /* Clear the retired pixels synchronously to the containing
             * window's background.  Some Word MDI parents validate their
             * WM_PAINT without drawing the now-empty band; leaving the old
             * framebuffer there made a closed document remain visibly
             * present even though its window and document were gone. */
            WBDC *dc = WBCreateScreenDC(NULL);
            HBRUSH bg = w->parent != NULL && w->parent->cls != NULL &&
                                w->parent->cls->background != NULL
                            ? w->parent->cls->background
                            : (HBRUSH)GetStockObject(WHITE_BRUSH);
            if (dc != NULL) {
                FillRect((HDC)WBHandleEncode((void *)dc), &gone, bg);
                WBDestroyDC(dc);
            }
            WBExposeRect(&gone);
            g_wb.present_dirty = 1;
        }
    }
    return TRUE;
}

/* ---- geometry / visibility -------------------------------------------- */

BOOL ShowWindow(HWND hwnd, int show) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    BOOL was;
    RECT gone;
    if (w == NULL) {
        return FALSE;
    }
    was = w->visible;
    gone = w->rect;
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] ShowWindow(%p [%s], %d)\n", (void *)hwnd,
                w->cls != NULL ? w->cls->name : "?", show);
    }
    w->visible = show != SW_HIDE;
    if (w->visible && !was) {
        InvalidateRect(hwnd, NULL, TRUE);
        if (w->wndproc != NULL) {
            w->wndproc(hwnd, WM_SHOWWINDOW, TRUE, 0);
        }
    } else if (!w->visible && was) {
        if (w->wndproc != NULL) {
            w->wndproc(hwnd, WM_SHOWWINDOW, FALSE, 0);
        }
        WBExposeRect(&gone);
    }
    return was;
}

BOOL MoveWindow(HWND hwnd, int x, int y, int w, int h, BOOL repaint) {
    WBWindow *win = WBWindowFromHandle(hwnd);
    int dx, dy;
    WBWindow *child;
    if (win == NULL) {
        return FALSE;
    }
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] MoveWindow(%p [%s], %d,%d %dx%d repaint=%d)\n",
                (void *)hwnd, win->cls != NULL ? win->cls->name : "?", x, y, w,
                h, repaint != 0);
    }
    if (win->parent != NULL && (win->style & WS_CHILD)) {
        x += (int)win->parent->rect.left;
        y += (int)win->parent->rect.top + WBMenuBarHeight(win->parent);
    }
    if (win->rect.left == x && win->rect.top == y &&
        win->rect.right - win->rect.left == w &&
        win->rect.bottom - win->rect.top == h) {
        /* Moving to the installed rectangle has no geometry notification.
         * Preserve MoveWindow's repaint request, but do not re-enter Word's
         * WM_SIZE/WM_MOVE layout paths or rebase cached DCs by zero. */
        if (repaint) {
            InvalidateRect(hwnd, NULL, TRUE);
        }
        return TRUE;
    }
    dx = x - (int)win->rect.left;
    dy = y - (int)win->rect.top;
    win->rect.left = x;
    win->rect.top = y;
    win->rect.right = x + w;
    win->rect.bottom = y + h;
    /* Descendants move with their ancestor. */
    for (child = g_wb.windows; child != NULL; child = child->next) {
        WBWindow *a;
        if (child == win) {
            continue;
        }
        for (a = child->parent; a != NULL && a != win; a = a->parent) {
        }
        if (a == win) {
            child->rect.left += dx;
            child->rect.top += dy;
            child->rect.right += dx;
            child->rect.bottom += dy;
        }
    }
    /* Cached GetDC()s on this window/descendants follow the move. */
    WBRebaseWindowDCs(win, dx, dy);
    if (win->wndproc != NULL) {
        win->wndproc(hwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(w, h));
        win->wndproc(hwnd, WM_MOVE, 0, MAKELPARAM(x, y));
    }
    if (repaint) {
        InvalidateRect(hwnd, NULL, TRUE);
    }
    return TRUE;
}

BOOL SetWindowPos(HWND hwnd, HWND after, int x, int y, int w, int h,
                  UINT flags) {
    WBWindow *win;
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] SetWindowPos(%p, %p, %d,%d,%d,%d, %x)\n",
                (void *)hwnd, (void *)after, x, y, w, h, flags);
    }
    win = WBWindowFromHandle(hwnd);
    RECT r;
    (void)after;
    if (win == NULL) {
        return FALSE;
    }
    r = win->rect;
    if (flags & SWP_NOMOVE) {
        x = (int)r.left;
        y = (int)r.top;
        if (win->parent != NULL && (win->style & WS_CHILD)) {
            x -= (int)win->parent->rect.left;
            y -= (int)win->parent->rect.top + WBMenuBarHeight(win->parent);
        }
    }
    if (flags & SWP_NOSIZE) {
        w = (int)(r.right - r.left);
        h = (int)(r.bottom - r.top);
    }
    if ((flags & (SWP_NOSIZE | SWP_NOMOVE)) != (SWP_NOSIZE | SWP_NOMOVE)) {
        /* Real USER only sends WM_SIZE/WM_MOVE when geometry changes; a
         * z-order-only call (SWP_NOSIZE|SWP_NOMOVE) must not re-enter the
         * wndproc — HwndCreateIconBar calls this mid-construction before
         * the ruler's RSD window-long exists (PositionMarkWindow crash). */
        MoveWindow(hwnd, x, y, w, h, (flags & SWP_NOREDRAW) == 0);
    }
    if (flags & SWP_SHOWWINDOW) {
        ShowWindow(hwnd, SW_SHOW);
    }
    if (flags & SWP_HIDEWINDOW) {
        ShowWindow(hwnd, SW_HIDE);
    }
    return TRUE;
}

BOOL GetClientRect(HWND hwnd, RECT *out) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (out == NULL) {
        return FALSE;
    }
    if (w == NULL) {
        out->left = out->top = 0;
        out->right = g_wb.initialized ? g_wb.screen_w : WB_DEFAULT_W;
        out->bottom = g_wb.initialized ? g_wb.screen_h : WB_DEFAULT_H;
        return hwnd == NULL ? TRUE : FALSE;
    }
    out->left = 0;
    out->top = 0;
    out->right = w->rect.right - w->rect.left;
    out->bottom = w->rect.bottom - w->rect.top - WBMenuBarHeight(w);
    if (out->bottom < 0) out->bottom = 0;
    return TRUE;
}

BOOL GetWindowRect(HWND hwnd, RECT *out) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (w == NULL || out == NULL) {
        return FALSE;
    }
    *out = w->rect;
    return TRUE;
}

BOOL ClientToScreen(HWND hwnd, POINT *point) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (w == NULL || point == NULL) {
        return FALSE;
    }
    point->x += w->rect.left;
    point->y += w->rect.top + WBMenuBarHeight(w);
    return TRUE;
}

BOOL ScreenToClient(HWND hwnd, POINT *point) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (w == NULL || point == NULL) {
        return FALSE;
    }
    point->x -= w->rect.left;
    point->y -= w->rect.top + WBMenuBarHeight(w);
    return TRUE;
}

HWND GetParent(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    return w != NULL ? WBH(w->parent) : NULL;
}

BOOL IsWindow(HWND hwnd) { return WBWindowFromHandle(hwnd) != NULL; }

BOOL IsWindowVisible(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    return w != NULL && WBWindowVisible(w);
}

BOOL IsChild(HWND parent, HWND hwnd) {
    WBWindow *p = WBWindowFromHandle(parent);
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (p == NULL || w == NULL) {
        return FALSE;
    }
    for (w = w->parent; w != NULL; w = w->parent) {
        if (w == p) {
            return TRUE;
        }
    }
    return FALSE;
}

HWND GetFocus(void) { return (HWND)WBHandleEncode((void *)(g_wb.focus)); }

HWND SetFocus(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBWindow *prev = g_wb.focus;
    if (prev != NULL && prev != w && prev->wndproc != NULL) {
        prev->wndproc(WBH(prev), WM_KILLFOCUS, (WPARAM)w, 0);
    }
    g_wb.focus = w;
    if (w != NULL && w != prev && w->wndproc != NULL) {
        w->wndproc(hwnd, WM_SETFOCUS, (WPARAM)prev, 0);
    }
    return (HWND)WBHandleEncode((void *)(prev));
}

HWND GetActiveWindow(void) { return (HWND)WBHandleEncode((void *)(g_wb.active)); }

HWND SetActiveWindow(HWND hwnd) {
    WBWindow *prev = g_wb.active;
    g_wb.active = WBWindowFromHandle(hwnd);
    return (HWND)WBHandleEncode((void *)(prev));
}

HWND SetCapture(HWND hwnd) {
    WBWindow *prev = g_wb.capture;
    g_wb.capture = WBWindowFromHandle(hwnd);
    return (HWND)WBHandleEncode((void *)(prev));
}

HWND GetCapture(void) { return (HWND)WBHandleEncode((void *)(g_wb.capture)); }

BOOL ReleaseCapture(void) {
    g_wb.capture = NULL;
    return TRUE;
}

BOOL EnableWindow(HWND hwnd, BOOL enable) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    BOOL was;
    if (w == NULL) {
        return FALSE;
    }
    was = !w->enabled;
    w->enabled = enable != 0;
    return was;
}

BOOL IsWindowEnabled(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    return w != NULL && w->enabled;
}

int GetDlgCtrlID(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    return w != NULL ? w->id : 0;
}

/* ---- window long / text ------------------------------------------------ */

static LONG_PTR WBGetWindowLong(HWND hwnd, int index) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (w == NULL) {
        return 0;
    }
    if (index >= 0) {
        /* Byte offset into cbWndExtra. Word's WindowWord users (struct RSBS
         * in rsb.c) store int fields at byte offsets 0,4,8,12,16,20, so the
         * mapping granularity must be 4 bytes — an 8-byte granularity made
         * fVert(12) share a slot with fBlank(8), which turned the vertical
         * scroll bar into a garbled horizontal one. Pointer users
         * (GetWindowLongPtr) only ever use offset 0, so giving each 4-byte
         * offset a full LONG_PTR slot is safe. */
        unsigned slot = (unsigned)index / 4;
        return slot < 8 ? w->extra[slot] : 0;
    }
    switch (index) {
    case GWL_WNDPROC:
        return (LONG_PTR)w->wndproc;
    case GWL_STYLE:
        return (LONG_PTR)w->style;
    case GWL_EXSTYLE:
        return (LONG_PTR)w->ex_style;
    case GWL_ID:
        return w->id;
    case GWL_HWNDPARENT:
        return (LONG_PTR)w->parent;
    case GWL_USERDATA:
        return w->userdata;
    default:
        return 0;
    }
}

static LONG_PTR WBSetWindowLong(HWND hwnd, int index, LONG_PTR value) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    LONG_PTR prev;
    if (w == NULL) {
        return 0;
    }
    prev = WBGetWindowLong(hwnd, index);
    if (index >= 0) {
        unsigned slot = (unsigned)index / 4; /* see WBGetWindowLong */
        if (slot < 8) w->extra[slot] = value;
        return prev;
    }
    switch (index) {
    case GWL_WNDPROC:
        w->wndproc = (WNDPROC)value;
        break;
    case GWL_STYLE:
        w->style = (DWORD)value;
        break;
    case GWL_EXSTYLE:
        w->ex_style = (DWORD)value;
        break;
    case GWL_ID:
        w->id = (int)value;
        break;
    case GWL_USERDATA:
        w->userdata = value;
        break;
    default:
        break;
    }
    return prev;
}

LONG_PTR GetWindowLongPtrA(HWND hwnd, int index) {
    return WBGetWindowLong(hwnd, index);
}
LONG_PTR GetWindowLongPtrW(HWND hwnd, int index) {
    return WBGetWindowLong(hwnd, index);
}
LONG_PTR SetWindowLongPtrA(HWND hwnd, int index, LONG_PTR value) {
    return WBSetWindowLong(hwnd, index, value);
}
LONG_PTR SetWindowLongPtrW(HWND hwnd, int index, LONG_PTR value) {
    return WBSetWindowLong(hwnd, index, value);
}

BOOL SetWindowTextA(HWND hwnd, LPCSTR text) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    const char *new_text = text != NULL ? text : "";
    if (w == NULL) {
        return FALSE;
    }
    /* USER updates a child window's caption when the text changes; setting
     * the same caption again is a no-op.  Word does the latter after every
     * ordinary Save.  Invalidating the entire MDI child here also dirties all
     * of its descendants in our flat framebuffer, turning a small Save into
     * a full ribbon/ruler/document repaint. */
    if (strcmp(w->text, new_text) == 0) {
        return TRUE;
    }
    snprintf(w->text, sizeof(w->text), "%s", new_text);
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] SetWindowTextA(%p [%s], \"%s\")\n",
                (void *)hwnd, w->cls != NULL ? w->cls->name : "?", w->text);
    }
    if (w->parent == NULL && g_wb.window != NULL) {
        SDL_SetWindowTitle(g_wb.window, w->text);
    } else if (w->parent != NULL) {
        /* Child controls (ribbon combos, labels) repaint their text. */
        InvalidateRect(hwnd, NULL, TRUE);
    }
    return TRUE;
}

int GetWindowTextA(HWND hwnd, LPSTR out, int max) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (w == NULL || out == NULL || max <= 0) {
        return 0;
    }
    snprintf(out, (size_t)max, "%s", w->text);
    return (int)strlen(out);
}

int GetWindowTextLengthA(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    return w != NULL ? (int)strlen(w->text) : 0;
}

int GetClassNameA(HWND hwnd, LPSTR out, int max) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (w == NULL || w->cls == NULL || out == NULL || max <= 0) {
        if (out != NULL && max > 0) {
            out[0] = '\0';
        }
        return 0;
    }
    snprintf(out, (size_t)max, "%s", w->cls->name);
    return (int)strlen(out);
}

int GetClassNameW(HWND hwnd, LPWSTR out, int max) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    int i = 0;
    if (out == NULL || max <= 0) {
        return 0;
    }
    if (w == NULL || w->cls == NULL) {
        out[0] = L'\0';
        return 0;
    }
    while (i + 1 < max && w->cls->name[i] != '\0') {
        out[i] = (wchar_t)(unsigned char)w->cls->name[i];
        ++i;
    }
    out[i] = L'\0';
    return i;
}

static int WBWindowMatchesA(const WBWindow *w, LPCSTR cls, LPCSTR title) {
    if (w == NULL || w->destroyed) {
        return 0;
    }
    if (cls != NULL) {
        if ((uintptr_t)cls < 0x10000 || w->cls == NULL ||
            strcasecmp(w->cls->name, cls) != 0) {
            return 0;
        }
    }
    return title == NULL || strcasecmp(w->text, title) == 0;
}

HWND FindWindowA(LPCSTR cls, LPCSTR title) {
    WBWindow *w;
    WBEnsureInit();
    for (w = g_wb.windows; w != NULL; w = w->next) {
        if ((w->style & WS_CHILD) == 0 && WBWindowMatchesA(w, cls, title)) {
            return WBH(w);
        }
    }
    return NULL;
}

HWND FindWindowExW(HWND parent, HWND after, LPCWSTR cls, LPCWSTR title) {
    WBWindow *p = parent != NULL ? WBWindowFromHandle(parent) : NULL;
    WBWindow *a = after != NULL ? WBWindowFromHandle(after) : NULL;
    WBWindow *w;
    char cls8[64], title8[WB_WND_TEXT_MAX];
    LPCSTR pc = NULL, pt = NULL;
    int passed_after = a == NULL;

    if (parent != NULL && p == NULL) {
        return NULL;
    }
    if (cls != NULL) {
        if ((uintptr_t)cls < 0x10000) {
            return NULL; /* registered class atoms are not modeled */
        }
        WBCopyClassName(cls8, sizeof(cls8), cls);
        pc = cls8;
    }
    if (title != NULL) {
        WBCopyClassName(title8, sizeof(title8), title);
        pt = title8;
    }
    for (w = g_wb.windows; w != NULL; w = w->next) {
        int in_group = p != NULL
                           ? ((w->style & WS_CHILD) != 0 && w->parent == p)
                           : (w->style & WS_CHILD) == 0;
        if (!in_group) {
            continue;
        }
        if (!passed_after) {
            if (w == a) passed_after = 1;
            continue;
        }
        if (WBWindowMatchesA(w, pc, pt)) {
            return WBH(w);
        }
    }
    return NULL;
}

/* ---- DCs, painting, invalidation --------------------------------------- */

/* Live screen-DC registry: Word caches window DCs (e.g. the text pane's
 * display DC) across MoveWindow, so a moved window must rebase any DCs that
 * still point at it. */
#define WB_LIVE_DC_MAX 64
static WBDC *g_live_dcs[WB_LIVE_DC_MAX];

static int WBStateSelectsObject(const WBDCState *state,
                                const WBGdiObj *object) {
    return state->pen == object || state->brush == object ||
           state->font == object || state->bitmap == object;
}

/* DeleteObject must fail while an object is selected into a DC.  Saved DC
 * states count too: RestoreDC must never resurrect a freed GDI object.  The
 * live registry contains both window and memory DCs. */
int WBGdiObjectIsSelected(const WBGdiObj *object) {
    int i, saved;
    if (object == NULL) return 0;
    for (i = 0; i < WB_LIVE_DC_MAX; ++i) {
        WBDC *dc = g_live_dcs[i];
        if (dc == NULL) continue;
        if (WBStateSelectsObject(&dc->s, object)) return 1;
        for (saved = 0; saved < dc->save_count; ++saved) {
            if (WBStateSelectsObject(&dc->saved[saved], object)) return 1;
        }
    }
    return 0;
}

void WBRebaseWindowDCs(WBWindow *w, int dx, int dy) {
    int i;
    if (dx == 0 && dy == 0) {
        return;
    }
    for (i = 0; i < WB_LIVE_DC_MAX; i++) {
        WBDC *dc = g_live_dcs[i];
        WBWindow *a;
        if (dc == NULL || dc->hwnd == NULL) {
            continue;
        }
        for (a = dc->hwnd; a != NULL && a != w; a = a->parent) {
        }
        if (a != w) {
            continue;
        }
        dc->s.org_x += dx;
        dc->s.org_y += dy;
        dc->s.clip.x += dx;
        dc->s.clip.y += dy;
    }
}

/* (Re)compute a screen DC's origin + clip from its window's current rect.
 * Shared by WBCreateScreenDC and WBResizeScreen (cached DCs must follow a
 * live-window resize). */
static void WBScreenDCGeom(WBDC *dc, WBWindow *w) {
    if (w != NULL) {
        RECT scr = {0, 0, g_wb.screen_w, g_wb.screen_h};
        RECT clip;
        int bar = WBMenuBarHeight(w);
        WBWindow *a;
        WBRectIntersect(&clip, &w->rect, &scr);
        /* Client origin sits below the nonclient menu bar. */
        if (clip.top < w->rect.top + bar) clip.top = w->rect.top + bar;
        /* Real USER clips a child to every ancestor's client area.  Word's
         * chrome children deliberately sit at -1,-1 to share a border row
         * with the parent's edge (the goldens include that overdraw), so we
         * only clip the bottom/right overflow: without it, the vertical
         * scrollbar (whose bottom edge pokes one row past its OpusMwd
         * parent) repaints its black border over the status line's top row
         * after dialogs are dismissed. */
        for (a = w; a->parent != NULL && (a->style & WS_CHILD) != 0;
             a = a->parent) {
            const RECT *pr = &a->parent->rect;
            if (clip.right > pr->right) clip.right = pr->right;
            if (clip.bottom > pr->bottom) clip.bottom = pr->bottom;
        }
        if (clip.right < clip.left) clip.right = clip.left;
        if (clip.bottom < clip.top) clip.bottom = clip.top;
        dc->s.org_x = (int)w->rect.left;
        dc->s.org_y = (int)w->rect.top + bar;
        dc->s.clip.x = (int)clip.left;
        dc->s.clip.y = (int)clip.top;
        dc->s.clip.w = (int)(clip.right - clip.left);
        dc->s.clip.h = (int)(clip.bottom - clip.top);
    } else {
        dc->s.clip.x = 0;
        dc->s.clip.y = 0;
        dc->s.clip.w = g_wb.screen_w;
        dc->s.clip.h = g_wb.screen_h;
    }
}

WBDC *WBCreateScreenDC(WBWindow *w) {
    WBDC *dc = (WBDC *)WBLowAlloc(sizeof(*dc));
    dc->magic = WB_MAGIC_DC;
    dc->is_screen = 1;
    dc->hwnd = w;
    dc->target = WBScreen();
    dc->s.pen = WBObjFromHandle(GetStockObject(BLACK_PEN));
    dc->s.brush = WBObjFromHandle(GetStockObject(WHITE_BRUSH));
    dc->s.font = WBObjFromHandle(GetStockObject(SYSTEM_FONT));
    dc->s.text_color = RGB(0, 0, 0);
    dc->s.bk_color = RGB(255, 255, 255);
    dc->s.bk_mode = OPAQUE;
    dc->s.rop2 = R2_COPYPEN;
    dc->s.stretch_mode = BLACKONWHITE;
    dc->s.map_mode = MM_TEXT;
    dc->s.window_ext_x = dc->s.window_ext_y = 1;
    dc->s.viewport_ext_x = dc->s.viewport_ext_y = 1;
    WBScreenDCGeom(dc, w);
    {
        int i;
        for (i = 0; i < WB_LIVE_DC_MAX; i++) {
            if (g_live_dcs[i] == NULL) {
                g_live_dcs[i] = dc;
                break;
            }
        }
    }
    return dc;
}

void WBDestroyDC(WBDC *dc) {
    int i;
    for (i = 0; i < WB_LIVE_DC_MAX; i++) {
        if (g_live_dcs[i] == dc) {
            g_live_dcs[i] = NULL;
            break;
        }
    }
    dc->magic = 0;
    WBLowFree(dc);
}

/* Paint invalid windows synchronously during native live resize.  Waiting
 * for the normal synthesized WM_PAINT path lets Cocoa stretch the preceding
 * frame until its modal edge-drag loop exits.  EndPaint may invalidate a
 * child that the parent overpainted, hence the bounded multi-pass walk. */
static void WBPaintResizeFrame(void) {
    int paints = 0;
    int limit = WB_LIVE_DC_MAX * 4;
    while (paints < limit) {
        WBWindow *win;
        for (win = g_wb.windows; win != NULL; win = win->next) {
            if (win->dirty && !win->destroyed && win->wndproc != NULL &&
                WBWindowVisible(win) && !WBWindowFullyOccluded(win)) {
                break;
            }
        }
        if (win == NULL) {
            break;
        }
        win->wndproc(WBH(win), WM_PAINT, 0, 0);
        paints++;
    }
    WBPresent();
}

/* Live-window resize: recreate the framebuffer at the new size and relay
 * out Word's chrome by resizing the top-level OpusApp window (MoveWindow →
 * WM_SIZE/SIZE_RESTORED, which AppWndProc handles natively).  Headless mode
 * ignores resizes entirely — goldens stay 1024x768. */
void WBResizeScreen(int w, int h) {
    SDL_Surface *ns;
    WBWindow *win, *app = NULL;
    int i;
    WBEnsureInit();
    if (g_wb.headless || w <= 0 || h <= 0 ||
        (w == g_wb.screen_w && h == g_wb.screen_h)) {
        return;
    }
    ns = SDL_CreateRGBSurfaceWithFormat(
        0, w * g_wb.render_scale, h * g_wb.render_scale, 32,
        SDL_PIXELFORMAT_RGBA32);
    if (ns == NULL) {
        return;
    }
    SDL_FillRect(ns, NULL, SDL_MapRGB(ns->format, 255, 255, 255));
    if (g_wb.screen != NULL) {
        SDL_Rect dst = {0, 0, g_wb.screen->w, g_wb.screen->h};
        SDL_BlitSurface(g_wb.screen, NULL, ns, &dst);
        SDL_FreeSurface(g_wb.screen);
    }
    g_wb.screen = ns;
    g_wb.screen_w = w;
    g_wb.screen_h = h;
    /* Every live screen DC drew into the freed surface; retarget first so
     * any painting from inside WM_SIZE lands in the new framebuffer. */
    for (i = 0; i < WB_LIVE_DC_MAX; i++) {
        if (g_live_dcs[i] != NULL && g_live_dcs[i]->is_screen) {
            g_live_dcs[i]->target = ns;
        }
    }
    for (win = g_wb.windows; win != NULL; win = win->next) {
        if (!win->destroyed && win->parent == NULL && win->cls != NULL &&
            strcmp(win->cls->name, "OpusApp") == 0) {
            app = win;
        }
    }
    if (app != NULL) {
        MoveWindow(WBH(app), 0, 0, w, h, TRUE);
    }
    /* Cached GetDC()s keep clip/origin across a resize; recompute them now
     * that Word has re-laid-out its children inside WM_SIZE. */
    for (i = 0; i < WB_LIVE_DC_MAX; i++) {
        if (g_live_dcs[i] != NULL && g_live_dcs[i]->is_screen &&
            g_live_dcs[i]->hwnd != NULL) {
            WBScreenDCGeom(g_live_dcs[i], g_live_dcs[i]->hwnd);
        }
    }
    g_wb.present_dirty = 1;
    WBPaintResizeFrame();
}

HDC GetDC(HWND hwnd) {
    WBEnsureInit();
    return (HDC)WBCreateScreenDC(WBWindowFromHandle(hwnd));
}

/* This backend has no sibling z-clipping: any window's screen drawing can
 * overdraw a popup (SDM dialog) floating above it.  After a window finishes
 * drawing, re-invalidate every visible WS_POPUP window it overlaps (unless
 * the painter is the popup itself or one of its descendants), so the popup
 * repaints on top.  Terminates: popup repaints don't re-trigger. */
static void WBShieldPopups(WBWindow *painter) {
    WBWindow *t;
    if (painter == NULL) {
        return;
    }
    for (t = g_wb.windows; t != NULL; t = t->next) {
        RECT hit;
        WBWindow *a;
        if (t == painter || t->destroyed || !WBWindowVisible(t) ||
            (t->style & WS_POPUP) == 0) {
            continue;
        }
        /* painter inside the popup? then it IS the popup repainting */
        for (a = painter; a != NULL && a != t; a = a->parent) {
        }
        if (a == t) {
            continue;
        }
        if (WBRectIntersect(&hit, &t->rect, &painter->rect)) {
            InvalidateRect(WBH(t), NULL, TRUE);
        }
    }
}

int ReleaseDC(HWND hwnd, HDC hdc) {
    WBDC *dc = WBDCFromHandle(hdc);
    WBWindow *painter = dc != NULL ? dc->hwnd : NULL;
    (void)hwnd;
    if (dc == NULL || !dc->is_screen) {
        return 0;
    }
    g_wb.present_dirty = 1;
    WBDestroyDC(dc);
    WBShieldPopups(painter);
    return 1;
}

BOOL InvalidateRect(HWND hwnd, const RECT *rect, BOOL erase) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    RECT r;
    if (w == NULL) {
        return FALSE;
    }
    if (rect != NULL) {
        r.left = w->rect.left + rect->left;
        r.top = w->rect.top + rect->top;
        r.right = w->rect.left + rect->right;
        r.bottom = w->rect.top + rect->bottom;
    } else {
        r = w->rect;
    }
    if (getenv("WB_TRACE_INVAL") != NULL) {
        fprintf(stderr, "[trace] InvalidateRect(%p [%s], %d,%d..%d,%d, e=%d)\n",
                (void *)hwnd, w->cls != NULL ? w->cls->name : "?", (int)r.left,
                (int)r.top, (int)r.right, (int)r.bottom, (int)erase);
    }
    if (w->dirty) {
        if (r.left < w->dirty_rect.left) w->dirty_rect.left = r.left;
        if (r.top < w->dirty_rect.top) w->dirty_rect.top = r.top;
        if (r.right > w->dirty_rect.right) w->dirty_rect.right = r.right;
        if (r.bottom > w->dirty_rect.bottom) w->dirty_rect.bottom = r.bottom;
    } else {
        w->dirty = 1;
        w->dirty_rect = r;
    }
    if (erase) {
        w->erase_pending = 1;
    }
    /* No child clipping in this backend: a parent repaint overdraws its
     * children, so invalidate every descendant intersecting the region
     * (they repaint after the parent — the window list is creation order). */
    {
        WBWindow *c;
        for (c = g_wb.windows; c != NULL; c = c->next) {
            WBWindow *a;
            RECT dummy;
            if (c == w || c->destroyed || !c->visible || c->dirty) {
                continue;
            }
            for (a = c->parent; a != NULL && a != w; a = a->parent) {
            }
            if (a != w) {
                continue;
            }
            if (WBRectIntersect(&dummy, &c->rect, &r)) {
                c->dirty = 1;
                c->dirty_rect = dummy;
                c->erase_pending |= (erase != 0);
            }
        }
    }
    return TRUE;
}

HDC BeginPaint(HWND hwnd, struct tagPAINTSTRUCT *ps) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBDC *dc;
    WBEnsureInit();
    dc = WBCreateScreenDC(w);
    if (getenv("WB_TRACE") != NULL && w != NULL) {
        fprintf(stderr, "[trace] BeginPaint(%p [%s] dirty=%d erase=%d)\n",
                (void *)hwnd, w->cls != NULL ? w->cls->name : "?", w->dirty,
                w->erase_pending);
    }
    if (ps != NULL) {
        memset(ps, 0, sizeof(*ps));
        ps->hdc = (HDC)dc;
        if (w != NULL && w->dirty) {
            ps->rcPaint.left = w->dirty_rect.left - w->rect.left;
            ps->rcPaint.top = w->dirty_rect.top - w->rect.top;
            ps->rcPaint.right = w->dirty_rect.right - w->rect.left;
            ps->rcPaint.bottom = w->dirty_rect.bottom - w->rect.top;
        } else {
            GetClientRect(hwnd, &ps->rcPaint);
        }
        ps->fErase = w != NULL && w->erase_pending;
    }
    if (w != NULL) {
        if (w->erase_pending) {
            HBRUSH bg = w->cls != NULL && w->cls->background != NULL
                            ? w->cls->background
                            : (HBRUSH)GetStockObject(WHITE_BRUSH);
            /* Erase only the invalid region (Windows semantics); erasing the
             * whole client area would wipe siblings/children that painted
             * earlier and are not part of this update. */
            if (ps != NULL) {
                FillRect((HDC)dc, &ps->rcPaint, bg);
            } else {
                RECT client;
                GetClientRect(hwnd, &client);
                FillRect((HDC)dc, &client, bg);
            }
            w->erase_pending = 0;
        }
        w->dirty = 0;
    }
    return (HDC)WBHandleEncode((void *)(dc));
}

/* Repaint the menu bar of hwnd's root ancestor after any paint, so the bar
 * survives client-area redraws that overlap the top strip. */
static void WBRepaintAncestorMenuBar(WBWindow *w) {
    while (w != NULL && w->parent != NULL) {
        w = w->parent;
    }
    WBDrawMenuBarForWindow(w); /* no-op when w or w->menu is NULL */
}

BOOL EndPaint(HWND hwnd, const struct tagPAINTSTRUCT *ps) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (ps != NULL && ps->hdc != NULL) {
        ReleaseDC(hwnd, ps->hdc);
    }
    /* No child clipping in this backend: a parent's paint (erase or client
     * drawing) may have overdrawn child windows (Word's WS_CLIPCHILDREN
     * panes assume children survive).  Re-invalidate intersecting visible
     * children so they repaint on top; converges because a child's paint
     * never re-dirties the parent. */
    if (w != NULL) {
        WBWindow *c;
        RECT painted;
        if (ps != NULL) {
            painted.left = w->rect.left + ps->rcPaint.left;
            painted.top = w->rect.top + ps->rcPaint.top;
            painted.right = w->rect.left + ps->rcPaint.right;
            painted.bottom = w->rect.top + ps->rcPaint.bottom;
        } else {
            painted = w->rect;
        }
        for (c = g_wb.windows; c != NULL; c = c->next) {
            RECT hit;
            if (c->parent != w || c->destroyed || !c->visible || c->dirty) {
                continue;
            }
            if (WBRectIntersect(&hit, &c->rect, &painted)) {
                c->dirty = 1;
                c->dirty_rect = hit;
                c->erase_pending = 1;
            }
        }
    }
    WBRepaintAncestorMenuBar(w);
    g_wb.present_dirty = 1;
    return TRUE;
}

BOOL UpdateWindow(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (w == NULL) {
        return FALSE;
    }
    if (w->dirty && w->wndproc != NULL && WBWindowVisible(w) &&
        !WBWindowFullyOccluded(w)) {
        w->wndproc(hwnd, WM_PAINT, 0, 0);
    }
    WBRepaintAncestorMenuBar(w);
    WBPresent();
    return TRUE;
}

BOOL RedrawWindow(HWND hwnd, const RECT *update, HRGN region, UINT flags) {
    (void)region;
    if (flags & RDW_INVALIDATE) {
        InvalidateRect(hwnd, update, (flags & RDW_ERASE) != 0);
    }
    if (flags & RDW_UPDATENOW) {
        UpdateWindow(hwnd);
    }
    return TRUE;
}

/* ---- screenshot --------------------------------------------------------- */

int WBScreenshot(const char *path) {
    SDL_Surface *s = WBScreen();
    SDL_Surface *logical = NULL;
    int ok;
    if (s == NULL) {
        return 0;
    }
    if (g_wb.render_scale > 1 && getenv("WB_SCREENSHOT_NATIVE") == NULL) {
        SDL_Rect dst = {0, 0, g_wb.screen_w, g_wb.screen_h};
        logical = SDL_CreateRGBSurfaceWithFormat(
            0, g_wb.screen_w, g_wb.screen_h, 32, SDL_PIXELFORMAT_RGBA32);
        if (logical == NULL || SDL_BlitScaled(s, NULL, logical, &dst) != 0) {
            if (logical != NULL) SDL_FreeSurface(logical);
            return 0;
        }
        s = logical;
    }
    ok = BmpWriteRgba(path, (const uint8_t *)s->pixels, s->w, s->h,
                      s->pitch);
    if (logical != NULL) SDL_FreeSurface(logical);
    return ok;
}

/* ---- caret -------------------------------------------------------------- */

BOOL CreateCaret(HWND hwnd, HBITMAP bitmap, int width, int height) {
    (void)bitmap;
    WBEnsureInit();
    g_wb.caret.hwnd = WBWindowFromHandle(hwnd);
    g_wb.caret.w = width > 0 ? width : 2;
    g_wb.caret.h = height > 0 ? height : 16;
    g_wb.caret.exists = 1;
    g_wb.caret.shown = 0;
    return TRUE;
}

BOOL ShowCaret(HWND hwnd) {
    (void)hwnd;
    if (!g_wb.caret.exists) {
        return FALSE;
    }
    g_wb.caret.shown = 1;
    g_wb.present_dirty = 1;
    return TRUE;
}

BOOL HideCaret(HWND hwnd) {
    (void)hwnd;
    g_wb.caret.shown = 0;
    g_wb.present_dirty = 1;
    return TRUE;
}

BOOL SetCaretPos(int x, int y) {
    g_wb.caret.x = x;
    g_wb.caret.y = y;
    g_wb.present_dirty = 1;
    return TRUE;
}

BOOL DestroyCaret(void) {
    g_wb.caret.exists = 0;
    g_wb.caret.shown = 0;
    g_wb.caret.hwnd = NULL;
    return TRUE;
}

/* ---- cursors / message box / metrics ----------------------------------- */

static char g_wb_cursor_dummy;

HCURSOR LoadCursorA(HINSTANCE instance, LPCSTR name) {
    (void)instance;
    (void)name;
    return (HCURSOR)&g_wb_cursor_dummy;
}

HCURSOR LoadCursorW(HINSTANCE instance, LPCWSTR name) {
    (void)instance;
    (void)name;
    return (HCURSOR)&g_wb_cursor_dummy;
}

HCURSOR SetCursor(HCURSOR cursor) {
    static HCURSOR current;
    HCURSOR prev = current;
    current = cursor;
    return prev;
}

int MessageBoxA(HWND hwnd, LPCSTR text, LPCSTR caption, UINT type) {
    (void)hwnd;
    fprintf(stderr, "[MessageBox] %s: %s\n",
            caption != NULL ? caption : "Word",
            text != NULL ? text : "");
    switch (type & MB_TYPEMASK) {
    case MB_YESNO:
    case MB_YESNOCANCEL:
        return IDYES;
    case MB_RETRYCANCEL:
        return IDCANCEL;
    case MB_ABORTRETRYIGNORE:
        return IDIGNORE;
    default:
        return IDOK;
    }
}

int GetSystemMetrics(int index) {
    WBEnsureInit();
    switch (index) {
    case SM_CXSCREEN:
    case SM_CXFULLSCREEN:
        return g_wb.screen_w;
    case SM_CYSCREEN:
        return g_wb.screen_h;
    case SM_CYFULLSCREEN:
        return g_wb.screen_h - 19;
    case SM_CXVSCROLL:
    case SM_CYVSCROLL:
    case SM_CYHSCROLL:
    case SM_CXHSCROLL:
    case SM_CYVTHUMB:
    case SM_CXHTHUMB:
        return 16;
    case SM_CYCAPTION:
    case SM_CYMENU:
        return 19;
    case SM_CXBORDER:
    case SM_CYBORDER:
        return 1;
    case SM_CXDLGFRAME:
    case SM_CYDLGFRAME:
        return 3;
    case SM_CXFRAME:
    case SM_CYFRAME:
        return 4;
    case SM_CXICON:
    case SM_CYICON:
    case SM_CXCURSOR:
    case SM_CYCURSOR:
        return 32;
    case SM_CXSMICON:
    case SM_CYSMICON:
        return 16;
    case SM_CXSIZE:
    case SM_CYSIZE:
        return 18;
    case SM_MOUSEPRESENT:
        return 1;
    default:
        return 0;
    }
}

static BOOL WBAdjustWindowRect(RECT *rect, DWORD style, BOOL menu,
                               DWORD ex_style) {
    if (rect == NULL) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    /* SDL windows have no OS-owned non-client area.  Word's native backend
       draws and reserves its caption, menu, dialog frame, and client edges
       inside the window surface, so the client and window rectangles are
       deliberately identical here.  Return success: callers distinguish a
       supported identity transform from the old failing weak stub. */
    (void)style;
    (void)menu;
    (void)ex_style;
    return TRUE;
}

BOOL AdjustWindowRectEx(RECT *rect, DWORD style, BOOL menu, DWORD ex_style) {
    return WBAdjustWindowRect(rect, style, menu, ex_style);
}

BOOL AdjustWindowRect(RECT *rect, DWORD style, BOOL menu) {
    /* The backend's legacy Word windows deliberately model the client and
     * window rectangles as identical.  Opus uses this API for its zoomed MDI
     * child and then lays the ribbon/ruler out inside that rectangle; adding
     * a synthetic frame here shifts the document chrome off-screen.  The
     * common-dialog path that needs real non-client geometry calls the Ex
     * form above. */
    (void)style;
    (void)menu;
    if (rect == NULL) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return TRUE;
}

DWORD GetSysColor(int index) {
    switch (index) {
    case COLOR_WINDOW:
    case COLOR_BTNHIGHLIGHT:
        return RGB(255, 255, 255);
    case COLOR_WINDOWTEXT:
    case COLOR_MENUTEXT:
    case COLOR_BTNTEXT:
    case COLOR_CAPTIONTEXT:
    case COLOR_WINDOWFRAME:
        return RGB(0, 0, 0);
    case COLOR_HIGHLIGHT:
    case COLOR_ACTIVECAPTION:
        return RGB(0, 0, 128);
    case COLOR_HIGHLIGHTTEXT:
        return RGB(255, 255, 255);
    case COLOR_APPWORKSPACE:
    case COLOR_BTNSHADOW:
    case COLOR_GRAYTEXT:
        return RGB(128, 128, 128);
    case COLOR_BACKGROUND:
        return RGB(0, 128, 128);
    default:
        return RGB(192, 192, 192); /* menu, button face, scrollbars */
    }
}

HBRUSH GetSysColorBrush(int index) {
    static HBRUSH cache[32];
    if (index < 0 || index >= 32) {
        index = COLOR_WINDOW;
    }
    if (cache[index] == NULL) {
        cache[index] = CreateSolidBrush(GetSysColor(index));
    }
    return cache[index];
}
