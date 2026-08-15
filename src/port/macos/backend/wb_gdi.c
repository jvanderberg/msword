/*
 * GDI core for the SDL2 backend: objects, DCs, blits, lines, fills.
 * All drawing is software rendering into 32-bit RGBA surfaces.
 */

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "wb_internal.h"
#include "wb_word95_toolbar.h"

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
    WBGdiObj *source = WBObjFromHandle((HGDIOBJ)bitmap);
    WBGdiObj *o = WBNewObj(WB_OBJ_BRUSH);
    WBGdiObj *pattern;
    if (source == NULL || source->type != WB_OBJ_BITMAP ||
        source->surface == NULL) {
        o->magic = 0;
        WBLowFree(o);
        return NULL;
    }
    /* CreatePatternBrush takes a snapshot of the bitmap. Win16/Win32 callers
     * may delete the HBITMAP immediately after creating the brush (Word does
     * this for its lit-button dither), so retaining the source object would
     * leave the brush with a dangling pointer. */
    pattern = WBNewObj(WB_OBJ_BITMAP);
    pattern->surface = SDL_ConvertSurface(source->surface,
                                          source->surface->format, 0);
    if (pattern->surface == NULL) {
        pattern->magic = 0;
        WBLowFree(pattern);
        o->magic = 0;
        WBLowFree(o);
        return NULL;
    }
    SDL_SetSurfaceBlendMode(pattern->surface, SDL_BLENDMODE_NONE);
    o->pattern = pattern;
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
static void WBPlot(WBDC *dc, int x, int y, Uint32 color);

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

static HICON WBCreateBuiltinIcon(int width, int height, int shared) {
    WBGdiObj *icon;
    SDL_Surface *surface;
    Uint32 transparent, white, black, gray;
    int left, top, right, bottom, fold, x, y;
    WBEnsureInit();
    if (width <= 0) width = GetSystemMetrics(SM_CXICON);
    if (height <= 0) height = GetSystemMetrics(SM_CYICON);
    icon = WBNewObj(WB_OBJ_ICON);
    icon->stock = shared;
    icon->surface = WBNewSurface(width, height);
    surface = icon->surface;
    if (surface == NULL) {
        icon->magic = 0;
        WBLowFree(icon);
        return NULL;
    }
    transparent = SDL_MapRGBA(surface->format, 0, 0, 0, 0);
    white = SDL_MapRGBA(surface->format, 255, 255, 255, 255);
    black = SDL_MapRGBA(surface->format, 0, 0, 0, 255);
    gray = SDL_MapRGBA(surface->format, 128, 128, 128, 255);
    SDL_FillRect(surface, NULL, transparent);
    left = width / 5;
    top = height / 8;
    right = width - width / 5 - 1;
    bottom = height - height / 8 - 1;
    fold = (width < height ? width : height) / 4;
    if (fold < 2) fold = 2;
    /* Recognizable classic document: white page, black outline, folded
     * upper-right corner, and two gray text rules. */
    for (y = top; y <= bottom; ++y) {
        for (x = left; x <= right; ++x) {
            if (y < top + fold && x > right - fold &&
                x - (right - fold) > y - top) {
                continue;
            }
            WBSetPx(surface, x, y, white);
        }
    }
    for (x = left; x <= right - fold; ++x) WBSetPx(surface, x, top, black);
    for (y = top; y <= bottom; ++y) WBSetPx(surface, left, y, black);
    for (x = left; x <= right; ++x) WBSetPx(surface, x, bottom, black);
    for (y = top + fold; y <= bottom; ++y) WBSetPx(surface, right, y, black);
    for (x = 0; x <= fold; ++x) {
        WBSetPx(surface, right - fold + x, top + x, black);
    }
    for (x = left + 3; x <= right - 3; ++x) {
        WBSetPx(surface, x, top + height / 2, gray);
        WBSetPx(surface, x, top + height / 2 + 3, gray);
    }
    return (HICON)WBHandleEncode(icon);
}

static HICON WBLoadIconImage(int cx, int cy, UINT flags) {
    static HICON shared_icon;
    if (flags & LR_SHARED) {
        if (shared_icon == NULL) {
            shared_icon = WBCreateBuiltinIcon(cx, cy, 1);
        }
        return shared_icon;
    }
    return WBCreateBuiltinIcon(cx, cy, 0);
}

static DWORD WBReadU32(const unsigned char *bytes) {
    return (DWORD)bytes[0] | ((DWORD)bytes[1] << 8) |
           ((DWORD)bytes[2] << 16) | ((DWORD)bytes[3] << 24);
}

static HBITMAP WBLoadEmbeddedBitmap(unsigned id, int cx, int cy) {
    const unsigned char *file;
    size_t size;
    DWORD file_size, bits_offset, header_size, width, height, bits_size;
    WORD planes, bpp;
    if (id != 201 || (cx != 0 && cx != 340) || (cy != 0 && cy != 20)) {
        return NULL;
    }
    file = wb_word95_toolbar_bmp;
    size = (size_t)wb_word95_toolbar_bmp_size;
    if (size < 54 || file[0] != 'B' || file[1] != 'M') return NULL;
    file_size = WBReadU32(file + 2);
    bits_offset = WBReadU32(file + 10);
    header_size = WBReadU32(file + 14);
    width = WBReadU32(file + 18);
    height = WBReadU32(file + 22);
    planes = (WORD)(file[26] | ((WORD)file[27] << 8));
    bpp = (WORD)(file[28] | ((WORD)file[29] << 8));
    if (file_size != size || header_size != sizeof(BITMAPINFOHEADER) ||
        width != 340 || height != 20 || planes != 1 || bpp != 24 ||
        WBReadU32(file + 30) != BI_RGB || bits_offset < 54 ||
        bits_offset > size) {
        return NULL;
    }
    bits_size = (((width * bpp + 31) / 32) * 4) * height;
    if (bits_size > size - bits_offset) return NULL;
    return CreateDIBitmap(NULL, file + 14, CBM_INIT, file + bits_offset,
                          file + 14, DIB_RGB_COLORS);
}

HICON LoadIconA(HINSTANCE instance, LPCSTR name) {
    (void)instance;
    (void)name;
    return WBLoadIconImage(0, 0, LR_SHARED);
}

HICON LoadIcon(HINSTANCE instance, LPCSTR name) {
    return LoadIconA(instance, name);
}

HANDLE LoadImageA(HINSTANCE instance, LPCSTR name, UINT type, int cx, int cy,
                  UINT flags) {
    unsigned id = 0;
    (void)instance;
    if (type == IMAGE_ICON) {
        return (HANDLE)WBLoadIconImage(cx, cy, flags);
    }
    if (((uintptr_t)name >> 16) == 0) id = (unsigned)(uintptr_t)name;
    if (type == IMAGE_BITMAP) {
        return (HANDLE)WBLoadEmbeddedBitmap(id, cx, cy);
    }
    return NULL;
}

HANDLE LoadImage(HINSTANCE instance, LPCSTR name, UINT type, int cx, int cy,
                 UINT flags) {
    return LoadImageA(instance, name, type, cx, cy, flags);
}

HANDLE LoadImageW(HINSTANCE instance, LPCWSTR name, UINT type, int cx, int cy,
                  UINT flags) {
    if (((uintptr_t)name >> 16) == 0) {
        return LoadImageA(instance, (LPCSTR)(uintptr_t)name,
                          type, cx, cy, flags);
    }
    return NULL;
}

BOOL DestroyIcon(HICON handle) {
    WBGdiObj *icon = WBObjFromHandle((HGDIOBJ)handle);
    if (icon == NULL || icon->type != WB_OBJ_ICON) {
        return FALSE;
    }
    return DeleteObject((HGDIOBJ)handle);
}

BOOL DrawIconEx(HDC hdc, int x, int y, HICON handle, int cx, int cy,
                UINT step, HBRUSH flicker_free, UINT flags) {
    WBDC *dc = WBDCFromHandle(hdc);
    WBGdiObj *icon = WBObjFromHandle((HGDIOBJ)handle);
    SDL_Surface *source;
    int dx, dy;
    (void)step;
    (void)flicker_free;
    if (dc == NULL || icon == NULL || icon->type != WB_OBJ_ICON ||
        icon->surface == NULL || (flags & (DI_IMAGE | DI_MASK)) == 0) {
        return FALSE;
    }
    source = icon->surface;
    if (cx <= 0) cx = source->w;
    if (cy <= 0) cy = source->h;
    for (dy = 0; dy < cy; ++dy) {
        int sy = dy * source->h / cy;
        for (dx = 0; dx < cx; ++dx) {
            int sx = dx * source->w / cx;
            Uint32 pixel = *((Uint32 *)((Uint8 *)source->pixels +
                                        (size_t)sy * source->pitch) + sx);
            Uint8 red, green, blue, alpha;
            SDL_GetRGBA(pixel, source->format, &red, &green, &blue, &alpha);
            if (alpha == 0) {
                continue;
            }
            if ((flags & DI_IMAGE) == 0) {
                red = green = blue = 0; /* mask-only request */
            }
            WBPlot(dc, x + dx + dc->s.org_x, y + dy + dc->s.org_y,
                   SDL_MapRGB(dc->target->format, red, green, blue));
        }
    }
    g_wb.present_dirty = 1;
    return TRUE;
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
    if (WBGdiObjectIsSelected(o)) {
        return FALSE;
    }
    if (o->type == WB_OBJ_BRUSH && o->pattern != NULL) {
        if (o->pattern->surface != NULL) {
            SDL_FreeSurface(o->pattern->surface);
        }
        o->pattern->magic = 0;
        WBLowFree(o->pattern);
        o->pattern = NULL;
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

HDC CreateDC(LPCSTR driver, LPCSTR device, LPCSTR port, const void *init) {
    HDC hdc;
    WBDC *dc;
    HBITMAP page;
    int width, height;
    (void)driver; (void)device; (void)port; (void)init;
    hdc = CreateCompatibleDC(NULL);
    dc = WBDCFromHandle(hdc);
    if (dc == NULL) return NULL;
    WBMacPrintPaperPixels(&width, &height);
    page = CreateCompatibleBitmap(hdc, width, height);
    if (page == NULL || SelectObject(hdc, (HGDIOBJ)page) == NULL) {
        DeleteDC(hdc);
        return NULL;
    }
    dc->is_printer = 1;
    dc->print_band_active = 0;
    return hdc;
}

HDC CreateIC(LPCSTR driver, LPCSTR device, LPCSTR port, const void *init) {
    return CreateDC(driver, device, port, init);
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
    case WB_OBJ_ICON:
        return NULL; /* icons are drawn with DrawIconEx, never selected */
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

int SetMapMode(HDC hdc, int mode) {
    WBDC *dc = WBDCFromHandle(hdc);
    int previous;
    if (dc == NULL) return 0;
    previous = dc->s.map_mode;
    dc->s.map_mode = mode;
    return previous;
}

BOOL SetViewportExtEx(HDC hdc, int x, int y, SIZE *previous) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || x == 0 || y == 0) return FALSE;
    if (previous != NULL) { previous->cx = dc->s.viewport_ext_x; previous->cy = dc->s.viewport_ext_y; }
    dc->s.viewport_ext_x = x; dc->s.viewport_ext_y = y;
    return TRUE;
}
BOOL GetViewportExtEx(HDC hdc, SIZE *out) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || out == NULL) return FALSE;
    out->cx = dc->s.viewport_ext_x; out->cy = dc->s.viewport_ext_y; return TRUE;
}
BOOL SetViewportOrgEx(HDC hdc, int x, int y, POINT *previous) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL) return FALSE;
    if (previous != NULL) { previous->x = dc->s.viewport_org_x; previous->y = dc->s.viewport_org_y; }
    dc->s.viewport_org_x = x; dc->s.viewport_org_y = y; return TRUE;
}
BOOL GetViewportOrgEx(HDC hdc, POINT *out) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || out == NULL) return FALSE;
    out->x = dc->s.viewport_org_x; out->y = dc->s.viewport_org_y; return TRUE;
}
BOOL SetWindowExtEx(HDC hdc, int x, int y, SIZE *previous) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || x == 0 || y == 0) return FALSE;
    if (previous != NULL) { previous->cx = dc->s.window_ext_x; previous->cy = dc->s.window_ext_y; }
    dc->s.window_ext_x = x; dc->s.window_ext_y = y; return TRUE;
}
BOOL SetWindowOrgEx(HDC hdc, int x, int y, POINT *previous) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL) return FALSE;
    if (previous != NULL) { previous->x = dc->s.window_org_x; previous->y = dc->s.window_org_y; }
    dc->s.window_org_x = x; dc->s.window_org_y = y; return TRUE;
}

int GetDeviceCaps(HDC hdc, int index) {
    WBDC *dc = WBDCFromHandle(hdc);
    WBEnsureInit();
    switch (index) {
    case LOGPIXELSX:
    case LOGPIXELSY:
        return 96;
    case HORZRES:
        return dc != NULL && dc->is_printer ? dc->target->w : g_wb.screen_w;
    case VERTRES:
        return dc != NULL && dc->is_printer ? dc->target->h : g_wb.screen_h;
    case HORZSIZE: /* mm */
        return (dc != NULL && dc->is_printer ? dc->target->w : g_wb.screen_w)
               * 254 / 960;
    case VERTSIZE:
        return (dc != NULL && dc->is_printer ? dc->target->h : g_wb.screen_h)
               * 254 / 960;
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
        return dc != NULL && dc->is_printer ? 2 : 1; /* raster printer/display */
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
    b.left = WBLogicalX(dc, left);
    b.top = WBLogicalY(dc, top);
    b.right = WBLogicalX(dc, right);
    b.bottom = WBLogicalY(dc, bottom);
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
    /* MM_TEXT is the common path. Preview only intersects clips and does not
     * depend on inverse-mapped GetClipBox coordinates. */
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
    left = WBLogicalX(dc, left);
    top = WBLogicalY(dc, top);
    right = WBLogicalX(dc, right);
    bottom = WBLogicalY(dc, bottom);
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
    int scale = WBRenderScale(dc);
    int px, py;
    if (!WBClipContains(&dc->s.clip, x, y) || x < 0 || y < 0 ||
        x >= s->w / scale || y >= s->h / scale) {
        return;
    }
    for (py = y * scale; py < (y + 1) * scale; ++py) {
        for (px = x * scale; px < (x + 1) * scale; ++px) {
            Uint32 *p = WBPixelPtr(s, px, py);
            *p = WBRop2(dc->s.rop2, color, *p);
        }
    }
}

/* Fill rect (device coords) with a fixed transform of dest/pattern/color.
 * op: 0=copy color, 1=invert dest, 2=xor color, 3=and color, 4=or color */
static void WBFillOp(WBDC *dc, int x0, int y0, int w, int h, Uint32 color,
                     int op, const WBGdiObj *pattern) {
    SDL_Surface *s = dc->target;
    int scale = WBRenderScale(dc);
    int x1 = x0 + w, y1 = y0 + h, x, y;
    if (x0 < dc->s.clip.x) x0 = dc->s.clip.x;
    if (y0 < dc->s.clip.y) y0 = dc->s.clip.y;
    if (x1 > dc->s.clip.x + dc->s.clip.w) x1 = dc->s.clip.x + dc->s.clip.w;
    if (y1 > dc->s.clip.y + dc->s.clip.h) y1 = dc->s.clip.y + dc->s.clip.h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w / scale) x1 = s->w / scale;
    if (y1 > s->h / scale) y1 = s->h / scale;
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
        SDL_Rect r = {x0 * scale, y0 * scale,
                      (x1 - x0) * scale, (y1 - y0) * scale};
        SDL_FillRect(s, &r, color);
        return;
    }
    for (y = y0; y < y1; ++y) {
        for (x = x0; x < x1; ++x) {
            Uint32 src = color;
            int px, py;
            if (pattern != NULL && pattern->surface != NULL) {
                SDL_Surface *ps = pattern->surface;
                src = *WBPixelPtr(ps, x % ps->w, y % ps->h);
            }
            for (py = y * scale; py < (y + 1) * scale; ++py) {
                Uint32 *row = WBPixelPtr(s, 0, py);
                for (px = x * scale; px < (x + 1) * scale; ++px) {
                    Uint32 old = row[px], out = old;
                    switch (op) {
                    case 0: row[px] = src; break;
                    case 1: out = ~old; break;
                    case 2: out = old ^ src; break;
                    case 3: out = old & src; break;
                    case 4: out = old | src; break;
                    }
                    /* ROPs operate on display color, not alpha. */
                    if (op != 0) {
                        row[px] = (out & ~s->format->Amask) |
                                  (old & s->format->Amask);
                    }
                }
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
    x = WBLogicalX(dc, (int)rect->left);
    y = WBLogicalY(dc, (int)rect->top);
    w = WBLogicalX(dc, (int)rect->right) - x;
    h = WBLogicalY(dc, (int)rect->bottom) - y;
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
    x = WBLogicalX(dc, (int)rect->left);
    y = WBLogicalY(dc, (int)rect->top);
    w = WBLogicalX(dc, (int)rect->right) - x;
    h = WBLogicalY(dc, (int)rect->bottom) - y;
    c = WBMapColor(dc->target, b->color);
    WBFillOp(dc, x, y, w, 1, c, 0, NULL);
    WBFillOp(dc, x, y + h - 1, w, 1, c, 0, NULL);
    WBFillOp(dc, x, y, 1, h, c, 0, NULL);
    WBFillOp(dc, x + w - 1, y, 1, h, c, 0, NULL);
    g_wb.present_dirty = 1;
    return 1;
}

static void WBDrawEdgeLayer(WBDC *dc, const RECT *rect, UINT flags,
                            int inset, COLORREF top_left,
                            COLORREF bottom_right) {
    int left = (int)rect->left + inset + dc->s.org_x;
    int top = (int)rect->top + inset + dc->s.org_y;
    int right = (int)rect->right - inset + dc->s.org_x;
    int bottom = (int)rect->bottom - inset + dc->s.org_y;
    Uint32 tl = WBMapColor(dc->target, top_left);
    Uint32 br = WBMapColor(dc->target, bottom_right);
    if (right <= left || bottom <= top) {
        return;
    }
    if (flags & BF_TOP)
        WBFillOp(dc, left, top, right - left, 1, tl, 0, NULL);
    if (flags & BF_LEFT)
        WBFillOp(dc, left, top, 1, bottom - top, tl, 0, NULL);
    if (flags & BF_BOTTOM)
        WBFillOp(dc, left, bottom - 1, right - left, 1, br, 0, NULL);
    if (flags & BF_RIGHT)
        WBFillOp(dc, right - 1, top, 1, bottom - top, br, 0, NULL);
}

/* Classic USER 3-D borders used by Word's ruler and Win95 chrome.  DrawEdge
 * is deliberately independent of the DC's selected pen/brush. */
BOOL DrawEdge(HDC hdc, RECT *rect, UINT edge, UINT flags) {
    WBDC *dc = WBDCFromHandle(hdc);
    int inset = 0;
    if (dc == NULL || rect == NULL || rect->right <= rect->left ||
        rect->bottom <= rect->top) {
        return FALSE;
    }
    if (edge & (BDR_RAISEDOUTER | BDR_SUNKENOUTER)) {
        int raised = (edge & BDR_RAISEDOUTER) != 0;
        WBDrawEdgeLayer(dc, rect, flags, inset++,
                        GetSysColor(raised ? COLOR_BTNHIGHLIGHT
                                           : COLOR_WINDOWFRAME),
                        GetSysColor(raised ? COLOR_WINDOWFRAME
                                           : COLOR_BTNHIGHLIGHT));
    }
    if (edge & (BDR_RAISEDINNER | BDR_SUNKENINNER)) {
        int raised = (edge & BDR_RAISEDINNER) != 0;
        WBDrawEdgeLayer(dc, rect, flags, inset,
                        GetSysColor(raised ? COLOR_BTNHIGHLIGHT
                                           : COLOR_BTNSHADOW),
                        GetSysColor(raised ? COLOR_BTNSHADOW
                                           : COLOR_BTNHIGHLIGHT));
    }
    g_wb.present_dirty = 1;
    return TRUE;
}

BOOL InvertRect(HDC hdc, const RECT *rect) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || rect == NULL) {
        return FALSE;
    }
    WBFillOp(dc, WBLogicalX(dc, (int)rect->left), WBLogicalY(dc, (int)rect->top),
             WBLogicalDX(dc, (int)(rect->right - rect->left)),
             WBLogicalDY(dc, (int)(rect->bottom - rect->top)),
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
        WBFillOp(dc, WBLogicalX(dc, (int)r.left), WBLogicalY(dc, (int)r.top),
                 WBLogicalDX(dc, (int)(r.right - r.left)),
                 WBLogicalDY(dc, (int)(r.bottom - r.top)),
                 WBMapColor(dc->target, dc->s.brush->color), 0,
                 dc->s.brush->pattern);
    }
    /* Border with current pen. */
    if (dc->s.pen != NULL && dc->s.pen->pen_style != PS_NULL) {
        Uint32 c = WBMapColor(dc->target, dc->s.pen->color);
        int dl = WBLogicalX(dc, left), dt = WBLogicalY(dc, top);
        int dr = WBLogicalX(dc, right), db = WBLogicalY(dc, bottom);
        WBFillOp(dc, dl, dt, dr - dl, 1, c, 0, NULL);
        WBFillOp(dc, dl, db - 1, dr - dl, 1, c, 0, NULL);
        WBFillOp(dc, dl, dt, 1, db - dt, c, 0, NULL);
        WBFillOp(dc, dr - 1, dt, 1, db - dt, c, 0, NULL);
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
    x0 = WBLogicalX(dc, dc->s.pos_x);
    y0 = WBLogicalY(dc, dc->s.pos_y);
    x1 = WBLogicalX(dc, x);
    y1 = WBLogicalY(dc, y);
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
    WBPlot(dc, WBLogicalX(dc, x), WBLogicalY(dc, y),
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
                WBHSpan(dc, WBLogicalX(dc, xs[i]),
                        WBLogicalX(dc, xs[i + 1]) - 1,
                        WBLogicalY(dc, y), bc);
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
    x = WBLogicalX(dc, x);
    y = WBLogicalY(dc, y);
    w = WBLogicalDX(dc, w);
    h = WBLogicalDY(dc, h);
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
    const WBGdiObj *brush = dst->s.brush;
    int ds = WBRenderScale(dst);
    int ss = WBRenderScale(src);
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
        if (ty < 0 || ty >= d->h / ds || syy < 0 || syy >= s->h / ss) {
            continue;
        }
        for (x = 0; x < w; ++x) {
            int tx = dx + x;
            int sxx = sx + (sw == w ? x : (int)((long long)x * sw / (w > 0 ? w : 1)));
            Uint32 pp;
            int px, py;
            if (tx < 0 || tx >= d->w / ds || sxx < 0 || sxx >= s->w / ss ||
                !WBClipContains(&dst->s.clip, tx, ty)) {
                continue;
            }
            pp = brush != NULL ? WBMapColor(d, brush->color) : 0;
            if (brush != NULL && brush->pattern != NULL &&
                brush->pattern->surface != NULL) {
                SDL_Surface *ps = brush->pattern->surface;
                int px = tx % ps->w;
                int py = ty % ps->h;
                if (px < 0) px += ps->w;
                if (py < 0) py += ps->h;
                pp = *WBPixelPtr(ps, px, py);
            }
            for (py = ty * ds; py < (ty + 1) * ds; ++py) {
                for (px = tx * ds; px < (tx + 1) * ds; ++px) {
                    Uint32 *dp = WBPixelPtr(d, px, py);
                    Uint32 sp = *WBPixelPtr(
                        s, sxx * ss + (px - tx * ds) * ss / ds,
                        syy * ss + (py - ty * ds) * ss / ds);
                    Uint32 old_dp = *dp, out;
                    switch (rop) {
                    case SRCCOPY: *dp = sp; break;
                    case SRCAND: *dp &= sp; break;
                    case SRCPAINT: *dp |= sp; break;
                    case SRCINVERT: *dp ^= sp; break;
                    case NOTSRCCOPY: *dp = ~sp; break;
                    case SRCERASE: *dp = sp & ~*dp; break;
                    case MERGEPAINT: *dp |= ~sp; break;
                    case 0x00960169:
                        out = old_dp ^ pp ^ sp;
                        *dp = (out & ~d->format->Amask) |
                              (old_dp & d->format->Amask);
                        break;
                    case 0x00690145:
                        out = ~(pp ^ old_dp ^ sp);
                        *dp = (out & ~d->format->Amask) |
                              (old_dp & d->format->Amask);
                        break;
                    default: *dp = sp; break;
                    }
                }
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
    WBBlitRop(dd, WBLogicalX(dd, dx), WBLogicalY(dd, dy),
              WBLogicalDX(dd, w), WBLogicalDY(dd, h), sd,
              WBLogicalX(sd, sx), WBLogicalY(sd, sy),
              WBLogicalDX(sd, w), WBLogicalDY(sd, h), rop);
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
    WBBlitRop(dd, WBLogicalX(dd, dx), WBLogicalY(dd, dy),
              WBLogicalDX(dd, dw), WBLogicalDY(dd, dh), sd,
              WBLogicalX(sd, sx), WBLogicalY(sd, sy),
              WBLogicalDX(sd, sw), WBLogicalDY(sd, sh), rop);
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
