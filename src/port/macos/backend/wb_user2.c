/*
 * wb_user2.c: strong implementations of USER/GDI helpers that were
 * previously weak zero-stubs (win32_stubs*.c). Owns:
 *   - scroll-bar state (Word paints its own scroll bars; USER only stores
 *     pos/range per (hwnd, bar) in a side table)
 *   - ScrollWindow / ScrollDC pixel scrolling
 *   - an in-process clipboard store
 *   - text/query helpers (GetCharWidth, GetTextFace, GetTextColor, ...)
 *   - GetObject, GetBitmapBits/SetBitmapBits, CreateDIBitmap
 *   - misc query stubs with real semantics (ValidateRect, GetUpdateRect,
 *     GetKeyboardState, GetMessageTime, ...)
 *
 * NOTE on prototypes: most of these names are called implicitly by the
 * engine and are defined as K&R `intptr_t name()` weak stubs; adding
 * prototypes to windows.h would break the stub TUs, so the definitions
 * below are their own declarations. All return plain integers or handles
 * that live in the low-4GB arena, so implicit-int truncation at call
 * sites is safe. GetScrollPos/GetScrollRange (no stub existed) are
 * prototyped in windows.h.
 */

#include <stdio.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "wb_internal.h"

/* ---- scroll-bar state --------------------------------------------------- */

typedef struct WBScrollEntry {
    void *hwnd; /* raw handle value as passed by the engine */
    int bar;    /* SB_HORZ / SB_VERT / SB_CTL */
    int pos, min, max;
    int used;
} WBScrollEntry;

#define WB_SCROLL_MAX 256
static WBScrollEntry g_scroll[WB_SCROLL_MAX];

static WBScrollEntry *WBScrollFind(HWND hwnd, int bar, int create) {
    int i, free_i = -1;
    for (i = 0; i < WB_SCROLL_MAX; ++i) {
        if (g_scroll[i].used) {
            if (g_scroll[i].hwnd == (void *)hwnd && g_scroll[i].bar == bar) {
                return &g_scroll[i];
            }
        } else if (free_i < 0) {
            free_i = i;
        }
    }
    if (!create || free_i < 0) {
        return NULL;
    }
    g_scroll[free_i].used = 1;
    g_scroll[free_i].hwnd = (void *)hwnd;
    g_scroll[free_i].bar = bar;
    g_scroll[free_i].pos = 0;
    g_scroll[free_i].min = 0;
    g_scroll[free_i].max = 0;
    return &g_scroll[free_i];
}

int SetScrollPos(HWND hwnd, int bar, int pos, BOOL redraw) {
    WBScrollEntry *e = WBScrollFind(hwnd, bar, 1);
    int prev;
    (void)redraw; /* Word paints its own scroll bars */
    if (e == NULL) {
        return 0;
    }
    prev = e->pos;
    if (e->max > e->min) {
        if (pos < e->min) pos = e->min;
        if (pos > e->max) pos = e->max;
    }
    e->pos = pos;
    return prev;
}

int GetScrollPos(HWND hwnd, int bar) {
    WBScrollEntry *e = WBScrollFind(hwnd, bar, 0);
    return e != NULL ? e->pos : 0;
}

BOOL SetScrollRange(HWND hwnd, int bar, int min, int max, BOOL redraw) {
    WBScrollEntry *e = WBScrollFind(hwnd, bar, 1);
    (void)redraw;
    if (e == NULL) {
        return FALSE;
    }
    e->min = min;
    e->max = max;
    if (e->pos < min) e->pos = min;
    if (e->pos > max) e->pos = max;
    return TRUE;
}

BOOL GetScrollRange(HWND hwnd, int bar, LPINT min, LPINT max) {
    WBScrollEntry *e = WBScrollFind(hwnd, bar, 0);
    if (min != NULL) {
        *min = e != NULL ? e->min : 0;
    }
    if (max != NULL) {
        *max = e != NULL ? e->max : 0;
    }
    return TRUE;
}

/* ---- pixel scrolling ---------------------------------------------------- */

/* Move the source pixels in device rect [x0,y0)x[x1,y1) by (dx,dy).
 * The destination is allowed to lie outside the source rectangle: ScrollDC
 * commonly moves a line-sized source band from the bottom to the top of a
 * window. Rows are copied in an order safe for overlap. */
static void WBSurfaceScroll(SDL_Surface *s, int x0, int y0, int x1, int y1,
                            int dx, int dy) {
    int w, h, dst_x, dst_y, y;
    if (s == NULL) {
        return;
    }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w;
    if (y1 > s->h) y1 = s->h;
    w = x1 - x0;
    h = y1 - y0;
    if (w <= 0 || h <= 0 || (dx == 0 && dy == 0)) {
        return;
    }
    dst_x = x0 + dx;
    dst_y = y0 + dy;
    if (dy > 0 || (dy == 0 && dx > 0)) {
        /* moving down (or right in-place rows): iterate bottom-up */
        for (y = h - 1; y >= 0; --y) {
            memmove((Uint8 *)s->pixels + (size_t)(dst_y + y) * s->pitch +
                        (size_t)dst_x * 4,
                    (Uint8 *)s->pixels + (size_t)(y0 + y) * s->pitch +
                        (size_t)x0 * 4,
                    (size_t)w * 4);
        }
    } else {
        for (y = 0; y < h; ++y) {
            memmove((Uint8 *)s->pixels + (size_t)(dst_y + y) * s->pitch +
                        (size_t)dst_x * 4,
                    (Uint8 *)s->pixels + (size_t)(y0 + y) * s->pitch +
                        (size_t)x0 * 4,
                    (size_t)w * 4);
        }
    }
}

/* Clip a translated destination to limit while keeping the corresponding
 * source pixels paired with it. */
static int WBClipScrollSource(RECT *source, const RECT *limit, int dx, int dy) {
    RECT destination = {
        source->left + dx, source->top + dy,
        source->right + dx, source->bottom + dy
    };
    if (destination.left < limit->left)
        source->left += limit->left - destination.left;
    if (destination.top < limit->top)
        source->top += limit->top - destination.top;
    if (destination.right > limit->right)
        source->right -= destination.right - limit->right;
    if (destination.bottom > limit->bottom)
        source->bottom -= destination.bottom - limit->bottom;
    return source->left < source->right && source->top < source->bottom;
}

BOOL ScrollDC(HDC hdc, int dx, int dy, const RECT *scroll, const RECT *clip,
              HRGN update_rgn, RECT *update_rect) {
    WBDC *dc = WBDCFromHandle(hdc);
    RECT area, limit, tmp;
    (void)update_rgn; /* regions are not modeled */
    if (dc == NULL || dc->target == NULL) {
        return FALSE;
    }
    limit.left = dc->s.clip.x;
    limit.top = dc->s.clip.y;
    limit.right = dc->s.clip.x + dc->s.clip.w;
    limit.bottom = dc->s.clip.y + dc->s.clip.h;
    area = limit;
    if (scroll != NULL) {
        tmp.left = scroll->left + dc->s.org_x;
        tmp.top = scroll->top + dc->s.org_y;
        tmp.right = scroll->right + dc->s.org_x;
        tmp.bottom = scroll->bottom + dc->s.org_y;
        if (!WBRectIntersect(&area, &area, &tmp)) {
            return TRUE;
        }
    }
    if (clip != NULL) {
        tmp.left = clip->left + dc->s.org_x;
        tmp.top = clip->top + dc->s.org_y;
        tmp.right = clip->right + dc->s.org_x;
        tmp.bottom = clip->bottom + dc->s.org_y;
        if (!WBRectIntersect(&limit, &limit, &tmp) ||
            !WBRectIntersect(&area, &area, &limit)) {
            return TRUE;
        }
    }
    if (!WBClipScrollSource(&area, &limit, dx, dy)) {
        return TRUE;
    }
    {
        int scale = WBRenderScale(dc);
        WBSurfaceScroll(dc->target, (int)area.left * scale,
                        (int)area.top * scale, (int)area.right * scale,
                        (int)area.bottom * scale, dx * scale, dy * scale);
    }
    if (update_rect != NULL) {
        /* Exposed strip (union approximated by the larger of the two
         * strips; single-rect model). Reported in logical coords. */
        RECT u = area;
        if (dy > 0) {
            u.bottom = u.top + dy;
        } else if (dy < 0) {
            u.top = u.bottom + dy;
        } else if (dx > 0) {
            u.right = u.left + dx;
        } else if (dx < 0) {
            u.left = u.right + dx;
        } else {
            u.right = u.left;
            u.bottom = u.top;
        }
        update_rect->left = u.left - dc->s.org_x;
        update_rect->top = u.top - dc->s.org_y;
        update_rect->right = u.right - dc->s.org_x;
        update_rect->bottom = u.bottom - dc->s.org_y;
    }
    g_wb.present_dirty = 1;
    return TRUE;
}

BOOL ScrollWindow(HWND hwnd, int dx, int dy, const RECT *scroll,
                  const RECT *clip) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    RECT area, limit, screen, tmp, expose;
    if (w == NULL) {
        return FALSE;
    }
    WBEnsureInit();
    screen.left = screen.top = 0;
    screen.right = g_wb.screen_w;
    screen.bottom = g_wb.screen_h;
    if (!WBRectIntersect(&limit, &w->rect, &screen)) {
        return TRUE;
    }
    /* screen coords; client == window */
    area = limit;
    if (scroll != NULL) {
        tmp.left = scroll->left + w->rect.left;
        tmp.top = scroll->top + w->rect.top;
        tmp.right = scroll->right + w->rect.left;
        tmp.bottom = scroll->bottom + w->rect.top;
        if (!WBRectIntersect(&area, &area, &tmp)) {
            return TRUE;
        }
    }
    if (clip != NULL) {
        tmp.left = clip->left + w->rect.left;
        tmp.top = clip->top + w->rect.top;
        tmp.right = clip->right + w->rect.left;
        tmp.bottom = clip->bottom + w->rect.top;
        if (!WBRectIntersect(&limit, &limit, &tmp) ||
            !WBRectIntersect(&area, &area, &limit)) {
            return TRUE;
        }
    }
    if (!WBClipScrollSource(&area, &limit, dx, dy)) {
        return TRUE;
    }
    WBSurfaceScroll(WBScreen(), (int)area.left * g_wb.render_scale,
                    (int)area.top * g_wb.render_scale,
                    (int)area.right * g_wb.render_scale,
                    (int)area.bottom * g_wb.render_scale,
                    dx * g_wb.render_scale, dy * g_wb.render_scale);
    /* Invalidate the exposed strip(s), in client coordinates. */
    if (dy != 0) {
        expose = area;
        if (dy > 0) {
            expose.bottom = expose.top + dy;
        } else {
            expose.top = expose.bottom + dy;
        }
        expose.left -= w->rect.left;
        expose.right -= w->rect.left;
        expose.top -= w->rect.top;
        expose.bottom -= w->rect.top;
        InvalidateRect(hwnd, &expose, TRUE);
    }
    if (dx != 0) {
        expose = area;
        if (dx > 0) {
            expose.right = expose.left + dx;
        } else {
            expose.left = expose.right + dx;
        }
        expose.left -= w->rect.left;
        expose.right -= w->rect.left;
        expose.top -= w->rect.top;
        expose.bottom -= w->rect.top;
        InvalidateRect(hwnd, &expose, TRUE);
    }
    g_wb.present_dirty = 1;
    return TRUE;
}

/* ---- clipboard ---------------------------------------------------------- */

#define WB_CLIP_MAX 8

BOOL IsClipboardFormatAvailable(UINT format);
HANDLE GetClipboardData(UINT format);

typedef struct WBClipEntry {
    UINT format;
    HGLOBAL data;
} WBClipEntry;

static WBClipEntry g_clip[WB_CLIP_MAX];
static int g_clip_count;
static int g_clip_open;
static void *g_clip_opener; /* HWND that has the clipboard open right now */
static void *g_clip_owner;  /* HWND that called EmptyClipboard (Win owner) */
static char *g_clip_sdl_pushed; /* last text we exported to the SDL pasteboard */
static int g_clip_native_change = -1;

static void WBClipRelease(UINT format, HGLOBAL data) {
    if (data == NULL) return;
    if (format == CF_BITMAP) {
        DeleteObject((HGDIOBJ)data);
    } else {
        GlobalFree(data);
    }
}

static void WBClipDropAll(void) {
    int i;
    for (i = 0; i < g_clip_count; ++i) {
        WBClipRelease(g_clip[i].format, g_clip[i].data);
    }
    g_clip_count = 0;
}

/* If another app changed the macOS pasteboard since we last exported to it,
 * surrender ownership and expose its best native representation. Images are
 * converted to CF_DIB, which Word's existing FReadPict path understands. */
/* The SDL clipboard needs a live video device; in headless mode (software
 * framebuffer only, no SDL window) SDL_*ClipboardText faults. */
static int WBClipCanBridgeSDL(void) {
    return !g_wb.headless && g_wb.window != NULL;
}

static void WBClipImportExternal(void) {
    char *text = NULL;
    unsigned char *dib = NULL;
    size_t dib_size = 0;
    int change;
    if (!WBClipCanBridgeSDL()) {
        return;
    }
    change = WBMacPasteboardChangeCount();
    if (change == g_clip_native_change) return;
    g_clip_native_change = change;
    /* Any native change not made by our close/export path invalidates the
     * Win16 delayed-render owner and its process-local handles. */
    if (g_clip_owner != NULL) {
        SendMessageA((HWND)g_clip_owner, WM_DESTROYCLIPBOARD, 0, 0);
        g_clip_owner = NULL;
    }
    WBClipDropAll();

    dib = WBMacPasteboardCopyDIB(&dib_size);
    if (dib != NULL && dib_size != 0) {
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, dib_size);
        void *p = h != NULL ? GlobalLock(h) : NULL;
        if (p != NULL) {
            memcpy(p, dib, dib_size);
            GlobalUnlock(h);
            g_clip[0].format = CF_DIB;
            g_clip[0].data = h;
            g_clip_count = 1;
        } else if (h != NULL) {
            GlobalFree(h);
        }
        free(dib);
        /* An image pasteboard often carries a filename or source URL as a
         * text flavor. Prefer the actual image, as Windows CF_DIB would. */
        if (g_clip_count != 0) return;
    }
    text = SDL_HasClipboardText() ? SDL_GetClipboardText() : NULL;
    if (text == NULL || text[0] == '\0') {
        SDL_free(text);
        return;
    }
    {
        size_t len = strlen(text);
        /* LF -> CRLF for Word's CF_TEXT reader; len*2+1 upper bound. */
        HGLOBAL h = GlobalAlloc(GMEM_ZEROINIT, len * 2 + 1);
        char *p = (char *)GlobalLock(h);
        size_t r = 0, w = 0;
        for (r = 0; r < len; ++r) {
            if (text[r] == '\n' && (r == 0 || text[r - 1] != '\r')) {
                p[w++] = '\r';
            }
            p[w++] = text[r];
        }
        p[w] = '\0';
        GlobalUnlock(h);
        g_clip[0].format = CF_TEXT;
        g_clip[0].data = h;
        g_clip_count = 1;
    }
    free(g_clip_sdl_pushed);
    g_clip_sdl_pushed = strdup(text);
    SDL_free(text);
}

BOOL OpenClipboard(HWND hwnd) {
    if (g_clip_open) {
        return FALSE;
    }
    g_clip_open = 1;
    g_clip_opener = (void *)hwnd;
    WBClipImportExternal();
    return TRUE;
}

BOOL CloseClipboard(void) {
    int exported = 0;
    if (!g_clip_open) {
        return FALSE;
    }
    /* Export Word-owned pictures before text. Picture selections deliberately
     * do not advertise CF_TEXT, while DIB is the lossless interchange shared
     * by the engine and this bridge. GetClipboardData forces delayed render. */
    if (WBClipCanBridgeSDL() && g_clip_owner != NULL &&
        IsClipboardFormatAvailable(CF_DIB)) {
        HGLOBAL h = (HGLOBAL)GetClipboardData(CF_DIB);
        const void *p = h != NULL ? GlobalLock(h) : NULL;
        size_t size = h != NULL ? GlobalSize(h) : 0;
        if (p != NULL && size != 0)
            exported = WBMacPasteboardWriteDIB(p, size);
        if (p != NULL) GlobalUnlock(h);
    }
    if (WBClipCanBridgeSDL() && g_clip_owner != NULL && !exported &&
        IsClipboardFormatAvailable(CF_BITMAP)) {
        HBITMAP bitmap = (HBITMAP)GetClipboardData(CF_BITMAP);
        WBGdiObj *object = WBObjFromHandle((HGDIOBJ)bitmap);
        if (object != NULL && object->type == WB_OBJ_BITMAP &&
            object->surface != NULL) {
            SDL_Surface *surface = object->surface;
            size_t stride = ((size_t)surface->w * 3 + 3) & ~(size_t)3;
            size_t size = sizeof(BITMAPINFOHEADER) + stride * (size_t)surface->h;
            unsigned char *dib = calloc(1, size);
            if (dib != NULL) {
                BITMAPINFOHEADER *header = (BITMAPINFOHEADER *)dib;
                int x, y;
                header->biSize = sizeof(*header);
                header->biWidth = surface->w;
                header->biHeight = surface->h;
                header->biPlanes = 1;
                header->biBitCount = 24;
                header->biCompression = BI_RGB;
                header->biSizeImage = (DWORD)(stride * (size_t)surface->h);
                for (y = 0; y < surface->h; ++y) {
                    const Uint32 *source = (const Uint32 *)
                        ((const Uint8 *)surface->pixels + (size_t)y * surface->pitch);
                    unsigned char *target = dib + sizeof(*header) +
                        (size_t)(surface->h - 1 - y) * stride;
                    for (x = 0; x < surface->w; ++x) {
                        Uint8 red, green, blue;
                        SDL_GetRGB(source[x], surface->format, &red, &green, &blue);
                        target[x * 3] = blue;
                        target[x * 3 + 1] = green;
                        target[x * 3 + 2] = red;
                    }
                }
                exported = WBMacPasteboardWriteDIB(dib, size);
                free(dib);
            }
        }
    }
    /* Fall back to text for ordinary selections. */
    if (WBClipCanBridgeSDL() && g_clip_owner != NULL && !exported &&
        IsClipboardFormatAvailable(CF_TEXT)) {
        HANDLE h = GetClipboardData(CF_TEXT);
        const char *p = (h != NULL) ? (const char *)GlobalLock((HGLOBAL)h) : NULL;
        if (p != NULL) {
            size_t capacity = GlobalSize((HGLOBAL)h);
            size_t length = strnlen(p, capacity);
            if (length < capacity) {
                char *copy = malloc(length + 1);
                if (copy != NULL) {
                    memcpy(copy, p, length + 1);
                    if (SDL_SetClipboardText(copy) == 0) {
                        free(g_clip_sdl_pushed);
                        g_clip_sdl_pushed = copy;
                        exported = 1;
                    } else {
                        free(copy);
                    }
                }
            }
            GlobalUnlock((HGLOBAL)h);
        }
    }
    if (WBClipCanBridgeSDL() && g_clip_owner != NULL) {
        if (!exported) WBMacPasteboardClear();
        g_clip_native_change = WBMacPasteboardChangeCount();
    }
    g_clip_open = 0;
    g_clip_opener = NULL;
    return TRUE;
}

BOOL EmptyClipboard(void) {
    if (!g_clip_open) {
        return FALSE;
    }
    /* Notify the owner it is losing the clipboard contents.  Windows sends
     * this even when the owner is re-emptying its own clipboard; Word guards
     * that case with vsab.fDontDestroyClip. */
    if (g_clip_owner != NULL) {
        SendMessageA((HWND)g_clip_owner, WM_DESTROYCLIPBOARD, 0, 0);
    }
    WBClipDropAll();
    g_clip_owner = g_clip_opener; /* opener becomes the owner (Win semantics) */
    return TRUE;
}

HANDLE SetClipboardData(UINT format, HANDLE data) {
    int i;
    for (i = 0; i < g_clip_count; ++i) {
        if (g_clip[i].format == format) {
            if (g_clip[i].data != NULL && g_clip[i].data != (HGLOBAL)data)
                WBClipRelease(g_clip[i].format, g_clip[i].data);
            g_clip[i].data = (HGLOBAL)data;
            return data;
        }
    }
    if (g_clip_count >= WB_CLIP_MAX) {
        return NULL;
    }
    g_clip[g_clip_count].format = format;
    g_clip[g_clip_count].data = (HGLOBAL)data;
    ++g_clip_count;
    return data;
}

HANDLE GetClipboardData(UINT format) {
    int i;
    for (i = 0; i < g_clip_count; ++i) {
        if (g_clip[i].format == format) {
            /* Delayed rendering: SetClipboardData(fmt, NULL) means "ask the
             * owner to render on demand" via WM_RENDERFORMAT (Word's copy
             * path always defers; raremsg.c routes this to FRenderFormat).
             * CF_OWNERDISPLAY is only ever painted, never rendered. */
            if (g_clip[i].data == NULL && g_clip_owner != NULL &&
                format != CF_OWNERDISPLAY) {
                SendMessageA((HWND)g_clip_owner, WM_RENDERFORMAT,
                             (WPARAM)format, 0);
            }
            return (HANDLE)g_clip[i].data;
        }
    }
    return NULL;
}

BOOL IsClipboardFormatAvailable(UINT format) {
    int i;
    for (i = 0; i < g_clip_count; ++i) {
        if (g_clip[i].format == format) {
            return TRUE;
        }
    }
    return FALSE;
}

UINT EnumClipboardFormats(UINT format) {
    int i;
    if (format == 0) {
        return g_clip_count > 0 ? g_clip[0].format : 0;
    }
    for (i = 0; i < g_clip_count; ++i) {
        if (g_clip[i].format == format) {
            return i + 1 < g_clip_count ? g_clip[i + 1].format : 0;
        }
    }
    return 0;
}

HWND GetClipboardOwner(void) {
    return (HWND)g_clip_owner;
}

/* RegisterClipboardFormatA is already a strong atom-table implementation in
 * win32_stubs2.c; deliberately NOT redefined here. */

/* ---- text / DC queries -------------------------------------------------- */

BOOL GetCharWidth(HDC hdc, UINT first, UINT last, LPINT widths) {
    UINT c;
    if (WBDCFromHandle(hdc) == NULL || widths == NULL || last < first) {
        return FALSE;
    }
    for (c = first; c <= last; ++c) {
        char ch = (char)(c & 0xFF);
        SIZE sz = {0, 0};
        if (!GetTextExtentPoint32A(hdc, &ch, 1, &sz)) {
            return FALSE;
        }
        widths[c - first] = (int)sz.cx;
    }
    return TRUE;
}

int GetTextFace(HDC hdc, int count, LPSTR out) {
    WBDC *dc = WBDCFromHandle(hdc);
    const char *face = "Arial";
    int len;
    if (dc != NULL && dc->s.font != NULL && dc->s.font->lf.lfFaceName[0]) {
        face = dc->s.font->lf.lfFaceName;
    }
    len = (int)strlen(face);
    if (out == NULL || count <= 0) {
        return len + 1; /* buffer size needed, incl. NUL */
    }
    if (len >= count) {
        len = count - 1;
    }
    memcpy(out, face, (size_t)len);
    out[len] = '\0';
    return len;
}

COLORREF GetTextColor(HDC hdc) {
    WBDC *dc = WBDCFromHandle(hdc);
    return dc != NULL ? dc->s.text_color : RGB(0, 0, 0);
}

COLORREF GetBkColor(HDC hdc) {
    WBDC *dc = WBDCFromHandle(hdc);
    return dc != NULL ? dc->s.bk_color : RGB(255, 255, 255);
}

/* ---- GetObject ---------------------------------------------------------- */

int GetObject(HGDIOBJ handle, int size, void *out) {
    WBGdiObj *o = WBObjFromHandle(handle);
    if (o == NULL) {
        return 0;
    }
    switch (o->type) {
    case WB_OBJ_BITMAP: {
        BITMAP bm;
        memset(&bm, 0, sizeof(bm));
        bm.bmType = 0;
        bm.bmWidth = o->surface != NULL ? o->surface->w : 0;
        bm.bmHeight = o->surface != NULL ? o->surface->h : 0;
        bm.bmWidthBytes = bm.bmWidth * 4;
        bm.bmPlanes = 1;
        bm.bmBitsPixel = 32;
        bm.bmBits = NULL;
        if (out == NULL) {
            return (int)sizeof(bm);
        }
        if (size > (int)sizeof(bm)) {
            size = (int)sizeof(bm);
        }
        if (size <= 0) {
            return 0;
        }
        memcpy(out, &bm, (size_t)size);
        return size;
    }
    case WB_OBJ_FONT: {
        if (out == NULL) {
            return (int)sizeof(LOGFONT);
        }
        if (size > (int)sizeof(LOGFONT)) {
            size = (int)sizeof(LOGFONT);
        }
        if (size <= 0) {
            return 0;
        }
        memcpy(out, &o->lf, (size_t)size);
        return size;
    }
    default:
        return 0; /* pen/brush info not modeled */
    }
}

int GetObjectA(HGDIOBJ handle, int size, void *out) {
    return GetObject(handle, size, out);
}

/* ---- paint / input queries ---------------------------------------------- */

BOOL ValidateRect(HWND hwnd, const RECT *rect) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    (void)rect; /* single-rect dirty model: clear all pending state */
    if (w == NULL) {
        return TRUE;
    }
    w->dirty = 0;
    w->erase_pending = 0;
    return TRUE;
}

BOOL GetUpdateRect(HWND hwnd, RECT *rect, BOOL erase) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    RECT dirty_client;
    if (w == NULL || !w->dirty) {
        if (rect != NULL) {
            rect->left = rect->top = rect->right = rect->bottom = 0;
        }
        return FALSE;
    }
    dirty_client.left = w->dirty_rect.left - w->rect.left;
    dirty_client.top = w->dirty_rect.top - w->rect.top;
    dirty_client.right = w->dirty_rect.right - w->rect.left;
    dirty_client.bottom = w->dirty_rect.bottom - w->rect.top;
    if (rect != NULL) {
        /* dirty_rect is screen coords; report client coords. */
        *rect = dirty_client;
    }
    if (erase && w->erase_pending) {
        HDC hdc = GetDC(hwnd);
        HBRUSH background =
            w->cls != NULL && w->cls->background != NULL
                ? w->cls->background
                : (HBRUSH)GetStockObject(WHITE_BRUSH);
        /* Win16 GetUpdateRect(..., TRUE) performs the pending background
         * erase before returning. Word depends on that side effect, then
         * validates the update region itself after updating its EDL cache.
         * Deferring the erase to BeginPaint loses it at that ValidateRect and
         * leaves old glyphs behind after a large scroll. */
        if (hdc != NULL) {
            FillRect(hdc, &dirty_client, background);
            ReleaseDC(hwnd, hdc);
        }
        w->erase_pending = 0;
    }
    return TRUE;
}

UINT GetCaretBlinkTime(void) {
    return 500;
}

UINT GetDoubleClickTime(void) {
    return 500;
}

BOOL GetKeyboardState(BYTE *state) {
    if (state == NULL) {
        return FALSE;
    }
    memset(state, 0, 256);
    return TRUE;
}

BOOL GetInputState(void) {
    int idx;

    /* Word uses this as the cheap gate before peeking its Win32 queue.
     * Keeping it permanently false delays real keyboard/mouse input until
     * a periodic forced peek, which is visible as uneven typing/navigation.
     * Pump SDL without removing anything, then inspect both queue layers. */
    SDL_PumpEvents();
    if (SDL_HasEvents(SDL_KEYDOWN, SDL_TEXTINPUT) ||
        SDL_HasEvent(SDL_MOUSEMOTION) ||
        SDL_HasEvent(SDL_MOUSEBUTTONDOWN) ||
        SDL_HasEvent(SDL_MOUSEBUTTONUP) ||
        SDL_HasEvent(SDL_MOUSEWHEEL)) {
        return TRUE;
    }
    for (idx = g_wb.q_head; idx != g_wb.q_tail;
         idx = (idx + 1) % WB_QUEUE_MAX) {
        UINT msg = g_wb.queue[idx].message;
        if ((msg >= WM_KEYFIRST && msg <= WM_KEYLAST) ||
            (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST)) {
            return TRUE;
        }
    }
    return FALSE;
}

LONG GetMessageTime(void) {
    return (LONG)SDL_GetTicks();
}

BOOL AnyPopup(void) {
    return FALSE;
}

/* ---- bitmap bits -------------------------------------------------------- */

LONG GetBitmapBits(HBITMAP bitmap, LONG count, void *bits) {
    WBGdiObj *o = WBObjFromHandle((HGDIOBJ)bitmap);
    long copied = 0;
    int y;
    if (o == NULL || o->type != WB_OBJ_BITMAP || o->surface == NULL ||
        bits == NULL || count <= 0) {
        return 0;
    }
    for (y = 0; y < o->surface->h && copied < count; ++y) {
        long n = (long)o->surface->w * 4;
        if (n > count - copied) {
            n = count - copied;
        }
        memcpy((Uint8 *)bits + copied,
               (Uint8 *)o->surface->pixels + (size_t)y * o->surface->pitch,
               (size_t)n);
        copied += n;
    }
    return copied;
}

LONG SetBitmapBits(HBITMAP bitmap, LONG count, const void *bits) {
    WBGdiObj *o = WBObjFromHandle((HGDIOBJ)bitmap);
    long copied = 0;
    int y;
    if (o == NULL || o->type != WB_OBJ_BITMAP || o->surface == NULL ||
        bits == NULL || count <= 0) {
        return 0;
    }
    for (y = 0; y < o->surface->h && copied < count; ++y) {
        long n = (long)o->surface->w * 4;
        if (n > count - copied) {
            n = count - copied;
        }
        memcpy((Uint8 *)o->surface->pixels + (size_t)y * o->surface->pitch,
               (Uint8 *)bits + copied, (size_t)n);
        copied += n;
    }
    g_wb.present_dirty = 1;
    return copied;
}

/* ---- CreateDIBitmap ----------------------------------------------------- */

/* Expand DIB pixel data (1/4/8-bit palettized, 24-bit BGR, 32-bit BGRX,
 * bottom-up when height > 0) into a backend 32bpp bitmap surface. */
HBITMAP CreateDIBitmap(HDC hdc, const void *hdr, DWORD init, const void *bits,
                       const void *bmi, UINT usage) {
    const BITMAPINFOHEADER *bih = (const BITMAPINFOHEADER *)hdr;
    const RGBTRIPLE *core_pal = NULL;
    HBITMAP hbm;
    WBGdiObj *o;
    int w, h, bpp, top_down = 0, y, x;
    int planes = 1;
    DWORD compression = BI_RGB;
    size_t stride;
    const RGBQUAD *pal = NULL;
    int pal_count = 0;
    if (bih == NULL || usage != DIB_RGB_COLORS) {
        return NULL;
    }
    if (bih->biSize == sizeof(BITMAPCOREHEADER)) {
        const BITMAPCOREHEADER *bch = (const BITMAPCOREHEADER *)hdr;
        w = bch->bcWidth;
        h = bch->bcHeight;
        bpp = bch->bcBitCount;
        planes = bch->bcPlanes;
        if (bmi != NULL && bpp <= 8) {
            core_pal = (const RGBTRIPLE *)((const Uint8 *)bmi +
                                            sizeof(BITMAPCOREHEADER));
        }
    } else if (bih->biSize >= sizeof(BITMAPINFOHEADER)) {
        w = (int)bih->biWidth;
        h = (int)bih->biHeight;
        bpp = bih->biBitCount;
        planes = bih->biPlanes;
        compression = bih->biCompression;
    } else {
        return NULL;
    }
    if (h < 0) {
        if (h == INT_MIN) {
            return NULL;
        }
        h = -h;
        top_down = 1;
    }
    if (w <= 0 || h <= 0 || planes != 1 || compression != BI_RGB ||
        (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32) ||
        w > (INT_MAX - 31) / bpp) {
        return NULL;
    }
    if (core_pal != NULL) {
        pal_count = 1 << bpp;
    }
    hbm = CreateBitmap(w, h, 1, 32, NULL);
    o = WBObjFromHandle((HGDIOBJ)hbm);
    if (o == NULL || o->surface == NULL) {
        return hbm;
    }
    if ((init & CBM_INIT) == 0 || bits == NULL) {
        return hbm;
    }
    if (bpp <= 8) {
        const BITMAPINFO *info = (const BITMAPINFO *)bmi;
        if (info == NULL) {
            info = (const BITMAPINFO *)hdr; /* header+colors contiguous */
        }
        if (info != NULL && info->bmiHeader.biSize >= sizeof(BITMAPINFOHEADER)) {
            pal = (const RGBQUAD *)((const Uint8 *)info +
                                    info->bmiHeader.biSize);
            pal_count = (int)info->bmiHeader.biClrUsed;
            if (pal_count == 0) {
                pal_count = 1 << bpp;
            }
        }
    }
    stride = (((size_t)bpp * (size_t)w + 31) / 32) * 4;
    for (y = 0; y < h && y < o->surface->h; ++y) {
        int src_row = top_down ? y : (h - 1 - y);
        const Uint8 *src = (const Uint8 *)bits + (size_t)src_row * stride;
        Uint32 *dst = (Uint32 *)((Uint8 *)o->surface->pixels +
                                 (size_t)y * o->surface->pitch);
        for (x = 0; x < w && x < o->surface->w; ++x) {
            Uint8 r = 0, g = 0, b = 0;
            int idx = -1;
            switch (bpp) {
            case 1:
                idx = (src[x >> 3] >> (7 - (x & 7))) & 1;
                break;
            case 4:
                idx = (x & 1) ? (src[x >> 1] & 0x0F) : (src[x >> 1] >> 4);
                break;
            case 8:
                idx = src[x];
                break;
            case 24:
                b = src[x * 3];
                g = src[x * 3 + 1];
                r = src[x * 3 + 2];
                break;
            case 32:
                b = src[x * 4];
                g = src[x * 4 + 1];
                r = src[x * 4 + 2];
                break;
            default: /* 16-bit etc. not modeled */
                b = g = r = 0;
                break;
            }
            if (idx >= 0) {
                if (core_pal != NULL && idx < pal_count) {
                    b = core_pal[idx].rgbtBlue;
                    g = core_pal[idx].rgbtGreen;
                    r = core_pal[idx].rgbtRed;
                } else if (pal != NULL && idx < pal_count) {
                    b = pal[idx].rgbBlue;
                    g = pal[idx].rgbGreen;
                    r = pal[idx].rgbRed;
                } else {
                    /* no color table: mono convention 0=black, max=white */
                    b = g = r = (Uint8)(idx ? 255 : 0);
                }
            }
            dst[x] = SDL_MapRGB(o->surface->format, r, g, b);
        }
    }
    (void)hdc;
    return hbm;
}
