/*
 * Text rendering via SDL2_ttf. LOGFONT face names map onto a small set of
 * system font files; fonts are cached by (size, bold, italic).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wb_internal.h"

#define WBH(p) ((HWND)WBHandleEncode((void *)(p)))

#define WB_FONT_CACHE_MAX 32

typedef struct WBFontCacheEntry {
    int size, bold, italic, fixed;
    TTF_Font *font;
} WBFontCacheEntry;

static WBFontCacheEntry g_font_cache[WB_FONT_CACHE_MAX];
static int g_font_cache_count;
static int g_ttf_ready;

static const char *WBFontPath(int fixed, int bold, int italic) {
    static const char *arial_candidates[] = {
        "/System/Library/Fonts/Supplemental/Arial.ttf",
        "/Library/Fonts/Arial.ttf",
        "/System/Library/Fonts/Helvetica.ttc",
    };
    static const char *mono_candidates[] = {
        "/System/Library/Fonts/Supplemental/Courier New.ttf",
        "/System/Library/Fonts/Monaco.ttf",
        "/System/Library/Fonts/Menlo.ttc",
    };
    const char **cand = fixed ? mono_candidates : arial_candidates;
    size_t i, n = 3;
    (void)bold;
    (void)italic;
    for (i = 0; i < n; ++i) {
        FILE *f = fopen(cand[i], "rb");
        if (f != NULL) {
            fclose(f);
            return cand[i];
        }
    }
    return "/System/Library/Fonts/Helvetica.ttc";
}

static TTF_Font *WBOpenFont(int size, int bold, int italic, int fixed) {
    TTF_Font *f;
    int i;
    if (!g_ttf_ready) {
        if (TTF_Init() != 0) {
            fprintf(stderr, "wb: TTF_Init failed: %s\n", TTF_GetError());
            return NULL;
        }
        g_ttf_ready = 1;
    }
    if (size <= 0) {
        size = 12;
    }
    for (i = 0; i < g_font_cache_count; ++i) {
        WBFontCacheEntry *e = &g_font_cache[i];
        if (e->size == size && e->bold == bold && e->italic == italic &&
            e->fixed == fixed) {
            return e->font;
        }
    }
    f = TTF_OpenFont(WBFontPath(fixed, bold, italic), size);
    if (f == NULL) {
        f = TTF_OpenFont("/System/Library/Fonts/Helvetica.ttc", size);
    }
    if (f == NULL) {
        return NULL;
    }
    TTF_SetFontStyle(f, (bold ? TTF_STYLE_BOLD : 0) |
                            (italic ? TTF_STYLE_ITALIC : 0));
    if (g_font_cache_count < WB_FONT_CACHE_MAX) {
        WBFontCacheEntry *e = &g_font_cache[g_font_cache_count++];
        e->size = size;
        e->bold = bold;
        e->italic = italic;
        e->fixed = fixed;
        e->font = f;
    }
    return f;
}

static int WBFaceIsFixed(const char *face) {
    return face != NULL && (strncasecmp(face, "Courier", 7) == 0 ||
                            strncasecmp(face, "Fixedsys", 8) == 0 ||
                            strncasecmp(face, "Terminal", 8) == 0 ||
                            strncasecmp(face, "LinePrinter", 11) == 0);
}

TTF_Font *WBResolveFont(const WBGdiObj *font_obj) {
    int size = 12, bold = 0, italic = 0, fixed = 0;
    if (font_obj != NULL && font_obj->type == WB_OBJ_FONT) {
        const LOGFONT *lf = &font_obj->lf;
        size = lf->lfHeight < 0 ? (int)-lf->lfHeight
                                : (lf->lfHeight > 0 ? (int)lf->lfHeight : 12);
        bold = lf->lfWeight >= FW_BOLD;
        italic = lf->lfItalic != 0;
        fixed = WBFaceIsFixed(lf->lfFaceName);
    }
    return WBOpenFont(size, bold, italic, fixed);
}

/* ---- font object creation ---------------------------------------------- */

HFONT CreateFontIndirectA(const LOGFONTA *lf) {
    WBGdiObj *o;
    if (lf == NULL) {
        return NULL;
    }
    o = (WBGdiObj *)WBLowAlloc(sizeof(*o));
    o->magic = WB_MAGIC_GDI;
    o->type = WB_OBJ_FONT;
    o->lf = *lf;
    return (HFONT)WBHandleEncode((void *)(o));
}

HFONT CreateFontIndirect(const LOGFONTA *lf) { return CreateFontIndirectA(lf); }

HFONT CreateFontIndirectW(const LOGFONTW *lf) {
    LOGFONTA a;
    size_t i;
    if (lf == NULL) {
        return NULL;
    }
    memset(&a, 0, sizeof(a));
    a.lfHeight = lf->lfHeight;
    a.lfWidth = lf->lfWidth;
    a.lfEscapement = lf->lfEscapement;
    a.lfOrientation = lf->lfOrientation;
    a.lfWeight = lf->lfWeight;
    a.lfItalic = lf->lfItalic;
    a.lfUnderline = lf->lfUnderline;
    a.lfStrikeOut = lf->lfStrikeOut;
    a.lfCharSet = lf->lfCharSet;
    a.lfPitchAndFamily = lf->lfPitchAndFamily;
    for (i = 0; i + 1 < LF_FACESIZE && lf->lfFaceName[i] != 0; ++i) {
        a.lfFaceName[i] = (char)lf->lfFaceName[i];
    }
    return CreateFontIndirectA(&a);
}

HFONT CreateFontA(int height, int width, int escapement, int orientation,
                  int weight, DWORD italic, DWORD underline, DWORD strikeout,
                  DWORD charset, DWORD out_precision, DWORD clip_precision,
                  DWORD quality, DWORD pitch_and_family, LPCSTR face) {
    LOGFONTA lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = height;
    lf.lfWidth = width;
    lf.lfEscapement = escapement;
    lf.lfOrientation = orientation;
    lf.lfWeight = weight;
    lf.lfItalic = (BYTE)italic;
    lf.lfUnderline = (BYTE)underline;
    lf.lfStrikeOut = (BYTE)strikeout;
    lf.lfCharSet = (BYTE)charset;
    lf.lfOutPrecision = (BYTE)out_precision;
    lf.lfClipPrecision = (BYTE)clip_precision;
    lf.lfQuality = (BYTE)quality;
    lf.lfPitchAndFamily = (BYTE)pitch_and_family;
    if (face != NULL && (uintptr_t)face >= 0x10000) {
        snprintf(lf.lfFaceName, LF_FACESIZE, "%s", face);
    }
    return CreateFontIndirectA(&lf);
}

HFONT CreateFont(int height, int width, int escapement, int orientation,
                 int weight, DWORD italic, DWORD underline, DWORD strikeout,
                 DWORD charset, DWORD out_precision, DWORD clip_precision,
                 DWORD quality, DWORD pitch_and_family, LPCSTR face) {
    return CreateFontA(height, width, escapement, orientation, weight, italic,
                       underline, strikeout, charset, out_precision,
                       clip_precision, quality, pitch_and_family, face);
}

/* ---- rendering ---------------------------------------------------------- */

void WBDrawTextRun(WBDC *dc, int x, int y, const char *utf8, int nbytes,
                   const RECT *opaque_rect, UINT eto_options) {
    char buf[2048];
    TTF_Font *font;
    SDL_Color fg;
    SDL_Surface *glyphs;
    SDL_Rect dst, saved_clip;

    if (dc == NULL || utf8 == NULL || nbytes == 0) {
        if (opaque_rect == NULL || dc == NULL) {
            return;
        }
    }
    if (nbytes < 0) {
        nbytes = (int)strlen(utf8);
    }
    if (nbytes >= (int)sizeof(buf)) {
        nbytes = (int)sizeof(buf) - 1;
    }

    /* Opaque background fill first. */
    if (opaque_rect != NULL &&
        ((eto_options & ETO_OPAQUE) || dc->s.bk_mode == OPAQUE)) {
        Uint32 bg = WBMapColor(dc->target, dc->s.bk_color);
        SDL_Rect r;
        RECT dev, clip, out;
        dev.left = opaque_rect->left + dc->s.org_x;
        dev.top = opaque_rect->top + dc->s.org_y;
        dev.right = opaque_rect->right + dc->s.org_x;
        dev.bottom = opaque_rect->bottom + dc->s.org_y;
        clip.left = dc->s.clip.x;
        clip.top = dc->s.clip.y;
        clip.right = dc->s.clip.x + dc->s.clip.w;
        clip.bottom = dc->s.clip.y + dc->s.clip.h;
        if (WBRectIntersect(&out, &dev, &clip)) {
            r.x = (int)out.left;
            r.y = (int)out.top;
            r.w = (int)(out.right - out.left);
            r.h = (int)(out.bottom - out.top);
            SDL_FillRect(dc->target, &r, bg);
        }
    }
    if (nbytes <= 0) {
        return;
    }
    memcpy(buf, utf8, (size_t)nbytes);
    buf[nbytes] = '\0';

    font = WBResolveFont(dc->s.font);
    if (font == NULL) {
        return;
    }
    fg.r = GetRValue(dc->s.text_color);
    fg.g = GetGValue(dc->s.text_color);
    fg.b = GetBValue(dc->s.text_color);
    fg.a = 255;
    glyphs = TTF_RenderUTF8_Blended(font, buf, fg);
    if (glyphs == NULL) {
        return;
    }
    dst.x = x + dc->s.org_x;
    dst.y = y + dc->s.org_y;
    dst.w = glyphs->w;
    dst.h = glyphs->h;

    SDL_GetClipRect(dc->target, &saved_clip);
    {
        SDL_Rect clip = dc->s.clip;
        if ((eto_options & ETO_CLIPPED) && opaque_rect != NULL) {
            SDL_Rect r;
            r.x = (int)opaque_rect->left + dc->s.org_x;
            r.y = (int)opaque_rect->top + dc->s.org_y;
            r.w = (int)(opaque_rect->right - opaque_rect->left);
            r.h = (int)(opaque_rect->bottom - opaque_rect->top);
            SDL_IntersectRect(&clip, &r, &clip);
        }
        SDL_SetClipRect(dc->target, &clip);
    }
    SDL_SetSurfaceBlendMode(glyphs, SDL_BLENDMODE_BLEND);
    SDL_BlitSurface(glyphs, NULL, dc->target, &dst);
    SDL_SetClipRect(dc->target, &saved_clip);
    SDL_FreeSurface(glyphs);
    g_wb.present_dirty = 1;
}

int WBMeasureText(WBDC *dc, const char *utf8, int nbytes, SIZE *out) {
    char buf[2048];
    TTF_Font *font;
    int w = 0, h = 0;
    if (out != NULL) {
        out->cx = 0;
        out->cy = 0;
    }
    if (dc == NULL || utf8 == NULL) {
        return 0;
    }
    if (nbytes < 0) {
        nbytes = (int)strlen(utf8);
    }
    if (nbytes >= (int)sizeof(buf)) {
        nbytes = (int)sizeof(buf) - 1;
    }
    memcpy(buf, utf8, (size_t)nbytes);
    buf[nbytes] = '\0';
    font = WBResolveFont(dc->s.font);
    if (font == NULL) {
        return 0;
    }
    if (nbytes == 0) {
        h = TTF_FontHeight(font);
    } else if (TTF_SizeUTF8(font, buf, &w, &h) != 0) {
        return 0;
    }
    if (out != NULL) {
        out->cx = w;
        out->cy = h > 0 ? h : TTF_FontHeight(font);
    }
    return 1;
}

/* ---- public text API ---------------------------------------------------- */

BOOL TextOutA(HDC hdc, int x, int y, LPCSTR text, int count) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || text == NULL) {
        return FALSE;
    }
    if (dc->s.bk_mode == OPAQUE) {
        SIZE sz;
        RECT bg;
        if (WBMeasureText(dc, text, count, &sz)) {
            bg.left = x;
            bg.top = y;
            bg.right = x + sz.cx;
            bg.bottom = y + sz.cy;
            WBDrawTextRun(dc, x, y, text, count, &bg, ETO_OPAQUE);
            return TRUE;
        }
    }
    WBDrawTextRun(dc, x, y, text, count, NULL, 0);
    return TRUE;
}

BOOL TextOut(HDC hdc, int x, int y, LPCSTR text, int count) {
    return TextOutA(hdc, x, y, text, count);
}

BOOL TextOutW(HDC hdc, int x, int y, LPCWSTR text, int count) {
    char buf[2048];
    int i, n;
    if (text == NULL) {
        return FALSE;
    }
    if (count < 0) {
        for (count = 0; text[count] != 0; ++count) {
        }
    }
    n = count < (int)sizeof(buf) - 1 ? count : (int)sizeof(buf) - 1;
    for (i = 0; i < n; ++i) {
        buf[i] = text[i] < 128 ? (char)text[i] : '?';
    }
    return TextOutA(hdc, x, y, buf, n);
}

BOOL ExtTextOutA(HDC hdc, int x, int y, UINT options, const RECT *rect,
                 LPCSTR text, UINT count, const INT *dx) {
    WBDC *dc = WBDCFromHandle(hdc);
    (void)dx; /* per-character advances not honored (TODO) */
    if (dc == NULL) {
        return FALSE;
    }
    WBDrawTextRun(dc, x, y, text, (int)count, rect, options);
    return TRUE;
}

BOOL ExtTextOut(HDC hdc, int x, int y, UINT options, const RECT *rect,
                LPCSTR text, UINT count, const INT *dx) {
    return ExtTextOutA(hdc, x, y, options, rect, text, count, dx);
}

BOOL GetTextExtentPoint32A(HDC hdc, LPCSTR text, int count, SIZE *out) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL) {
        return FALSE;
    }
    return WBMeasureText(dc, text, count, out) ? TRUE : FALSE;
}

/* Win16 GetTextExtent: DWORD with cx in the low word, cy in the high word. */
__attribute__((weak)) DWORD GetTextExtent(HDC hdc, LPCSTR text, int count) {
    SIZE sz;
    if (!GetTextExtentPoint32A(hdc, text, count, &sz)) {
        return 0;
    }
    return (DWORD)MAKELONG((WORD)sz.cx, (WORD)sz.cy);
}

BOOL GetTextMetricsA(HDC hdc, TEXTMETRICA *tm) {
    WBDC *dc = WBDCFromHandle(hdc);
    TTF_Font *font;
    int adv = 0, minx, maxx, miny, maxy;
    if (dc == NULL || tm == NULL) {
        return FALSE;
    }
    font = WBResolveFont(dc->s.font);
    if (font == NULL) {
        return FALSE;
    }
    memset(tm, 0, sizeof(*tm));
    tm->tmAscent = TTF_FontAscent(font);
    tm->tmDescent = -TTF_FontDescent(font);
    tm->tmHeight = tm->tmAscent + tm->tmDescent;
    tm->tmInternalLeading =
        tm->tmHeight - (dc->s.font != NULL && dc->s.font->lf.lfHeight != 0
                            ? labs(dc->s.font->lf.lfHeight)
                            : tm->tmHeight);
    if (tm->tmInternalLeading < 0) {
        tm->tmInternalLeading = 0;
    }
    tm->tmExternalLeading = TTF_FontLineSkip(font) - tm->tmHeight;
    if (tm->tmExternalLeading < 0) {
        tm->tmExternalLeading = 0;
    }
    if (TTF_GlyphMetrics(font, 'x', &minx, &maxx, &miny, &maxy, &adv) != 0) {
        adv = tm->tmHeight / 2;
    }
    tm->tmAveCharWidth = adv > 0 ? adv : 1;
    if (TTF_GlyphMetrics(font, 'W', &minx, &maxx, &miny, &maxy, &adv) == 0 &&
        adv > 0) {
        tm->tmMaxCharWidth = adv;
    } else {
        tm->tmMaxCharWidth = tm->tmAveCharWidth * 2;
    }
    tm->tmWeight = dc->s.font != NULL ? dc->s.font->lf.lfWeight : FW_NORMAL;
    if (tm->tmWeight == 0) {
        tm->tmWeight = FW_NORMAL;
    }
    tm->tmItalic = dc->s.font != NULL ? dc->s.font->lf.lfItalic : 0;
    tm->tmFirstChar = 32;
    tm->tmLastChar = 255;
    tm->tmDefaultChar = '?';
    tm->tmBreakChar = ' ';
    tm->tmDigitizedAspectX = 96;
    tm->tmDigitizedAspectY = 96;
    tm->tmPitchAndFamily =
        dc->s.font != NULL ? dc->s.font->lf.lfPitchAndFamily : 0;
    tm->tmCharSet = ANSI_CHARSET;
    return TRUE;
}

BOOL GetTextMetrics(HDC hdc, TEXTMETRICA *tm) {
    return GetTextMetricsA(hdc, tm);
}
