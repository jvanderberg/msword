/*
 * Smoke test for the SDL2 backend core: headless window + GDI drawing +
 * text + screenshot, asserting the framebuffer is non-uniform.
 */

#include <execinfo.h>
#include <limits.h>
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
#include <wchar.h>

#include <windows.h>

#include "wb_internal.h"
#include "wb_spell.h"

/* Not (yet) declared in the shim windows.h; implemented in the backend. */
BOOL PatBlt(HDC hdc, int x, int y, int w, int h, DWORD rop);
BOOL TextOutA(HDC hdc, int x, int y, LPCSTR text, int count);
BOOL GetTextMetricsA(HDC hdc, TEXTMETRICA *tm);
BOOL GetInputState(void);
BOOL GetUpdateRect(HWND hwnd, RECT *rect, BOOL erase);
BOOL ValidateRect(HWND hwnd, const RECT *rect);
BOOL ScrollDC(HDC hdc, int dx, int dy, const RECT *scroll, const RECT *clip,
              HRGN update_rgn, RECT *update_rect);
int GetObject(HGDIOBJ object, int size, LPVOID out);

/* The real engine supplies this optional driver-state extension. Keep the
 * standalone backend link independent of engine objects. */
int OpusStatusLineSnapshot(int *values, int count) {
    if (values != NULL && count > 0) {
        memset(values, 0, (size_t)count * sizeof(*values));
    }
    return 0;
}

int OpusStatusLineSettled(void) {
    return 1;
}

void OpusStatusLineInputChanged(void) {
}

static int g_paint_count;
static int g_focus_gain_count;
static int g_focus_loss_count;
static int g_activate_gain_count;
static int g_activate_loss_count;
static int g_shift_down_count;
static int g_shift_up_count;
static int g_right_saw_shift;
static int g_ctrl_down_count;
static int g_ctrl_up_count;
static int g_z_saw_ctrl;
static WPARAM g_last_mouse_state;
static HWND g_enum_expected[3];
static int g_enum_seen[3];
static int g_enum_count;
static int g_hook_one_count;
static int g_hook_two_count;
static FARPROC g_hook_two_next;
static int g_edit_change_count;
static int g_move_count;
static int g_size_count;
static int g_show_count;
static int g_combo_selchange_count;
static int g_combo_selendok_count;
static int g_vscroll_count;
static int g_vscroll_code;
static HWND g_vscroll_source;
static int g_drop_open_count;
static char g_drop_open_path[PATH_MAX];
static int g_preview_close_count;

typedef struct STFontEnumState {
    int count;
    int saw_classic_alias;
    int saw_native_family;
} STFontEnumState;

static int CALLBACK STEnumFont(const void *logical_font,
                               const void *text_metric, DWORD type,
                               LPARAM context) {
    const LOGFONTA *lf = (const LOGFONTA *)logical_font;
    const TEXTMETRICA *tm = (const TEXTMETRICA *)text_metric;
    STFontEnumState *state = (STFontEnumState *)context;
    if (lf == NULL || tm == NULL || lf->lfFaceName[0] == '\0' ||
        (type & TRUETYPE_FONTTYPE) == 0 || tm->tmHeight <= 0) {
        return 0;
    }
    state->count++;
    if (strcasecmp(lf->lfFaceName, "Tms Rmn") == 0)
        state->saw_classic_alias = 1;
    if (strcasecmp(lf->lfFaceName, "Helvetica Neue") == 0)
        state->saw_native_family = 1;
    return 1;
}

static LRESULT CALLBACK HookOne(int code, WPARAM wp, LPARAM lp) {
    (void)code;
    (void)wp;
    (void)lp;
    g_hook_one_count++;
    return 11;
}

static LRESULT CALLBACK HookTwo(int code, WPARAM wp, LPARAM lp) {
    g_hook_two_count++;
    return DefHookProc(code, wp, lp, &g_hook_two_next) + 1;
}

static BOOL CALLBACK CountChild(HWND hwnd, LPARAM lp) {
    int i;
    (void)lp;
    g_enum_count++;
    for (i = 0; i < 3; ++i) {
        if (hwnd == g_enum_expected[i]) g_enum_seen[i]++;
    }
    return TRUE;
}

static BOOL CALLBACK StopAfterOneChild(HWND hwnd, LPARAM lp) {
    (void)hwnd;
    (*(int *)lp)++;
    return FALSE;
}

static LRESULT SelftestWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_OPUS_OPEN_DROPPED_FILE) {
        g_drop_open_count++;
        snprintf(g_drop_open_path, sizeof(g_drop_open_path), "%s",
                 (const char *)(LONG_PTR)lp);
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT r = {10, 10, 200, 60};
        FillRect(hdc, &r, (HBRUSH)GetStockObject(GRAY_BRUSH));
        EndPaint(hwnd, &ps);
        g_paint_count++;
        return 0;
    }
    if (msg == WM_SETFOCUS) {
        g_focus_gain_count++;
    } else if (msg == WM_KILLFOCUS) {
        g_focus_loss_count++;
    } else if (msg == WM_ACTIVATEAPP) {
        if (wp) {
            g_activate_gain_count++;
        } else {
            g_activate_loss_count++;
        }
    } else if (msg == WM_ACTIVATE && wp) {
        /* Word restores its document-pane focus while handling activation. */
        SetFocus(hwnd);
    } else if (msg == WM_KEYDOWN && wp == VK_SHIFT) {
        g_shift_down_count++;
    } else if (msg == WM_KEYUP && wp == VK_SHIFT) {
        g_shift_up_count++;
    } else if (msg == WM_KEYDOWN && wp == VK_CONTROL) {
        g_ctrl_down_count++;
    } else if (msg == WM_KEYUP && wp == VK_CONTROL) {
        g_ctrl_up_count++;
    } else if (msg == WM_KEYDOWN && wp == 'Z') {
        g_z_saw_ctrl = GetKeyState(VK_CONTROL) < 0;
    } else if (msg == WM_KEYDOWN && wp == VK_RIGHT) {
        g_right_saw_shift = GetKeyState(VK_SHIFT) < 0;
    } else if (msg == WM_LBUTTONDOWN || msg == WM_MOUSEMOVE) {
        g_last_mouse_state = wp;
    } else if (msg == WM_COMMAND && HIWORD(wp) == EN_CHANGE) {
        g_edit_change_count++;
    } else if (msg == WM_COMMAND && LOWORD(wp) == 901 &&
               HIWORD(wp) == CBN_SELCHANGE) {
        g_combo_selchange_count++;
    } else if (msg == WM_COMMAND && LOWORD(wp) == 901 &&
               HIWORD(wp) == CBN_SELENDOK) {
        g_combo_selendok_count++;
    } else if (msg == WM_MOVE) {
        g_move_count++;
    } else if (msg == WM_SIZE) {
        g_size_count++;
    } else if (msg == WM_SHOWWINDOW) {
        g_show_count++;
    } else if (msg == WM_VSCROLL) {
        g_vscroll_count++;
        g_vscroll_code = LOWORD(wp);
        g_vscroll_source = (HWND)(LONG_PTR)lp;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static LRESULT PreviewSelftestWndProc(HWND hwnd, UINT msg, WPARAM wp,
                                     LPARAM lp) {
    if (msg == WM_CLOSE) {
        g_preview_close_count++;
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void DrainMessages(void) {
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        DispatchMessageA(&msg);
    }
}

static void QueueSDLKey(Uint32 type, SDL_Keycode sym, SDL_Keymod mods) {
    SDL_Event event;
    memset(&event, 0, sizeof(event));
    event.type = type;
    event.key.type = type;
    event.key.keysym.sym = sym;
    event.key.keysym.mod = mods;
    WBHandleSDLEvent(&event);
}

static void SendSDLKey(Uint32 type, SDL_Keycode sym, SDL_Keymod mods) {
    QueueSDLKey(type, sym, mods);
    DrainMessages();
}

static void SendSDLFocus(Uint8 kind) {
    SDL_Event event;
    memset(&event, 0, sizeof(event));
    event.type = SDL_WINDOWEVENT;
    event.window.type = SDL_WINDOWEVENT;
    event.window.event = kind;
    WBHandleSDLEvent(&event);
    DrainMessages();
}

static void SendSDLResize(Uint8 kind, int width, int height) {
    SDL_Event event;
    memset(&event, 0, sizeof(event));
    event.type = SDL_WINDOWEVENT;
    event.window.type = SDL_WINDOWEVENT;
    event.window.event = kind;
    event.window.data1 = width;
    event.window.data2 = height;
    WBHandleSDLEvent(&event);
    DrainMessages();
}

static void SendSDLMouse(Uint32 type, int x, int y, Uint8 button) {
    SDL_Event event;
    memset(&event, 0, sizeof(event));
    event.type = type;
    if (type == SDL_MOUSEMOTION) {
        event.motion.type = type;
        event.motion.x = x;
        event.motion.y = y;
    } else {
        event.button.type = type;
        event.button.button = button;
        event.button.x = x;
        event.button.y = y;
    }
    WBHandleSDLEvent(&event);
    DrainMessages();
}

static void SendSDLWheel(int y, Uint32 direction) {
    SDL_Event event;
    memset(&event, 0, sizeof(event));
    event.type = SDL_MOUSEWHEEL;
    event.wheel.type = SDL_MOUSEWHEEL;
    event.wheel.y = y;
#if SDL_VERSION_ATLEAST(2, 0, 18)
    event.wheel.preciseY = (float)y;
#endif
    event.wheel.direction = direction;
    WBHandleSDLEvent(&event);
    DrainMessages();
}

static int Fail(const char *what) {
    fprintf(stderr, "wb_selftest: FAIL: %s\n", what);
    return 1;
}

int main(void) {
    signal(SIGSEGV, STCrash); signal(SIGBUS, STCrash); signal(SIGTRAP, STCrash);
    WNDCLASSEXA wc;
    HWND hwnd;
    HWND child1, child2, grandchild, owned;
    HDC hdc, mem;
    HBITMAP bmp;
    HPEN pen;
    HBRUSH brush;
    RECT r;
    SIZE sz;
    TEXTMETRICA tm;

    setenv("WORD_HEADLESS", "1", 1);

    /* The native checker is deterministic with an explicit en_US language.
     * Exercise its legacy result codes, packed suggestions, and per-run
     * ignore/change cache without modifying the user's learned-word list. */
    {
        char replacement[64];
        char suggestions[2048];
        WBSpellSessionBegin();
        if (WBSpellLookup("the", replacement, sizeof(replacement)) != 1 ||
            WBSpellLookup("qzxwplm", replacement, sizeof(replacement)) != 0)
            return Fail("NSSpellChecker lookup bridge");
        if (WBSpellSuggestions("teh", suggestions, sizeof(suggestions)) <= 1 ||
            strstr(suggestions, "the") == NULL)
            return Fail("NSSpellChecker suggestion bridge");
        if (!WBSpellCache(2, "qzxwplm", NULL) ||
            WBSpellLookup("qzxwplm", replacement, sizeof(replacement)) != 2)
            return Fail("NSSpellChecker ignore cache");
        if (!WBSpellCache(4, "teh", "the") ||
            WBSpellLookup("teh", replacement, sizeof(replacement)) != 4 ||
            strcmp(replacement, "the") != 0)
            return Fail("NSSpellChecker replacement cache");
        WBSpellSessionEnd();
    }

    /* GetTempFileName must advance even if the caller removes the file it
     * just created.  The Word 95 staging layer does exactly that before
     * replacing .TMP with .DOC; repeating a name turns a stale .DOC into an
     * unrecoverable retry loop. */
    {
        char first[MAX_PATH] = {0};
        char second[MAX_PATH] = {0};
        if (GetTempFileNameA("/tmp", "WBT", 0, first) == 0 ||
            unlink(first) != 0 ||
            GetTempFileNameA("/tmp", "WBT", 0, second) == 0 ||
            strcmp(first, second) == 0 || unlink(second) != 0) {
            return Fail("GetTempFileNameA advances after deletion");
        }
    }
    {
        char temp_path[MAX_PATH] = {0};
        char temp_file[MAX_PATH] = {0};
        DWORD length = GetTempPathA(sizeof(temp_path), temp_path);
        if (length == 0 || length >= 120)
            return Fail("Win16-safe DOS temporary path length");
        if (strncmp(temp_path, "C:\\", 3) != 0)
            return Fail("Win16-safe DOS temporary path flavor");
        if (GetTempFileNameA(temp_path, "WBT", 0, temp_file) == 0)
            return Fail("Win16-safe DOS temporary file creation");
        if (strncmp(temp_file, temp_path, length) != 0)
            return Fail("Win16-safe DOS temporary file prefix");
        if (!DeleteFileA(temp_file))
            return Fail("Win16-safe DOS temporary file cleanup");
    }
    {
        RECT framed = {10, 20, 110, 70};
        RECT dialog = {0, 0, 100, 40};
        RECT bordered = {0, 0, 10, 10};
        if (!AdjustWindowRect(&framed, WS_OVERLAPPEDWINDOW, TRUE) ||
            framed.left != 10 || framed.top != 20 ||
            framed.right != 110 || framed.bottom != 70) {
            return Fail("AdjustWindowRect backend identity geometry");
        }
        if (!AdjustWindowRectEx(&dialog, WS_POPUP | WS_CAPTION, FALSE,
                                WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE) ||
            dialog.left != 0 || dialog.top != 0 ||
            dialog.right != 100 || dialog.bottom != 40) {
            return Fail("AdjustWindowRectEx backend identity geometry");
        }
        if (!AdjustWindowRect(&bordered, WS_BORDER, FALSE) ||
            bordered.left != 0 || bordered.top != 0 ||
            bordered.right != 10 || bordered.bottom != 10 ||
            AdjustWindowRectEx(NULL, 0, FALSE, 0)) {
            return Fail("AdjustWindowRect border/null semantics");
        }
    }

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

    /* The single Cocoa close control must dismiss the full-client Preview
     * child before it is allowed to close the application window. */
    {
        HWND preview;
        SDL_Event event;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = PreviewSelftestWndProc;
        wc.lpszClassName = "OpusPrvw";
        wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
        if (!RegisterClassExA(&wc))
            return Fail("register preview close test class");
        preview = CreateWindowExA(0, "OpusPrvw", "", WS_CHILD | WS_VISIBLE,
                                  0, 0, 640, 480, hwnd, NULL, NULL, NULL);
        if (preview == NULL)
            return Fail("create preview close test window");
        memset(&event, 0, sizeof(event));
        event.type = SDL_QUIT;
        WBHandleSDLEvent(&event);
        DrainMessages();
        if (g_preview_close_count != 1 || !IsWindow(hwnd))
            return Fail("native close did not dismiss Preview first");
        DestroyWindow(preview);
    }

    /* Finder document drops arrive as owned SDL strings. The backend accepts
     * an existing .doc case-insensitively, canonicalizes it, activates Word,
     * and synchronously enters the same app-level open path as File Open.
     * Unsupported extensions must neither dispatch nor disturb the document. */
    {
        char doc_path[] = "/tmp/wb-drop-XXXXXX.DOC";
        char txt_path[] = "/tmp/wb-drop-XXXXXX.txt";
        char canonical[PATH_MAX];
        SDL_Event event;
        int doc_fd = mkstemps(doc_path, 4);
        int txt_fd = mkstemps(txt_path, 4);
        int was_headless = g_wb.headless;
        if (doc_fd < 0 || txt_fd < 0 ||
            write(doc_fd, "DOC", 3) != 3 || write(txt_fd, "TXT", 3) != 3 ||
            realpath(doc_path, canonical) == NULL) {
            if (doc_fd >= 0) close(doc_fd);
            if (txt_fd >= 0) close(txt_fd);
            unlink(doc_path);
            unlink(txt_path);
            return Fail("drop-file fixtures");
        }
        close(doc_fd);
        close(txt_fd);
        memset(&event, 0, sizeof(event));
        event.type = SDL_DROPFILE;
        event.drop.type = SDL_DROPFILE;
        event.drop.file = SDL_strdup(doc_path);
        g_wb.headless = 0; /* exercise the headed-only SDL event gate */
        WBHandleSDLEvent(&event);
        if (g_drop_open_count != 1 ||
            strcmp(g_drop_open_path, canonical) != 0 ||
            GetActiveWindow() != hwnd || GetFocus() != hwnd) {
            g_wb.headless = was_headless;
            unlink(doc_path);
            unlink(txt_path);
            return Fail("supported SDL document drop dispatch");
        }
        memset(&event, 0, sizeof(event));
        event.type = SDL_DROPFILE;
        event.drop.type = SDL_DROPFILE;
        event.drop.file = SDL_strdup(txt_path);
        WBHandleSDLEvent(&event);
        g_wb.headless = was_headless;
        unlink(doc_path);
        unlink(txt_path);
        if (g_drop_open_count != 1) {
            return Fail("unsupported SDL document drop rejection");
        }
        /* Keep this fixture from contributing focus transitions to the
         * dedicated SDL focus-loss accounting checks below. */
        SetFocus(NULL);
        g_focus_gain_count = 0;
        g_focus_loss_count = 0;
    }

    /* Combo dropdowns are owned popups.  A later-created document child may
     * cover the screen area below the closed field, but it must not occlude
     * the popup list.  Select the second row through the SDL mouse path and
     * verify both the stored selection and the Win32 notification sequence. */
    {
        HWND ribbon = CreateWindowExA(0, "OpusApp", "combo ribbon",
                                      WS_CHILD | WS_VISIBLE, 0, 80, 640, 24,
                                      hwnd, (HMENU)(INT_PTR)900, NULL, NULL);
        HWND combo = CreateWindowExA(0, "COMBOBOX", "",
                                     WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                     10, 0, 120, 100, ribbon,
                                     (HMENU)(INT_PTR)901, NULL, NULL);
        HWND document = CreateWindowExA(0, "OpusApp", "document cover",
                                        WS_CHILD | WS_VISIBLE, 0, 101,
                                        640, 300, hwnd,
                                        (HMENU)(INT_PTR)902, NULL, NULL);
        POINT item = {20, 128};
        HWND popup;
        char class_name[32] = {0};
        SDL_Surface *screen;
        Uint32 covered_before, popup_pixel, uncovered_after;
        int sample_x, sample_y;
        if (ribbon == NULL || combo == NULL || document == NULL ||
            SendMessageA(combo, CB_ADDSTRING, 0, (LPARAM)"First") != 0 ||
            SendMessageA(combo, CB_ADDSTRING, 0, (LPARAM)"Second") != 1) {
            return Fail("combo dropdown setup");
        }
        /* Establish a non-white backing pixel under the dropdown. Closing
         * the popup must expose/repaint this exact pixel, not retain any of
         * the list's white interior or border in the framebuffer. */
        UpdateWindow(document);
        screen = WBScreen();
        sample_x = 115 * g_wb.render_scale;
        sample_y = 128 * g_wb.render_scale;
        covered_before = *(((Uint32 *)((Uint8 *)screen->pixels +
                                        (size_t)sample_y * screen->pitch)) +
                           sample_x);
        SendSDLMouse(SDL_MOUSEBUTTONDOWN, 20, 85, SDL_BUTTON_LEFT);
        SendSDLMouse(SDL_MOUSEBUTTONUP, 20, 85, SDL_BUTTON_LEFT);
        popup = WindowFromPoint(item);
        popup_pixel = *(((Uint32 *)((Uint8 *)screen->pixels +
                                    (size_t)sample_y * screen->pitch)) +
                       sample_x);
        if (popup == NULL ||
            GetClassNameA(popup, class_name, (int)sizeof(class_name)) == 0 ||
            strcmp(class_name, "LISTBOX") != 0 ||
            popup_pixel == covered_before) {
            return Fail("combo dropdown remains above document pane");
        }
        SendSDLMouse(SDL_MOUSEBUTTONDOWN, item.x, item.y, SDL_BUTTON_LEFT);
        SendSDLMouse(SDL_MOUSEBUTTONUP, item.x, item.y, SDL_BUTTON_LEFT);
        uncovered_after = *(((Uint32 *)((Uint8 *)screen->pixels +
                                        (size_t)sample_y * screen->pitch)) +
                           sample_x);
        if (SendMessageA(combo, CB_GETCURSEL, 0, 0) != 1 ||
            g_combo_selchange_count != 1 || g_combo_selendok_count != 1) {
            return Fail("combo dropdown mouse selection notifications");
        }
        if (uncovered_after != covered_before) {
            return Fail("combo dropdown left pixels after close");
        }
        DestroyWindow(document);
        DestroyWindow(ribbon);
    }

    /* Editable empty combos must not create an unselectable popup and take
     * permanent mouse capture. Format > Tabs has exactly this state before
     * the paragraph contains its first explicit tab stop. */
    {
        HWND host = CreateWindowExA(0, "OpusApp", "empty combo host",
                                    WS_CHILD | WS_VISIBLE, 0, 80, 640, 40,
                                    hwnd, (HMENU)(INT_PTR)903, NULL, NULL);
        HWND combo = CreateWindowExA(0, "COMBOBOX", "",
                                     WS_CHILD | WS_VISIBLE | CBS_DROPDOWN,
                                     10, 0, 120, 100, host,
                                     (HMENU)(INT_PTR)904, NULL, NULL);
        if (host == NULL || combo == NULL ||
            SendMessageA(combo, CB_GETCOUNT, 0, 0) != 0) {
            return Fail("empty combo setup");
        }
        SendMessageA(combo, CB_SHOWDROPDOWN, TRUE, 0);
        if (GetCapture() != NULL) {
            return Fail("empty combo dropdown captured mouse");
        }
        DestroyWindow(host);
    }

    /* Word's document window uses custom OpusRSB children rather than
     * understanding WM_MOUSEWHEEL itself. */
    {
        WNDCLASSEXA scroll_class;
        HWND scroll;
        memset(&scroll_class, 0, sizeof(scroll_class));
        scroll_class.lpfnWndProc = DefWindowProcA;
        scroll_class.lpszClassName = "OpusRSB";
        if (!RegisterClassExA(&scroll_class)) {
            return Fail("register wheel-routing scrollbar class");
        }
        scroll = CreateWindowExA(0, "OpusRSB", "", WS_CHILD | WS_VISIBLE |
                                 SBS_VERT, 620, 0, 20, 400, hwnd, NULL,
                                 NULL, NULL);
        if (scroll == NULL) {
            return Fail("create wheel-routing scrollbar");
        }
        SendSDLMouse(SDL_MOUSEMOTION, 100, 100, 0);
        SendSDLWheel(-1, SDL_MOUSEWHEEL_NORMAL);
        if (g_vscroll_count != 3 || g_vscroll_code != SB_LINEDOWN ||
            g_vscroll_source != scroll) {
            return Fail("SDL wheel did not route through OpusRSB");
        }
        g_vscroll_count = 0;
        SendSDLWheel(1, SDL_MOUSEWHEEL_FLIPPED);
        if (g_vscroll_count != 3 || g_vscroll_code != SB_LINEDOWN) {
            return Fail("flipped SDL wheel direction was not normalized");
        }
        DestroyWindow(scroll);
    }

    if (SetWindowsHook(WH_MSGFILTER, (FARPROC)HookOne) != NULL) {
        return Fail("first SetWindowsHook did not return null predecessor");
    }
    g_hook_two_next = SetWindowsHook(WH_MSGFILTER, (FARPROC)HookTwo);
    if (g_hook_two_next != (FARPROC)HookOne ||
        WBDispatchHook(WH_MSGFILTER, MSGF_MENU, 7, 9) != 12 ||
        g_hook_one_count != 1 || g_hook_two_count != 1) {
        return Fail("legacy hook chain dispatch/DefHookProc");
    }
    if (CallNextHookEx((HANDLE)(FARPROC)HookTwo, MSGF_MENU, 0, 0) != 11 ||
        g_hook_one_count != 2) {
        return Fail("CallNextHookEx predecessor dispatch");
    }
    if (!UnhookWindowsHook(WH_MSGFILTER, (FARPROC)HookTwo) ||
        WBDispatchHook(WH_MSGFILTER, MSGF_MENU, 0, 0) != 11 ||
        !UnhookWindowsHook(WH_MSGFILTER, (FARPROC)HookOne) ||
        UnhookWindowsHook(WH_MSGFILTER, (FARPROC)HookOne)) {
        return Fail("UnhookWindowsHook chain removal");
    }

    child1 = CreateWindowExA(0, "OpusApp", "child1",
                             WS_CHILD | WS_VISIBLE, 10, 10, 100, 40,
                             hwnd, (HMENU)(INT_PTR)101, NULL, NULL);
    child2 = CreateWindowExA(0, "OpusApp", "child2",
                             WS_CHILD | WS_VISIBLE, 10, 60, 100, 40,
                             hwnd, (HMENU)(INT_PTR)102, NULL, NULL);
    grandchild = CreateWindowExA(0, "OpusApp", "grandchild",
                                 WS_CHILD | WS_VISIBLE, 2, 2, 30, 20,
                                 child1, (HMENU)(INT_PTR)103, NULL, NULL);
    owned = CreateWindowExA(0, "OpusApp", "owned", WS_POPUP | WS_VISIBLE,
                            200, 20, 80, 30, hwnd, NULL, NULL, NULL);
    if (child1 == NULL || child2 == NULL || grandchild == NULL ||
        owned == NULL) {
        return Fail("window traversal fixtures");
    }
    /* SDL_WINDOWEVENT_RESIZED is the interactive edge-drag notification;
     * SIZE_CHANGED may not arrive until release on macOS.  Exercise both
     * through the same layout/framebuffer path, temporarily lifting the
     * headless guard and restoring the golden dimensions afterwards. */
    {
        int sizes = g_size_count;
        int i;
        g_wb.headless = 0;
        SendSDLResize(SDL_WINDOWEVENT_RESIZED, 1100, 800);
        if (g_wb.screen_w != 1100 || g_wb.screen_h != 800 ||
            g_wb.screen->w != 1100 * g_wb.render_scale ||
            g_wb.screen->h != 800 * g_wb.render_scale ||
            g_size_count <= sizes) {
            return Fail("interactive SDL resize did not relayout live");
        }
        sizes = g_size_count;
        SendSDLResize(SDL_WINDOWEVENT_SIZE_CHANGED, 1100, 800);
        if (g_size_count != sizes) {
            return Fail("duplicate SDL resize relaid out unchanged geometry");
        }
        SendSDLResize(SDL_WINDOWEVENT_RESIZED, 1024, 768);
        g_wb.headless = 1;
        if (g_wb.screen_w != 1024 || g_wb.screen_h != 768 ||
            g_wb.screen->w != 1024 * g_wb.render_scale ||
            g_wb.screen->h != 768 * g_wb.render_scale) {
            return Fail("interactive SDL resize did not restore framebuffer");
        }
        /* A burst of per-pixel bottom-corner observations must be bounded by
         * display cadence, while retaining the exact release dimensions.
         * This policy test uses explicit ticks so it is deterministic. */
        sizes = g_size_count;
        g_wb.headless = 0;
        g_wb.live_resize_tick_valid = 0;
        if (!WBNoteLiveResize(1025, 769, 1000)) {
            return Fail("first live-resize observation was not relayed");
        }
        WBResizeScreen(1025, 769);
        for (i = 1; i < 33; ++i) {
            if (WBNoteLiveResize(1025 + i, 769 + i, 1000 + i)) {
                return Fail("live-resize burst exceeded display cadence");
            }
        }
        if (!WBNoteLiveResize(1058, 802, 1033) ||
            !WBIsLatestLiveResize(1058, 802) ||
            WBIsLatestLiveResize(1057, 801)) {
            return Fail("live-resize cadence/latest-size tracking");
        }
        WBResizeScreen(1058, 802);
        if (g_size_count != sizes + 2 || g_wb.screen_w != 1058 ||
            g_wb.screen_h != 802) {
            return Fail("live-resize burst relayout bound/release size");
        }
        WBResizeScreen(1024, 768);
        g_wb.headless = 1;
        g_wb.live_resize_w = 0;
        g_wb.live_resize_h = 0;
        g_wb.live_resize_tick_valid = 0;
    }
    {
        RECT update;
        int moves = g_move_count;
        int sizes = g_size_count;
        int shows = g_show_count;
        ValidateRect(child2, NULL);
        if (!MoveWindow(child2, 10, 60, 100, 40, FALSE) ||
            g_move_count != moves || g_size_count != sizes ||
            !MoveWindow(child2, 10, 60, 100, 40, TRUE) ||
            g_move_count != moves || g_size_count != sizes ||
            !GetUpdateRect(child2, &update, FALSE) ||
            ShowWindow(child2, SW_SHOW) != TRUE ||
            ShowWindow(child2, SW_SHOW) != TRUE || g_show_count != shows) {
            return Fail("unchanged move/show emitted geometry notifications");
        }
        ValidateRect(child2, NULL);
        if (!MoveWindow(child2, 11, 60, 100, 40, FALSE) ||
            g_move_count != moves + 1 || g_size_count != sizes + 1 ||
            !MoveWindow(child2, 10, 60, 100, 40, FALSE) ||
            g_move_count != moves + 2 || g_size_count != sizes + 2 ||
            ShowWindow(child2, SW_HIDE) != TRUE ||
            ShowWindow(child2, SW_HIDE) != FALSE ||
            ShowWindow(child2, SW_SHOW) != FALSE ||
            g_show_count != shows + 2) {
            return Fail("changed move/show lost geometry notifications");
        }
    }
    {
        RECT update;
        ValidateRect(child1, NULL);
        ValidateRect(grandchild, NULL);
        if (!SetWindowTextA(child1, "child1") ||
            GetUpdateRect(child1, &update, FALSE) ||
            GetUpdateRect(grandchild, &update, FALSE)) {
            return Fail("unchanged child title invalidated window family");
        }
        if (!SetWindowTextA(child1, "renamed") ||
            !GetUpdateRect(child1, &update, FALSE) ||
            !GetUpdateRect(grandchild, &update, FALSE) ||
            !SetWindowTextA(child1, "child1")) {
            return Fail("changed child title did not invalidate window family");
        }
    }
    {
        HWND edit = CreateWindowExA(0, "EDIT", "abc", WS_CHILD | WS_VISIBLE,
                                    120, 10, 120, 20, hwnd,
                                    (HMENU)(INT_PTR)104, NULL, NULL);
        char text[32] = {0};
        DWORD start = 0, end = 0;
        if (edit == NULL) return Fail("EDIT creation");
        SendMessageA(edit, EM_SETSEL, 0, (LPARAM)-1);
        SendMessageA(edit, WM_CHAR, 'Z', 0);
        SendMessageA(edit, WM_CHAR, 'q', 0);
        SendMessageA(edit, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
        SendMessageA(edit, WM_CHAR, '\b', 0);
        SendMessageA(edit, EM_LIMITTEXT, 3, 0);
        SendMessageA(edit, WM_CHAR, 'x', 0);
        SendMessageA(edit, WM_CHAR, 'y', 0);
        GetWindowTextA(edit, text, sizeof(text));
        if (strcmp(text, "Zxy") != 0 || start != 2 || end != 2 ||
            g_edit_change_count != 5) {
            return Fail("EDIT selection/text/limit/change semantics");
        }
        DestroyWindow(edit);
    }
    if (GetWindow(hwnd, GW_CHILD) != child2 ||
        GetWindow(child2, GW_HWNDNEXT) != child1 ||
        GetWindow(child1, GW_HWNDPREV) != child2 ||
        GetWindow(child1, GW_CHILD) != grandchild ||
        GetWindow(owned, GW_OWNER) != hwnd ||
        GetWindow(child1, GW_OWNER) != NULL) {
        return Fail("GetWindow child/sibling/owner semantics");
    }
    if (GetWindow(child1, GW_HWNDFIRST) != child2 ||
        GetWindow(child2, GW_HWNDLAST) != child1) {
        return Fail("GetWindow first/last sibling semantics");
    }
    if (GetTopWindow(hwnd) != child2 ||
        GetTopWindow(child1) != grandchild ||
        GetTopWindow(grandchild) != NULL || GetTopWindow(NULL) != owned) {
        return Fail("GetTopWindow child/top-level z-order semantics");
    }
    if (!BringWindowToTop(child1) ||
        GetWindow(child1, GW_HWNDNEXT) != child2 ||
        GetWindow(child2, GW_HWNDPREV) != child1 ||
        GetWindow(child1, GW_CHILD) != grandchild ||
        GetTopWindow(hwnd) != child1 ||
        WBHitTest(13, 13) != WBWindowFromHandle(grandchild) ||
        BringWindowToTop((HWND)(uintptr_t)0x1234)) {
        return Fail("BringWindowToTop z-order/window-family semantics");
    }
    if (!MessageBeep(MB_OK) || !MessageBeep(MB_ICONEXCLAMATION)) {
        return Fail("MessageBeep nonblocking notification semantics");
    }
    {
        wchar_t class_name[16];
        if (GetClassNameW(child1, class_name, 16) != 7 ||
            wcscmp(class_name, L"OpusApp") != 0 ||
            FindWindowA("opusapp", "word selftest") != hwnd ||
            FindWindowA(NULL, "owned") != owned ||
            FindWindowA("missing", NULL) != NULL) {
            return Fail("GetClassNameW/FindWindowA semantics");
        }
        if (FindWindowExW(hwnd, NULL, L"OpusApp", NULL) != child2 ||
            FindWindowExW(hwnd, child2, L"opusapp", NULL) != child1 ||
            FindWindowExW(hwnd, child1, NULL, NULL) != NULL ||
            FindWindowExW(NULL, hwnd, L"OpusApp", L"owned") != owned) {
            return Fail("FindWindowExW child/after/top-level semantics");
        }
    }
    g_enum_expected[0] = child1;
    g_enum_expected[1] = child2;
    g_enum_expected[2] = grandchild;
    if (!EnumChildWindows(hwnd, CountChild, 0) || g_enum_count != 3 ||
        g_enum_seen[0] != 1 || g_enum_seen[1] != 1 ||
        g_enum_seen[2] != 1) {
        return Fail("EnumChildWindows recursive traversal");
    }
    {
        int stopped = 0;
        if (EnumChildWindows(hwnd, StopAfterOneChild, (LPARAM)&stopped) ||
            stopped != 1) {
            return Fail("EnumChildWindows callback cancellation");
        }
    }

    /* A fully covered sibling retains its update region without painting
     * through the top window. Raising it exposes and paints that same region;
     * hit testing follows the identical z-order transition. */
    {
        HWND lower = CreateWindowExA(0, "OpusApp", "lower-covered",
                                     WS_CHILD | WS_VISIBLE,
                                     500, 400, 80, 40, hwnd,
                                     (HMENU)(INT_PTR)110, NULL, NULL);
        HWND upper = CreateWindowExA(0, "OpusApp", "upper-cover",
                                     WS_CHILD | WS_VISIBLE,
                                     500, 400, 80, 40, hwnd,
                                     (HMENU)(INT_PTR)111, NULL, NULL);
        RECT client = {0, 0, 80, 40};
        RECT pending;
        HDC upper_dc;
        SDL_Surface *screen = WBScreen();
        Uint32 white = SDL_MapRGB(screen->format, 255, 255, 255);
        Uint32 gray = SDL_MapRGB(screen->format, 128, 128, 128);
        ValidateRect(lower, NULL);
        ValidateRect(upper, NULL);
        upper_dc = GetDC(upper);
        FillRect(upper_dc, &client, (HBRUSH)GetStockObject(WHITE_BRUSH));
        ReleaseDC(upper, upper_dc);
        if (!InvalidateRect(lower, NULL, TRUE) ||
            !WBWindowFullyOccluded(WBWindowFromHandle(lower)) ||
            !UpdateWindow(lower) ||
            !GetUpdateRect(lower, &pending, FALSE) ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 415 * screen->pitch)) +
              515) != white ||
            WBHitTest(515, 415) != WBWindowFromHandle(upper)) {
            return Fail("covered sibling painted through top window");
        }
        if (!BringWindowToTop(lower) ||
            WBWindowFullyOccluded(WBWindowFromHandle(lower)) ||
            !UpdateWindow(lower) ||
            GetUpdateRect(lower, &pending, FALSE) ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 415 * screen->pitch)) +
              515) != gray ||
            WBHitTest(515, 415) != WBWindowFromHandle(lower)) {
            return Fail("covered sibling exposure paint/z-order");
        }
        {
            HWND cover = CreateWindowExA(0, "OpusApp", "destroy-cover",
                                         WS_CHILD | WS_VISIBLE,
                                         500, 400, 80, 40, hwnd,
                                         (HMENU)(INT_PTR)114, NULL, NULL);
            HDC cover_dc;
            if (cover == NULL) return Fail("destroy exposure fixture");
            cover_dc = GetDC(cover);
            FillRect(cover_dc, &client,
                     (HBRUSH)GetStockObject(WHITE_BRUSH));
            ReleaseDC(cover, cover_dc);
            if (!DestroyWindow(cover) || !UpdateWindow(lower) ||
                *(((Uint32 *)((Uint8 *)screen->pixels +
                              415 * screen->pitch)) + 515) != gray ||
                WBHitTest(515, 415) != WBWindowFromHandle(lower)) {
                return Fail("destroyed sibling exposure repaint");
            }
        }
        {
            HWND cover = CreateWindowExA(0, "OpusApp", "hidden-cover",
                                         WS_CHILD | WS_VISIBLE,
                                         500, 400, 80, 40, hwnd,
                                         (HMENU)(INT_PTR)115, NULL, NULL);
            HDC cover_dc;
            if (cover == NULL) return Fail("hide exposure fixture");
            cover_dc = GetDC(cover);
            FillRect(cover_dc, &client,
                     (HBRUSH)GetStockObject(WHITE_BRUSH));
            ReleaseDC(cover, cover_dc);
            if (!ShowWindow(cover, SW_HIDE) || !UpdateWindow(lower) ||
                *(((Uint32 *)((Uint8 *)screen->pixels +
                              415 * screen->pitch)) + 515) != gray) {
                return Fail("hidden sibling exposure repaint");
            }
            DestroyWindow(cover);
        }
        DestroyWindow(lower);
        DestroyWindow(upper);
    }
    {
        HWND lower = CreateWindowExA(0, "OpusApp", "lower-partial",
                                     WS_CHILD | WS_VISIBLE,
                                     600, 400, 80, 40, hwnd,
                                     (HMENU)(INT_PTR)112, NULL, NULL);
        HWND upper = CreateWindowExA(0, "OpusApp", "upper-partial",
                                     WS_CHILD | WS_VISIBLE,
                                     640, 400, 80, 40, hwnd,
                                     (HMENU)(INT_PTR)113, NULL, NULL);
        RECT pending;
        ValidateRect(lower, NULL);
        ValidateRect(upper, NULL);
        if (!InvalidateRect(lower, NULL, TRUE) ||
            WBWindowFullyOccluded(WBWindowFromHandle(lower)) ||
            !UpdateWindow(lower) ||
            GetUpdateRect(lower, &pending, FALSE)) {
            return Fail("partial sibling overlap suppressed visible paint");
        }
        DestroyWindow(lower);
        DestroyWindow(upper);
    }

    g_paint_count = 0;
    InvalidateRect(hwnd, NULL, TRUE);
    UpdateWindow(hwnd); /* synchronously delivers WM_PAINT */
    if (g_paint_count != 1) {
        return Fail("UpdateWindow did not deliver WM_PAINT");
    }
    /* Word queries its update rectangle with erase=TRUE, redraws through its
     * own display cache, then validates without BeginPaint. The background
     * erase must therefore happen during GetUpdateRect, before ValidateRect
     * clears the pending update. */
    {
        RECT dirty = {400, 10, 450, 30};
        RECT update;
        HDC erase_dc = GetDC(hwnd);
        SDL_Surface *screen = WBScreen();
        Uint32 white = SDL_MapRGB(screen->format, 255, 255, 255);
        if (erase_dc == NULL) {
            return Fail("GetUpdateRect erase setup DC");
        }
        FillRect(erase_dc, &dirty, (HBRUSH)GetStockObject(BLACK_BRUSH));
        ReleaseDC(hwnd, erase_dc);
        if (!InvalidateRect(hwnd, &dirty, TRUE) ||
            !GetUpdateRect(hwnd, &update, TRUE) ||
            update.left != dirty.left || update.top != dirty.top ||
            update.right != dirty.right || update.bottom != dirty.bottom ||
            *(((Uint32 *)((Uint8 *)screen->pixels +
                          (size_t)dirty.top * screen->pitch)) + dirty.left) !=
                white ||
            !ValidateRect(hwnd, NULL) || GetUpdateRect(hwnd, &update, FALSE)) {
            return Fail("GetUpdateRect erase-before-validate semantics");
        }
    }
    {
        MSG pending;
        const UINT wake_message = WM_USER + 91;
        if (!PostMessageA(hwnd, wake_message, 17, 23) || !WaitMessage() ||
            !PeekMessageA(&pending, hwnd, wake_message, wake_message,
                          PM_NOREMOVE) ||
            pending.wParam != 17 || pending.lParam != 23 ||
            !PeekMessageA(&pending, hwnd, wake_message, wake_message,
                          PM_REMOVE)) {
            return Fail("WaitMessage wake/preserve semantics");
        }
    }
    SendSDLFocus(SDL_WINDOWEVENT_MINIMIZED);
    if (!IsIconic(hwnd)) {
        return Fail("IsIconic missed SDL minimized state");
    }
    SendSDLFocus(SDL_WINDOWEVENT_RESTORED);
    if (IsIconic(hwnd)) {
        return Fail("IsIconic remained set after SDL restore");
    }

    /* Physical-key path: modifiers are queue-synchronous, survive a focus
     * round trip when SDL reports them held on regain, and precede the arrow
     * that consumes GetKeyState.  Repeated same-state keys must not enqueue
     * redundant Shift transitions (important for responsiveness). */
    SetFocus(hwnd);
    SendSDLKey(SDL_KEYDOWN, SDLK_LSHIFT, KMOD_LSHIFT);
    if (GetKeyState(VK_SHIFT) >= 0 || g_shift_down_count != 1) {
        return Fail("SDL Shift down did not update queued key state");
    }
    SendSDLFocus(SDL_WINDOWEVENT_FOCUS_LOST);
    if (GetFocus() != NULL || GetKeyState(VK_SHIFT) < 0 ||
        g_focus_loss_count != 1 || g_activate_loss_count != 1) {
        return Fail("SDL focus loss did not clear focus/modifier state");
    }
    SDL_SetModState(KMOD_LSHIFT);
    SendSDLFocus(SDL_WINDOWEVENT_FOCUS_GAINED);
    if (GetFocus() != hwnd || GetKeyState(VK_SHIFT) >= 0 ||
        g_focus_gain_count < 2 || g_activate_gain_count != 1) {
        return Fail("SDL focus gain did not restore focus/modifier state");
    }
    QueueSDLKey(SDL_KEYDOWN, SDLK_RIGHT, KMOD_LSHIFT);
    if (!GetInputState()) {
        return Fail("GetInputState missed queued physical key input");
    }
    DrainMessages();
    SendSDLKey(SDL_KEYUP, SDLK_RIGHT, KMOD_LSHIFT);
    if (!g_right_saw_shift || g_shift_down_count != 2) {
        return Fail("Shift+Right ordering or modifier de-duplication");
    }
    SendSDLKey(SDL_KEYUP, SDLK_LSHIFT, KMOD_NONE);
    SDL_SetModState(KMOD_NONE);
    if (GetKeyState(VK_SHIFT) < 0 || g_shift_up_count != 2) {
        return Fail("SDL Shift up did not clear queued key state");
    }
    /* macOS Command is Word's application accelerator modifier.  Exercise
     * the physical SDL path (not merely the JSON driver's logical Ctrl)
     * and prove the modifier reaches the queue before Command-Z. */
    SendSDLKey(SDL_KEYDOWN, SDLK_LGUI, KMOD_LGUI);
    SendSDLKey(SDL_KEYDOWN, SDLK_z, KMOD_LGUI);
    SendSDLKey(SDL_KEYUP, SDLK_z, KMOD_LGUI);
    SendSDLKey(SDL_KEYUP, SDLK_LGUI, KMOD_NONE);
    if (!g_z_saw_ctrl || g_ctrl_down_count != 1 || g_ctrl_up_count != 1 ||
        GetKeyState(VK_CONTROL) < 0) {
        return Fail("SDL Command-Z did not map to queued Ctrl-Z");
    }
    SendSDLMouse(SDL_MOUSEBUTTONDOWN, 100, 100, SDL_BUTTON_LEFT);
    if ((g_last_mouse_state & MK_SHIFT) != 0 ||
        (g_last_mouse_state & MK_LBUTTON) == 0) {
        return Fail("released Shift leaked into unshifted mouse down");
    }
    SendSDLMouse(SDL_MOUSEMOTION, 120, 100, 0);
    if ((g_last_mouse_state & MK_SHIFT) != 0 ||
        (g_last_mouse_state & MK_LBUTTON) == 0) {
        return Fail("released Shift leaked into unshifted mouse drag");
    }
    {
        POINT cursor;
        if (!GetCursorPos(&cursor) || cursor.x != 120 || cursor.y != 100) {
            return Fail("GetCursorPos missed physical/synthetic mouse move");
        }
        if (WindowFromPoint(cursor) != hwnd) {
            return Fail("WindowFromPoint missed visible window under cursor");
        }
        if (!SetCursorPos(140, 110) || !GetCursorPos(&cursor) ||
            cursor.x != 140 || cursor.y != 110) {
            return Fail("SetCursorPos/GetCursorPos round trip");
        }
    }
    SendSDLMouse(SDL_MOUSEBUTTONUP, 120, 100, SDL_BUTTON_LEFT);

    hdc = GetDC(hwnd);
    if (hdc == NULL) {
        return Fail("GetDC");
    }
    if (SetMapperFlags(hdc, ASPECT_FILTERING) != 0 ||
        SetMapperFlags(hdc, 0) != ASPECT_FILTERING ||
        SetMapperFlags(NULL, ASPECT_FILTERING) != (DWORD)~0u) {
        return Fail("SetMapperFlags DC state/previous value");
    }

    /* ScrollDC's scroll rectangle bounds the source, not the destination.
     * Word's PageDown moves a short line-sized band from the bottom of its
     * larger clip rectangle to the top, so the displacement legitimately
     * exceeds the source height. */
    {
        RECT source = {550, 420, 570, 430};
        RECT destination = {550, 340, 570, 350};
        RECT clip = {540, 330, 580, 440};
        SDL_Surface *screen = WBScreen();
        Uint32 black = SDL_MapRGB(screen->format, 0, 0, 0);
        FillRect(hdc, &destination, (HBRUSH)GetStockObject(WHITE_BRUSH));
        FillRect(hdc, &source, (HBRUSH)GetStockObject(BLACK_BRUSH));
        if (!ScrollDC(hdc, 0, -80, &source, &clip, NULL, NULL) ||
            *(((Uint32 *)((Uint8 *)screen->pixels +
                          (size_t)destination.top * screen->pitch)) +
              destination.left) != black) {
            return Fail("ScrollDC far source-to-destination displacement");
        }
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
    {
        SDL_Surface *screen = WBScreen();
        Uint32 pixel = *((Uint32 *)((Uint8 *)screen->pixels +
                                    (size_t)100 * screen->pitch) + 430);
        if ((pixel & screen->format->Amask) != screen->format->Amask) {
            return Fail("DSTINVERT made headed framebuffer transparent");
        }
    }

    /* CreatePatternBrush owns a bitmap snapshot. Word deletes its temporary
     * dither bitmap immediately, then uses the brush while painting ribbon
     * toggles. Verify both the source lifetime and the copied pixels. */
    {
        const BYTE pattern_bits[4] = {0x80, 0, 0x40, 0};
        HBITMAP pattern_bitmap = CreateBitmap(2, 2, 1, 1, pattern_bits);
        HBRUSH pattern_brush = CreatePatternBrush(pattern_bitmap);
        HGDIOBJ old_brush;
        SDL_Surface *screen = WBScreen();
        Uint32 white = SDL_MapRGB(screen->format, 255, 255, 255);
        Uint32 black = SDL_MapRGB(screen->format, 0, 0, 0);
        if (pattern_bitmap == NULL || pattern_brush == NULL ||
            !DeleteObject(pattern_bitmap)) {
            return Fail("CreatePatternBrush source lifetime setup");
        }
        old_brush = SelectObject(hdc, pattern_brush);
        if (!PatBlt(hdc, 600, 100, 2, 2, PATCOPY) ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 100 * screen->pitch)) +
              600) != white ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 100 * screen->pitch)) +
              601) != black ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 101 * screen->pitch)) +
              600) != black ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 101 * screen->pitch)) +
              601) != white) {
            return Fail("CreatePatternBrush copied pattern pixels");
        }
        SelectObject(hdc, old_brush);
        DeleteObject(pattern_brush);
    }

    pen = CreatePen(PS_SOLID, 1, RGB(200, 0, 0));
    SelectObject(hdc, pen);
    MoveToEx(hdc, 20, 220, NULL);
    LineTo(hdc, 620, 220);
    LineTo(hdc, 620, 300);
    Rectangle(hdc, 20, 240, 200, 320);

    /* Resource icons are backend-owned, safely destroyable handles with
     * transparent drawing. LoadIcon is shared; LoadImage(IMAGE_ICON) is not. */
    {
        HICON shared1 = LoadIcon(NULL, IDI_APPLICATION);
        HICON shared2 = LoadIconA(NULL, IDI_APPLICATION);
        HICON owned = (HICON)LoadImage(NULL, MAKEINTRESOURCE(302), IMAGE_ICON,
                                      16, 16, LR_DEFAULTCOLOR);
        SDL_Surface *screen = WBScreen();
        RECT icon_bg = {540, 230, 580, 270};
        HBRUSH blue = CreateSolidBrush(RGB(0, 0, 128));
        Uint32 blue_pixel = SDL_MapRGB(screen->format, 0, 0, 128);
        Uint32 black_pixel = SDL_MapRGB(screen->format, 0, 0, 0);
        FillRect(hdc, &icon_bg, blue);
        DeleteObject(blue);
        if (shared1 == NULL || shared1 != shared2 || owned == NULL ||
            !DestroyIcon(shared1) ||
            !DrawIconEx(hdc, 550, 240, shared2, 16, 16, 0, NULL,
                        DI_NORMAL) ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 240 * screen->pitch)) +
              550) != blue_pixel ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 242 * screen->pitch)) +
              553) != black_pixel ||
            !DestroyIcon(owned) || DestroyIcon(owned)) {
            return Fail("icon handle ownership/transparency/drawing");
        }
        {
            HBITMAP toolbar = (HBITMAP)LoadImage(
                NULL, MAKEINTRESOURCE(201), IMAGE_BITMAP, 0, 0,
                LR_CREATEDIBSECTION);
            BITMAP dimensions;
            if (toolbar == NULL ||
                GetObject(toolbar, sizeof(dimensions), &dimensions) !=
                    sizeof(dimensions) ||
                dimensions.bmWidth != 340 || dimensions.bmHeight != 20 ||
                LoadImage(NULL, MAKEINTRESOURCE(999), IMAGE_BITMAP, 0, 0,
                          LR_CREATEDIBSECTION) != NULL) {
                return Fail("embedded toolbar bitmap resource");
            }
            DeleteObject(toolbar);
        }
    }

    /* The engine's compiled ribbon/ruler resources use Win3's 12-byte
     * BITMAPCOREINFO form. Verify its RGBTRIPLE palette, packed 4-bpp
     * pixels, DWORD row padding, and bottom-up scanline orientation. */
    {
        struct {
            BITMAPCOREHEADER header;
            RGBTRIPLE palette[2];
        } info = {
            {sizeof(BITMAPCOREHEADER), 2, 2, 1, 4},
            {{0, 0, 0}, {0, 0, 255}}
        };
        const BYTE bits[8] = {
            0x01, 0, 0, 0, /* bottom: black, red */
            0x10, 0, 0, 0  /* top: red, black */
        };
        HBITMAP bitmap = CreateDIBitmap(
            hdc, &info.header, CBM_INIT, bits, &info, DIB_RGB_COLORS);
        WBGdiObj *object = WBObjFromHandle((HGDIOBJ)bitmap);
        SDL_Surface *surface = object != NULL ? object->surface : NULL;
        BITMAP dimensions;
        Uint32 black;
        Uint32 red;
        if (surface == NULL) {
            return Fail("CreateDIBitmap core resource handle");
        }
        black = SDL_MapRGB(surface->format, 0, 0, 0);
        red = SDL_MapRGB(surface->format, 255, 0, 0);
        if (GetObject(bitmap, sizeof(dimensions), &dimensions) !=
                sizeof(dimensions) ||
            dimensions.bmWidth != 2 || dimensions.bmHeight != 2 ||
            *(((Uint32 *)surface->pixels) + 0) != red ||
            *(((Uint32 *)surface->pixels) + 1) != black ||
            *(((Uint32 *)((Uint8 *)surface->pixels + surface->pitch)) + 0) !=
                black ||
            *(((Uint32 *)((Uint8 *)surface->pixels + surface->pitch)) + 1) !=
                red) {
            return Fail("CreateDIBitmap core palette/orientation");
        }
        DeleteObject(bitmap);
    }

    /* DrawEdge must paint its two independent 3-D layers and respect a
     * partial side mask; Word uses both forms for ruler/chrome separators. */
    {
        SDL_Surface *screen = WBScreen();
        RECT edge_rect = {220, 240, 300, 300};
        RECT separator = {310, 240, 390, 300};
        Uint32 white = SDL_MapRGB(screen->format, 255, 255, 255);
        Uint32 black = SDL_MapRGB(screen->format, 0, 0, 0);
        Uint32 gray = SDL_MapRGB(screen->format, 128, 128, 128);
        if (!DrawEdge(hdc, &edge_rect, EDGE_RAISED, BF_RECT) ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 240 * screen->pitch)) +
              220) != white ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 299 * screen->pitch)) +
              299) != black ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 298 * screen->pitch)) +
              298) != gray) {
            return Fail("DrawEdge raised border colors/layers");
        }
        FillRect(hdc, &separator, GetSysColorBrush(COLOR_BTNFACE));
        if (!DrawEdge(hdc, &separator, EDGE_SUNKEN, BF_TOP | BF_BOTTOM) ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 240 * screen->pitch)) +
              330) != black ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 299 * screen->pitch)) +
              330) != white ||
            *(((Uint32 *)((Uint8 *)screen->pixels + 270 * screen->pitch)) +
              310) != SDL_MapRGB(screen->format, 192, 192, 192)) {
            return Fail("DrawEdge partial side mask");
        }
    }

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
        tm.tmAveCharWidth <= 0 ||
        tm.tmHeight != tm.tmAscent + tm.tmDescent) {
        return Fail("GetTextMetricsA");
    }
    {
        LOGFONTA lf;
        HFONT times, arial;
        HGDIOBJ old_font;
        SIZE times_size, arial_size;
        TEXTMETRICA times_tm;
        memset(&lf, 0, sizeof(lf));
        lf.lfHeight = -10;
        lf.lfWeight = FW_NORMAL;
        lf.lfPitchAndFamily = VARIABLE_PITCH | FF_ROMAN;
        strcpy(lf.lfFaceName, "Tms Rmn");
        times = CreateFontIndirectA(&lf);
        strcpy(lf.lfFaceName, "Arial");
        arial = CreateFontIndirectA(&lf);
        old_font = SelectObject(hdc, times);
        if (DeleteObject(times)) {
            return Fail("DeleteObject accepted selected font");
        }
        if (!GetTextMetricsA(hdc, &times_tm) ||
            times_tm.tmHeight != times_tm.tmAscent + times_tm.tmDescent ||
            times_tm.tmHeight < 10 ||
            !GetTextExtentPoint32A(hdc, "iiiWWW", 6, &times_size)) {
            return Fail("Times font metrics");
        }
        {
            int saved = SaveDC(hdc);
            SelectObject(hdc, arial);
            if (saved == 0 || DeleteObject(times) || !RestoreDC(hdc, saved)) {
                return Fail("DeleteObject accepted font in saved DC state");
            }
        }
        SelectObject(hdc, arial);
        if (DeleteObject(arial)) {
            return Fail("DeleteObject accepted selected replacement font");
        }
        if (!GetTextExtentPoint32A(hdc, "iiiWWW", 6, &arial_size) ||
            times_size.cx == arial_size.cx) {
            return Fail("logical font family mapping");
        }
        SelectObject(hdc, old_font);
        if (!DeleteObject(times) || !DeleteObject(arial)) {
            return Fail("DeleteObject rejected deselected fonts");
        }
    }
    {
        STFontEnumState fonts = {0};
        LOGFONTA lf;
        HFONT native;
        WBGdiObj *native_object;
        TTF_Font *resolved;
        const char *resolved_family;
        if (!EnumFontsA(hdc, NULL, STEnumFont, (LPARAM)&fonts) ||
            fonts.count <= 9 || !fonts.saw_classic_alias ||
            !fonts.saw_native_family) {
            return Fail("installed macOS font family enumeration");
        }
        memset(&lf, 0, sizeof(lf));
        lf.lfHeight = -14;
        lf.lfWeight = FW_BOLD;
        strcpy(lf.lfFaceName, "Helvetica Neue");
        native = CreateFontIndirectA(&lf);
        native_object = WBObjFromHandle((HGDIOBJ)native);
        resolved = WBResolveFont(native_object);
        resolved_family = resolved != NULL ? TTF_FontFaceFamilyName(resolved)
                                           : NULL;
        if (native == NULL || resolved_family == NULL ||
            strcasecmp(resolved_family, "Helvetica Neue") != 0) {
            return Fail("native LOGFONT family/style resolution");
        }
        if (!DeleteObject(native)) {
            return Fail("native font cleanup");
        }
    }
    {
        LOGFONTA lf;
        int height;
        memset(&lf, 0, sizeof(lf));
        lf.lfWeight = FW_NORMAL;
        strcpy(lf.lfFaceName, "Tms Rmn");
        /* Cross the font cache's initial capacity.  Each variant must remain
         * owned and reusable; the old fixed 32-entry cache leaked every
         * overflow font and eventually made TTF_OpenFont fail. */
        for (height = 6; height < 54; ++height) {
            HFONT font;
            HGDIOBJ previous;
            lf.lfHeight = -height;
            font = CreateFontIndirectA(&lf);
            previous = SelectObject(hdc, font);
            if (font == NULL || previous == NULL ||
                !GetTextMetricsA(hdc, &tm) || tm.tmHeight <= 0) {
                return Fail("growing font cache");
            }
            SelectObject(hdc, previous);
            if (!DeleteObject(font)) {
                return Fail("font-cache probe cleanup");
            }
        }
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

    /* A 1x/headless framebuffer can still be presented to a larger target;
     * this covers fallback/non-Retina scaling and caret geometry. */
    {
        SDL_Surface *source = WBScreen();
        SDL_Surface *retina = SDL_CreateRGBSurfaceWithFormat(
            0, source->w * 2, source->h * 2, 32, SDL_PIXELFORMAT_RGBA32);
        SDL_Surface *retina_caret = SDL_CreateRGBSurfaceWithFormat(
            0, source->w * 2, source->h * 2, 32, SDL_PIXELFORMAT_RGBA32);
        const int sample_x = 700, sample_y = 500;
        const int caret_x = 710, caret_y = 510;
        Uint32 marker = SDL_MapRGB(source->format, 17, 83, 219);
        Uint32 before;
        int dx, dy;
        if (retina == NULL || retina_caret == NULL) {
            if (retina != NULL) SDL_FreeSurface(retina);
            if (retina_caret != NULL) SDL_FreeSurface(retina_caret);
            return Fail("Retina presentation surface allocation");
        }
        before = *(((Uint32 *)((Uint8 *)source->pixels +
                               (size_t)sample_y * source->pitch)) + sample_x);
        *(((Uint32 *)((Uint8 *)source->pixels +
                      (size_t)sample_y * source->pitch)) + sample_x) = marker;
        if (!WBPresentToSurface(retina, 0) ||
            source->w != 1024 || source->h != 768) {
            SDL_FreeSurface(retina);
            SDL_FreeSurface(retina_caret);
            return Fail("Retina logical framebuffer stability");
        }
        for (dy = 0; dy < 2; ++dy) {
            for (dx = 0; dx < 2; ++dx) {
                Uint32 actual =
                    *(((Uint32 *)((Uint8 *)retina->pixels +
                                  (size_t)(sample_y * 2 + dy) * retina->pitch)) +
                      sample_x * 2 + dx);
                if (actual != marker) {
                    SDL_FreeSurface(retina);
                    SDL_FreeSurface(retina_caret);
                    return Fail("Retina 2x framebuffer presentation");
                }
            }
        }
        *(((Uint32 *)((Uint8 *)source->pixels +
                      (size_t)sample_y * source->pitch)) + sample_x) = before;

        g_wb.caret.hwnd = NULL;
        g_wb.caret.x = caret_x;
        g_wb.caret.y = caret_y;
        g_wb.caret.w = 2;
        g_wb.caret.h = 4;
        g_wb.caret.exists = 1;
        g_wb.caret.shown = 1;
        if (!WBPresentToSurface(retina_caret, 1)) {
            SDL_FreeSurface(retina);
            SDL_FreeSurface(retina_caret);
            return Fail("Retina caret presentation");
        }
        for (dy = 0; dy < 8; ++dy) {
            for (dx = 0; dx < 4; ++dx) {
                Uint32 base =
                    *(((Uint32 *)((Uint8 *)retina->pixels +
                                  (size_t)(caret_y * 2 + dy) * retina->pitch)) +
                      caret_x * 2 + dx);
                Uint32 actual =
                    *(((Uint32 *)((Uint8 *)retina_caret->pixels +
                                  (size_t)(caret_y * 2 + dy) *
                                      retina_caret->pitch)) +
                      caret_x * 2 + dx);
                Uint32 inverted = (~base & ~retina->format->Amask) |
                                  (base & retina->format->Amask);
                if (actual != inverted) {
                    SDL_FreeSurface(retina);
                    SDL_FreeSurface(retina_caret);
                    return Fail("Retina 2x caret geometry");
                }
            }
        }
        DestroyCaret();
        SDL_FreeSurface(retina);
        SDL_FreeSurface(retina_caret);
    }

    /* A real Retina screen DC rasterizes glyphs at native density instead
     * of expanding each logical pixel into a uniform 2x2 block. Metrics stay
     * logical so layout/pagination do not change. */
    {
        SDL_Surface *hi = SDL_CreateRGBSurfaceWithFormat(
            0, 256, 96, 32, SDL_PIXELFORMAT_RGBA32);
        WBDC dc;
        SIZE before, after;
        int old_scale = g_wb.render_scale;
        int x, y, native_detail = 0;
        if (hi == NULL) return Fail("Retina native text surface allocation");
        memset(&dc, 0, sizeof(dc));
        dc.magic = WB_MAGIC_DC;
        dc.is_screen = 1;
        dc.target = hi;
        dc.s.font = WBObjFromHandle(GetStockObject(SYSTEM_FONT));
        dc.s.text_color = RGB(0, 0, 0);
        dc.s.bk_color = RGB(255, 255, 255);
        dc.s.bk_mode = TRANSPARENT;
        dc.s.clip.x = 0;
        dc.s.clip.y = 0;
        dc.s.clip.w = 128;
        dc.s.clip.h = 48;
        SDL_FillRect(hi, NULL, SDL_MapRGB(hi->format, 255, 255, 255));
        g_wb.render_scale = 1;
        if (!WBMeasureText(&dc, "Retina", 6, &before)) {
            SDL_FreeSurface(hi);
            g_wb.render_scale = old_scale;
            return Fail("Retina logical text metrics setup");
        }
        g_wb.render_scale = 2;
        if (!WBMeasureText(&dc, "Retina", 6, &after) ||
            before.cx != after.cx || before.cy != after.cy) {
            SDL_FreeSurface(hi);
            g_wb.render_scale = old_scale;
            return Fail("Retina changed logical text metrics");
        }
        WBDrawTextRun(&dc, 2, 2, "Retina", 6, NULL, 0);
        for (y = 0; y + 1 < hi->h && !native_detail; y += 2) {
            for (x = 0; x + 1 < hi->w; x += 2) {
                Uint32 p00 = *(((Uint32 *)((Uint8 *)hi->pixels +
                                            (size_t)y * hi->pitch)) + x);
                Uint32 p10 = *(((Uint32 *)((Uint8 *)hi->pixels +
                                            (size_t)y * hi->pitch)) + x + 1);
                Uint32 p01 = *(((Uint32 *)((Uint8 *)hi->pixels +
                                            (size_t)(y + 1) * hi->pitch)) + x);
                Uint32 p11 = *(((Uint32 *)((Uint8 *)hi->pixels +
                                            (size_t)(y + 1) * hi->pitch)) + x + 1);
                if (p00 != p10 || p00 != p01 || p00 != p11) {
                    native_detail = 1;
                    break;
                }
            }
        }
        SDL_FreeSurface(hi);
        g_wb.render_scale = old_scale;
        if (!native_detail) {
            return Fail("Retina text is only a stretched 1x raster");
        }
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

    /* Exercise the native DIB <-> AppKit image bridge on an isolated named
     * pasteboard, never the user's general clipboard. */
    {
        struct {
            BITMAPINFOHEADER header;
            BYTE pixels[16]; /* two DWORD-aligned 2x2 24-bpp rows */
        } dib;
        unsigned char *round_trip;
        size_t round_trip_size = 0;
        BITMAPINFOHEADER *round_trip_header;
        memset(&dib, 0, sizeof(dib));
        dib.header.biSize = sizeof(dib.header);
        dib.header.biWidth = 2;
        dib.header.biHeight = 2;
        dib.header.biPlanes = 1;
        dib.header.biBitCount = 24;
        dib.header.biCompression = BI_RGB;
        dib.header.biSizeImage = sizeof(dib.pixels);
        /* Bottom row red/green, top row blue/white (DIB stores BGR). */
        dib.pixels[2] = 255;
        dib.pixels[3] = 0; dib.pixels[4] = 255; dib.pixels[5] = 0;
        dib.pixels[8] = 255;
        dib.pixels[11] = dib.pixels[12] = dib.pixels[13] = 255;
        setenv("WB_TEST_PASTEBOARD_NAME", "com.microsoft.word1a.selftest", 1);
        WBMacPasteboardClear();
        if (!WBMacPasteboardWriteDIB(&dib, sizeof(dib))) {
            unsetenv("WB_TEST_PASTEBOARD_NAME");
            return Fail("native image pasteboard DIB export");
        }
        round_trip = WBMacPasteboardCopyDIB(&round_trip_size);
        round_trip_header = (BITMAPINFOHEADER *)round_trip;
        if (round_trip == NULL || round_trip_size < sizeof(*round_trip_header) ||
            round_trip_header->biSize != sizeof(*round_trip_header) ||
            round_trip_header->biWidth != 2 || round_trip_header->biHeight != 2 ||
            round_trip_header->biPlanes != 1 ||
            round_trip_header->biBitCount != 24) {
            free(round_trip);
            WBMacPasteboardClear();
            unsetenv("WB_TEST_PASTEBOARD_NAME");
            return Fail("native image pasteboard DIB import round trip");
        }
        free(round_trip);
        WBMacPasteboardClear();
        unsetenv("WB_TEST_PASTEBOARD_NAME");
    }

    DestroyWindow(hwnd);
    printf("wb_selftest: PASS (/tmp/wb_selftest.bmp written)\n");
    return 0;
}
