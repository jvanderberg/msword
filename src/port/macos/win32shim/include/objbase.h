#pragma once

/* Minimal COM identity surface needed by the shared staging-path code. */
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _GUID {
    DWORD Data1;
    WORD Data2;
    WORD Data3;
    BYTE Data4[8];
} GUID;

HRESULT CoCreateGuid(GUID *guid);

#ifdef __cplusplus
}
#endif
