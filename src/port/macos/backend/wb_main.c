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

/* The SDM runtime owns the native combo/list controls, but Microsoft's
 * original callbacks own the font/point-size/color/style lists and the
 * text<->value conversions.  The Windows build registers these in its
 * wWinMain probe (opus_original_startup_probe.cpp); mirror that here or
 * ribbon combo picks apply the raw list INDEX as the property value
 * (e.g. "12 pt" applied as hps 4 == 2pt). */
typedef unsigned short (*WBListProcT)();
typedef int (*WBFontValueT)(const char *);
typedef void (*WBFontNameFromValueT)();
extern void OpusRegisterOriginalDialogCallbacks(
    WBListProcT, WBListProcT, WBListProcT, WBListProcT, WBListProcT,
    WBFontValueT, WBFontValueT, WBFontNameFromValueT);
extern unsigned short WListFontName();
extern unsigned short WListFontSize();
extern unsigned short WListStyles();
extern unsigned short Look1WListEntbl();
extern unsigned short WListMacros();
extern int OpusX64FtcFromFontName(const char *);
extern int OpusX64HpsFromFontSize(const char *);
extern void OpusX64FontNameFromFtc();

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

    OpusRegisterOriginalDialogCallbacks(WListFontName, WListFontSize,
                                        WListStyles, Look1WListEntbl,
                                        WListMacros,
                                        OpusX64FtcFromFontName,
                                        OpusX64HpsFromFontSize,
                                        OpusX64FontNameFromFtc);

    return OpusOriginalWinMain((HINSTANCE)1, NULL, command_line, 1 /*SW_SHOWNORMAL*/);
}
