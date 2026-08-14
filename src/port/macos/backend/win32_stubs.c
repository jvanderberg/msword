/*
 * win32_stubs.c -- weak default implementations for every function declared
 * in the win32 shim header (src/port/macos/win32shim/include/windows.h).
 *
 * Every definition is __attribute__((weak)) so a real backend implementation
 * overrides it at link time without conflict.
 *
 * - Kernel-side services (memory, files, profile, strings, time, paths,
 *   environment) are implemented for real over POSIX/libc.
 * - GUI/GDI/USER surface is stubbed to the documented failure/benign value,
 *   logging once per function to stderr on first call so runtime traces show
 *   exactly which APIs the app exercises.
 */

#include <windows.h>
#include <objbase.h>
#include <imm.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <libgen.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>

#define WEAK __attribute__((weak))

/* Log once per stub so traces show which APIs the app exercises. */
#define STUB_LOG() \
    do { \
        static int logged__; \
        if (!logged__) { \
            logged__ = 1; \
            fprintf(stderr, "[stub] %s\n", __func__); \
        } \
    } while (0)

/* ---- last error -------------------------------------------------------- */

static _Thread_local DWORD stub_last_error;

WEAK DWORD GetLastError(void) { return stub_last_error; }
WEAK void SetLastError(DWORD code) { stub_last_error = code; }

/* ---- virtual DOS drive: C:\ maps to the executable's directory --------- */
/*
 * The Opus engine canonicalizes every filename to DOS form ("X:\PATH\",
 * uppercase, backslashes) and its normalizer rejects path components that
 * begin with '.', so raw POSIX paths (e.g. anything under ~/.paseo) can
 * never round-trip through the engine.  Instead the port boundary speaks
 * DOS: GetModuleFileNameA / CchCurSzPathNat hand the engine "C:\..." paths
 * rooted at the executable's directory, and stub_path() translates them
 * back to POSIX at every open/stat/chdir boundary.
 */

const char *WBDosRootDir(void) {
    static char root[PATH_MAX];
    if (root[0] == '\0') {
        char exe[PATH_MAX];
        uint32_t exe_size = sizeof(exe);
        const char *env = getenv("WB_DOS_ROOT");
        if (env != NULL && env[0] != '\0') {
            strlcpy(root, env, sizeof(root));
        } else if (_NSGetExecutablePath(exe, &exe_size) == 0) {
            char resolved[PATH_MAX];
            if (realpath(exe, resolved) == NULL) strlcpy(resolved, exe, sizeof(resolved));
            char *slash = strrchr(resolved, '/');
            if (slash != NULL && slash != resolved) *slash = '\0';
            strlcpy(root, resolved, sizeof(root));
        } else {
            strlcpy(root, "/tmp", sizeof(root));
        }
        /* no trailing slash */
        size_t len = strlen(root);
        while (len > 1 && root[len - 1] == '/') root[--len] = '\0';
    }
    return root;
}

/* Convert a POSIX path into engine-facing DOS form ("C:\REL"). Paths not
 * under the root map to "C:\" (the engine only needs *some* valid dir). */
DWORD WBDosPathFromPosix(const char *posix, char *out, DWORD size) {
    const char *root = WBDosRootDir();
    size_t rlen = strlen(root);
    const char *rel = "";
    if (posix != NULL && strncmp(posix, root, rlen) == 0 &&
        (posix[rlen] == '/' || posix[rlen] == '\0')) {
        rel = posix + rlen;
        if (*rel == '/') rel++;
    }
    size_t need = 3 + strlen(rel);
    if (out == NULL || size <= need) return (DWORD)(need + 1);
    memcpy(out, "C:\\", 3);
    size_t o = 3;
    for (const char *p = rel; *p != '\0'; ++p) {
        out[o++] = (*p == '/') ? '\\' : *p;
    }
    out[o] = '\0';
    return (DWORD)o;
}

static const char *stub_path(const char *path) {
    /* Rotating buffers: rename/CopyFile call stub_path twice per call. */
    static char bufs[4][1040];
    static unsigned next_buf;
    char *buf;
    size_t i, o = 0;
    int has_backslash = 0, has_drive = 0;
    if (path == NULL) {
        return path;
    }
    if (((path[0] >= 'A' && path[0] <= 'Z') ||
         (path[0] >= 'a' && path[0] <= 'z')) &&
        path[1] == ':') {
        path += 2;
        has_drive = 1;
        if (path[0] == '\0') return WBDosRootDir();
    }
    for (i = 0; path[i] != '\0'; ++i) {
        if (path[i] == '\\') { has_backslash = 1; break; }
    }
    if (!has_backslash && !has_drive) {
        return path;
    }
    buf = bufs[next_buf++ & 3u];
    if (has_drive) {
        /* "C:\FOO" → "<root>/FOO"; drive-relative "C:FOO" → "<root>/FOO" */
        const char *root = WBDosRootDir();
        size_t rlen = strlen(root);
        if (rlen > sizeof(bufs[0]) - 2) rlen = sizeof(bufs[0]) - 2;
        memcpy(buf, root, rlen);
        o = rlen;
        if (path[0] != '\\' && path[0] != '/') buf[o++] = '/';
    }
    for (i = 0; path[i] != '\0' && o < sizeof(bufs[0]) - 1; ++i) {
        buf[o++] = (path[i] == '\\') ? '/' : path[i];
    }
    buf[o] = '\0';
    return buf;
}

/* ---- global / heap memory: real, size tracked in a small header -------- */

#define STUB_MEM_MAGIC 0x4F70754DU /* 'OpuM' */

typedef struct StubMemHeader {
    DWORD magic;
    DWORD pad;
    SIZE_T size;
} StubMemHeader;

/* Header is 16 bytes; payload stays 16-byte aligned. */

static void *stub_mem_alloc(SIZE_T bytes, int zero) {
    StubMemHeader *head = malloc(sizeof(StubMemHeader) + bytes);
    if (head == NULL) return NULL;
    head->magic = STUB_MEM_MAGIC;
    head->pad = 0;
    head->size = bytes;
    if (zero) memset(head + 1, 0, bytes);
    return head + 1;
}

static StubMemHeader *stub_mem_header(const void *mem) {
    if (mem == NULL) return NULL;
    StubMemHeader *head = (StubMemHeader *)mem - 1;
    return head->magic == STUB_MEM_MAGIC ? head : NULL;
}

WEAK HGLOBAL GlobalAlloc(UINT flags, SIZE_T bytes) {
    return (HGLOBAL)stub_mem_alloc(bytes, (flags & GMEM_ZEROINIT) != 0);
}

WEAK HGLOBAL GlobalReAlloc(HGLOBAL mem, SIZE_T bytes, UINT flags) {
    StubMemHeader *head = stub_mem_header(mem);
    if (head == NULL) return NULL;
    SIZE_T old_size = head->size;
    StubMemHeader *grown = realloc(head, sizeof(StubMemHeader) + bytes);
    if (grown == NULL) return NULL;
    if ((flags & GMEM_ZEROINIT) && bytes > old_size) {
        memset((char *)(grown + 1) + old_size, 0, bytes - old_size);
    }
    grown->size = bytes;
    return (HGLOBAL)(grown + 1);
}

WEAK LPVOID GlobalLock(HGLOBAL mem) { return (LPVOID)mem; }
WEAK BOOL GlobalUnlock(HGLOBAL mem) {
    (void)mem;
    return FALSE; /* lock count reached zero */
}

WEAK HGLOBAL GlobalFree(HGLOBAL mem) {
    StubMemHeader *head = stub_mem_header(mem);
    if (head == NULL) return mem; /* failure: return the handle */
    free(head);
    return NULL;
}

WEAK SIZE_T GlobalSize(HGLOBAL mem) {
    StubMemHeader *head = stub_mem_header(mem);
    return head != NULL ? head->size : 0;
}

WEAK HGLOBAL GlobalHandle(LPCVOID pointer) {
    return stub_mem_header(pointer) != NULL ? (HGLOBAL)pointer : NULL;
}

WEAK UINT GlobalFlags(HGLOBAL mem) {
    return stub_mem_header(mem) != NULL ? 0 : GMEM_INVALID_HANDLE;
}

WEAK HANDLE GetProcessHeap(void) { return (HANDLE)(ULONG_PTR)1; }
WEAK HANDLE GetCurrentProcess(void) { return (HANDLE)(LONG_PTR)-1; }

WEAK LPVOID HeapAlloc(HANDLE heap, DWORD flags, SIZE_T bytes) {
    (void)heap;
    return stub_mem_alloc(bytes, (flags & HEAP_ZERO_MEMORY) != 0);
}

WEAK LPVOID HeapReAlloc(HANDLE heap, DWORD flags, LPVOID mem, SIZE_T bytes) {
    (void)heap;
    if (mem == NULL) return HeapAlloc(heap, flags, bytes);
    StubMemHeader *head = stub_mem_header(mem);
    if (head == NULL) return NULL;
    SIZE_T old_size = head->size;
    StubMemHeader *grown = realloc(head, sizeof(StubMemHeader) + bytes);
    if (grown == NULL) return NULL;
    if ((flags & HEAP_ZERO_MEMORY) && bytes > old_size) {
        memset((char *)(grown + 1) + old_size, 0, bytes - old_size);
    }
    grown->size = bytes;
    return grown + 1;
}

WEAK BOOL HeapFree(HANDLE heap, DWORD flags, LPVOID mem) {
    (void)heap;
    (void)flags;
    if (mem == NULL) return TRUE;
    StubMemHeader *head = stub_mem_header(mem);
    if (head == NULL) return FALSE;
    free(head);
    return TRUE;
}

WEAK SIZE_T HeapSize(HANDLE heap, DWORD flags, LPCVOID mem) {
    (void)heap;
    (void)flags;
    StubMemHeader *head = stub_mem_header(mem);
    return head != NULL ? head->size : (SIZE_T)-1;
}

WEAK SIZE_T HeapCompact(HANDLE heap, DWORD flags) {
    (void)heap;
    (void)flags;
    return 0;
}

/* ---- SRW locks: one pthread mutex, lazily created ---------------------- */

static pthread_mutex_t *stub_srw_mutex(PSRWLOCK lock) {
    if (lock->opaque == NULL) {
        pthread_mutex_t *mutex = malloc(sizeof(*mutex));
        pthread_mutex_init(mutex, NULL);
        if (!__sync_bool_compare_and_swap(&lock->opaque, NULL, mutex)) {
            pthread_mutex_destroy(mutex);
            free(mutex);
        }
    }
    return (pthread_mutex_t *)lock->opaque;
}

WEAK void AcquireSRWLockExclusive(PSRWLOCK lock) {
    pthread_mutex_lock(stub_srw_mutex(lock));
}
WEAK void ReleaseSRWLockExclusive(PSRWLOCK lock) {
    pthread_mutex_unlock(stub_srw_mutex(lock));
}
WEAK void AcquireSRWLockShared(PSRWLOCK lock) {
    pthread_mutex_lock(stub_srw_mutex(lock));
}
WEAK void ReleaseSRWLockShared(PSRWLOCK lock) {
    pthread_mutex_unlock(stub_srw_mutex(lock));
}

WEAK void RaiseException(DWORD code, DWORD flags, DWORD arg_count,
                         const ULONG_PTR *arguments) {
    (void)flags;
    (void)arg_count;
    (void)arguments;
    fprintf(stderr, "RaiseException(0x%x): aborting\n", code);
    abort();
}

WEAK BOOL TerminateProcess(HANDLE process, UINT exit_code) {
    (void)process;
    _exit((int)exit_code);
}

WEAK DWORD GetCurrentThreadId(void) {
    uint64_t tid = 0;
    pthread_threadid_np(NULL, &tid);
    return (DWORD)tid;
}

/* ---- HFILE (int fd) file api: real over POSIX -------------------------- */

WEAK HFILE _lopen(LPCSTR name, int mode) {
    int flags;
    switch (mode & 0x3) {
        case OF_WRITE: flags = O_WRONLY; break;
        case OF_READWRITE: flags = O_RDWR; break;
        default: flags = O_RDONLY; break;
    }
    int fd = open(stub_path(name), flags);
    return fd < 0 ? HFILE_ERROR : fd;
}

WEAK HFILE _lcreat(LPCSTR name, int attribute) {
    (void)attribute;
    int fd = open(stub_path(name), O_RDWR | O_CREAT | O_TRUNC, 0644);
    return fd < 0 ? HFILE_ERROR : fd;
}

WEAK HFILE _lclose(HFILE file) {
    return close(file) == 0 ? 0 : HFILE_ERROR;
}

WEAK UINT _lread(HFILE file, LPVOID buffer, UINT bytes) {
    ssize_t got = read(file, buffer, bytes);
    return got < 0 ? (UINT)-1 : (UINT)got;
}

WEAK UINT _lwrite(HFILE file, LPCVOID buffer, UINT bytes) {
    ssize_t put = write(file, buffer, bytes);
    return put < 0 ? (UINT)-1 : (UINT)put;
}

WEAK LONG _llseek(HFILE file, LONG offset, int origin) {
    off_t at = lseek(file, offset, origin);
    return at < 0 ? -1 : (LONG)at;
}

WEAK HFILE OpenFile(LPCSTR name, OFSTRUCT *ofs, UINT style) {
    char reopen_name[sizeof(((OFSTRUCT *)0)->szPathName)] = {0};
    LPCSTR effective_name = name;
    /* Win16 callers pass an empty name with OF_REOPEN and expect OpenFile to
       use the path already stored in OFSTRUCT.  Preserve it before refreshing
       the output structure; clearing OFSTRUCT first made an online file look
       absent, so Save deleted its own source before a complete rewrite. */
    if ((style & OF_REOPEN) && (name == NULL || name[0] == '\0') &&
        ofs != NULL) {
        strncpy(reopen_name, ofs->szPathName, sizeof(reopen_name) - 1);
        effective_name = reopen_name;
    }
    const char *path = stub_path(effective_name);
    fprintf(stderr, "[trace] OpenFile('%s' -> '%s', style=0x%x)\n",
            name ? name : "(null)", path ? path : "(null)", style);
    if (ofs != NULL) {
        memset(ofs, 0, sizeof(*ofs));
        ofs->cBytes = sizeof(*ofs);
        strncpy(ofs->szPathName, path, sizeof(ofs->szPathName) - 1);
    }
    if (style & OF_PARSE) return 0;
    if (style & OF_DELETE) {
        return unlink(path) == 0 ? 1 : HFILE_ERROR;
    }
    if (style & OF_EXIST) {
        return access(path, F_OK) == 0 ? 1 : HFILE_ERROR;
    }
    int fd;
    if (style & OF_CREATE) {
        fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    } else {
        int flags;
        switch (style & 0x3) {
            case OF_WRITE: flags = O_WRONLY; break;
            case OF_READWRITE: flags = O_RDWR; break;
            default: flags = O_RDONLY; break;
        }
        fd = open(path, flags);
    }
    if (fd < 0) {
        fprintf(stderr, "[trace] OpenFile FAILED errno=%d (%s)\n", errno,
                strerror(errno));
        if (ofs != NULL) ofs->nErrCode = (WORD)errno;
        return HFILE_ERROR;
    }
    fprintf(stderr, "[trace] OpenFile OK fd=%d\n", fd);
    return fd;
}

/* ---- HANDLE file api: fd encoded 1:1 ------------------------------------
 * Win32 invariant: an HFILE from OpenFile/_lopen and a HANDLE from
 * CreateFileA are the same kernel handle; Word's FDoshndIsFile casts its
 * DOS handle (our POSIX fd) straight to HANDLE for GetFileType.  So the
 * encoding must be identity (fd 0 never appears: stdin holds it). */

static HANDLE stub_fd_to_handle(int fd) {
    return (HANDLE)(intptr_t)fd;
}

static int stub_handle_to_fd(HANDLE h) { return (int)(intptr_t)h; }

WEAK HANDLE CreateFileA(LPCSTR name, DWORD access, DWORD share,
                        void *security, DWORD disposition, DWORD flags,
                        HANDLE template_file) {
    (void)share;
    (void)security;
    (void)flags;
    (void)template_file;
    int oflags;
    if ((access & GENERIC_READ) && (access & GENERIC_WRITE)) {
        oflags = O_RDWR;
    } else if (access & GENERIC_WRITE) {
        oflags = O_WRONLY;
    } else if (access & FILE_APPEND_DATA) {
        oflags = O_WRONLY | O_APPEND;
    } else {
        oflags = O_RDONLY;
    }
    switch (disposition) {
        case CREATE_NEW: oflags |= O_CREAT | O_EXCL; break;
        case CREATE_ALWAYS: oflags |= O_CREAT | O_TRUNC; break;
        case OPEN_ALWAYS: oflags |= O_CREAT; break;
        case TRUNCATE_EXISTING: oflags |= O_TRUNC; break;
        case OPEN_EXISTING: default: break;
    }
    int fd = open(stub_path(name), oflags, 0644);
    if (fd < 0) {
        stub_last_error =
            errno == ENOENT ? ERROR_FILE_NOT_FOUND : ERROR_ACCESS_DENIED;
        return INVALID_HANDLE_VALUE;
    }
    return stub_fd_to_handle(fd);
}

WEAK BOOL ReadFile(HANDLE file, LPVOID buffer, DWORD bytes,
                   LPDWORD read_bytes, void *overlapped) {
    (void)overlapped;
    ssize_t got = read(stub_handle_to_fd(file), buffer, bytes);
    if (got < 0) return FALSE;
    if (read_bytes != NULL) *read_bytes = (DWORD)got;
    return TRUE;
}

WEAK BOOL WriteFile(HANDLE file, LPCVOID buffer, DWORD bytes,
                    LPDWORD written, void *overlapped) {
    (void)overlapped;
    ssize_t put = write(stub_handle_to_fd(file), buffer, bytes);
    if (put < 0) return FALSE;
    if (written != NULL) *written = (DWORD)put;
    return TRUE;
}

WEAK DWORD SetFilePointer(HANDLE file, LONG distance, PLONG high,
                          DWORD method) {
    off_t offset = distance;
    if (high != NULL) offset = ((off_t)*high << 32) | (DWORD)distance;
    int whence = method == FILE_CURRENT ? SEEK_CUR
                 : method == FILE_END   ? SEEK_END
                                        : SEEK_SET;
    off_t at = lseek(stub_handle_to_fd(file), offset, whence);
    if (at < 0) return (DWORD)-1;
    if (high != NULL) *high = (LONG)(at >> 32);
    return (DWORD)at;
}

WEAK BOOL CloseHandle(HANDLE object) {
    if (object == NULL || object == INVALID_HANDLE_VALUE) return FALSE;
    return close(stub_handle_to_fd(object)) == 0;
}

WEAK BOOL FlushFileBuffers(HANDLE file) {
    return fsync(stub_handle_to_fd(file)) == 0;
}

WEAK BOOL ReplaceFileA(LPCSTR replaced, LPCSTR replacement, LPCSTR backup,
                       DWORD flags, LPVOID exclude, LPVOID reserved) {
    (void)backup; (void)flags; (void)exclude; (void)reserved;
    if (replaced == NULL || replacement == NULL) return FALSE;
    return rename(stub_path(replacement), stub_path(replaced)) == 0;
}

WEAK BOOL MoveFileExA(LPCSTR existing, LPCSTR replacement, DWORD flags) {
    (void)flags;
    if (existing == NULL || replacement == NULL) return FALSE;
    return rename(stub_path(existing), stub_path(replacement)) == 0;
}

WEAK DWORD GetCurrentProcessId(void) { return (DWORD)getpid(); }

WEAK DWORD GetFileType(HANDLE file) {
    struct stat st;
    if (fstat(stub_handle_to_fd(file), &st) != 0) return FILE_TYPE_UNKNOWN;
    if (S_ISREG(st.st_mode) || S_ISBLK(st.st_mode)) return FILE_TYPE_DISK;
    if (S_ISCHR(st.st_mode)) return FILE_TYPE_CHAR;
    if (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)) return FILE_TYPE_PIPE;
    return FILE_TYPE_UNKNOWN;
}

/* ---- directory / path / attribute functions: real ---------------------- */

static void stub_unix_to_filetime(time_t t, FILETIME *out);

WEAK BOOL CreateDirectoryA(LPCSTR path, void *security) {
    (void)security;
    return mkdir(stub_path(path), 0755) == 0;
}

WEAK BOOL RemoveDirectoryA(LPCSTR path) { return rmdir(stub_path(path)) == 0; }

WEAK BOOL DeleteFileA(LPCSTR path) { return unlink(stub_path(path)) == 0; }

WEAK BOOL MoveFileA(LPCSTR from, LPCSTR to) {
    return rename(stub_path(from), stub_path(to)) == 0;
}

WEAK BOOL CopyFileA(LPCSTR from, LPCSTR to, BOOL fail_if_exists) {
    int in = open(stub_path(from), O_RDONLY);
    if (in < 0) return FALSE;
    int oflags = O_WRONLY | O_CREAT | (fail_if_exists ? O_EXCL : O_TRUNC);
    int out = open(stub_path(to), oflags, 0644);
    if (out < 0) {
        close(in);
        return FALSE;
    }
    char buffer[65536];
    ssize_t got;
    BOOL ok = TRUE;
    while ((got = read(in, buffer, sizeof(buffer))) > 0) {
        if (write(out, buffer, (size_t)got) != got) {
            ok = FALSE;
            break;
        }
    }
    if (got < 0) ok = FALSE;
    close(in);
    close(out);
    return ok;
}

WEAK DWORD GetFileAttributesA(LPCSTR path) {
    struct stat st;
    if (lstat(stub_path(path), &st) != 0) {
        stub_last_error = errno == ENOENT ? ERROR_FILE_NOT_FOUND
                                         : ERROR_ACCESS_DENIED;
        return INVALID_FILE_ATTRIBUTES;
    }
    DWORD attributes = 0;
    if (S_ISLNK(st.st_mode)) attributes |= FILE_ATTRIBUTE_REPARSE_POINT;
    if (S_ISDIR(st.st_mode)) attributes |= FILE_ATTRIBUTE_DIRECTORY;
    if ((st.st_mode & S_IWUSR) == 0) attributes |= FILE_ATTRIBUTE_READONLY;
    if (attributes == 0) attributes = FILE_ATTRIBUTE_NORMAL;
    stub_last_error = ERROR_SUCCESS;
    return attributes;
}

WEAK BOOL GetFileAttributesExA(LPCSTR path, GET_FILEEX_INFO_LEVELS level,
                               LPVOID information) {
    if (path == NULL || information == NULL || level != GetFileExInfoStandard) {
        stub_last_error = ERROR_INVALID_PARAMETER;
        return FALSE;
    }
    struct stat st;
    if (lstat(stub_path(path), &st) != 0) {
        stub_last_error = errno == ENOENT ? ERROR_FILE_NOT_FOUND
                                         : ERROR_ACCESS_DENIED;
        return FALSE;
    }
    WIN32_FILE_ATTRIBUTE_DATA *data = information;
    memset(data, 0, sizeof(*data));
    if (S_ISLNK(st.st_mode))
        data->dwFileAttributes |= FILE_ATTRIBUTE_REPARSE_POINT;
    if (S_ISDIR(st.st_mode))
        data->dwFileAttributes |= FILE_ATTRIBUTE_DIRECTORY;
    if ((st.st_mode & S_IWUSR) == 0)
        data->dwFileAttributes |= FILE_ATTRIBUTE_READONLY;
    if (data->dwFileAttributes == 0)
        data->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    stub_unix_to_filetime(st.st_ctime, &data->ftCreationTime);
    stub_unix_to_filetime(st.st_atime, &data->ftLastAccessTime);
    stub_unix_to_filetime(st.st_mtime, &data->ftLastWriteTime);
    data->nFileSizeLow = (DWORD)st.st_size;
    data->nFileSizeHigh = (DWORD)((ULONGLONG)st.st_size >> 32);
    stub_last_error = ERROR_SUCCESS;
    return TRUE;
}

WEAK UINT GetDriveTypeA(LPCSTR root) {
    (void)root;
    return DRIVE_FIXED;
}

WEAK DWORD GetFullPathNameA(LPCSTR name, DWORD size, LPSTR out,
                            LPSTR *file_part) {
    const char *path = stub_path(name);
    char full[PATH_MAX];
    if (path[0] == '/') {
        strncpy(full, path, sizeof(full) - 1);
        full[sizeof(full) - 1] = '\0';
    } else {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd)) == NULL) return 0;
        snprintf(full, sizeof(full), "%s/%s", cwd, path);
    }
    DWORD needed = (DWORD)strlen(full);
    if (out == NULL || size <= needed) return needed + 1;
    memcpy(out, full, needed + 1);
    if (file_part != NULL) {
        char *slash = strrchr(out, '/');
        *file_part = slash != NULL ? slash + 1 : out;
    }
    return needed;
}

WEAK DWORD GetCurrentDirectoryA(DWORD size, LPSTR out) {
    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) == NULL) return 0;
    /* Engine-facing DOS form on the virtual C: drive. */
    return WBDosPathFromPosix(cwd, out, size);
}

WEAK BOOL SetCurrentDirectoryA(LPCSTR path) {
    return chdir(stub_path(path)) == 0;
}

WEAK DWORD GetTempPathA(DWORD size, LPSTR out) {
    static const char tmp[] = "C:\\W95TEMP\\";
    const DWORD needed = (DWORD)(sizeof(tmp) - 1);
    /* Keep host paths out of Win16's 120-byte OFSTRUCT and filename buffers.
       The filesystem boundary maps this short DOS path below the executable. */
    (void)CreateDirectoryA("C:\\W95TEMP", NULL);
    if (out == NULL || size <= needed) return needed + 1;
    memcpy(out, tmp, sizeof(tmp));
    return needed;
}

WEAK UINT GetTempFileNameA(LPCSTR dir, LPCSTR prefix, UINT unique,
                           LPSTR out) {
    static UINT next_unique;
    const char *base = dir != NULL ? dir : "C:\\W95TEMP";
    const char *pre = prefix != NULL ? prefix : "tmp";
    const char separator = strchr(base, '\\') != NULL ? '\\' : '/';
    if (unique != 0) {
        snprintf(out, MAX_PATH, "%s%s%.3s%04X.TMP", base,
                 base[strlen(base) - 1] == separator ? "" :
                     (separator == '\\' ? "\\" : "/"), pre,
                 unique & 0xFFFF);
        return unique;
    }
    if (next_unique == 0) next_unique = (UINT)(getpid() & 0xFFFF) | 1;
    for (UINT attempt = next_unique; attempt != 0;
         attempt = (attempt + 1) & 0xFFFF) {
        snprintf(out, MAX_PATH, "%s%s%.3s%04X.TMP", base,
                 base[strlen(base) - 1] == separator ? "" :
                     (separator == '\\' ? "\\" : "/"), pre, attempt);
        int fd = open(stub_path(out), O_CREAT | O_EXCL | O_RDWR, 0644);
        if (fd >= 0) {
            close(fd);
            next_unique = (attempt + 1) & 0xFFFF;
            if (next_unique == 0) next_unique = 1;
            return attempt;
        }
        if (errno != EEXIST) break;
    }
    return 0;
}

WEAK BOOL GetDiskFreeSpaceExA(LPCSTR path, ULARGE_INTEGER *free_caller,
                              ULARGE_INTEGER *total,
                              ULARGE_INTEGER *free_total) {
    struct statvfs vfs;
    const char *p = path != NULL ? stub_path(path) : ".";
    if (statvfs(p, &vfs) != 0) return FALSE;
    ULONGLONG frsize = vfs.f_frsize;
    if (free_caller != NULL) free_caller->QuadPart = frsize * vfs.f_bavail;
    if (total != NULL) total->QuadPart = frsize * vfs.f_blocks;
    if (free_total != NULL) free_total->QuadPart = frsize * vfs.f_bfree;
    return TRUE;
}

/* ---- environment ------------------------------------------------------- */

WEAK DWORD GetEnvironmentVariableA(LPCSTR name, LPSTR out, DWORD size) {
    const char *value = getenv(name);
    if (value == NULL) {
        stub_last_error = ERROR_FILE_NOT_FOUND;
        return 0;
    }
    DWORD needed = (DWORD)strlen(value);
    if (out == NULL || size <= needed) return needed + 1;
    memcpy(out, value, needed + 1);
    return needed;
}

WEAK BOOL SetEnvironmentVariableA(LPCSTR name, LPCSTR value) {
    if (value == NULL) return unsetenv(name) == 0;
    return setenv(name, value, 1) == 0;
}

/* ---- find-first / find-next: real over opendir + fnmatch --------------- */

typedef struct StubFind {
    DIR *dir;
    char directory[PATH_MAX];
    char pattern[MAX_PATH];
} StubFind;

static void stub_unix_to_filetime(time_t t, FILETIME *out) {
    ULONGLONG ticks =
        ((ULONGLONG)t + 11644473600ULL) * 10000000ULL;
    out->dwLowDateTime = (DWORD)ticks;
    out->dwHighDateTime = (DWORD)(ticks >> 32);
}

static BOOL stub_find_fill(StubFind *find, WIN32_FIND_DATAA *data) {
    struct dirent *entry;
    while ((entry = readdir(find->dir)) != NULL) {
        if (fnmatch(find->pattern, entry->d_name, FNM_CASEFOLD) != 0) {
            continue;
        }
        char full[PATH_MAX];
        snprintf(full, sizeof(full), "%s/%s", find->directory, entry->d_name);
        struct stat st;
        if (stat(full, &st) != 0) continue;
        memset(data, 0, sizeof(*data));
        data->dwFileAttributes = S_ISDIR(st.st_mode)
                                     ? FILE_ATTRIBUTE_DIRECTORY
                                     : FILE_ATTRIBUTE_NORMAL;
        if ((st.st_mode & S_IWUSR) == 0) {
            data->dwFileAttributes |= FILE_ATTRIBUTE_READONLY;
        }
        stub_unix_to_filetime(st.st_ctime, &data->ftCreationTime);
        stub_unix_to_filetime(st.st_atime, &data->ftLastAccessTime);
        stub_unix_to_filetime(st.st_mtime, &data->ftLastWriteTime);
        data->nFileSizeLow = (DWORD)st.st_size;
        data->nFileSizeHigh = (DWORD)((ULONGLONG)st.st_size >> 32);
        strncpy(data->cFileName, entry->d_name,
                sizeof(data->cFileName) - 1);
        return TRUE;
    }
    return FALSE;
}

WEAK HANDLE FindFirstFileA(LPCSTR pattern, WIN32_FIND_DATAA *data) {
    const char *path = stub_path(pattern);
    StubFind *find = calloc(1, sizeof(*find));
    if (find == NULL) return INVALID_HANDLE_VALUE;
    const char *slash = strrchr(path, '/');
    if (slash != NULL) {
        size_t dir_len = (size_t)(slash - path);
        if (dir_len == 0) dir_len = 1; /* root */
        if (dir_len >= sizeof(find->directory)) {
            dir_len = sizeof(find->directory) - 1;
        }
        memcpy(find->directory, path, dir_len);
        strncpy(find->pattern, slash + 1, sizeof(find->pattern) - 1);
    } else {
        strcpy(find->directory, ".");
        strncpy(find->pattern, path, sizeof(find->pattern) - 1);
    }
    find->dir = opendir(find->directory);
    if (find->dir == NULL || !stub_find_fill(find, data)) {
        if (find->dir != NULL) closedir(find->dir);
        free(find);
        stub_last_error = ERROR_FILE_NOT_FOUND;
        return INVALID_HANDLE_VALUE;
    }
    return (HANDLE)find;
}

WEAK BOOL FindNextFileA(HANDLE handle, WIN32_FIND_DATAA *data) {
    StubFind *find = (StubFind *)handle;
    if (find == NULL || handle == INVALID_HANDLE_VALUE) return FALSE;
    if (!stub_find_fill(find, data)) {
        stub_last_error = ERROR_NO_MORE_FILES;
        return FALSE;
    }
    return TRUE;
}

WEAK BOOL FindClose(HANDLE handle) {
    StubFind *find = (StubFind *)handle;
    if (find == NULL || handle == INVALID_HANDLE_VALUE) return FALSE;
    closedir(find->dir);
    free(find);
    return TRUE;
}

/* ---- time -------------------------------------------------------------- */

WEAK DWORD GetTickCount(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (DWORD)((ULONGLONG)ts.tv_sec * 1000u + (ULONGLONG)ts.tv_nsec / 1000000u);
}

WEAK ULONGLONG GetTickCount64(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (ULONGLONG)ts.tv_sec * 1000u + (ULONGLONG)ts.tv_nsec / 1000000u;
}

WEAK DWORD GetCurrentTime(void) { return GetTickCount(); }

WEAK void GetLocalTime(SYSTEMTIME *out) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm local;
    localtime_r(&tv.tv_sec, &local);
    out->wYear = (WORD)(local.tm_year + 1900);
    out->wMonth = (WORD)(local.tm_mon + 1);
    out->wDayOfWeek = (WORD)local.tm_wday;
    out->wDay = (WORD)local.tm_mday;
    out->wHour = (WORD)local.tm_hour;
    out->wMinute = (WORD)local.tm_min;
    out->wSecond = (WORD)local.tm_sec;
    out->wMilliseconds = (WORD)(tv.tv_usec / 1000);
}

static time_t stub_filetime_to_unix(const FILETIME *ft) {
    ULONGLONG ticks =
        ((ULONGLONG)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
    return (time_t)(ticks / 10000000ULL) - 11644473600LL;
}

WEAK BOOL FileTimeToLocalFileTime(const FILETIME *in, FILETIME *out) {
    time_t utc = stub_filetime_to_unix(in);
    struct tm local;
    localtime_r(&utc, &local);
    ULONGLONG ticks = ((ULONGLONG)in->dwHighDateTime << 32) | in->dwLowDateTime;
    ticks += (ULONGLONG)((LONGLONG)local.tm_gmtoff * 10000000LL);
    out->dwLowDateTime = (DWORD)ticks;
    out->dwHighDateTime = (DWORD)(ticks >> 32);
    return TRUE;
}

WEAK BOOL FileTimeToDosDateTime(const FILETIME *in, WORD *fat_date,
                                WORD *fat_time) {
    time_t t = stub_filetime_to_unix(in);
    struct tm tm_utc; /* input assumed already local per Win32 usage */
    gmtime_r(&t, &tm_utc);
    if (tm_utc.tm_year + 1900 < 1980) return FALSE;
    if (fat_date != NULL) {
        *fat_date = (WORD)(((tm_utc.tm_year + 1900 - 1980) << 9) |
                           ((tm_utc.tm_mon + 1) << 5) | tm_utc.tm_mday);
    }
    if (fat_time != NULL) {
        *fat_time = (WORD)((tm_utc.tm_hour << 11) | (tm_utc.tm_min << 5) |
                           (tm_utc.tm_sec / 2));
    }
    return TRUE;
}

/* ---- strings: lstr / _stricmp / char-type / conversions ---------------- */

WEAK int lstrlenA(LPCSTR text) {
    return text != NULL ? (int)strlen(text) : 0;
}

WEAK LPSTR lstrcpyA(LPSTR out, LPCSTR in) {
    return strcpy(out, in != NULL ? in : "");
}

WEAK LPSTR lstrcatA(LPSTR out, LPCSTR in) {
    return strcat(out, in != NULL ? in : "");
}

WEAK LPSTR lstrcpynA(LPSTR out, LPCSTR in, int max) {
    if (max <= 0) return out;
    strncpy(out, in != NULL ? in : "", (size_t)max - 1);
    out[max - 1] = '\0';
    return out;
}

WEAK int lstrcmpA(LPCSTR a, LPCSTR b) { return strcmp(a, b); }
WEAK int lstrcmpiA(LPCSTR a, LPCSTR b) { return strcasecmp(a, b); }
WEAK int _stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
WEAK int _strnicmp(const char *a, const char *b, size_t n) {
    return strncasecmp(a, b, n);
}

WEAK int lstrcmpW(const wchar_t *a, const wchar_t *b) { return wcscmp(a, b); }

WEAK int lstrcmpiW(const wchar_t *a, const wchar_t *b) {
    while (*a != L'\0' && towlower((wint_t)*a) == towlower((wint_t)*b)) {
        ++a;
        ++b;
    }
    return (int)towlower((wint_t)*a) - (int)towlower((wint_t)*b);
}

WEAK LPWSTR lstrcpyW(LPWSTR out, LPCWSTR in) { return wcscpy(out, in); }

WEAK DWORD CharUpperBuffA(LPSTR text, DWORD length) {
    for (DWORD i = 0; i < length; ++i) {
        text[i] = (CHAR)toupper((unsigned char)text[i]);
    }
    return length;
}

WEAK BOOL GetStringTypeA(DWORD locale, DWORD info_type, LPCSTR src,
                         int count, LPWORD out) {
    (void)locale;
    if (info_type != CT_CTYPE1 || src == NULL || out == NULL) return FALSE;
    if (count < 0) count = (int)strlen(src) + 1;
    for (int i = 0; i < count; ++i) {
        unsigned char c = (unsigned char)src[i];
        WORD type = 0;
        if (isupper(c)) type |= C1_UPPER;
        if (islower(c)) type |= C1_LOWER;
        if (isdigit(c)) type |= C1_DIGIT;
        if (isalpha(c)) type |= C1_ALPHA;
        out[i] = type;
    }
    return TRUE;
}

/* CP_ACP treated as Latin-1: one byte <-> one wide char. */
WEAK int MultiByteToWideChar(UINT codepage, DWORD flags, LPCSTR in,
                             int in_len, LPWSTR out, int out_len) {
    (void)codepage;
    (void)flags;
    if (in == NULL) return 0;
    if (in_len < 0) in_len = (int)strlen(in) + 1;
    if (out == NULL || out_len == 0) return in_len;
    if (out_len < in_len) return 0;
    for (int i = 0; i < in_len; ++i) {
        out[i] = (wchar_t)(unsigned char)in[i];
    }
    return in_len;
}

WEAK int WideCharToMultiByte(UINT codepage, DWORD flags, LPCWSTR in,
                             int in_len, LPSTR out, int out_len,
                             LPCSTR default_char, LPBOOL used_default) {
    (void)codepage;
    (void)flags;
    if (in == NULL) return 0;
    if (in_len < 0) in_len = (int)wcslen(in) + 1;
    if (used_default != NULL) *used_default = FALSE;
    if (out == NULL || out_len == 0) return in_len;
    if (out_len < in_len) return 0;
    char fallback = default_char != NULL && *default_char != '\0'
                        ? *default_char
                        : '?';
    for (int i = 0; i < in_len; ++i) {
        if ((unsigned int)in[i] <= 0xFF) {
            out[i] = (char)in[i];
        } else {
            out[i] = fallback;
            if (used_default != NULL) *used_default = TRUE;
        }
    }
    return in_len;
}

WEAK int MulDiv(int number, int numerator, int denominator) {
    if (denominator == 0) return -1;
    long long value = (long long)number * numerator;
    if (value >= 0) {
        value += denominator / 2;
    } else {
        value -= denominator / 2;
    }
    return (int)(value / denominator);
}

/* ---- profile (INI) at $HOME/.word11a.ini ------------------------------- */

static const char *stub_ini_path(void) {
    static char path[PATH_MAX];
    if (path[0] == '\0') {
        const char *home = getenv("HOME");
        if (home == NULL || home[0] == '\0') home = "/tmp";
        snprintf(path, sizeof(path), "%s/.word11a.ini", home);
    }
    return path;
}

/* Reads the whole INI file into a malloc'd NUL-terminated buffer. */
static char *stub_ini_read(void) {
    FILE *file = fopen(stub_ini_path(), "rb");
    if (file == NULL) return NULL;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size < 0) {
        fclose(file);
        return NULL;
    }
    char *data = malloc((size_t)size + 1);
    if (data != NULL) {
        size_t got = fread(data, 1, (size_t)size, file);
        data[got] = '\0';
    }
    fclose(file);
    return data;
}

static void stub_ini_trim(const char **begin, const char **end) {
    while (*begin < *end && isspace((unsigned char)**begin)) ++*begin;
    while (*end > *begin && isspace((unsigned char)(*end)[-1])) --*end;
}

/* Finds "key" under "[section]". On success writes the value's bounds into
 * value/value_len (bounds) and returns 1. */
static int stub_ini_find(const char *data, const char *section,
                         const char *key, const char **value,
                         size_t *value_len) {
    int in_section = 0;
    const char *line = data;
    while (line != NULL && *line != '\0') {
        const char *eol = strchr(line, '\n');
        const char *line_end = eol != NULL ? eol : line + strlen(line);
        const char *begin = line;
        const char *end = line_end;
        stub_ini_trim(&begin, &end);
        if (begin < end && *begin == '[') {
            const char *close = memchr(begin, ']', (size_t)(end - begin));
            if (close != NULL) {
                size_t name_len = (size_t)(close - begin - 1);
                in_section = strlen(section) == name_len &&
                             strncasecmp(begin + 1, section, name_len) == 0;
            }
        } else if (in_section && begin < end && *begin != ';') {
            const char *eq = memchr(begin, '=', (size_t)(end - begin));
            if (eq != NULL) {
                const char *kb = begin;
                const char *ke = eq;
                stub_ini_trim(&kb, &ke);
                if (strlen(key) == (size_t)(ke - kb) &&
                    strncasecmp(kb, key, (size_t)(ke - kb)) == 0) {
                    const char *vb = eq + 1;
                    const char *ve = end;
                    stub_ini_trim(&vb, &ve);
                    *value = vb;
                    *value_len = (size_t)(ve - vb);
                    return 1;
                }
            }
        }
        line = eol != NULL ? eol + 1 : NULL;
    }
    return 0;
}

WEAK DWORD GetProfileStringA(LPCSTR section, LPCSTR key, LPCSTR fallback,
                             LPSTR out, DWORD size) {
    if (out == NULL || size == 0) return 0;
    if (fallback == NULL) fallback = "";
    const char *value = fallback;
    size_t value_len = strlen(fallback);
    char *data = NULL;
    int found_in_ini = 0;
    if (section != NULL && key != NULL) {
        data = stub_ini_read();
        if (data != NULL) {
            const char *found;
            size_t found_len;
            if (stub_ini_find(data, section, key, &found, &found_len)) {
                value = found;
                value_len = found_len;
                found_in_ini = 1;
            }
        }
    }
    /* Default printer: Word reads "[windows] device=" at startup
     * (FGetPrinterFromProfile) and treats an empty answer as "no printer".
     * That disables pagination and consequently leaves Page/At/Line blank
     * on the original status line. A headed macOS app always has a usable
     * virtual page through Core Printing, so advertise a screen-compatible
     * PostScript device by default. Keep deterministic headless rendering on
     * the historical no-printer profile unless a focused scenario opts in
     * with WB_PRINTER_DEVICE=1 (or supplies Name,Driver,Port). */
    if (!found_in_ini && section != NULL && key != NULL &&
        strcasecmp(section, "windows") == 0 && strcasecmp(key, "device") == 0) {
        const char *dev = getenv("WB_PRINTER_DEVICE");
        const char *headless = getenv("WORD_HEADLESS");
        if (dev == NULL && !(headless != NULL && headless[0] == '1')) {
            dev = "PostScript Printer,PSCRIPT,LPT1:";
        }
        if (dev != NULL && dev[0] != '\0') {
            if (strchr(dev, ',') == NULL) {
                dev = "PostScript Printer,PSCRIPT,LPT1:";
            }
            value = dev;
            value_len = strlen(dev);
        }
    }
    if (value_len >= size) value_len = size - 1;
    memcpy(out, value, value_len);
    out[value_len] = '\0';
    free(data);
    return (DWORD)value_len;
}

WEAK UINT GetProfileIntA(LPCSTR section, LPCSTR key, INT fallback) {
    char buffer[64];
    char fallback_text[32];
    snprintf(fallback_text, sizeof(fallback_text), "%d", fallback);
    GetProfileStringA(section, key, fallback_text, buffer, sizeof(buffer));
    return (UINT)strtol(buffer, NULL, 10);
}

WEAK BOOL WriteProfileStringA(LPCSTR section, LPCSTR key, LPCSTR value) {
    if (section == NULL) return FALSE;
    char *data = stub_ini_read();
    FILE *file = fopen(stub_ini_path(), "wb");
    if (file == NULL) {
        free(data);
        return FALSE;
    }
    int wrote_value = 0;
    int in_section = 0;
    const char *line = data;
    while (line != NULL && *line != '\0') {
        const char *eol = strchr(line, '\n');
        const char *line_end = eol != NULL ? eol : line + strlen(line);
        const char *begin = line;
        const char *end = line_end;
        stub_ini_trim(&begin, &end);
        int is_header = begin < end && *begin == '[';
        if (is_header) {
            if (in_section && key != NULL && value != NULL && !wrote_value) {
                fprintf(file, "%s=%s\n", key, value);
                wrote_value = 1;
            }
            const char *close =
                memchr(begin, ']', (size_t)(end - begin));
            size_t name_len =
                close != NULL ? (size_t)(close - begin - 1) : 0;
            in_section = close != NULL && strlen(section) == name_len &&
                         strncasecmp(begin + 1, section, name_len) == 0;
            if (in_section && key == NULL) {
                /* delete whole section: skip header line */
                line = eol != NULL ? eol + 1 : NULL;
                continue;
            }
        } else if (in_section) {
            if (key == NULL) { /* deleting whole section */
                line = eol != NULL ? eol + 1 : NULL;
                continue;
            }
            const char *eq = memchr(begin, '=', (size_t)(end - begin));
            if (eq != NULL) {
                const char *kb = begin;
                const char *ke = eq;
                stub_ini_trim(&kb, &ke);
                if (strlen(key) == (size_t)(ke - kb) &&
                    strncasecmp(kb, key, (size_t)(ke - kb)) == 0) {
                    if (value != NULL && !wrote_value) {
                        fprintf(file, "%s=%s\n", key, value);
                        wrote_value = 1;
                    }
                    /* replaced or deleted: skip old line */
                    line = eol != NULL ? eol + 1 : NULL;
                    continue;
                }
            }
        }
        fwrite(line, 1, (size_t)(line_end - line), file);
        fputc('\n', file);
        line = eol != NULL ? eol + 1 : NULL;
    }
    if (in_section && key != NULL && value != NULL && !wrote_value) {
        fprintf(file, "%s=%s\n", key, value);
        wrote_value = 1;
    }
    if (!wrote_value && key != NULL && value != NULL) {
        fprintf(file, "[%s]\n%s=%s\n", section, key, value);
    }
    free(data);
    fclose(file);
    return TRUE;
}

/* ---- modules ----------------------------------------------------------- */

WEAK FARPROC GetProcAddress(HMODULE module, LPCSTR name) {
    (void)module;
    (void)name;
    STUB_LOG();
    return NULL;
}

WEAK HMODULE GetModuleHandleA(LPCSTR name) {
    (void)name;
    STUB_LOG();
    return NULL;
}

WEAK HMODULE GetModuleHandleW(const wchar_t *name) {
    (void)name;
    STUB_LOG();
    return NULL;
}

WEAK HMODULE LoadLibraryW(const wchar_t *name) {
    (void)name;
    STUB_LOG();
    return NULL;
}

WEAK HMODULE LoadLibraryExW(const wchar_t *name, HANDLE file, DWORD flags) {
    (void)file;
    (void)flags;
    return LoadLibraryW(name);
}

WEAK HRESULT CoCreateGuid(GUID *guid) {
    if (guid == NULL) return E_FAIL;
    arc4random_buf(guid, sizeof(*guid));
    guid->Data3 = (WORD)((guid->Data3 & 0x0fff) | 0x4000);
    guid->Data4[0] = (BYTE)((guid->Data4[0] & 0x3f) | 0x80);
    return S_OK;
}

WEAK HIMC ImmGetContext(HWND window) {
    (void)window;
    return NULL;
}

WEAK BOOL ImmReleaseContext(HWND window, HIMC context) {
    (void)window; (void)context;
    return FALSE;
}

WEAK LONG ImmGetCompositionStringW(HIMC context, DWORD index, LPVOID buffer,
                                   DWORD bytes) {
    (void)context; (void)index; (void)buffer; (void)bytes;
    return -1;
}

WEAK BOOL FreeLibrary(HMODULE module) {
    (void)module;
    STUB_LOG();
    return FALSE;
}

WEAK DWORD GetModuleFileNameA(HMODULE module, LPSTR out, DWORD size) {
    (void)module;
    /* Engine-facing DOS form: the exe lives at the root of virtual drive
     * C:\ (see WBDosRootDir).  CchGetProgramDir (FILE2.C) strips at the
     * last separator, yielding program dir "C:\". */
    char exe[PATH_MAX], path[PATH_MAX + 4];
    uint32_t exe_size = sizeof(exe);
    if (out == NULL || size == 0) return 0;
    if (_NSGetExecutablePath(exe, &exe_size) != 0) return 0;
    const char *base = strrchr(exe, '/');
    base = (base != NULL) ? base + 1 : exe;
    snprintf(path, sizeof(path), "C:\\%s", base);
    size_t len = strlen(path);
    if (len >= size) len = size - 1;
    memcpy(out, path, len);
    out[len] = '\0';
    return (DWORD)len;
}

/* ---- debug output / message formatting --------------------------------- */

WEAK void OutputDebugStringA(LPCSTR text) {
    if (text != NULL) fputs(text, stderr);
}

WEAK DWORD FormatMessageA(DWORD flags, LPCVOID source, DWORD message_id,
                          DWORD language_id, LPSTR out, DWORD size,
                          va_list *arguments) {
    (void)flags;
    (void)source;
    (void)language_id;
    (void)arguments;
    if (out == NULL || size == 0) return 0;
    int len = snprintf(out, size, "error %u", message_id);
    return len > 0 && (DWORD)len < size ? (DWORD)len : 0;
}

/* ---- pure-geometry rect/point helpers: real ---------------------------- */

WEAK BOOL PtInRect(const RECT *rect, POINT point) {
    return point.x >= rect->left && point.x < rect->right &&
           point.y >= rect->top && point.y < rect->bottom;
}

WEAK BOOL IntersectRect(RECT *out, const RECT *a, const RECT *b) {
    out->left = a->left > b->left ? a->left : b->left;
    out->top = a->top > b->top ? a->top : b->top;
    out->right = a->right < b->right ? a->right : b->right;
    out->bottom = a->bottom < b->bottom ? a->bottom : b->bottom;
    if (out->left >= out->right || out->top >= out->bottom) {
        out->left = out->top = out->right = out->bottom = 0;
        return FALSE;
    }
    return TRUE;
}

WEAK BOOL OffsetRect(RECT *rect, int dx, int dy) {
    if (rect == NULL) return FALSE;
    rect->left += dx;
    rect->right += dx;
    rect->top += dy;
    rect->bottom += dy;
    return TRUE;
}

/* ---- system metrics / colors: stubbed with reasonable constants -------- */

WEAK int GetSystemMetrics(int index) {
    STUB_LOG();
    switch (index) {
        case SM_CXSCREEN: return 640;
        case SM_CYSCREEN: return 480;
        case SM_CXFULLSCREEN: return 640;
        case SM_CYFULLSCREEN: return 440;
        case SM_CXVSCROLL: case SM_CYVSCROLL:
        case SM_CYHSCROLL: case SM_CXHSCROLL:
        case SM_CYVTHUMB: case SM_CXHTHUMB: return 16;
        case SM_CYCAPTION: return 20;
        case SM_CXBORDER: case SM_CYBORDER: return 1;
        case SM_CXDLGFRAME: case SM_CYDLGFRAME: return 4;
        case SM_CXFRAME: case SM_CYFRAME: return 4;
        case SM_CXICON: case SM_CYICON: return 32;
        case SM_CXSMICON: case SM_CYSMICON: return 16;
        case SM_CXCURSOR: case SM_CYCURSOR: return 32;
        case SM_CYMENU: return 20;
        case SM_CXSIZE: case SM_CYSIZE: return 18;
        case SM_MOUSEPRESENT: return 1;
        default: return 0;
    }
}

WEAK DWORD GetSysColor(int index) {
    STUB_LOG();
    switch (index) {
        case COLOR_WINDOW: case COLOR_HIGHLIGHTTEXT:
        case COLOR_BTNHIGHLIGHT: return RGB(255, 255, 255);
        case COLOR_WINDOWTEXT: case COLOR_MENUTEXT:
        case COLOR_BTNTEXT: case COLOR_CAPTIONTEXT:
        case COLOR_WINDOWFRAME: return RGB(0, 0, 0);
        case COLOR_HIGHLIGHT: case COLOR_ACTIVECAPTION:
            return RGB(0, 0, 128);
        case COLOR_GRAYTEXT: case COLOR_BTNSHADOW: return RGB(128, 128, 128);
        default: return RGB(192, 192, 192);
    }
}

/* ---- GUI / USER / GDI stubs ------------------------------------------- */
/* Everything below returns the documented failure or benign value and logs
 * once per function on first call. */

WEAK void Beep(void) { STUB_LOG(); }
WEAK BOOL MessageBeep(UINT type) {
    (void)type;
    STUB_LOG();
    return FALSE;
}

WEAK LRESULT DefWindowProcA(HWND hwnd, UINT message, WPARAM wParam,
                            LPARAM lParam) {
    (void)hwnd; (void)message; (void)wParam; (void)lParam;
    STUB_LOG();
    return 0;
}

WEAK LRESULT DefWindowProcW(HWND hwnd, UINT message, WPARAM wParam,
                            LPARAM lParam) {
    (void)hwnd; (void)message; (void)wParam; (void)lParam;
    STUB_LOG();
    return 0;
}

WEAK LRESULT CallWindowProcA(WNDPROC prev, HWND hwnd, UINT message,
                             WPARAM wParam, LPARAM lParam) {
    STUB_LOG();
    return prev != NULL ? prev(hwnd, message, wParam, lParam) : 0;
}

WEAK LRESULT CallWindowProcW(WNDPROC prev, HWND hwnd, UINT message,
                             WPARAM wParam, LPARAM lParam) {
    STUB_LOG();
    return prev != NULL ? prev(hwnd, message, wParam, lParam) : 0;
}

WEAK LRESULT SendMessageA(HWND hwnd, UINT message, WPARAM wParam,
                          LPARAM lParam) {
    (void)hwnd; (void)message; (void)wParam; (void)lParam;
    STUB_LOG();
    return 0;
}

WEAK LRESULT SendMessageW(HWND hwnd, UINT message, WPARAM wParam,
                          LPARAM lParam) {
    (void)hwnd; (void)message; (void)wParam; (void)lParam;
    STUB_LOG();
    return 0;
}

WEAK BOOL PostMessageA(HWND hwnd, UINT message, WPARAM wParam,
                       LPARAM lParam) {
    (void)hwnd; (void)message; (void)wParam; (void)lParam;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL PostMessageW(HWND hwnd, UINT message, WPARAM wParam,
                       LPARAM lParam) {
    (void)hwnd; (void)message; (void)wParam; (void)lParam;
    STUB_LOG();
    return FALSE;
}

WEAK int GetClassNameW(HWND hwnd, wchar_t *out, int max) {
    (void)hwnd;
    STUB_LOG();
    if (out != NULL && max > 0) out[0] = L'\0';
    return 0;
}

WEAK int GetClassNameA(HWND hwnd, LPSTR out, int max) {
    (void)hwnd;
    STUB_LOG();
    if (out != NULL && max > 0) out[0] = '\0';
    return 0;
}

WEAK int GetMenuStringW(HMENU menu, UINT item, wchar_t *out, int max,
                        UINT flags) {
    (void)menu; (void)item; (void)flags;
    STUB_LOG();
    if (out != NULL && max > 0) out[0] = L'\0';
    return 0;
}

WEAK HMENU GetMenu(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return NULL;
}

WEAK HMENU GetSubMenu(HMENU menu, int position) {
    (void)menu; (void)position;
    STUB_LOG();
    return NULL;
}

WEAK int GetMenuItemCount(HMENU menu) {
    (void)menu;
    STUB_LOG();
    return -1;
}

WEAK BOOL IsWindowVisible(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return FALSE;
}

WEAK LRESULT CallNextHookEx(HANDLE hook, int code, WPARAM wParam,
                            LPARAM lParam) {
    (void)hook; (void)code; (void)wParam; (void)lParam;
    STUB_LOG();
    return 0;
}

WEAK BOOL SetKeyboardState(BYTE *state) {
    (void)state;
    STUB_LOG();
    return FALSE;
}

WEAK HMENU CreatePopupMenu(void) {
    STUB_LOG();
    return NULL;
}

WEAK BOOL IsMenu(HMENU menu) {
    (void)menu;
    STUB_LOG();
    return FALSE;
}

WEAK UINT GetMenuState(HMENU menu, UINT id, UINT flags) {
    (void)menu; (void)id; (void)flags;
    STUB_LOG();
    return (UINT)-1;
}

WEAK BOOL RemoveMenu(HMENU menu, UINT position, UINT flags) {
    (void)menu; (void)position; (void)flags;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL AppendMenuW(HMENU menu, UINT flags, UINT_PTR id, LPCWSTR text) {
    (void)menu; (void)flags; (void)id; (void)text;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL InsertMenuW(HMENU menu, UINT position, UINT flags, UINT_PTR id,
                      LPCWSTR text) {
    (void)menu; (void)position; (void)flags; (void)id; (void)text;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL ModifyMenuW(HMENU menu, UINT position, UINT flags, UINT_PTR id,
                      LPCWSTR text) {
    (void)menu; (void)position; (void)flags; (void)id; (void)text;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL AppendMenuA(HMENU menu, UINT flags, UINT_PTR id, LPCSTR text) {
    (void)menu; (void)flags; (void)id; (void)text;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL InsertMenuA(HMENU menu, UINT position, UINT flags, UINT_PTR id,
                      LPCSTR text) {
    (void)menu; (void)position; (void)flags; (void)id; (void)text;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL ModifyMenuA(HMENU menu, UINT position, UINT flags, UINT_PTR id,
                      LPCSTR text) {
    (void)menu; (void)position; (void)flags; (void)id; (void)text;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL DeleteMenu(HMENU menu, UINT position, UINT flags) {
    (void)menu; (void)position; (void)flags;
    STUB_LOG();
    return FALSE;
}

WEAK UINT GetMenuItemID(HMENU menu, int position) {
    (void)menu; (void)position;
    STUB_LOG();
    return (UINT)-1;
}

WEAK BOOL SetMenuInfo(HMENU menu, const MENUINFO *info) {
    (void)menu; (void)info;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL RedrawWindow(HWND hwnd, const RECT *update, HRGN region,
                       UINT flags) {
    (void)hwnd; (void)update; (void)region; (void)flags;
    STUB_LOG();
    return FALSE;
}

WEAK HGDIOBJ SelectObject(HDC hdc, HGDIOBJ object) {
    (void)hdc; (void)object;
    STUB_LOG();
    return NULL;
}

WEAK BOOL DeleteObject(HGDIOBJ object) {
    (void)object;
    STUB_LOG();
    return FALSE;
}

WEAK HGDIOBJ GetStockObject(int index) {
    (void)index;
    STUB_LOG();
    return NULL;
}

WEAK HPEN CreatePen(int style, int width, COLORREF color) {
    (void)style; (void)width; (void)color;
    STUB_LOG();
    return NULL;
}

WEAK HBRUSH CreateSolidBrush(COLORREF color) {
    (void)color;
    STUB_LOG();
    return NULL;
}

WEAK BOOL MoveToEx(HDC hdc, int x, int y, POINT *previous) {
    (void)hdc; (void)x; (void)y; (void)previous;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL LineTo(HDC hdc, int x, int y) {
    (void)hdc; (void)x; (void)y;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL Ellipse(HDC hdc, int left, int top, int right, int bottom) {
    (void)hdc; (void)left; (void)top; (void)right; (void)bottom;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL Polygon(HDC hdc, const POINT *points, int count) {
    (void)hdc; (void)points; (void)count;
    STUB_LOG();
    return FALSE;
}

WEAK int FillRect(HDC hdc, const RECT *rect, HBRUSH brush) {
    (void)hdc; (void)rect; (void)brush;
    STUB_LOG();
    return 0;
}

WEAK BOOL StretchBlt(HDC dest, int dx, int dy, int dw, int dh, HDC src,
                     int sx, int sy, int sw, int sh, DWORD rop) {
    (void)dest; (void)dx; (void)dy; (void)dw; (void)dh;
    (void)src; (void)sx; (void)sy; (void)sw; (void)sh; (void)rop;
    STUB_LOG();
    return FALSE;
}

WEAK int SetBkMode(HDC hdc, int mode) {
    (void)hdc; (void)mode;
    STUB_LOG();
    return 0;
}

WEAK int SetStretchBltMode(HDC hdc, int mode) {
    (void)hdc; (void)mode;
    STUB_LOG();
    return 0;
}

WEAK COLORREF SetTextColor(HDC hdc, COLORREF color) {
    (void)hdc; (void)color;
    STUB_LOG();
    return (COLORREF)-1; /* CLR_INVALID */
}

WEAK HFONT CreateFontIndirectW(const LOGFONTW *lf) {
    (void)lf;
    STUB_LOG();
    return NULL;
}

WEAK BOOL TextOutW(HDC hdc, int x, int y, LPCWSTR text, int count) {
    (void)hdc; (void)x; (void)y; (void)text; (void)count;
    STUB_LOG();
    return FALSE;
}

WEAK LONG_PTR GetWindowLongPtrW(HWND hwnd, int index) {
    (void)hwnd; (void)index;
    STUB_LOG();
    return 0;
}

WEAK LONG_PTR GetWindowLongPtrA(HWND hwnd, int index) {
    (void)hwnd; (void)index;
    STUB_LOG();
    return 0;
}

WEAK LONG_PTR SetWindowLongPtrA(HWND hwnd, int index, LONG_PTR value) {
    (void)hwnd; (void)index; (void)value;
    STUB_LOG();
    return 0;
}

WEAK LONG_PTR SetWindowLongPtrW(HWND hwnd, int index, LONG_PTR value) {
    (void)hwnd; (void)index; (void)value;
    STUB_LOG();
    return 0;
}

WEAK HDC BeginPaint(HWND hwnd, struct tagPAINTSTRUCT *ps) {
    (void)hwnd;
    STUB_LOG();
    if (ps != NULL) memset(ps, 0, sizeof(*ps));
    return NULL;
}

WEAK BOOL EndPaint(HWND hwnd, const struct tagPAINTSTRUCT *ps) {
    (void)hwnd; (void)ps;
    STUB_LOG();
    return FALSE;
}

WEAK HDC GetDC(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return NULL;
}

WEAK int ReleaseDC(HWND hwnd, HDC hdc) {
    (void)hwnd; (void)hdc;
    STUB_LOG();
    return 0;
}

WEAK HDC CreateCompatibleDC(HDC hdc) {
    (void)hdc;
    STUB_LOG();
    return NULL;
}

WEAK BOOL DeleteDC(HDC hdc) {
    (void)hdc;
    STUB_LOG();
    return FALSE;
}

WEAK HBITMAP CreateCompatibleBitmap(HDC hdc, int width, int height) {
    (void)hdc; (void)width; (void)height;
    STUB_LOG();
    return NULL;
}

WEAK BOOL InvalidateRect(HWND hwnd, const RECT *rect, BOOL erase) {
    (void)hwnd; (void)rect; (void)erase;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL UpdateWindow(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL GetClientRect(HWND hwnd, RECT *out) {
    (void)hwnd;
    STUB_LOG();
    if (out != NULL) {
        out->left = 0;
        out->top = 0;
        out->right = 640;
        out->bottom = 480;
    }
    return FALSE;
}

WEAK BOOL ClientToScreen(HWND hwnd, POINT *point) {
    (void)hwnd; (void)point;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL Rectangle(HDC hdc, int left, int top, int right, int bottom) {
    (void)hdc; (void)left; (void)top; (void)right; (void)bottom;
    STUB_LOG();
    return FALSE;
}

WEAK int FrameRect(HDC hdc, const RECT *rect, HBRUSH brush) {
    (void)hdc; (void)rect; (void)brush;
    STUB_LOG();
    return 0;
}

WEAK HBRUSH GetSysColorBrush(int index) {
    (void)index;
    STUB_LOG();
    return NULL;
}

WEAK HWND GetParent(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return NULL;
}

WEAK HWND GetFocus(void) {
    STUB_LOG();
    return NULL;
}

WEAK HWND SetFocus(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return NULL;
}

WEAK BOOL IsWindow(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL IsChild(HWND parent, HWND hwnd) {
    (void)parent; (void)hwnd;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL EnumChildWindows(HWND parent, WNDENUMPROC proc, LPARAM lParam) {
    (void)parent; (void)proc; (void)lParam;
    STUB_LOG();
    return FALSE;
}

WEAK HWND GetAncestor(HWND hwnd, UINT flags) {
    (void)hwnd; (void)flags;
    STUB_LOG();
    return NULL;
}

WEAK int GetWindowTextA(HWND hwnd, LPSTR out, int max) {
    (void)hwnd;
    STUB_LOG();
    if (out != NULL && max > 0) out[0] = '\0';
    return 0;
}

WEAK int GetWindowTextW(HWND hwnd, LPWSTR out, int max) {
    (void)hwnd;
    STUB_LOG();
    if (out != NULL && max > 0) out[0] = L'\0';
    return 0;
}

WEAK int GetWindowTextLengthA(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return 0;
}

WEAK int GetWindowTextLengthW(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return 0;
}

WEAK BOOL SetWindowTextW(HWND hwnd, LPCWSTR text) {
    (void)hwnd; (void)text;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL SetWindowTextA(HWND hwnd, LPCSTR text) {
    (void)hwnd; (void)text;
    STUB_LOG();
    return FALSE;
}

WEAK int DrawTextW(HDC hdc, LPCWSTR text, int count, RECT *rect,
                   UINT format) {
    (void)hdc; (void)text; (void)count; (void)rect; (void)format;
    STUB_LOG();
    return 0;
}

WEAK DWORD CheckMenuItem(HMENU menu, UINT id, UINT flags) {
    (void)menu; (void)id; (void)flags;
    STUB_LOG();
    return (DWORD)-1;
}

WEAK BOOL CheckMenuRadioItem(HMENU menu, UINT first, UINT last, UINT check,
                             UINT flags) {
    UINT item;
    for (item = first; item <= last; ++item) {
        CheckMenuItem(menu, item, (flags & MF_BYPOSITION) |
                      (item == check ? MF_CHECKED : MF_UNCHECKED));
        if (item == UINT_MAX) break;
    }
    return TRUE;
}

WEAK BOOL DestroyMenu(HMENU menu) {
    (void)menu;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL SetMenuItemBitmaps(HMENU menu, UINT position, UINT flags,
                             HBITMAP unchecked, HBITMAP checked) {
    (void)menu; (void)position; (void)flags; (void)unchecked; (void)checked;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL BitBlt(HDC dest, int dx, int dy, int w, int h, HDC src, int sx,
                 int sy, DWORD rop) {
    (void)dest; (void)dx; (void)dy; (void)w; (void)h;
    (void)src; (void)sx; (void)sy; (void)rop;
    STUB_LOG();
    return FALSE;
}

WEAK COLORREF SetPixel(HDC hdc, int x, int y, COLORREF color) {
    (void)hdc; (void)x; (void)y; (void)color;
    STUB_LOG();
    return (COLORREF)-1;
}

WEAK int SaveDC(HDC hdc) {
    (void)hdc;
    STUB_LOG();
    return 0;
}

WEAK BOOL RestoreDC(HDC hdc, int saved) {
    (void)hdc; (void)saved;
    STUB_LOG();
    return FALSE;
}

WEAK int IntersectClipRect(HDC hdc, int left, int top, int right,
                           int bottom) {
    (void)hdc; (void)left; (void)top; (void)right; (void)bottom;
    STUB_LOG();
    return 0; /* ERROR */
}

WEAK int ExcludeClipRect(HDC hdc, int left, int top, int right, int bottom) {
    (void)hdc; (void)left; (void)top; (void)right; (void)bottom;
    STUB_LOG();
    return 0; /* ERROR */
}

WEAK BOOL ScreenToClient(HWND hwnd, POINT *point) {
    (void)hwnd; (void)point;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL MoveWindow(HWND hwnd, int x, int y, int w, int h, BOOL repaint) {
    (void)hwnd; (void)x; (void)y; (void)w; (void)h; (void)repaint;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL ShowWindow(HWND hwnd, int show) {
    (void)hwnd; (void)show;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL IsZoomed(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return FALSE;
}

WEAK int GetDlgCtrlID(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return 0;
}

WEAK HANDLE GetPropW(HWND hwnd, LPCWSTR name) {
    (void)hwnd; (void)name;
    STUB_LOG();
    return NULL;
}

WEAK HWND FindWindowExW(HWND parent, HWND after, LPCWSTR cls, LPCWSTR title) {
    (void)parent; (void)after; (void)cls; (void)title;
    STUB_LOG();
    return NULL;
}

WEAK BOOL DrawMenuBar(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL DrawEdge(HDC hdc, RECT *rect, UINT edge, UINT flags) {
    (void)hdc; (void)rect; (void)edge; (void)flags;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL TrackPopupMenu(HMENU menu, UINT flags, int x, int y, int reserved,
                         HWND hwnd, const RECT *rect) {
    (void)menu; (void)flags; (void)x; (void)y; (void)reserved;
    (void)hwnd; (void)rect;
    STUB_LOG();
    return FALSE;
}

WEAK ATOM RegisterClassExW(const WNDCLASSEXW *wc) {
    (void)wc;
    STUB_LOG();
    return 0;
}

WEAK ATOM RegisterClassExA(const WNDCLASSEXA *wc) {
    (void)wc;
    STUB_LOG();
    return 0;
}

WEAK HWND CreateWindowExW(DWORD ex_style, LPCWSTR cls, LPCWSTR title,
                          DWORD style, int x, int y, int w, int h,
                          HWND parent, HMENU menu, HINSTANCE instance,
                          LPVOID param) {
    (void)ex_style; (void)cls; (void)title; (void)style;
    (void)x; (void)y; (void)w; (void)h;
    (void)parent; (void)menu; (void)instance; (void)param;
    STUB_LOG();
    return NULL;
}

WEAK HWND CreateWindowExA(DWORD ex_style, LPCSTR cls, LPCSTR title,
                          DWORD style, int x, int y, int w, int h,
                          HWND parent, HMENU menu, HINSTANCE instance,
                          LPVOID param) {
    (void)ex_style; (void)cls; (void)title; (void)style;
    (void)x; (void)y; (void)w; (void)h;
    (void)parent; (void)menu; (void)instance; (void)param;
    STUB_LOG();
    return NULL;
}

WEAK BOOL DestroyWindow(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL SetWindowPos(HWND hwnd, HWND after, int x, int y, int w, int h,
                       UINT flags) {
    (void)hwnd; (void)after; (void)x; (void)y; (void)w; (void)h; (void)flags;
    STUB_LOG();
    return FALSE;
}

WEAK HWND SetCapture(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return NULL;
}

WEAK HWND GetCapture(void) {
    STUB_LOG();
    return NULL;
}

WEAK BOOL ReleaseCapture(void) {
    STUB_LOG();
    return FALSE;
}

WEAK BOOL GetCursorPos(POINT *out) {
    STUB_LOG();
    if (out != NULL) {
        out->x = 0;
        out->y = 0;
    }
    return FALSE;
}

WEAK UINT_PTR SetTimer(HWND hwnd, UINT_PTR id, UINT elapse, TIMERPROC proc) {
    (void)hwnd; (void)id; (void)elapse; (void)proc;
    STUB_LOG();
    return 0;
}

WEAK BOOL KillTimer(HWND hwnd, UINT_PTR id) {
    (void)hwnd; (void)id;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL SetPropW(HWND hwnd, LPCWSTR name, HANDLE data) {
    (void)hwnd; (void)name; (void)data;
    STUB_LOG();
    return FALSE;
}

WEAK HANDLE RemovePropW(HWND hwnd, LPCWSTR name) {
    (void)hwnd; (void)name;
    STUB_LOG();
    return NULL;
}

WEAK HCURSOR LoadCursorW(HINSTANCE instance, LPCWSTR name) {
    (void)instance; (void)name;
    STUB_LOG();
    return NULL;
}

WEAK HCURSOR LoadCursorA(HINSTANCE instance, LPCSTR name) {
    (void)instance; (void)name;
    STUB_LOG();
    return NULL;
}

WEAK HCURSOR SetCursor(HCURSOR cursor) {
    (void)cursor;
    STUB_LOG();
    return NULL;
}

WEAK HANDLE LoadImageW(HINSTANCE instance, LPCWSTR name, UINT type, int cx,
                       int cy, UINT flags) {
    (void)instance; (void)name; (void)type; (void)cx; (void)cy; (void)flags;
    STUB_LOG();
    return NULL;
}

WEAK BOOL EnumThreadWindows(DWORD thread, WNDENUMPROC proc, LPARAM lParam) {
    (void)thread; (void)proc; (void)lParam;
    STUB_LOG();
    return FALSE;
}

WEAK HGDIOBJ GetCurrentObject(HDC hdc, UINT type) {
    (void)hdc; (void)type;
    STUB_LOG();
    return NULL;
}

WEAK UINT RegisterClipboardFormatA(LPCSTR name) {
    (void)name;
    STUB_LOG();
    return 0;
}

WEAK HANDLE ShellExecuteA(HWND hwnd, LPCSTR verb, LPCSTR file, LPCSTR params,
                          LPCSTR dir, int show) {
    (void)hwnd; (void)verb; (void)file; (void)params; (void)dir; (void)show;
    STUB_LOG();
    return (HANDLE)(ULONG_PTR)2; /* <= 32 means failure */
}

WEAK BOOL GetTextExtentPoint32A(HDC hdc, LPCSTR text, int count, SIZE *out) {
    (void)hdc; (void)text; (void)count;
    STUB_LOG();
    if (out != NULL) {
        out->cx = 0;
        out->cy = 0;
    }
    return FALSE;
}

WEAK BOOL GetBitmapDimensionEx(HBITMAP bitmap, SIZE *out) {
    (void)bitmap; (void)out;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL SetBitmapDimensionEx(HBITMAP bitmap, int w, int h, SIZE *previous) {
    (void)bitmap; (void)w; (void)h; (void)previous;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL SetViewportExtEx(HDC hdc, int x, int y, SIZE *previous) {
    (void)hdc; (void)x; (void)y; (void)previous;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL GetViewportExtEx(HDC hdc, SIZE *out) {
    (void)hdc; (void)out;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL SetViewportOrgEx(HDC hdc, int x, int y, POINT *previous) {
    (void)hdc; (void)x; (void)y; (void)previous;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL GetViewportOrgEx(HDC hdc, POINT *out) {
    (void)hdc; (void)out;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL SetWindowExtEx(HDC hdc, int x, int y, SIZE *previous) {
    (void)hdc; (void)x; (void)y; (void)previous;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL SetWindowOrgEx(HDC hdc, int x, int y, POINT *previous) {
    (void)hdc; (void)x; (void)y; (void)previous;
    STUB_LOG();
    return FALSE;
}

WEAK HWND GetActiveWindow(void) {
    STUB_LOG();
    return NULL;
}

WEAK HWND SetActiveWindow(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return NULL;
}

WEAK BOOL AdjustWindowRectEx(RECT *rect, DWORD style, BOOL menu,
                             DWORD ex_style) {
    (void)rect; (void)style; (void)menu; (void)ex_style;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL GetWindowRect(HWND hwnd, RECT *out) {
    (void)hwnd;
    STUB_LOG();
    if (out != NULL) {
        out->left = 0;
        out->top = 0;
        out->right = 640;
        out->bottom = 480;
    }
    return FALSE;
}

WEAK BOOL SystemParametersInfoA(UINT action, UINT param, PVOID pv, UINT ini) {
    (void)param; (void)ini;
    STUB_LOG();
    if (action == SPI_GETWORKAREA && pv != NULL) {
        RECT *rect = (RECT *)pv;
        rect->left = 0;
        rect->top = 0;
        rect->right = 640;
        rect->bottom = 480;
        return TRUE;
    }
    return FALSE;
}

WEAK int EnumFontFamiliesA(HDC hdc, LPCSTR family, FONTENUMPROCA proc,
                           LPARAM lParam) {
    (void)hdc; (void)family; (void)proc; (void)lParam;
    STUB_LOG();
    return 0;
}

WEAK int EnumFontFamiliesExA(HDC hdc, void *lf, FONTENUMPROCA proc,
                             LPARAM lParam, DWORD flags) {
    (void)hdc; (void)lf; (void)proc; (void)lParam; (void)flags;
    STUB_LOG();
    return 0;
}

WEAK BOOL GetComboBoxInfo(HWND combo, COMBOBOXINFO *info) {
    (void)combo; (void)info;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL EnableWindow(HWND hwnd, BOOL enable) {
    (void)hwnd; (void)enable;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL IsWindowEnabled(HWND hwnd) {
    (void)hwnd;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL GetMessageA(MSG *msg, HWND hwnd, UINT first, UINT last) {
    (void)hwnd; (void)first; (void)last;
    STUB_LOG();
    if (msg != NULL) memset(msg, 0, sizeof(*msg));
    return FALSE; /* behaves like WM_QUIT: ends the message loop */
}

WEAK BOOL PeekMessageA(MSG *msg, HWND hwnd, UINT first, UINT last,
                       UINT remove) {
    (void)hwnd; (void)first; (void)last; (void)remove;
    STUB_LOG();
    if (msg != NULL) memset(msg, 0, sizeof(*msg));
    return FALSE;
}

WEAK LRESULT DispatchMessageA(const MSG *msg) {
    (void)msg;
    STUB_LOG();
    return 0;
}

WEAK BOOL TranslateMessage(const MSG *msg) {
    (void)msg;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL IsDialogMessageA(HWND dlg, MSG *msg) {
    (void)dlg; (void)msg;
    STUB_LOG();
    return FALSE;
}

WEAK void PostQuitMessage(int exit_code) {
    (void)exit_code;
    STUB_LOG();
}

WEAK int MessageBoxA(HWND hwnd, LPCSTR text, LPCSTR caption, UINT type) {
    (void)hwnd;
    STUB_LOG();
    fprintf(stderr, "[MessageBoxA] %s: %s\n",
            caption != NULL ? caption : "(null)",
            text != NULL ? text : "(null)");
    switch (type & MB_TYPEMASK) {
        case MB_YESNO: case MB_YESNOCANCEL: return IDNO;
        case MB_RETRYCANCEL: case MB_OKCANCEL: return IDCANCEL;
        case MB_ABORTRETRYIGNORE: return IDABORT;
        default: return IDOK;
    }
}

WEAK HWND GetWindow(HWND hwnd, UINT cmd) {
    (void)hwnd; (void)cmd;
    STUB_LOG();
    return NULL;
}

WEAK BOOL GetOpenFileNameA(OPENFILENAMEA *ofn) {
    (void)ofn;
    STUB_LOG();
    return FALSE;
}

WEAK BOOL GetSaveFileNameA(OPENFILENAMEA *ofn) {
    (void)ofn;
    STUB_LOG();
    return FALSE;
}

WEAK DWORD CommDlgExtendedError(void) {
    STUB_LOG();
    return 0;
}

/* ---- DOCX/PDF export entry points (opus_modern_formats.cpp is excluded
 * on macOS; these weak failures satisfy the link) ------------------------ */

int OpusModernPathIsDocx(const char *path);
int OpusModernPathIsOdt(const char *path);
int OpusModernDocxToRtfFile(const char *docx_path, const char *rtf_path);
int OpusModernDocxToTextFile(const char *docx_path, const char *text_path);
int OpusModernOdtToTextFile(const char *odt_path, const char *text_path);
int OpusModernPendingDocxRunCount(void);
int OpusModernPendingDocxParagraphCount(void);
int OpusModernPendingDocxTableCount(void);
int OpusModernGetPendingDocxTable(int index, long *cp_first, long *cp_lim,
                                  int *first_paragraph, int *rows,
                                  int *columns);
int OpusModernGetPendingDocxParagraphRange(int index, long *cp_first,
                                           long *cp_lim);
int OpusModernGetPendingDocxPage(int *page_width, int *page_height,
                                 int *margin_left, int *margin_right,
                                 int *margin_top, int *margin_bottom);
int OpusModernGetPendingDocxRun(int index, long *cp_first, long *cp_lim,
                                int *bold, int *italic, int *underline,
                                int *strike, int *small_caps, int *all_caps,
                                int *hidden, int *half_points,
                                int *color_index, char *font,
                                int font_capacity);
int OpusModernGetPendingDocxParagraph(
    int index, long *cp_first, long *cp_lim, int *alignment,
    int *left_indent, int *right_indent, int *first_line_indent,
    int *space_before, int *space_after, int *line_spacing,
    int *keep_together, int *keep_with_next, int *page_break_before,
    int *bottom_border);
void OpusModernClearPendingDocxFormatting(void);
int OpusPdfSnapshotBegin(int page_width, int page_height, int margin_left,
                         int margin_right, int margin_top,
                         int margin_bottom);
int OpusPdfSnapshotAddParagraph(int alignment, int left_indent,
                                int right_indent, int first_line_indent,
                                int space_before, int space_after,
                                int line_spacing, int keep_together,
                                int keep_with_next, int page_break_before,
                                int bottom_border);
int OpusPdfSnapshotAddRun(const char *text, int length, const char *font,
                          int half_points, int bold, int italic,
                          int underline, int strike, int small_caps,
                          int all_caps, int hidden, int color_index);
int OpusPdfSnapshotExportDialog(HWND owner);
int OpusModernRtfFileToDocx(const char *rtf_path, const char *docx_path);
int OpusModernRtfFileToOdt(const char *rtf_path, const char *odt_path);
int OpusModernRtfFileToPdf(const char *rtf_path, const char *pdf_path);
int OpusExportRtfToPdfDialog(HWND owner, const char *rtf);
int OpusExportTextToPdfDialog(HWND owner, const char *text, int length);
int OpusModernBindPendingDocxUnicode(int doc);
unsigned int OpusUnicodeScalarAt(int doc, long cp);
int OpusUnicodeHasRange(int doc, long cp_first, int length);
void OpusUnicodeForgetDocument(int doc);
void OpusUnicodeOnReplace(int doc, long cp_first, long cp_lim,
                          long inserted_count);
void OpusUnicodeOnReplaceCps(int destination_doc, long destination_first,
                             long destination_lim, int source_doc,
                             long source_first, long source_lim);
int OpusUnicodeSetInputLanguage(const char *language);
int OpusUnicodeGetInputLanguage(char *language, int capacity);
int OpusUnicodeLegacyByteForScalar(unsigned int scalar);
int OpusUnicodeSetScalar(int doc, long cp, unsigned int scalar);
int OpusUnicodeTextToUtf8(int doc, long cp_first, const char *bytes,
                          int length, int charset, char *output, int capacity);
int OpusUnicodeLanguageTagAt(int doc, long cp, char *language, int capacity);
int OpusUnicodeClipboardToLegacy(HANDLE unicode_handle,
                                 HANDLE *legacy_handle);
HANDLE OpusUnicodeCreateClipboardHandle(int doc, long cp_first,
                                        HANDLE legacy_handle);
int OpusUnicodeBindPendingClipboard(int doc);
BOOL OpusUnicodeExtTextOut(HDC dc, int x, int y, UINT options,
                           const RECT *rectangle, int doc, long cp_first,
                           const char *bytes, UINT length,
                           const int *advances);
int OpusPdfSnapshotAddRunUtf8(const char *text, int length,
                              const char *font, int half_points, int bold,
                              int italic, int underline, int strike,
                              int small_caps, int all_caps, int hidden,
                              int color_index, const char *language,
                              int charset);
int OpusDocxSnapshotExportPath(const char *path);

WEAK int OpusModernPathIsDocx(const char *path) {
    (void)path;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernDocxToRtfFile(const char *docx_path,
                                 const char *rtf_path) {
    (void)docx_path; (void)rtf_path;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernDocxToTextFile(const char *docx_path,
                                  const char *text_path) {
    (void)docx_path; (void)text_path;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernOdtToTextFile(const char *odt_path,
                                 const char *text_path) {
    (void)odt_path; (void)text_path;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernPendingDocxRunCount(void) {
    STUB_LOG();
    return 0;
}

WEAK int OpusModernPendingDocxParagraphCount(void) {
    STUB_LOG();
    return 0;
}

WEAK int OpusModernPendingDocxTableCount(void) {
    STUB_LOG();
    return 0;
}

WEAK int OpusModernGetPendingDocxTable(int index, long *cp_first,
                                       long *cp_lim, int *first_paragraph,
                                       int *rows, int *columns) {
    (void)index; (void)cp_first; (void)cp_lim;
    (void)first_paragraph; (void)rows; (void)columns;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernGetPendingDocxParagraphRange(int index, long *cp_first,
                                                long *cp_lim) {
    (void)index; (void)cp_first; (void)cp_lim;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernGetPendingDocxPage(int *page_width, int *page_height,
                                      int *margin_left, int *margin_right,
                                      int *margin_top, int *margin_bottom) {
    (void)page_width; (void)page_height; (void)margin_left;
    (void)margin_right; (void)margin_top; (void)margin_bottom;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernGetPendingDocxRun(int index, long *cp_first, long *cp_lim,
                                     int *bold, int *italic, int *underline,
                                     int *strike, int *small_caps,
                                     int *all_caps, int *hidden,
                                     int *half_points, int *color_index,
                                     char *font, int font_capacity) {
    (void)index; (void)cp_first; (void)cp_lim; (void)bold; (void)italic;
    (void)underline; (void)strike; (void)small_caps; (void)all_caps;
    (void)hidden; (void)half_points; (void)color_index; (void)font;
    (void)font_capacity;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernGetPendingDocxParagraph(
    int index, long *cp_first, long *cp_lim, int *alignment,
    int *left_indent, int *right_indent, int *first_line_indent,
    int *space_before, int *space_after, int *line_spacing,
    int *keep_together, int *keep_with_next, int *page_break_before,
    int *bottom_border) {
    (void)index; (void)cp_first; (void)cp_lim; (void)alignment;
    (void)left_indent; (void)right_indent; (void)first_line_indent;
    (void)space_before; (void)space_after; (void)line_spacing;
    (void)keep_together; (void)keep_with_next; (void)page_break_before;
    (void)bottom_border;
    STUB_LOG();
    return 0;
}

WEAK void OpusModernClearPendingDocxFormatting(void) { STUB_LOG(); }

WEAK int OpusPdfSnapshotBegin(int page_width, int page_height,
                              int margin_left, int margin_right,
                              int margin_top, int margin_bottom) {
    (void)page_width; (void)page_height; (void)margin_left;
    (void)margin_right; (void)margin_top; (void)margin_bottom;
    STUB_LOG();
    return 0;
}

WEAK int OpusPdfSnapshotAddParagraph(int alignment, int left_indent,
                                     int right_indent, int first_line_indent,
                                     int space_before, int space_after,
                                     int line_spacing, int keep_together,
                                     int keep_with_next,
                                     int page_break_before,
                                     int bottom_border) {
    (void)alignment; (void)left_indent; (void)right_indent;
    (void)first_line_indent; (void)space_before; (void)space_after;
    (void)line_spacing; (void)keep_together; (void)keep_with_next;
    (void)page_break_before; (void)bottom_border;
    STUB_LOG();
    return 0;
}

WEAK int OpusPdfSnapshotAddRun(const char *text, int length,
                               const char *font, int half_points, int bold,
                               int italic, int underline, int strike,
                               int small_caps, int all_caps, int hidden,
                               int color_index) {
    (void)text; (void)length; (void)font; (void)half_points; (void)bold;
    (void)italic; (void)underline; (void)strike; (void)small_caps;
    (void)all_caps; (void)hidden; (void)color_index;
    STUB_LOG();
    return 0;
}

WEAK int OpusPdfSnapshotExportDialog(HWND owner) {
    (void)owner;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernRtfFileToDocx(const char *rtf_path,
                                 const char *docx_path) {
    (void)rtf_path; (void)docx_path;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernRtfFileToOdt(const char *rtf_path,
                                const char *odt_path) {
    (void)rtf_path; (void)odt_path;
    STUB_LOG();
    return 0;
}

WEAK int OpusModernRtfFileToPdf(const char *rtf_path, const char *pdf_path) {
    (void)rtf_path; (void)pdf_path;
    STUB_LOG();
    return 0;
}

WEAK int OpusExportRtfToPdfDialog(HWND owner, const char *rtf) {
    (void)owner; (void)rtf;
    STUB_LOG();
    return 0;
}

WEAK int OpusExportTextToPdfDialog(HWND owner, const char *text,
                                   int length) {
    (void)owner; (void)text; (void)length;
    STUB_LOG();
    return 0;
}

/* The Unicode sidecar and modern snapshot writer live in the Windows-only
 * OPC implementation.  These defaults fail feature operations closed while
 * leaving legacy edits and rendering usable on hosts that omit that layer. */
WEAK int OpusModernBindPendingDocxUnicode(int doc) {
    (void)doc;
    return 0;
}

WEAK unsigned int OpusUnicodeScalarAt(int doc, long cp) {
    (void)doc; (void)cp;
    return 0;
}

WEAK int OpusUnicodeHasRange(int doc, long cp_first, int length) {
    (void)doc; (void)cp_first; (void)length;
    return 0;
}

WEAK void OpusUnicodeForgetDocument(int doc) { (void)doc; }

WEAK void OpusUnicodeOnReplace(int doc, long cp_first, long cp_lim,
                               long inserted_count) {
    (void)doc; (void)cp_first; (void)cp_lim; (void)inserted_count;
}

WEAK void OpusUnicodeOnReplaceCps(int destination_doc,
                                  long destination_first,
                                  long destination_lim, int source_doc,
                                  long source_first, long source_lim) {
    (void)destination_doc; (void)destination_first; (void)destination_lim;
    (void)source_doc; (void)source_first; (void)source_lim;
}

WEAK int OpusUnicodeSetInputLanguage(const char *language) {
    (void)language;
    return 0;
}

WEAK int OpusUnicodeGetInputLanguage(char *language, int capacity) {
    if (language != NULL && capacity > 0) language[0] = '\0';
    return 0;
}

WEAK int OpusUnicodeLegacyByteForScalar(unsigned int scalar) {
    return scalar <= 0xffu ? (int)scalar : (int)'?';
}

WEAK int OpusUnicodeSetScalar(int doc, long cp, unsigned int scalar) {
    (void)doc; (void)cp; (void)scalar;
    return 0;
}

WEAK int OpusUnicodeTextToUtf8(int doc, long cp_first, const char *bytes,
                               int length, int charset, char *output,
                               int capacity) {
    (void)doc; (void)cp_first; (void)bytes; (void)length; (void)charset;
    if (output != NULL && capacity > 0) output[0] = '\0';
    return -1;
}

WEAK int OpusUnicodeLanguageTagAt(int doc, long cp, char *language,
                                  int capacity) {
    (void)doc; (void)cp;
    if (language != NULL && capacity > 0) language[0] = '\0';
    return 0;
}

WEAK int OpusUnicodeClipboardToLegacy(HANDLE unicode_handle,
                                      HANDLE *legacy_handle) {
    (void)unicode_handle;
    if (legacy_handle != NULL) *legacy_handle = NULL;
    return 0;
}

WEAK HANDLE OpusUnicodeCreateClipboardHandle(int doc, long cp_first,
                                             HANDLE legacy_handle) {
    (void)doc; (void)cp_first; (void)legacy_handle;
    return NULL;
}

WEAK int OpusUnicodeBindPendingClipboard(int doc) {
    (void)doc;
    return 0;
}

WEAK BOOL OpusUnicodeExtTextOut(HDC dc, int x, int y, UINT options,
                                const RECT *rectangle, int doc,
                                long cp_first, const char *bytes,
                                UINT length, const int *advances) {
    (void)doc; (void)cp_first;
    return ExtTextOutA(dc, x, y, options, rectangle, bytes, length, advances);
}

WEAK int OpusPdfSnapshotAddRunUtf8(
    const char *text, int length, const char *font, int half_points,
    int bold, int italic, int underline, int strike, int small_caps,
    int all_caps, int hidden, int color_index, const char *language,
    int charset) {
    (void)text; (void)length; (void)font; (void)half_points;
    (void)bold; (void)italic; (void)underline; (void)strike;
    (void)small_caps; (void)all_caps; (void)hidden; (void)color_index;
    (void)language; (void)charset;
    return 0;
}

WEAK int OpusDocxSnapshotExportPath(const char *path) {
    (void)path;
    return 0;
}
