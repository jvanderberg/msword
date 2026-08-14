/* wb_commdlg.c — GetOpenFileNameA / GetSaveFileNameA for the SDL2 backend.
 *
 * Classic Win3.x file dialog: sunken EDIT with the proposed name, LISTBOX
 * of the current directory (directories bracketed, "[..]" to go up), a
 * STATIC showing the current path, OK / Cancel.  Built the same way the
 * SDM runtime builds its native dialogs: a WS_POPUP window with the frame
 * and caption painted in the client area (the backend has no non-client
 * area), stock backend control classes, and a nested modal message loop
 * driven through IsDialogMessageA (Enter -> WM_COMMAND 1, Esc -> 2).
 *
 * Paths are trafficked in POSIX form ('/', absolute) — that is what
 * GetFullPathNameA/stub_path produce and what CopyFileA & friends accept.
 */

#include <windows.h>

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---- geometry (matches the SDM native dialog frame) -------------------- */
#define FD_FRAME 4          /* border margin, all sides */
#define FD_CAPTION 19       /* painted title bar height */
#define FD_MARGIN 8
#define FD_WIDTH 420        /* total window width */
#define FD_ROW_H 16         /* WBListProc hardcodes 16px rows */
#define FD_LIST_ROWS 12
#define FD_EDIT_H 20
#define FD_BTN_W 80
#define FD_BTN_H 24

#define FD_ID_OK 1
#define FD_ID_CANCEL 2
#define FD_ID_LIST 100

#define FD_MAX_ITEMS 256

typedef struct {
    OPENFILENAMEA *ofn;
    int saving;
    char dir[1024];          /* current directory, POSIX absolute */
    char pattern[256];       /* "*.doc;*.dot" style filter pattern */
    HWND dlg, edit, list, path_static;
    int done;
    BOOL accepted;
    int last_sel;            /* double-click detection on the listbox */
    DWORD last_sel_tick;
} FileDlgState;

static FileDlgState g_fd;
static char g_last_open_dir[1024];

/* ---- small helpers ------------------------------------------------------ */

static void fd_lower(char *s) {
    for (; *s != '\0'; ++s) *s = (char)tolower((unsigned char)*s);
}

/* Case-insensitive match of name against "*.doc;*.dot" style patterns. */
static int fd_pattern_match(const char *pattern, const char *name) {
    char nm[512], pat[128];
    const char *p = pattern;
    strncpy(nm, name, sizeof(nm) - 1);
    nm[sizeof(nm) - 1] = '\0';
    fd_lower(nm);
    while (*p != '\0') {
        size_t n = strcspn(p, ";");
        if (n > 0 && n < sizeof(pat)) {
            memcpy(pat, p, n);
            pat[n] = '\0';
            fd_lower(pat);
            if (strcmp(pat, "*.*") == 0 || strcmp(pat, "*") == 0 ||
                fnmatch(pat, nm, 0) == 0) {
                return 1;
            }
        }
        p += n;
        if (*p == ';') ++p;
    }
    return 0;
}

/* Select the nFilterIndex'th (1-based) pattern from the double-NUL
 * name\0pattern\0...\0\0 filter block. */
static void fd_pick_pattern(const OPENFILENAMEA *ofn, char *out, size_t cb) {
    const char *p = ofn->lpstrFilter;
    DWORD index = ofn->nFilterIndex > 0 ? ofn->nFilterIndex : 1;
    strncpy(out, "*.*", cb - 1);
    out[cb - 1] = '\0';
    if (p == NULL) return;
    while (*p != '\0') {
        const char *pattern;
        p += strlen(p) + 1;          /* skip display name */
        if (*p == '\0') break;
        pattern = p;
        p += strlen(p) + 1;
        if (--index == 0) {
            strncpy(out, pattern, cb - 1);
            out[cb - 1] = '\0';
            return;
        }
    }
}

/* Windows-or-POSIX input path -> POSIX absolute, using GetFullPathNameA
 * (which routes through stub_path for '\\' and drive-letter forms). */
static void fd_normalize(const char *in, char *out, size_t cb) {
    char full[1024];
    if (GetFullPathNameA(in, (DWORD)sizeof(full), full, NULL) == 0 ||
        full[0] == '\0') {
        strncpy(out, in, cb - 1);
        out[cb - 1] = '\0';
        return;
    }
    strncpy(out, full, cb - 1);
    out[cb - 1] = '\0';
}

static int fd_is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static void fd_remember_open_dir(const char *path) {
    if (g_fd.saving || path == NULL || !fd_is_dir(path)) return;
    strncpy(g_last_open_dir, path, sizeof(g_last_open_dir) - 1);
    g_last_open_dir[sizeof(g_last_open_dir) - 1] = '\0';
}

static int fd_cmp(const void *a, const void *b) {
    return strcasecmp(*(const char *const *)a, *(const char *const *)b);
}

/* ---- listbox population -------------------------------------------------- */

static void fd_populate(void) {
    DIR *d;
    struct dirent *ent;
    char *dirs[FD_MAX_ITEMS], *files[FD_MAX_ITEMS];
    int ndirs = 0, nfiles = 0, i;

    SendMessageA(g_fd.list, LB_RESETCONTENT, 0, 0);
    SetWindowTextA(g_fd.path_static, g_fd.dir);

    d = opendir(g_fd.dir);
    if (d != NULL) {
        while ((ent = readdir(d)) != NULL) {
            char full[1200];
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                continue;
            if (ent->d_name[0] == '.')   /* hide dotfiles: closest to DOS */
                continue;
            snprintf(full, sizeof(full), "%s/%s", g_fd.dir, ent->d_name);
            if (fd_is_dir(full)) {
                if (ndirs < FD_MAX_ITEMS)
                    dirs[ndirs++] = strdup(ent->d_name);
            } else if (fd_pattern_match(g_fd.pattern, ent->d_name)) {
                if (nfiles < FD_MAX_ITEMS)
                    files[nfiles++] = strdup(ent->d_name);
            }
        }
        closedir(d);
    }
    qsort(dirs, (size_t)ndirs, sizeof(dirs[0]), fd_cmp);
    qsort(files, (size_t)nfiles, sizeof(files[0]), fd_cmp);

    if (strcmp(g_fd.dir, "/") != 0)
        SendMessageA(g_fd.list, LB_ADDSTRING, 0, (LPARAM)"[..]");
    for (i = 0; i < ndirs; ++i) {
        char item[300];
        snprintf(item, sizeof(item), "[%s]", dirs[i]);
        SendMessageA(g_fd.list, LB_ADDSTRING, 0, (LPARAM)item);
        free(dirs[i]);
    }
    for (i = 0; i < nfiles; ++i) {
        SendMessageA(g_fd.list, LB_ADDSTRING, 0, (LPARAM)files[i]);
        free(files[i]);
    }
    g_fd.last_sel = -1;
    g_fd.last_sel_tick = 0;
    InvalidateRect(g_fd.list, NULL, TRUE);
}

static void fd_navigate(const char *name) {
    if (strcmp(name, "..") == 0) {
        char *slash = strrchr(g_fd.dir, '/');
        if (slash != NULL && slash != g_fd.dir)
            *slash = '\0';
        else
            strcpy(g_fd.dir, "/");
    } else {
        size_t len = strlen(g_fd.dir);
        snprintf(g_fd.dir + len, sizeof(g_fd.dir) - len, "%s%s",
                 (len > 0 && g_fd.dir[len - 1] == '/') ? "" : "/", name);
        if (!fd_is_dir(g_fd.dir)) {   /* refuse silently */
            g_fd.dir[len] = '\0';
            return;
        }
    }
    fd_remember_open_dir(g_fd.dir);
    fd_populate();
}

/* ---- OK / accept --------------------------------------------------------- */

static void fd_accept(void) {
    char text[512], path[1200];
    const char *base;
    OPENFILENAMEA *ofn = g_fd.ofn;
    size_t len, i;

    text[0] = '\0';
    GetWindowTextA(g_fd.edit, text, (int)sizeof(text));
    len = strlen(text);
    while (len > 0 && text[len - 1] == ' ') text[--len] = '\0';
    if (len == 0) return;

    /* Bracketed selection = navigate into that directory. */
    if (text[0] == '[' && text[len - 1] == ']') {
        text[len - 1] = '\0';
        SetWindowTextA(g_fd.edit, "");
        fd_navigate(text + 1);
        return;
    }

    /* Typed a wildcard? Re-filter instead of accepting. */
    if (strpbrk(text, "*?") != NULL) {
        strncpy(g_fd.pattern, text, sizeof(g_fd.pattern) - 1);
        g_fd.pattern[sizeof(g_fd.pattern) - 1] = '\0';
        fd_populate();
        return;
    }

    /* Build the full POSIX path. */
    for (i = 0; text[i] != '\0'; ++i)
        if (text[i] == '\\') text[i] = '/';
    if (text[0] == '/' ||
        (isalpha((unsigned char)text[0]) && text[1] == ':')) {
        fd_normalize(text, path, sizeof(path));
    } else {
        char joined[1200];
        snprintf(joined, sizeof(joined), "%s/%s", g_fd.dir, text);
        fd_normalize(joined, path, sizeof(path));
    }

    /* Typed name is an existing directory -> navigate. */
    if (fd_is_dir(path)) {
        strncpy(g_fd.dir, path, sizeof(g_fd.dir) - 1);
        g_fd.dir[sizeof(g_fd.dir) - 1] = '\0';
        fd_remember_open_dir(g_fd.dir);
        SetWindowTextA(g_fd.edit, "");
        fd_populate();
        return;
    }

    /* Default extension when the basename has none. */
    base = strrchr(path, '/');
    base = base != NULL ? base + 1 : path;
    if (strchr(base, '.') == NULL && ofn->lpstrDefExt != NULL &&
        ofn->lpstrDefExt[0] != '\0') {
        size_t plen = strlen(path);
        snprintf(path + plen, sizeof(path) - plen, ".%s", ofn->lpstrDefExt);
    }

    if (!g_fd.saving && (ofn->Flags & OFN_FILEMUSTEXIST) != 0) {
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
            MessageBeep(0);
            return;
        }
    }

    if (ofn->lpstrFile == NULL || ofn->nMaxFile == 0) return;
    strncpy(ofn->lpstrFile, path, ofn->nMaxFile - 1);
    ofn->lpstrFile[ofn->nMaxFile - 1] = '\0';

    base = strrchr(ofn->lpstrFile, '/');
    ofn->nFileOffset = (WORD)(base != NULL ? (base + 1) - ofn->lpstrFile : 0);
    base = strrchr(ofn->lpstrFile + ofn->nFileOffset, '.');
    ofn->nFileExtension =
        (WORD)(base != NULL ? (base + 1) - ofn->lpstrFile : 0);
    if (ofn->lpstrFileTitle != NULL && ofn->nMaxFileTitle > 0) {
        strncpy(ofn->lpstrFileTitle, ofn->lpstrFile + ofn->nFileOffset,
                ofn->nMaxFileTitle - 1);
        ofn->lpstrFileTitle[ofn->nMaxFileTitle - 1] = '\0';
    }

    g_fd.accepted = TRUE;
    g_fd.done = 1;
}

static void fd_list_selection(void) {
    LRESULT sel = SendMessageA(g_fd.list, LB_GETCURSEL, 0, 0);
    char item[300];
    DWORD now = GetTickCount();
    if (sel < 0) return;
    item[0] = '\0';
    SendMessageA(g_fd.list, LB_GETTEXT, (WPARAM)sel, (LPARAM)item);
    if (item[0] == '\0') return;
    SetWindowTextA(g_fd.edit, item);
    /* WBListProc has no dblclk notification; approximate with a re-click
     * on the same row within half a second. */
    if ((int)sel == g_fd.last_sel && now - g_fd.last_sel_tick < 500) {
        fd_accept();
        return;
    }
    g_fd.last_sel = (int)sel;
    g_fd.last_sel_tick = now;
}

/* ---- editable EDIT (backend EDIT class has no WM_CHAR handling) --------- */

static LRESULT CALLBACK FdEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CHAR: {
        char buf[512];
        size_t len;
        unsigned ch = (unsigned)wp;
        buf[0] = '\0';
        GetWindowTextA(hwnd, buf, (int)sizeof(buf));
        len = strlen(buf);
        if (ch == '\b') {
            if (len > 0) buf[len - 1] = '\0';
        } else if (ch >= 0x20 && ch < 0x7F && len < sizeof(buf) - 2) {
            buf[len] = (char)ch;
            buf[len + 1] = '\0';
        } else {
            return 0;   /* \r, \x1b, \t: handled by IsDialogMessageA */
        }
        SetWindowTextA(hwnd, buf);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT r;
        char buf[512];
        HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
        HBRUSH shadow = CreateSolidBrush(RGB(128, 128, 128));
        HBRUSH hilite = CreateSolidBrush(RGB(255, 255, 255));
        HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
        RECT e;
        GetClientRect(hwnd, &r);
        FillRect(hdc, &r, white);
        /* sunken edge */
        e = r; e.bottom = e.top + 1; FillRect(hdc, &e, shadow);
        e = r; e.right = e.left + 1; FillRect(hdc, &e, shadow);
        e = r; e.top = e.bottom - 1; FillRect(hdc, &e, hilite);
        e = r; e.left = e.right - 1; FillRect(hdc, &e, hilite);
        buf[0] = '\0';
        GetWindowTextA(hwnd, buf, (int)sizeof(buf));
        if (buf[0] != '\0') {
            SIZE sz = {0, 0};
            GetTextExtentPoint32A(hdc, buf, (int)strlen(buf), &sz);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(0, 0, 0));
            TextOutA(hdc, r.left + 4, (r.top + r.bottom - sz.cy) / 2, buf,
                     (int)strlen(buf));
            /* caret */
            e.left = r.left + 5 + sz.cx; e.right = e.left + 1;
            e.top = r.top + 3; e.bottom = r.bottom - 3;
            FillRect(hdc, &e, black);
        } else {
            e.left = r.left + 4; e.right = e.left + 1;
            e.top = r.top + 3; e.bottom = r.bottom - 3;
            FillRect(hdc, &e, black);
        }
        DeleteObject(white);
        DeleteObject(shadow);
        DeleteObject(hilite);
        DeleteObject(black);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SETTEXT: {
        LRESULT rv = DefWindowProcA(hwnd, msg, wp, lp);
        InvalidateRect(hwnd, NULL, TRUE);
        return rv;
    }
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

/* ---- the dialog window --------------------------------------------------- */

static LRESULT CALLBACK FdDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        /* Classic Win3.x frame: gray face, black outline, raised edge,
         * navy caption — same look as opus_sdm_runtime's native dialogs. */
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT r, e, cap;
        char caption[128];
        HBRUSH face = CreateSolidBrush(RGB(192, 192, 192));
        HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
        HBRUSH hilite = CreateSolidBrush(RGB(255, 255, 255));
        HBRUSH shadow = CreateSolidBrush(RGB(128, 128, 128));
        HBRUSH navy = CreateSolidBrush(RGB(0, 0, 128));
        GetClientRect(hwnd, &r);
        FillRect(hdc, &r, face);
        e = r; e.bottom = e.top + 1; FillRect(hdc, &e, black);
        e = r; e.top = e.bottom - 1; FillRect(hdc, &e, black);
        e = r; e.right = e.left + 1; FillRect(hdc, &e, black);
        e = r; e.left = e.right - 1; FillRect(hdc, &e, black);
        e.left = r.left + 1; e.right = r.right - 1;
        e.top = r.top + 1; e.bottom = r.top + 2; FillRect(hdc, &e, hilite);
        e.top = r.top + 1; e.bottom = r.bottom - 1;
        e.right = r.left + 2; FillRect(hdc, &e, hilite);
        e.left = r.left + 1; e.right = r.right - 1;
        e.top = r.bottom - 2; e.bottom = r.bottom - 1; FillRect(hdc, &e, shadow);
        e.left = r.right - 2; e.right = r.right - 1;
        e.top = r.top + 1; e.bottom = r.bottom - 1; FillRect(hdc, &e, shadow);
        cap.left = r.left + 2; cap.top = r.top + 2;
        cap.right = r.right - 2; cap.bottom = r.top + 2 + FD_CAPTION;
        FillRect(hdc, &cap, navy);
        caption[0] = '\0';
        GetWindowTextA(hwnd, caption, (int)sizeof(caption));
        if (caption[0] != '\0') {
            SIZE sz = {0, 0};
            GetTextExtentPoint32A(hdc, caption, (int)strlen(caption), &sz);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(255, 255, 255));
            TextOutA(hdc, (cap.left + cap.right - sz.cx) / 2,
                     (cap.top + cap.bottom - sz.cy) / 2, caption,
                     (int)strlen(caption));
        }
        DeleteObject(face);
        DeleteObject(black);
        DeleteObject(hilite);
        DeleteObject(shadow);
        DeleteObject(navy);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_COMMAND:
        if (hwnd != g_fd.dlg || g_fd.done) return 0;
        switch (LOWORD(wp)) {
        case FD_ID_OK:
            fd_accept();
            return 0;
        case FD_ID_CANCEL:
            g_fd.accepted = FALSE;
            g_fd.done = 1;
            return 0;
        case FD_ID_LIST:
            if (HIWORD(wp) == LBN_SELCHANGE) {
                fd_list_selection();
            } else if (HIWORD(wp) == LBN_DBLCLK) {
                fd_list_selection();
                if (!g_fd.done) fd_accept();
            }
            return 0;
        }
        return 0;
    case WM_CLOSE:
        g_fd.accepted = FALSE;
        g_fd.done = 1;
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
}

static int fd_ensure_classes(void) {
    static int done;
    WNDCLASSEXA cls;
    if (done) return 1;
    memset(&cls, 0, sizeof(cls));
    cls.cbSize = sizeof(cls);
    cls.style = CS_DBLCLKS;
    cls.lpfnWndProc = FdDlgProc;
    cls.hInstance = GetModuleHandleA(NULL);
    cls.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    cls.lpszClassName = "WBFileDialog";
    if (RegisterClassExA(&cls) == 0 &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return 0;
    }
    memset(&cls, 0, sizeof(cls));
    cls.cbSize = sizeof(cls);
    cls.lpfnWndProc = FdEditProc;
    cls.hInstance = GetModuleHandleA(NULL);
    cls.lpszClassName = "WBFileDialogEdit";
    if (RegisterClassExA(&cls) == 0 &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return 0;
    }
    done = 1;
    return 1;
}

static HWND fd_child(const char *cls, const char *text, DWORD style, int x,
                     int y, int w, int h, int id) {
    HWND hwnd = CreateWindowExA(
        0, cls, text, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, x, y,
        w, h, g_fd.dlg, (HMENU)(uintptr_t)(unsigned)id,
        GetModuleHandleA(NULL), NULL);
    if (hwnd != NULL) {
        SendMessageA(hwnd, WM_SETFONT,
                     (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 0);
    }
    return hwnd;
}

/* ---- the modal driver ---------------------------------------------------- */

int WBCommonDialogActive(void) {
    return g_fd.dlg != NULL;
}

static BOOL fd_run(OPENFILENAMEA *ofn, int saving) {
    HWND owner;
    HWND previous_focus;
    int restore_owner = 0;
    RECT anchor;
    const char *title;
    int content_w, list_h, width, height, x, y, cx, cy;
    MSG msg;

    if (ofn == NULL || !fd_ensure_classes()) return FALSE;

    memset(&g_fd, 0, sizeof(g_fd));
    g_fd.ofn = ofn;
    g_fd.saving = saving;
    g_fd.last_sel = -1;

    fd_pick_pattern(ofn, g_fd.pattern, sizeof(g_fd.pattern));

    if (ofn->lpstrInitialDir != NULL && ofn->lpstrInitialDir[0] != '\0') {
        fd_normalize(ofn->lpstrInitialDir, g_fd.dir, sizeof(g_fd.dir));
    }
    if (g_fd.dir[0] == '\0' || !fd_is_dir(g_fd.dir)) {
        if (getcwd(g_fd.dir, sizeof(g_fd.dir)) == NULL)
            strcpy(g_fd.dir, "/");
    }

    owner = ofn->hwndOwner;
    if (owner != NULL && !IsWindow(owner)) owner = NULL;
    if (owner == NULL) owner = GetActiveWindow();
    previous_focus = GetFocus();
    if (previous_focus != NULL && !IsWindow(previous_focus))
        previous_focus = NULL;

    title = ofn->lpstrTitle != NULL ? ofn->lpstrTitle
                                    : (saving ? "Save As" : "Open");

    content_w = FD_WIDTH - 2 * (FD_FRAME + FD_MARGIN);
    list_h = FD_LIST_ROWS * FD_ROW_H + 4;
    width = FD_WIDTH;
    height = 2 * FD_FRAME + FD_CAPTION + FD_MARGIN   /* top */
             + 16 + 4                                /* filename label */
             + FD_EDIT_H + 6                         /* edit */
             + 16 + 2                                /* path static */
             + list_h + FD_MARGIN                    /* listbox */
             + FD_BTN_H + FD_MARGIN;                 /* buttons */

    memset(&anchor, 0, sizeof(anchor));
    if (owner == NULL || !GetWindowRect(owner, &anchor)) {
        SystemParametersInfoA(SPI_GETWORKAREA, 0, &anchor, 0);
    }
    x = anchor.left + ((anchor.right - anchor.left) - width) / 2;
    y = anchor.top + ((anchor.bottom - anchor.top) - height) / 2;
    if (x < 0) x = 0;
    if (y < 0) y = 0;

    g_fd.dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "WBFileDialog", title,
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, x, y, width,
        height, owner, NULL, GetModuleHandleA(NULL), NULL);
    if (g_fd.dlg == NULL) return FALSE;

    cx = FD_FRAME + FD_MARGIN;
    cy = FD_FRAME + FD_CAPTION + FD_MARGIN;
    fd_child("STATIC", "File Name:", SS_LEFT, cx, cy, content_w, 16, 0);
    cy += 16 + 4;
    g_fd.edit = fd_child("WBFileDialogEdit", "", 0, cx, cy, content_w,
                         FD_EDIT_H, 101);
    cy += FD_EDIT_H + 6;
    g_fd.path_static = fd_child("STATIC", g_fd.dir, SS_LEFT, cx, cy,
                                content_w, 16, 0);
    cy += 16 + 2;
    g_fd.list = fd_child("LISTBOX", "", WS_BORDER, cx, cy, content_w, list_h,
                         FD_ID_LIST);
    cy += list_h + FD_MARGIN;
    fd_child("BUTTON", "OK", BS_DEFPUSHBUTTON,
             cx + content_w - 2 * FD_BTN_W - FD_MARGIN, cy, FD_BTN_W,
             FD_BTN_H, FD_ID_OK);
    fd_child("BUTTON", "Cancel", BS_PUSHBUTTON, cx + content_w - FD_BTN_W,
             cy, FD_BTN_W, FD_BTN_H, FD_ID_CANCEL);

    /* Proposed filename: the basename already staged in lpstrFile. */
    if (ofn->lpstrFile != NULL && ofn->lpstrFile[0] != '\0') {
        char initial[512];
        const char *bs;
        size_t i;
        strncpy(initial, ofn->lpstrFile, sizeof(initial) - 1);
        initial[sizeof(initial) - 1] = '\0';
        for (i = 0; initial[i] != '\0'; ++i)
            if (initial[i] == '\\') initial[i] = '/';
        bs = strrchr(initial, '/');
        SetWindowTextA(g_fd.edit, bs != NULL ? bs + 1 : initial);
    }

    fd_populate();

    if (owner != NULL && IsWindowEnabled(owner)) {
        EnableWindow(owner, FALSE);
        restore_owner = 1;
    }
    ShowWindow(g_fd.dlg, SW_SHOW);
    UpdateWindow(g_fd.dlg);
    SetActiveWindow(g_fd.dlg);
    SetFocus(g_fd.edit);

    while (!g_fd.done) {
        int status = GetMessageA(&msg, NULL, 0, 0);
        if (status <= 0) {
            if (status == 0) PostQuitMessage((int)msg.wParam);
            g_fd.accepted = FALSE;
            break;
        }
        if (!IsDialogMessageA(g_fd.dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }

    DestroyWindow(g_fd.dlg);
    if (restore_owner && owner != NULL && IsWindow(owner)) {
        EnableWindow(owner, TRUE);
        SetActiveWindow(owner);
    }
    /* Destroying the dialog also destroys its focused edit child, leaving
     * the backend with no focus.  Restore the exact pre-modal document pane
     * so immediate typing/Shift+Arrow does not target the top-level owner. */
    if (previous_focus != NULL && IsWindow(previous_focus)) {
        SetFocus(previous_focus);
    } else if (owner != NULL && IsWindow(owner)) {
        SetFocus(owner);
    }
    g_fd.dlg = g_fd.edit = g_fd.list = g_fd.path_static = NULL;
    return g_fd.accepted;
}

/* ---- API ----------------------------------------------------------------- */

/* Strong override of the weak stub in win32_stubs.c: the stub returns
 * FALSE on EEXIST without setting the last error, which makes the SDM
 * runtime's make_win95_staging_path() fail every run after the first
 * (it checks GetLastError() == ERROR_ALREADY_EXISTS).  Save As dead-ends
 * on "Word could not prepare a temporary document file" without this. */
BOOL CreateDirectoryA(LPCSTR path, void *security) {
    char posix[1024];
    (void)security;
    if (path == NULL) return FALSE;
    fd_normalize(path, posix, sizeof(posix));
    if (mkdir(posix, 0755) == 0) {
        return TRUE;
    }
    SetLastError(errno == EEXIST ? ERROR_ALREADY_EXISTS
                 : errno == ENOENT ? ERROR_PATH_NOT_FOUND
                                   : ERROR_ACCESS_DENIED);
    return FALSE;
}

/* Strong override of the weak stub: the stub converts the result to POSIX
 * form even when the caller passed a DOS-style directory ("C:\W95TEMP").
 * The engine's Save As dialog proc validates the resulting name as a DOS
 * filename and rejects "/Users/..." ("Not a valid file name"), so keep the
 * output in the same flavor the caller used; every file API round-trips
 * both forms through stub_path. */
UINT GetTempFileNameA(LPCSTR dir, LPCSTR prefix, UINT unique, LPSTR out) {
    static UINT next_unique;
    char posix_dir[1024], posix_file[1200];
    const char *base = dir != NULL ? dir : "/tmp";
    const char *pre = prefix != NULL ? prefix : "tmp";
    int dos = strchr(base, '\\') != NULL ||
              (isalpha((unsigned char)base[0]) && base[1] == ':');
    size_t blen = strlen(base);
    char sep = dos ? '\\' : '/';
    int need_sep = blen > 0 && base[blen - 1] != sep;
    UINT attempt;

    fd_normalize(base, posix_dir, sizeof(posix_dir));
    if (unique != 0) {
        snprintf(out, MAX_PATH, "%s%s%.3s%04X.TMP", base,
                 need_sep ? (dos ? "\\" : "/") : "", pre, unique & 0xFFFF);
        return unique;
    }
    if (next_unique == 0) {
        next_unique = (UINT)(getpid() & 0xFFFF) | 1;
    }
    for (attempt = next_unique; attempt != 0;
         attempt = (attempt + 1) & 0xFFFF) {
        int fd;
        snprintf(posix_file, sizeof(posix_file), "%s/%.3s%04X.TMP",
                 posix_dir, pre, attempt);
        fd = open(posix_file, O_CREAT | O_EXCL | O_RDWR, 0644);
        if (fd >= 0) {
            close(fd);
            /* The caller is allowed to remove this file and immediately ask
             * for another name.  Advance the seed before returning so that
             * such a retry cannot regenerate the same candidate forever. */
            next_unique = (attempt + 1) & 0xFFFF;
            if (next_unique == 0) next_unique = 1;
            snprintf(out, MAX_PATH, "%s%s%.3s%04X.TMP", base,
                     need_sep ? (dos ? "\\" : "/") : "", pre, attempt);
            return attempt;
        }
        if (errno != EEXIST) break;
    }
    return 0;
}

BOOL GetOpenFileNameA(OPENFILENAMEA *ofn) {
    return fd_run(ofn, 0);
}

/* The Word SDM bridge supplies an initial directory on every invocation,
 * including a short-lived staging directory after an Open.  Expose the
 * last directory that this dialog actually entered or opened from so the
 * next File > Open can prefer meaningful user state. */
const char *WBCommonDialogLastOpenDirectory(void) {
    return g_last_open_dir[0] != '\0' ? g_last_open_dir : NULL;
}

void WBCommonDialogRememberOpenedPath(const char *path) {
    char normalized[1200];
    char *slash;
    if (path == NULL || path[0] == '\0') return;
    fd_normalize(path, normalized, sizeof(normalized));
    slash = strrchr(normalized, '/');
    if (slash == normalized)
        slash[1] = '\0';
    else if (slash != NULL)
        *slash = '\0';
    /* This API is called only after Word has validated and staged an Open;
     * it is independent of whichever dialog happens to be active now. */
    if (fd_is_dir(normalized)) {
        strncpy(g_last_open_dir, normalized, sizeof(g_last_open_dir) - 1);
        g_last_open_dir[sizeof(g_last_open_dir) - 1] = '\0';
    }
}

BOOL GetSaveFileNameA(OPENFILENAMEA *ofn) {
    return fd_run(ofn, 1);
}

DWORD CommDlgExtendedError(void) {
    return 0;   /* cancel/failure is always the benign "user cancelled" */
}
