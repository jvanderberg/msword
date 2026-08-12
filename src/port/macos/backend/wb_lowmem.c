/*
 * 32-bit handle registry.
 *
 * Win64 guarantees USER/GDI handle values fit in 32 bits, and the Opus
 * engine relies on that: many internal K&R functions pass handles through
 * implicit-int declarations, which truncate to 32 bits on LP64. Apple
 * Silicon cannot map memory below 4GB (fixed page-zero), so instead every
 * handle that crosses the API boundary is a small value from this registry
 * and is translated back to the backend struct pointer on entry.
 *
 * Encoded handles look like 0x0001xxx0; WBHandleDecode also accepts raw
 * struct pointers so backend-internal calls keep working.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wb_internal.h"

#define WB_HANDLE_BASE 0x00010000u
#define WB_HANDLE_MAX 65536u

static void *g_slots[WB_HANDLE_MAX];
static unsigned g_next_slot = 1; /* slot 0 unused so no handle is NULL-ish */

void *WBHandleEncode(void *ptr) {
    unsigned i;
    if (ptr == NULL) {
        return NULL;
    }
    if ((uintptr_t)ptr < 0x100000000ull) {
        return ptr; /* already an encoded handle */
    }
    /* Linear probe from the bump cursor; handle churn is low. */
    for (i = 1; i < g_next_slot; ++i) {
        if (g_slots[i] == ptr) {
            return (void *)(uintptr_t)(WB_HANDLE_BASE + i * 16u);
        }
    }
    if (g_next_slot >= WB_HANDLE_MAX) {
        fprintf(stderr, "wb_handle: registry exhausted\n");
        return NULL;
    }
    i = g_next_slot++;
    g_slots[i] = ptr;
    return (void *)(uintptr_t)(WB_HANDLE_BASE + i * 16u);
}

void *WBHandleDecode(void *handle) {
    uintptr_t v = (uintptr_t)handle;
    if (v >= 0x100000000ull) {
        return handle; /* raw backend pointer (internal call) */
    }
    if (v >= WB_HANDLE_BASE && (v & 0xfu) == 0) {
        unsigned i = (unsigned)((v - WB_HANDLE_BASE) / 16u);
        if (i < WB_HANDLE_MAX && g_slots[i] != NULL) {
            return g_slots[i];
        }
    }
    return NULL;
}

void WBHandleRelease(void *ptr) {
    unsigned i;
    for (i = 1; i < g_next_slot; ++i) {
        if (g_slots[i] == ptr) {
            g_slots[i] = NULL;
            return;
        }
    }
}

/* Allocation stays on the normal heap; registration happens lazily when a
 * handle first crosses the boundary through WBHandleEncode. */
void *WBLowAlloc(size_t size) { return calloc(1, size); }

void WBLowFree(void *block) {
    WBHandleRelease(block);
    free(block);
}
