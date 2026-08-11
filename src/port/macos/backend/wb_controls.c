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
    if (text == NULL || text[0] == '\0') {
        return;
    }
    GetTextExtentPoint32A(hdc, text, (int)strlen(text), &sz);
    x = center ? (r->left + r->right - sz.cx) / 2 : r->left + 3;
    y = (r->top + r->bottom - sz.cy) / 2;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, WB_CLR_BLACK);
    TextOutA(hdc, x, y, text, (int)strlen(text));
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

static LRESULT CALLBACK WBButtonProc(HWND hwnd, UINT msg, WPARAM wp,
                                     LPARAM lp) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBCtl *c = w != NULL ? CtlGet(w, 1) : NULL;
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT r;
        int pressed = c != NULL && c->check != 0;
        GetClientRect(hwnd, &r);
        CtlFill(hdc, &r, WB_CLR_FACE);
        CtlEdge(hdc, &r, pressed);
        if (w != NULL) {
            CtlDrawText(hdc, &r, w->text, 1 /* centered */);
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
        /* Classic click semantics, minimal: notify parent on press. */
        if (w != NULL && w->parent != NULL) {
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

static LRESULT CALLBACK WBEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        WBWindow *w = WBWindowFromHandle(hwnd);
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
    case WM_SETTEXT: {
        LRESULT rv = DefWindowProcA(hwnd, msg, wp, lp);
        InvalidateRect(hwnd, NULL, TRUE);
        return rv;
    }
    case EM_SETSEL:
    case EM_LIMITTEXT:
        return 0;
    case EM_GETSEL:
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
        InvalidateRect(hwnd, NULL, TRUE);
        return rv;
    }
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
    case CB_SHOWDROPDOWN: /* no dropdown UI yet */
    case CB_SETEDITSEL:
        return TRUE;
    case CB_GETEDITSEL:
        return 0;
    case WM_DESTROY:
        CtlDestroy(w);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/* ---- registration --------------------------------------------------------- */

void WBRegisterBuiltinControls(void) {
    WBRegisterClass("STATIC", 0, WBStaticProc, NULL);
    WBRegisterClass("BUTTON", 0, WBButtonProc, NULL);
    WBRegisterClass("EDIT", 0, WBEditProc, NULL);
    WBRegisterClass("COMBOBOX", 0, WBComboProc, NULL);
    WBRegisterClass("LISTBOX", 0, WBComboProc, NULL);
    WBRegisterClass("SCROLLBAR", 0, DefWindowProcA, NULL);
}
