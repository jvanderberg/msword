/* Win16 printer Escape lifecycle over one full-page software band. */
#include <string.h>
#include "wb_internal.h"

int Escape(HDC hdc, int code, int cbInput, const char *input, char *output) {
    WBDC *dc = WBDCFromHandle(hdc);
    if (dc == NULL || !dc->is_printer) return 0;
    switch (code) {
    case QUERYESCSUPPORT: {
        int queried = input != NULL ? *(const int *)input : 0;
        switch (queried) {
        case SETABORTPROC: case STARTDOC: case ENDDOC: case ABORTDOC:
        case NEXTBAND: case GETPHYSPAGESIZE: case GETPRINTINGOFFSET:
        case GETSCALINGFACTOR: return 1;
        default: return 0;
        }
    }
    case SETABORTPROC: return 1;
    case STARTDOC: {
        char title[256];
        int count = cbInput > 0 && cbInput < (int)sizeof(title) - 1 ? cbInput : 0;
        if (count > 0 && input != NULL) memcpy(title, input, (size_t)count);
        title[count] = '\0';
        WBMacPrintBegin(title);
        dc->print_band_active = 0;
        return 1;
    }
    case NEXTBAND: {
        RECT *band = (RECT *)output;
        if (band == NULL) return 0;
        if (!dc->print_band_active) {
            SDL_FillRect(dc->target, NULL,
                         SDL_MapRGB(dc->target->format, 255, 255, 255));
            band->left = 0; band->top = 0;
            band->right = dc->target->w; band->bottom = dc->target->h;
            dc->print_band_active = 1;
        } else {
            WBMacPrintAddPage(dc->target->pixels, dc->target->w,
                              dc->target->h, dc->target->pitch);
            band->left = band->top = band->right = band->bottom = 0;
            dc->print_band_active = 0;
        }
        return 1;
    }
    case BANDINFO: return 0;
    case GETPHYSPAGESIZE:
        if (output != NULL) {
            POINT *point = (POINT *)output;
            point->x = dc->target->w; point->y = dc->target->h;
        }
        return 1;
    case GETPRINTINGOFFSET:
    case GETSCALINGFACTOR:
        if (output != NULL) {
            POINT *point = (POINT *)output;
            point->x = point->y = 0;
        }
        return 1;
    case ENDDOC: return WBMacPrintEnd();
    case ABORTDOC:
        WBMacPrintAbort();
        dc->print_band_active = 0;
        return 1;
    case DRAFTMODE:
    case SETCOPYCOUNT: return 1;
    default: return 0;
    }
}
