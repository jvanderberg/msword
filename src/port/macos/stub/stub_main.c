/*
 * Harness-validation stub. Implements the same driver protocol the real
 * macOS port backend will use, with fully deterministic software rendering,
 * so the screenshot/input/golden-compare pipeline can be proven end-to-end
 * before Word itself builds.
 *
 * Behavior (all deterministic):
 *   - Fixed 640x480 scene: title bar band, border, checker footer.
 *   - Typed characters append to a line rendered as per-character glyph
 *     blocks derived from the character code.
 *   - Clicks leave a 9x9 crosshair marker at the click point.
 *   - Backspace deletes; ctrl+q or driver "quit" exits.
 *
 * Set WORD_HEADLESS=1 to run without a visible window (renders into an
 * offscreen surface only). WORD_DRIVER_SOCKET enables the control channel.
 */

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../driver/bmp_write.h"
#include "../driver/word_driver.h"

#define STUB_W 640
#define STUB_H 480
#define MAX_TEXT 128
#define MAX_MARKS 64

typedef struct Mark { int x, y; } Mark;

static char g_text[MAX_TEXT + 1];
static Mark g_marks[MAX_MARKS];
static int g_mark_count = 0;

static void FillRect(SDL_Surface *s, int x, int y, int w, int h, Uint32 color) {
    SDL_Rect r = {x, y, w, h};
    SDL_FillRect(s, &r, color);
}

static void RenderScene(SDL_Surface *s) {
    Uint32 white = SDL_MapRGB(s->format, 255, 255, 255);
    Uint32 black = SDL_MapRGB(s->format, 0, 0, 0);
    Uint32 blue = SDL_MapRGB(s->format, 0, 0, 128);
    Uint32 gray = SDL_MapRGB(s->format, 192, 192, 192);
    Uint32 red = SDL_MapRGB(s->format, 200, 0, 0);
    int i;

    SDL_FillRect(s, NULL, white);
    FillRect(s, 0, 0, STUB_W, 24, blue);          /* title band */
    FillRect(s, 0, 0, STUB_W, 2, black);          /* border */
    FillRect(s, 0, STUB_H - 2, STUB_W, 2, black);
    FillRect(s, 0, 0, 2, STUB_H, black);
    FillRect(s, STUB_W - 2, 0, 2, STUB_H, black);

    for (i = 0; i < STUB_W / 16; ++i) {           /* checker footer */
        FillRect(s, i * 16, STUB_H - 18, 16, 16, (i & 1) ? gray : black);
    }

    /* Typed text as glyph blocks: an 8x12 cell per character whose row
     * pattern comes from the character code, so different strings produce
     * visibly and byte-wise different screenshots. */
    for (i = 0; g_text[i] != '\0' && i < MAX_TEXT; ++i) {
        int cx = 16 + (i % 70) * 9;
        int cy = 48 + (i / 70) * 16;
        unsigned code = (unsigned char)g_text[i];
        int row;
        for (row = 0; row < 12; ++row) {
            if ((code >> (row % 8)) & 1u) {
                FillRect(s, cx, cy + row, 8, 1, black);
            }
        }
        FillRect(s, cx, cy + 12, 8, 1,
                 SDL_MapRGB(s->format, (Uint8)(code * 7), 64, 128));
    }

    for (i = 0; i < g_mark_count; ++i) {          /* click crosshairs */
        FillRect(s, g_marks[i].x - 4, g_marks[i].y, 9, 1, red);
        FillRect(s, g_marks[i].x, g_marks[i].y - 4, 1, 9, red);
    }
}

/* App-level input handlers. SDL window events and driver commands both
 * feed these; the driver never round-trips through the SDL event queue
 * (sdl2-compat crashes on pushed SDL_TEXTINPUT, and the real port will
 * translate driver commands straight into Win32 messages anyway). */
static int g_running = 1;

static void AppHandleChar(char ch) {
    size_t len = strlen(g_text);
    if (ch >= ' ' && len < MAX_TEXT) {
        g_text[len] = ch;
        g_text[len + 1] = '\0';
    }
}

static void AppHandleKey(SDL_Keycode sym, Uint16 mod) {
    if (sym == SDLK_BACKSPACE) {
        size_t len = strlen(g_text);
        if (len > 0) {
            g_text[len - 1] = '\0';
        }
    } else if (sym == SDLK_q && (mod & KMOD_CTRL)) {
        g_running = 0;
    }
}

static void AppHandleMouseDown(int x, int y) {
    if (g_mark_count < MAX_MARKS) {
        g_marks[g_mark_count].x = x;
        g_marks[g_mark_count].y = y;
        g_mark_count++;
    }
}

static void DriverInjectKey(const char *name, const char *mods,
                            const char *action) {
    SDL_Keycode code = SDL_GetKeyFromName(name);
    Uint16 mod = KMOD_NONE;

    if (code == SDLK_UNKNOWN) {
        return;
    }
    if (strstr(mods, "ctrl")) mod |= KMOD_LCTRL;
    if (strstr(mods, "shift")) mod |= KMOD_LSHIFT;
    if (strstr(mods, "alt")) mod |= KMOD_LALT;
    if (strstr(mods, "cmd")) mod |= KMOD_LGUI;

    if (strcmp(action, "up") != 0) {
        AppHandleKey(code, mod);
        /* Synthesize the character a real keystroke would produce. */
        if ((mod & (KMOD_LCTRL | KMOD_LALT | KMOD_LGUI)) == 0 &&
            name[0] != '\0' && name[1] == '\0' && name[0] >= ' ') {
            char ch = name[0];
            if ((mod & KMOD_LSHIFT) && ch >= 'a' && ch <= 'z') {
                ch = (char)(ch - 32);
            }
            AppHandleChar(ch);
        }
    }
}

static void DriverInjectMouse(const WordDriverEvent *cmd) {
    if (strcmp(cmd->action, "move") != 0 && strcmp(cmd->action, "up") != 0) {
        AppHandleMouseDown(cmd->x, cmd->y);
    }
}

int main(int argc, char **argv) {
    const char *headless_env = getenv("WORD_HEADLESS");
    int headless = headless_env != NULL && headless_env[0] == '1';
    SDL_Window *window = NULL;
    SDL_Surface *scene;
    int wait_idle_pending = 0;

    (void)argc;
    (void)argv;

    if (headless) {
        SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    }
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    if (!headless) {
        window = SDL_CreateWindow("Word Port Stub", SDL_WINDOWPOS_CENTERED,
                                  SDL_WINDOWPOS_CENTERED, STUB_W, STUB_H, 0);
    }
    scene = SDL_CreateRGBSurfaceWithFormat(0, STUB_W, STUB_H, 32,
                                           SDL_PIXELFORMAT_RGBA32);
    if (scene == NULL) {
        fprintf(stderr, "surface: %s\n", SDL_GetError());
        return 1;
    }

    WordDriverInit();
    SDL_StartTextInput();

    while (g_running) {
        SDL_Event ev;
        WordDriverEvent cmd;

        while (WordDriverPoll(&cmd)) {
            switch (cmd.cmd) {
            case WORD_DRIVER_PING:
                WordDriverReply("{\"ok\":true,\"app\":\"stub\"}");
                break;
            case WORD_DRIVER_SCREENSHOT:
                RenderScene(scene);
                if (BmpWriteRgba(cmd.path, (const Uint8 *)scene->pixels,
                                 STUB_W, STUB_H, scene->pitch)) {
                    char reply[1200];
                    snprintf(reply, sizeof(reply),
                             "{\"ok\":true,\"width\":%d,\"height\":%d}",
                             STUB_W, STUB_H);
                    WordDriverReply(reply);
                } else {
                    WordDriverReplyError("screenshot write failed");
                }
                break;
            case WORD_DRIVER_KEY:
                DriverInjectKey(cmd.key, cmd.mods, cmd.action);
                WordDriverReplyOk();
                break;
            case WORD_DRIVER_TEXT: {
                size_t i;
                for (i = 0; cmd.text[i] != '\0'; ++i) {
                    AppHandleChar(cmd.text[i]);
                }
                WordDriverReplyOk();
                break;
            }
            case WORD_DRIVER_MOUSE:
                DriverInjectMouse(&cmd);
                WordDriverReplyOk();
                break;
            case WORD_DRIVER_REPAINT:
                RenderScene(scene);
                WordDriverReplyOk();
                break;
            case WORD_DRIVER_WAIT_IDLE:
                wait_idle_pending = 1;
                break;
            case WORD_DRIVER_QUIT:
                WordDriverReplyOk();
                g_running = 0;
                break;
            default:
                WordDriverReplyError("unknown command");
                break;
            }
        }

        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
            case SDL_QUIT:
                g_running = 0;
                break;
            case SDL_TEXTINPUT:
                AppHandleChar(ev.text.text[0]);
                break;
            case SDL_KEYDOWN:
                AppHandleKey(ev.key.keysym.sym, ev.key.keysym.mod);
                break;
            case SDL_MOUSEBUTTONDOWN:
                AppHandleMouseDown(ev.button.x, ev.button.y);
                break;
            default:
                break;
            }
        }

        if (wait_idle_pending) {
            wait_idle_pending = 0;
            WordDriverReplyOk();
        }

        RenderScene(scene);
        if (window != NULL) {
            SDL_Surface *ws = SDL_GetWindowSurface(window);
            if (ws != NULL) {
                SDL_BlitSurface(scene, NULL, ws, NULL);
                SDL_UpdateWindowSurface(window);
            }
        }
        SDL_Delay(10);
    }

    WordDriverShutdown();
    SDL_FreeSurface(scene);
    if (window != NULL) {
        SDL_DestroyWindow(window);
    }
    SDL_Quit();
    return 0;
}
