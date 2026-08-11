/*
 * macOS entry point for WORD1. The Windows build wraps the engine's
 * OpusOriginalWinMain (src/Opus/wproc.c) via opus_original_startup_probe;
 * here a plain main() plays that role: join argv into the Win16-style
 * command line and hand control to the original WinMain.
 */

#include <execinfo.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <windows.h>

static void CrashHandler(int sig) {
    void *frames[32];
    int count = backtrace(frames, 32);
    fprintf(stderr, "\n=== signal %d ===\n", sig);
    backtrace_symbols_fd(frames, count, STDERR_FILENO);
    _exit(128 + sig);
}

extern int OpusOriginalWinMain(HINSTANCE instance, HINSTANCE previous,
                               LPSTR command_line, int show);

int main(int argc, char **argv) {
    static char command_line[1024];
    int i;

    signal(SIGTRAP, CrashHandler);
    signal(SIGSEGV, CrashHandler);
    signal(SIGBUS, CrashHandler);
    signal(SIGILL, CrashHandler);
    signal(SIGABRT, CrashHandler);

    for (i = 1; i < argc; ++i) {
        if (i > 1) {
            strlcat(command_line, " ", sizeof(command_line));
        }
        strlcat(command_line, argv[i], sizeof(command_line));
    }

    return OpusOriginalWinMain((HINSTANCE)1, NULL, command_line, 1 /*SW_SHOWNORMAL*/);
}
