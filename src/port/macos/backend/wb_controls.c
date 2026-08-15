/*
 * Minimal built-in USER control classes (STATIC / BUTTON / EDIT /
 * COMBOBOX / LISTBOX) for the SDL2 backend.
 *
 * Word 1.1's ribbon and SDM dialogs create these as real child windows and
 * drive them with the classic messages (WM_SETTEXT, CB_ADDSTRING,
 * CB_SETCURSEL, BM_SETCHECK, ...).  The goal here is plausible Win3.x
 * visuals — a sunken white box with text for edits/combos (plus a dropdown
 * arrow), a raised gray button, transparent label text — not a complete
 * control implementation.  List storage exists so CB_/LB_ getters round-trip.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wb_internal.h"

/* ---- per-control side data --------------------------------------------- */

typedef struct WBCtlItem {
    char *text;
} WBCtlItem;

typedef struct WBCtl {
    WBWindow *win;
    struct WBCtl *next;
    int check;   /* BUTTON: BM_SETCHECK state */
    int sel;     /* combo/list current selection (CB_ERR when none) */
    int count, cap;
    WBCtlItem *items;
    WBWindow *drop;        /* COMBOBOX: open dropdown popup listbox */
    WBWindow *owner_combo; /* LISTBOX: combo that owns this dropdown popup */
    int top;               /* LISTBOX: first visible item (scroll offset) */
    int thumb_drag;        /* LISTBOX: dragging the scrollbar thumb */
    Uint32 last_click_ms;  /* LISTBOX: double-click detection */
    int last_click_idx;
    int edit_sel_start, edit_sel_end;
    int edit_anchor, edit_caret;
    int edit_limit;
} WBCtl;

static WBCtl *g_ctl_list;

static WBCtl *CtlGet(WBWindow *w, int create) {
    WBCtl *c;
    for (c = g_ctl_list; c != NULL; c = c->next) {
        if (c->win == w) {
            return c;
        }
    }
    if (!create) {
        return NULL;
    }
    c = (WBCtl *)calloc(1, sizeof(*c));
    if (c == NULL) {
        return NULL;
    }
    c->win = w;
    c->sel = -1;
    c->last_click_idx = -1;
    c->edit_limit = WB_WND_TEXT_MAX - 1;
    c->next = g_ctl_list;
    g_ctl_list = c;
    return c;
}

static void CtlResetContent(WBCtl *c) {
    int i;
    for (i = 0; i < c->count; i++) {
        free(c->items[i].text);
    }
    c->count = 0;
}

static void CtlDestroy(WBWindow *w) {
    WBCtl **pp = &g_ctl_list;
    while (*pp != NULL) {
        if ((*pp)->win == w) {
            WBCtl *c = *pp;
            *pp = c->next;
            CtlResetContent(c);
            free(c->items);
            free(c);
            return;
        }
        pp = &(*pp)->next;
    }
}

static int CtlInsert(WBCtl *c, int index, const char *text) {
    if (text == NULL) {
        return -1; /* CB_ERR */
    }
    if (c->count == c->cap) {
        int ncap = c->cap != 0 ? c->cap * 2 : 8;
        WBCtlItem *ni = (WBCtlItem *)realloc(c->items,
                                             (size_t)ncap * sizeof(*ni));
        if (ni == NULL) {
            return -2; /* CB_ERRSPACE */
        }
        c->items = ni;
        c->cap = ncap;
    }
    if (index < 0 || index > c->count) {
        index = c->count;
    }
    memmove(c->items + index + 1, c->items + index,
            (size_t)(c->count - index) * sizeof(*c->items));
    c->items[index].text = strdup(text);
    c->count++;
    return index;
}

/* Case-insensitive prefix search starting after `after`. */
static int CtlFind(const WBCtl *c, int after, const char *prefix, int exact) {
    int i, n = c->count;
    size_t plen = prefix != NULL ? strlen(prefix) : 0;
    if (n == 0 || prefix == NULL) {
        return -1;
    }
    for (i = 0; i < n; i++) {
        int idx = (after + 1 + i) % n;
        const char *s = c->items[idx].text;
        if (exact ? (strcasecmp(s, prefix) == 0)
                  : (strncasecmp(s, prefix, plen) == 0)) {
            return idx;
        }
    }
    return -1;
}

/* ---- drawing helpers ---------------------------------------------------- */

#define WB_CLR_FACE RGB(192, 192, 192)
#define WB_CLR_SHADOW RGB(128, 128, 128)
#define WB_CLR_HILITE RGB(255, 255, 255)
#define WB_CLR_BLACK RGB(0, 0, 0)

static void CtlFill(HDC hdc, const RECT *r, COLORREF color) {
    HBRUSH b = CreateSolidBrush(color);
    FillRect(hdc, r, b);
    DeleteObject(b);
}

static void CtlHLine(HDC hdc, int x0, int x1, int y, COLORREF c) {
    RECT r = {x0, y, x1, y + 1};
    CtlFill(hdc, &r, c);
}

static void CtlVLine(HDC hdc, int x, int y0, int y1, COLORREF c) {
    RECT r = {x, y0, x + 1, y1};
    CtlFill(hdc, &r, c);
}

/* Win3.x 3D edge: raised (button) or sunken (edit/combo field). */
static void CtlEdge(HDC hdc, const RECT *r, int sunken) {
    COLORREF tl = sunken ? WB_CLR_SHADOW : WB_CLR_HILITE;
    COLORREF br = sunken ? WB_CLR_HILITE : WB_CLR_SHADOW;
    CtlHLine(hdc, r->left, r->right, r->top, tl);
    CtlVLine(hdc, r->left, r->top, r->bottom, tl);
    CtlHLine(hdc, r->left, r->right, r->bottom - 1, br);
    CtlVLine(hdc, r->right - 1, r->top, r->bottom, br);
}

static void CtlDrawText(HDC hdc, const RECT *r, const char *text, int center) {
    SIZE sz = {0, 0};
    int x, y;
    char clean[256];
    size_t i, o = 0;
    if (text == NULL || text[0] == '\0') {
        return;
    }
    /* Strip accelerator markers: "&File" draws as "File", "&&" as "&". */
    for (i = 0; text[i] != '\0' && o < sizeof(clean) - 1; ++i) {
        if (text[i] == '&' && text[i + 1] != '\0') {
            if (text[i + 1] == '&') {
                clean[o++] = '&';
                ++i;
            }
            continue;
        }
        clean[o++] = text[i];
    }
    clean[o] = '\0';
    if (o == 0) return;
    GetTextExtentPoint32A(hdc, clean, (int)o, &sz);
    x = center ? (r->left + r->right - sz.cx) / 2 : r->left + 3;
    y = (r->top + r->bottom - sz.cy) / 2;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, WB_CLR_BLACK);
    TextOutA(hdc, x, y, clean, (int)o);
}

/* ---- STATIC -------------------------------------------------------------- */

static LRESULT CALLBACK WBStaticProc(HWND hwnd, UINT msg, WPARAM wp,
                                     LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        WBWindow *w = WBWindowFromHandle(hwnd);
        RECT r;
        GetClientRect(hwnd, &r);
        CtlFill(hdc, &r, WB_CLR_FACE);
        if (w != NULL) {
            CtlDrawText(hdc, &r, w->text, 0 /* left-aligned */);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1; /* WM_PAINT paints the full client area */
    case WM_SETTEXT: {
        LRESULT rv = DefWindowProcA(hwnd, msg, wp, lp);
        InvalidateRect(hwnd, NULL, TRUE);
        return rv;
    }
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/* ---- BUTTON --------------------------------------------------------------- */

#define WB_BTN_TYPE(w) ((w) != NULL ? (int)((w)->style & 0xFu) : 0)

static int WBBtnIsRadio(int t) {
    return t == BS_RADIOBUTTON || t == BS_AUTORADIOBUTTON;
}
static int WBBtnIsCheck(int t) {
    return t == BS_CHECKBOX || t == BS_AUTOCHECKBOX;
}

/* Win3.x radio button: 12px circle, white interior, gray outline, black
 * dot when selected; label to the right on the dialog face. */
static void WBBtnPaintRadio(HDC hdc, WBWindow *w, const RECT *r, int checked) {
    int d = 12;
    int cx = r->left + 1;
    int cy = (r->top + r->bottom - d) / 2;
    HBRUSH old_b;
    HPEN pen, old_p;
    CtlFill(hdc, r, WB_CLR_FACE);
    pen = CreatePen(PS_SOLID, 1, WB_CLR_SHADOW);
    old_p = (HPEN)SelectObject(hdc, pen);
    old_b = (HBRUSH)SelectObject(hdc, GetStockObject(WHITE_BRUSH));
    Ellipse(hdc, cx, cy, cx + d, cy + d);
    if (checked) {
        HBRUSH dot = CreateSolidBrush(WB_CLR_BLACK);
        HPEN dpen = CreatePen(PS_SOLID, 1, WB_CLR_BLACK);
        SelectObject(hdc, dot);
        SelectObject(hdc, dpen);
        Ellipse(hdc, cx + 4, cy + 4, cx + d - 4, cy + d - 4);
        SelectObject(hdc, old_p);
        DeleteObject(dpen);
        DeleteObject(dot);
    }
    SelectObject(hdc, old_b);
    SelectObject(hdc, old_p);
    DeleteObject(pen);
    {
        RECT tr = {r->left + d + 4, r->top, r->right, r->bottom};
        CtlDrawText(hdc, &tr, w->text, 0);
    }
}

/* Win3.x checkbox: 12px sunken white square, X when checked. */
static void WBBtnPaintCheck(HDC hdc, WBWindow *w, const RECT *r, int checked) {
    int d = 12;
    int bx = r->left + 1;
    int by = (r->top + r->bottom - d) / 2;
    RECT box = {bx, by, bx + d, by + d};
    CtlFill(hdc, r, WB_CLR_FACE);
    CtlFill(hdc, &box, WB_CLR_HILITE);
    CtlEdge(hdc, &box, 1 /* sunken */);
    if (checked) {
        int i;
        for (i = 2; i < d - 2; i++) {
            RECT p1 = {bx + i, by + i, bx + i + 1, by + i + 1};
            RECT p2 = {bx + d - 1 - i, by + i, bx + d - i, by + i + 1};
            CtlFill(hdc, &p1, WB_CLR_BLACK);
            CtlFill(hdc, &p2, WB_CLR_BLACK);
        }
    }
    {
        RECT tr = {r->left + d + 4, r->top, r->right, r->bottom};
        CtlDrawText(hdc, &tr, w->text, 0);
    }
}

/* Win3.x group box: etched (shadow+hilite) rectangle whose top edge runs
 * through the label's vertical center; label drawn over the face. */
static void WBBtnPaintGroup(HDC hdc, WBWindow *w, const RECT *r) {
    int top = r->top + 5;
    CtlFill(hdc, r, WB_CLR_FACE);
    /* etched: 1px shadow with 1px hilite below/right of it */
    CtlHLine(hdc, r->left, r->right - 1, top, WB_CLR_SHADOW);
    CtlHLine(hdc, r->left + 1, r->right, top + 1, WB_CLR_HILITE);
    CtlVLine(hdc, r->left, top, r->bottom - 1, WB_CLR_SHADOW);
    CtlVLine(hdc, r->left + 1, top + 1, r->bottom - 1, WB_CLR_HILITE);
    CtlHLine(hdc, r->left, r->right - 1, r->bottom - 2, WB_CLR_SHADOW);
    CtlHLine(hdc, r->left + 1, r->right, r->bottom - 1, WB_CLR_HILITE);
    CtlVLine(hdc, r->right - 2, top, r->bottom - 1, WB_CLR_SHADOW);
    CtlVLine(hdc, r->right - 1, top + 1, r->bottom, WB_CLR_HILITE);
    if (w->text[0] != '\0') {
        SIZE sz = {0, 0};
        GetTextExtentPoint32A(hdc, w->text, (int)strlen(w->text), &sz);
        {
            RECT lbl = {r->left + 8, r->top, r->left + 12 + sz.cx,
                        r->top + sz.cy + 1};
            CtlFill(hdc, &lbl, WB_CLR_FACE); /* punch out the etch line */
            CtlDrawText(hdc, &lbl, w->text, 0);
        }
    }
}

static LRESULT CALLBACK WBButtonProc(HWND hwnd, UINT msg, WPARAM wp,
                                     LPARAM lp) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBCtl *c = w != NULL ? CtlGet(w, 1) : NULL;
    int type = WB_BTN_TYPE(w);
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT r;
        int checked = c != NULL && c->check != 0;
        GetClientRect(hwnd, &r);
        if (w != NULL && WBBtnIsRadio(type)) {
            WBBtnPaintRadio(hdc, w, &r, checked);
        } else if (w != NULL && WBBtnIsCheck(type)) {
            WBBtnPaintCheck(hdc, w, &r, checked);
        } else if (w != NULL && type == BS_GROUPBOX) {
            WBBtnPaintGroup(hdc, w, &r);
        } else {
            /* Push button.  BS_DEFPUSHBUTTON gets the classic thick black
             * outline with the 3D edge inset one pixel. */
            RECT br = r;
            CtlFill(hdc, &r, WB_CLR_FACE);
            if (type == BS_DEFPUSHBUTTON) {
                CtlHLine(hdc, r.left, r.right, r.top, WB_CLR_BLACK);
                CtlHLine(hdc, r.left, r.right, r.bottom - 1, WB_CLR_BLACK);
                CtlVLine(hdc, r.left, r.top, r.bottom, WB_CLR_BLACK);
                CtlVLine(hdc, r.right - 1, r.top, r.bottom, WB_CLR_BLACK);
                br.left++; br.top++; br.right--; br.bottom--;
            }
            CtlEdge(hdc, &br, checked);
            if (w != NULL) {
                CtlDrawText(hdc, &r, w->text, 1 /* centered */);
            }
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case BM_SETCHECK:
        if (c != NULL && c->check != (int)wp) {
            c->check = (int)wp;
            InvalidateRect(hwnd, NULL, TRUE);
        }
        return 0;
    case BM_GETCHECK:
        return c != NULL ? c->check : 0;
    case WM_SETTEXT: {
        LRESULT rv = DefWindowProcA(hwnd, msg, wp, lp);
        InvalidateRect(hwnd, NULL, TRUE);
        return rv;
    }
    case WM_LBUTTONDOWN:
        /* Classic click semantics, minimal: update auto state, then notify
         * the parent on press. */
        if (w != NULL && type == BS_AUTORADIOBUTTON) {
            /* WS_GROUP starts a radio group and the next WS_GROUP ends it.
             * Treating every radio in the dialog as one group made choosing
             * a Tabs leader erase its Alignment choice (and likewise mixed
             * Character Position with Character Spacing). */
            WBWindow *sib;
            WBWindow *group_start = NULL;
            int in_group = 0;
            for (sib = g_wb.windows; sib != NULL; sib = sib->next) {
                if (sib->parent != w->parent) continue;
                if ((sib->style & WS_GROUP) != 0) group_start = sib;
                if (sib == w) break;
            }
            if (group_start == NULL) group_start = w;
            for (sib = g_wb.windows; sib != NULL; sib = sib->next) {
                if (sib->parent != w->parent) continue;
                if (sib == group_start) {
                    in_group = 1;
                } else if (in_group && (sib->style & WS_GROUP) != 0) {
                    break;
                }
                if (in_group && sib != w && sib->cls == w->cls &&
                    WBBtnIsRadio((int)(sib->style & 0xFu))) {
                    WBCtl *sc = CtlGet(sib, 0);
                    if (sc != NULL && sc->check != 0) {
                        sc->check = 0;
                        InvalidateRect(WBHandleEncode(sib), NULL, TRUE);
                    }
                }
            }
            if (c != NULL && c->check == 0) {
                c->check = 1;
                InvalidateRect(hwnd, NULL, TRUE);
            }
        } else if (w != NULL && type == BS_AUTOCHECKBOX && c != NULL) {
            c->check = !c->check;
            InvalidateRect(hwnd, NULL, TRUE);
        }
        if (w != NULL && w->parent != NULL && type != BS_GROUPBOX) {
            SendMessageA(WBHandleEncode(w->parent), WM_COMMAND,
                         (WPARAM)w->id, (LPARAM)(LONG_PTR)hwnd);
        }
        return 0;
    case WM_DESTROY:
        if (w != NULL) {
            CtlDestroy(w);
        }
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/* ---- EDIT ----------------------------------------------------------------- */

static int CtlEditTextWidth(HWND hwnd, const char *text, int count) {
    SIZE size = {0, 0};
    HDC hdc;
    if (count <= 0) return 0;
    hdc = GetDC(hwnd);
    if (hdc != NULL) {
        GetTextExtentPoint32A(hdc, text, count, &size);
        ReleaseDC(hwnd, hdc);
    }
    return size.cx;
}

static void CtlEditSetSelection(WBCtl *c, int anchor, int caret,
                                int length) {
    if (anchor < 0) anchor = 0;
    if (caret < 0) caret = 0;
    if (anchor > length) anchor = length;
    if (caret > length) caret = length;
    c->edit_anchor = anchor;
    c->edit_caret = caret;
    c->edit_sel_start = anchor < caret ? anchor : caret;
    c->edit_sel_end = anchor < caret ? caret : anchor;
}

static void CtlEditUpdateCaret(HWND hwnd, WBWindow *w, WBCtl *c) {
    RECT r;
    int x, height;
    if (w == NULL || c == NULL || GetFocus() != hwnd) return;
    GetClientRect(hwnd, &r);
    x = 4 + CtlEditTextWidth(hwnd, w->text, c->edit_caret);
    if (x >= r.right - 2) x = r.right - 3;
    if (x < 2) x = 2;
    height = r.bottom - r.top - 4;
    if (height < 1) height = 1;
    CreateCaret(hwnd, NULL, 1, height);
    SetCaretPos(x, 2);
    ShowCaret(hwnd);
}

static void CtlEditChanged(HWND hwnd, WBWindow *w, WBCtl *c) {
    InvalidateRect(hwnd, NULL, TRUE);
    CtlEditUpdateCaret(hwnd, w, c);
    if (w != NULL && w->parent != NULL) {
        SendMessageA(WBHandleEncode(w->parent), WM_COMMAND,
                     MAKEWPARAM(w->id, EN_CHANGE),
                     (LPARAM)(LONG_PTR)hwnd);
    }
}

static LRESULT CALLBACK WBEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBCtl *c = w != NULL ? CtlGet(w, 1) : NULL;
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT r;
        GetClientRect(hwnd, &r);
        CtlFill(hdc, &r, WB_CLR_HILITE);
        CtlEdge(hdc, &r, 1 /* sunken */);
        if (w != NULL) {
            RECT inner = {r.left + 1, r.top + 1, r.right - 1, r.bottom - 1};
            CtlDrawText(hdc, &inner, w->text, 0);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SETFOCUS:
        CtlEditUpdateCaret(hwnd, w, c);
        if (w != NULL && w->parent != NULL) {
            SendMessageA(WBHandleEncode(w->parent), WM_COMMAND,
                         MAKEWPARAM(w->id, EN_SETFOCUS),
                         (LPARAM)(LONG_PTR)hwnd);
        }
        return 0;
    case WM_KILLFOCUS:
        HideCaret(hwnd);
        DestroyCaret();
        if (w != NULL && w->parent != NULL) {
            SendMessageA(WBHandleEncode(w->parent), WM_COMMAND,
                         MAKEWPARAM(w->id, EN_KILLFOCUS),
                         (LPARAM)(LONG_PTR)hwnd);
        }
        return 0;
    case WM_SETTEXT: {
        LRESULT rv = DefWindowProcA(hwnd, msg, wp, lp);
        if (w != NULL && c != NULL) {
            int length = (int)strlen(w->text);
            if (length > c->edit_limit) {
                w->text[c->edit_limit] = '\0';
                length = c->edit_limit;
            }
            CtlEditSetSelection(c, length, length, length);
        }
        InvalidateRect(hwnd, NULL, TRUE);
        CtlEditUpdateCaret(hwnd, w, c);
        return rv;
    }
    case WM_CHAR:
        if (w != NULL && c != NULL) {
            int length = (int)strlen(w->text);
            int start = c->edit_sel_start;
            int end = c->edit_sel_end;
            unsigned ch = (unsigned)wp;
            if (start < 0) start = 0;
            if (end < start) end = start;
            if (start > length) start = length;
            if (end > length) end = length;
            if (ch == '\b') {
                if (start == end && start > 0) --start;
                if (start != end) {
                    memmove(w->text + start, w->text + end,
                            (size_t)(length - end + 1));
                    CtlEditSetSelection(c, start, start,
                                        (int)strlen(w->text));
                } else {
                    return 0;
                }
            } else if (ch >= 0x20 && ch < 0x7f) {
                int retained = length - (end - start);
                if (retained >= c->edit_limit) return 0;
                memmove(w->text + start + 1, w->text + end,
                        (size_t)(length - end + 1));
                w->text[start] = (char)ch;
                CtlEditSetSelection(c, start + 1, start + 1,
                                    (int)strlen(w->text));
            } else {
                return 0;
            }
            CtlEditChanged(hwnd, w, c);
        }
        return 0;
    case WM_KEYDOWN:
        if (w != NULL && c != NULL) {
            int length = (int)strlen(w->text);
            int shift = GetKeyState(VK_SHIFT) < 0;
            int caret = c->edit_caret;
            if ((wp == 'A' || wp == 'a') && GetKeyState(VK_CONTROL) < 0) {
                CtlEditSetSelection(c, 0, length, length);
            } else if (wp == VK_LEFT || wp == VK_RIGHT) {
                if (!shift && c->edit_sel_start != c->edit_sel_end) {
                    caret = wp == VK_LEFT ? c->edit_sel_start
                                          : c->edit_sel_end;
                } else if (wp == VK_LEFT && caret > 0) {
                    --caret;
                } else if (wp == VK_RIGHT && caret < length) {
                    ++caret;
                }
                CtlEditSetSelection(c, shift ? c->edit_anchor : caret,
                                    caret, length);
            } else if (wp == VK_HOME || wp == VK_END) {
                caret = wp == VK_HOME ? 0 : length;
                CtlEditSetSelection(c, shift ? c->edit_anchor : caret,
                                    caret, length);
            } else if (wp == VK_DELETE) {
                int start = c->edit_sel_start;
                int end = c->edit_sel_end;
                if (start == end && end < length) ++end;
                if (start != end) {
                    memmove(w->text + start, w->text + end,
                            (size_t)(length - end + 1));
                    CtlEditSetSelection(c, start, start,
                                        (int)strlen(w->text));
                    CtlEditChanged(hwnd, w, c);
                }
                return 0;
            } else {
                return DefWindowProcA(hwnd, msg, wp, lp);
            }
            InvalidateRect(hwnd, NULL, FALSE);
            CtlEditUpdateCaret(hwnd, w, c);
            return 0;
        }
        return DefWindowProcA(hwnd, msg, wp, lp);
    case WM_LBUTTONDOWN:
        if (w != NULL && c != NULL) {
            const int click_x = (int)(short)LOWORD(lp) - 4;
            const int length = (int)strlen(w->text);
            int caret = 0;
            HDC hdc;
            SetFocus(hwnd);
            hdc = GetDC(hwnd);
            if (hdc != NULL && click_x > 0) {
                int index;
                for (index = 1; index <= length; ++index) {
                    SIZE previous = {0, 0};
                    SIZE current = {0, 0};
                    GetTextExtentPoint32A(hdc, w->text, index - 1,
                                          &previous);
                    GetTextExtentPoint32A(hdc, w->text, index, &current);
                    if (click_x < (previous.cx + current.cx) / 2) break;
                    caret = index;
                }
            }
            if (hdc != NULL) {
                ReleaseDC(hwnd, hdc);
            }
            CtlEditSetSelection(c, caret, caret, length);
            InvalidateRect(hwnd, NULL, FALSE);
            CtlEditUpdateCaret(hwnd, w, c);
        }
        return 0;
    case EM_SETSEL:
        if (w != NULL && c != NULL) {
            int length = (int)strlen(w->text);
            int start = (int)wp;
            int end = (int)lp;
            if (start < 0) start = length;
            if (end < 0) end = length;
            if (start > length) start = length;
            if (end > length) end = length;
            CtlEditSetSelection(c, start, end, length);
            InvalidateRect(hwnd, NULL, FALSE);
            CtlEditUpdateCaret(hwnd, w, c);
        }
        return 0;
    case EM_GETSEL:
        if (c != NULL) {
            if ((DWORD *)wp != NULL) *(DWORD *)wp = (DWORD)c->edit_sel_start;
            if ((DWORD *)lp != NULL) *(DWORD *)lp = (DWORD)c->edit_sel_end;
            return MAKELONG(c->edit_sel_start, c->edit_sel_end);
        }
        return 0;
    case EM_LIMITTEXT:
        if (c != NULL) {
            c->edit_limit = wp == 0 ? WB_WND_TEXT_MAX - 1 : (int)wp;
            if (c->edit_limit > WB_WND_TEXT_MAX - 1)
                c->edit_limit = WB_WND_TEXT_MAX - 1;
        }
        return 0;
    case WM_DESTROY:
        if (w != NULL) CtlDestroy(w);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/* ---- COMBOBOX / LISTBOX --------------------------------------------------- */

static void CtlSetSelText(WBWindow *w, WBCtl *c) {
    if (c->sel >= 0 && c->sel < c->count) {
        snprintf(w->text, sizeof(w->text), "%s", c->items[c->sel].text);
    }
}

#define WB_DROP_LINE_H 16
#define WB_DROP_MAX_VIS 12

/* Close an open dropdown.  Destroys the popup and repaints whatever it
 * covered (this backend has no z-clipping, so re-invalidate every window
 * the popup rect overlapped). */
static void CtlComboCloseDrop(WBWindow *combo, WBCtl *c) {
    WBWindow *pop = c->drop;
    (void)combo;
    if (pop == NULL) {
        return;
    }
    c->drop = NULL;
    ReleaseCapture();
    DestroyWindow(WBHandleEncode(pop));
}

/* Open the dropdown: notify the parent (Word fills the Font list on
 * CBN_DROPDOWN), then float a WS_POPUP LISTBOX just below the combo's
 * closed field, mirror the items into it, and capture the mouse so a
 * click outside closes it. */
static void CtlComboOpenDrop(HWND hwnd, WBWindow *w, WBCtl *c) {
    HWND pop;
    HWND owner;
    WBWindow *popw;
    WBWindow *ownerw;
    WBCtl *pc;
    int i, vis, width, height, top;
    if (c->drop != NULL) {
        return;
    }
    if (w->parent != NULL) {
        HWND hparent = WBHandleEncode(w->parent);
        /* Real combos send CBN_SETFOCUS on click, which lets the SDM
         * runtime run the engine's set-focus callbacks BEFORE the pick;
         * running them later (inside CBN_SELCHANGE) resets the combo's
         * selection before the runtime reads it. */
        SendMessageA(hparent, WM_COMMAND, MAKEWPARAM(w->id, CBN_SETFOCUS),
                     (LPARAM)(LONG_PTR)hwnd);
        SendMessageA(hparent, WM_COMMAND, MAKEWPARAM(w->id, CBN_DROPDOWN),
                     (LPARAM)(LONG_PTR)hwnd);
    }
    /* An editable combo is allowed to have no list entries (Format > Tabs
     * starts this way in a paragraph with no explicit tab stops).  Creating
     * an empty popup captured the mouse even though there was no selectable
     * row; every subsequent click was routed to that empty list and the
     * application appeared to have crashed.  Keep the editable field live,
     * but do not enter popup tracking until there is something to pick. */
    if (c->count <= 0) {
        return;
    }
    vis = c->count > 0 ? c->count : 1;
    if (vis > WB_DROP_MAX_VIS) {
        vis = WB_DROP_MAX_VIS;
    }
    width = (int)(w->rect.right - w->rect.left);
    height = vis * WB_DROP_LINE_H + 4;
    top = (int)w->rect.top + 21; /* just below the closed field (20px + edge) */
    /* A popup's hwndParent is its top-level owner, not the child control
     * which opened it.  Treating the combo as a normal parent makes the
     * backend's sibling-occlusion pass compare the popup with the later
     * document pane and suppress every WM_PAINT for the list. */
    ownerw = w;
    while (ownerw->parent != NULL) {
        ownerw = ownerw->parent;
    }
    owner = WBHandleEncode(ownerw);
    pop = CreateWindowExA(0, "LISTBOX", "", WS_POPUP | WS_VISIBLE,
                          (int)w->rect.left, top, width, height, owner, NULL,
                          NULL, NULL);
    popw = WBWindowFromHandle(pop);
    if (popw == NULL) {
        return;
    }
    pc = CtlGet(popw, 1);
    if (pc == NULL) {
        DestroyWindow(pop);
        return;
    }
    pc->owner_combo = w;
    for (i = 0; i < c->count; i++) {
        SendMessageA(pop, LB_ADDSTRING, 0, (LPARAM)c->items[i].text);
    }
    SendMessageA(pop, LB_SETCURSEL, (WPARAM)c->sel, 0);
    c->drop = popw;
    SetCapture(pop);
}

/* Dropdown item picked: update the combo, close the popup, tell the app.
 * The SDM runtime applies the choice on CBN_SELCHANGE and commits it on
 * CBN_SELENDOK (see opus_sdm_runtime handle_dialog_command). */
static void CtlComboPick(WBWindow *combo, int idx) {
    WBCtl *c = CtlGet(combo, 0);
    HWND hcombo = WBHandleEncode(combo);
    if (c == NULL) {
        return;
    }
    if (idx >= 0 && idx < c->count) {
        c->sel = idx;
        CtlSetSelText(combo, c);
        InvalidateRect(hcombo, NULL, TRUE);
    }
    CtlComboCloseDrop(combo, c);
    if (idx >= 0 && combo->parent != NULL) {
        HWND hparent = WBHandleEncode(combo->parent);
        SendMessageA(hparent, WM_COMMAND,
                     MAKEWPARAM(combo->id, CBN_SELCHANGE),
                     (LPARAM)(LONG_PTR)hcombo);
        SendMessageA(hparent, WM_COMMAND,
                     MAKEWPARAM(combo->id, CBN_SELENDOK),
                     (LPARAM)(LONG_PTR)hcombo);
    }
}

static LRESULT CALLBACK WBComboProc(HWND hwnd, UINT msg, WPARAM wp,
                                    LPARAM lp) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBCtl *c = w != NULL ? CtlGet(w, 1) : NULL;
    if (w == NULL || c == NULL) {
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT r, field, drop;
        int arrow_w;
        GetClientRect(hwnd, &r);
        /* A dropdown combo's window rect includes the (closed) list area;
         * the visible closed control is one system-font line tall. */
        field = r;
        if (field.bottom - field.top > 22) {
            field.bottom = field.top + 20;
        }
        arrow_w = 16;
        if (arrow_w > (field.right - field.left) / 3) {
            arrow_w = (field.right - field.left) / 3;
        }
        CtlFill(hdc, &field, WB_CLR_HILITE);
        CtlEdge(hdc, &field, 1 /* sunken */);
        /* dropdown arrow button on the right */
        drop.left = field.right - 1 - arrow_w;
        drop.top = field.top + 1;
        drop.right = field.right - 1;
        drop.bottom = field.bottom - 1;
        CtlFill(hdc, &drop, WB_CLR_FACE);
        CtlEdge(hdc, &drop, 0 /* raised */);
        {
            /* small down-triangle drawn as shrinking horizontal lines */
            int cx = (drop.left + drop.right) / 2;
            int cy = (drop.top + drop.bottom) / 2;
            int i;
            for (i = 3; i >= 0; i--) {
                CtlHLine(hdc, cx - i, cx + i + 1, cy + (3 - i) - 2,
                         WB_CLR_BLACK);
            }
        }
        {
            RECT inner = {field.left + 1, field.top + 1, drop.left - 1,
                          field.bottom - 1};
            CtlDrawText(hdc, &inner, w->text, 0);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SETTEXT: {
        LRESULT rv = DefWindowProcA(hwnd, msg, wp, lp);
        c->edit_sel_start = c->edit_sel_end = (int)strlen(w->text);
        InvalidateRect(hwnd, NULL, TRUE);
        return rv;
    }
    case WM_CHAR:
        if ((w->style & 0x3u) == CBS_DROPDOWN) {
            int length = (int)strlen(w->text);
            int start = c->edit_sel_start;
            int end = c->edit_sel_end;
            unsigned ch = (unsigned)wp;
            if (start < 0) start = 0;
            if (end < start) end = start;
            if (start > length) start = length;
            if (end > length) end = length;
            if (ch == '\b') {
                if (start == end && start > 0) --start;
                if (start == end) return 0;
                memmove(w->text + start, w->text + end,
                        (size_t)(length - end + 1));
                c->edit_sel_start = c->edit_sel_end = start;
            } else if (ch >= 0x20 && ch < 0x7f) {
                int retained = length - (end - start);
                if (retained >= c->edit_limit) return 0;
                memmove(w->text + start + 1, w->text + end,
                        (size_t)(length - end + 1));
                w->text[start] = (char)ch;
                c->edit_sel_start = c->edit_sel_end = start + 1;
            } else {
                return 0;
            }
            c->sel = -1;
            InvalidateRect(hwnd, NULL, TRUE);
            if (w->parent != NULL) {
                SendMessageA(WBHandleEncode(w->parent), WM_COMMAND,
                             MAKEWPARAM(w->id, CBN_EDITCHANGE),
                             (LPARAM)(LONG_PTR)hwnd);
            }
        }
        return 0;
    case WM_KEYDOWN:
        if ((w->style & 0x3u) == CBS_DROPDOWN &&
            (wp == 'A' || wp == 'a') && GetKeyState(VK_CONTROL) < 0) {
            c->edit_sel_start = 0;
            c->edit_sel_end = (int)strlen(w->text);
            return 0;
        }
        return DefWindowProcA(hwnd, msg, wp, lp);
    case CB_ADDSTRING:
    case LB_ADDSTRING:
        return CtlInsert(c, c->count, (const char *)lp);
    case CB_INSERTSTRING:
        return CtlInsert(c, (int)wp, (const char *)lp);
    case CB_RESETCONTENT:
    case LB_RESETCONTENT:
        CtlResetContent(c);
        c->sel = -1;
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    case CB_GETCOUNT:
    case LB_GETCOUNT:
        return c->count;
    case CB_GETCURSEL:
    case LB_GETCURSEL:
        return c->sel >= 0 ? c->sel : -1 /* CB_ERR */;
    case CB_SETCURSEL:
    case LB_SETCURSEL:
        if ((int)wp == -1) {
            c->sel = -1;
            w->text[0] = '\0';
        } else if ((int)wp >= 0 && (int)wp < c->count) {
            c->sel = (int)wp;
            CtlSetSelText(w, c);
        } else {
            return -1;
        }
        InvalidateRect(hwnd, NULL, TRUE);
        return c->sel;
    case CB_GETLBTEXT:
    case LB_GETTEXT:
        if ((int)wp >= 0 && (int)wp < c->count && lp != 0) {
            strcpy((char *)lp, c->items[wp].text);
            return (LRESULT)strlen(c->items[wp].text);
        }
        return -1;
    case CB_GETLBTEXTLEN:
    case LB_GETTEXTLEN:
        if ((int)wp >= 0 && (int)wp < c->count) {
            return (LRESULT)strlen(c->items[wp].text);
        }
        return -1;
    case CB_FINDSTRING:
        return CtlFind(c, (int)wp, (const char *)lp, 0);
    case CB_FINDSTRINGEXACT:
        return CtlFind(c, (int)wp, (const char *)lp, 1);
    case CB_SELECTSTRING: {
        int idx = CtlFind(c, (int)wp, (const char *)lp, 0);
        if (idx >= 0) {
            c->sel = idx;
            CtlSetSelText(w, c);
            InvalidateRect(hwnd, NULL, TRUE);
        }
        return idx >= 0 ? idx : -1;
    }
    case CB_SHOWDROPDOWN:
        if (wp) {
            CtlComboOpenDrop(hwnd, w, c);
        } else {
            CtlComboCloseDrop(w, c);
        }
        return TRUE;
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        if (c->drop != NULL) {
            CtlComboCloseDrop(w, c);
        } else if ((w->style & 0x3u) == CBS_DROPDOWNLIST ||
                   (int)(short)LOWORD(lp) >=
                       (int)(w->rect.right - w->rect.left) - 17) {
            CtlComboOpenDrop(hwnd, w, c);
        } else if (w->parent != NULL) {
            c->edit_sel_start = 0;
            c->edit_sel_end = (int)strlen(w->text);
            SendMessageA(WBHandleEncode(w->parent), WM_COMMAND,
                         MAKEWPARAM(w->id, CBN_SETFOCUS),
                         (LPARAM)(LONG_PTR)hwnd);
        }
        return 0;
    case CB_SETEDITSEL:
        c->edit_sel_start = (int)(short)LOWORD(lp);
        c->edit_sel_end = (int)(short)HIWORD(lp);
        if (c->edit_sel_start < 0) c->edit_sel_start = 0;
        if (c->edit_sel_end < 0) c->edit_sel_end = (int)strlen(w->text);
        return TRUE;
    case CB_GETEDITSEL:
        return 0;
    case WM_DESTROY:
        CtlComboCloseDrop(w, c);
        if (c->owner_combo != NULL) {
            /* popup dying: unhook from its owner combo */
            WBCtl *oc = CtlGet(c->owner_combo, 0);
            if (oc != NULL && oc->drop == w) {
                oc->drop = NULL;
            }
        }
        CtlDestroy(w);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/* ---- LISTBOX (own paint; storage/messages shared with combo) ------------- */

#define WB_LIST_SB_W 9 /* minimal scrollbar strip on the right edge */

/* Visible whole lines in the client rect (paint keeps a 2px top inset and
 * a 1px bottom edge, exactly like the paint loop's y + 16 <= bottom - 1). */
static int WBListVisible(const WBWindow *w) {
    int h = (int)(w->rect.bottom - w->rect.top);
    int vis = (h - 3) / WB_DROP_LINE_H;
    return vis > 0 ? vis : 1;
}

static int WBListMaxTop(const WBWindow *w, const WBCtl *c) {
    int m = c->count - WBListVisible(w);
    return m > 0 ? m : 0;
}

static int WBListNeedsBar(const WBWindow *w, const WBCtl *c) {
    return c->count > WBListVisible(w);
}

static void WBListClampTop(WBWindow *w, WBCtl *c) {
    int max_top = WBListMaxTop(w, c);
    if (c->top > max_top) c->top = max_top;
    if (c->top < 0) c->top = 0;
}

static void WBListScrollBy(HWND hwnd, WBWindow *w, WBCtl *c, int lines) {
    int prev = c->top;
    c->top += lines;
    WBListClampTop(w, c);
    if (c->top != prev) {
        InvalidateRect(hwnd, NULL, TRUE);
    }
}

/* Keep c->sel visible (used by keyboard navigation and LB_SETCURSEL). */
static void WBListEnsureVisible(HWND hwnd, WBWindow *w, WBCtl *c) {
    int vis = WBListVisible(w), prev = c->top;
    if (c->sel < 0) {
        return;
    }
    if (c->sel < c->top) {
        c->top = c->sel;
    } else if (c->sel >= c->top + vis) {
        c->top = c->sel - vis + 1;
    }
    WBListClampTop(w, c);
    if (c->top != prev) {
        InvalidateRect(hwnd, NULL, TRUE);
    }
}

/* Thumb geometry in client coords: track runs top+1..bottom-1. */
static void WBListThumb(const WBWindow *w, const WBCtl *c, int *track_y,
                        int *track_h, int *thumb_y, int *thumb_h) {
    int h = (int)(w->rect.bottom - w->rect.top);
    int vis = WBListVisible(w);
    int max_top = WBListMaxTop(w, c);
    *track_y = 1;
    *track_h = h - 2;
    *thumb_h = c->count > 0 ? *track_h * vis / c->count : *track_h;
    if (*thumb_h < 8) *thumb_h = 8;
    if (*thumb_h > *track_h) *thumb_h = *track_h;
    *thumb_y = *track_y +
               (max_top > 0 ? (*track_h - *thumb_h) * c->top / max_top : 0);
}

static void WBListDragTo(HWND hwnd, WBWindow *w, WBCtl *c, int my) {
    int track_y, track_h, thumb_y, thumb_h, span, prev = c->top;
    int max_top = WBListMaxTop(w, c);
    WBListThumb(w, c, &track_y, &track_h, &thumb_y, &thumb_h);
    span = track_h - thumb_h;
    if (span <= 0 || max_top == 0) {
        return;
    }
    c->top = (my - track_y - thumb_h / 2) * max_top / span;
    WBListClampTop(w, c);
    if (c->top != prev) {
        InvalidateRect(hwnd, NULL, TRUE);
    }
}

static void WBListNotify(WBWindow *w, HWND hwnd, int code) {
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] LISTBOX id=%d notify %s\n", w->id,
                code == LBN_DBLCLK ? "LBN_DBLCLK" : "LBN_SELCHANGE");
    }
    if (w->parent != NULL) {
        SendMessageA(WBHandleEncode(w->parent), WM_COMMAND,
                     MAKEWPARAM(w->id, code), (LPARAM)(LONG_PTR)hwnd);
    }
}

/* Regular (non-dropdown) listbox click: select, and turn a second click on
 * the same row within the double-click interval into LBN_DBLCLK (the Save
 * As dialog navigates directories on it). */
static void WBListClick(HWND hwnd, WBWindow *w, WBCtl *c, int my) {
    int idx = c->top + (my - 2) / WB_DROP_LINE_H;
    Uint32 now = SDL_GetTicks();
    int dbl = idx == c->last_click_idx && c->last_click_ms != 0 &&
              now - c->last_click_ms < 500;
    c->last_click_idx = idx;
    c->last_click_ms = now;
    if (idx < 0 || idx >= c->count) {
        return;
    }
    if (idx != c->sel) {
        c->sel = idx;
        CtlSetSelText(w, c);
        InvalidateRect(hwnd, NULL, TRUE);
        WBListNotify(w, hwnd, LBN_SELCHANGE);
    } else if (dbl) {
        WBListNotify(w, hwnd, LBN_DBLCLK);
    }
}

static LRESULT CALLBACK WBListProc(HWND hwnd, UINT msg, WPARAM wp,
                                   LPARAM lp) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        WBWindow *w = WBWindowFromHandle(hwnd);
        WBCtl *c = w != NULL ? CtlGet(w, 1) : NULL;
        RECT r;
        GetClientRect(hwnd, &r);
        CtlFill(hdc, &r, WB_CLR_HILITE);
        CtlEdge(hdc, &r, 1 /* sunken */);
        if (c != NULL) {
            int line_h = WB_DROP_LINE_H, i, y = r.top + 2;
            int bar = WBListNeedsBar(w, c);
            int right = bar ? r.right - 1 - WB_LIST_SB_W : r.right - 2;
            WBListClampTop(w, c);
            for (i = c->top; i < c->count && y + line_h <= r.bottom - 1;
                 i++) {
                RECT ir = {r.left + 2, y, right, y + line_h};
                if (i == c->sel) {
                    CtlFill(hdc, &ir, RGB(0, 0, 128));
                    SetBkMode(hdc, TRANSPARENT);
                    SetTextColor(hdc, WB_CLR_HILITE);
                    TextOutA(hdc, ir.left + 1, ir.top + 1, c->items[i].text,
                             (int)strlen(c->items[i].text));
                } else {
                    CtlDrawText(hdc, &ir, c->items[i].text, 0);
                }
                y += line_h;
            }
            if (bar) {
                int track_y, track_h, thumb_y, thumb_h;
                RECT strip = {r.right - 1 - WB_LIST_SB_W, r.top + 1,
                              r.right - 1, r.bottom - 1};
                RECT thumb;
                WBListThumb(w, c, &track_y, &track_h, &thumb_y, &thumb_h);
                CtlFill(hdc, &strip, WB_CLR_FACE);
                CtlVLine(hdc, strip.left, strip.top, strip.bottom,
                         WB_CLR_SHADOW);
                thumb.left = strip.left + 1;
                thumb.right = strip.right;
                thumb.top = track_y + thumb_y - 1;
                thumb.bottom = thumb.top + thumb_h;
                if (thumb.top < strip.top) thumb.top = strip.top;
                if (thumb.bottom > strip.bottom) thumb.bottom = strip.bottom;
                CtlFill(hdc, &thumb, WB_CLR_SHADOW);
            }
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_MOUSEWHEEL) {
        WBWindow *w = WBWindowFromHandle(hwnd);
        WBCtl *c = w != NULL ? CtlGet(w, 1) : NULL;
        if (w != NULL && c != NULL) {
            int delta = (int)(short)HIWORD(wp);
            WBListScrollBy(hwnd, w, c, delta > 0 ? -3 : 3);
        }
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        WBWindow *w = WBWindowFromHandle(hwnd);
        WBCtl *c = w != NULL ? CtlGet(w, 1) : NULL;
        if (w != NULL && c != NULL && c->count > 0) {
            int vis = WBListVisible(w);
            int sel = c->sel, step = 0;
            switch (wp) {
            case VK_UP: step = -1; break;
            case VK_DOWN: step = 1; break;
            case VK_PRIOR: step = -vis; break;
            case VK_NEXT: step = vis; break;
            default:
                return WBComboProc(hwnd, msg, wp, lp);
            }
            sel = (sel < 0 ? 0 : sel) + (c->sel < 0 ? 0 : step);
            if (sel < 0) sel = 0;
            if (sel >= c->count) sel = c->count - 1;
            if (sel != c->sel) {
                c->sel = sel;
                CtlSetSelText(w, c);
                InvalidateRect(hwnd, NULL, TRUE);
                WBListEnsureVisible(hwnd, w, c);
                WBListNotify(w, hwnd, LBN_SELCHANGE);
            }
            return 0;
        }
        return WBComboProc(hwnd, msg, wp, lp);
    }
    if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP) {
        WBWindow *w = WBWindowFromHandle(hwnd);
        WBCtl *c = w != NULL ? CtlGet(w, 0) : NULL;
        if (w != NULL && c != NULL && c->thumb_drag) {
            if (msg == WM_MOUSEMOVE) {
                WBListDragTo(hwnd, w, c, (int)(short)HIWORD(lp));
            } else {
                c->thumb_drag = 0;
                ReleaseCapture();
            }
            return 0;
        }
        return WBComboProc(hwnd, msg, wp, lp);
    }
    if (msg == LB_RESETCONTENT) {
        WBWindow *w = WBWindowFromHandle(hwnd);
        WBCtl *c = w != NULL ? CtlGet(w, 0) : NULL;
        if (c != NULL) {
            c->top = 0;
        }
        return WBComboProc(hwnd, msg, wp, lp);
    }
    if (msg == LB_SETCURSEL) {
        /* shared combo handler stores the selection; keep it in view */
        LRESULT rv = WBComboProc(hwnd, msg, wp, lp);
        WBWindow *w = WBWindowFromHandle(hwnd);
        WBCtl *c = w != NULL ? CtlGet(w, 0) : NULL;
        if (w != NULL && c != NULL && c->owner_combo == NULL) {
            WBListEnsureVisible(hwnd, w, c);
        }
        return rv;
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
        WBWindow *w = WBWindowFromHandle(hwnd);
        WBCtl *c = w != NULL ? CtlGet(w, 1) : NULL;
        if (w != NULL && c != NULL && c->owner_combo != NULL) {
            /* dropdown popup: mouse is captured, so coords may be outside */
            int mx = (int)(short)LOWORD(lp);
            int my = (int)(short)HIWORD(lp);
            int ww = (int)(w->rect.right - w->rect.left);
            int wh = (int)(w->rect.bottom - w->rect.top);
            if (mx < 0 || my < 0 || mx >= ww || my >= wh) {
                /* Click outside: close without selecting, and send
                 * CBN_KILLFOCUS so the SDM runtime terminates the combo
                 * session it opened on CBN_SETFOCUS (otherwise the engine
                 * keeps routing keystrokes to the dialog). */
                WBWindow *combo = c->owner_combo;
                WBCtl *oc = CtlGet(combo, 0);
                if (oc != NULL) {
                    CtlComboCloseDrop(combo, oc);
                }
                if (combo->parent != NULL) {
                    SendMessageA(WBHandleEncode(combo->parent), WM_COMMAND,
                                 MAKEWPARAM(combo->id, CBN_KILLFOCUS),
                                 (LPARAM)(LONG_PTR)WBHandleEncode(combo));
                }
            } else {
                int idx = c->top + (my - 2) / WB_DROP_LINE_H;
                if (idx >= 0 && idx < c->count) {
                    CtlComboPick(c->owner_combo, idx);
                }
            }
            return 0;
        }
        if (w != NULL && c != NULL) {
            int mx = (int)(short)LOWORD(lp);
            int my = (int)(short)HIWORD(lp);
            int ww = (int)(w->rect.right - w->rect.left);
            SetFocus(hwnd); /* real listboxes take focus on click, which
                             * routes arrow/PgUp/PgDn keys here */
            if (WBListNeedsBar(w, c) && mx >= ww - 1 - WB_LIST_SB_W) {
                /* scrollbar strip: jump the thumb there and start a drag */
                c->thumb_drag = 1;
                SetCapture(hwnd);
                WBListDragTo(hwnd, w, c, my);
            } else {
                WBListClick(hwnd, w, c, my);
            }
        }
        return 0;
    }
    return WBComboProc(hwnd, msg, wp, lp);
}

/* Escape while a combo dropdown popup is open: close it without picking
 * and send CBN_KILLFOCUS (same as a click outside), so the SDM runtime
 * terminates the combo session it opened on CBN_SETFOCUS.  Called from
 * the key-input path (wb_input.c); returns 1 when a popup was closed and
 * the keystroke must be swallowed. */
int WBComboCancelDropdown(void) {
    WBCtl *c;
    for (c = g_ctl_list; c != NULL; c = c->next) {
        WBWindow *combo = c->win;
        if (c->drop == NULL || combo == NULL || combo->destroyed) {
            continue;
        }
        CtlComboCloseDrop(combo, c);
        if (combo->parent != NULL) {
            SendMessageA(WBHandleEncode(combo->parent), WM_COMMAND,
                         MAKEWPARAM(combo->id, CBN_KILLFOCUS),
                         (LPARAM)(LONG_PTR)WBHandleEncode(combo));
        }
        return 1;
    }
    return 0;
}

/* ---- registration --------------------------------------------------------- */

void WBRegisterBuiltinControls(void) {
    WBRegisterClass("STATIC", 0, WBStaticProc, NULL);
    WBRegisterClass("BUTTON", 0, WBButtonProc, NULL);
    WBRegisterClass("EDIT", 0, WBEditProc, NULL);
    WBRegisterClass("COMBOBOX", 0, WBComboProc, NULL);
    WBRegisterClass("LISTBOX", 0, WBListProc, NULL);
    WBRegisterClass("SCROLLBAR", 0, DefWindowProcA, NULL);
}
