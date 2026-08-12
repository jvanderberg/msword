#pragma once

/*
 * Shim for the MSVC <direct.h> directory API used by the Opus file layer.
 * Maps the _-prefixed MSVC spellings onto POSIX equivalents.
 */

#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

static __inline int _chdir(const char *path) { return chdir(path); }
static __inline char *_getcwd(char *buf, int size) {
    return getcwd(buf, (size_t)size);
}
static __inline int _mkdir(const char *path) {
    extern int mkdir(const char *, unsigned short);
    return mkdir(path, 0777);
}
static __inline int _rmdir(const char *path) { return rmdir(path); }

/* MSVC _getdcwd(drive, buf, size): drive 0 == current. No drive letters on
 * POSIX, so ignore the drive and return the process working directory. */
static __inline char *_getdcwd(int drive, char *buf, int size) {
    (void)drive;
    return getcwd(buf, (size_t)size);
}

#ifdef __cplusplus
}
#endif
