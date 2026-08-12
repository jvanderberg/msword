/* Process-local implementation of the legacy Win16 hook API used by Word.
 * It intentionally does not model system/global hooks or cross-thread
 * injection.  Word installs message-filter and journal-playback callbacks
 * in this one UI thread, for which a small per-type chain is sufficient. */

#include <string.h>

#include "wb_internal.h"

#define WB_HOOK_TYPE_MIN WH_MSGFILTER
#define WB_HOOK_TYPE_MAX 7 /* legacy WH_WINDOWMGR */
#define WB_HOOK_TYPE_COUNT (WB_HOOK_TYPE_MAX - WB_HOOK_TYPE_MIN + 1)
#define WB_HOOK_CHAIN_MAX 8

typedef LRESULT (CALLBACK *WBHookProc)(int, WPARAM, LPARAM);

typedef struct WBHookChain {
    FARPROC proc[WB_HOOK_CHAIN_MAX];
    int count;
} WBHookChain;

static WBHookChain g_hook_chains[WB_HOOK_TYPE_COUNT];

static WBHookChain *WBHookChainForType(int type) {
    if (type < WB_HOOK_TYPE_MIN || type > WB_HOOK_TYPE_MAX) {
        return NULL;
    }
    return &g_hook_chains[type - WB_HOOK_TYPE_MIN];
}

FARPROC SetWindowsHook(int type, FARPROC proc) {
    WBHookChain *chain = WBHookChainForType(type);
    FARPROC previous;
    if (chain == NULL || proc == NULL || chain->count >= WB_HOOK_CHAIN_MAX) {
        return NULL;
    }
    previous = chain->count > 0 ? chain->proc[chain->count - 1] : NULL;
    chain->proc[chain->count++] = proc;
    return previous;
}

BOOL UnhookWindowsHook(int type, FARPROC proc) {
    WBHookChain *chain = WBHookChainForType(type);
    int i;
    if (chain == NULL || proc == NULL) {
        return FALSE;
    }
    for (i = chain->count - 1; i >= 0; --i) {
        if (chain->proc[i] == proc) {
            memmove(&chain->proc[i], &chain->proc[i + 1],
                    (size_t)(chain->count - i - 1) * sizeof(chain->proc[0]));
            chain->count--;
            return TRUE;
        }
    }
    return FALSE;
}

LRESULT DefHookProc(int code, WPARAM wParam, LPARAM lParam, FARPROC *next) {
    FARPROC proc = next != NULL ? *next : NULL;
    return proc != NULL ? ((WBHookProc)proc)(code, wParam, lParam) : 0;
}

LRESULT CallNextHookEx(HANDLE hook, int code, WPARAM wParam, LPARAM lParam) {
    FARPROC proc = (FARPROC)hook;
    int t, i;
    if (proc == NULL) {
        return 0;
    }
    for (t = 0; t < WB_HOOK_TYPE_COUNT; ++t) {
        WBHookChain *chain = &g_hook_chains[t];
        for (i = chain->count - 1; i >= 0; --i) {
            if (chain->proc[i] == proc) {
                return i > 0
                           ? ((WBHookProc)chain->proc[i - 1])(
                                 code, wParam, lParam)
                           : 0;
            }
        }
    }
    return 0;
}

LRESULT WBDispatchHook(int type, int code, WPARAM wParam, LPARAM lParam) {
    WBHookChain *chain = WBHookChainForType(type);
    if (chain == NULL || chain->count == 0) {
        return 0;
    }
    return ((WBHookProc)chain->proc[chain->count - 1])(
        code, wParam, lParam);
}
