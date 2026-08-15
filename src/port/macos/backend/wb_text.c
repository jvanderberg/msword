/*
 * Text rendering via SDL2_ttf. LOGFONT face names resolve through the native
 * macOS font catalog; fonts are cached by file, collection index and style.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include "wb_internal.h"

/* SDL_ttf uses scalable fonts, so aspect filtering does not change the
 * selected face. The mapper flag is still device-context state. */
DWORD SetMapperFlags(HDC hdc, DWORD flags) {
    WBDC *dc = WBDCFromHandle(hdc);
    DWORD previous;
    if (dc == NULL || (flags & ~ASPECT_FILTERING) != 0) {
        return (DWORD)~0u;
    }
    previous = dc->s.mapper_flags;
    dc->s.mapper_flags = flags;
    return previous;
}

#define WBH(p) ((HWND)WBHandleEncode((void *)(p)))

typedef struct WBFontCacheEntry {
    int size, style, requested_bold, requested_italic, requested_fixed;
    long face_index;
    char requested_face[LF_FACESIZE];
    char path[PATH_MAX];
    TTF_Font *font;
} WBFontCacheEntry;

static WBFontCacheEntry *g_font_cache;
static int g_font_cache_count;
static int g_font_cache_capacity;
static int g_ttf_ready;

enum {
    WB_FONT_HELVETICA,
    WB_FONT_TIMES,
    WB_FONT_MONO
};

static int WBClassicFontFamily(const char *face, int fixed) {
    if (fixed) {
        return WB_FONT_MONO;
    }
    if (face != NULL &&
        (strncasecmp(face, "Tms Rmn", 7) == 0 ||
         strncasecmp(face, "Times", 5) == 0 ||
         strncasecmp(face, "Roman", 5) == 0 ||
         strncasecmp(face, "Symbol", 6) == 0)) {
        return WB_FONT_TIMES;
    }
    return WB_FONT_HELVETICA;
}

static int WBFaceEquals(const char *face, const char *expected) {
    return face != NULL && strcasecmp(face, expected) == 0;
}

static const char *WBFontPath(int family, int bold, int italic,
                              int *native_style) {
    static const char *styled[3][4] = {
        { "/System/Library/Fonts/Supplemental/Arial.ttf",
          "/System/Library/Fonts/Supplemental/Arial Italic.ttf",
          "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
          "/System/Library/Fonts/Supplemental/Arial Bold Italic.ttf" },
        { "/System/Library/Fonts/Supplemental/Times New Roman.ttf",
          "/System/Library/Fonts/Supplemental/Times New Roman Italic.ttf",
          "/System/Library/Fonts/Supplemental/Times New Roman Bold.ttf",
          "/System/Library/Fonts/Supplemental/Times New Roman Bold Italic.ttf" },
        { "/System/Library/Fonts/Supplemental/Courier New.ttf",
          "/System/Library/Fonts/Supplemental/Courier New Italic.ttf",
          "/System/Library/Fonts/Supplemental/Courier New Bold.ttf",
          "/System/Library/Fonts/Supplemental/Courier New Bold Italic.ttf" }
    };
    static const char *fallback[3] = {
        "/System/Library/Fonts/Helvetica.ttc",
        "/System/Library/Fonts/Times.ttc",
        "/System/Library/Fonts/Menlo.ttc"
    };
    int style = (bold ? 2 : 0) | (italic ? 1 : 0);
    const char *candidate = styled[family][style];
    FILE *f = fopen(candidate, "rb");
    if (native_style != NULL) {
        *native_style = 0;
    }
    if (f != NULL) {
        fclose(f);
        if (native_style != NULL) {
            *native_style = 1;
        }
        return candidate;
    }
    /* A style-specific file may be absent on older macOS installations.
     * Prefer the regular member of the requested family and let SDL_ttf
     * synthesize the style before falling back to a system family. */
    candidate = styled[family][0];
    f = fopen(candidate, "rb");
    if (f != NULL) {
        fclose(f);
        return candidate;
    }
    {
        const char *cand = fallback[family];
        f = fopen(cand, "rb");
        if (f != NULL) {
            fclose(f);
            return cand;
        }
    }
    return "/System/Library/Fonts/Helvetica.ttc";
}

static int WBResolveFontSource(const char *face, int fixed, int bold,
                               int italic, char *path, size_t path_size,
                               long *face_index, int *style) {
    int family = WBClassicFontFamily(face, fixed);
    int native_style = 0;
    int native_bold = 0, native_italic = 0;
    const char *classic = NULL;
    int is_classic = face == NULL || face[0] == '\0' ||
        WBFaceEquals(face, "Tms Rmn") || WBFaceEquals(face, "Times") ||
        WBFaceEquals(face, "Times New Roman") ||
        WBFaceEquals(face, "Roman") || WBFaceEquals(face, "Symbol") ||
        WBFaceEquals(face, "Arial") || WBFaceEquals(face, "Helv") ||
        WBFaceEquals(face, "Swiss") || WBFaceEquals(face, "System") ||
        WBFaceEquals(face, "Courier") || WBFaceEquals(face, "Courier New") ||
        WBFaceEquals(face, "Fixedsys") || WBFaceEquals(face, "Terminal") ||
        WBFaceEquals(face, "LinePrinter");
    if (!is_classic && WBMacResolveFont(face, bold, italic, path, path_size,
                                        &native_bold,
                                        &native_italic)) {
        TTF_Font *probe = NULL;
        long count = 1, candidate;
        int best_score = -1000;
        *face_index = 0;
        for (candidate = 0; candidate < count; ++candidate) {
            const char *found_family, *found_style;
            int has_bold, has_italic, score;
            probe = TTF_OpenFontIndex(path, 12, candidate);
            if (probe == NULL) continue;
            if (candidate == 0) count = TTF_FontFaces(probe);
            found_family = TTF_FontFaceFamilyName(probe);
            found_style = TTF_FontFaceStyleName(probe);
            has_bold = found_style != NULL &&
                (strcasestr(found_style, "bold") != NULL ||
                 strcasestr(found_style, "heavy") != NULL ||
                 strcasestr(found_style, "black") != NULL);
            has_italic = found_style != NULL &&
                (strcasestr(found_style, "italic") != NULL ||
                 strcasestr(found_style, "oblique") != NULL);
            score = (found_family != NULL && strcasecmp(found_family, face) == 0)
                        ? 100 : 0;
            score += has_bold == native_bold ? 10 : -10;
            score += has_italic == native_italic ? 10 : -10;
            if (score > best_score) {
                best_score = score;
                *face_index = candidate;
            }
            TTF_CloseFont(probe);
        }
        *style = ((bold && !native_bold) ? TTF_STYLE_BOLD : 0) |
                 ((italic && !native_italic) ? TTF_STYLE_ITALIC : 0);
        return 1;
    }
    classic = WBFontPath(family, bold, italic, &native_style);
    if (strlen(classic) >= path_size) return 0;
    strcpy(path, classic);
    *face_index = 0;
    *style = native_style ? TTF_STYLE_NORMAL :
        ((bold ? TTF_STYLE_BOLD : 0) | (italic ? TTF_STYLE_ITALIC : 0));
    return 1;
}

static TTF_Font *WBOpenFont(int size, int bold, int italic, const char *face,
                            int fixed) {
    TTF_Font *f;
    char path[PATH_MAX];
    long face_index = 0;
    int style = TTF_STYLE_NORMAL;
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
    if (face == NULL) face = "";
    for (i = 0; i < g_font_cache_count; ++i) {
        WBFontCacheEntry *e = &g_font_cache[i];
        if (e->size == size && e->requested_bold == bold &&
            e->requested_italic == italic && e->requested_fixed == fixed &&
            strcasecmp(e->requested_face, face) == 0) {
            return e->font;
        }
    }
    if (!WBResolveFontSource(face, fixed, bold, italic, path, sizeof(path),
                             &face_index, &style)) {
        return NULL;
    }
    for (i = 0; i < g_font_cache_count; ++i) {
        WBFontCacheEntry *e = &g_font_cache[i];
        if (e->size == size && e->style == style &&
            e->face_index == face_index && strcmp(e->path, path) == 0) {
            return e->font;
        }
    }
    f = TTF_OpenFontIndex(path, size, face_index);
    if (f == NULL) {
        f = TTF_OpenFont("/System/Library/Fonts/Helvetica.ttc", size);
    }
    if (f == NULL) {
        return NULL;
    }
    TTF_SetFontStyle(f, style);
    if (g_font_cache_count == g_font_cache_capacity) {
        int capacity = g_font_cache_capacity == 0 ? 32
                                                  : g_font_cache_capacity * 2;
        WBFontCacheEntry *grown = (WBFontCacheEntry *)realloc(
            g_font_cache, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) {
            TTF_CloseFont(f);
            return NULL;
        }
        g_font_cache = grown;
        g_font_cache_capacity = capacity;
    }
    {
        WBFontCacheEntry *e = &g_font_cache[g_font_cache_count++];
        e->size = size;
        e->style = style;
        e->requested_bold = bold;
        e->requested_italic = italic;
        e->requested_fixed = fixed;
        e->face_index = face_index;
        snprintf(e->requested_face, sizeof(e->requested_face), "%s", face);
        snprintf(e->path, sizeof(e->path), "%s", path);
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

static TTF_Font *WBResolveFontAtScale(const WBGdiObj *font_obj, int scale) {
    int size = 12, bold = 0, italic = 0, fixed = 0;
    const char *face = NULL;
    if (font_obj != NULL && font_obj->type == WB_OBJ_FONT) {
        const LOGFONT *lf = &font_obj->lf;
        size = lf->lfHeight < 0 ? (int)-lf->lfHeight
                                : (lf->lfHeight > 0 ? (int)lf->lfHeight : 12);
        bold = lf->lfWeight >= FW_BOLD;
        italic = lf->lfItalic != 0;
        fixed = WBFaceIsFixed(lf->lfFaceName);
        face = lf->lfFaceName;
    }
    if (scale < 1) scale = 1;
    return WBOpenFont(size * scale, bold, italic, face, fixed);
}

TTF_Font *WBResolveFont(const WBGdiObj *font_obj) {
    return WBResolveFontAtScale(font_obj, 1);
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

static int WBAnsiTextToUtf8(const char *source, int count, char *destination,
                            int capacity) {
    static const unsigned short cp1252[32] = {
        0x20ac, 0x003f, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
        0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x003f, 0x017d, 0x003f,
        0x003f, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
        0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x003f, 0x017e, 0x0178
    };
    int input, output = 0;
    for (input = 0; input < count && output + 1 < capacity; ++input) {
        unsigned codepoint = (unsigned char)source[input];
        if (codepoint >= 0x80 && codepoint < 0xa0)
            codepoint = cp1252[codepoint - 0x80];
        if (codepoint < 0x80) {
            destination[output++] = (char)codepoint;
        } else if (codepoint < 0x800 && output + 2 < capacity) {
            destination[output++] = (char)(0xc0 | (codepoint >> 6));
            destination[output++] = (char)(0x80 | (codepoint & 0x3f));
        } else if (output + 3 < capacity) {
            destination[output++] = (char)(0xe0 | (codepoint >> 12));
            destination[output++] = (char)(0x80 | ((codepoint >> 6) & 0x3f));
            destination[output++] = (char)(0x80 | (codepoint & 0x3f));
        }
    }
    destination[output] = '\0';
    return output;
}

static void WBDrawTextRunWithWidth(WBDC *dc, int x, int y, const char *utf8,
                                   int nbytes, const RECT *opaque_rect,
                                   UINT eto_options, int logical_width) {
    char buf[2048];
    TTF_Font *font;
    SDL_Color fg;
    SDL_Surface *glyphs;
    SDL_Rect dst, saved_clip;
    int scale;

    if (dc == NULL || utf8 == NULL || nbytes == 0) {
        if (opaque_rect == NULL || dc == NULL) {
            return;
        }
    }
    if (nbytes < 0) {
        nbytes = (int)strlen(utf8);
    }
    if (nbytes >= (int)sizeof(buf) / 3)
        nbytes = (int)sizeof(buf) / 3 - 1;
    if (getenv("WB_TRACE_TEXT") != NULL && utf8 != NULL && nbytes > 0) {
        fprintf(stderr, "[trace] TextRun hwnd=%p cls=%s org=%d,%d xy=%d,%d \"%.*s\"\n",
                (void *)dc->hwnd,
                dc->hwnd != NULL && dc->hwnd->cls != NULL ? dc->hwnd->cls->name
                                                          : "?",
                dc->s.org_x, dc->s.org_y, x, y, nbytes, utf8);
    }

    /* Opaque background fill first. */
    if (opaque_rect != NULL &&
        ((eto_options & ETO_OPAQUE) || dc->s.bk_mode == OPAQUE)) {
        Uint32 bg = WBMapColor(dc->target, dc->s.bk_color);
        SDL_Rect r;
        RECT dev, clip, out;
        dev.left = WBLogicalX(dc, (int)opaque_rect->left);
        dev.top = WBLogicalY(dc, (int)opaque_rect->top);
        dev.right = WBLogicalX(dc, (int)opaque_rect->right);
        dev.bottom = WBLogicalY(dc, (int)opaque_rect->bottom);
        clip.left = dc->s.clip.x;
        clip.top = dc->s.clip.y;
        clip.right = dc->s.clip.x + dc->s.clip.w;
        clip.bottom = dc->s.clip.y + dc->s.clip.h;
        if (WBRectIntersect(&out, &dev, &clip)) {
            scale = WBRenderScale(dc);
            r.x = (int)out.left * scale;
            r.y = (int)out.top * scale;
            r.w = (int)(out.right - out.left) * scale;
            r.h = (int)(out.bottom - out.top) * scale;
            SDL_FillRect(dc->target, &r, bg);
        }
    }
    if (nbytes <= 0) {
        return;
    }
    WBAnsiTextToUtf8(utf8, nbytes, buf, (int)sizeof(buf));

    scale = WBRenderScale(dc);
    font = WBResolveFontAtScale(dc->s.font, scale);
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
    dst.x = WBLogicalX(dc, x) * scale;
    dst.y = WBLogicalY(dc, y) * scale;
    dst.w = logical_width >= 0
        ? WBLogicalDX(dc, logical_width) * scale
        : (dc->s.map_mode == MM_ANISOTROPIC
               ? WBLogicalDX(dc, glyphs->w / scale) * scale : glyphs->w);
    dst.h = dc->s.map_mode == MM_ANISOTROPIC
        ? WBLogicalDY(dc, glyphs->h / scale) * scale : glyphs->h;
    if (dst.w < 1) dst.w = 1;
    if (dst.h < 1) dst.h = 1;

    SDL_GetClipRect(dc->target, &saved_clip);
    {
        SDL_Rect clip = {dc->s.clip.x * scale, dc->s.clip.y * scale,
                         dc->s.clip.w * scale, dc->s.clip.h * scale};
        if ((eto_options & ETO_CLIPPED) && opaque_rect != NULL) {
            SDL_Rect r;
            r.x = WBLogicalX(dc, (int)opaque_rect->left) * scale;
            r.y = WBLogicalY(dc, (int)opaque_rect->top) * scale;
            r.w = WBLogicalDX(dc, (int)(opaque_rect->right - opaque_rect->left)) * scale;
            r.h = WBLogicalDY(dc, (int)(opaque_rect->bottom - opaque_rect->top)) * scale;
            SDL_IntersectRect(&clip, &r, &clip);
        }
        SDL_SetClipRect(dc->target, &clip);
    }
    SDL_SetSurfaceBlendMode(glyphs, SDL_BLENDMODE_BLEND);
    if (dst.w == glyphs->w && dst.h == glyphs->h)
        SDL_BlitSurface(glyphs, NULL, dc->target, &dst);
    else
        SDL_BlitScaled(glyphs, NULL, dc->target, &dst);
    SDL_SetClipRect(dc->target, &saved_clip);
    SDL_FreeSurface(glyphs);
    g_wb.present_dirty = 1;
}

void WBDrawTextRun(WBDC *dc, int x, int y, const char *utf8, int nbytes,
                   const RECT *opaque_rect, UINT eto_options) {
    WBDrawTextRunWithWidth(dc, x, y, utf8, nbytes, opaque_rect, eto_options,
                           -1);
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
    if (nbytes >= (int)sizeof(buf) / 3)
        nbytes = (int)sizeof(buf) / 3 - 1;
    WBAnsiTextToUtf8(utf8, nbytes, buf, (int)sizeof(buf));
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
    dc->text_space_valid = 0;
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
    UINT i;
    int pen_x;
    int old_bk_mode;
    if (dc == NULL) {
        return FALSE;
    }
    if (dx != NULL && text != NULL && count > 0) {
        RECT run_clip;
        const RECT *glyph_clip = rect;
        int trailing_space_end = 0;
        int logical_run_end = x;
        /* Word lays out each line itself and supplies the exact advance for
         * every character.  Rendering the whole run with SDL_ttf's natural
         * spacing makes the pixels drift away from Word's selection and
         * insertion coordinates, so honor those advances explicitly. */
        /* Only continue a genuinely adjacent style run.  A later repaint of
         * the same display line reuses the DC and y coordinate but starts
         * back at the left margin; treating that as a continuation leaves
         * the new text stranded at the old run's right edge. */
        for (i = 0; i < count; ++i) {
            logical_run_end += dx[i];
        }
        if (dc->text_space_valid && dc->text_space_y == y &&
            x >= dc->text_space_logical_end - 2 &&
            x <= dc->text_space_logical_end + 2 &&
            x < dc->text_space_end) {
            x = dc->text_space_end;
        }
        dc->text_space_valid = 0;
        WBDrawTextRun(dc, x, y, NULL, 0, rect, options);
        old_bk_mode = dc->s.bk_mode;
        dc->s.bk_mode = TRANSPARENT;
        pen_x = x;
        if (text[count - 1] == ' ') {
            SIZE space_size;
            int space_x = x;
            for (i = 0; i + 1 < count; ++i) {
                space_x += dx[i];
            }
            if (!WBMeasureText(dc, " ", 1, &space_size) ||
                space_size.cx < 7) {
                /* Leave enough raster room for the final italic glyph's
                 * right bearing plus a visible inter-run word space. */
                space_size.cx = 7;
            }
            trailing_space_end = space_x + space_size.cx;
        }
        if (rect != NULL) {
            int run_right = x;
            for (i = 0; i < count; ++i) {
                run_right += dx[i];
            }
            run_clip = *rect;
            if (run_clip.right > run_right) {
                run_clip.right = run_right;
            }
            if (trailing_space_end > run_clip.right &&
                trailing_space_end < rect->right) {
                run_clip.right = trailing_space_end;
            }
            glyph_clip = &run_clip;
        }
        if (dc->s.map_mode == MM_ANISOTROPIC) {
            /* Preview shrinks printer-coordinate text onto the screen.  A
             * glyph-at-a-time render loses shaping/kerning and magnifies
             * rounding at every character, producing the conspicuous spaced,
             * pixelated text seen in Preview.  Shape each style run once and
             * fit it to Word's exact aggregate advance instead. */
            WBDrawTextRunWithWidth(
                dc, x, y, text, (int)count, glyph_clip,
                glyph_clip != NULL ? ETO_CLIPPED : 0,
                logical_run_end - x);
            pen_x = logical_run_end;
        } else {
            for (i = 0; i < count; ++i) {
                WBDrawTextRun(dc, pen_x, y, text + i, 1, glyph_clip,
                              glyph_clip != NULL ? ETO_CLIPPED : 0);
                pen_x += dx[i];
            }
        }
        dc->s.bk_mode = old_bk_mode;
        if (trailing_space_end > 0) {
            dc->text_space_valid = 1;
            dc->text_space_y = y;
            dc->text_space_end = trailing_space_end;
            /* Keep this in Word's unadjusted coordinate space.  The raster
             * shift above must propagate through consecutive style runs,
             * while a fresh repaint still starts far to its left. */
            dc->text_space_logical_end = logical_run_end;
        }
        return TRUE;
    }
    dc->text_space_valid = 0;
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
    tm->tmHeight = TTF_FontHeight(font);
    /* SDL_ttf can round FontAscent and FontDescent such that their sum is
     * one pixel shorter than both FontHeight and the surface returned by
     * TTF_Render*.  Word clips ExtTextOut to tmHeight, so reporting that
     * shorter sum cuts the last raster row off g/y/p/q/j.  TEXTMETRIC
     * requires tmHeight == tmAscent + tmDescent; give the rounding pixel to
     * the descent so the line box describes the surface we actually blit. */
    tm->tmDescent = tm->tmHeight - tm->tmAscent;
    if (tm->tmDescent < -TTF_FontDescent(font)) {
        tm->tmDescent = -TTF_FontDescent(font);
        tm->tmHeight = tm->tmAscent + tm->tmDescent;
    }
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
    /* TEXTMETRIC's low bit has the historical inverted meaning: set means
     * variable pitch.  LOGFONT uses separate FIXED_PITCH/VARIABLE_PITCH
     * values, so copying lfPitchAndFamily verbatim made every font appear
     * fixed-width to Word. */
    tm->tmPitchAndFamily =
        dc->s.font != NULL ? (dc->s.font->lf.lfPitchAndFamily & 0xF0) : 0;
    if (dc->s.font == NULL || !WBFaceIsFixed(dc->s.font->lf.lfFaceName)) {
        tm->tmPitchAndFamily |= 1;
    }
    tm->tmCharSet = ANSI_CHARSET;
    return TRUE;
}

BOOL GetTextMetrics(HDC hdc, TEXTMETRICA *tm) {
    return GetTextMetricsA(hdc, tm);
}

/* ---- font enumeration --------------------------------------------------
 * The engine builds its master font table (vhsttbFont) by enumerating the
 * printer DC's fonts in FillHsttbPaf (SYSCHG.C) via EnumFontsA with a
 * modern-signature callback; the SDM dialog runtime uses
 * EnumFontFamiliesExA to fill the Format/Character font list. Classic Win3.x
 * aliases are reported first, followed by every representable family from
 * the native macOS catalog. All are scalable TRUETYPE_FONTTYPE faces. */

typedef struct WBEnumFace {
    const char *name;      /* face name reported to the callback */
    const char *path;      /* backing file used for metrics */
    BYTE pitch_and_family; /* LOGFONT lfPitchAndFamily */
    BYTE charset;
} WBEnumFace;

static const WBEnumFace g_enum_faces[] = {
    { "Tms Rmn",         "/System/Library/Fonts/Supplemental/Times New Roman.ttf",
      (BYTE)(FF_ROMAN | VARIABLE_PITCH),  ANSI_CHARSET },
    { "Times New Roman", "/System/Library/Fonts/Supplemental/Times New Roman.ttf",
      (BYTE)(FF_ROMAN | VARIABLE_PITCH),  ANSI_CHARSET },
    { "Helv",            "/System/Library/Fonts/Supplemental/Arial.ttf",
      (BYTE)(FF_SWISS | VARIABLE_PITCH),  ANSI_CHARSET },
    { "Arial",           "/System/Library/Fonts/Supplemental/Arial.ttf",
      (BYTE)(FF_SWISS | VARIABLE_PITCH),  ANSI_CHARSET },
    { "Courier",         "/System/Library/Fonts/Supplemental/Courier New.ttf",
      (BYTE)(FF_MODERN | FIXED_PITCH),    ANSI_CHARSET },
    { "Courier New",     "/System/Library/Fonts/Supplemental/Courier New.ttf",
      (BYTE)(FF_MODERN | FIXED_PITCH),    ANSI_CHARSET },
    { "Symbol",          "/System/Library/Fonts/Supplemental/Times New Roman.ttf",
      (BYTE)(FF_ROMAN | VARIABLE_PITCH),  SYMBOL_CHARSET },
    { "System",          "/System/Library/Fonts/Supplemental/Arial.ttf",
      (BYTE)(FF_SWISS | VARIABLE_PITCH),  ANSI_CHARSET },
    { "Terminal",        "/System/Library/Fonts/Supplemental/Courier New.ttf",
      (BYTE)(FF_MODERN | FIXED_PITCH),    OEM_CHARSET },
};
#define WB_ENUM_FACE_COUNT (sizeof(g_enum_faces) / sizeof(g_enum_faces[0]))

/* Fill a LOGFONT + TEXTMETRIC pair for one face at a nominal 12pt-ish
 * pixel height. Returns 0 if the backing file cannot be opened. */
static int WBFillEnumFont(const char *name, const char *path, long face_index,
                          BYTE pitch_and_family, BYTE charset, LOGFONTA *lf,
                          TEXTMETRICA *tm) {
    TTF_Font *f;
    int adv = 0, minx, maxx, miny, maxy;
    const int height = 16;

    if (!g_ttf_ready) {
        if (TTF_Init() != 0) {
            return 0;
        }
        g_ttf_ready = 1;
    }
    f = TTF_OpenFontIndex(path, height, face_index);
    if (f == NULL) {
        return 0;
    }

    memset(lf, 0, sizeof(*lf));
    lf->lfHeight = height;
    lf->lfWeight = FW_NORMAL;
    lf->lfCharSet = charset;
    lf->lfPitchAndFamily = pitch_and_family;
    snprintf(lf->lfFaceName, LF_FACESIZE, "%s", name);

    memset(tm, 0, sizeof(*tm));
    tm->tmAscent = TTF_FontAscent(f);
    tm->tmDescent = -TTF_FontDescent(f);
    tm->tmHeight = tm->tmAscent + tm->tmDescent;
    tm->tmInternalLeading = tm->tmHeight - height;
    if (tm->tmInternalLeading < 0) {
        tm->tmInternalLeading = 0;
    }
    tm->tmExternalLeading = TTF_FontLineSkip(f) - tm->tmHeight;
    if (tm->tmExternalLeading < 0) {
        tm->tmExternalLeading = 0;
    }
    if (TTF_GlyphMetrics(f, 'x', &minx, &maxx, &miny, &maxy, &adv) != 0 ||
        adv <= 0) {
        adv = tm->tmHeight / 2;
    }
    tm->tmAveCharWidth = adv > 0 ? adv : 1;
    if (TTF_GlyphMetrics(f, 'W', &minx, &maxx, &miny, &maxy, &adv) == 0 &&
        adv > 0) {
        tm->tmMaxCharWidth = adv;
    } else {
        tm->tmMaxCharWidth = tm->tmAveCharWidth * 2;
    }
    tm->tmWeight = FW_NORMAL;
    tm->tmFirstChar = 32;
    tm->tmLastChar = 255;
    tm->tmDefaultChar = '?';
    tm->tmBreakChar = ' ';
    tm->tmDigitizedAspectX = 96;
    tm->tmDigitizedAspectY = 96;
    tm->tmPitchAndFamily = pitch_and_family;
    tm->tmCharSet = charset;
    TTF_CloseFont(f);
    return 1;
}

/* Core walker: face == NULL/"" enumerates every face once; otherwise the
 * named face only. Honors the callback's stop-on-zero convention and
 * returns the last callback return value (Win32 contract). */
static int WBEnumFontsCore(LPCSTR face, FONTENUMPROCA proc, LPARAM lParam,
                           BYTE charset) {
    size_t i;
    int native_index, native_count;
    int ret = 1;
    LOGFONTA lf;
    TEXTMETRICA tm;

    if (proc == NULL) {
        return 0;
    }
    for (i = 0; i < WB_ENUM_FACE_COUNT; ++i) {
        const WBEnumFace *fe = &g_enum_faces[i];
        if (face != NULL && face[0] != '\0' &&
            strncasecmp(face, fe->name, LF_FACESIZE) != 0) {
            continue;
        }
        if (charset != DEFAULT_CHARSET && charset != fe->charset) {
            continue;
        }
        if (!WBFillEnumFont(fe->name, fe->path, 0, fe->pitch_and_family,
                            fe->charset, &lf, &tm)) {
            continue;
        }
        ret = proc(&lf, &tm, TRUETYPE_FONTTYPE, lParam);
        if (ret == 0) {
            return 0;
        }
    }
    if (charset != DEFAULT_CHARSET && charset != ANSI_CHARSET) return ret;
    native_count = WBMacFontFamilyCount();
    for (native_index = 0; native_index < native_count; ++native_index) {
        char name[LF_FACESIZE];
        char path[PATH_MAX];
        BYTE pitch_and_family;
        long collection_index = 0;
        int font_style;
        int duplicate = 0;
        if (!WBMacFontFamilyAt(native_index, name, sizeof(name),
                               &pitch_and_family)) {
            continue;
        }
        if (face != NULL && face[0] != '\0' &&
            strcasecmp(face, name) != 0) {
            continue;
        }
        for (i = 0; i < WB_ENUM_FACE_COUNT; ++i) {
            if (strcasecmp(name, g_enum_faces[i].name) == 0) {
                duplicate = 1;
                break;
            }
        }
        if (duplicate ||
            !WBResolveFontSource(name, 0, 0, 0, path, sizeof(path),
                                 &collection_index, &font_style) ||
            !WBFillEnumFont(name, path, collection_index, pitch_and_family,
                            ANSI_CHARSET, &lf, &tm)) {
            continue;
        }
        ret = proc(&lf, &tm, TRUETYPE_FONTTYPE, lParam);
        if (ret == 0) return 0;
    }
    return ret;
}

int EnumFontsA(HDC hdc, LPCSTR face, FONTENUMPROCA proc, LPARAM lParam) {
    (void)hdc;
    return WBEnumFontsCore(face, proc, lParam, DEFAULT_CHARSET);
}

int EnumFontFamiliesA(HDC hdc, LPCSTR family, FONTENUMPROCA proc,
                      LPARAM lParam) {
    (void)hdc;
    return WBEnumFontsCore(family, proc, lParam, DEFAULT_CHARSET);
}

int EnumFontFamiliesExA(HDC hdc, void *lf, FONTENUMPROCA proc, LPARAM lParam,
                        DWORD flags) {
    const LOGFONTA *plf = (const LOGFONTA *)lf;
    (void)hdc;
    (void)flags;
    return WBEnumFontsCore(plf != NULL ? plf->lfFaceName : NULL, proc, lParam,
                           plf != NULL ? plf->lfCharSet
                                       : (BYTE)DEFAULT_CHARSET);
}
