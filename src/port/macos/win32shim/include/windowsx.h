#pragma once

/*
 * Shim for the <windowsx.h> message-cracker helpers the win95 chrome layer
 * uses. Only the parameter-extraction macros are needed so far.
 */

#include <windows.h>

#define GET_X_LPARAM(lp) ((int)(short)LOWORD(lp))
#define GET_Y_LPARAM(lp) ((int)(short)HIWORD(lp))
#define GET_KEYSTATE_WPARAM(wp) ((WORD)LOWORD(wp))
#define GET_WHEEL_DELTA_WPARAM(wp) ((short)HIWORD(wp))

#define GET_WM_COMMAND_ID(wp, lp) LOWORD(wp)
#define GET_WM_COMMAND_HWND(wp, lp) ((HWND)(lp))
#define GET_WM_COMMAND_CMD(wp, lp) HIWORD(wp)
