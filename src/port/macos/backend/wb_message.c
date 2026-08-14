/*
 * Message queue, pump, dispatch, DefWindowProc, timers, and presentation
 * for the SDL2 backend.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wb_internal.h"

#define WBH(p) ((HWND)WBHandleEncode((void *)(p)))
#include "../driver/word_driver.h"

/* ---- queue -------------------------------------------------------------- */

int WBQueueEmpty(void) { return g_wb.q_head == g_wb.q_tail; }

/* Drop every queued message addressed to hwnd (called by DestroyWindow). */
void WBQueuePurgeWindow(HWND hwnd) {
    int src = g_wb.q_head;
    int dst = g_wb.q_head;
    while (src != g_wb.q_tail) {
        if (g_wb.queue[src].hwnd != hwnd) {
            if (dst != src) {
                g_wb.queue[dst] = g_wb.queue[src];
            }
            dst = (dst + 1) % WB_QUEUE_MAX;
        }
        src = (src + 1) % WB_QUEUE_MAX;
    }
    g_wb.q_tail = dst;
}

int WBPostMessage(WBWindow *w, UINT msg, WPARAM wp, LPARAM lp) {
    int next = (g_wb.q_tail + 1) % WB_QUEUE_MAX;
    MSG *m;
    if (next == g_wb.q_head) {
        return 0; /* full */
    }
    m = &g_wb.queue[g_wb.q_tail];
    m->hwnd = WBH(w);
    m->message = msg;
    m->wParam = wp;
    m->lParam = lp;
    m->time = SDL_GetTicks();
    m->pt.x = 0;
    m->pt.y = 0;
    g_wb.q_tail = next;
    return 1;
}

BOOL PostMessageA(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    WBEnsureInit();
    return WBPostMessage(WBWindowFromHandle(hwnd), message, wParam, lParam)
               ? TRUE
               : FALSE;
}

BOOL PostMessageW(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    return PostMessageA(hwnd, message, wParam, lParam);
}

void PostQuitMessage(int exit_code) {
    WBEnsureInit();
    g_wb.quit_posted = 1;
    g_wb.quit_code = exit_code;
}

/* ---- send / dispatch ---------------------------------------------------- */

LRESULT SendMessageA(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBEnsureInit();
    if (w == NULL || w->wndproc == NULL) {
        return 0;
    }
    return w->wndproc(hwnd, message, wParam, lParam);
}

LRESULT SendMessageW(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    return SendMessageA(hwnd, message, wParam, lParam);
}

LRESULT DispatchMessageA(const MSG *msg) {
    WBWindow *w;
    if (msg == NULL) {
        return 0;
    }
    if (msg->message == WM_TIMER && msg->lParam != 0) {
        TIMERPROC proc = (TIMERPROC)msg->lParam;
        proc(msg->hwnd, WM_TIMER, msg->wParam, msg->time);
        return 0;
    }
    w = WBWindowFromHandle(msg->hwnd);
    if (w == NULL || w->wndproc == NULL) {
        return 0;
    }
    return w->wndproc(msg->hwnd, msg->message, msg->wParam, msg->lParam);
}

LRESULT DispatchMessage(const MSG *msg) { return DispatchMessageA(msg); }

BOOL TranslateMessage(const MSG *msg) {
    extern void OpusStatusLineInputChanged(void) __attribute__((weak_import));
    /* SDL_TEXTINPUT already delivers WM_CHAR for printable input; here we
     * only synthesize WM_CHAR for keys SDL does not report as text. */
    if (msg == NULL || msg->message != WM_KEYDOWN) {
        return FALSE;
    }
    switch (msg->wParam) {
    case VK_RETURN:
        if (OpusStatusLineInputChanged != NULL)
            OpusStatusLineInputChanged();
        PostMessageA(msg->hwnd, WM_CHAR, '\r', msg->lParam);
        return TRUE;
    case VK_BACK:
        if (OpusStatusLineInputChanged != NULL)
            OpusStatusLineInputChanged();
        PostMessageA(msg->hwnd, WM_CHAR, '\b', msg->lParam);
        return TRUE;
    case VK_TAB:
        if (OpusStatusLineInputChanged != NULL)
            OpusStatusLineInputChanged();
        PostMessageA(msg->hwnd, WM_CHAR, '\t', msg->lParam);
        return TRUE;
    case VK_ESCAPE:
        PostMessageA(msg->hwnd, WM_CHAR, 27, msg->lParam);
        return TRUE;
    default:
        return FALSE;
    }
}

LRESULT CallWindowProcA(WNDPROC prev, HWND hwnd, UINT message, WPARAM wParam,
                        LPARAM lParam) {
    if (prev == NULL) {
        return DefWindowProcA(hwnd, message, wParam, lParam);
    }
    return prev(hwnd, message, wParam, lParam);
}

LRESULT CallWindowProcW(WNDPROC prev, HWND hwnd, UINT message, WPARAM wParam,
                        LPARAM lParam) {
    return CallWindowProcA(prev, hwnd, message, wParam, lParam);
}

/* ---- DefWindowProc ------------------------------------------------------ */

LRESULT DefWindowProcA(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    (void)wParam;
    (void)lParam;
    switch (message) {
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_ERASEBKGND: {
        HBRUSH bg = (w != NULL && w->cls != NULL && w->cls->background != NULL)
                        ? w->cls->background
                        : (HBRUSH)GetStockObject(WHITE_BRUSH);
        RECT client;
        if (GetClientRect(hwnd, &client)) {
            FillRect((HDC)wParam, &client, bg);
        }
        return 1;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_NCHITTEST:
        return HTCLIENT;
    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;
    case WM_SETCURSOR:
        return 0;
    case WM_GETTEXT:
        if (w != NULL && lParam != 0 && wParam > 0) {
            snprintf((char *)lParam, (size_t)wParam, "%s", w->text);
            return (LRESULT)strlen((char *)lParam);
        }
        return 0;
    case WM_GETTEXTLENGTH:
        return w != NULL ? (LRESULT)strlen(w->text) : 0;
    case WM_SETTEXT:
        if (w != NULL && lParam != 0) {
            snprintf(w->text, sizeof(w->text), "%s", (const char *)lParam);
        }
        return TRUE;
    default:
        return 0;
    }
}

LRESULT DefWindowProcW(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    return DefWindowProcA(hwnd, message, wParam, lParam);
}

/* ---- timers ------------------------------------------------------------- */

UINT_PTR SetTimer(HWND hwnd, UINT_PTR id, UINT elapse, TIMERPROC proc) {
    int i, free_slot = -1;
    WBWindow *w = WBWindowFromHandle(hwnd);
    WBEnsureInit();
    if (elapse < 10) {
        elapse = 10;
    }
    for (i = 0; i < WB_TIMER_MAX; ++i) {
        WBTimer *t = &g_wb.timers[i];
        if (t->active && t->hwnd == w && t->id == id) {
            t->elapse = elapse;
            t->proc = proc;
            t->next_due = SDL_GetTicks() + elapse;
            return id != 0 ? id : (UINT_PTR)(i + 1);
        }
        if (!t->active && free_slot < 0) {
            free_slot = i;
        }
    }
    if (free_slot < 0) {
        return 0;
    }
    {
        WBTimer *t = &g_wb.timers[free_slot];
        t->active = 1;
        t->hwnd = w;
        t->id = id != 0 ? id : (UINT_PTR)(free_slot + 1);
        t->elapse = elapse;
        t->proc = proc;
        t->next_due = SDL_GetTicks() + elapse;
        return t->id;
    }
}

BOOL KillTimer(HWND hwnd, UINT_PTR id) {
    WBWindow *w = WBWindowFromHandle(hwnd);
    int i;
    for (i = 0; i < WB_TIMER_MAX; ++i) {
        WBTimer *t = &g_wb.timers[i];
        if (t->active && t->hwnd == w && t->id == id) {
            t->active = 0;
            return TRUE;
        }
    }
    return FALSE;
}

/* True if any live, visible window with a wndproc still has a pending
 * (unvalidated) paint.  Used by wait_idle: the driver must not be told
 * "idle" while a repaint is outstanding. */
static int WBAnyWindowDirty(void) {
    WBWindow *w;
    for (w = g_wb.windows; w != NULL; w = w->next) {
        if (w->dirty && !w->destroyed && w->wndproc != NULL &&
            WBWindowVisible(w) && !WBWindowFullyOccluded(w)) {
            return 1;
        }
    }
    return 0;
}

/* wait_idle settle: queue+windows must stay clean this long before we
 * reply (lets the engine's FIdle pass run UpdateRibbon etc.), with a hard
 * cap so periodic timers can never deadlock the driver protocol. */
#define WB_WAIT_IDLE_SETTLE_MS 60
#define WB_WAIT_IDLE_CAP_MS 10000

static int WBStallTraceEnabled(void) {
    const char *value = getenv("WB_STALL_TRACE");
    return value != NULL && value[0] != '\0' && value[0] != '0';
}
#define WB_PRESENT_INTERVAL_MS 16

static Uint32 g_last_present_tick;
static int g_last_caret_phase = -1;
static int g_stall_last_queue = -1;
static int g_stall_last_dirty = -1;
static int g_stall_last_engine = -1;

static void WBCheckTimers(void) {
    Uint32 now = SDL_GetTicks();
    int i;
    for (i = 0; i < WB_TIMER_MAX; ++i) {
        WBTimer *t = &g_wb.timers[i];
        if (t->active && (Sint32)(now - t->next_due) >= 0) {
            t->next_due = now + t->elapse;
            WBPostMessage(t->hwnd, WM_TIMER, (WPARAM)t->id,
                          (LPARAM)t->proc);
        }
    }
}

/* ---- present ------------------------------------------------------------ */

int WBPresentToSurface(SDL_Surface *destination, int draw_caret) {
    SDL_Rect destination_rect;
    int destination_w, destination_h;

    if (g_wb.screen == NULL || destination == NULL ||
        g_wb.screen_w <= 0 || g_wb.screen_h <= 0) {
        return 0;
    }
    destination_w = destination->w;
    destination_h = destination->h;
    destination_rect.x = 0;
    destination_rect.y = 0;
    destination_rect.w = destination_w;
    destination_rect.h = destination_h;
    if (SDL_BlitScaled(g_wb.screen, NULL, destination,
                       &destination_rect) != 0) {
        return 0;
    }

    /* The caret is presentation-only and therefore must be transformed into
     * backing-pixel coordinates separately from Word's framebuffer. Mapping
     * both rectangle edges avoids gaps or zero-width carets at odd scales. */
    if (draw_caret && g_wb.caret.exists && g_wb.caret.shown) {
        int logical_x = g_wb.caret.x;
        int logical_y = g_wb.caret.y;
        int x0, y0, x1, y1, x, y;
        if (g_wb.caret.hwnd != NULL) {
            logical_x += (int)g_wb.caret.hwnd->rect.left;
            logical_y += (int)g_wb.caret.hwnd->rect.top;
        }
        x0 = logical_x * destination_w / g_wb.screen_w;
        y0 = logical_y * destination_h / g_wb.screen_h;
        x1 = (logical_x + g_wb.caret.w) * destination_w / g_wb.screen_w;
        y1 = (logical_y + g_wb.caret.h) * destination_h / g_wb.screen_h;
        if (x1 <= x0) x1 = x0 + 1;
        if (y1 <= y0) y1 = y0 + 1;
        SDL_LockSurface(destination);
        for (y = y0; y < y1; ++y) {
            for (x = x0; x < x1; ++x) {
                if (x >= 0 && y >= 0 && x < destination_w &&
                    y < destination_h) {
                    Uint32 *pixel =
                        (Uint32 *)((Uint8 *)destination->pixels +
                                   (size_t)y * destination->pitch) + x;
                    Uint32 old = *pixel;
                    *pixel = (~old & ~destination->format->Amask) |
                             (old & destination->format->Amask);
                }
            }
        }
        SDL_UnlockSurface(destination);
    }
    return 1;
}

void WBPresent(void) {
    static int traced_logical_w = -1, traced_logical_h = -1;
    static int traced_backing_w = -1, traced_backing_h = -1;
    WBEnsureInit();
    if (g_wb.window == NULL || g_wb.screen == NULL) {
        g_wb.present_dirty = 0;
        return;
    }
    {
        SDL_Surface *ws = SDL_GetWindowSurface(g_wb.window);
        if (ws != NULL) {
            const char *trace = getenv("WB_PRESENT_TRACE");
            if (trace != NULL && trace[0] != '\0' && trace[0] != '0' &&
                (traced_logical_w != g_wb.screen_w ||
                 traced_logical_h != g_wb.screen_h ||
                 traced_backing_w != ws->w || traced_backing_h != ws->h)) {
                fprintf(stderr,
                        "[present] logical=%dx%d backing=%dx%d scale=%.2fx%.2f\n",
                        g_wb.screen_w, g_wb.screen_h, ws->w, ws->h,
                        (double)ws->w / (double)g_wb.screen_w,
                        (double)ws->h / (double)g_wb.screen_h);
                traced_logical_w = g_wb.screen_w;
                traced_logical_h = g_wb.screen_h;
                traced_backing_w = ws->w;
                traced_backing_h = ws->h;
            }
            int caret_phase = ((SDL_GetTicks() / 530) & 1) == 0;
            if (WBPresentToSurface(ws, caret_phase)) {
                SDL_UpdateWindowSurface(g_wb.window);
            }
        }
    }
    g_wb.present_dirty = 0;
}

/* ---- pump --------------------------------------------------------------- */

void WBPumpOnce(int block) {
    SDL_Event ev;
    WordDriverEvent cmd;
    int worked = 0;

    WBEnsureInit();

    while (WordDriverPoll(&cmd)) {
        if (WBStallTraceEnabled()) {
            fprintf(stderr, "[stall] driver cmd=%d queue=%d dirty=%d "
                            "menu=%d tick=%u\n",
                    (int)cmd.cmd, !WBQueueEmpty(), WBAnyWindowDirty(),
                    WBMenuTrackActive(), (unsigned)SDL_GetTicks());
        }
        WBHandleDriverEvent(&cmd);
        worked = 1;
    }
    while (SDL_PollEvent(&ev)) {
        WBHandleSDLEvent(&ev);
        worked = 1;
    }
    WBCheckTimers();

    /* wait_idle: reply only when the posted queue is empty, no visible
     * window is dirty, Word has made its current selection visible again,
     * AND that state has held for a short settle window.
     * Rationale: Word repaints the ribbon/status line from FIdle, which the
     * engine only reaches AFTER PeekMessage returns empty — replying the
     * instant the queue drains races the idle-time repaint (the harness
     * would screenshot before UpdateRibbon runs).  The settle window gives
     * FIdle time to run, invalidate, and have the resulting WM_PAINT
     * delivered + validated. selCur.fHidden is the semantic gate for
     * multi-stage commands: Open keeps it set until the new document is
     * installed and FIdle calls TurnOnSelCur, avoiding an Open-specific
     * sleep duration. Caret blink is composited in WBPresent only (never
     * marks windows dirty), so it cannot starve this. A hard cap guards
     * against any other periodic re-dirtier (e.g. WM_TIMER). Reaching that
     * cap while still dirty is an error: acknowledging it as idle lets tests
     * observe partially processed input or an incomplete repaint. */
    if (g_wb.wait_idle_pending) {
        Uint32 now = SDL_GetTicks();
        int queue = !WBQueueEmpty();
        int dirty = WBAnyWindowDirty();
        int engine = WBDriverEngineSettled();
        if (WBStallTraceEnabled() &&
            (queue != g_stall_last_queue || dirty != g_stall_last_dirty ||
             engine != g_stall_last_engine)) {
            fprintf(stderr,
                    "[stall] wait_idle state age=%u queue=%d dirty=%d "
                    "engine=%d\n",
                    (unsigned)(now - g_wb.wait_idle_since), queue, dirty,
                    engine);
            g_stall_last_queue = queue;
            g_stall_last_dirty = dirty;
            g_stall_last_engine = engine;
        }
        if (!queue && !dirty && engine) {
            if (g_wb.wait_idle_clean_since == 0) {
                g_wb.wait_idle_clean_since = now ? now : 1;
                if (WBStallTraceEnabled()) {
                    fprintf(stderr,
                            "[stall] wait_idle clean-start age=%u\n",
                            (unsigned)(now - g_wb.wait_idle_since));
                }
            }
            if ((Sint32)(now - g_wb.wait_idle_clean_since) >=
                    WB_WAIT_IDLE_SETTLE_MS) {
                g_wb.wait_idle_pending = 0;
                g_wb.wait_idle_clean_since = 0;
                g_stall_last_queue = -1;
                g_stall_last_dirty = -1;
                g_stall_last_engine = -1;
                if (WBStallTraceEnabled()) {
                    fprintf(stderr, "[stall] wait_idle reply clean age=%u\n",
                            (unsigned)(now - g_wb.wait_idle_since));
                }
                WordDriverReplyOk();
            } else if ((Sint32)(now - g_wb.wait_idle_since) >=
                       WB_WAIT_IDLE_CAP_MS) {
                g_wb.wait_idle_pending = 0;
                g_wb.wait_idle_clean_since = 0;
                g_stall_last_queue = -1;
                g_stall_last_dirty = -1;
                g_stall_last_engine = -1;
                WordDriverReplyError(
                    "wait_idle timed out before the clean state settled");
            }
        } else {
            g_wb.wait_idle_clean_since = 0;
            if ((Sint32)(now - g_wb.wait_idle_since) >= WB_WAIT_IDLE_CAP_MS) {
                g_wb.wait_idle_pending = 0;
                g_stall_last_queue = -1;
                g_stall_last_dirty = -1;
                g_stall_last_engine = -1;
                if (WBStallTraceEnabled()) {
                    fprintf(stderr,
                            "[stall] wait_idle reply cap age=%u queue=%d "
                            "dirty=%d menu=%d engine=%d\n",
                            (unsigned)(now - g_wb.wait_idle_since),
                            !WBQueueEmpty(), WBAnyWindowDirty(),
                            WBMenuTrackActive(), WBDriverEngineSettled());
                }
                WordDriverReplyError(
                    "wait_idle timed out before the application settled");
            }
        }
    }
    {
        Uint32 now = SDL_GetTicks();
        int caret_phase = g_wb.caret.exists && g_wb.caret.shown
                              ? (int)((now / 530) & 1)
                              : -1;
        int caret_changed = caret_phase != g_last_caret_phase;
        /* GDI primitives mark the framebuffer dirty very frequently while
         Word formats a line.  Upload at display cadence instead of copying
         the full surface after each primitive/message-pump turn.  A blocked
         pump wakes every 5 ms, so deferred pixels are still presented
         promptly.  Caret-only frames are emitted only when blink phase
         changes, not continuously. */
        if ((g_wb.present_dirty &&
             (Sint32)(now - g_last_present_tick) >=
                 WB_PRESENT_INTERVAL_MS) ||
            caret_changed) {
            WBPresent();
            g_last_present_tick = now;
            g_last_caret_phase = caret_phase;
        }
    }
    if (block && !worked && WBQueueEmpty()) {
        SDL_Delay(5);
    }
}

BOOL PeekMessageA(MSG *msg, HWND hwnd, UINT first, UINT last, UINT remove) {
    int idx;
    WBEnsureInit();
    /* Word's active main loop performs background FIdle work and then polls
     * PeekMessage again immediately. A strictly nonblocking empty poll made
     * the native port consume an entire core forever and eventually harmed
     * input latency. The pump only waits when neither SDL/driver work nor a
     * queued message exists, capping wake latency at 5 ms. */
    WBPumpOnce(1);
    if (g_wb.quit_posted) {
        if (msg != NULL) {
            memset(msg, 0, sizeof(*msg));
            msg->message = WM_QUIT;
            msg->wParam = (WPARAM)g_wb.quit_code;
        }
        if (remove & PM_REMOVE) {
            g_wb.quit_posted = 0;
        }
        return TRUE;
    }
    for (idx = g_wb.q_head; idx != g_wb.q_tail;
         idx = (idx + 1) % WB_QUEUE_MAX) {
        MSG *m = &g_wb.queue[idx];
        WBWindow *target = WBWindowFromHandle(m->hwnd);
        if (hwnd != NULL && m->hwnd != hwnd) {
            continue;
        }
        if (first != 0 || last != 0) {
            if (m->message < first || m->message > last) {
                continue;
            }
        }
        if (m->hwnd != NULL && target == NULL) {
            continue; /* stale message for a destroyed window */
        }
        if (msg != NULL) {
            *msg = *m;
        }
        if (remove & PM_REMOVE) {
            /* Compact: shift the ring from head to idx. */
            int i = idx;
            if (m->message == WM_KEYDOWN || m->message == WM_KEYUP ||
                m->message == WM_SYSKEYDOWN || m->message == WM_SYSKEYUP) {
                WBKeyStateDequeue(m->message, m->wParam);
            }
            while (i != g_wb.q_head) {
                int prev = (i + WB_QUEUE_MAX - 1) % WB_QUEUE_MAX;
                g_wb.queue[i] = g_wb.queue[prev];
                i = prev;
            }
            g_wb.q_head = (g_wb.q_head + 1) % WB_QUEUE_MAX;
        }
        return TRUE;
    }
    /* Windows semantics: WM_PAINT is synthesized for dirty windows when the
     * posted-message queue is empty.  It is not "removed" here — only
     * BeginPaint validates (clears the dirty state), so a wndproc that never
     * calls BeginPaint keeps receiving it, exactly like USER. */
    if (first == 0 && last == 0) {
        WBWindow *w;
        for (w = g_wb.windows; w != NULL; w = w->next) {
            HWND h;
            if (!w->dirty || w->destroyed || w->wndproc == NULL ||
                !WBWindowVisible(w) || WBWindowFullyOccluded(w)) {
                continue;
            }
            h = (HWND)WBHandleEncode(w);
            if (hwnd != NULL && h != hwnd) {
                continue;
            }
            if (msg != NULL) {
                memset(msg, 0, sizeof(*msg));
                msg->hwnd = h;
                msg->message = WM_PAINT;
            }
            return TRUE;
        }
    }
    return FALSE;
}

BOOL PeekMessage(MSG *msg, HWND hwnd, UINT first, UINT last, UINT remove) {
    return PeekMessageA(msg, hwnd, first, last, remove);
}

BOOL GetMessageA(MSG *msg, HWND hwnd, UINT first, UINT last) {
    for (;;) {
        if (PeekMessageA(msg, hwnd, first, last, PM_REMOVE)) {
            if (msg != NULL && msg->message == WM_QUIT) {
                return FALSE;
            }
            return TRUE;
        }
        WBPumpOnce(1);
    }
}

BOOL GetMessage(MSG *msg, HWND hwnd, UINT first, UINT last) {
    return GetMessageA(msg, hwnd, first, last);
}

/* Yield until USER has something observable: a posted/quit/timer message or
 * a synthesized WM_PAINT for a dirty window. PeekMessage performs the SDL,
 * driver, and timer pump; PM_NOREMOVE preserves the message for Word's outer
 * loop. This replaces the old zero stub that could busy-spin while inactive. */
BOOL WaitMessage(void) {
    MSG pending;
    for (;;) {
        if (PeekMessageA(&pending, NULL, 0, 0, PM_NOREMOVE)) {
            return TRUE;
        }
        WBPumpOnce(1);
    }
}

/* Dialog-manager keyboard semantics for the SDM modal loop: Tab traverses
 * enabled tab stops, Enter activates a focused push button (or OK), and
 * Escape fires Cancel. IDs 1/2 match both Windows IDOK/IDCANCEL and SDM's
 * tmcOk/tmcCancel. Everything else falls through to normal dispatch. */
BOOL IsDialogMessageA(HWND dlg, MSG *msg) {
    WBWindow *dialog;
    if (dlg == NULL || msg == NULL) {
        return FALSE;
    }
    if (msg->hwnd != dlg && !IsChild(dlg, msg->hwnd)) {
        return FALSE;
    }
    if (msg->message == WM_KEYDOWN) {
        if (msg->wParam == VK_TAB) {
            WBWindow *current = WBWindowFromHandle(GetFocus());
            WBWindow *candidate = NULL;
            WBWindow *first = NULL;
            WBWindow *last = NULL;
            WBWindow *window;
            int after_current = current == NULL;
            int reverse = GetKeyState(VK_SHIFT) < 0;
            dialog = WBWindowFromHandle(dlg);
            for (window = g_wb.windows; window != NULL;
                 window = window->next) {
                WBWindow *ancestor;
                int child = 0;
                for (ancestor = window->parent; ancestor != NULL;
                     ancestor = ancestor->parent) {
                    if (ancestor == dialog) {
                        child = 1;
                        break;
                    }
                }
                if (!child || window->destroyed || !window->enabled ||
                    !WBWindowVisible(window) ||
                    (window->style & WS_TABSTOP) == 0) {
                    continue;
                }
                if (first == NULL) first = window;
                if (reverse) {
                    if (window == current) {
                        candidate = last;
                        break;
                    }
                    last = window;
                } else {
                    if (after_current) {
                        candidate = window;
                        break;
                    }
                    if (window == current) after_current = 1;
                }
            }
            if (candidate == NULL) {
                if (reverse) {
                    for (window = g_wb.windows; window != NULL;
                         window = window->next) {
                        WBWindow *ancestor;
                        for (ancestor = window->parent; ancestor != NULL;
                             ancestor = ancestor->parent) {
                            if (ancestor == dialog && !window->destroyed &&
                                window->enabled && WBWindowVisible(window) &&
                                (window->style & WS_TABSTOP) != 0) {
                                candidate = window;
                            }
                        }
                    }
                } else {
                    candidate = first;
                }
            }
            if (candidate != NULL) SetFocus(WBH(candidate));
            return TRUE;
        }
        if (msg->wParam == VK_RETURN) {
            WBWindow *focus = WBWindowFromHandle(GetFocus());
            int command = 1; /* IDOK / SDM tmcOk */
            if (focus != NULL && focus->cls != NULL &&
                strcmp(focus->cls->name, "BUTTON") == 0 &&
                (focus->style & 0x0Fu) <= BS_DEFPUSHBUTTON) {
                command = focus->id;
            }
            SendMessageA(dlg, WM_COMMAND, (WPARAM)command,
                         focus != NULL ? (LPARAM)(LONG_PTR)WBH(focus) : 0);
            return TRUE;
        }
        if (msg->wParam == VK_ESCAPE) {
            SendMessageA(dlg, WM_COMMAND, 2 /* IDCANCEL */, 0);
            return TRUE;
        }
    }
    /* Swallow the paired WM_CHAR for keys we handled above. */
    if (msg->message == WM_CHAR &&
        (msg->wParam == '\r' || msg->wParam == 0x1B ||
         msg->wParam == '\t')) {
        return TRUE;
    }
    return FALSE;
}
