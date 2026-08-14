/* In-process help panels for menu topics whose original implementation
 * launched the long-retired WinHelp application.  Keep these windows in the
 * USER compatibility layer so both the SDL/headless and AppKit-menu paths
 * exercise the same implementation. */

#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    WB_HELP_INDEX = 1,
    WB_HELP_KEYBOARD = 2,
    WB_HELP_CLOSE = 100
};

static const char *const g_index_lines[] = {
    "Getting started",
    "File > Open opens Word documents and supported text formats.",
    "File > Save As writes a new copy; File > Save updates the current file.",
    "Drop a document on the editor window to open it.",
    "",
    "Editing and formatting",
    "Use Edit for Undo, Cut, Copy, Paste, Search, and Replace.",
    "Use Format for character, paragraph, tab, style, and table settings.",
    "Use View to show or hide the ribbon, ruler, and status bar.",
    "Use Utilities > Spelling to check the current document.",
};

static const char *const g_keyboard_lines[] = {
    "Common keyboard shortcuts",
    "Command-N     New document",
    "Command-O     Open document",
    "Command-S     Save document",
    "Command-W     Close document",
    "Command-Z     Undo",
    "Command-X / C / V     Cut / Copy / Paste",
    "Command-F     Search",
    "Command-P     Print",
    "Option plus a menu mnemonic opens classic menu commands.",
    "Escape cancels an open menu or dialog.",
};

static HWND g_help_window;
static HWND g_help_previous_focus;

static LRESULT CALLBACK WBHelpWindowProc(HWND hwnd, UINT message,
                                         WPARAM wparam, LPARAM lparam) {
    (void)lparam;
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT client;
        RECT caption;
        HBRUSH face = CreateSolidBrush(RGB(192, 192, 192));
        HBRUSH navy = CreateSolidBrush(RGB(0, 0, 128));
        char title[128];
        SIZE extent;
        GetClientRect(hwnd, &client);
        FillRect(dc, &client, face);
        caption = client;
        caption.left += 3;
        caption.top += 3;
        caption.right -= 3;
        caption.bottom = caption.top + 22;
        FillRect(dc, &caption, navy);
        GetWindowTextA(hwnd, title, (int)sizeof(title));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        GetTextExtentPoint32A(dc, title, (int)strlen(title), &extent);
        TextOutA(dc, (caption.left + caption.right - extent.cx) / 2,
                 (caption.top + caption.bottom - extent.cy) / 2,
                 title, (int)strlen(title));
        DeleteObject(navy);
        DeleteObject(face);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wparam) == WB_HELP_CLOSE || LOWORD(wparam) == IDOK ||
            LOWORD(wparam) == IDCANCEL) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (g_help_window == hwnd) g_help_window = NULL;
        if (g_help_previous_focus != NULL &&
            IsWindow(g_help_previous_focus)) {
            SetFocus(g_help_previous_focus);
        }
        g_help_previous_focus = NULL;
        return 0;
    }
    return DefWindowProcA(hwnd, message, wparam, lparam);
}

static ATOM WBEnsureHelpClass(void) {
    static ATOM atom;
    WNDCLASSEXA cls;
    if (atom != 0) return atom;
    memset(&cls, 0, sizeof(cls));
    cls.cbSize = sizeof(cls);
    cls.lpfnWndProc = WBHelpWindowProc;
    cls.hInstance = GetModuleHandleA(NULL);
    cls.hCursor = LoadCursorA(NULL, IDC_ARROW);
    cls.hbrBackground = (HBRUSH)(uintptr_t)(COLOR_BTNFACE + 1);
    cls.lpszClassName = "OpusPortHelp";
    atom = RegisterClassExA(&cls);
    if (atom == 0 && GetLastError() == ERROR_CLASS_ALREADY_EXISTS) atom = 1;
    return atom;
}

int WBShowPortHelp(HWND owner, int topic) {
    const char *title;
    const char *const *lines;
    size_t line_count;
    RECT anchor;
    int width = 560;
    int height = 332;
    int x;
    int y;
    size_t i;
    HWND close_button;

    if (topic == WB_HELP_INDEX) {
        title = "Microsoft Word Help - Index";
        lines = g_index_lines;
        line_count = sizeof(g_index_lines) / sizeof(g_index_lines[0]);
    } else if (topic == WB_HELP_KEYBOARD) {
        title = "Microsoft Word Help - Keyboard";
        lines = g_keyboard_lines;
        line_count = sizeof(g_keyboard_lines) / sizeof(g_keyboard_lines[0]);
    } else {
        return 0;
    }
    if (WBEnsureHelpClass() == 0) return 0;

    if (g_help_window != NULL && IsWindow(g_help_window)) {
        DestroyWindow(g_help_window);
    }
    g_help_previous_focus = GetFocus();
    if (owner == NULL || !IsWindow(owner) || !GetWindowRect(owner, &anchor)) {
        SystemParametersInfoA(SPI_GETWORKAREA, 0, &anchor, 0);
    }
    x = anchor.left + ((anchor.right - anchor.left) - width) / 2;
    y = anchor.top + ((anchor.bottom - anchor.top) - height) / 2;
    g_help_window = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "OpusPortHelp", title,
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
        x, y, width, height, owner, NULL, GetModuleHandleA(NULL), NULL);
    if (g_help_window == NULL) return 0;

    for (i = 0; i < line_count; ++i) {
        CreateWindowExA(0, "STATIC", lines[i], WS_CHILD | WS_VISIBLE | SS_LEFT,
                        24, 34 + (int)i * 22, width - 48, 20,
                        g_help_window, NULL, GetModuleHandleA(NULL), NULL);
    }
    close_button = CreateWindowExA(
        0, "BUTTON", "Close", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
        BS_DEFPUSHBUTTON, width - 112, height - 50, 88, 26,
        g_help_window, (HMENU)(uintptr_t)WB_HELP_CLOSE,
        GetModuleHandleA(NULL), NULL);
    ShowWindow(g_help_window, SW_SHOW);
    UpdateWindow(g_help_window);
    if (close_button != NULL) SetFocus(close_button);
    return 1;
}
