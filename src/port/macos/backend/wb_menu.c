/*
 * USER menu data model. Word 1.1a builds its menu bar through the Win16
 * menu API at startup and consults it constantly (ChangeMenu, check marks,
 * grey state, ImnuFromHMenu walks GetSubMenu). This implements the MODEL
 * faithfully; menu-bar drawing and tracking are a later rendering feature.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#include "wb_internal.h"

#define WB_MENU_MAGIC 0x57424D55u /* 'WBMU' */

typedef struct WBMenuItem {
    UINT id;
    UINT flags;
    struct WBMenu *submenu;
    char text[128];
} WBMenuItem;

typedef struct WBMenu {
    unsigned magic;
    int count;
    int capacity;
    WBMenuItem *items;
} WBMenu;

int WBUseNativeMenu(void) {
    const char *classic = getenv("WB_CLASSIC_MENU");
    return g_wb.initialized && !g_wb.headless &&
           !(classic != NULL && classic[0] == '1');
}

static WBMenu *WBMenuFromHandle(HMENU h) {
    WBMenu *m = (WBMenu *)WBHandleDecode((void *)h);
    return (m != NULL && m->magic == WB_MENU_MAGIC) ? m : NULL;
}

/* Read-only bridge surface used by wb_native_menu.m. Keeping AppKit out of
 * this file leaves HMENU as the single source of menu semantics. */
int WBMenuNativeCount(void *menu) {
    WBMenu *m = (WBMenu *)menu;
    return m != NULL && m->magic == WB_MENU_MAGIC ? m->count : 0;
}

const char *WBMenuNativeText(void *menu, int index) {
    WBMenu *m = (WBMenu *)menu;
    return m != NULL && m->magic == WB_MENU_MAGIC && index >= 0 &&
                   index < m->count
               ? m->items[index].text
               : "";
}

unsigned WBMenuNativeFlags(void *menu, int index) {
    WBMenu *m = (WBMenu *)menu;
    return m != NULL && m->magic == WB_MENU_MAGIC && index >= 0 &&
                   index < m->count
               ? m->items[index].flags
               : MF_DISABLED;
}

unsigned WBMenuNativeCommand(void *menu, int index) {
    WBMenu *m = (WBMenu *)menu;
    return m != NULL && m->magic == WB_MENU_MAGIC && index >= 0 &&
                   index < m->count
               ? m->items[index].id
               : 0;
}

void *WBMenuNativeSubmenu(void *menu, int index) {
    WBMenu *m = (WBMenu *)menu;
    return m != NULL && m->magic == WB_MENU_MAGIC && index >= 0 &&
                   index < m->count
               ? m->items[index].submenu
               : NULL;
}

void WBMenuNativePrepare(void *owner, void *root, void *popup,
                         int top_index) {
    WBWindow *w = (WBWindow *)owner;
    WBMenu *bar = (WBMenu *)root;
    WBMenu *sub = (WBMenu *)popup;
    if (w == NULL || w->magic != WB_MAGIC_WINDOW || w->wndproc == NULL ||
        bar == NULL || bar->magic != WB_MENU_MAGIC || sub == NULL ||
        sub->magic != WB_MENU_MAGIC) {
        return;
    }
    w->wndproc((HWND)WBHandleEncode((void *)w), WM_INITMENU,
               (WPARAM)WBHandleEncode((void *)bar), 0);
    w->wndproc((HWND)WBHandleEncode((void *)w), WM_INITMENUPOPUP,
               (WPARAM)WBHandleEncode((void *)sub),
               MAKELPARAM(top_index < 0 ? 0 : top_index, 0));
}

void WBMenuNativeInvoke(void *owner, unsigned command) {
    WBWindow *w = (WBWindow *)owner;
    if (w != NULL && w->magic == WB_MAGIC_WINDOW && command != 0) {
        if (w->wndproc != NULL) {
            w->wndproc((HWND)WBHandleEncode((void *)w), WM_MENUSELECT,
                       MAKEWPARAM(0, 0xffff), 0);
        }
        WBPostMessage(w, WM_COMMAND, (WPARAM)command, 0);
    }
}

void WBMenuNativeClose(void *owner) {
    WBWindow *w = (WBWindow *)owner;
    if (w != NULL && w->magic == WB_MAGIC_WINDOW)
        WBPostMessage(w, WM_CLOSE, 0, 0);
}

/* Internal resolver for other backend files (wb_window.c CreateWindow). */
struct WBMenu *WBMenuResolve(HMENU h) { return WBMenuFromHandle(h); }

static WBMenuItem *WBMenuInsertAt(WBMenu *m, int index) {
    if (m->count == m->capacity) {
        int cap = m->capacity ? m->capacity * 2 : 8;
        WBMenuItem *items = realloc(m->items, (size_t)cap * sizeof(*items));
        if (items == NULL) return NULL;
        m->items = items;
        m->capacity = cap;
    }
    if (index < 0 || index > m->count) index = m->count;
    memmove(m->items + index + 1, m->items + index,
            (size_t)(m->count - index) * sizeof(*m->items));
    m->count++;
    memset(&m->items[index], 0, sizeof(m->items[index]));
    return &m->items[index];
}

static void WBMenuCopyTextA(WBMenuItem *item, LPCSTR text, UINT flags) {
    if ((flags & MF_BITMAP) == 0 && text != NULL &&
        (uintptr_t)text > 0xffff) {
        snprintf(item->text, sizeof(item->text), "%s", text);
    } else {
        item->text[0] = '\0';
    }
}

static int WBMenuFindByCommand(WBMenu *m, UINT id, WBMenu **owner) {
    int i;
    for (i = 0; i < m->count; ++i) {
        if (m->items[i].submenu != NULL) {
            int r = WBMenuFindByCommand(m->items[i].submenu, id, owner);
            if (r >= 0) return r;
        } else if (m->items[i].id == id) {
            *owner = m;
            return i;
        }
    }
    return -1;
}

HMENU CreateMenu(void) {
    WBMenu *m = WBLowAlloc(sizeof(WBMenu));
    m->magic = WB_MENU_MAGIC;
    return (HMENU)WBHandleEncode((void *)(m));
}

HMENU CreatePopupMenu(void) { return CreateMenu(); }

BOOL DestroyMenu(HMENU h) {
    WBMenu *m = WBMenuFromHandle(h);
    int i;
    if (m == NULL) return FALSE;
    for (i = 0; i < m->count; ++i) {
        if (m->items[i].submenu != NULL) {
            DestroyMenu((HMENU)m->items[i].submenu);
        }
    }
    free(m->items);
    m->magic = 0;
    WBLowFree(m);
    return TRUE;
}

BOOL IsMenu(HMENU h) { return WBMenuFromHandle(h) != NULL; }

BOOL AppendMenuA(HMENU h, UINT flags, UINT_PTR id, LPCSTR text) {
    WBMenu *m;
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] AppendMenuA(h=%p, flags=%x, id=%lx, text=%p)\n",
                (void *)h, flags, (unsigned long)id, (const void *)text);
    }
    m = WBMenuFromHandle(h);
    WBMenuItem *item;
    if (m == NULL || (item = WBMenuInsertAt(m, m->count)) == NULL)
        return FALSE;
    item->flags = flags;
    if (flags & MF_POPUP) {
        item->submenu = WBMenuFromHandle((HMENU)id);
    } else {
        item->id = (UINT)id;
    }
    WBMenuCopyTextA(item, text, flags);
    WBMacNativeMenuSync();
    return TRUE;
}

BOOL InsertMenuA(HMENU h, UINT position, UINT flags, UINT_PTR id,
                 LPCSTR text) {
    WBMenu *m = WBMenuFromHandle(h);
    WBMenuItem *item;
    int index;
    if (m == NULL) return FALSE;
    if (flags & MF_BYPOSITION) {
        index = (position == (UINT)-1) ? m->count : (int)position;
    } else {
        WBMenu *owner = NULL;
        index = WBMenuFindByCommand(m, position, &owner);
        if (index >= 0) m = owner; else index = m->count;
    }
    if ((item = WBMenuInsertAt(m, index)) == NULL) return FALSE;
    item->flags = flags;
    if (flags & MF_POPUP) {
        item->submenu = WBMenuFromHandle((HMENU)id);
    } else {
        item->id = (UINT)id;
    }
    WBMenuCopyTextA(item, text, flags);
    WBMacNativeMenuSync();
    return TRUE;
}

static WBMenuItem *WBMenuLocate(WBMenu *m, UINT position, UINT flags,
                                WBMenu **owner) {
    if (flags & MF_BYPOSITION) {
        *owner = m;
        return (position < (UINT)m->count) ? &m->items[position] : NULL;
    }
    {
        int i = WBMenuFindByCommand(m, position, owner);
        return i >= 0 ? &(*owner)->items[i] : NULL;
    }
}

BOOL ModifyMenuA(HMENU h, UINT position, UINT flags, UINT_PTR id,
                 LPCSTR text) {
    WBMenu *m = WBMenuFromHandle(h), *owner;
    WBMenuItem *item;
    if (m == NULL || (item = WBMenuLocate(m, position, flags, &owner)) == NULL)
        return FALSE;
    item->flags = flags;
    if (flags & MF_POPUP) {
        item->submenu = WBMenuFromHandle((HMENU)id);
    } else {
        item->id = (UINT)id;
        item->submenu = NULL;
    }
    WBMenuCopyTextA(item, text, flags);
    WBMacNativeMenuSync();
    return TRUE;
}

BOOL DeleteMenu(HMENU h, UINT position, UINT flags) {
    WBMenu *m = WBMenuFromHandle(h), *owner;
    WBMenuItem *item;
    if (m == NULL || (item = WBMenuLocate(m, position, flags, &owner)) == NULL)
        return FALSE;
    if (item->submenu != NULL) DestroyMenu((HMENU)item->submenu);
    memmove(item, item + 1,
            (size_t)(owner->count - (item - owner->items) - 1) *
                sizeof(*item));
    owner->count--;
    WBMacNativeMenuSync();
    return TRUE;
}

BOOL RemoveMenu(HMENU h, UINT position, UINT flags) {
    WBMenu *m = WBMenuFromHandle(h), *owner;
    WBMenuItem *item;
    if (m == NULL || (item = WBMenuLocate(m, position, flags, &owner)) == NULL)
        return FALSE;
    /* RemoveMenu does NOT destroy the popup. */
    memmove(item, item + 1,
            (size_t)(owner->count - (item - owner->items) - 1) *
                sizeof(*item));
    owner->count--;
    WBMacNativeMenuSync();
    return TRUE;
}

int GetMenuItemCount(HMENU h) {
    WBMenu *m = WBMenuFromHandle(h);
    return m != NULL ? m->count : -1;
}

UINT GetMenuItemID(HMENU h, int position) {
    WBMenu *m = WBMenuFromHandle(h);
    if (m == NULL || position < 0 || position >= m->count) return (UINT)-1;
    if (m->items[position].submenu != NULL) return (UINT)-1;
    return m->items[position].id;
}

HMENU GetSubMenu(HMENU h, int position) {
    WBMenu *m = WBMenuFromHandle(h);
    if (m == NULL || position < 0 || position >= m->count) return NULL;
    return (HMENU)WBHandleEncode((void *)(m->items[position].submenu));
}

UINT GetMenuState(HMENU h, UINT id, UINT flags) {
    WBMenu *m = WBMenuFromHandle(h), *owner;
    WBMenuItem *item;
    if (m == NULL || (item = WBMenuLocate(m, id, flags, &owner)) == NULL)
        return (UINT)-1;
    if (item->submenu != NULL) {
        return (UINT)((item->flags & 0xff00) |
                      ((UINT)item->submenu->count << 8));
    }
    return item->flags & 0xffff;
}

DWORD CheckMenuItem(HMENU h, UINT id, UINT flags) {
    WBMenu *m = WBMenuFromHandle(h), *owner;
    WBMenuItem *item;
    DWORD previous;
    if (m == NULL || (item = WBMenuLocate(m, id, flags, &owner)) == NULL)
        return (DWORD)-1;
    previous = item->flags & MF_CHECKED;
    item->flags = (item->flags & ~MF_CHECKED) | (flags & MF_CHECKED);
    WBMacNativeMenuSync();
    return previous;
}

BOOL EnableMenuItem(HMENU h, UINT id, UINT flags) {
    WBMenu *m = WBMenuFromHandle(h), *owner;
    WBMenuItem *item;
    BOOL previous;
    if (m == NULL || (item = WBMenuLocate(m, id, flags, &owner)) == NULL)
        return (BOOL)-1;
    previous = (BOOL)(item->flags & (MF_GRAYED | MF_DISABLED));
    item->flags = (item->flags & ~(MF_GRAYED | MF_DISABLED)) |
                  (flags & (MF_GRAYED | MF_DISABLED));
    WBMacNativeMenuSync();
    return previous;
}

int GetMenuStringA(HMENU h, UINT id, LPSTR out, int max, UINT flags) {
    WBMenu *m = WBMenuFromHandle(h), *owner;
    WBMenuItem *item;
    if (m == NULL || (item = WBMenuLocate(m, id, flags, &owner)) == NULL ||
        max <= 0)
        return 0;
    snprintf(out, (size_t)max, "%s", item->text);
    return (int)strlen(out);
}

/* Win16 name used directly by the engine (FInsertSystemMenu probes item 0
 * of the menu bar with it; a zero-return stub made Word delete "File"). */
int GetMenuString(HMENU h, UINT id, LPSTR out, int max, UINT flags) {
    return GetMenuStringA(h, id, out, max, flags);
}

int GetMenuStringW(HMENU h, UINT id, wchar_t *out, int max, UINT flags) {
    char buffer[128];
    int i, n = GetMenuStringA(h, id, buffer, (int)sizeof(buffer), flags);
    if (max <= 0) return 0;
    if (n >= max) n = max - 1;
    for (i = 0; i < n; ++i) out[i] = (wchar_t)(unsigned char)buffer[i];
    out[n] = 0;
    return n;
}

/* ---- menu bar: SetMenu/GetMenu/DrawMenuBar ------------------------------ */

/* Fill an axis-aligned device-space rect on dc->target, honoring dc clip. */
static void WBMenuFillDev(WBDC *dc, int left, int top, int right, int bottom,
                          COLORREF color) {
    RECT dev, clip, out;
    SDL_Rect r;
    int scale = WBRenderScale(dc);
    dev.left = left;
    dev.top = top;
    dev.right = right;
    dev.bottom = bottom;
    clip.left = dc->s.clip.x;
    clip.top = dc->s.clip.y;
    clip.right = dc->s.clip.x + dc->s.clip.w;
    clip.bottom = dc->s.clip.y + dc->s.clip.h;
    if (WBRectIntersect(&out, &dev, &clip)) {
        r.x = (int)out.left * scale;
        r.y = (int)out.top * scale;
        r.w = (int)(out.right - out.left) * scale;
        r.h = (int)(out.bottom - out.top) * scale;
        SDL_FillRect(dc->target, &r, WBMapColor(dc->target, color));
    }
}

/* Strip '&' accelerator markers and Win16 layout control chars. */
static int WBMenuLabel(const WBMenuItem *item, char *out, int cap) {
    int si, di = 0;
    for (si = 0; item->text[si] != '\0' && di < cap - 1; ++si) {
        if (item->text[si] != '&' && (unsigned char)item->text[si] >= 0x20) {
            out[di++] = item->text[si];
        }
    }
    out[di] = '\0';
    return di;
}

/* Bar layout shared by drawing and hit-testing: for item i, text draws at
 * window-x *text_x and the clickable cell spans [*cell_l, *cell_r).
 * Returns 0 for items that don't occupy a bar cell. */
static int WBMenuBarCell(WBDC *dc, const WBMenu *bar, int index, int *text_x,
                         int *cell_l, int *cell_r, char *label, int cap) {
    int x = 8, i;
    for (i = 0; i < bar->count; ++i) {
        const WBMenuItem *item = &bar->items[i];
        int di;
        SIZE sz;
        if ((item->flags & MF_SEPARATOR) || item->text[0] == '\0') {
            if (i == index) return 0;
            continue;
        }
        di = WBMenuLabel(item, label, cap);
        if (!WBMeasureText(dc, label, di, &sz)) {
            sz.cx = 26;
        }
        if (i == index) {
            *text_x = x;
            *cell_l = x - 7;
            *cell_r = x + (int)sz.cx + 7;
            return 1;
        }
        x += (int)sz.cx + 14;
    }
    return 0;
}

static void WBMenuBarReinvertIfTracking(WBWindow *w);

void WBDrawMenuBarForWindow(WBWindow *w) {
    WBDC *dc;
    int x, i;
    if (WBUseNativeMenu()) {
        /* AppKit owns presentation; model mutations and menu-open callbacks
         * synchronize it. EndPaint calls this frequently, so do no work. */
        return;
    }
    if (w == NULL || w->menu == NULL || w->menu->count == 0 ||
        !WBWindowVisible(w)) {
        return;
    }
    dc = WBCreateScreenDC(w);
    if (dc == NULL) {
        return;
    }
    /* The DC is a CLIENT dc (origin/clip below the bar); rewind it to
     * cover the nonclient bar strip. */
    {
        RECT scr = {0, 0, g_wb.screen_w, g_wb.screen_h};
        RECT clip;
        WBRectIntersect(&clip, &w->rect, &scr);
        dc->s.org_x = (int)w->rect.left;
        dc->s.org_y = (int)w->rect.top;
        dc->s.clip.x = (int)clip.left;
        dc->s.clip.y = (int)clip.top;
        dc->s.clip.w = (int)(clip.right - clip.left);
        dc->s.clip.h = (int)(clip.bottom - clip.top);
    }
    /* White bar with a thin black line underneath (classic Win3.x). */
    WBMenuFillDev(dc, (int)w->rect.left, (int)w->rect.top, (int)w->rect.right,
                  (int)w->rect.top + WB_MENU_BAR_H - 1, RGB(255, 255, 255));
    WBMenuFillDev(dc, (int)w->rect.left, (int)w->rect.top + WB_MENU_BAR_H - 1,
                  (int)w->rect.right, (int)w->rect.top + WB_MENU_BAR_H,
                  RGB(0, 0, 0));
    dc->s.bk_mode = TRANSPARENT;
    dc->s.text_color = RGB(0, 0, 0);
    x = 8; /* logical (window) coordinates */
    for (i = 0; i < w->menu->count; ++i) {
        const WBMenuItem *item = &w->menu->items[i];
        char label[128];
        int si, di = 0;
        SIZE sz;
        if ((item->flags & MF_SEPARATOR) || item->text[0] == '\0') {
            continue;
        }
        for (si = 0; item->text[si] != '\0' && di < (int)sizeof(label) - 1;
             ++si) {
            /* Skip '&' accelerators and Win16 layout control chars
             * ('\b' right-flushes the Help item on real Windows). */
            if (item->text[si] != '&' &&
                (unsigned char)item->text[si] >= 0x20) {
                label[di++] = item->text[si];
            }
        }
        label[di] = '\0';
        WBDrawTextRun(dc, x, 2, label, di, NULL, 0);
        if (WBMeasureText(dc, label, di, &sz)) {
            x += (int)sz.cx + 14;
        } else {
            x += 40;
        }
    }
    WBDestroyDC(dc);
    g_wb.present_dirty = 1;
    /* Any repaint of the bar (e.g. EndPaint's ancestor-bar refresh after a
     * status-line paint) must not wipe the open/highlighted cell. */
    WBMenuBarReinvertIfTracking(w);
}

/* SetMenu deliberately has no shim prototype (win32_stubs2.c carries a K&R
 * weak default); this strong definition wins at link time. */
BOOL SetMenu(HWND hwnd, HMENU hmenu) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] SetMenu(hwnd=%p -> %p, hmenu=%p)\n",
                (void *)hwnd, (void *)w, (void *)hmenu);
    }
    if (w == NULL) {
        return FALSE;
    }
    w->menu = WBMenuFromHandle(hmenu); /* NULL detaches the menu */
    if (WBUseNativeMenu()) {
        WBMacNativeMenuSet(w, w->menu);
        return TRUE;
    }
    WBDrawMenuBarForWindow(w);
    return TRUE;
}

HMENU GetMenu(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (w == NULL || w->menu == NULL) {
        return NULL;
    }
    return (HMENU)WBHandleEncode((void *)w->menu);
}

BOOL DrawMenuBar(HWND hwnd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (w == NULL) {
        return FALSE;
    }
    WBDrawMenuBarForWindow(w);
    return TRUE;
}

/* ---- mouse menu tracking ------------------------------------------------ */
/*
 * Modal-less Win3.x menu tracking: clicking the bar opens one popup drawn
 * straight over the framebuffer (pixels beneath are saved and restored on
 * close). wb_input.c routes all mouse input here while active.
 */

#define WB_MENU_ITEM_MAX 64
#define WB_MENU_ITEM_H 18
#define WB_MENU_SEP_H 9
#define WB_MENU_GUTTER 16

typedef struct WBMenuTrackState {
    int active;
    WBWindow *owner;
    int bar_index;
    RECT cell;       /* screen rect of the open bar cell */
    WBMenu *popup;
    RECT popup_rect; /* screen rect of the popup incl. border */
    int hot;         /* highlighted popup item, or -1 */
    int init_sent;   /* WM_INITMENU sent once per tracking session */
    SDL_Surface *saved;
    int item_top[WB_MENU_ITEM_MAX]; /* y offsets within popup */
} WBMenuTrackState;

static WBMenuTrackState g_track;

int WBMenuTrackActive(void) { return g_track.active; }

static WBDC *WBMenuWholeScreenDC(WBWindow *w) {
    WBDC *dc = WBCreateScreenDC(w);
    if (dc == NULL) return NULL;
    dc->s.org_x = 0;
    dc->s.org_y = 0;
    dc->s.clip.x = 0;
    dc->s.clip.y = 0;
    dc->s.clip.w = g_wb.screen_w;
    dc->s.clip.h = g_wb.screen_h;
    dc->s.bk_mode = TRANSPARENT;
    return dc;
}

static int WBMenuItemSelectable(const WBMenuItem *item) {
    return (item->flags & MF_SEPARATOR) == 0 && item->submenu == NULL &&
           (item->flags & (MF_GRAYED | MF_DISABLED)) == 0;
}

/* Draw (or redraw) the open popup; hot item inverted. */
static void WBMenuPopupDraw(void) {
    WBDC *dc = WBMenuWholeScreenDC(g_track.owner);
    WBMenu *m = g_track.popup;
    const RECT *pr = &g_track.popup_rect;
    int i;
    if (dc == NULL) return;
    /* 1px black border, white interior. */
    WBMenuFillDev(dc, (int)pr->left, (int)pr->top, (int)pr->right,
                  (int)pr->bottom, RGB(0, 0, 0));
    WBMenuFillDev(dc, (int)pr->left + 1, (int)pr->top + 1, (int)pr->right - 1,
                  (int)pr->bottom - 1, RGB(255, 255, 255));
    for (i = 0; i < m->count && i < WB_MENU_ITEM_MAX; ++i) {
        const WBMenuItem *item = &m->items[i];
        int iy = (int)pr->top + g_track.item_top[i];
        if (item->flags & MF_SEPARATOR) {
            WBMenuFillDev(dc, (int)pr->left + 1, iy + WB_MENU_SEP_H / 2,
                          (int)pr->right - 1, iy + WB_MENU_SEP_H / 2 + 1,
                          RGB(0, 0, 0));
            continue;
        }
        {
            char label[128];
            int di = WBMenuLabel(item, label, (int)sizeof(label));
            int grayed = (item->flags & (MF_GRAYED | MF_DISABLED)) != 0;
            int hot = (i == g_track.hot);
            if (hot) {
                WBMenuFillDev(dc, (int)pr->left + 1, iy, (int)pr->right - 1,
                              iy + WB_MENU_ITEM_H, RGB(0, 0, 0));
            }
            dc->s.text_color = hot ? RGB(255, 255, 255)
                               : grayed ? RGB(128, 128, 128)
                                        : RGB(0, 0, 0);
            WBDrawTextRun(dc, (int)pr->left + WB_MENU_GUTTER, iy + 2, label,
                          di, NULL, 0);
            if (item->flags & MF_CHECKED) {
                /* small check glyph in the gutter */
                COLORREF c = hot ? RGB(255, 255, 255) : RGB(0, 0, 0);
                int gx = (int)pr->left + 4, gy = iy + 8;
                int k;
                for (k = 0; k < 2; ++k) {
                    WBMenuFillDev(dc, gx + k, gy + k + 2, gx + k + 2,
                                  gy + k + 4, c);
                }
                for (k = 0; k < 4; ++k) {
                    WBMenuFillDev(dc, gx + 2 + k, gy + 3 - k, gx + 4 + k,
                                  gy + 5 - k, c);
                }
            }
        }
    }
    WBDestroyDC(dc);
    g_wb.present_dirty = 1;
}

/* Invert the open bar cell (classic Win3.x pressed look). */
static void WBMenuBarInvertCell(void) {
    WBWindow *w = g_track.owner;
    WBDC *dc = WBMenuWholeScreenDC(w);
    char label[128];
    int text_x, cl, cr;
    if (dc == NULL) return;
    if (WBMenuBarCell(dc, w->menu, g_track.bar_index, &text_x, &cl, &cr,
                      label, (int)sizeof(label))) {
        int l = (int)w->rect.left;
        WBMenuFillDev(dc, l + cl, (int)w->rect.top, l + cr,
                      (int)w->rect.top + WB_MENU_BAR_H - 1, RGB(0, 0, 0));
        dc->s.text_color = RGB(255, 255, 255);
        WBDrawTextRun(dc, l + text_x, (int)w->rect.top + 2, label,
                      (int)strlen(label), NULL, 0);
    }
    WBDestroyDC(dc);
    g_wb.present_dirty = 1;
}

static void WBMenuBarReinvertIfTracking(WBWindow *w) {
    if (g_track.active && g_track.owner == w) {
        WBMenuBarInvertCell();
    }
}

static void WBMenuPopupClose(int expose) {
    RECT exposed = g_track.popup_rect;
    int had_popup = g_track.popup != NULL;
    if (g_track.saved != NULL) {
        SDL_Rect dst;
        dst.x = (int)g_track.popup_rect.left * g_wb.render_scale;
        dst.y = (int)g_track.popup_rect.top * g_wb.render_scale;
        dst.w = g_track.saved->w;
        dst.h = g_track.saved->h;
        SDL_BlitSurface(g_track.saved, NULL, g_wb.screen, &dst);
        SDL_FreeSurface(g_track.saved);
        g_track.saved = NULL;
        g_wb.present_dirty = 1;
    }
    /* The saved pixels are only an instantaneous close result. Word may
     * repaint or scroll beneath a tracked menu, making that snapshot stale;
     * rebuild the exposed layers through normal WM_PAINT as well. */
    if (had_popup && expose) {
        WBExposeRect(&exposed);
    }
    g_track.popup = NULL;
    g_track.hot = -1;
}

void WBMenuTrackCancel(void) {
    if (!g_track.active) return;
    /* The opaque pre-init framebuffer snapshot is authoritative while classic
     * menu tracking suspends Word's outer UI updates. */
    WBMenuPopupClose(0);
    g_track.active = 0;
    g_track.init_sent = 0;
    /* Repaint the bar to clear the inverted cell. */
    WBDrawMenuBarForWindow(g_track.owner);
    g_track.owner = NULL;
}

/* Compute geometry, save the covered pixels, notify the app, draw. */
static void WBMenuPopupOpen(int bar_index) {
    WBWindow *w = g_track.owner;
    WBMenuItem *bi;
    WBMenu *popup;
    SDL_Surface *pre_init = NULL;
    WBDC *dc;
    char label[128];
    int text_x, cl, cr, i, width, height;
    if (w == NULL || w->menu == NULL || bar_index < 0 ||
        bar_index >= w->menu->count) {
        WBMenuTrackCancel();
        return;
    }
    /* Switching restores the exact saved pixels and immediately draws the
     * replacement menu; only a final close needs an exposure repaint. */
    WBMenuPopupClose(0);
    bi = &w->menu->items[bar_index];
    g_track.bar_index = bar_index;
    if (bi->submenu == NULL) {
        /* Bar item with a direct command id (rare): fire and stop. */
        UINT id = bi->id;
        int ok = WBMenuItemSelectable(bi);
        WBMenuTrackCancel();
        if (ok) WBPostMessage(w, WM_COMMAND, (WPARAM)id, 0);
        return;
    }
    popup = bi->submenu;
    /* WM_INITMENU/WM_INITMENUPOPUP may run Word's command-status update code,
     * which can repaint transparent toolbar text before we know the popup's
     * final enabled-item geometry.  Preserve the pre-callback framebuffer so
     * close restores what was actually visible when tracking began, rather
     * than a text-over-text intermediate image. */
    if (g_wb.screen != NULL) {
        pre_init = SDL_CreateRGBSurfaceWithFormat(
            0, g_wb.screen->w, g_wb.screen->h, 32,
            g_wb.screen->format->format);
        if (pre_init != NULL) {
            SDL_SetSurfaceBlendMode(pre_init, SDL_BLENDMODE_NONE);
            SDL_BlitSurface(g_wb.screen, NULL, pre_init, NULL);
        }
    }
    if (!g_track.init_sent && w->wndproc != NULL) {
        w->wndproc((HWND)WBHandleEncode((void *)w), WM_INITMENU,
                   (WPARAM)WBHandleEncode((void *)w->menu), 0);
        g_track.init_sent = 1;
    }
    if (w->wndproc != NULL) {
        w->wndproc((HWND)WBHandleEncode((void *)w), WM_INITMENUPOPUP,
                   (WPARAM)WBHandleEncode((void *)popup),
                   MAKELPARAM(bar_index, 0));
    }
    dc = WBMenuWholeScreenDC(w);
    if (dc == NULL) {
        if (pre_init != NULL) SDL_FreeSurface(pre_init);
        WBMenuTrackCancel();
        return;
    }
    if (!WBMenuBarCell(dc, w->menu, bar_index, &text_x, &cl, &cr, label,
                       (int)sizeof(label))) {
        WBDestroyDC(dc);
        if (pre_init != NULL) SDL_FreeSurface(pre_init);
        WBMenuTrackCancel();
        return;
    }
    g_track.cell.left = w->rect.left + cl;
    g_track.cell.right = w->rect.left + cr;
    g_track.cell.top = w->rect.top;
    g_track.cell.bottom = w->rect.top + WB_MENU_BAR_H;
    width = 60;
    height = 2; /* borders */
    for (i = 0; i < popup->count && i < WB_MENU_ITEM_MAX; ++i) {
        const WBMenuItem *item = &popup->items[i];
        g_track.item_top[i] = height - 1; /* inside top border */
        if (item->flags & MF_SEPARATOR) {
            height += WB_MENU_SEP_H;
        } else {
            SIZE sz;
            int di = WBMenuLabel(item, label, (int)sizeof(label));
            if (WBMeasureText(dc, label, di, &sz) &&
                (int)sz.cx + WB_MENU_GUTTER + 12 > width) {
                width = (int)sz.cx + WB_MENU_GUTTER + 12;
            }
            height += WB_MENU_ITEM_H;
        }
    }
    WBDestroyDC(dc);
    g_track.popup_rect.left = g_track.cell.left;
    g_track.popup_rect.top = w->rect.top + WB_MENU_BAR_H;
    if (g_track.popup_rect.left + width > g_wb.screen_w) {
        g_track.popup_rect.left = g_wb.screen_w - width;
    }
    if (g_track.popup_rect.left < 0) g_track.popup_rect.left = 0;
    if (g_track.popup_rect.top + height > g_wb.screen_h) {
        height = g_wb.screen_h - (int)g_track.popup_rect.top;
    }
    g_track.popup_rect.right = g_track.popup_rect.left + width;
    g_track.popup_rect.bottom = g_track.popup_rect.top + height;
    g_track.popup = popup;
    g_track.hot = -1;
    g_track.saved = SDL_CreateRGBSurfaceWithFormat(
        0, width * g_wb.render_scale, height * g_wb.render_scale, 32,
        g_wb.screen->format->format);
    if (g_track.saved != NULL) {
        SDL_Rect src;
        /* These are opaque framebuffer snapshots, never alpha overlays.
         * SDL2 variants disagree on the default blend mode for a 32-bit
         * surface; blending a snapshot on restore changes antialiased glyph
         * edges by a level and leaves a visible popup-shaped repaint trace. */
        SDL_SetSurfaceBlendMode(g_track.saved, SDL_BLENDMODE_NONE);
        src.x = (int)g_track.popup_rect.left * g_wb.render_scale;
        src.y = (int)g_track.popup_rect.top * g_wb.render_scale;
        src.w = width * g_wb.render_scale;
        src.h = height * g_wb.render_scale;
        SDL_BlitSurface(pre_init != NULL ? pre_init : g_wb.screen, &src,
                        g_track.saved, NULL);
    }
    if (pre_init != NULL) SDL_FreeSurface(pre_init);
    WBMenuBarInvertCell();
    WBMenuPopupDraw();
}

/* Which bar item does screen x hit in w's bar? -1 if none. */
static int WBMenuBarIndexFromX(WBWindow *w, int x) {
    WBDC *dc = WBMenuWholeScreenDC(w);
    int i, found = -1;
    char label[128];
    if (dc == NULL || w->menu == NULL) {
        if (dc != NULL) WBDestroyDC(dc);
        return -1;
    }
    for (i = 0; i < w->menu->count; ++i) {
        int text_x, cl, cr;
        if (WBMenuBarCell(dc, w->menu, i, &text_x, &cl, &cr, label,
                          (int)sizeof(label)) &&
            x >= w->rect.left + cl && x < w->rect.left + cr) {
            found = i;
            break;
        }
    }
    WBDestroyDC(dc);
    return found;
}

void WBMenuTrackBegin(WBWindow *w, int screen_x) {
    int idx;
    if (g_track.active) WBMenuTrackCancel();
    if (w == NULL || w->menu == NULL) return;
    g_track.active = 1;
    g_track.owner = w;
    g_track.init_sent = 0;
    idx = WBMenuBarIndexFromX(w, screen_x);
    if (idx < 0) {
        WBMenuTrackCancel();
        return;
    }
    WBMenuPopupOpen(idx);
}

static int WBMenuPopupItemFromPoint(int x, int y) {
    const RECT *pr = &g_track.popup_rect;
    int i;
    if (g_track.popup == NULL || x < pr->left + 1 || x >= pr->right - 1 ||
        y < pr->top || y >= pr->bottom) {
        return -1;
    }
    for (i = 0; i < g_track.popup->count && i < WB_MENU_ITEM_MAX; ++i) {
        const WBMenuItem *item = &g_track.popup->items[i];
        int top = (int)pr->top + g_track.item_top[i];
        int h = (item->flags & MF_SEPARATOR) ? WB_MENU_SEP_H : WB_MENU_ITEM_H;
        if (y >= top && y < top + h) return i;
    }
    return -1;
}

static int WBMenuPointInBar(int x, int y) {
    WBWindow *w = g_track.owner;
    return w != NULL && x >= w->rect.left && x < w->rect.right &&
           y >= w->rect.top && y < w->rect.top + WB_MENU_BAR_H;
}

static void WBMenuSelectItem(int index) {
    WBWindow *w = g_track.owner;
    UINT id = g_track.popup->items[index].id;
    WBMenuTrackCancel();
    WBPostMessage(w, WM_COMMAND, (WPARAM)id, 0);
}

int WBMenuTrackHandleMouse(UINT msg, int x, int y) {
    int idx;
    if (!g_track.active) return 0;
    switch (msg) {
    case WM_MOUSEMOVE:
        idx = WBMenuPopupItemFromPoint(x, y);
        if (idx >= 0 && !WBMenuItemSelectable(&g_track.popup->items[idx])) {
            idx = -1; /* separators/grayed never highlight */
        }
        if (idx != g_track.hot) {
            g_track.hot = idx;
            WBMenuPopupDraw();
        }
        if (idx < 0 && WBMenuPointInBar(x, y)) {
            int bar = WBMenuBarIndexFromX(g_track.owner, x);
            if (bar >= 0 && bar != g_track.bar_index) {
                g_track.bar_index = bar; /* redraw re-inverts the new cell */
                WBDrawMenuBarForWindow(g_track.owner);
                WBMenuPopupOpen(bar);
            }
        }
        return 1;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        idx = WBMenuPopupItemFromPoint(x, y);
        if (idx >= 0) {
            if (WBMenuItemSelectable(&g_track.popup->items[idx])) {
                WBMenuSelectItem(idx);
            }
            return 1;
        }
        if (WBMenuPointInBar(x, y)) {
            int bar = WBMenuBarIndexFromX(g_track.owner, x);
            if (bar >= 0 && bar != g_track.bar_index) {
                g_track.bar_index = bar; /* redraw re-inverts the new cell */
                WBDrawMenuBarForWindow(g_track.owner);
                WBMenuPopupOpen(bar);
            } else {
                WBMenuTrackCancel(); /* re-click the open item: toggle */
            }
            return 1;
        }
        WBMenuTrackCancel(); /* click elsewhere: cancel, swallow the click */
        return 1;
    case WM_LBUTTONUP:
        idx = WBMenuPopupItemFromPoint(x, y);
        if (idx >= 0 && idx == g_track.hot &&
            WBMenuItemSelectable(&g_track.popup->items[idx])) {
            WBMenuSelectItem(idx); /* press-drag-release selection */
        }
        return 1;
    default:
        WBMenuTrackCancel(); /* other buttons cancel */
        return 1;
    }
}

/* ---- keyboard menu access (Alt+mnemonic, arrows, Enter) ----------------- */
/*
 * Classic Win3.x semantics. Two states beyond the mouse tracker:
 *  - "bar mode": Alt tapped alone; the bar cell is highlighted but no
 *    dropdown is open (g_track.active && g_track.popup == NULL).
 *  - popup open with a keyboard-driven hot item.
 * Keyboard-driven highlight changes also send WM_MENUSELECT + a synthetic
 * WM_ENTERIDLE(MSGF_MENU) so the engine paints status-line menu help
 * (wproc.c saves the params on MENUSELECT and draws on ENTERIDLE). The
 * mouse path deliberately does NOT send these, keeping the blessed
 * word_menus goldens pixel-identical.
 */

/* Mnemonic char (lowercased) of an item: the char after '&', or 0. */
static int WBMenuItemMnemonic(const WBMenuItem *item) {
    const char *p = strchr(item->text, '&');
    if (p != NULL && p[1] != '\0') {
        int c = (unsigned char)p[1];
        return (c >= 'A' && c <= 'Z') ? c + 32 : c;
    }
    return 0;
}

/* Does bar item i occupy a bar cell (non-separator, has text)? */
static int WBMenuBarItemReal(const WBMenu *bar, int i) {
    return (bar->items[i].flags & MF_SEPARATOR) == 0 &&
           bar->items[i].text[0] != '\0';
}

/* Next/previous real bar item from `from` in direction dir, wrapping. */
static int WBMenuBarStep(const WBMenu *bar, int from, int dir) {
    int i = from, n = bar->count, steps;
    if (n <= 0) return -1;
    for (steps = 0; steps < n; ++steps) {
        i += dir;
        if (i < 0) i = n - 1;
        if (i >= n) i = 0;
        if (WBMenuBarItemReal(bar, i)) return i;
    }
    return -1;
}

/* Next/previous selectable popup item from `from` (may be -1), wrapping. */
static int WBMenuPopupStep(const WBMenu *m, int from, int dir) {
    int n = (m->count < WB_MENU_ITEM_MAX) ? m->count : WB_MENU_ITEM_MAX;
    int i = from, steps;
    if (n <= 0) return -1;
    if (i < 0) i = (dir > 0) ? -1 : n; /* enter from either end */
    for (steps = 0; steps < n; ++steps) {
        i += dir;
        if (i < 0) i = n - 1;
        if (i >= n) i = 0;
        if (WBMenuItemSelectable(&m->items[i])) return i;
    }
    return -1;
}

/* Send WM_MENUSELECT for the current keyboard highlight, then a synthetic
 * WM_ENTERIDLE(MSGF_MENU) so the engine draws status-line menu help. */
static void WBMenuNotifySelect(void) {
    WBWindow *w = g_track.owner;
    WPARAM wp;
    LPARAM lp;
    if (w == NULL || w->wndproc == NULL) return;
    if (g_track.popup != NULL && g_track.hot >= 0) {
        const WBMenuItem *item = &g_track.popup->items[g_track.hot];
        wp = MAKEWPARAM(item->id, item->flags & 0xffff);
        lp = (LPARAM)(UINT_PTR)WBHandleEncode((void *)g_track.popup);
    } else {
        const WBMenuItem *bi = &w->menu->items[g_track.bar_index];
        wp = MAKEWPARAM(g_track.bar_index,
                        (bi->flags & 0xffff) | MF_POPUP | MF_HILITE);
        lp = (LPARAM)(UINT_PTR)WBHandleEncode((void *)w->menu);
    }
    w->wndproc((HWND)WBHandleEncode((void *)w), WM_MENUSELECT, wp, lp);
    w->wndproc((HWND)WBHandleEncode((void *)w), WM_ENTERIDLE,
               (WPARAM)MSGF_MENU, (LPARAM)(UINT_PTR)WBHandleEncode((void *)w));
}

/* Win32 "menu closed" notification so the engine restores the prompt. */
static void WBMenuNotifyClose(WBWindow *w) {
    if (w != NULL && w->wndproc != NULL) {
        w->wndproc((HWND)WBHandleEncode((void *)w), WM_MENUSELECT,
                   MAKEWPARAM(0, 0xffff), 0);
    }
}

/* Highlight bar cell `index` in bar mode (no popup). */
static void WBMenuBarHighlight(int index) {
    g_track.bar_index = index; /* bar redraw re-inverts this cell */
    WBDrawMenuBarForWindow(g_track.owner);
    WBMenuNotifySelect();
}

/* Open bar item `index`'s popup via keyboard: hot = first/last selectable. */
static void WBMenuKeyboardOpen(int index, int hot_from_end) {
    g_track.bar_index = index;
    WBDrawMenuBarForWindow(g_track.owner);
    WBMenuPopupOpen(index);
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] KbdOpen(%d): active=%d popup=%p\n", index,
                g_track.active, (void *)g_track.popup);
    }
    if (!g_track.active) return; /* direct-command bar item fired */
    if (g_track.popup != NULL) {
        g_track.hot = WBMenuPopupStep(g_track.popup, -1,
                                      hot_from_end ? -1 : 1);
        WBMenuPopupDraw();
    }
    WBMenuNotifySelect();
}

/* Activate the menu from the keyboard. ch == 0: Alt tap -> bar mode on the
 * first item. ch != 0: Alt+mnemonic -> open the matching dropdown. */
void WBMenuKeyboardActivate(WBWindow *w, int ch) {
    int i;
    if (w == NULL || w->menu == NULL || w->menu->count == 0) return;
    /* Native macOS menus use the system's Control-F2 keyboard navigation.
     * Do not draw the hidden framebuffer tracker for Option+mnemonics. */
    if (WBUseNativeMenu()) return;
    if (g_track.active) WBMenuTrackCancel();
    g_track.active = 1;
    g_track.owner = w;
    g_track.init_sent = 0;
    if (ch == 0) {
        i = WBMenuBarStep(w->menu, -1, 1);
        if (i < 0) {
            WBMenuTrackCancel();
            return;
        }
        g_track.bar_index = i;
        WBMenuBarInvertCell();
        WBMenuNotifySelect();
        return;
    }
    for (i = 0; i < w->menu->count; ++i) {
        if (WBMenuBarItemReal(w->menu, i) &&
            WBMenuItemMnemonic(&w->menu->items[i]) == ch) {
            g_track.bar_index = i;
            WBMenuKeyboardOpen(i, 0);
            return;
        }
    }
    g_track.active = 0; /* no match: quietly deactivate */
    g_track.owner = NULL;
}

/* Handle a key while menu tracking is active. Returns 1 (all keys are
 * consumed while the menu is up; menus are modal on real Windows too). */
int WBMenuTrackHandleKey(int vk) {
    WBMenu *bar;
    int i;
    if (!g_track.active) return 0;
    bar = g_track.owner->menu;
    switch (vk) {
    case VK_ESCAPE: {
        WBWindow *w = g_track.owner;
        WBMenuTrackCancel();
        WBMenuNotifyClose(w);
        return 1;
    }
    case VK_LEFT:
    case VK_RIGHT: {
        int dir = (vk == VK_RIGHT) ? 1 : -1;
        i = WBMenuBarStep(bar, g_track.bar_index, dir);
        if (i < 0) return 1;
        if (g_track.popup != NULL) {
            WBMenuKeyboardOpen(i, 0);
        } else {
            WBMenuBarHighlight(i);
        }
        return 1;
    }
    case VK_DOWN:
        if (g_track.popup == NULL) {
            WBMenuKeyboardOpen(g_track.bar_index, 0);
        } else {
            g_track.hot = WBMenuPopupStep(g_track.popup, g_track.hot, 1);
            WBMenuPopupDraw();
            WBMenuNotifySelect();
        }
        return 1;
    case VK_UP:
        if (g_track.popup == NULL) {
            WBMenuKeyboardOpen(g_track.bar_index, 1);
        } else {
            g_track.hot = WBMenuPopupStep(g_track.popup, g_track.hot, -1);
            WBMenuPopupDraw();
            WBMenuNotifySelect();
        }
        return 1;
    case VK_RETURN:
        if (g_track.popup == NULL) {
            WBMenuKeyboardOpen(g_track.bar_index, 0);
        } else if (g_track.hot >= 0 &&
                   WBMenuItemSelectable(&g_track.popup->items[g_track.hot])) {
            WBWindow *w = g_track.owner;
            WBMenuSelectItem(g_track.hot);
            WBMenuNotifyClose(w);
        }
        return 1;
    default:
        break;
    }
    /* Mnemonic letters/digits. */
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        int ch = (vk >= 'A' && vk <= 'Z') ? vk + 32 : vk;
        if (g_track.popup != NULL) {
            int n = (g_track.popup->count < WB_MENU_ITEM_MAX)
                        ? g_track.popup->count
                        : WB_MENU_ITEM_MAX;
            for (i = 0; i < n; ++i) {
                if (WBMenuItemMnemonic(&g_track.popup->items[i]) == ch &&
                    WBMenuItemSelectable(&g_track.popup->items[i])) {
                    WBWindow *w = g_track.owner;
                    WBMenuSelectItem(i);
                    WBMenuNotifyClose(w);
                    return 1;
                }
            }
        } else {
            for (i = 0; i < bar->count; ++i) {
                if (WBMenuBarItemReal(bar, i) &&
                    WBMenuItemMnemonic(&bar->items[i]) == ch) {
                    WBMenuKeyboardOpen(i, 0);
                    return 1;
                }
            }
        }
    }
    return 1;
}

/* Per-window system menu, created on first request with the standard
 * Win3.x entries (FCreateMw's "major assumptions" comment in open.c depends
 * on this exact shape, incl. the Switch To/SC_TASKLIST item it renames to
 * "Next Window"); Word also appends its "Run..." command at startup. */
HMENU GetSystemMenu(HWND hwnd, BOOL revert) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    if (w == NULL) {
        return NULL;
    }
    if (revert && w->sysmenu != NULL) {
        DestroyMenu((HMENU)w->sysmenu);
        w->sysmenu = NULL;
    }
    if (w->sysmenu == NULL) {
        HMENU h = CreateMenu();
        AppendMenuA(h, MF_STRING, SC_RESTORE, "&Restore");
        AppendMenuA(h, MF_STRING, SC_MOVE, "&Move");
        AppendMenuA(h, MF_STRING, SC_SIZE, "&Size");
        AppendMenuA(h, MF_STRING, SC_MINIMIZE, "Mi&nimize");
        AppendMenuA(h, MF_STRING, SC_MAXIMIZE, "Ma&ximize");
        AppendMenuA(h, MF_SEPARATOR, 0, NULL);
        AppendMenuA(h, MF_STRING, SC_CLOSE, "&Close");
        AppendMenuA(h, MF_SEPARATOR, 0, NULL);
        AppendMenuA(h, MF_STRING, SC_TASKLIST, "Switch &To...");
        w->sysmenu = (WBMenu *)WBMenuFromHandle(h);
    }
    return (HMENU)WBHandleEncode((void *)(w->sysmenu));
}
