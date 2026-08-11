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

static WBMenu *WBMenuFromHandle(HMENU h) {
    WBMenu *m = (WBMenu *)WBHandleDecode((void *)h);
    return (m != NULL && m->magic == WB_MENU_MAGIC) ? m : NULL;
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
    dev.left = left;
    dev.top = top;
    dev.right = right;
    dev.bottom = bottom;
    clip.left = dc->s.clip.x;
    clip.top = dc->s.clip.y;
    clip.right = dc->s.clip.x + dc->s.clip.w;
    clip.bottom = dc->s.clip.y + dc->s.clip.h;
    if (WBRectIntersect(&out, &dev, &clip)) {
        r.x = (int)out.left;
        r.y = (int)out.top;
        r.w = (int)(out.right - out.left);
        r.h = (int)(out.bottom - out.top);
        SDL_FillRect(dc->target, &r, WBMapColor(dc->target, color));
    }
}

void WBDrawMenuBarForWindow(WBWindow *w) {
    WBDC *dc;
    int x, i;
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
