/* wb_dialog.c — module resolution + dialog-path support for the SDM
 * (Standard Dialog Manager) frontier.
 *
 * The x64 runtime layer's MoveCmds (opus_asm_movecmds.c) resolves every
 * command function through GetProcAddress(GetModuleHandleW(NULL), name).
 * The weak stubs returned NULL, so every (*pfnCmd)() call in CmdExecCmb
 * jumped to 0.  Implement the module APIs for real over dlsym. */

#include <windows.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>

/* A dereferenceable dummy module handle (gotcha #6). */
static int wb_module_self;

HMODULE GetModuleHandleA(LPCSTR name)
{
    (void)name;   /* Only the running executable exists. */
    return (HMODULE)&wb_module_self;
}

HMODULE GetModuleHandleW(const wchar_t *name)
{
    (void)name;
    return (HMODULE)&wb_module_self;
}

FARPROC GetProcAddress(HMODULE module, LPCSTR name)
{
    void *sym;
    (void)module;
    if ((uintptr_t)name < 0x10000)   /* NULL or Win16 ordinal import */
        return NULL;
    sym = dlsym(RTLD_MAIN_ONLY, name);
    if (sym == NULL)
        sym = dlsym(RTLD_DEFAULT, name);
    if (sym == NULL && getenv("WB_TRACE"))
        fprintf(stderr, "[wb_dialog] GetProcAddress miss: %s\n", name);
    return (FARPROC)sym;
}
