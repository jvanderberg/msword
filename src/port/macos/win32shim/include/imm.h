#ifndef OPUS_MACOS_IMM_H
#define OPUS_MACOS_IMM_H

#include <windows.h>

typedef HANDLE HIMC;

#define GCS_RESULTSTR 0x0800

#ifdef __cplusplus
extern "C" {
#endif

HIMC ImmGetContext(HWND window);
BOOL ImmReleaseContext(HWND window, HIMC context);
LONG ImmGetCompositionStringW(HIMC context, DWORD index, LPVOID buffer,
                              DWORD bytes);

#ifdef __cplusplus
}
#endif

#endif
