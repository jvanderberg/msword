/*
 * GDI core for the SDL2 backend: objects, DCs, blits, lines, fills.
 * All drawing is software rendering into 32-bit RGBA surfaces.
 */

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "wb_internal.h"

#define WBH(p) ((HWND)WBHandleEncode((void *)(p)))

/* ---- object construction ----------------------------------------------- */

static WBGdiObj *WBNewObj(WBObjType type) {
    WBGdiObj *o = (WBGdiObj *)WBLowAlloc(sizeof(*o));
    o->magic = WB_MAGIC_GDI;
    o->type = type;
    return o;
}

HPEN CreatePen(int style, int width, COLORREF color) {
    WBGdiObj *o = WBNewObj(WB_OBJ_PEN);
    o->pen_style = style;
    o->pen_width = width > 0 ? width : 1;
    o->color = color;
    return (HPEN)WBHandleEncode((void *)(o));
}

HBRUSH CreateSolidBrush(COLORREF color) {
    WBGdiObj *o = WBNewObj(WB_OBJ_BRUSH);
    o->color = color;
    return (HBRUSH)WBHandleEncode((void *)(o));
}

HBRUSH CreatePatternBrush(HBITMAP bitmap) {
    WBGdiObj *o = WBNewObj(WB_OBJ_BRUSH);
    o->pattern = WBObjFromHandle((HGDIOBJ)bitmap);
    o->color = RGB(0, 0, 0);
    return (HBRUSH)WBHandleEncode((void *)(o));
}

static SDL_Surface *WBNewSurface(int w, int h) {
    SDL_Surface *s;
    if (w <= 0) w = 1;
    if (h <= 0) h = 1;
    s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
    if (s != NULL) {
        SDL_FillRect(s, NULL, SDL_MapRGB(s->format, 255, 255, 255));
        SDL_SetSurfaceBlendMode(s, SDL_BLENDMODE_NONE);
    }
    return s;
}

static HBITMAP WBCreateBitmapObj(int w, int h) {
    WBGdiObj *o = WBNewObj(WB_OBJ_BITMAP);
    o->surface = WBNewSurface(w, h);
    return (HBITMAP)WBHandleEncode((void *)(o));
}

HBITMAP CreateCompatibleBitmap(HDC hdc, int width, int height) {
    (void)hdc;
    WBEnsureInit();
    return WBCreateBitmapObj(width, height);
}

static void WBSetPx(SDL_Surface *s, int x, int y, Uint32 c);

/* Win16 CreateBitmap(w, h, planes, bpp, bits). For monochrome bitmaps we
 * honor the bit data (Word builds its dithered "lit button" pattern brush
 * this way: initwin.c rgchPatDither). Win16 scan lines are WORD-aligned.
 * Mono convention: bit 1 -> white, bit 0 -> black. */
HBITMAP CreateBitmap(int width, int height, UINT planes, UINT bpp,
                     const void *bits) {
    HBITMAP bm;
    WBEnsureInit();
    bm = WBCreateBitmapObj(width, height);
    if (bits != NULL && planes == 1 && bpp == 1) {
        WBGdiObj *o = WBObjFromHandle((HGDIOBJ)bm);
        if (o != NULL && o->surface != NULL) {
            SDL_Surface *s = o->surface;
            const unsigned char *rows = (const unsigned char *)bits;
            int stride = ((width + 15) / 16) * 2; /* WORD-aligned rows */
            Uint32 white = SDL_MapRGB(s->format, 255, 255, 255);
            Uint32 black = SDL_MapRGB(s->format, 0, 0, 0);
            int x, y;
            for (y = 0; y < height && y < s->h; ++y) {
                const unsigned char *row = rows + (size_t)y * stride;
                for (x = 0; x < width && x < s->w; ++x) {
                    int bit = (row[x >> 3] >> (7 - (x & 7))) & 1;
                    WBSetPx(s, x, y, bit ? white : black);
                }
            }
        }
    }
    return bm;
}

/* LoadBitmap: resource loading is not wired up. For the OEM (OBM_*) stock
 * bitmaps Word's self-drawn scroll bars stretch onto the screen (rsb.c
 * FInitRSB/RSBPaintBms), synthesize classic Win3.x visuals: light-gray
 * face, black outline, black arrow glyph. Anything else gets a plain
 * button-face gray tile so stray blits stay clean (the old checker
 * placeholder rendered as a garbled strip). */
static void WBSetPx(SDL_Surface *s, int x, int y, Uint32 c) {
    if (x >= 0 && x < s->w && y >= 0 && y < s->h) {
        *((Uint32 *)((Uint8 *)s->pixels + y * s->pitch) + x) = c;
    }
}

HBITMAP LoadBitmapA(HINSTANCE instance, LPCSTR name) {
    HBITMAP bm;
    WBGdiObj *o;
    SDL_Surface *s;
    Uint32 face, black;
    unsigned id = 0;
    int x, y, i;
    (void)instance;
    WBEnsureInit();
    if (((uintptr_t)name >> 16) == 0) {
        id = (unsigned)(uintptr_t)name;
    }
    bm = WBCreateBitmapObj(16, 16);
    o = WBObjFromHandle((HGDIOBJ)bm);
    if (o == NULL || o->surface == NULL) {
        return bm;
    }
    s = o->surface;
    face = SDL_MapRGB(s->format, 192, 192, 192);
    black = SDL_MapRGB(s->format, 0, 0, 0);
    SDL_FillRect(s, NULL, face);
    switch (id) {
    case OBM_UPARROW:
    case OBM_UPARROWD:
    case OBM_OLD_UPARROW:
    case OBM_DNARROW:
    case OBM_DNARROWD:
    case OBM_OLD_DNARROW: {
        int down = (id == OBM_DNARROW || id == OBM_DNARROWD ||
                    id == OBM_OLD_DNARROW);
        /* outline box */
        for (i = 0; i < 16; ++i) {
            WBSetPx(s, i, 0, black);
            WBSetPx(s, i, 15, black);
            WBSetPx(s, 0, i, black);
            WBSetPx(s, 15, i, black);
        }
        /* triangle glyph, 6 rows */
        for (y = 0; y < 6; ++y) {
            int row = down ? 10 - y : 5 + y;
            for (x = 7 - y; x <= 8 + y; ++x) {
                WBSetPx(s, x, row, black);
            }
        }
        break;
    }
    case OBM_LFARROW:
    case OBM_LFARROWD:
    case OBM_OLD_LFARROW:
    case OBM_RGARROW:
    case OBM_RGARROWD:
    case OBM_OLD_RGARROW: {
        int right = (id == OBM_RGARROW || id == OBM_RGARROWD ||
                     id == OBM_OLD_RGARROW);
        for (i = 0; i < 16; ++i) {
            WBSetPx(s, i, 0, black);
            WBSetPx(s, i, 15, black);
            WBSetPx(s, 0, i, black);
            WBSetPx(s, 15, i, black);
        }
        for (x = 0; x < 6; ++x) {
            int col = right ? 10 - x : 5 + x;
            for (y = 7 - x; y <= 8 + x; ++y) {
                WBSetPx(s, col, y, black);
            }
        }
        break;
    }
    case OBM_BTSIZE:
    case OBM_SIZE:
        /* size box: gray face with a diagonal grip hint */
        for (i = 4; i < 16; ++i) {
            WBSetPx(s, i, i, black);
            WBSetPx(s, i, i - 4, black);
        }
        break;
    default:
        /* plain button-face tile */
        break;
    }
    return bm;
}

HBITMAP LoadBitmap(HINSTANCE instance, LPCSTR name) {
    return LoadBitmapA(instance, name);
}

/* ---- stock objects ------------------------------------------------------ */

HGDIOBJ GetStockObject(int index) {
    static WBGdiObj *stock[18];
    WBGdiObj *o;
    if (index < 0 || index > DEFAULT_GUI_FONT) {
        return NULL;
    }
    if (stock[index] != NULL) {
        return (HGDIOBJ)WBHandleEncode((void *)(stock[index]));
    }
    switch (index) {
    case WHITE_BRUSH:
        o = WBObjFromHandle(CreateSolidBrush(RGB(255, 255, 255)));
        break;
    case LTGRAY_BRUSH:
        o = WBObjFromHandle(CreateSolidBrush(RGB(192, 192, 192)));
        break;
    case GRAY_BRUSH:
        o = WBObjFromHandle(CreateSolidBrush(RGB(128, 128, 128)));
        break;
    case DKGRAY_BRUSH:
        o = WBObjFromHandle(CreateSolidBrush(RGB(64, 64, 64)));
        break;
    case BLACK_BRUSH:
        o = WBObjFromHandle(CreateSolidBrush(RGB(0, 0, 0)));
        break;
    case NULL_BRUSH:
        o = WBObjFromHandle(CreateSolidBrush(RGB(255, 255, 255)));
        o->brush_null = 1;
        break;
    case WHITE_PEN:
        o = WBObjFromHandle(CreatePen(PS_SOLID, 1, RGB(255, 255, 255)));
        break;
    case NULL_PEN:
        o = WBObjFromHandle(CreatePen(PS_NULL, 1, RGB(0, 0, 0)));
        break;
    case BLACK_PEN:
        o = WBObjFromHandle(CreatePen(PS_SOLID, 1, RGB(0, 0, 0)));
        break;
    default: /* fonts / palette: a default font object */
        o = WBNewObj(WB_OBJ_FONT);
        o->lf.lfHeight = -12;
        o->lf.lfWeight = FW_NORMAL;
        snprintf(o->lf.lfFaceName, LF_FACESIZE, "%s",
                 (index == OEM_FIXED_FONT || index == ANSI_FIXED_FONT ||
                  index == SYSTEM_FIXED_FONT)
                     ? "Courier"
                     : "System");
        break;
    }
    o->stock = 1;
    stock[index] = o;
    return (HGDIOBJ)WBHandleEncode((void *)(o));
}

BOOL DeleteObject(HGDIOBJ object) {
    WBGdiObj *o = WBObjFromHandle(object);
    if (o == NULL) {
        return FALSE;
    }
    if (o->stock) {
        return TRUE;
    }
    if (o->surface != NULL) {
        SDL_FreeSurface(o->surface);
    }
    o->magic = 0;
    WBLowFree(o);
    return TRUE;
}

/* ---- DC management ------------------------------------------------------ */

HDC CreateCompatibleDC(HDC hdc) {
    WBDC *dc;
    (void)hdc;
    WBEnsureInit();
    dc = WBCreateScreenDC(NULL);
    dc->is_screen = 0;
    dc->hwnd = NULL;
    /* Start with a 1x1 default bitmap. */
    dc->s.bitmap = WBObjFromHandle((HGDIOBJ)WBCreateBitmapObj(1, 1));
    dc->target = dc->s.bitmap->surface;
    dc->s.clip.x = 0;
    dc->s.clip.y = 0;
    dc->s.clip.w = dc->target->w;
    dc->s.clip.h = dc->target->h;
    dc->s.org_x = 0;
    dc->s.org_y = 0;
    return (HDC)WBHandleEncode((void *)(dc));
}

BOOL DeleteDC(HDC hdc) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL) {
        return FALSE;
    }
    WBDestroyDC(dc);
    return TRUE;
}

HGDIOBJ SelectObject(HDC hdc, HGDIOBJ object) {
    WBDC *dc;
    if (getenv("WB_TRACE") != NULL) {
        fprintf(stderr, "[trace] SelectObject(%p, %p)\n", (void *)hdc,
                (void *)object);
    }
    dc = WBDCFromHandle(hdc);
    WBGdiObj *o = WBObjFromHandle(object);
    WBGdiObj *prev = NULL;
    if (dc == NULL || o == NULL) {
        return NULL;
    }
    switch (o->type) {
    case WB_OBJ_PEN:
        prev = dc->s.pen;
        dc->s.pen = o;
        break;
    case WB_OBJ_BRUSH:
        prev = dc->s.brush;
        dc->s.brush = o;
        break;
    case WB_OBJ_FONT:
        prev = dc->s.font;
        dc->s.font = o;
        break;
    case WB_OBJ_BITMAP:
        if (dc->is_screen || o->surface == NULL) {
            return NULL;
        }
        prev = dc->s.bitmap;
        dc->s.bitmap = o;
        dc->target = o->surface;
        dc->s.clip.x = 0;
        dc->s.clip.y = 0;
        dc->s.clip.w = o->surface->w;
        dc->s.clip.h = o->surface->h;
        break;
    }
    return (HGDIOBJ)WBHandleEncode((void *)(prev));
}

HGDIOBJ GetCurrentObject(HDC hdc, UINT type) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL) {
        return NULL;
    }
    switch (type) {
    case OBJ_PEN:
        return (HGDIOBJ)WBHandleEncode((void *)(dc->s.pen));
    case OBJ_BRUSH:
        return (HGDIOBJ)WBHandleEncode((void *)(dc->s.brush));
    case OBJ_FONT:
        return (HGDIOBJ)WBHandleEncode((void *)(dc->s.font));
    case OBJ_BITMAP:
        return (HGDIOBJ)WBHandleEncode((void *)(dc->s.bitmap));
    default:
        return NULL;
    }
}

int SaveDC(HDC hdc) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || dc->save_count >= WB_DC_SAVE_MAX) {
        return 0;
    }
    dc->saved[dc->save_count++] = dc->s;
    return dc->save_count;
}

BOOL RestoreDC(HDC hdc, int saved) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || dc->save_count == 0) {
        return FALSE;
    }
    if (saved < 0) {
        saved = dc->save_count + 1 + saved;
    }
    if (saved <= 0 || saved > dc->save_count) {
        return FALSE;
    }
    dc->s = dc->saved[saved - 1];
    dc->save_count = saved - 1;
    if (!dc->is_screen && dc->s.bitmap != NULL) {
        dc->target = dc->s.bitmap->surface;
    }
    return TRUE;
}

/* ---- DC attributes ------------------------------------------------------ */

int SetBkMode(HDC hdc, int mode) {
    WBDC *dc = WBDCFromHandle(hdc);
    int prev;
    if (dc == NULL) {
        return 0;
    }
    prev = dc->s.bk_mode;
    dc->s.bk_mode = mode;
    return prev;
}

COLORREF SetBkColor(HDC hdc, COLORREF color) {
    WBDC *dc = WBDCFromHandle(hdc);
    COLORREF prev;
    if (dc == NULL) {
        return 0;
    }
    prev = dc->s.bk_color;
    dc->s.bk_color = color;
    return prev;
}

COLORREF SetTextColor(HDC hdc, COLORREF color) {
    WBDC *dc = WBDCFromHandle(hdc);
    COLORREF prev;
    if (dc == NULL) {
        return 0;
    }
    prev = dc->s.text_color;
    dc->s.text_color = color;
    return prev;
}

int SetROP2(HDC hdc, int rop2) {
    WBDC *dc = WBDCFromHandle(hdc);
    int prev;
    if (dc == NULL) {
        return 0;
    }
    prev = dc->s.rop2;
    dc->s.rop2 = rop2;
    return prev;
}

int SetStretchBltMode(HDC hdc, int mode) {
    WBDC *dc = WBDCFromHandle(hdc);
    int prev;
    if (dc == NULL) {
        return 0;
    }
    prev = dc->s.stretch_mode;
    dc->s.stretch_mode = mode;
    return prev;
}

int GetDeviceCaps(HDC hdc, int index) {
    (void)hdc;
    WBEnsureInit();
    switch (index) {
    case LOGPIXELSX:
    case LOGPIXELSY:
        return 96;
    case HORZRES:
        return g_wb.screen_w;
    case VERTRES:
        return g_wb.screen_h;
    case HORZSIZE: /* mm */
        return g_wb.screen_w * 254 / 960;
    case VERTSIZE:
        return g_wb.screen_h * 254 / 960;
    case BITSPIXEL:
        return 32;
    case PLANES:
        return 1;
    case NUMCOLORS:
        return -1;
    case ASPECTX:
    case ASPECTY:
        return 36;
    case ASPECTXY:
        return 51;
    case TECHNOLOGY:
        return 1; /* DT_RASDISPLAY */
    case RASTERCAPS:
        return 0x0001 | 0x0008 | 0x0800; /* RC_BITBLT|RC_BITMAP64|RC_STRETCHBLT */
    case NUMFONTS:
        return 4;
    default:
        return 0;
    }
}

/* ---- clipping ----------------------------------------------------------- */

static int WBClipResult(const SDL_Rect *c) {
    if (c->w <= 0 || c->h <= 0) {
        return NULLREGION;
    }
    return SIMPLEREGION;
}

int IntersectClipRect(HDC hdc, int left, int top, int right, int bottom) {
    WBDC *dc = WBDCFromHandle(hdc);
    RECT a, b, out;
    if (dc == NULL) {
        return ERROR;
    }
    a.left = dc->s.clip.x;
    a.top = dc->s.clip.y;
    a.right = dc->s.clip.x + dc->s.clip.w;
    a.bottom = dc->s.clip.y + dc->s.clip.h;
    b.left = left + dc->s.org_x;
    b.top = top + dc->s.org_y;
    b.right = right + dc->s.org_x;
    b.bottom = bottom + dc->s.org_y;
    if (!WBRectIntersect(&out, &a, &b)) {
        dc->s.clip.w = 0;
        dc->s.clip.h = 0;
        return NULLREGION;
    }
    dc->s.clip.x = (int)out.left;
    dc->s.clip.y = (int)out.top;
    dc->s.clip.w = (int)(out.right - out.left);
    dc->s.clip.h = (int)(out.bottom - out.top);
    return WBClipResult(&dc->s.clip);
}

int GetClipBox(HDC hdc, LPRECT rect) {
    /* Report the current clip rect in logical coordinates (device coords
     * minus the DC origin, mirroring how IntersectClipRect maps inputs). */
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || rect == NULL) {
        return ERROR;
    }
    rect->left = dc->s.clip.x - dc->s.org_x;
    rect->top = dc->s.clip.y - dc->s.org_y;
    rect->right = rect->left + dc->s.clip.w;
    rect->bottom = rect->top + dc->s.clip.h;
    return WBClipResult(&dc->s.clip);
}

int ExcludeClipRect(HDC hdc, int left, int top, int right, int bottom) {
    /* TODO: single-rect clip model cannot represent a hole; only handle the
     * cases where the excluded rect clips a full edge span, else no-op. */
    WBDC *dc = WBDCFromHandle(hdc);
    int cl, ct, cr, cb;
    if (dc == NULL) {
        return ERROR;
    }
    cl = dc->s.clip.x;
    ct = dc->s.clip.y;
    cr = cl + dc->s.clip.w;
    cb = ct + dc->s.clip.h;
    left += dc->s.org_x;
    top += dc->s.org_y;
    right += dc->s.org_x;
    bottom += dc->s.org_y;
    if (left <= cl && right >= cr) {
        if (top <= ct && bottom >= ct) {
            ct = bottom < cb ? bottom : cb;
        } else if (bottom >= cb && top <= cb) {
            cb = top > ct ? top : ct;
        }
    } else if (top <= ct && bottom >= cb) {
        if (left <= cl && right >= cl) {
            cl = right < cr ? right : cr;
        } else if (right >= cr && left <= cr) {
            cr = left > cl ? left : cl;
        }
    }
    dc->s.clip.x = cl;
    dc->s.clip.y = ct;
    dc->s.clip.w = cr - cl > 0 ? cr - cl : 0;
    dc->s.clip.h = cb - ct > 0 ? cb - ct : 0;
    return WBClipResult(&dc->s.clip);
}

/* ---- low-level pixel helpers ------------------------------------------- */

static inline Uint32 *WBPixelPtr(SDL_Surface *s, int x, int y) {
    return (Uint32 *)((Uint8 *)s->pixels + (size_t)y * (size_t)s->pitch) + x;
}

static inline int WBClipContains(const SDL_Rect *c, int x, int y) {
    return x >= c->x && x < c->x + c->w && y >= c->y && y < c->y + c->h;
}

/* Combine a source color with the destination via a ROP2 code. */
static inline Uint32 WBRop2(int rop2, Uint32 src, Uint32 dst) {
    switch (rop2) {
    case R2_COPYPEN:
        return src;
    case R2_NOT:
        return ~dst;
    case R2_XORPEN:
        return src ^ dst;
    case R2_NOTXORPEN:
        return ~(src ^ dst);
    case R2_BLACK:
        (void)src;
        return 0xFF000000u; /* opaque black in RGBA32 */
    case R2_WHITE:
        return 0xFFFFFFFFu;
    case R2_MASKPEN:
        return src & dst;
    case R2_MERGEPEN:
        return src | dst;
    case R2_NOP:
        return dst;
    default:
        return src;
    }
}

/* Plot one device-space pixel honoring clip + rop2. */
static void WBPlot(WBDC *dc, int x, int y, Uint32 color) {
    SDL_Surface *s = dc->target;
    Uint32 *p;
    if (!WBClipContains(&dc->s.clip, x, y) || x < 0 || y < 0 || x >= s->w ||
        y >= s->h) {
        return;
    }
    p = WBPixelPtr(s, x, y);
    *p = WBRop2(dc->s.rop2, color, *p);
}

/* Fill rect (device coords) with a fixed transform of dest/pattern/color.
 * op: 0=copy color, 1=invert dest, 2=xor color, 3=and color, 4=or color */
static void WBFillOp(WBDC *dc, int x0, int y0, int w, int h, Uint32 color,
                     int op, const WBGdiObj *pattern) {
    SDL_Surface *s = dc->target;
    int x1 = x0 + w, y1 = y0 + h, x, y;
    if (x0 < dc->s.clip.x) x0 = dc->s.clip.x;
    if (y0 < dc->s.clip.y) y0 = dc->s.clip.y;
    if (x1 > dc->s.clip.x + dc->s.clip.w) x1 = dc->s.clip.x + dc->s.clip.w;
    if (y1 > dc->s.clip.y + dc->s.clip.h) y1 = dc->s.clip.y + dc->s.clip.h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w;
    if (y1 > s->h) y1 = s->h;
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    if (getenv("WB_TRACE_FILL") != NULL && x1 > 1010 && y0 < 700 && y1 > 100 &&
        s == g_wb.screen) {
        fprintf(stderr, "[trace] FillOp hwnd=%s scr=%d,%d..%d,%d color=%08x\n",
                dc->hwnd != NULL && dc->hwnd->cls != NULL
                    ? dc->hwnd->cls->name
                    : "(none)",
                x0, y0, x1, y1, (unsigned)color);
    }
    if (op == 0 && pattern == NULL) {
        SDL_Rect r = {x0, y0, x1 - x0, y1 - y0};
        SDL_FillRect(s, &r, color);
        return;
    }
    for (y = y0; y < y1; ++y) {
        Uint32 *row = WBPixelPtr(s, 0, y);
        for (x = x0; x < x1; ++x) {
            Uint32 src = color;
            if (pattern != NULL && pattern->surface != NULL) {
                SDL_Surface *ps = pattern->surface;
                src = *WBPixelPtr(ps, x % ps->w, y % ps->h);
            }
            switch (op) {
            case 0:
                row[x] = src;
                break;
            case 1:
                row[x] = ~row[x] | 0; /* alpha inverted too; harmless */
                break;
            case 2:
                row[x] ^= src;
                break;
            case 3:
                row[x] &= src;
                break;
            case 4:
                row[x] |= src;
                break;
            }
        }
    }
}

/* ---- fills / rects ------------------------------------------------------ */

int FillRect(HDC hdc, const RECT *rect, HBRUSH brush) {
    WBDC *dc = WBDCFromHandle(hdc);
    WBGdiObj *b = WBObjFromHandle((HGDIOBJ)brush);
    int x, y, w, h;
    if (dc == NULL || rect == NULL || b == NULL || b->brush_null) {
        return 0;
    }
    x = (int)rect->left + dc->s.org_x;
    y = (int)rect->top + dc->s.org_y;
    w = (int)(rect->right - rect->left);
    h = (int)(rect->bottom - rect->top);
    WBFillOp(dc, x, y, w, h, WBMapColor(dc->target, b->color), 0,
             b->pattern != NULL ? b->pattern : NULL);
    g_wb.present_dirty = 1;
    return 1;
}

int FrameRect(HDC hdc, const RECT *rect, HBRUSH brush) {
    WBDC *dc = WBDCFromHandle(hdc);
    WBGdiObj *b = WBObjFromHandle((HGDIOBJ)brush);
    int x, y, w, h;
    Uint32 c;
    if (dc == NULL || rect == NULL || b == NULL) {
        return 0;
    }
    x = (int)rect->left + dc->s.org_x;
    y = (int)rect->top + dc->s.org_y;
    w = (int)(rect->right - rect->left);
    h = (int)(rect->bottom - rect->top);
    c = WBMapColor(dc->target, b->color);
    WBFillOp(dc, x, y, w, 1, c, 0, NULL);
    WBFillOp(dc, x, y + h - 1, w, 1, c, 0, NULL);
    WBFillOp(dc, x, y, 1, h, c, 0, NULL);
    WBFillOp(dc, x + w - 1, y, 1, h, c, 0, NULL);
    g_wb.present_dirty = 1;
    return 1;
}

BOOL InvertRect(HDC hdc, const RECT *rect) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || rect == NULL) {
        return FALSE;
    }
    WBFillOp(dc, (int)rect->left + dc->s.org_x, (int)rect->top + dc->s.org_y,
             (int)(rect->right - rect->left), (int)(rect->bottom - rect->top),
             0, 1, NULL);
    g_wb.present_dirty = 1;
    return TRUE;
}

BOOL Rectangle(HDC hdc, int left, int top, int right, int bottom) {
    WBDC *dc = WBDCFromHandle(hdc);
    RECT r;
    if (dc == NULL) {
        return FALSE;
    }
    /* Interior with current brush. */
    if (dc->s.brush != NULL && !dc->s.brush->brush_null) {
        r.left = left + 1;
        r.top = top + 1;
        r.right = right - 1;
        r.bottom = bottom - 1;
        WBFillOp(dc, (int)r.left + dc->s.org_x, (int)r.top + dc->s.org_y,
                 (int)(r.right - r.left), (int)(r.bottom - r.top),
                 WBMapColor(dc->target, dc->s.brush->color), 0,
                 dc->s.brush->pattern);
    }
    /* Border with current pen. */
    if (dc->s.pen != NULL && dc->s.pen->pen_style != PS_NULL) {
        Uint32 c = WBMapColor(dc->target, dc->s.pen->color);
        int ox = dc->s.org_x, oy = dc->s.org_y;
        WBFillOp(dc, left + ox, top + oy, right - left, 1, c, 0, NULL);
        WBFillOp(dc, left + ox, bottom - 1 + oy, right - left, 1, c, 0, NULL);
        WBFillOp(dc, left + ox, top + oy, 1, bottom - top, c, 0, NULL);
        WBFillOp(dc, right - 1 + ox, top + oy, 1, bottom - top, c, 0, NULL);
    }
    g_wb.present_dirty = 1;
    return TRUE;
}

/* ---- lines -------------------------------------------------------------- */

BOOL MoveToEx(HDC hdc, int x, int y, POINT *previous) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL) {
        return FALSE;
    }
    if (previous != NULL) {
        previous->x = dc->s.pos_x;
        previous->y = dc->s.pos_y;
    }
    dc->s.pos_x = x;
    dc->s.pos_y = y;
    return TRUE;
}

/* Win16 MoveTo returns the previous position packed in a DWORD. */
__attribute__((weak)) BOOL MoveTo(HDC hdc, int x, int y) {
    POINT prev = {0, 0};
    if (!MoveToEx(hdc, x, y, &prev)) {
        return 0;
    }
    return (DWORD)MAKELONG((WORD)prev.x, (WORD)prev.y);
}

BOOL LineTo(HDC hdc, int x, int y) {
    WBDC *dc = WBDCFromHandle(hdc);
    int x0, y0, x1, y1, dx, dy, sx, sy, err;
    Uint32 c;
    if (dc == NULL) {
        return FALSE;
    }
    x0 = dc->s.pos_x + dc->s.org_x;
    y0 = dc->s.pos_y + dc->s.org_y;
    x1 = x + dc->s.org_x;
    y1 = y + dc->s.org_y;
    dc->s.pos_x = x;
    dc->s.pos_y = y;
    if (dc->s.pen == NULL || dc->s.pen->pen_style == PS_NULL) {
        return TRUE;
    }
    c = WBMapColor(dc->target, dc->s.pen->color);
    dx = abs(x1 - x0);
    dy = -abs(y1 - y0);
    sx = x0 < x1 ? 1 : -1;
    sy = y0 < y1 ? 1 : -1;
    err = dx + dy;
    for (;;) {
        if (x0 == x1 && y0 == y1) {
            break; /* GDI excludes the final point */
        }
        WBPlot(dc, x0, y0, c);
        {
            int e2 = 2 * err;
            if (e2 >= dy) {
                err += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                err += dx;
                y0 += sy;
            }
        }
    }
    g_wb.present_dirty = 1;
    return TRUE;
}

COLORREF SetPixel(HDC hdc, int x, int y, COLORREF color) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL) {
        return (COLORREF)-1;
    }
    WBPlot(dc, x + dc->s.org_x, y + dc->s.org_y,
           WBMapColor(dc->target, color));
    g_wb.present_dirty = 1;
    return color;
}

/* ---- ellipse / polygon -------------------------------------------------- */

static void WBHSpan(WBDC *dc, int x0, int x1, int y, Uint32 c) {
    if (x1 < x0) {
        int t = x0;
        x0 = x1;
        x1 = t;
    }
    WBFillOp(dc, x0, y, x1 - x0 + 1, 1, c, 0, NULL);
}

BOOL Ellipse(HDC hdc, int left, int top, int right, int bottom) {
    WBDC *dc = WBDCFromHandle(hdc);
    int a, b, y;
    int cx2, cy2; /* doubled center to handle odd sizes */
    if (dc == NULL || right <= left || bottom <= top) {
        return FALSE;
    }
    a = (right - left) / 2;
    b = (bottom - top) / 2;
    if (a == 0 || b == 0) {
        return TRUE;
    }
    cx2 = left + right;
    cy2 = top + bottom;
    for (y = -b; y <= b; ++y) {
        double t = 1.0 - (double)y * y / ((double)b * b);
        int half = t > 0 ? (int)(a * __builtin_sqrt(t)) : 0;
        int py = (cy2 / 2) + y + dc->s.org_y;
        int xl = (cx2 / 2) - half + dc->s.org_x;
        int xr = (cx2 / 2) + half + dc->s.org_x;
        if (dc->s.brush != NULL && !dc->s.brush->brush_null) {
            WBHSpan(dc, xl, xr, py, WBMapColor(dc->target, dc->s.brush->color));
        }
        if (dc->s.pen != NULL && dc->s.pen->pen_style != PS_NULL) {
            Uint32 pc = WBMapColor(dc->target, dc->s.pen->color);
            WBPlot(dc, xl, py, pc);
            WBPlot(dc, xr, py, pc);
        }
    }
    g_wb.present_dirty = 1;
    return TRUE;
}

BOOL Polygon(HDC hdc, const POINT *points, int count) {
    WBDC *dc = WBDCFromHandle(hdc);
    int i, y, ymin = INT_MAX, ymax = INT_MIN;
    if (dc == NULL || points == NULL || count < 2) {
        return FALSE;
    }
    for (i = 0; i < count; ++i) {
        if (points[i].y < ymin) ymin = (int)points[i].y;
        if (points[i].y > ymax) ymax = (int)points[i].y;
    }
    /* Scanline fill with current brush. */
    if (dc->s.brush != NULL && !dc->s.brush->brush_null && count >= 3) {
        Uint32 bc = WBMapColor(dc->target, dc->s.brush->color);
        for (y = ymin; y < ymax; ++y) {
            int xs[64], n = 0, j;
            for (i = 0; i < count; ++i) {
                const POINT *p0 = &points[i];
                const POINT *p1 = &points[(i + 1) % count];
                if ((p0->y <= y && p1->y > y) || (p1->y <= y && p0->y > y)) {
                    if (n < 64) {
                        xs[n++] = (int)(p0->x + (double)(y - p0->y) *
                                                     (p1->x - p0->x) /
                                                     (double)(p1->y - p0->y));
                    }
                }
            }
            /* insertion sort */
            for (i = 1; i < n; ++i) {
                int v = xs[i];
                for (j = i - 1; j >= 0 && xs[j] > v; --j) {
                    xs[j + 1] = xs[j];
                }
                xs[j + 1] = v;
            }
            for (i = 0; i + 1 < n; i += 2) {
                WBHSpan(dc, xs[i] + dc->s.org_x, xs[i + 1] + dc->s.org_x - 1,
                        y + dc->s.org_y, bc);
            }
        }
    }
    /* Outline with current pen. */
    if (dc->s.pen != NULL && dc->s.pen->pen_style != PS_NULL) {
        MoveToEx(hdc, (int)points[count - 1].x, (int)points[count - 1].y,
                 NULL);
        for (i = 0; i < count; ++i) {
            LineTo(hdc, (int)points[i].x, (int)points[i].y);
        }
    }
    g_wb.present_dirty = 1;
    return TRUE;
}

/* ---- blits -------------------------------------------------------------- */

BOOL PatBlt(HDC hdc, int x, int y, int w, int h, DWORD rop) {
    WBDC *dc = WBDCFromHandle(hdc);
    WBGdiObj *b;
    if (dc == NULL) {
        return FALSE;
    }
    b = dc->s.brush;
    x += dc->s.org_x;
    y += dc->s.org_y;
    if (w < 0) {
        x += w;
        w = -w;
    }
    if (h < 0) {
        y += h;
        h = -h;
    }
    switch (rop) {
    case BLACKNESS:
        WBFillOp(dc, x, y, w, h, SDL_MapRGB(dc->target->format, 0, 0, 0), 0,
                 NULL);
        break;
    case WHITENESS:
        WBFillOp(dc, x, y, w, h,
                 SDL_MapRGB(dc->target->format, 255, 255, 255), 0, NULL);
        break;
    case DSTINVERT:
        WBFillOp(dc, x, y, w, h, 0, 1, NULL);
        break;
    case PATINVERT:
        WBFillOp(dc, x, y, w, h,
                 b != NULL ? WBMapColor(dc->target, b->color) : 0, 2,
                 b != NULL ? b->pattern : NULL);
        break;
    case 0x00FA0089: /* ROP_DPo (P|D) — Word's "lit button" dither fill */
        if (b != NULL && !b->brush_null) {
            WBFillOp(dc, x, y, w, h, WBMapColor(dc->target, b->color), 4,
                     b->pattern);
        }
        break;
    case PATCOPY:
    default:
        if (b != NULL && !b->brush_null) {
            WBFillOp(dc, x, y, w, h, WBMapColor(dc->target, b->color), 0,
                     b->pattern);
        }
        break;
    }
    g_wb.present_dirty = 1;
    return TRUE;
}

static void WBBlitRop(WBDC *dst, int dx, int dy, int w, int h, WBDC *src,
                      int sx, int sy, int sw, int sh, DWORD rop) {
    SDL_Surface *d = dst->target;
    SDL_Surface *s = src != NULL ? src->target : NULL;
    int x, y;
    if (s == NULL) {
        return;
    }
    for (y = 0; y < h; ++y) {
        int ty = dy + y;
        int syy = sy + (sh == h ? y : (int)((long long)y * sh / (h > 0 ? h : 1)));
        if (!WBClipContains(&dst->s.clip, dst->s.clip.x, ty) &&
            (ty < dst->s.clip.y || ty >= dst->s.clip.y + dst->s.clip.h)) {
            continue;
        }
        if (ty < 0 || ty >= d->h || syy < 0 || syy >= s->h) {
            continue;
        }
        for (x = 0; x < w; ++x) {
            int tx = dx + x;
            int sxx = sx + (sw == w ? x : (int)((long long)x * sw / (w > 0 ? w : 1)));
            Uint32 sp, *dp;
            if (tx < 0 || tx >= d->w || sxx < 0 || sxx >= s->w ||
                !WBClipContains(&dst->s.clip, tx, ty)) {
                continue;
            }
            sp = *WBPixelPtr(s, sxx, syy);
            dp = WBPixelPtr(d, tx, ty);
            switch (rop) {
            case SRCCOPY:
                *dp = sp;
                break;
            case SRCAND:
                *dp &= sp;
                break;
            case SRCPAINT:
                *dp |= sp;
                break;
            case SRCINVERT:
                *dp ^= sp;
                break;
            case NOTSRCCOPY:
                *dp = ~sp;
                break;
            case SRCERASE:
                *dp = sp & ~*dp;
                break;
            case MERGEPAINT:
                *dp |= ~sp;
                break;
            default:
                *dp = sp;
                break;
            }
        }
    }
}

BOOL BitBlt(HDC dest, int dx, int dy, int w, int h, HDC src, int sx, int sy,
            DWORD rop) {
    WBDC *dd = WBDCFromHandle(dest);
    WBDC *sd = WBDCFromHandle(src);
    if (dd == NULL) {
        return FALSE;
    }
    if (rop == BLACKNESS || rop == WHITENESS || rop == DSTINVERT ||
        rop == PATCOPY || rop == PATINVERT) {
        return PatBlt(dest, dx, dy, w, h, rop);
    }
    if (sd == NULL) {
        return FALSE;
    }
    WBBlitRop(dd, dx + dd->s.org_x, dy + dd->s.org_y, w, h, sd,
              sx + sd->s.org_x, sy + sd->s.org_y, w, h, rop);
    g_wb.present_dirty = 1;
    return TRUE;
}

BOOL StretchBlt(HDC dest, int dx, int dy, int dw, int dh, HDC src, int sx,
                int sy, int sw, int sh, DWORD rop) {
    WBDC *dd = WBDCFromHandle(dest);
    WBDC *sd = WBDCFromHandle(src);
    if (dd == NULL || sd == NULL) {
        return FALSE;
    }
    WBBlitRop(dd, dx + dd->s.org_x, dy + dd->s.org_y, dw, dh, sd,
              sx + sd->s.org_x, sy + sd->s.org_y, sw, sh, rop);
    g_wb.present_dirty = 1;
    return TRUE;
}

/* ---- misc --------------------------------------------------------------- */

int MulDiv(int number, int numerator, int denominator) {
    long long v;
    if (denominator == 0) {
        return -1;
    }
    v = (long long)number * numerator;
    if (v >= 0) {
        v += denominator / 2;
    } else {
        v -= denominator / 2;
    }
    return (int)(v / denominator);
}
