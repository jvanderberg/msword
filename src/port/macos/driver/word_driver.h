#pragma once

/*
 * Test/automation driver channel for the macOS port.
 *
 * When the environment variable WORD_DRIVER_SOCKET names a filesystem path,
 * the application listens on a Unix domain socket at that path and accepts
 * line-delimited JSON commands from a harness. The platform backend polls
 * for commands each frame, translates them into synthetic input or
 * screenshot requests, and replies with one JSON line per command.
 *
 * Commands:
 *   {"cmd":"ping"}
 *   {"cmd":"screenshot","path":"/tmp/shot.bmp"}
 *   {"cmd":"key","key":"a","mods":"cmd+shift","action":"press"}
 *   {"cmd":"text","text":"Hello, world"}
 *   {"cmd":"mouse","x":100,"y":200,"action":"click","button":"left"}
 *   {"cmd":"mouse","y":-1,"action":"wheel"}  (signed wheel notches)
 *   {"cmd":"state"}   (cpFirst/cpLim/fIns/fOn/fHidden/xpFirst/xpLim,
 *                       insertion xw/yw/dyp, docCpMac, and focusClass)
 *   {"cmd":"props","cp":42} (character/paragraph properties at CP)
 *   {"cmd":"char","cp":42} (raw document character at CP)
 *   {"cmd":"exec","bcm":1355} (allowlisted engine formatting command)
 *   {"cmd":"repaint"} (invalidate and synchronously repaint the focused view)
 *   {"cmd":"native_menu","action":"snapshot"}
 *   {"cmd":"native_menu","action":"invoke","text":"Edit/Undo"}
 *   {"cmd":"wait_idle"}
 *   {"cmd":"quit"}
 *
 * The channel is transport + parsing only; interpretation belongs to the
 * platform backend so the same protocol drives both the stub app and Word.
 */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum WordDriverCmd {
    WORD_DRIVER_NONE = 0,
    WORD_DRIVER_PING,
    WORD_DRIVER_SCREENSHOT,
    WORD_DRIVER_KEY,
    WORD_DRIVER_TEXT,
    WORD_DRIVER_MOUSE,
    WORD_DRIVER_STATE,
    WORD_DRIVER_PROPS,
    WORD_DRIVER_CHAR,
    WORD_DRIVER_EXEC,
    WORD_DRIVER_REPAINT,
    WORD_DRIVER_NATIVE_MENU,
    WORD_DRIVER_WAIT_IDLE,
    WORD_DRIVER_QUIT,
    WORD_DRIVER_UNKNOWN
} WordDriverCmd;

typedef struct WordDriverEvent {
    WordDriverCmd cmd;
    int x;
    int y;
    int cp;             /* document position for semantic property queries */
    int bcm;            /* allowlisted engine command for semantic scenarios */
    char key[64];      /* key name: "a", "return", "left", "f1", ... */
    char mods[64];     /* "+"-separated: "cmd+shift", "ctrl", or "alt" */
    char action[16];   /* key press/down/up; mouse click/down/up/move/wheel/... */
    char button[16];   /* left|right|middle */
    char text[1024];   /* UTF-8 text for "text" command */
    char path[1024];   /* output path for "screenshot" */
} WordDriverEvent;

/* Returns 1 if driver mode is active (socket created and listening). */
int WordDriverInit(void);
int WordDriverActive(void);

/* Non-blocking. Returns 1 and fills *event when a command is available. */
int WordDriverPoll(WordDriverEvent *event);

/* Send one reply line (a complete JSON object, no trailing newline needed). */
void WordDriverReply(const char *json);
void WordDriverReplyOk(void);
void WordDriverReplyError(const char *message);

void WordDriverShutdown(void);

#ifdef __cplusplus
}
#endif
