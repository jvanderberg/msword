/*
 * Input translation: SDL events and WORD_DRIVER commands become Win32
 * messages posted to the backend queue, targeted by hit testing.
 */

#include <stdio.h>
#include <string.h>

#include "wb_internal.h"

#define WBH(p) ((HWND)WBHandleEncode((void *)(p)))
#include "../driver/word_driver.h"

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
        return VK_CONTROL;
    case SDLK_LALT:
    case SDLK_RALT:
        return VK_MENU;
    case SDLK_CAPSLOCK:
        return VK_CAPITAL;
    default:
        return 0;
    }
}

static BYTE g_key_state[256];

/* GetKeyState: engine polls shift/ctrl state during input handling. */
SHORT GetKeyState(int vk) {
    if (vk < 0 || vk > 255) {
        return 0;
    }
    return (SHORT)(g_key_state[vk] ? 0x8000 : 0) |
           (SHORT)(g_key_state[vk] & 1);
}

SHORT GetAsyncKeyState(int vk) { return GetKeyState(vk); }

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

static WPARAM WBMouseWParam(void) {
    WPARAM wp = 0;
    if (g_key_state[VK_SHIFT]) wp |= MK_SHIFT;
    if (g_key_state[VK_CONTROL]) wp |= MK_CONTROL;
    if (g_key_state[VK_LBUTTON]) wp |= MK_LBUTTON;
    if (g_key_state[VK_RBUTTON]) wp |= MK_RBUTTON;
    if (g_key_state[VK_MBUTTON]) wp |= MK_MBUTTON;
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
        return;
    }
    lp = MAKELPARAM(x - (int)target->rect.left, y - (int)target->rect.top);
    WBPostMessage(target, msg, WBMouseWParam(), lp);
}

static void WBPostKey(int vk, int down) {
    WBWindow *target = WBKeyTarget();
    LPARAM lp = down ? 1 : (LPARAM)(1u | (1u << 30) | (1u << 31));
    if (vk == 0) {
        return;
    }
    /* Escape cancels active menu tracking; swallow the key. */
    if (WBMenuTrackActive() && vk == VK_ESCAPE) {
        if (down) {
            WBMenuTrackCancel();
        }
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

static void WBPostChar(unsigned ch) {
    WBWindow *target = WBKeyTarget();
    if (target == NULL || ch == 0) {
        return;
    }
    WBPostMessage(target, WM_CHAR, (WPARAM)ch, 1);
}

/* ---- SDL events --------------------------------------------------------- */

void WBHandleSDLEvent(const SDL_Event *ev) {
    switch (ev->type) {
    case SDL_QUIT:
        PostQuitMessage(0);
        break;
    case SDL_KEYDOWN:
        WBPostKey(WBVkFromSDLKey(ev->key.keysym.sym), 1);
        break;
    case SDL_KEYUP:
        WBPostKey(WBVkFromSDLKey(ev->key.keysym.sym), 0);
        break;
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
    case SDL_MOUSEMOTION:
        WBPostMouse(ev->motion.x, ev->motion.y, WM_MOUSEMOVE, 0, 0);
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: {
        int down = ev->type == SDL_MOUSEBUTTONDOWN;
        UINT msg;
        int vk;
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
    SDL_Keycode code = SDL_GetKeyFromName(name);
    if (code != SDLK_UNKNOWN) {
        int vk = WBVkFromSDLKey(code);
        if (vk != 0) {
            return vk;
        }
    }
    if (name[0] != '\0' && name[1] == '\0') {
        char c = name[0];
        if (c >= 'a' && c <= 'z') return 'A' + (c - 'a');
        if (c >= 'A' && c <= 'Z') return c;
        if (c >= '0' && c <= '9') return c;
        if (c == ' ') return VK_SPACE;
    }
    return 0;
}

static void WBDriverKey(const WordDriverEvent *cmd) {
    int vk = WBVkFromName(cmd->key);
    int ctrl = strstr(cmd->mods, "ctrl") != NULL;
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
    if (strcmp(cmd->action, "move") == 0) {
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
    case WORD_DRIVER_WAIT_IDLE:
        g_wb.wait_idle_pending = 1; /* replied when the queue drains */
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
