/*
 * Smoke test for the SDL2 backend core: headless window + GDI drawing +
 * text + screenshot, asserting the framebuffer is non-uniform.
 */

#include <execinfo.h>
#include <signal.h>
#include <unistd.h>
static void STCrash(int sig) {
    void *f[24]; int n = backtrace(f, 24);
    write(2, "CRASH\n", 6);
    backtrace_symbols_fd(f, n, 2);
    _exit(70);
}
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "wb_internal.h"

/* Not (yet) declared in the shim windows.h; implemented in the backend. */
BOOL PatBlt(HDC hdc, int x, int y, int w, int h, DWORD rop);
BOOL TextOutA(HDC hdc, int x, int y, LPCSTR text, int count);
BOOL GetTextMetricsA(HDC hdc, TEXTMETRICA *tm);

static int g_paint_count;

static LRESULT SelftestWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT r = {10, 10, 200, 60};
        FillRect(hdc, &r, (HBRUSH)GetStockObject(GRAY_BRUSH));
        EndPaint(hwnd, &ps);
        g_paint_count++;
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static int Fail(const char *what) {
    fprintf(stderr, "wb_selftest: FAIL: %s\n", what);
    return 1;
}

int main(void) {
    signal(SIGSEGV, STCrash); signal(SIGBUS, STCrash); signal(SIGTRAP, STCrash);
    WNDCLASSEXA wc;
    HWND hwnd;
    HDC hdc, mem;
    HBITMAP bmp;
    HPEN pen;
    HBRUSH brush;
    RECT r;
    SIZE sz;
    TEXTMETRICA tm;

    setenv("WORD_HEADLESS", "1", 1);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = SelftestWndProc;
    wc.lpszClassName = "OpusApp";
    wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    if (!RegisterClassExA(&wc)) {
        return Fail("RegisterClassExA");
    }

    hwnd = CreateWindowExA(0, "OpusApp", "Word Selftest",
                           WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 640, 480,
                           NULL, NULL, NULL, NULL);
    if (hwnd == NULL || !IsWindow(hwnd)) {
        return Fail("CreateWindowExA");
    }

    InvalidateRect(hwnd, NULL, TRUE);
    UpdateWindow(hwnd); /* synchronously delivers WM_PAINT */
    if (g_paint_count != 1) {
        return Fail("UpdateWindow did not deliver WM_PAINT");
    }

    hdc = GetDC(hwnd);
    if (hdc == NULL) {
        return Fail("GetDC");
    }

    /* Rects, PatBlt, lines, text. */
    brush = CreateSolidBrush(RGB(0, 0, 128));
    r.left = 50;
    r.top = 100;
    r.right = 300;
    r.bottom = 180;
    FillRect(hdc, &r, brush);
    PatBlt(hdc, 320, 100, 100, 80, BLACKNESS);
    PatBlt(hdc, 430, 100, 100, 80, DSTINVERT);

    pen = CreatePen(PS_SOLID, 1, RGB(200, 0, 0));
    SelectObject(hdc, pen);
    MoveToEx(hdc, 20, 220, NULL);
    LineTo(hdc, 620, 220);
    LineTo(hdc, 620, 300);
    Rectangle(hdc, 20, 240, 200, 320);

    SetTextColor(hdc, RGB(0, 0, 0));
    SetBkMode(hdc, TRANSPARENT);
    if (!TextOutA(hdc, 40, 340, "Hello from the Word backend", -1)) {
        return Fail("TextOutA");
    }
    if (!GetTextExtentPoint32A(hdc, "Hello", 5, &sz) || sz.cx <= 0 ||
        sz.cy <= 0) {
        return Fail("GetTextExtentPoint32A");
    }
    if (!GetTextMetricsA(hdc, &tm) || tm.tmHeight <= 0 ||
        tm.tmAveCharWidth <= 0) {
        return Fail("GetTextMetricsA");
    }

    /* Memory DC round trip: draw into a bitmap, BitBlt to the screen. */
    mem = CreateCompatibleDC(hdc);
    bmp = CreateCompatibleBitmap(hdc, 64, 64);
    SelectObject(mem, bmp);
    PatBlt(mem, 0, 0, 64, 64, WHITENESS);
    PatBlt(mem, 8, 8, 48, 48, BLACKNESS);
    if (!BitBlt(hdc, 400, 340, 64, 64, mem, 0, 0, SRCCOPY)) {
        return Fail("BitBlt");
    }
    if (!StretchBlt(hdc, 480, 340, 128, 64, mem, 0, 0, 64, 64, SRCCOPY)) {
        return Fail("StretchBlt");
    }
    DeleteDC(mem);
    DeleteObject((HGDIOBJ)bmp);
    ReleaseDC(hwnd, hdc);

    if (!WBScreenshot("/tmp/wb_selftest.bmp")) {
        return Fail("WBScreenshot");
    }

    /* Assert non-uniform pixels in the framebuffer. */
    {
        SDL_Surface *s = WBScreen();
        Uint32 first = *(Uint32 *)s->pixels;
        int x, y, varied = 0;
        for (y = 0; y < s->h && !varied; ++y) {
            Uint32 *row = (Uint32 *)((Uint8 *)s->pixels + (size_t)y * s->pitch);
            for (x = 0; x < s->w; ++x) {
                if (row[x] != first) {
                    varied = 1;
                    break;
                }
            }
        }
        if (!varied) {
            return Fail("framebuffer is uniform after drawing");
        }
    }

    DestroyWindow(hwnd);
    printf("wb_selftest: PASS (/tmp/wb_selftest.bmp written)\n");
    return 0;
}
