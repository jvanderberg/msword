/*
 * Input translation: SDL events and WORD_DRIVER commands become Win32
 * messages posted to the backend queue, targeted by hit testing.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>

#include "wb_internal.h"

#define WBH(p) ((HWND)WBHandleEncode((void *)(p)))
#include "../driver/word_driver.h"

/* Existing OPUS_X64 diagnostic message implemented by WwPaneWndProc. */
#define WM_OPUS_X64_QUERY_SELECTION (WM_APP + 0x351)
#define OPUS_X64_QUERY_DRIVER_UPDATE_RIBBON 108
#define OPUS_X64_QUERY_DRIVER_EXEC_FORMAT 109
#define OPUS_X64_QUERY_DRIVER_PACKED_CHAR 110
#define OPUS_X64_QUERY_DRIVER_TRASH_DISPLAY 118

static int WBInputTraceEnabled(void) {
    static int initialized;
    static int enabled;
    if (!initialized) {
        const char *value = getenv("WORD_INPUT_TRACE");
        enabled = value != NULL && value[0] != '\0' && value[0] != '0';
        initialized = 1;
    }
    return enabled;
}

/* ---- key mapping -------------------------------------------------------- */

static int WBVkFromSDLKey(SDL_Keycode sym) {
    if (sym >= SDLK_a && sym <= SDLK_z) {
        return 'A' + (int)(sym - SDLK_a);
    }
    if (sym >= SDLK_0 && sym <= SDLK_9) {
        return '0' + (int)(sym - SDLK_0);
    }
    if (sym >= SDLK_F1 && sym <= SDLK_F12) {
        return VK_F1 + (int)(sym - SDLK_F1);
    }
    switch (sym) {
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        return VK_RETURN;
    case SDLK_BACKSPACE:
        return VK_BACK;
    case SDLK_TAB:
        return VK_TAB;
    case SDLK_ESCAPE:
        return VK_ESCAPE;
    case SDLK_SPACE:
        return VK_SPACE;
    case SDLK_LEFT:
        return VK_LEFT;
    case SDLK_RIGHT:
        return VK_RIGHT;
    case SDLK_UP:
        return VK_UP;
    case SDLK_DOWN:
        return VK_DOWN;
    case SDLK_HOME:
        return VK_HOME;
    case SDLK_END:
        return VK_END;
    case SDLK_PAGEUP:
        return VK_PRIOR;
    case SDLK_PAGEDOWN:
        return VK_NEXT;
    case SDLK_INSERT:
        return VK_INSERT;
    case SDLK_DELETE:
        return VK_DELETE;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT:
        return VK_SHIFT;
    case SDLK_LCTRL:
    case SDLK_RCTRL:
    case SDLK_LGUI:
    case SDLK_RGUI:
        return VK_CONTROL;
    case SDLK_LALT:
    case SDLK_RALT:
        return VK_MENU;
    case SDLK_CAPSLOCK:
        return VK_CAPITAL;
    /* US-layout OEM punctuation keys (VK_OEM_* values). */
    case SDLK_SEMICOLON:
        return 0xBA; /* VK_OEM_1 ;: */
    case SDLK_EQUALS:
        return 0xBB; /* VK_OEM_PLUS =+ */
    case SDLK_COMMA:
        return 0xBC; /* VK_OEM_COMMA ,< */
    case SDLK_MINUS:
        return 0xBD; /* VK_OEM_MINUS -_ */
    case SDLK_PERIOD:
        return 0xBE; /* VK_OEM_PERIOD .> */
    case SDLK_SLASH:
        return 0xBF; /* VK_OEM_2 /? */
    case SDLK_BACKQUOTE:
        return 0xC0; /* VK_OEM_3 `~ */
    case SDLK_LEFTBRACKET:
        return 0xDB; /* VK_OEM_4 [{ */
    case SDLK_BACKSLASH:
        return 0xDC; /* VK_OEM_5 \| */
    case SDLK_RIGHTBRACKET:
        return 0xDD; /* VK_OEM_6 ]} */
    case SDLK_QUOTE:
        return 0xDE; /* VK_OEM_7 '" */
    default:
        return 0;
    }
}

/* VkKeyScanA: char -> VK in the low byte, Win16 shift state in the high
 * byte (1 = Shift, 2 = Ctrl, 4 = Alt).  US layout.  The engine uses it at
 * startup to locate the +, - and * keys for the Ctrl+=/Ctrl+Shift+=
 * sub/superscript chords (initwin.c). */
SHORT VkKeyScanA(CHAR ch) {
    static const struct { char ch; unsigned char vk; unsigned char shift; }
    oem[] = {
        { ';', 0xBA, 0 }, { ':', 0xBA, 1 },
        { '=', 0xBB, 0 }, { '+', 0xBB, 1 },
        { ',', 0xBC, 0 }, { '<', 0xBC, 1 },
        { '-', 0xBD, 0 }, { '_', 0xBD, 1 },
        { '.', 0xBE, 0 }, { '>', 0xBE, 1 },
        { '/', 0xBF, 0 }, { '?', 0xBF, 1 },
        { '`', 0xC0, 0 }, { '~', 0xC0, 1 },
        { '[', 0xDB, 0 }, { '{', 0xDB, 1 },
        { '\\', 0xDC, 0 }, { '|', 0xDC, 1 },
        { ']', 0xDD, 0 }, { '}', 0xDD, 1 },
        { '\'', 0xDE, 0 }, { '"', 0xDE, 1 },
        /* shifted digit row */
        { ')', '0', 1 }, { '!', '1', 1 }, { '@', '2', 1 }, { '#', '3', 1 },
        { '$', '4', 1 }, { '%', '5', 1 }, { '^', '6', 1 }, { '&', '7', 1 },
        { '*', '8', 1 }, { '(', '9', 1 },
    };
    size_t i;
    unsigned char c = (unsigned char)ch;
    if (c >= 'a' && c <= 'z') return (SHORT)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return (SHORT)(0x100 | c);
    if (c >= '0' && c <= '9') return (SHORT)c;
    switch (c) {
    case ' ':   return VK_SPACE;
    case '\t':  return VK_TAB;
    case '\r':  return VK_RETURN;
    case '\b':  return VK_BACK;
    case 0x1B:  return VK_ESCAPE;
    default:    break;
    }
    for (i = 0; i < sizeof(oem) / sizeof(oem[0]); ++i) {
        if (oem[i].ch == ch) {
            return (SHORT)((oem[i].shift << 8) | oem[i].vk);
        }
    }
    return -1;
}

SHORT VkKeyScan(CHAR ch) { return VkKeyScanA(ch); }

static BYTE g_key_state[256];
static unsigned g_sdl_mod_state;
static WBWindow *g_sdl_saved_focus;

/* GetKeyState: engine polls shift/ctrl state during input handling. */
SHORT GetKeyState(int vk) {
    if (vk < 0 || vk > 255) {
        return 0;
    }
    /* Bit 0x80 is "down"; bit 0x01 is the sticky toggle bit — a key that
     * was pressed once must not read as down forever. */
    return (SHORT)((g_key_state[vk] & 0x80) ? 0x8000 : 0) |
           (SHORT)(g_key_state[vk] & 1);
}

SHORT GetAsyncKeyState(int vk) { return GetKeyState(vk); }

/* SetKeyboardState: the DDE layer saves/restores the full 256-byte VK
 * table around message replay (eldde.c, quit.c); back it with the same
 * table GetKeyState reads. */
BOOL SetKeyboardState(BYTE *state) {
    if (state == NULL) {
        return FALSE;
    }
    memcpy(g_key_state, state, 256);
    return TRUE;
}

/* USER window traversal.  The backend stores child parents and top-level
 * popup owners in the same field, so WS_CHILD distinguishes the two. */
static WBWindow *WBTraversalParent(WBWindow *w) {
    return w != NULL && (w->style & WS_CHILD) != 0 ? w->parent : NULL;
}

HWND GetNextWindow(HWND hwnd, UINT cmd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBWindow *it, *prev = NULL;
    WBWindow *group;
    if (w == NULL) {
        return NULL;
    }
    group = WBTraversalParent(w);
    if (cmd == GW_HWNDNEXT) {
        /* USER's NEXT walks downward in z-order.  The backend list is stored
         * bottom-to-top, so return the preceding member of this sibling
         * group rather than the following list node. */
        for (it = g_wb.windows; it != NULL && it != w; it = it->next) {
            if (!it->destroyed && WBTraversalParent(it) == group) {
                prev = it;
            }
        }
        return prev != NULL ? WBH(prev) : NULL;
    }
    if (cmd == GW_HWNDPREV) {
        for (it = w->next; it != NULL; it = it->next) {
            if (!it->destroyed && WBTraversalParent(it) == group) {
                return WBH(it);
            }
        }
        return NULL;
    }
    return NULL;
}

HWND GetWindow(HWND hwnd, UINT cmd) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBWindow *it, *found = NULL;
    WBWindow *group;
    if (w == NULL) {
        return NULL;
    }
    if (cmd == GW_HWNDNEXT || cmd == GW_HWNDPREV) {
        return GetNextWindow(hwnd, cmd);
    }
    if (cmd == GW_OWNER) {
        return (w->style & WS_CHILD) == 0 && w->parent != NULL
                   ? WBH(w->parent)
                   : NULL;
    }
    if (cmd == GW_CHILD) {
        for (it = g_wb.windows; it != NULL; it = it->next) {
            if (!it->destroyed && (it->style & WS_CHILD) != 0 &&
                it->parent == w) {
                found = it;
            }
        }
        return found != NULL ? WBH(found) : NULL;
    }
    group = WBTraversalParent(w);
    for (it = g_wb.windows; it != NULL; it = it->next) {
        if (!it->destroyed && WBTraversalParent(it) == group) {
            found = it;
            if (cmd == GW_HWNDLAST) {
                break;
            }
        }
    }
    return (cmd == GW_HWNDFIRST || cmd == GW_HWNDLAST) && found != NULL
               ? WBH(found)
               : NULL;
}

/* Return the highest window in the requested Z-order group.  The backend's
 * flat list is ordered bottom-to-top (BringWindowToTop moves a complete
 * family to its tail), so the final matching entry is the top one.  A NULL
 * parent asks for a top-level window; a real parent asks only for its direct
 * WS_CHILD children, exactly like USER's GetTopWindow. */
HWND GetTopWindow(HWND hwnd) {
    WBWindow *parent = hwnd != NULL ? WBWindowFromHandle(hwnd) : NULL;
    WBWindow *it, *top = NULL;
    if (hwnd != NULL && parent == NULL) {
        return NULL;
    }
    for (it = g_wb.windows; it != NULL; it = it->next) {
        if (it->destroyed) {
            continue;
        }
        if (parent != NULL) {
            if ((it->style & WS_CHILD) != 0 && it->parent == parent) {
                top = it;
            }
        } else if ((it->style & WS_CHILD) == 0) {
            top = it;
        }
    }
    return top != NULL ? WBH(top) : NULL;
}

static BOOL WBEnumDescendants(WBWindow *parent, WNDENUMPROC proc,
                              LPARAM lParam) {
    WBWindow *it;
    for (it = g_wb.windows; it != NULL; it = it->next) {
        if (it->destroyed || (it->style & WS_CHILD) == 0 ||
            it->parent != parent) {
            continue;
        }
        if (!proc(WBH(it), lParam) || !WBEnumDescendants(it, proc, lParam)) {
            return FALSE;
        }
    }
    return TRUE;
}

BOOL EnumChildWindows(HWND parent, WNDENUMPROC proc, LPARAM lParam) {
    WBWindow *p = WBWindowFromHandle(parent);
    if (p == NULL || proc == NULL) {
        return FALSE;
    }
    return WBEnumDescendants(p, proc, lParam);
}

/* Called by PeekMessageA when a key message is removed from the queue. */
void WBKeyStateDequeue(UINT message, WPARAM vk) {
    int down = (message == WM_KEYDOWN || message == WM_SYSKEYDOWN);
    if (vk > 255) {
        return;
    }
    if (down) {
        BYTE toggle = (BYTE)(g_key_state[vk] & 1);
        if ((g_key_state[vk] & 0x80) == 0) {
            toggle ^= 1; /* toggle bit flips on each fresh press */
        }
        g_key_state[vk] = (BYTE)(0x80 | toggle);
    } else {
        g_key_state[vk] &= 1; /* keep toggle bit */
    }
    if (WBInputTraceEnabled()) {
        fprintf(stderr, "[input] dequeue msg=0x%x vk=0x%lx down=%d "
                        "shift=%d ctrl=%d focus=%p\n",
                message, (unsigned long)vk, down,
                !!(g_key_state[VK_SHIFT] & 0x80),
                !!(g_key_state[VK_CONTROL] & 0x80),
                (void *)WBHandleEncode(g_wb.focus));
    }
}

static WBWindow *WBKeyTarget(void) {
    if (g_wb.focus != NULL && !g_wb.focus->destroyed) {
        return g_wb.focus;
    }
    if (g_wb.active != NULL && !g_wb.active->destroyed) {
        return g_wb.active;
    }
    return g_wb.windows;
}

static WBWindow *WBMouseTarget(int x, int y) {
    if (g_wb.capture != NULL && !g_wb.capture->destroyed) {
        return g_wb.capture;
    }
    return WBHitTest(x, y);
}

/* Word predates WM_MOUSEWHEEL.  Its document panes own one or more custom
 * OpusRSB children, which in turn normally send WM_VSCROLL to their parent.
 * Route wheel notches through that same contract so the engine's existing
 * line-scroll path is used. */
static WBWindow *WBVerticalScrollFor(WBWindow *hit, WBWindow **owner) {
    WBWindow *ancestor, *child;
    if (owner != NULL) *owner = NULL;
    for (ancestor = hit; ancestor != NULL; ancestor = ancestor->parent) {
        if (ancestor->cls != NULL &&
            strcasecmp(ancestor->cls->name, "OpusRSB") == 0 &&
            (ancestor->style & SBS_VERT) != 0 && ancestor->parent != NULL) {
            if (owner != NULL) *owner = ancestor->parent;
            return ancestor;
        }
        for (child = g_wb.windows; child != NULL; child = child->next) {
            if (child->destroyed || !child->visible ||
                child->parent != ancestor || child->cls == NULL ||
                strcasecmp(child->cls->name, "OpusRSB") != 0 ||
                (child->style & SBS_VERT) == 0 ||
                (child->style & SBS_SIZEBOX) != 0) {
                continue;
            }
            /* Split boxes share the class; a real vertical scrollbar is
             * substantially taller than it is wide. */
            if (child->rect.bottom - child->rect.top <=
                child->rect.right - child->rect.left) {
                continue;
            }
            if (owner != NULL) *owner = ancestor;
            return child;
        }
    }
    return NULL;
}

static int WBRouteDocumentWheel(WBWindow *hit, int delta) {
    WBWindow *owner = NULL;
    WBWindow *scroll = WBVerticalScrollFor(hit, &owner);
    int code, lines, i;
    if (scroll == NULL || owner == NULL || delta == 0) {
        return 0;
    }
    code = delta > 0 ? SB_LINEUP : SB_LINEDOWN;
    lines = 3 * (delta > 0 ? delta : -delta) / WHEEL_DELTA;
    if (lines < 1) lines = 1;
    if (WBInputTraceEnabled()) {
        fprintf(stderr,
                "[input] wheel delta=%d code=%d lines=%d hit=%s owner=%s\n",
                delta, code, lines,
                hit->cls != NULL ? hit->cls->name : "?",
                owner->cls != NULL ? owner->cls->name : "?");
    }
    for (i = 0; i < lines; ++i) {
        WBPostMessage(owner, WM_VSCROLL, MAKEWPARAM(code, 0),
                      (LPARAM)(LONG_PTR)WBH(scroll));
    }
    return 1;
}

BOOL GetCursorPos(POINT *out) {
    WBEnsureInit();
    if (out == NULL) {
        return FALSE;
    }
    out->x = g_wb.cursor_x;
    out->y = g_wb.cursor_y;
    return TRUE;
}

BOOL SetCursorPos(int x, int y) {
    WBEnsureInit();
    g_wb.cursor_x = x;
    g_wb.cursor_y = y;
    if (!g_wb.headless && g_wb.window != NULL) {
        SDL_WarpMouseInWindow(g_wb.window, x, y);
    }
    return TRUE;
}

HWND WindowFromPoint(POINT point) {
    WBWindow *w;
    WBEnsureInit();
    w = WBHitTest((int)point.x, (int)point.y);
    return w != NULL ? WBH(w) : NULL;
}

static WPARAM WBMouseWParam(void) {
    WPARAM wp = 0;
    /* The low bit is meaningful only for toggle keys.  WBKeyStateDequeue
     * preserves it on key-up, so testing the whole byte made Shift/Ctrl and
     * mouse buttons appear permanently held after their first press. */
    if (g_key_state[VK_SHIFT] & 0x80) wp |= MK_SHIFT;
    if (g_key_state[VK_CONTROL] & 0x80) wp |= MK_CONTROL;
    if (g_key_state[VK_LBUTTON] & 0x80) wp |= MK_LBUTTON;
    if (g_key_state[VK_RBUTTON] & 0x80) wp |= MK_RBUTTON;
    if (g_key_state[VK_MBUTTON] & 0x80) wp |= MK_MBUTTON;
    return wp;
}

/* Top-level menued ancestor whose nonclient bar strip contains (x, y). */
static WBWindow *WBMenuBarHit(int x, int y) {
    WBWindow *w = WBHitTest(x, y);
    while (w != NULL && (w->style & WS_CHILD) != 0) {
        w = w->parent;
    }
    if (w != NULL && WBMenuBarHeight(w) > 0 && y >= w->rect.top &&
        y < w->rect.top + WB_MENU_BAR_H) {
        return w;
    }
    return NULL;
}

static void WBPostMouse(int x, int y, UINT msg, int vk_button, int down) {
    WBWindow *target;
    LPARAM lp;
    g_wb.cursor_x = x;
    g_wb.cursor_y = y;
    if (vk_button != 0) {
        g_key_state[vk_button] = down ? 0x80 : 0;
    }
    /* Active menu tracking swallows all mouse input. */
    if (WBMenuTrackActive() && WBMenuTrackHandleMouse(msg, x, y)) {
        return;
    }
    /* A left click in a top-level window's menu-bar strip is nonclient:
     * begin menu tracking instead of sending a client button message. */
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
        WBWindow *bar = WBMenuBarHit(x, y);
        if (bar != NULL) {
            WBMenuTrackBegin(bar, x);
            return;
        }
    }
    target = WBMouseTarget(x, y);
    if (target == NULL) {
        if (WBInputTraceEnabled()) {
            fprintf(stderr, "input mouse msg=%04x screen=%d,%d target=nil state=%04lx\n",
                    msg, x, y, (unsigned long)WBMouseWParam());
        }
        return;
    }
    lp = MAKELPARAM(x - (int)target->rect.left, y - (int)target->rect.top);
    if (WBInputTraceEnabled()) {
        fprintf(stderr,
                "input mouse msg=%04x screen=%d,%d client=%d,%d class=%s "
                "focus=%s capture=%s state=%04lx\n",
                msg, x, y, x - (int)target->rect.left,
                y - (int)target->rect.top,
                target->cls != NULL ? target->cls->name : "?",
                g_wb.focus != NULL && g_wb.focus->cls != NULL
                    ? g_wb.focus->cls->name : "nil",
                g_wb.capture != NULL && g_wb.capture->cls != NULL
                    ? g_wb.capture->cls->name : "nil",
                (unsigned long)WBMouseWParam());
    }
    WBPostMessage(target, msg, WBMouseWParam(), lp);
}

/* Alt-key menu activation state (post-side, not queue-synchronous: menu
 * activation is a backend UI affair, decided at event time). */
static int g_alt_down;    /* Alt is physically held */
static int g_alt_pending; /* Alt went down with no other key yet: a tap */

/* Top-level menued window that keyboard menu activation should target. */
static WBWindow *WBMenuKeyWindow(void) {
    WBWindow *w = (g_wb.active != NULL && !g_wb.active->destroyed)
                      ? g_wb.active
                      : WBKeyTarget();
    while (w != NULL && (w->style & WS_CHILD) != 0) {
        w = w->parent;
    }
    return (w != NULL && w->menu != NULL) ? w : NULL;
}

static void WBPostKey(int vk, int down) {
    WBWindow *target = WBKeyTarget();
    LPARAM lp = down ? 1 : (LPARAM)(1u | (1u << 30) | (1u << 31));
    if (vk == 0) {
        return;
    }
    /* Alt (VK_MENU): menu activation lives in the backend (USER's job on
     * real Windows). The bare key is swallowed: the engine's own keymap
     * reacts to a raw WM_KEYDOWN VK_MENU (its Win16 alt plumbing) and
     * repaints the bar/status line over our menu highlight. Alt-modified
     * keys the menu doesn't consume still reach the engine below. */
    if (vk == VK_MENU) {
        if (down) {
            if (WBMenuTrackActive()) {
                /* Second Alt: deactivate the menu, no new tap pending. */
                WBMenuTrackCancel();
                g_alt_down = 1;
                g_alt_pending = 0;
            } else {
                g_alt_down = 1;
                g_alt_pending = 1;
            }
        } else {
            g_alt_down = 0;
            if (g_alt_pending) {
                WBWindow *mw;
                g_alt_pending = 0;
                mw = WBMenuKeyWindow();
                if (mw != NULL) {
                    WBMenuKeyboardActivate(mw, 0); /* bar mode */
                }
            }
        }
        return; /* never deliver bare VK_MENU to the engine */
    } else if (down) {
        g_alt_pending = 0; /* any other keypress spoils the Alt tap */
    }
    /* Active menu tracking is modal: it consumes every key. */
    if (WBMenuTrackActive() && vk != VK_MENU) {
        if (down) {
            WBMenuTrackHandleKey(vk);
        }
        return;
    }
    /* Alt+mnemonic (WM_SYSKEYDOWN territory): open the matching menu. */
    if (g_alt_down && down && vk != VK_MENU &&
        ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))) {
        WBWindow *mw = WBMenuKeyWindow();
        if (mw != NULL) {
            int ch = (vk >= 'A' && vk <= 'Z') ? vk + 32 : vk;
            WBMenuKeyboardActivate(mw, ch);
            return; /* swallow whether or not a menu matched */
        }
    }
    /* Escape closes an open combo dropdown popup (close-and-cancel, like
     * click-outside); swallow it so IsDialogMessageA never sees it. */
    if (vk == VK_ESCAPE && down && WBComboCancelDropdown()) {
        return;
    }
    /* Key state is queue-synchronous: it is updated by WBKeyStateDequeue
     * when the message is removed from the queue, so GetKeyState sees the
     * modifier state as of the message currently being processed. */
    if (target == NULL) {
        return;
    }
    WBPostMessage(target, down ? WM_KEYDOWN : WM_KEYUP, (WPARAM)vk, lp);
}

enum {
    WB_SDL_MOD_SHIFT = 1,
    WB_SDL_MOD_CTRL = 2,
    WB_SDL_MOD_ALT = 4
};

static unsigned WBSDLModifiers(SDL_Keymod mods) {
    unsigned state = 0;
    if (mods & KMOD_SHIFT) state |= WB_SDL_MOD_SHIFT;
    /* Word's accelerator tables use the Windows Ctrl bit.  On macOS the
     * application-shortcut modifier is Command, so fold either physical
     * Control or Command into that one logical state.  Treating them as a
     * union also avoids a false Ctrl-up when both are held and one is
     * released. */
    if (mods & (KMOD_CTRL | KMOD_GUI)) state |= WB_SDL_MOD_CTRL;
    if (mods & KMOD_ALT) state |= WB_SDL_MOD_ALT;
    return state;
}

/* SDL normally emits modifier-key transitions before the modified key, but
 * macOS can omit the transition when focus changes while a modifier is held.
 * keysym.mod is the authoritative state attached to the actual key event.
 * Reconcile it first so Word dequeues Shift/Ctrl before the arrow/key. */
static void WBReconcileSDLModifiers(SDL_Keymod mods) {
    unsigned next = WBSDLModifiers(mods);
    static const struct { unsigned bit; int vk; } map[] = {
        { WB_SDL_MOD_SHIFT, VK_SHIFT },
        { WB_SDL_MOD_CTRL, VK_CONTROL },
        { WB_SDL_MOD_ALT, VK_MENU }
    };
    size_t i;
    for (i = 0; i < sizeof(map) / sizeof(map[0]); ++i) {
        if (!!(next & map[i].bit) != !!(g_sdl_mod_state & map[i].bit)) {
            WBPostKey(map[i].vk, !!(next & map[i].bit));
        }
    }
    g_sdl_mod_state = next;
}

static void WBSDLFocusChanged(int gained) {
    WBWindow *active = g_wb.active;
    if (WBInputTraceEnabled()) {
        fprintf(stderr, "[input] SDL focus %s active=%p focus=%p mods=0x%x\n",
                gained ? "gained" : "lost", (void *)WBHandleEncode(active),
                (void *)WBHandleEncode(g_wb.focus),
                (unsigned)SDL_GetModState());
    }
    if (!gained) {
        /* Losing focus must not turn a partially completed Alt tap into a
         * menu activation when reconciliation posts the synthetic key-up. */
        g_alt_pending = 0;
        WBReconcileSDLModifiers(KMOD_NONE);
        if (g_wb.focus != NULL && !g_wb.focus->destroyed) {
            g_sdl_saved_focus = g_wb.focus;
        }
        SetFocus(NULL);
        if (active != NULL) {
            SendMessageA(WBH(active), WM_ACTIVATE, 0, 0);
            SendMessageA(WBH(active), WM_ACTIVATEAPP, FALSE, 0);
        }
    } else {
        WBReconcileSDLModifiers(SDL_GetModState());
        if (active != NULL) {
            SendMessageA(WBH(active), WM_ACTIVATEAPP, TRUE, 0);
            SendMessageA(WBH(active), WM_ACTIVATE, 1, 0);
        }
        /* g_wb.active can legitimately be NULL after a modal dialog has
         * closed.  Restore the child that actually owned focus so Word gets
         * the WM_SETFOCUS paired with the WM_KILLFOCUS above and turns its
         * selection/caret back on. */
        if (g_wb.focus == NULL && g_sdl_saved_focus != NULL &&
            !g_sdl_saved_focus->destroyed) {
            SetFocus(WBH(g_sdl_saved_focus));
        }
        g_sdl_saved_focus = NULL;
    }
}

static void WBPostChar(unsigned ch) {
    WBWindow *target = WBKeyTarget();
    if (target == NULL || ch == 0) {
        return;
    }
    /* Menus are modal: no WM_CHARs leak to the app while one is up. Alt-held
     * text input (macOS Option produces composed chars) is swallowed too,
     * as is any text event SDL may pair with a Command/Ctrl accelerator. */
    if (WBMenuTrackActive() || g_alt_down ||
        (g_sdl_mod_state & WB_SDL_MOD_CTRL) != 0) {
        return;
    }
    WBPostMessage(target, WM_CHAR, (WPARAM)ch, 1);
}

static WBWindow *WBAppWindow(void) {
    WBWindow *w;
    WBWindow *app = NULL;
    for (w = g_wb.windows; w != NULL; w = w->next) {
        if (!w->destroyed && w->parent == NULL && w->cls != NULL &&
            strcmp(w->cls->name, "OpusApp") == 0) {
            app = w;
        }
    }
    return app;
}

static int WBDropBlockedByModalUI(void) {
    WBWindow *w;
    if (WBCommonDialogActive()) {
        return 1;
    }
    for (w = g_wb.windows; w != NULL; w = w->next) {
        if (!w->destroyed && WBWindowVisible(w) && w->cls != NULL &&
            strcmp(w->cls->name, "OpusSdmDialog") == 0) {
            return 1;
        }
    }
    return 0;
}

/* Finder supplies SDL_DROPFILE as a UTF-8 filesystem path. Canonicalizing it
 * here gives Word the same absolute host path used by its File Open dialog
 * and prevents a later cwd change from retargeting the drop. The original
 * engine's Pascal string has a one-byte length, so reject paths it cannot
 * represent instead of truncating them into another file. */
int WBOpenDroppedFile(const char *path) {
    char canonical[PATH_MAX];
    const char *base, *extension;
    struct stat st;
    WBWindow *app, *w, *new_pane = NULL;
    HWND previous_active;
    LRESULT opened;

    if (path == NULL || path[0] == '\0' || realpath(path, canonical) == NULL ||
        stat(canonical, &st) != 0 || !S_ISREG(st.st_mode) ||
        strlen(canonical) > 255 || WBDropBlockedByModalUI()) {
        return 0;
    }
    base = strrchr(canonical, '/');
    base = base != NULL ? base + 1 : canonical;
    extension = strrchr(base, '.');
    if (extension == NULL || strcasecmp(extension, ".doc") != 0) {
        return 0;
    }
    app = WBAppWindow();
    if (app == NULL || app->wndproc == NULL) {
        return 0;
    }

    WBMenuTrackCancel();
    if (!g_wb.headless && g_wb.window != NULL) {
        if (g_wb.minimized) {
            SDL_RestoreWindow(g_wb.window);
            g_wb.minimized = 0;
        }
        SDL_RaiseWindow(g_wb.window);
    }
    BringWindowToTop(WBH(app));
    previous_active = SetActiveWindow(WBH(app));
    if (previous_active != WBH(app)) {
        SendMessageA(WBH(app), WM_ACTIVATEAPP, TRUE, 0);
        SendMessageA(WBH(app), WM_ACTIVATE, 1, 0);
    }
    opened = SendMessageA(WBH(app), WM_OPUS_OPEN_DROPPED_FILE, 0,
                          (LPARAM)(LONG_PTR)canonical);
    if (!opened) {
        return 0;
    }

    /* DocOpen normally focuses its newly created pane. Retain that contract
     * even if Cocoa delivered the drop immediately after an activation
     * transition and Word declined the first SetFocus during layout. */
    for (w = g_wb.windows; w != NULL; w = w->next) {
        if (!w->destroyed && w->cls != NULL &&
            strcmp(w->cls->name, "OpusWwd") == 0) {
            new_pane = w;
        }
    }
    if (new_pane != NULL && g_wb.focus != new_pane) {
        SetFocus(WBH(new_pane));
    } else if (new_pane == NULL && g_wb.focus == NULL) {
        SetFocus(WBH(app));
    }
    return 1;
}

/* ---- SDL events --------------------------------------------------------- */

void WBHandleSDLEvent(const SDL_Event *ev) {
    switch (ev->type) {
    case SDL_QUIT: {
        WBWindow *w;
        WBWindow *application = NULL;
        /* Cocoa's red close button belongs to the one native SDL window.
         * Print Preview, however, is a full-client Win16 child.  Closing the
         * native window while that child is active must leave Preview first,
         * just as its Close button and Escape key do, rather than terminating
         * Word underneath it. */
        for (w = g_wb.windows; w != NULL; w = w->next) {
            if (w->destroyed || w->cls == NULL) continue;
            if ((w->style & WS_CHILD) != 0 && w->visible &&
                strcmp(w->cls->name, "OpusPrvw") == 0) {
                WBPostMessage(w, WM_CLOSE, 0, 0);
                return;
            }
            if ((w->style & WS_CHILD) == 0 && w->parent == NULL)
                application = w;
        }
        /* Use Word's normal close path so dirty-document prompts and cleanup
         * still run.  SDL_Quit's raw PostQuitMessage bypassed all of it. */
        if (application != NULL)
            WBPostMessage(application, WM_CLOSE, 0, 0);
        else
            PostQuitMessage(0);
        break;
    }
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        {
        int vk = WBVkFromSDLKey(ev->key.keysym.sym);
        int down = ev->type == SDL_KEYDOWN;
        if (WBInputTraceEnabled()) {
            fprintf(stderr, "[input] SDL %s sym=%s vk=0x%x mod=0x%x "
                            "repeat=%d window=%u\n",
                    down ? "down" : "up",
                    SDL_GetKeyName(ev->key.keysym.sym), vk,
                    (unsigned)ev->key.keysym.mod, ev->key.repeat,
                    ev->key.windowID);
        }
        WBReconcileSDLModifiers((SDL_Keymod)ev->key.keysym.mod);
        /* Reconciliation already posted generic Shift/Ctrl/Alt. */
        if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU) {
            WBPostKey(vk, down);
        }
        break;
        }
    case SDL_TEXTINPUT: {
        const char *t = ev->text.text;
        size_t i;
        for (i = 0; t[i] != '\0'; ++i) {
            if ((unsigned char)t[i] < 0x80) {
                WBPostChar((unsigned char)t[i]);
            }
        }
        break;
    }
    case SDL_DROPFILE:
        if (ev->drop.file != NULL) {
            if (!g_wb.headless) {
                WBOpenDroppedFile(ev->drop.file);
            }
            SDL_free(ev->drop.file);
        }
        break;
    case SDL_DROPTEXT:
        /* Text drops are not document opens, but SDL transfers ownership of
         * the payload for every DROP event. */
        if (ev->drop.file != NULL) {
            SDL_free(ev->drop.file);
        }
        break;
    case SDL_WINDOWEVENT:
        switch (ev->window.event) {
        case SDL_WINDOWEVENT_RESIZED:
        case SDL_WINDOWEVENT_SIZE_CHANGED:
            /* The event watch already saw all dimensions, including ones
             * Cocoa queued while its modal edge-drag loop was active.  Do
             * not replay that stale history after mouse-up; paint only the
             * most recently observed size. */
            if (WBIsLatestLiveResize((int)ev->window.data1,
                                     (int)ev->window.data2)) {
                WBResizeScreen((int)ev->window.data1,
                               (int)ev->window.data2);
            }
            break;
        case SDL_WINDOWEVENT_EXPOSED:
            g_wb.present_dirty = 1;
            break;
        case SDL_WINDOWEVENT_MINIMIZED:
            g_wb.minimized = 1;
            break;
        case SDL_WINDOWEVENT_RESTORED:
        case SDL_WINDOWEVENT_MAXIMIZED:
            g_wb.minimized = 0;
            break;
        case SDL_WINDOWEVENT_FOCUS_GAINED:
            WBSDLFocusChanged(1);
            break;
        case SDL_WINDOWEVENT_FOCUS_LOST:
            WBSDLFocusChanged(0);
            break;
        default:
            break;
        }
        break;
    case SDL_MOUSEMOTION:
        if (WBInputTraceEnabled()) {
            fprintf(stderr, "input SDL motion=%d,%d buttons=%08x\n",
                    ev->motion.x, ev->motion.y, ev->motion.state);
        }
        WBPostMouse(ev->motion.x, ev->motion.y, WM_MOUSEMOVE, 0, 0);
        break;
    case SDL_MOUSEWHEEL: {
        /* WM_MOUSEWHEEL to the window under the cursor (wheel events carry
         * no position; ask SDL for the current pointer). */
        static double wheel_remainder;
        int mx = g_wb.cursor_x, my = g_wb.cursor_y;
        WBWindow *target;
        double wheel_y;
        int notches;
        target = WBMouseTarget(mx, my);
        if (target != NULL) {
            /* preciseY preserves trackpad motion that has not yet reached a
             * whole SDL notch. direction normalizes macOS natural scrolling
             * so positive always means scroll the document upward. */
#if SDL_VERSION_ATLEAST(2, 0, 18)
            wheel_y = ev->wheel.preciseY;
            if (wheel_y == 0.0) wheel_y = (double)ev->wheel.y;
#else
            wheel_y = (double)ev->wheel.y;
#endif
            if (ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                wheel_y = -wheel_y;
            }
            wheel_remainder += wheel_y;
            notches = (int)wheel_remainder;
            wheel_remainder -= notches;
            if (notches == 0) break;
            {
            int delta = notches * WHEEL_DELTA;
            if (!WBRouteDocumentWheel(target, delta)) {
                WBPostMessage(target, WM_MOUSEWHEEL,
                              MAKEWPARAM(0, (WORD)(short)delta),
                              MAKELPARAM(mx, my));
            }
            }
        }
        break;
    }
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: {
        int down = ev->type == SDL_MOUSEBUTTONDOWN;
        UINT msg;
        int vk;
        if (WBInputTraceEnabled()) {
            fprintf(stderr, "input SDL button %s=%u at %d,%d clicks=%u\n",
                    down ? "down" : "up", ev->button.button,
                    ev->button.x, ev->button.y, ev->button.clicks);
        }
        switch (ev->button.button) {
        case SDL_BUTTON_RIGHT:
            msg = down ? WM_RBUTTONDOWN : WM_RBUTTONUP;
            vk = VK_RBUTTON;
            break;
        case SDL_BUTTON_MIDDLE:
            msg = down ? WM_MBUTTONDOWN : WM_MBUTTONUP;
            vk = VK_MBUTTON;
            break;
        default:
            msg = down ? WM_LBUTTONDOWN : WM_LBUTTONUP;
            vk = VK_LBUTTON;
            if (down && ev->button.clicks >= 2) {
                msg = WM_LBUTTONDBLCLK;
            }
            break;
        }
        WBPostMouse(ev->button.x, ev->button.y, msg, vk, down);
        break;
    }
    default:
        break;
    }
}

/* ---- driver commands ---------------------------------------------------- */

static int WBVkFromName(const char *name) {
    SDL_Keycode code;
    /* Modifier keys as primary keys (SDL names them "Left Alt" etc.). */
    if (strcmp(name, "alt") == 0) return VK_MENU;
    if (strcmp(name, "ctrl") == 0 || strcmp(name, "control") == 0)
        return VK_CONTROL;
    if (strcmp(name, "shift") == 0) return VK_SHIFT;
    code = SDL_GetKeyFromName(name);
    if (code != SDLK_UNKNOWN) {
        int vk = WBVkFromSDLKey(code);
        if (vk != 0) {
            return vk;
        }
    }
    if (name[0] != '\0' && name[1] == '\0') {
        SHORT scan = VkKeyScanA(name[0]);
        if (scan != -1) {
            return scan & 0xff;
        }
    }
    return 0;
}

static void WBDriverKey(const WordDriverEvent *cmd) {
    int vk = WBVkFromName(cmd->key);
    int ctrl = strstr(cmd->mods, "ctrl") != NULL ||
               strstr(cmd->mods, "cmd") != NULL ||
               strstr(cmd->mods, "command") != NULL ||
               strstr(cmd->mods, "meta") != NULL;
    int shift = strstr(cmd->mods, "shift") != NULL;
    int alt = strstr(cmd->mods, "alt") != NULL;
    int down = strcmp(cmd->action, "up") != 0;
    int up = strcmp(cmd->action, "down") != 0;

    if (down) {
        if (shift) WBPostKey(VK_SHIFT, 1);
        if (ctrl) WBPostKey(VK_CONTROL, 1);
        if (alt) WBPostKey(VK_MENU, 1);
        WBPostKey(vk, 1);
        /* Printable, unmodified keys also produce a character. */
        if (!ctrl && !alt && cmd->key[0] != '\0' && cmd->key[1] == '\0' &&
            cmd->key[0] >= ' ') {
            char ch = cmd->key[0];
            if (shift && ch >= 'a' && ch <= 'z') {
                ch = (char)(ch - 32);
            }
            WBPostChar((unsigned char)ch);
        } else if (!ctrl && !alt && vk == VK_SPACE) {
            WBPostChar(' ');
        }
    }
    if (up) {
        WBPostKey(vk, 0);
        if (alt) WBPostKey(VK_MENU, 0);
        if (ctrl) WBPostKey(VK_CONTROL, 0);
        if (shift) WBPostKey(VK_SHIFT, 0);
    }
}

static void WBDriverMouse(const WordDriverEvent *cmd) {
    UINT down_msg = WM_LBUTTONDOWN, up_msg = WM_LBUTTONUP;
    int vk = VK_LBUTTON;
    if (strcmp(cmd->button, "right") == 0) {
        down_msg = WM_RBUTTONDOWN;
        up_msg = WM_RBUTTONUP;
        vk = VK_RBUTTON;
    } else if (strcmp(cmd->button, "middle") == 0) {
        down_msg = WM_MBUTTONDOWN;
        up_msg = WM_MBUTTONUP;
        vk = VK_MBUTTON;
    }
    if (strcmp(cmd->action, "resize") == 0) {
        /* Test hook: {"cmd":"mouse","x":W,"y":H,"action":"resize"} resizes
         * the live window (x/y carry the new size). Additive; headless
         * ignores it (WBResizeScreen no-ops). */
        if (!g_wb.headless && g_wb.window != NULL) {
            SDL_SetWindowSize(g_wb.window, cmd->x, cmd->y);
        }
        WBResizeScreen(cmd->x, cmd->y);
    } else if (strcmp(cmd->action, "wheel") == 0) {
        SDL_Event event;
        memset(&event, 0, sizeof(event));
        event.type = SDL_MOUSEWHEEL;
        event.wheel.type = SDL_MOUSEWHEEL;
        event.wheel.y = cmd->y;
#if SDL_VERSION_ATLEAST(2, 0, 18)
        event.wheel.preciseY = (float)cmd->y;
#endif
        event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
        WBHandleSDLEvent(&event);
    } else if (strcmp(cmd->action, "move") == 0) {
        WBPostMouse(cmd->x, cmd->y, WM_MOUSEMOVE, 0, 0);
    } else if (strcmp(cmd->action, "down") == 0) {
        WBPostMouse(cmd->x, cmd->y, down_msg, vk, 1);
    } else if (strcmp(cmd->action, "up") == 0) {
        WBPostMouse(cmd->x, cmd->y, up_msg, vk, 0);
    } else if (strcmp(cmd->action, "dblclick") == 0) {
        WBPostMouse(cmd->x, cmd->y, down_msg, vk, 1);
        WBPostMouse(cmd->x, cmd->y, up_msg, vk, 0);
        WBPostMouse(cmd->x, cmd->y,
                    vk == VK_LBUTTON ? WM_LBUTTONDBLCLK : down_msg, vk, 1);
        WBPostMouse(cmd->x, cmd->y, up_msg, vk, 0);
    } else { /* click */
        WBPostMouse(cmd->x, cmd->y, down_msg, vk, 1);
        WBPostMouse(cmd->x, cmd->y, up_msg, vk, 0);
    }
}

static void WBDriverJsonEscape(const char *source, char *destination,
                               size_t destination_size) {
    size_t used = 0;
    if (destination_size == 0) return;
    while (source != NULL && *source != '\0' && used + 1 < destination_size) {
        const unsigned char ch = (unsigned char)*source++;
        const char escaped = ch == '"' ? '"' : ch == '\\' ? '\\' :
                             ch == '\n' ? 'n' : ch == '\r' ? 'r' :
                             ch == '\t' ? 't' : '\0';
        if (escaped != '\0') {
            if (used + 2 >= destination_size) break;
            destination[used++] = '\\';
            destination[used++] = escaped;
        } else if (ch >= 0x20) {
            destination[used++] = (char)ch;
        }
    }
    destination[used] = '\0';
}

static void WBDriverReplyState(void) {
    WBWindow *pane = NULL;
    WBWindow *top;
    WBWindow *it;
    const char *focus_class = "nil";
    char reply[1024];
    char escaped_title[512];
    int status[13] = {0};
    extern int OpusStatusLineSnapshot(int *, int) __attribute__((weak));

    if (g_wb.focus != NULL && !g_wb.focus->destroyed &&
        g_wb.focus->cls != NULL &&
        strcmp(g_wb.focus->cls->name, "OpusWwd") == 0) {
        pane = g_wb.focus;
    } else {
        for (it = g_wb.windows; it != NULL; it = it->next) {
            if (!it->destroyed && it->cls != NULL &&
                strcmp(it->cls->name, "OpusWwd") == 0) {
                pane = it;
                break;
            }
        }
    }
    if (g_wb.focus != NULL && !g_wb.focus->destroyed &&
        g_wb.focus->cls != NULL) {
        focus_class = g_wb.focus->cls->name;
    }
    if (pane == NULL) {
        WordDriverReplyError("document pane not found");
        return;
    }
    for (top = pane; top->parent != NULL; top = top->parent) {
        /* find the caption-bearing application window */
    }
    WBDriverJsonEscape(top->text, escaped_title, sizeof(escaped_title));
    if (OpusStatusLineSnapshot != NULL)
        OpusStatusLineSnapshot(status, 13);
    snprintf(reply, sizeof(reply),
             "{\"ok\":true,\"cpFirst\":%ld,\"cpLim\":%ld,"
             "\"fIns\":%ld,\"fOn\":%ld,\"fHidden\":%ld,"
             "\"xpFirst\":%ld,\"xpLim\":%ld,\"xw\":%ld,"
             "\"yw\":%ld,\"dyp\":%ld,\"docCpMac\":%ld,"
             "\"statusPage\":%d,\"statusSection\":%d,"
             "\"statusPageInDoc\":%d,\"statusPageCount\":%d,"
             "\"statusAt\":%d,\"statusLine\":%d,\"statusColumn\":%d,"
             "\"focusClass\":\"%s\",\"windowTitle\":\"%s\"}",
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 0, 0),
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 1, 0),
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 2, 0),
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 9, 0),
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 10, 0),
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 11, 0),
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 12, 0),
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 4, 0),
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 7, 0),
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 8, 0),
             (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 41, 0),
             status[0], status[1], status[2], status[3], status[4],
             status[5], status[6],
             focus_class, escaped_title);
    WordDriverReply(reply);
}

static void WBDriverReplyProps(int cp) {
    WBWindow *pane = NULL;
    WBWindow *it;
    char reply[640];
    long packed, char_code, bold, italic, underline, font_size;
    long alignment, left_indent, right_indent, first_line_indent;
    long style_code, line_spacing, tab_count, first_tab, first_tab_descriptor;
    long tab_descriptor_signature, ruler_kind;
    if (g_wb.focus != NULL && !g_wb.focus->destroyed &&
        g_wb.focus->cls != NULL &&
        strcmp(g_wb.focus->cls->name, "OpusWwd") == 0) {
        pane = g_wb.focus;
    } else {
        for (it = g_wb.windows; it != NULL; it = it->next) {
            if (!it->destroyed && it->cls != NULL &&
                strcmp(it->cls->name, "OpusWwd") == 0) {
                pane = it;
                break;
            }
        }
    }
    if (pane == NULL || cp < 0) {
        WordDriverReplyError("invalid document property query");
        return;
    }
    /* Fetch the raw character and its CHP atomically.  FetchCp is deliberately
     * stateful; issuing one selector per field can advance its sequential
     * cache between driver commands and pair a CP with the next run's CHP. */
    packed = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION,
        OPUS_X64_QUERY_DRIVER_PACKED_CHAR, (LPARAM)cp);
    if (packed < 0) {
        WordDriverReplyError("document property query is out of range");
        return;
    }
    char_code = packed & 0xff;
    bold = (packed >> 8) & 1;
    italic = (packed >> 9) & 1;
    underline = (packed >> 10) & 0x0f;
    font_size = (packed >> 16) & 0xff;
    alignment = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 91, (LPARAM)cp);
    left_indent = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 92, (LPARAM)cp);
    style_code = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 111, (LPARAM)cp);
    right_indent = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 112, (LPARAM)cp);
    first_line_indent = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 113, (LPARAM)cp);
    line_spacing = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 114, (LPARAM)cp);
    tab_count = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 115, (LPARAM)cp);
    first_tab = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 116, (LPARAM)cp);
    first_tab_descriptor = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 117, (LPARAM)cp);
    tab_descriptor_signature = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 120, (LPARAM)cp);
    ruler_kind = (long)SendMessageA(
        WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 121, (LPARAM)cp);
    snprintf(reply, sizeof(reply),
             "{\"ok\":true,\"cp\":%d,\"charCode\":%ld,\"bold\":%ld,\"italic\":%ld,"
             "\"underline\":%ld,\"fontSizeHalfPoints\":%ld,"
             "\"alignment\":%ld,\"styleCode\":%ld,"
             "\"leftIndentTwips\":%ld,\"rightIndentTwips\":%ld,"
             "\"firstLineIndentTwips\":%ld,\"lineSpacingTwips\":%ld,"
             "\"tabCount\":%ld,\"firstTabTwips\":%ld,"
             "\"firstTabDescriptor\":%ld,"
             "\"tabDescriptorSignature\":%ld,\"rulerKind\":%ld}",
             cp, char_code, bold, italic, underline, font_size,
             alignment, style_code, left_indent, right_indent,
             first_line_indent, line_spacing, tab_count, first_tab,
             first_tab_descriptor, tab_descriptor_signature, ruler_kind);
    WordDriverReply(reply);
}

int WBDriverEngineSettled(void) {
    WBWindow *pane = NULL;
    WBWindow *it;
    int hidden;
    int ribbon;
    extern int OpusStatusLineSettled(void) __attribute__((weak));
    static int last_hidden = -1;
    static int last_ribbon = -1;

    /* The common file dialog runs a nested message loop. The outer Word
     * loop cannot perform FIdle work until it closes, so selection/ribbon
     * flags on the document pane are intentionally stale while the dialog
     * is awaiting input. Queue and paint cleanliness still gate readiness. */
    if (WBCommonDialogActive()) {
        return 1;
    }
    /* Native SDM dialogs also run a nested message loop.  The document's
     * pending selection/ribbon flags cannot be serviced by Word's outer
     * idle loop until the dialog closes, so they must not make the driver
     * declare a stable, responsive dialog permanently "unsettled". */
    for (it = g_wb.windows; it != NULL; it = it->next) {
        if (!it->destroyed && WBWindowVisible(it) && it->cls != NULL &&
            strcmp(it->cls->name, "OpusSdmDialog") == 0) {
            return 1;
        }
    }

    if (g_wb.focus != NULL && !g_wb.focus->destroyed &&
        g_wb.focus->cls != NULL &&
        strcmp(g_wb.focus->cls->name, "OpusWwd") == 0) {
        pane = g_wb.focus;
    } else {
        for (it = g_wb.windows; it != NULL; it = it->next) {
            if (!it->destroyed && it->cls != NULL &&
                strcmp(it->cls->name, "OpusWwd") == 0) {
                pane = it;
                break;
            }
        }
    }
    /* No pane exists during startup/teardown. Once one does, fHidden marks
     * an FIdle pass that still owes TurnOnSelCur, while fUpdateRibbon marks
     * formatting controls that still owe UpdateRibbon. Both are semantic
     * work; queue/paint cleanliness alone can briefly precede them. */
    if (pane == NULL) {
        return 1;
    }
    hidden = SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION, 10, 0) != 0;
    ribbon = SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION,
                          OPUS_X64_QUERY_DRIVER_UPDATE_RIBBON, 0) != 0;
    if (getenv("WB_STALL_TRACE") != NULL &&
        (hidden != last_hidden || ribbon != last_ribbon)) {
        fprintf(stderr, "[stall] engine state hidden=%d ribbon=%d tick=%u\n",
                hidden, ribbon, (unsigned)SDL_GetTicks());
        last_hidden = hidden;
        last_ribbon = ribbon;
    }
    return !hidden && !ribbon &&
           (OpusStatusLineSettled == NULL || OpusStatusLineSettled());
}

void WBHandleDriverEvent(void *driver_event) {
    const WordDriverEvent *cmd = (const WordDriverEvent *)driver_event;
    switch (cmd->cmd) {
    case WORD_DRIVER_PING:
        WordDriverReply("{\"ok\":true,\"app\":\"word\"}");
        break;
    case WORD_DRIVER_SCREENSHOT:
        if (WBScreenshot(cmd->path)) {
            char reply[1200];
            snprintf(reply, sizeof(reply),
                     "{\"ok\":true,\"width\":%d,\"height\":%d}",
                     g_wb.screen_w, g_wb.screen_h);
            WordDriverReply(reply);
        } else {
            WordDriverReplyError("screenshot write failed");
        }
        break;
    case WORD_DRIVER_KEY:
        WBDriverKey(cmd);
        WordDriverReplyOk();
        break;
    case WORD_DRIVER_TEXT: {
        size_t i;
        for (i = 0; cmd->text[i] != '\0'; ++i) {
            if ((unsigned char)cmd->text[i] < 0x80) {
                WBPostChar((unsigned char)cmd->text[i]);
            }
        }
        WordDriverReplyOk();
        break;
    }
    case WORD_DRIVER_MOUSE:
        WBDriverMouse(cmd);
        WordDriverReplyOk();
        break;
    case WORD_DRIVER_STATE:
        WBDriverReplyState();
        break;
    case WORD_DRIVER_PROPS:
        WBDriverReplyProps(cmd->cp);
        break;
    case WORD_DRIVER_CHAR: {
        WBWindow *pane = g_wb.focus;
        char reply[96];
        long ch;
        if (pane == NULL || pane->destroyed || pane->cls == NULL ||
            strcmp(pane->cls->name, "OpusWwd") != 0 || cmd->cp < 0) {
            WordDriverReplyError("invalid document character query");
            break;
        }
        ch = (long)SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION,
                                69, (LPARAM)cmd->cp);
        if (ch < 0) {
            WordDriverReplyError("document character query is out of range");
            break;
        }
        snprintf(reply, sizeof(reply),
                 "{\"ok\":true,\"cp\":%d,\"charCode\":%ld}",
                 cmd->cp, ch);
        WordDriverReply(reply);
        break;
    }
    case WORD_DRIVER_EXEC: {
        WBWindow *pane = g_wb.focus;
        if (pane == NULL || pane->destroyed || pane->cls == NULL ||
            strcmp(pane->cls->name, "OpusWwd") != 0 ||
            SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION,
                         OPUS_X64_QUERY_DRIVER_EXEC_FORMAT,
                         (LPARAM)cmd->bcm) == 0) {
            WordDriverReplyError("engine formatting command failed");
        } else {
            WordDriverReplyOk();
        }
        break;
    }
    case WORD_DRIVER_REPAINT: {
        WBWindow *pane = NULL;
        WBWindow *it;
        for (it = g_wb.windows; it != NULL; it = it->next) {
            if (!it->destroyed && WBWindowVisible(it) && it->cls != NULL &&
                strcmp(it->cls->name, "OpusWwd") == 0) {
                pane = it;
                break;
            }
        }
        if (pane == NULL ||
            SendMessageA(WBH(pane), WM_OPUS_X64_QUERY_SELECTION,
                         OPUS_X64_QUERY_DRIVER_TRASH_DISPLAY, 0) == 0) {
            WordDriverReplyError("focused view repaint failed");
            break;
        }
        InvalidateRect(WBH(pane), NULL, TRUE);
        UpdateWindow(WBH(pane));
        WordDriverReplyOk();
        break;
    }
    case WORD_DRIVER_NATIVE_MENU:
        if (strcmp(cmd->action, "snapshot") == 0) {
            char reply[8192];
            if (WBMacNativeMenuSnapshot(reply, sizeof(reply))) {
                WordDriverReply(reply);
            } else {
                WordDriverReplyError("native macOS menu is unavailable");
            }
        } else if (strcmp(cmd->action, "invoke") == 0) {
            if (WBMacNativeMenuInvokePath(cmd->text)) {
                WordDriverReplyOk();
            } else {
                WordDriverReplyError("native macOS menu item was not found");
            }
        } else {
            WordDriverReplyError("invalid native menu action");
        }
        break;
    case WORD_DRIVER_WAIT_IDLE:
        /* Replied by WBPumpOnce once queue empty + all windows clean have
         * held for the settle window (see wb_message.c). */
        g_wb.wait_idle_pending = 1;
        g_wb.wait_idle_since = SDL_GetTicks();
        g_wb.wait_idle_clean_since = 0;
        break;
    case WORD_DRIVER_QUIT:
        WordDriverReplyOk();
        PostQuitMessage(0);
        break;
    default:
        WordDriverReplyError("unknown command");
        break;
    }
}
