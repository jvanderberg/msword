#pragma once

/*
 * Win32 shim for the macOS port of Word for Windows 1.1a.
 *
 * Declares the subset of the Win32 API surface that the Opus engine and the
 * x64 compatibility layer actually use. Implementations live in the SDL2
 * backend (src/port/macos/backend/). This header is grown strictly on
 * demand, driven by compile errors from the engine, so that the shim's
 * surface stays an honest inventory of what Word needs.
 */

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- calling-convention / storage-class vocabulary ------------------- */

#define WINAPI
#define CALLBACK
#define APIENTRY
#define PASCAL
#define FAR
#define NEAR
#define CONST const
#define VOID void
#define WINBASEAPI
#define WINUSERAPI
#define WINGDIAPI
#define __cdecl
#define _cdecl
#define cdecl

/* ---- fixed-width fundamental types ------------------------------------ */

typedef int BOOL;
typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef unsigned int DWORD;
typedef unsigned int UINT;
typedef int INT;
typedef int LONG;          /* Windows LONG is ALWAYS 32-bit (LLP64); the engine
                              casts struct RC(4x int) <-> RECT, PT <-> POINT, so
                              an 8-byte LONG corrupts the stack at every cast. */
typedef unsigned int ULONG;
typedef short SHORT;
typedef unsigned short USHORT;
typedef char CHAR;
typedef unsigned char UCHAR;
typedef float FLOAT;
typedef double DOUBLE;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;

typedef intptr_t INT_PTR;
typedef uintptr_t UINT_PTR;
typedef intptr_t LONG_PTR;
typedef uintptr_t ULONG_PTR;
typedef ULONG_PTR DWORD_PTR;
typedef size_t SIZE_T;

typedef void *PVOID;
typedef void *LPVOID;
typedef const void *LPCVOID;
typedef CHAR *PSTR, *LPSTR;
typedef const CHAR *PCSTR, *LPCSTR;
typedef BYTE *PBYTE, *LPBYTE;
typedef WORD *PWORD, *LPWORD;
typedef DWORD *PDWORD, *LPDWORD;
typedef INT *PINT, *LPINT;
typedef LONG *PLONG, *LPLONG;
typedef BOOL *PBOOL, *LPBOOL;

typedef UINT_PTR WPARAM;
typedef LONG_PTR LPARAM;
typedef LONG_PTR LRESULT;

typedef WORD ATOM;
typedef DWORD COLORREF;
typedef int HFILE;

#ifndef FALSE
#define FALSE 0
#endif
#ifndef TRUE
#define TRUE 1
#endif
#ifndef NULL
#define NULL ((void *)0)
#endif

#define MAX_PATH 260

/* ---- handles ----------------------------------------------------------- */

typedef struct OpusHandle__ *HANDLE;
typedef HANDLE HWND, HDC, HMENU, HICON, HCURSOR, HBRUSH, HPEN, HFONT,
    HBITMAP, HRGN, HPALETTE, HGDIOBJ, HINSTANCE, HMODULE, HGLOBAL, HLOCAL,
    HACCEL, HDRVR, HRSRC, HSTR, HTASK;
typedef HANDLE *LPHANDLE;
/* HINST is intentionally NOT typedef'd here: the engine's own lib/dac.h
 * defines "typedef WORD HINST;" (its Win16 spelling), and the real Win32
 * SDK likewise leaves HINST to the app. Defining it here collides. */

/* Win32 FARPROC is unprototyped: Opus calls through it with arbitrary
 * argument lists (GetProcAddress results). K&R parens in C, (...) in C++. */
#ifdef __cplusplus
typedef intptr_t (*FARPROC)(...);
#else
typedef intptr_t (*FARPROC)();
#endif
typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef BOOL (*DLGPROC)(HWND, UINT, WPARAM, LPARAM);
typedef VOID (*TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);

/* ---- geometry ---------------------------------------------------------- */

typedef struct tagPOINT {
    LONG x;
    LONG y;
} POINT, *PPOINT, *LPPOINT;

typedef struct tagRECT {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
} RECT, *PRECT, *LPRECT;
typedef const RECT *LPCRECT;

typedef struct tagSIZE {
    LONG cx;
    LONG cy;
} SIZE, *PSIZE, *LPSIZE;

/* ---- messages ---------------------------------------------------------- */

typedef struct tagMSG {
    HWND hwnd;
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
    DWORD time;
    POINT pt;
} MSG, *PMSG, *LPMSG;

#define LOBYTE(w) ((BYTE)((DWORD_PTR)(w) & 0xff))
#define HIBYTE(w) ((BYTE)(((DWORD_PTR)(w) >> 8) & 0xff))
#define LOWORD(l) ((WORD)((DWORD_PTR)(l) & 0xffff))
#define HIWORD(l) ((WORD)(((DWORD_PTR)(l) >> 16) & 0xffff))
#define MAKEWORD(a, b) ((WORD)(((BYTE)(a)) | ((WORD)((BYTE)(b))) << 8))
#define MAKELONG(a, b) ((LONG)(((WORD)(a)) | ((DWORD)((WORD)(b))) << 16))
#define MAKELPARAM(l, h) ((LPARAM)MAKELONG(l, h))
#define MAKELRESULT(l, h) ((LRESULT)MAKELONG(l, h))
#define MAKEINTRESOURCE(i) ((LPCSTR)(ULONG_PTR)((WORD)(i)))
#define MAKEINTATOM(i) ((LPCSTR)(ULONG_PTR)((WORD)(i)))

#define RGB(r, g, b) \
    ((COLORREF)(((BYTE)(r)) | ((WORD)((BYTE)(g)) << 8) | \
                (((DWORD)(BYTE)(b)) << 16)))
#define GetRValue(rgb) ((BYTE)(rgb))
#define GetGValue(rgb) ((BYTE)((rgb) >> 8))
#define GetBValue(rgb) ((BYTE)((rgb) >> 16))

/* Window messages (Win16 numeric values preserved). */
#define WM_NULL 0x0000
#define WM_CREATE 0x0001
#define WM_DESTROY 0x0002
#define WM_MOVE 0x0003
#define WM_SIZE 0x0005
#define WM_ACTIVATE 0x0006
#define WM_SETFOCUS 0x0007
#define WM_KILLFOCUS 0x0008
#define WM_ENABLE 0x000A
#define WM_SETREDRAW 0x000B
#define WM_SETTEXT 0x000C
#define WM_GETTEXT 0x000D
#define WM_GETTEXTLENGTH 0x000E
#define WM_PAINT 0x000F
#define WM_CLOSE 0x0010
#define WM_QUERYENDSESSION 0x0011
#define WM_QUIT 0x0012
#define WM_QUERYOPEN 0x0013
#define WM_ERASEBKGND 0x0014
#define WM_SYSCOLORCHANGE 0x0015
#define WM_ENDSESSION 0x0016
#define WM_SHOWWINDOW 0x0018
#define WM_WININICHANGE 0x001A
#define WM_DEVMODECHANGE 0x001B
#define WM_ACTIVATEAPP 0x001C
#define WM_FONTCHANGE 0x001D
#define WM_TIMECHANGE 0x001E
#define WM_CANCELMODE 0x001F
#define WM_SETCURSOR 0x0020
#define WM_MOUSEACTIVATE 0x0021
#define WM_CHILDACTIVATE 0x0022
#define WM_QUEUESYNC 0x0023
#define WM_GETMINMAXINFO 0x0024
#define WM_PAINTICON 0x0026
#define WM_ICONERASEBKGND 0x0027
#define WM_NEXTDLGCTL 0x0028
#define WM_DRAWITEM 0x002B
#define WM_MEASUREITEM 0x002C
#define WM_DELETEITEM 0x002D
#define WM_VKEYTOITEM 0x002E
#define WM_CHARTOITEM 0x002F
#define WM_SETFONT 0x0030
#define WM_GETFONT 0x0031
#define WM_COMMNOTIFY 0x0044
#define WM_COMPACTING 0x0041
#define WM_NCCREATE 0x0081
#define WM_NCDESTROY 0x0082
#define WM_NCCALCSIZE 0x0083
#define WM_NCHITTEST 0x0084
#define WM_NCPAINT 0x0085
#define WM_NCACTIVATE 0x0086
#define WM_GETDLGCODE 0x0087
#define WM_NCMOUSEMOVE 0x00A0
#define WM_NCLBUTTONDOWN 0x00A1
#define WM_NCLBUTTONUP 0x00A2
#define WM_NCLBUTTONDBLCLK 0x00A3
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_CHAR 0x0102
#define WM_DEADCHAR 0x0103
#define WM_SYSKEYDOWN 0x0104
#define WM_SYSKEYUP 0x0105
#define WM_SYSCHAR 0x0106
#define WM_SYSDEADCHAR 0x0107
#define WM_INITDIALOG 0x0110
#define WM_COMMAND 0x0111
#define WM_SYSCOMMAND 0x0112
#define WM_TIMER 0x0113
#define WM_HSCROLL 0x0114
#define WM_VSCROLL 0x0115
#define WM_INITMENU 0x0116
#define WM_INITMENUPOPUP 0x0117
#define WM_MENUSELECT 0x011F
#define WM_MENUCHAR 0x0120
#define WM_ENTERIDLE 0x0121
#define WM_MOUSEMOVE 0x0200
#define WM_LBUTTONDOWN 0x0201
#define WM_LBUTTONUP 0x0202
#define WM_LBUTTONDBLCLK 0x0203
#define WM_RBUTTONDOWN 0x0204
#define WM_RBUTTONUP 0x0205
#define WM_RBUTTONDBLCLK 0x0206
#define WM_MBUTTONDOWN 0x0207
#define WM_MBUTTONUP 0x0208
#define WM_MBUTTONDBLCLK 0x0209
#define WM_MOUSEFIRST 0x0200
#define WM_MOUSELAST 0x0209
#define WM_PARENTNOTIFY 0x0210
#define WM_MDICREATE 0x0220
#define WM_MDIDESTROY 0x0221
#define WM_MDIACTIVATE 0x0222
#define WM_MDIRESTORE 0x0223
#define WM_MDINEXT 0x0224
#define WM_MDIMAXIMIZE 0x0225
#define WM_MDITILE 0x0226
#define WM_MDICASCADE 0x0227
#define WM_MDIICONARRANGE 0x0228
#define WM_MDIGETACTIVE 0x0229
#define WM_MDISETMENU 0x0230
#define WM_CUT 0x0300
#define WM_COPY 0x0301
#define WM_PASTE 0x0302
#define WM_CLEAR 0x0303
#define WM_UNDO 0x0304
#define WM_RENDERFORMAT 0x0305
#define WM_RENDERALLFORMATS 0x0306
#define WM_DESTROYCLIPBOARD 0x0307
#define WM_DRAWCLIPBOARD 0x0308
#define WM_PAINTCLIPBOARD 0x0309
#define WM_VSCROLLCLIPBOARD 0x030A
#define WM_SIZECLIPBOARD 0x030B
#define WM_ASKCBFORMATNAME 0x030C
#define WM_CHANGECBCHAIN 0x030D
#define WM_HSCROLLCLIPBOARD 0x030E
#define WM_QUERYNEWPALETTE 0x030F
#define WM_DDE_FIRST 0x03E0
#define WM_DDE_INITIATE (WM_DDE_FIRST)
#define WM_DDE_TERMINATE (WM_DDE_FIRST + 1)
#define WM_DDE_ADVISE (WM_DDE_FIRST + 2)
#define WM_DDE_UNADVISE (WM_DDE_FIRST + 3)
#define WM_DDE_ACK (WM_DDE_FIRST + 4)
#define WM_DDE_DATA (WM_DDE_FIRST + 5)
#define WM_DDE_REQUEST (WM_DDE_FIRST + 6)
#define WM_DDE_POKE (WM_DDE_FIRST + 7)
#define WM_DDE_EXECUTE (WM_DDE_FIRST + 8)
#define WM_DDE_LAST (WM_DDE_FIRST + 8)
#define WM_USER 0x0400

/* ---- kernel: modules, memory, files, profile -------------------------- */

FARPROC GetProcAddress(HMODULE module, LPCSTR name);
HMODULE GetModuleHandleA(LPCSTR name);
#define GetModuleHandle GetModuleHandleA
DWORD GetModuleFileNameA(HMODULE module, LPSTR out, DWORD size);
#define GetModuleFileName GetModuleFileNameA

/* Port extension (win32_stubs.c): virtual DOS drive C:\ rooted at the
 * executable's directory. */
const char *WBDosRootDir(void);
DWORD WBDosPathFromPosix(const char *posix, char *out, DWORD size);

DWORD GetTempPathA(DWORD size, LPSTR out);
UINT GetTempFileNameA(LPCSTR dir, LPCSTR prefix, UINT unique, LPSTR out);

HGLOBAL GlobalAlloc(UINT flags, SIZE_T bytes);
HGLOBAL GlobalReAlloc(HGLOBAL mem, SIZE_T bytes, UINT flags);
LPVOID GlobalLock(HGLOBAL mem);
BOOL GlobalUnlock(HGLOBAL mem);
HGLOBAL GlobalFree(HGLOBAL mem);
SIZE_T GlobalSize(HGLOBAL mem);
HGLOBAL GlobalHandle(LPCVOID pointer);
UINT GlobalFlags(HGLOBAL mem);
#define GMEM_FIXED 0x0000
#define GMEM_MOVEABLE 0x0002
#define GMEM_ZEROINIT 0x0040
#define GMEM_DDESHARE 0x2000
#define GHND (GMEM_MOVEABLE | GMEM_ZEROINIT)
#define GPTR (GMEM_FIXED | GMEM_ZEROINIT)

#define HFILE_ERROR ((HFILE)-1)
#define OF_READ 0x0000
#define OF_WRITE 0x0001
#define OF_READWRITE 0x0002
#define OF_CREATE 0x1000
#define OF_EXIST 0x4000
#define OF_REOPEN 0x8000
#define OF_DELETE 0x0200
#define OF_PARSE 0x0100
#define OF_PROMPT 0x2000
#define OF_CANCEL 0x0800
typedef struct tagOFSTRUCT {
    BYTE cBytes;
    BYTE fFixedDisk;
    WORD nErrCode;
    WORD Reserved1;
    WORD Reserved2;
    CHAR szPathName[128];
} OFSTRUCT, *LPOFSTRUCT;
HFILE OpenFile(LPCSTR name, OFSTRUCT *ofs, UINT style);
HFILE _lopen(LPCSTR name, int mode);
HFILE _lcreat(LPCSTR name, int attribute);
HFILE _lclose(HFILE file);
UINT _lread(HFILE file, LPVOID buffer, UINT bytes);
UINT _lwrite(HFILE file, LPCVOID buffer, UINT bytes);
LONG _llseek(HFILE file, LONG offset, int origin);

UINT GetProfileIntA(LPCSTR section, LPCSTR key, INT fallback);
DWORD GetProfileStringA(LPCSTR section, LPCSTR key, LPCSTR fallback,
                        LPSTR out, DWORD size);
BOOL WriteProfileStringA(LPCSTR section, LPCSTR key, LPCSTR value);
#define GetProfileInt GetProfileIntA
#define GetProfileString GetProfileStringA
#define WriteProfileString WriteProfileStringA

DWORD GetLastError(void);
void SetLastError(DWORD code);
DWORD GetTickCount(void);
DWORD GetCurrentTime(void);

#define INVALID_HANDLE_VALUE ((HANDLE)(LONG_PTR)-1)
HMODULE GetModuleHandleW(const wchar_t *name);

int lstrlenA(LPCSTR text);
LPSTR lstrcpyA(LPSTR out, LPCSTR in);
LPSTR lstrcatA(LPSTR out, LPCSTR in);
int lstrcmpA(LPCSTR a, LPCSTR b);
int lstrcmpiA(LPCSTR a, LPCSTR b);
#define lstrlen lstrlenA
#define lstrcpy lstrcpyA
#define lstrcat lstrcatA
#define lstrcmp lstrcmpA
#define lstrcmpi lstrcmpiA

/* ---- additional handles ----------------------------------------------- */

typedef HANDLE HMETAFILE, HENHMETAFILE, HDROP, HKEY, HCOLORSPACE;

/* ---- more window messages --------------------------------------------- */

#define WM_KEYFIRST 0x0100
#define WM_KEYLAST 0x0108
#define WM_CTLCOLOR 0x0019
#define WM_CTLCOLORMSGBOX 0x0132
#define WM_CTLCOLOREDIT 0x0133
#define WM_CTLCOLORLISTBOX 0x0134
#define WM_CTLCOLORBTN 0x0135
#define WM_CTLCOLORDLG 0x0136
#define WM_CTLCOLORSCROLLBAR 0x0137
#define WM_CTLCOLORSTATIC 0x0138
#define WM_WINDOWPOSCHANGING 0x0046
#define WM_WINDOWPOSCHANGED 0x0047
#define WM_NCRBUTTONDOWN 0x00A4
#define WM_NCRBUTTONUP 0x00A5
#define WM_NCRBUTTONDBLCLK 0x00A6
#define WM_NCMBUTTONDOWN 0x00A7
#define WM_NCMBUTTONUP 0x00A8
#define WM_NCMBUTTONDBLCLK 0x00A9
#define WM_APP 0x8000

/* ---- message-filter code & standard cursor ids ------------------------ */

#define MSGF_MESSAGEBOX 1
#define IDC_ARROW MAKEINTRESOURCE(32512)
#define IDC_IBEAM MAKEINTRESOURCE(32513)
#define IDC_WAIT MAKEINTRESOURCE(32514)
#define IDC_CROSS MAKEINTRESOURCE(32515)
#define IDC_UPARROW MAKEINTRESOURCE(32516)
#define IDC_SIZE MAKEINTRESOURCE(32640)
#define IDC_SIZENWSE MAKEINTRESOURCE(32642)
#define IDC_SIZENESW MAKEINTRESOURCE(32643)
#define IDC_SIZEWE MAKEINTRESOURCE(32644)
#define IDC_SIZENS MAKEINTRESOURCE(32645)
#define IDI_APPLICATION MAKEINTRESOURCE(32512)

/* ---- DIB color usage & CreateDIBitmap flags --------------------------- */

#define DIB_RGB_COLORS 0
#define DIB_PAL_COLORS 1
#define CBM_INIT 0x04

/* ---- virtual key codes ------------------------------------------------- */

#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#define VK_CANCEL 0x03
#define VK_MBUTTON 0x04
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_CLEAR 0x0C
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_PAUSE 0x13
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_SELECT 0x29
#define VK_PRINT 0x2A
#define VK_EXECUTE 0x2B
#define VK_SNAPSHOT 0x2C
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_HELP 0x2F
#define VK_NUMPAD0 0x60
#define VK_NUMPAD1 0x61
#define VK_NUMPAD2 0x62
#define VK_NUMPAD3 0x63
#define VK_NUMPAD4 0x64
#define VK_NUMPAD5 0x65
#define VK_NUMPAD6 0x66
#define VK_NUMPAD7 0x67
#define VK_NUMPAD8 0x68
#define VK_NUMPAD9 0x69
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SEPARATOR 0x6C
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_F13 0x7C
#define VK_F14 0x7D
#define VK_F15 0x7E
#define VK_F16 0x7F
#define VK_NUMLOCK 0x90
#define VK_SCROLL 0x91

/* ---- mouse key state flags (MK_) -------------------------------------- */

#define MK_LBUTTON 0x0001
#define MK_RBUTTON 0x0002
#define MK_SHIFT 0x0004
#define MK_CONTROL 0x0008
#define MK_MBUTTON 0x0010

/* ---- MessageBox flags & return ids ------------------------------------ */

#define MB_OK 0x00000000
#define MB_OKCANCEL 0x00000001
#define MB_ABORTRETRYIGNORE 0x00000002
#define MB_YESNOCANCEL 0x00000003
#define MB_YESNO 0x00000004
#define MB_RETRYCANCEL 0x00000005
#define MB_ICONHAND 0x00000010
#define MB_ICONQUESTION 0x00000020
#define MB_ICONEXCLAMATION 0x00000030
#define MB_ICONASTERISK 0x00000040
#define MB_ICONINFORMATION MB_ICONASTERISK
#define MB_ICONSTOP MB_ICONHAND
#define MB_DEFBUTTON1 0x00000000
#define MB_DEFBUTTON2 0x00000100
#define MB_DEFBUTTON3 0x00000200
#define MB_APPLMODAL 0x00000000
#define MB_SYSTEMMODAL 0x00001000
#define MB_TASKMODAL 0x00002000
#define MB_TYPEMASK 0x0000000F
#define MB_ICONMASK 0x000000F0
#define MB_DEFMASK 0x00000F00
#define MB_MODEMASK 0x00003000
#define MB_MISCMASK 0x0000C000

#define IDOK 1
#define IDCANCEL 2
#define IDABORT 3
#define IDRETRY 4
#define IDIGNORE 5
#define IDYES 6
#define IDNO 7

/* ---- menu flags (MF_) -------------------------------------------------- */

#define MF_INSERT 0x00000000
#define MF_CHANGE 0x00000080
#define MF_APPEND 0x00000100
#define MF_DELETE 0x00000200
#define MF_REMOVE 0x00001000
#define MF_BYCOMMAND 0x00000000
#define MF_BYPOSITION 0x00000400
#define MF_SEPARATOR 0x00000800
#define MF_ENABLED 0x00000000
#define MF_GRAYED 0x00000001
#define MF_DISABLED 0x00000002
#define MF_UNCHECKED 0x00000000
#define MF_CHECKED 0x00000008
#define MF_USECHECKBITMAPS 0x00000200
#define MF_STRING 0x00000000
#define MF_BITMAP 0x00000004
#define MF_OWNERDRAW 0x00000100
#define MF_POPUP 0x00000010
#define MF_MENUBARBREAK 0x00000020
#define MF_MENUBREAK 0x00000040
#define MF_HILITE 0x00000080
#define MF_UNHILITE 0x00000000
#define MF_SYSMENU 0x00002000
#define MF_HELP 0x00004000
#define MF_MOUSESELECT 0x00008000

/* ---- window styles (WS_) ---------------------------------------------- */

#define WS_OVERLAPPED 0x00000000L
#define WS_POPUP 0x80000000L
#define WS_CHILD 0x40000000L
#define WS_MINIMIZE 0x20000000L
#define WS_VISIBLE 0x10000000L
#define WS_DISABLED 0x08000000L
#define WS_CLIPSIBLINGS 0x04000000L
#define WS_CLIPCHILDREN 0x02000000L
#define WS_MAXIMIZE 0x01000000L
#define WS_CAPTION 0x00C00000L
#define WS_BORDER 0x00800000L
#define WS_DLGFRAME 0x00400000L
#define WS_VSCROLL 0x00200000L
#define WS_HSCROLL 0x00100000L
#define WS_SYSMENU 0x00080000L
#define WS_THICKFRAME 0x00040000L
#define WS_SIZEBOX WS_THICKFRAME
#define WS_GROUP 0x00020000L
#define WS_TABSTOP 0x00010000L
#define WS_MINIMIZEBOX 0x00020000L
#define WS_MAXIMIZEBOX 0x00010000L
#define WS_CHILDWINDOW WS_CHILD
#define WS_OVERLAPPEDWINDOW \
    (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | \
     WS_MINIMIZEBOX | WS_MAXIMIZEBOX)
#define WS_TILEDWINDOW WS_OVERLAPPEDWINDOW
#define WS_POPUPWINDOW (WS_POPUP | WS_BORDER | WS_SYSMENU)

/* ---- extended window styles ------------------------------------------- */

#define WS_EX_DLGMODALFRAME 0x00000001L
#define WS_EX_TOPMOST 0x00000008L
#define WS_EX_CLIENTEDGE 0x00000200L

/* ---- class styles (CS_) ------------------------------------------------ */

#define CS_VREDRAW 0x0001
#define CS_HREDRAW 0x0002
#define CS_KEYCVTWINDOW 0x0004
#define CS_DBLCLKS 0x0008
#define CS_OWNDC 0x0020
#define CS_CLASSDC 0x0040
#define CS_PARENTDC 0x0080
#define CS_NOCLOSE 0x0200
#define CS_SAVEBITS 0x0800
#define CS_BYTEALIGNCLIENT 0x1000
#define CS_BYTEALIGNWINDOW 0x2000
#define CS_GLOBALCLASS 0x4000

/* ---- ShowWindow commands (SW_) & legacy names ------------------------- */

#define SW_HIDE 0
#define SW_SHOWNORMAL 1
#define SW_NORMAL 1
#define SW_SHOWMINIMIZED 2
#define SW_SHOWMAXIMIZED 3
#define SW_MAXIMIZE 3
#define SW_SHOWNOACTIVATE 4
#define SW_SHOW 5
#define SW_MINIMIZE 6
#define SW_SHOWMINNOACTIVE 7
#define SW_SHOWNA 8
#define SW_RESTORE 9
#define SW_SHOWDEFAULT 10
#define HIDE_WINDOW 0
#define SHOW_OPENWINDOW 1
#define SHOW_ICONWINDOW 2
#define SHOW_FULLSCREEN 3
#define SHOW_OPENNOACTIVATE 4

/* ---- WM_SIZE size types ----------------------------------------------- */

#define SIZE_RESTORED 0
#define SIZE_MINIMIZED 1
#define SIZE_MAXIMIZED 2
#define SIZENORMAL 0
#define SIZEICONIC 1
#define SIZEFULLSCREEN 2
#define SIZEZOOMSHOW 3
#define SIZEZOOMHIDE 4

/* ---- SetWindowPos flags (SWP_) ---------------------------------------- */

#define SWP_NOSIZE 0x0001
#define SWP_NOMOVE 0x0002
#define SWP_NOZORDER 0x0004
#define SWP_NOREDRAW 0x0008
#define SWP_NOACTIVATE 0x0010
#define SWP_FRAMECHANGED 0x0020
#define SWP_SHOWWINDOW 0x0040
#define SWP_HIDEWINDOW 0x0080
#define SWP_NOCOPYBITS 0x0100

/* ---- system commands (SC_) -------------------------------------------- */

#define SC_SIZE 0xF000
#define SC_MOVE 0xF010
#define SC_MINIMIZE 0xF020
#define SC_MAXIMIZE 0xF030
#define SC_ZOOM SC_MAXIMIZE
#define SC_NEXTWINDOW 0xF040
#define SC_PREVWINDOW 0xF050
#define SC_CLOSE 0xF060
#define SC_VSCROLL 0xF070
#define SC_HSCROLL 0xF080
#define SC_MOUSEMENU 0xF090
#define SC_KEYMENU 0xF100
#define SC_ARRANGE 0xF110
#define SC_RESTORE 0xF120
#define SC_TASKLIST 0xF130

/* ---- scrollbar commands & types (SB_) --------------------------------- */

#define SB_LINEUP 0
#define SB_LINELEFT 0
#define SB_LINEDOWN 1
#define SB_LINERIGHT 1
#define SB_PAGEUP 2
#define SB_PAGELEFT 2
#define SB_PAGEDOWN 3
#define SB_PAGERIGHT 3
#define SB_THUMBPOSITION 4
#define SB_THUMBTRACK 5
#define SB_TOP 6
#define SB_LEFT 6
#define SB_BOTTOM 7
#define SB_RIGHT 7
#define SB_ENDSCROLL 8
#define SB_HORZ 0
#define SB_VERT 1
#define SB_CTL 2
#define SB_BOTH 3

/* ---- scrollbar styles (SBS_) ------------------------------------------ */

#define SBS_HORZ 0x0000
#define SBS_VERT 0x0001
#define SBS_TOPALIGN 0x0002
#define SBS_LEFTALIGN 0x0002
#define SBS_BOTTOMALIGN 0x0004
#define SBS_RIGHTALIGN 0x0004
#define SBS_SIZEBOXTOPLEFTALIGN 0x0002
#define SBS_SIZEBOXBOTTOMRIGHTALIGN 0x0004
#define SBS_SIZEBOX 0x0008
#define SBS_GROUP 0x0010

/* ---- PeekMessage flags (PM_) ------------------------------------------ */

#define PM_NOREMOVE 0x0000
#define PM_REMOVE 0x0001
#define PM_NOYIELD 0x0002

/* ---- hook codes (WH_) & message-filter codes (MSGF_) ------------------ */

#define WH_MSGFILTER (-1)
#define WH_JOURNALRECORD 0
#define WH_JOURNALPLAYBACK 1
#define WH_KEYBOARD 2
#define WH_GETMESSAGE 3
#define WH_CALLWNDPROC 4
#define WH_CBT 5
#define WH_SYSMSGFILTER 6
#define MSGF_DIALOGBOX 0
#define MSGF_MENU 2
#define MSGF_MOVE 3
#define MSGF_SIZE 4
#define MSGF_SCROLLBAR 5
#define MSGF_NEXTWINDOW 6

/* ---- GetWindow / GetWindowLong (GW_/GWL_) ----------------------------- */

#define GW_HWNDFIRST 0
#define GW_HWNDLAST 1
#define GW_HWNDNEXT 2
#define GW_HWNDPREV 3
#define GW_OWNER 4
#define GW_CHILD 5
#define GWL_WNDPROC (-4)
#define GWL_HINSTANCE (-6)
#define GWL_HWNDPARENT (-8)
#define GWL_ID (-12)
#define GWL_STYLE (-16)
#define GWL_EXSTYLE (-20)
#define GWL_USERDATA (-21)
#define GWLP_WNDPROC (-4)
#define GWLP_HINSTANCE (-6)
#define GWLP_HWNDPARENT (-8)
#define GWLP_ID (-12)
#define GWLP_USERDATA (-21)

/* ---- MouseActivate return (MA_) --------------------------------------- */

#define MA_ACTIVATE 1
#define MA_ACTIVATEANDEAT 2
#define MA_NOACTIVATE 3
#define MA_NOACTIVATEANDEAT 4

/* ---- GetDlgCode flags (DLGC_) ----------------------------------------- */

#define DLGC_WANTARROWS 0x0001
#define DLGC_WANTTAB 0x0002
#define DLGC_WANTALLKEYS 0x0004
#define DLGC_WANTMESSAGE 0x0004
#define DLGC_HASSETSEL 0x0008
#define DLGC_DEFPUSHBUTTON 0x0010
#define DLGC_UNDEFPUSHBUTTON 0x0020
#define DLGC_RADIOBUTTON 0x0040
#define DLGC_WANTCHARS 0x0080
#define DLGC_STATIC 0x0100
#define DLGC_BUTTON 0x2000

/* ---- edit-control messages/notifications (EM_/EN_) -------------------- */

#define EM_GETSEL 0x00B0
#define EM_SETSEL 0x00B1
#define EM_GETRECT 0x00B2
#define EM_SETRECT 0x00B3
#define EM_SETRECTNP 0x00B4
#define EM_LINEFROMCHAR 0x00C9
#define EM_GETLINECOUNT 0x00BA
#define EM_LINEINDEX 0x00BB
#define EM_SETHANDLE 0x00BC
#define EM_GETHANDLE 0x00BD
#define EM_REPLACESEL 0x00C2
#define EM_GETLINE 0x00C4
#define EM_LIMITTEXT 0x00C5
#define EN_SETFOCUS 0x0100
#define EN_KILLFOCUS 0x0200
#define EN_CHANGE 0x0300
#define EN_UPDATE 0x0400
#define EN_ERRSPACE 0x0500

/* ---- listbox error ----------------------------------------------------- */

#define LB_ERR (-1)
#define LB_ERRSPACE (-2)
#define CB_ERR (-1)

/* ---- clipboard formats (CF_) ------------------------------------------ */

#define CF_TEXT 1
#define CF_BITMAP 2
#define CF_METAFILEPICT 3
#define CF_SYLK 4
#define CF_DIF 5
#define CF_TIFF 6
#define CF_OEMTEXT 7
#define CF_DIB 8
#define CF_PALETTE 9
#define CF_UNICODETEXT 13
#define CF_OWNERDISPLAY 0x0080

/* ---- system colors (COLOR_) ------------------------------------------- */

#define COLOR_SCROLLBAR 0
#define COLOR_BACKGROUND 1
#define COLOR_ACTIVECAPTION 2
#define COLOR_INACTIVECAPTION 3
#define COLOR_MENU 4
#define COLOR_WINDOW 5
#define COLOR_WINDOWFRAME 6
#define COLOR_MENUTEXT 7
#define COLOR_WINDOWTEXT 8
#define COLOR_CAPTIONTEXT 9
#define COLOR_ACTIVEBORDER 10
#define COLOR_INACTIVEBORDER 11
#define COLOR_APPWORKSPACE 12
#define COLOR_HIGHLIGHT 13
#define COLOR_HIGHLIGHTTEXT 14
#define COLOR_BTNFACE 15
#define COLOR_BTNSHADOW 16
#define COLOR_GRAYTEXT 17
#define COLOR_BTNTEXT 18
#define COLOR_INACTIVECAPTIONTEXT 19
#define COLOR_BTNHIGHLIGHT 20

/* ---- system metrics (SM_) --------------------------------------------- */

#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define SM_CXVSCROLL 2
#define SM_CYHSCROLL 3
#define SM_CYCAPTION 4
#define SM_CXBORDER 5
#define SM_CYBORDER 6
#define SM_CXDLGFRAME 7
#define SM_CYDLGFRAME 8
#define SM_CYVTHUMB 9
#define SM_CXHTHUMB 10
#define SM_CXICON 11
#define SM_CYICON 12
#define SM_CXCURSOR 13
#define SM_CYCURSOR 14
#define SM_CYMENU 15
#define SM_CXFULLSCREEN 16
#define SM_CYFULLSCREEN 17
#define SM_CYKANJIWINDOW 18
#define SM_MOUSEPRESENT 19
#define SM_CYVSCROLL 20
#define SM_CXHSCROLL 21
#define SM_DEBUG 22
#define SM_SWAPBUTTON 23
#define SM_CXSIZE 30
#define SM_CYSIZE 31
#define SM_CXFRAME 32
#define SM_CYFRAME 33
#define SM_CXSMICON 49
#define SM_CYSMICON 50

/* ---- mapping modes (MM_) ---------------------------------------------- */

#define MM_TEXT 1
#define MM_LOMETRIC 2
#define MM_HIMETRIC 3
#define MM_LOENGLISH 4
#define MM_HIENGLISH 5
#define MM_TWIPS 6
#define MM_ISOTROPIC 7
#define MM_ANISOTROPIC 8

/* ---- raster operation codes (ROP) ------------------------------------- */

#define SRCCOPY 0x00CC0020L
#define SRCPAINT 0x00EE0086L
#define SRCAND 0x008800C6L
#define SRCINVERT 0x00660046L
#define SRCERASE 0x00440328L
#define NOTSRCCOPY 0x00330008L
#define NOTSRCERASE 0x001100A6L
#define MERGECOPY 0x00C000CAL
#define MERGEPAINT 0x00BB0226L
#define PATCOPY 0x00F00021L
#define PATPAINT 0x00FB0A09L
#define PATINVERT 0x005A0049L
#define DSTINVERT 0x00550009L
#define BLACKNESS 0x00000042L
#define WHITENESS 0x00FF0062L

/* ---- StretchBlt / SetStretchBltMode modes ----------------------------- */

#define BLACKONWHITE 1
#define WHITEONBLACK 2
#define COLORONCOLOR 3
#define HALFTONE 4
#define STRETCH_ANDSCANS 1
#define STRETCH_ORSCANS 2
#define STRETCH_DELETESCANS 3
#define ASPECT_FILTERING 0x0001

/* ---- background modes -------------------------------------------------- */

#define TRANSPARENT 1
#define OPAQUE 2

/* ---- ExtTextOut options ----------------------------------------------- */

#define ETO_OPAQUE 0x0002
#define ETO_CLIPPED 0x0004

/* ---- region result / combine modes ------------------------------------ */

#define ERROR 0
#define NULLREGION 1
#define SIMPLEREGION 2
#define COMPLEXREGION 3
#define RGN_AND 1
#define RGN_OR 2
#define RGN_XOR 3
#define RGN_DIFF 4
#define RGN_COPY 5

/* ---- pen styles / ROP2 ------------------------------------------------- */

#define PS_SOLID 0
#define PS_DASH 1
#define PS_DOT 2
#define PS_DASHDOT 3
#define PS_DASHDOTDOT 4
#define PS_NULL 5
#define PS_INSIDEFRAME 6
#define R2_BLACK 1
#define R2_NOTMERGEPEN 2
#define R2_MASKNOTPEN 3
#define R2_NOTCOPYPEN 4
#define R2_MASKPENNOT 5
#define R2_NOT 6
#define R2_XORPEN 7
#define R2_NOTMASKPEN 8
#define R2_MASKPEN 9
#define R2_NOTXORPEN 10
#define R2_NOP 11
#define R2_MERGENOTPEN 12
#define R2_COPYPEN 13
#define R2_MERGEPENNOT 14
#define R2_MERGEPEN 15
#define R2_WHITE 16

/* ---- stock objects ----------------------------------------------------- */

#define WHITE_BRUSH 0
#define LTGRAY_BRUSH 1
#define GRAY_BRUSH 2
#define DKGRAY_BRUSH 3
#define BLACK_BRUSH 4
#define NULL_BRUSH 5
#define HOLLOW_BRUSH NULL_BRUSH
#define WHITE_PEN 6
#define BLACK_PEN 7
#define NULL_PEN 8
#define OEM_FIXED_FONT 10
#define ANSI_FIXED_FONT 11
#define ANSI_VAR_FONT 12
#define SYSTEM_FONT 13
#define DEVICE_DEFAULT_FONT 14
#define DEFAULT_PALETTE 15
#define SYSTEM_FIXED_FONT 16

/* ---- font families / pitch / charset ---------------------------------- */

#define FF_DONTCARE 0x00
#define FF_ROMAN 0x10
#define FF_SWISS 0x20
#define FF_MODERN 0x30
#define FF_SCRIPT 0x40
#define FF_DECORATIVE 0x50
#define DEFAULT_PITCH 0
#define FIXED_PITCH 1
#define VARIABLE_PITCH 2
#define ANSI_CHARSET 0
#define DEFAULT_CHARSET 1
#define SYMBOL_CHARSET 2
#define SHIFTJIS_CHARSET 128
#define OEM_CHARSET 255

/* ---- GetDeviceCaps indices -------------------------------------------- */

#define DRIVERVERSION 0
#define TECHNOLOGY 2
#define HORZSIZE 4
#define VERTSIZE 6
#define HORZRES 8
#define VERTRES 10
#define BITSPIXEL 12
#define PLANES 14
#define NUMBRUSHES 16
#define NUMPENS 18
#define NUMMARKERS 20
#define NUMFONTS 22
#define NUMCOLORS 24
#define PDEVICESIZE 26
#define CURVECAPS 28
#define LINECAPS 30
#define POLYGONALCAPS 32
#define TEXTCAPS 34
#define CLIPCAPS 36
#define RASTERCAPS 38
#define ASPECTX 40
#define ASPECTY 42
#define ASPECTXY 44
#define LOGPIXELSX 88
#define LOGPIXELSY 90
#define SIZEPALETTE 104
#define NUMRESERVED 106
#define COLORRES 108

/* TEXTCAPS bit flags */
#define TC_OP_CHARACTER 0x0001
#define TC_OP_STROKE 0x0002
#define TC_CP_STROKE 0x0004
#define TC_CR_90 0x0008
#define TC_CR_ANY 0x0010
#define TC_SF_X_YINDEP 0x0020
#define TC_SA_DOUBLE 0x0040
#define TC_SA_INTEGER 0x0080
#define TC_SA_CONTIN 0x0100
#define TC_EA_DOUBLE 0x0200
#define TC_IA_ABLE 0x0400
#define TC_UA_ABLE 0x0800
#define TC_SO_ABLE 0x1000
#define TC_RA_ABLE 0x2000
#define TC_VA_ABLE 0x4000

/* EnumFonts font types */
#define RASTER_FONTTYPE 0x0001
#define DEVICE_FONTTYPE 0x0002
#define TRUETYPE_FONTTYPE 0x0004

/* RASTERCAPS bit flags */
#define RC_BITBLT 1
#define RC_BANDING 2
#define RC_SCALING 4
#define RC_BITMAP64 8
#define RC_DI_BITMAP 0x0080
#define RC_PALETTE 0x0100
#define RC_DIBTODEV 0x0200
#define RC_STRETCHBLT 0x0800
#define RC_STRETCHDIB 0x2000

/* ---- metafile record function codes ----------------------------------- */

#define META_SETBKCOLOR 0x0201
#define META_SETTEXTCOLOR 0x0209
#define META_SETWINDOWORG 0x020B
#define META_SETWINDOWEXT 0x020C
#define META_STRETCHDIB 0x0F43

/* ---- printer Escape codes --------------------------------------------- */

#define NEWFRAME 1
#define ABORTDOC 2
#define NEXTBAND 3
#define SETCOLORTABLE 4
#define GETCOLORTABLE 5
#define FLUSHOUTPUT 6
#define DRAFTMODE 7
#define QUERYESCSUPPORT 8
#define SETABORTPROC 9
#define STARTDOC 10
#define ENDDOC 11
#define GETPHYSPAGESIZE 12
#define GETPRINTINGOFFSET 13
#define GETSCALINGFACTOR 14
#define MFCOMMENT 15
#define GETPENWIDTH 16
#define SETCOPYCOUNT 17
#define SELECTPAPERSOURCE 18
#define DEVICEDATA 19
#define PASSTHROUGH 19
#define GETTECHNOLOGY 20
#define SETLINECAP 21
#define SETLINEJOIN 22
#define SETMITERLIMIT 23
#define BANDINFO 24
#define DRAWPATTERNRECT 25
#define GETVECTORPENSIZE 26
#define GETVECTORBRUSHSIZE 27
#define ENABLEDUPLEX 28
#define GETSETPAPERBINS 29
#define GETSETPRINTORIENT 30
#define ENUMPAPERBINS 31
#define SETDIBSCALING 32
#define GETEXTENDEDTEXTMETRICS 256

/* ---- print-manager spooler error codes (SP_) -------------------------- */

#define SP_NOTREPORTED 0x4000
#define SP_ERROR (-1)
#define SP_APPABORT (-2)
#define SP_USERABORT (-3)
#define SP_OUTOFDISK (-4)
#define SP_OUTOFMEMORY (-5)

/* ---- DrawIcon / LoadImage flags --------------------------------------- */

#define DI_MASK 0x0001
#define DI_IMAGE 0x0002
#define DI_NORMAL 0x0003
#define DI_COMPAT 0x0004
#define DI_DEFAULTSIZE 0x0008
#define IMAGE_BITMAP 0
#define IMAGE_ICON 1
#define IMAGE_CURSOR 2
#define LR_DEFAULTCOLOR 0x0000
#define LR_MONOCHROME 0x0001
#define LR_LOADFROMFILE 0x0010
#define LR_LOADMAP3DCOLORS 0x1000
#define LR_CREATEDIBSECTION 0x2000
#define LR_DEFAULTSIZE 0x0040
#define LR_SHARED 0x8000

/* ---- DrawEdge (EDGE_/BF_) --------------------------------------------- */

#define BDR_RAISEDOUTER 0x0001
#define BDR_SUNKENOUTER 0x0002
#define BDR_RAISEDINNER 0x0004
#define BDR_SUNKENINNER 0x0008
#define EDGE_RAISED (BDR_RAISEDOUTER | BDR_RAISEDINNER)
#define EDGE_SUNKEN (BDR_SUNKENOUTER | BDR_SUNKENINNER)
#define EDGE_ETCHED (BDR_SUNKENOUTER | BDR_RAISEDINNER)
#define EDGE_BUMP (BDR_RAISEDOUTER | BDR_SUNKENINNER)
#define BF_LEFT 0x0001
#define BF_TOP 0x0002
#define BF_RIGHT 0x0004
#define BF_BOTTOM 0x0008
#define BF_RECT (BF_LEFT | BF_TOP | BF_RIGHT | BF_BOTTOM)

/* ---- hit-test codes (HT) ---------------------------------------------- */

#define HTERROR (-2)
#define HTTRANSPARENT (-1)
#define HTNOWHERE 0
#define HTCLIENT 1
#define HTCAPTION 2
#define HTSYSMENU 3
#define HTGROWBOX 4
#define HTSIZE HTGROWBOX
#define HTMENU 5
#define HTHSCROLL 6
#define HTVSCROLL 7
#define HTREDUCE 8
#define HTMINBUTTON 8
#define HTZOOM 9
#define HTMAXBUTTON 9
#define HTLEFT 10
#define HTRIGHT 11
#define HTTOP 12
#define HTTOPLEFT 13
#define HTTOPRIGHT 14
#define HTBOTTOM 15
#define HTBOTTOMLEFT 16
#define HTBOTTOMRIGHT 17
#define HTSIZEFIRST HTLEFT
#define HTSIZELAST HTBOTTOMRIGHT

/* ---- extra GMEM flags -------------------------------------------------- */

#define GMEM_NOCOMPACT 0x0010
#define GMEM_NODISCARD 0x0020
#define GMEM_MODIFY 0x0080
#define GMEM_DISCARDABLE 0x0100
#define GMEM_NOT_BANKED 0x1000
#define GMEM_LOWER GMEM_NOT_BANKED
#define GMEM_SHARE 0x2000
#define GMEM_NOTIFY 0x4000
#define GMEM_LOCKCOUNT 0x00FF
#define GMEM_DISCARDED 0x4000
#define GMEM_INVALID_HANDLE 0x8000

/* ---- CreateWindow default position ------------------------------------ */

#define CW_USEDEFAULT ((int)0x80000000)

/* ---- OEM bitmap resource ids (OBM_) ----------------------------------- */

#define OBM_CLOSE 32754
#define OBM_UPARROW 32753
#define OBM_DNARROW 32752
#define OBM_RGARROW 32751
#define OBM_LFARROW 32750
#define OBM_REDUCE 32749
#define OBM_ZOOM 32748
#define OBM_RESTORE 32747
#define OBM_REDUCED 32746
#define OBM_ZOOMD 32745
#define OBM_RESTORED 32744
#define OBM_UPARROWD 32743
#define OBM_DNARROWD 32742
#define OBM_RGARROWD 32741
#define OBM_LFARROWD 32740
#define OBM_MNARROW 32739
#define OBM_COMBO 32738
#define OBM_OLD_CLOSE 32767
#define OBM_SIZE 32766
#define OBM_OLD_UPARROW 32765
#define OBM_OLD_DNARROW 32764
#define OBM_OLD_RGARROW 32763
#define OBM_OLD_LFARROW 32762
#define OBM_BTSIZE 32761
#define OBM_CHECK 32760
#define OBM_CHECKBOXES 32759
#define OBM_BTNCORNERS 32758

/* ---- GDI structures ---------------------------------------------------- */

/* BITMAP and BITMAPCOREHEADER are also defined by the x64 compatibility
 * header (src/port/original/opus_x64_compat.h), which sets
 * WIN32_LEAN_AND_MEAN before including this header. Only define them here
 * for translation units that do not pull in that compat header. */
#ifndef NOGDI
typedef struct tagBITMAP {
    LONG bmType;
    LONG bmWidth;
    LONG bmHeight;
    LONG bmWidthBytes;
    WORD bmPlanes;
    WORD bmBitsPixel;
    LPVOID bmBits;
} BITMAP, *PBITMAP, *LPBITMAP;
#endif

typedef struct tagRGBQUAD {
    BYTE rgbBlue;
    BYTE rgbGreen;
    BYTE rgbRed;
    BYTE rgbReserved;
} RGBQUAD, *LPRGBQUAD;

typedef struct tagRGBTRIPLE {
    BYTE rgbtBlue;
    BYTE rgbtGreen;
    BYTE rgbtRed;
} RGBTRIPLE, *LPRGBTRIPLE;

#ifndef NOGDI
typedef struct tagBITMAPCOREHEADER {
    DWORD bcSize;
    WORD bcWidth;
    WORD bcHeight;
    WORD bcPlanes;
    WORD bcBitCount;
} BITMAPCOREHEADER, *PBITMAPCOREHEADER, *LPBITMAPCOREHEADER;
#endif

#ifndef NOGDI
typedef struct tagBITMAPCOREINFO {
    BITMAPCOREHEADER bmciHeader;
    RGBTRIPLE bmciColors[1];
} BITMAPCOREINFO, *PBITMAPCOREINFO, *LPBITMAPCOREINFO;
#endif

typedef struct tagBITMAPINFOHEADER {
    DWORD biSize;
    LONG biWidth;
    LONG biHeight;
    WORD biPlanes;
    WORD biBitCount;
    DWORD biCompression;
    DWORD biSizeImage;
    LONG biXPelsPerMeter;
    LONG biYPelsPerMeter;
    DWORD biClrUsed;
    DWORD biClrImportant;
} BITMAPINFOHEADER, *PBITMAPINFOHEADER, *LPBITMAPINFOHEADER;

typedef struct tagBITMAPINFO {
    BITMAPINFOHEADER bmiHeader;
    RGBQUAD bmiColors[1];
} BITMAPINFO, *PBITMAPINFO, *LPBITMAPINFO;

#define BI_RGB 0
#define BI_RLE8 1
#define BI_RLE4 2
#define BI_BITFIELDS 3

typedef struct __attribute__((packed)) tagBITMAPFILEHEADER {
    WORD bfType;
    DWORD bfSize;
    WORD bfReserved1;
    WORD bfReserved2;
    DWORD bfOffBits;
} BITMAPFILEHEADER, *LPBITMAPFILEHEADER;

typedef struct tagHANDLETABLE {
    HGDIOBJ objectHandle[1];
} HANDLETABLE, *PHANDLETABLE, *LPHANDLETABLE;

typedef struct tagMETARECORD {
    DWORD rdSize;
    WORD rdFunction;
    WORD rdParm[1];
} METARECORD, *PMETARECORD, *LPMETARECORD;

typedef struct tagMETAFILEPICT {
    LONG mm;
    LONG xExt;
    LONG yExt;
    HMETAFILE hMF;
} METAFILEPICT, *PMETAFILEPICT, *LPMETAFILEPICT;

typedef struct tagPALETTEENTRY {
    BYTE peRed;
    BYTE peGreen;
    BYTE peBlue;
    BYTE peFlags;
} PALETTEENTRY, *PPALETTEENTRY, *LPPALETTEENTRY;

typedef struct tagLOGPALETTE {
    WORD palVersion;
    WORD palNumEntries;
    PALETTEENTRY palPalEntry[1];
} LOGPALETTE, *PLOGPALETTE, *LPLOGPALETTE;

typedef struct tagLOGPEN {
    UINT lopnStyle;
    POINT lopnWidth;
    COLORREF lopnColor;
} LOGPEN, *PLOGPEN, *LPLOGPEN;

typedef struct tagLOGBRUSH {
    UINT lbStyle;
    COLORREF lbColor;
    LONG lbHatch;
} LOGBRUSH, *PLOGBRUSH, *LPLOGBRUSH;

#define LF_FACESIZE 32
typedef struct tagLOGFONT {
    LONG lfHeight;
    LONG lfWidth;
    LONG lfEscapement;
    LONG lfOrientation;
    LONG lfWeight;
    BYTE lfItalic;
    BYTE lfUnderline;
    BYTE lfStrikeOut;
    BYTE lfCharSet;
    BYTE lfOutPrecision;
    BYTE lfClipPrecision;
    BYTE lfQuality;
    BYTE lfPitchAndFamily;
    CHAR lfFaceName[LF_FACESIZE];
} LOGFONT, *PLOGFONT, *LPLOGFONT;

typedef struct tagTEXTMETRIC {
    LONG tmHeight;
    LONG tmAscent;
    LONG tmDescent;
    LONG tmInternalLeading;
    LONG tmExternalLeading;
    LONG tmAveCharWidth;
    LONG tmMaxCharWidth;
    LONG tmWeight;
    LONG tmOverhang;
    LONG tmDigitizedAspectX;
    LONG tmDigitizedAspectY;
    BYTE tmFirstChar;
    BYTE tmLastChar;
    BYTE tmDefaultChar;
    BYTE tmBreakChar;
    BYTE tmItalic;
    BYTE tmUnderlined;
    BYTE tmStruckOut;
    BYTE tmPitchAndFamily;
    BYTE tmCharSet;
} TEXTMETRIC, *PTEXTMETRIC, *LPTEXTMETRIC;

typedef struct tagPAINTSTRUCT {
    HDC hdc;
    BOOL fErase;
    RECT rcPaint;
    BOOL fRestore;
    BOOL fIncUpdate;
    BYTE rgbReserved[32];
} PAINTSTRUCT, *PPAINTSTRUCT, *LPPAINTSTRUCT;

typedef struct tagWNDCLASS {
    UINT style;
    WNDPROC lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    LPCSTR lpszMenuName;
    LPCSTR lpszClassName;
} WNDCLASS, *PWNDCLASS, *LPWNDCLASS;

typedef struct tagCREATESTRUCT {
    LPVOID lpCreateParams;
    HINSTANCE hInstance;
    HMENU hMenu;
    HWND hwndParent;
    int cy;
    int cx;
    int y;
    int x;
    LONG style;
    LPCSTR lpszName;
    LPCSTR lpszClass;
    DWORD dwExStyle;
} CREATESTRUCT, *PCREATESTRUCT, *LPCREATESTRUCT;

typedef struct tagWINDOWPOS {
    HWND hwnd;
    HWND hwndInsertAfter;
    int x;
    int y;
    int cx;
    int cy;
    UINT flags;
} WINDOWPOS, *PWINDOWPOS, *LPWINDOWPOS;

typedef struct tagDRAWITEMSTRUCT {
    UINT CtlType;
    UINT CtlID;
    UINT itemID;
    UINT itemAction;
    UINT itemState;
    HWND hwndItem;
    HDC hDC;
    RECT rcItem;
    ULONG_PTR itemData;
} DRAWITEMSTRUCT, *PDRAWITEMSTRUCT, *LPDRAWITEMSTRUCT;

typedef struct tagMEASUREITEMSTRUCT {
    UINT CtlType;
    UINT CtlID;
    UINT itemID;
    UINT itemWidth;
    UINT itemHeight;
    ULONG_PTR itemData;
} MEASUREITEMSTRUCT, *PMEASUREITEMSTRUCT, *LPMEASUREITEMSTRUCT;

typedef struct _MEMORYSTATUS {
    DWORD dwLength;
    DWORD dwMemoryLoad;
    SIZE_T dwTotalPhys;
    SIZE_T dwAvailPhys;
    SIZE_T dwTotalPageFile;
    SIZE_T dwAvailPageFile;
    SIZE_T dwTotalVirtual;
    SIZE_T dwAvailVirtual;
} MEMORYSTATUS, *LPMEMORYSTATUS;

typedef struct _MEMORYSTATUSEX {
    DWORD dwLength;
    DWORD dwMemoryLoad;
    ULONGLONG ullTotalPhys;
    ULONGLONG ullAvailPhys;
    ULONGLONG ullTotalPageFile;
    ULONGLONG ullAvailPageFile;
    ULONGLONG ullTotalVirtual;
    ULONGLONG ullAvailVirtual;
    ULONGLONG ullAvailExtendedVirtual;
} MEMORYSTATUSEX, *LPMEMORYSTATUSEX;

/* ---- misc kernel/user prototypes -------------------------------------- */

void Beep(void);
BOOL MessageBeep(UINT type);

/* ---- system error codes (winerror.h subset) --------------------------- */

#define ERROR_SUCCESS 0L
#define ERROR_INVALID_FUNCTION 1L
#define ERROR_FILE_NOT_FOUND 2L
#define ERROR_PATH_NOT_FOUND 3L
#define ERROR_TOO_MANY_OPEN_FILES 4L
#define ERROR_ACCESS_DENIED 5L
#define ERROR_INVALID_HANDLE 6L
#define ERROR_NOT_ENOUGH_MEMORY 8L
#define ERROR_INVALID_PARAMETER 87L
#define ERROR_DISK_FULL 112L
#define ERROR_ALREADY_EXISTS 183L
#define ERROR_FILE_EXISTS 80L

/* ---- USER window-procedure entry points ------------------------------- */

LRESULT DefWindowProcA(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
LRESULT CallWindowProcA(WNDPROC prev, HWND hwnd, UINT message, WPARAM wParam,
                        LPARAM lParam);
LRESULT SendMessageA(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
BOOL PostMessageA(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
#define DefWindowProc DefWindowProcA
#define CallWindowProc CallWindowProcA
#define SendMessage SendMessageA
#define PostMessage PostMessageA

/* ---- kernel: file attributes, drives, find, wide-char ----------------- */

#define ERROR_NOT_READY 21L
#define ERROR_WRITE_PROTECT 19L
#define ERROR_SHARING_VIOLATION 32L
#define ERROR_HANDLE_DISK_FULL 39L
#define ERROR_NOT_SAME_DEVICE 17L
#define ERROR_NO_MORE_FILES 18L

#define FILE_ATTRIBUTE_READONLY 0x0001
#define FILE_ATTRIBUTE_HIDDEN 0x0002
#define FILE_ATTRIBUTE_SYSTEM 0x0004
#define FILE_ATTRIBUTE_DIRECTORY 0x0010
#define FILE_ATTRIBUTE_ARCHIVE 0x0020
#define FILE_ATTRIBUTE_NORMAL 0x0080
#define FILE_ATTRIBUTE_REPARSE_POINT 0x0400
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)

#define DRIVE_UNKNOWN 0
#define DRIVE_NO_ROOT_DIR 1
#define DRIVE_REMOVABLE 2
#define DRIVE_FIXED 3
#define DRIVE_REMOTE 4
#define DRIVE_CDROM 5
#define DRIVE_RAMDISK 6

#define FILE_TYPE_UNKNOWN 0x0000
#define FILE_TYPE_DISK 0x0001
#define FILE_TYPE_CHAR 0x0002
#define FILE_TYPE_PIPE 0x0003

BOOL CreateDirectoryA(LPCSTR path, void *security);
BOOL RemoveDirectoryA(LPCSTR path);
BOOL DeleteFileA(LPCSTR path);
BOOL MoveFileA(LPCSTR from, LPCSTR to);
DWORD GetFileAttributesA(LPCSTR path);
UINT GetDriveTypeA(LPCSTR root);
BOOL FindClose(HANDLE find);
DWORD GetFileType(HANDLE file);
LPSTR lstrcpynA(LPSTR out, LPCSTR in, int max);
#define lstrcpyn lstrcpynA

HMODULE LoadLibraryW(const wchar_t *name);
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
HMODULE LoadLibraryExW(const wchar_t *name, HANDLE file, DWORD flags);
int lstrcmpW(const wchar_t *a, const wchar_t *b);
int lstrcmpiW(const wchar_t *a, const wchar_t *b);
int GetClassNameW(HWND hwnd, wchar_t *out, int max);
int GetMenuStringW(HMENU menu, UINT item, wchar_t *out, int max, UINT flags);

/* ---- USER menus / window queries / painting --------------------------- */

HMENU GetMenu(HWND hwnd);
HMENU GetSubMenu(HMENU menu, int position);
int GetMenuItemCount(HMENU menu);
BOOL IsWindowVisible(HWND hwnd);
int MulDiv(int number, int numerator, int denominator);

#define RDW_INVALIDATE 0x0001
#define RDW_ERASE 0x0004
#define RDW_ALLCHILDREN 0x0080
#define RDW_UPDATENOW 0x0100
#define RDW_FRAME 0x0400

#define MIM_BACKGROUND 0x00000002
#define MIM_APPLYTOSUBMENUS 0x80000000

/* ---- find-file, hooks, COM basics ------------------------------------- */

typedef struct _FILETIME {
    DWORD dwLowDateTime;
    DWORD dwHighDateTime;
} FILETIME;

typedef struct _WIN32_FILE_ATTRIBUTE_DATA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
} WIN32_FILE_ATTRIBUTE_DATA, *LPWIN32_FILE_ATTRIBUTE_DATA;

typedef enum _GET_FILEEX_INFO_LEVELS {
    GetFileExInfoStandard,
    GetFileExMaxInfoLevel
} GET_FILEEX_INFO_LEVELS;

BOOL GetFileAttributesExA(LPCSTR path, GET_FILEEX_INFO_LEVELS level,
                          LPVOID information);

typedef struct _WIN32_FIND_DATAA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD dwReserved0;
    DWORD dwReserved1;
    CHAR cFileName[MAX_PATH];
    CHAR cAlternateFileName[14];
} WIN32_FIND_DATAA, *LPWIN32_FIND_DATAA;
#define WIN32_FIND_DATA WIN32_FIND_DATAA

HANDLE FindFirstFileA(LPCSTR pattern, WIN32_FIND_DATAA *data);
BOOL FindNextFileA(HANDLE find, WIN32_FIND_DATAA *data);
#define FindFirstFile FindFirstFileA
#define FindNextFile FindNextFileA

typedef const CHAR *LPCCH;
typedef CHAR *LPCH;

#define HC_ACTION 0
#define HC_GETNEXT 1
#define HC_SKIP 2

typedef LONG HRESULT;
#define S_OK ((HRESULT)0L)
#define E_FAIL ((HRESULT)0x80004005L)
#define SUCCEEDED(hr) ((HRESULT)(hr) >= 0)
#define FAILED(hr) ((HRESULT)(hr) < 0)

/* ---- time, hooks, wide menus ------------------------------------------ */

typedef union _ULARGE_INTEGER {
    struct {
        DWORD LowPart;
        DWORD HighPart;
    };
    ULONGLONG QuadPart;
} ULARGE_INTEGER;

typedef struct _SYSTEMTIME {
    WORD wYear;
    WORD wMonth;
    WORD wDayOfWeek;
    WORD wDay;
    WORD wHour;
    WORD wMinute;
    WORD wSecond;
    WORD wMilliseconds;
} SYSTEMTIME;

BOOL FileTimeToLocalFileTime(const FILETIME *in, FILETIME *out);
BOOL FileTimeToDosDateTime(const FILETIME *in, WORD *fat_date, WORD *fat_time);

typedef struct tagEVENTMSG {
    UINT message;
    UINT paramL;
    UINT paramH;
    DWORD time;
    HWND hwnd;
} EVENTMSG;

LRESULT CallNextHookEx(HANDLE hook, int code, WPARAM wParam, LPARAM lParam);
BOOL SetKeyboardState(BYTE *state);

typedef const wchar_t *LPCWSTR;
typedef wchar_t *LPWSTR;

typedef struct tagMENUINFO {
    DWORD cbSize;
    DWORD fMask;
    DWORD dwStyle;
    UINT cyMax;
    HBRUSH hbrBack;
    DWORD dwContextHelpID;
    ULONG_PTR dwMenuData;
} MENUINFO;

HMENU CreateMenu(void);
HMENU CreatePopupMenu(void);
BOOL IsMenu(HMENU menu);
UINT GetMenuState(HMENU menu, UINT id, UINT flags);
BOOL RemoveMenu(HMENU menu, UINT position, UINT flags);
BOOL AppendMenuW(HMENU menu, UINT flags, UINT_PTR id, LPCWSTR text);
BOOL InsertMenuW(HMENU menu, UINT position, UINT flags, UINT_PTR id,
                 LPCWSTR text);
BOOL ModifyMenuW(HMENU menu, UINT position, UINT flags, UINT_PTR id,
                 LPCWSTR text);
BOOL RedrawWindow(HWND hwnd, const RECT *update, HRGN region, UINT flags);

/* ---- GDI core functions (the SDL2 backend's primary surface) ---------- */

HGDIOBJ SelectObject(HDC hdc, HGDIOBJ object);
BOOL DeleteObject(HGDIOBJ object);
HGDIOBJ GetStockObject(int index);
HPEN CreatePen(int style, int width, COLORREF color);
HBRUSH CreateSolidBrush(COLORREF color);
BOOL MoveToEx(HDC hdc, int x, int y, POINT *previous);
BOOL LineTo(HDC hdc, int x, int y);
BOOL Ellipse(HDC hdc, int left, int top, int right, int bottom);
BOOL Polygon(HDC hdc, const POINT *points, int count);
int FillRect(HDC hdc, const RECT *rect, HBRUSH brush);
BOOL StretchBlt(HDC dest, int dx, int dy, int dw, int dh, HDC src, int sx,
                int sy, int sw, int sh, DWORD rop);
int SetBkMode(HDC hdc, int mode);
int SetStretchBltMode(HDC hdc, int mode);
COLORREF SetTextColor(HDC hdc, COLORREF color);

#define FW_DONTCARE 0
#define FW_NORMAL 400
#define FW_BOLD 700

#define DT_TOP 0x0000
#define DT_LEFT 0x0000
#define DT_CENTER 0x0001
#define DT_RIGHT 0x0002
#define DT_VCENTER 0x0004
#define DT_BOTTOM 0x0008
#define DT_SINGLELINE 0x0020
#define DT_NOCLIP 0x0100

#define LF_FACESIZE_W 32
typedef struct tagLOGFONTW {
    LONG lfHeight;
    LONG lfWidth;
    LONG lfEscapement;
    LONG lfOrientation;
    LONG lfWeight;
    BYTE lfItalic;
    BYTE lfUnderline;
    BYTE lfStrikeOut;
    BYTE lfCharSet;
    BYTE lfOutPrecision;
    BYTE lfClipPrecision;
    BYTE lfQuality;
    BYTE lfPitchAndFamily;
    wchar_t lfFaceName[LF_FACESIZE_W];
} LOGFONTW;

HFONT CreateFontIndirectW(const LOGFONTW *lf);
BOOL TextOutW(HDC hdc, int x, int y, LPCWSTR text, int count);
LPWSTR lstrcpyW(LPWSTR out, LPCWSTR in);
LONG_PTR GetWindowLongPtrW(HWND hwnd, int index);
LONG_PTR GetWindowLongPtrA(HWND hwnd, int index);
LONG_PTR SetWindowLongPtrA(HWND hwnd, int index, LONG_PTR value);
BOOL FreeLibrary(HMODULE module);
BOOL SetMenuInfo(HMENU menu, const MENUINFO *info);
void GetLocalTime(SYSTEMTIME *out);
BOOL GetDiskFreeSpaceExA(LPCSTR path, ULARGE_INTEGER *free_caller,
                         ULARGE_INTEGER *total, ULARGE_INTEGER *free_total);

/* ---- USER painting / window tree / DCs -------------------------------- */

HDC BeginPaint(HWND hwnd, struct tagPAINTSTRUCT *ps);
BOOL EndPaint(HWND hwnd, const struct tagPAINTSTRUCT *ps);
HDC GetDC(HWND hwnd);
int ReleaseDC(HWND hwnd, HDC hdc);
HDC CreateCompatibleDC(HDC hdc);
BOOL DeleteDC(HDC hdc);
HBITMAP CreateCompatibleBitmap(HDC hdc, int width, int height);
BOOL InvalidateRect(HWND hwnd, const RECT *rect, BOOL erase);
BOOL UpdateWindow(HWND hwnd);
BOOL GetClientRect(HWND hwnd, RECT *out);
BOOL ClientToScreen(HWND hwnd, POINT *point);
BOOL PtInRect(const RECT *rect, POINT point);
BOOL Rectangle(HDC hdc, int left, int top, int right, int bottom);
int FrameRect(HDC hdc, const RECT *rect, HBRUSH brush);
HBRUSH GetSysColorBrush(int index);

HWND GetParent(HWND hwnd);
HWND GetFocus(void);
HWND SetFocus(HWND hwnd);
BOOL IsWindow(HWND hwnd);
BOOL IsChild(HWND parent, HWND hwnd);
typedef BOOL (*WNDENUMPROC)(HWND, LPARAM);
BOOL EnumChildWindows(HWND parent, WNDENUMPROC proc, LPARAM lParam);
#define GA_PARENT 1
#define GA_ROOT 2
#define GA_ROOTOWNER 3
HWND GetAncestor(HWND hwnd, UINT flags);

int GetWindowTextA(HWND hwnd, LPSTR out, int max);
int GetWindowTextW(HWND hwnd, LPWSTR out, int max);
int GetWindowTextLengthA(HWND hwnd);
int GetWindowTextLengthW(HWND hwnd);
BOOL SetWindowTextW(HWND hwnd, LPCWSTR text);
int DrawTextW(HDC hdc, LPCWSTR text, int count, RECT *rect, UINT format);

DWORD CheckMenuItem(HMENU menu, UINT id, UINT flags);
BOOL CheckMenuRadioItem(HMENU menu, UINT first, UINT last, UINT check,
                        UINT flags);
BOOL DestroyMenu(HMENU menu);
BOOL SetMenuItemBitmaps(HMENU menu, UINT position, UINT flags,
                        HBITMAP unchecked, HBITMAP checked);

#define TPM_LEFTALIGN 0x0000
#define TPM_TOPALIGN 0x0000
#define TPM_RIGHTBUTTON 0x0002
#define TPM_RETURNCMD 0x0100

#define CP_ACP 0

#define CB_ADDSTRING 0x0143
#define CB_RESETCONTENT 0x014B
#define CB_GETCOUNT 0x0146
#define CB_GETCURSEL 0x0147
#define CB_SETCURSEL 0x014E
#define CB_GETLBTEXT 0x0148
#define CB_GETLBTEXTLEN 0x0149
#define CB_FINDSTRINGEXACT 0x0158
#define CB_SETEDITSEL 0x0142

/* ---- blits, clipping, rect helpers, text conversion ------------------- */

BOOL BitBlt(HDC dest, int dx, int dy, int w, int h, HDC src, int sx, int sy,
            DWORD rop);
COLORREF SetPixel(HDC hdc, int x, int y, COLORREF color);
int SaveDC(HDC hdc);
BOOL RestoreDC(HDC hdc, int saved);
int IntersectClipRect(HDC hdc, int left, int top, int right, int bottom);
int ExcludeClipRect(HDC hdc, int left, int top, int right, int bottom);
BOOL IntersectRect(RECT *out, const RECT *a, const RECT *b);
BOOL OffsetRect(RECT *rect, int dx, int dy);
BOOL ScreenToClient(HWND hwnd, POINT *point);
BOOL MoveWindow(HWND hwnd, int x, int y, int w, int h, BOOL repaint);
BOOL ShowWindow(HWND hwnd, int show);
BOOL BringWindowToTop(HWND hwnd);
BOOL WBIsWindowFullyCovered(HWND hwnd);
BOOL IsZoomed(HWND hwnd);
int GetDlgCtrlID(HWND hwnd);
HANDLE GetPropW(HWND hwnd, LPCWSTR name);
HWND FindWindowExW(HWND parent, HWND after, LPCWSTR cls, LPCWSTR title);
LRESULT SendMessageW(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
BOOL SetWindowTextA(HWND hwnd, LPCSTR text);
BOOL DrawMenuBar(HWND hwnd);
BOOL DrawEdge(HDC hdc, RECT *rect, UINT edge, UINT flags);
BOOL TrackPopupMenu(HMENU menu, UINT flags, int x, int y, int reserved,
                    HWND hwnd, const RECT *rect);
ULONGLONG GetTickCount64(void);

#define MAKEWPARAM(l, h) ((WPARAM)(DWORD)MAKELONG(l, h))
#define DEFAULT_GUI_FONT 17

int MultiByteToWideChar(UINT codepage, DWORD flags, LPCSTR in, int in_len,
                        LPWSTR out, int out_len);
int WideCharToMultiByte(UINT codepage, DWORD flags, LPCWSTR in, int in_len,
                        LPSTR out, int out_len, LPCSTR default_char,
                        LPBOOL used_default);

#define CBS_DROPDOWN 0x0002L
#define CBS_AUTOHSCROLL 0x0040L
#define CBN_SELCHANGE 1
#define CBN_DROPDOWN 7
#define CBN_EDITCHANGE 5
#define CBN_KILLFOCUS 4
#define CBN_SELENDOK 9

/* ---- wide window classes, capture, timers, props ---------------------- */

typedef struct tagWNDCLASSEXW {
    UINT cbSize;
    UINT style;
    WNDPROC lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    LPCWSTR lpszMenuName;
    LPCWSTR lpszClassName;
    HICON hIconSm;
} WNDCLASSEXW;

ATOM RegisterClassExW(const WNDCLASSEXW *wc);
HWND CreateWindowExW(DWORD ex_style, LPCWSTR cls, LPCWSTR title, DWORD style,
                     int x, int y, int w, int h, HWND parent, HMENU menu,
                     HINSTANCE instance, LPVOID param);
BOOL DestroyWindow(HWND hwnd);
LRESULT DefWindowProcW(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
LRESULT CallWindowProcW(WNDPROC prev, HWND hwnd, UINT message, WPARAM wParam,
                        LPARAM lParam);
BOOL PostMessageW(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
LONG_PTR SetWindowLongPtrW(HWND hwnd, int index, LONG_PTR value);
BOOL SetWindowPos(HWND hwnd, HWND after, int x, int y, int w, int h,
                  UINT flags);
#define HWND_TOP ((HWND)0)
#define HWND_BOTTOM ((HWND)1)
#define HWND_TOPMOST ((HWND)-1)
#define HWND_NOTOPMOST ((HWND)-2)

HWND SetCapture(HWND hwnd);
HWND GetCapture(void);
BOOL ReleaseCapture(void);
BOOL GetCursorPos(POINT *out);
BOOL SetCursorPos(int x, int y);
UINT_PTR SetTimer(HWND hwnd, UINT_PTR id, UINT elapse, TIMERPROC proc);
BOOL KillTimer(HWND hwnd, UINT_PTR id);
BOOL SetPropW(HWND hwnd, LPCWSTR name, HANDLE data);
HANDLE RemovePropW(HWND hwnd, LPCWSTR name);
DWORD GetCurrentThreadId(void);
HCURSOR LoadCursorW(HINSTANCE instance, LPCWSTR name);
HCURSOR SetCursor(HCURSOR cursor);
HANDLE LoadImageW(HINSTANCE instance, LPCWSTR name, UINT type, int cx, int cy,
                  UINT flags);
HANDLE LoadImageA(HINSTANCE instance, LPCSTR name, UINT type, int cx, int cy,
                  UINT flags);
HANDLE LoadImage(HINSTANCE instance, LPCSTR name, UINT type, int cx, int cy,
                 UINT flags);
BOOL DrawIconEx(HDC hdc, int x, int y, HICON icon, int cx, int cy,
                UINT step, HBRUSH flicker_free, UINT flags);
BOOL DestroyIcon(HICON icon);
BOOL IsIconic(HWND hwnd);
BOOL EnumThreadWindows(DWORD thread, WNDENUMPROC proc, LPARAM lParam);

#define MAKEINTRESOURCEW(i) ((LPCWSTR)(ULONG_PTR)((WORD)(i)))
#define ERROR_CLASS_ALREADY_EXISTS 1410L
#define WHEEL_DELTA 120
#define WM_MOUSEWHEEL 0x020A
#define WM_IME_COMPOSITION 0x010F
#define WM_UNICHAR 0x0109
#define UNICODE_NOCHAR 0xFFFF
#define WM_CONTEXTMENU 0x007B
#define WM_CAPTURECHANGED 0x0215
#define WS_EX_NOACTIVATE 0x08000000L

/* ---- heap, process, debug output, file handles, locks ----------------- */

#define HEAP_ZERO_MEMORY 0x0008
HANDLE GetProcessHeap(void);
HANDLE GetCurrentProcess(void);
LPVOID HeapAlloc(HANDLE heap, DWORD flags, SIZE_T bytes);
LPVOID HeapReAlloc(HANDLE heap, DWORD flags, LPVOID mem, SIZE_T bytes);
BOOL HeapFree(HANDLE heap, DWORD flags, LPVOID mem);
SIZE_T HeapSize(HANDLE heap, DWORD flags, LPCVOID mem);
SIZE_T HeapCompact(HANDLE heap, DWORD flags);

#define EXCEPTION_NONCONTINUABLE 0x1

/* Win32 slim reader/writer lock: one pthread mutex fits the usage. */
typedef struct _SRWLOCK { void *opaque; } SRWLOCK, *PSRWLOCK;
#define SRWLOCK_INIT { 0 }
void AcquireSRWLockExclusive(PSRWLOCK lock);
void ReleaseSRWLockExclusive(PSRWLOCK lock);
void AcquireSRWLockShared(PSRWLOCK lock);
void ReleaseSRWLockShared(PSRWLOCK lock);
void RaiseException(DWORD code, DWORD flags, DWORD arg_count,
                    const ULONG_PTR *arguments);
BOOL TerminateProcess(HANDLE process, UINT exit_code);
HGDIOBJ GetCurrentObject(HDC hdc, UINT type);

void OutputDebugStringA(LPCSTR text);
#define OutputDebugString OutputDebugStringA
#define FORMAT_MESSAGE_FROM_SYSTEM 0x00001000
#define FORMAT_MESSAGE_IGNORE_INSERTS 0x00000200
DWORD FormatMessageA(DWORD flags, LPCVOID source, DWORD message_id,
                     DWORD language_id, LPSTR out, DWORD size,
                     va_list *arguments);
#define FormatMessage FormatMessageA

#define _TRUNCATE ((size_t)-1)
/* MSVC secure-CRT truncating snprintf: with _TRUNCATE it truncates and
 * NUL-terminates, which is exactly what snprintf does. */
#define _snprintf_s(buffer, size, count, ...) \
    snprintf((buffer), (size), __VA_ARGS__)

#define GENERIC_READ 0x80000000L
#define GENERIC_WRITE 0x40000000L
#define FILE_APPEND_DATA 0x0004
#define FILE_SHARE_READ 0x00000001
#define FILE_SHARE_WRITE 0x00000002
#define REPLACEFILE_WRITE_THROUGH 0x00000001
#define MOVEFILE_REPLACE_EXISTING 0x00000001
#define MOVEFILE_WRITE_THROUGH 0x00000008
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2
HANDLE CreateFileA(LPCSTR name, DWORD access, DWORD share, void *security,
                   DWORD disposition, DWORD flags, HANDLE template_file);
BOOL WriteFile(HANDLE file, LPCVOID buffer, DWORD bytes, LPDWORD written,
               void *overlapped);
BOOL ReadFile(HANDLE file, LPVOID buffer, DWORD bytes, LPDWORD read_bytes,
              void *overlapped);
DWORD SetFilePointer(HANDLE file, LONG distance, PLONG high, DWORD method);
BOOL CloseHandle(HANDLE object);
BOOL FlushFileBuffers(HANDLE file);
BOOL ReplaceFileA(LPCSTR replaced, LPCSTR replacement, LPCSTR backup,
                  DWORD flags, LPVOID exclude, LPVOID reserved);
BOOL MoveFileExA(LPCSTR existing, LPCSTR replacement, DWORD flags);
DWORD GetCurrentProcessId(void);

/* ---- ctype/locale, menus (ANSI), mapping-mode extents ----------------- */

#define LOCALE_USER_DEFAULT 0x0400
#define CT_CTYPE1 1
#define C1_UPPER 0x0001
#define C1_LOWER 0x0002
#define C1_DIGIT 0x0004
#define C1_ALPHA 0x0100
DWORD CharUpperBuffA(LPSTR text, DWORD length);
BOOL GetStringTypeA(DWORD locale, DWORD info_type, LPCSTR src, int count,
                    LPWORD out);

BOOL AppendMenuA(HMENU menu, UINT flags, UINT_PTR id, LPCSTR text);
BOOL InsertMenuA(HMENU menu, UINT position, UINT flags, UINT_PTR id,
                 LPCSTR text);
BOOL ModifyMenuA(HMENU menu, UINT position, UINT flags, UINT_PTR id,
                 LPCSTR text);
BOOL DeleteMenu(HMENU menu, UINT position, UINT flags);
UINT GetMenuItemID(HMENU menu, int position);
UINT RegisterClipboardFormatA(LPCSTR name);
HANDLE ShellExecuteA(HWND hwnd, LPCSTR verb, LPCSTR file, LPCSTR params,
                     LPCSTR dir, int show);

#define OBJ_PEN 1
#define OBJ_BRUSH 2
#define OBJ_FONT 6
#define OBJ_BITMAP 7

BOOL GetTextExtentPoint32A(HDC hdc, LPCSTR text, int count, SIZE *out);
BOOL GetBitmapDimensionEx(HBITMAP bitmap, SIZE *out);
BOOL SetBitmapDimensionEx(HBITMAP bitmap, int w, int h, SIZE *previous);
BOOL SetViewportExtEx(HDC hdc, int x, int y, SIZE *previous);
BOOL GetViewportExtEx(HDC hdc, SIZE *out);
BOOL SetViewportOrgEx(HDC hdc, int x, int y, POINT *previous);
BOOL GetViewportOrgEx(HDC hdc, POINT *out);
BOOL SetWindowExtEx(HDC hdc, int x, int y, SIZE *previous);
BOOL SetWindowOrgEx(HDC hdc, int x, int y, POINT *previous);

/* ---- ANSI window classes, window metrics ------------------------------ */

typedef struct tagWNDCLASSEXA {
    UINT cbSize;
    UINT style;
    WNDPROC lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    LPCSTR lpszMenuName;
    LPCSTR lpszClassName;
    HICON hIconSm;
} WNDCLASSEXA;

ATOM RegisterClassExA(const WNDCLASSEXA *wc);
HWND CreateWindowExA(DWORD ex_style, LPCSTR cls, LPCSTR title, DWORD style,
                     int x, int y, int w, int h, HWND parent, HMENU menu,
                     HINSTANCE instance, LPVOID param);
HCURSOR LoadCursorA(HINSTANCE instance, LPCSTR name);
HWND GetActiveWindow(void);
HWND SetActiveWindow(HWND hwnd);
BOOL AdjustWindowRectEx(RECT *rect, DWORD style, BOOL menu, DWORD ex_style);
BOOL GetWindowRect(HWND hwnd, RECT *out);
#define WS_EX_CONTROLPARENT 0x00010000L
#define SPI_GETWORKAREA 0x0030
BOOL SystemParametersInfoA(UINT action, UINT param, PVOID pv, UINT ini);
#define SystemParametersInfo SystemParametersInfoA

/* ---- listboxes, statics, paths, ANSI class query ---------------------- */

#define BS_PUSHBUTTON 0x0000L
#define BS_DEFPUSHBUTTON 0x0001L
#define BS_CHECKBOX 0x0002L
#define BS_AUTOCHECKBOX 0x0003L
#define BS_RADIOBUTTON 0x0004L
#define BS_GROUPBOX 0x0007L
#define BS_AUTORADIOBUTTON 0x0009L
#define BM_GETCHECK 0x00F0
#define BM_SETCHECK 0x00F1
#define BST_UNCHECKED 0
#define BST_CHECKED 1
#define SS_ETCHEDHORZ 0x0010L
#define ES_AUTOHSCROLL 0x0080L
#define LBS_NOTIFY 0x0001L
#define LBS_SORT 0x0002L
#define LBS_NOINTEGRALHEIGHT 0x0100L
#define CBS_DROPDOWNLIST 0x0003L
#define SS_LEFT 0x0000L
#define SS_CENTER 0x0001L
#define SS_RIGHT 0x0002L
#define LB_ADDSTRING 0x0180
#define LB_INSERTSTRING 0x0181
#define LB_DELETESTRING 0x0182
#define LB_RESETCONTENT 0x0184
#define LB_SETCURSEL 0x0186
#define LB_GETCURSEL 0x0188
#define LB_GETTEXT 0x0189
#define LB_GETTEXTLEN 0x018A
#define LB_GETCOUNT 0x018B
#define LB_FINDSTRING 0x018F
#define LB_SETTOPINDEX 0x0197
#define LB_GETTOPINDEX 0x018E

int GetClassNameA(HWND hwnd, LPSTR out, int max);
DWORD GetFullPathNameA(LPCSTR name, DWORD size, LPSTR out, LPSTR *file_part);
DWORD GetCurrentDirectoryA(DWORD size, LPSTR out);
BOOL SetCurrentDirectoryA(LPCSTR path);
int _stricmp(const char *a, const char *b);
int _strnicmp(const char *a, const char *b, size_t n);

/* ---- ANSI font aliases, combobox info, notifications ------------------ */

/* The shim's LOGFONT/TEXTMETRIC are the ANSI layouts. */
typedef struct tagLOGFONT LOGFONTA;
typedef struct tagTEXTMETRIC TEXTMETRICA;
typedef int (*FONTENUMPROCA)(const void *lf, const void *tm, DWORD type,
                             LPARAM lParam);
int EnumFontsA(HDC hdc, LPCSTR face, FONTENUMPROCA proc, LPARAM lParam);
int EnumFontFamiliesA(HDC hdc, LPCSTR family, FONTENUMPROCA proc,
                      LPARAM lParam);

typedef struct tagCOMBOBOXINFO {
    DWORD cbSize;
    RECT rcItem;
    RECT rcButton;
    DWORD stateButton;
    HWND hwndCombo;
    HWND hwndItem;
    HWND hwndList;
} COMBOBOXINFO;
BOOL GetComboBoxInfo(HWND combo, COMBOBOXINFO *info);

BOOL EnableWindow(HWND hwnd, BOOL enable);
BOOL IsWindowEnabled(HWND hwnd);
#define CBN_SETFOCUS 3
#define LBN_SELCHANGE 1
#define LBN_DBLCLK 2

/* ---- message loop (ANSI), common dialogs, environment ----------------- */

BOOL GetMessageA(MSG *msg, HWND hwnd, UINT first, UINT last);
BOOL WaitMessage(void);
BOOL PeekMessageA(MSG *msg, HWND hwnd, UINT first, UINT last, UINT remove);
LRESULT DispatchMessageA(const MSG *msg);
BOOL TranslateMessage(const MSG *msg);
BOOL IsDialogMessageA(HWND dlg, MSG *msg);
void PostQuitMessage(int exit_code);
int MessageBoxA(HWND hwnd, LPCSTR text, LPCSTR caption, UINT type);
DWORD GetSysColor(int index);
int GetSystemMetrics(int index);
HWND GetWindow(HWND hwnd, UINT cmd);
#define BN_CLICKED 0
#define CB_INSERTSTRING 0x014A
#define CB_GETEDITSEL 0x0140
#define CB_FINDSTRING 0x014C
#define CB_SELECTSTRING 0x014D
#define CB_SHOWDROPDOWN 0x014F
#define CB_DELETESTRING 0x0144

typedef struct tagCREATESTRUCTA {
    LPVOID lpCreateParams;
    HINSTANCE hInstance;
    HMENU hMenu;
    HWND hwndParent;
    int cy;
    int cx;
    int y;
    int x;
    LONG style;
    LPCSTR lpszName;
    LPCSTR lpszClass;
    DWORD dwExStyle;
} CREATESTRUCTA;

typedef struct tagOPENFILENAMEA {
    DWORD lStructSize;
    HWND hwndOwner;
    HINSTANCE hInstance;
    LPCSTR lpstrFilter;
    LPSTR lpstrCustomFilter;
    DWORD nMaxCustFilter;
    DWORD nFilterIndex;
    LPSTR lpstrFile;
    DWORD nMaxFile;
    LPSTR lpstrFileTitle;
    DWORD nMaxFileTitle;
    LPCSTR lpstrInitialDir;
    LPCSTR lpstrTitle;
    DWORD Flags;
    WORD nFileOffset;
    WORD nFileExtension;
    LPCSTR lpstrDefExt;
    LPARAM lCustData;
    FARPROC lpfnHook;
    LPCSTR lpTemplateName;
} OPENFILENAMEA, *LPOPENFILENAMEA;
#define OFN_READONLY 0x00000001
#define OFN_OVERWRITEPROMPT 0x00000002
#define OFN_NOCHANGEDIR 0x00000008
#define OFN_NOREADONLYRETURN 0x00008000
#define OFN_PATHMUSTEXIST 0x00000800
#define OFN_FILEMUSTEXIST 0x00001000
#define OFN_EXPLORER 0x00080000
#define OFN_LONGNAMES 0x00200000
#define OFN_ENABLESIZING 0x00800000
BOOL GetOpenFileNameA(OPENFILENAMEA *ofn);
BOOL GetSaveFileNameA(OPENFILENAMEA *ofn);
DWORD CommDlgExtendedError(void);

BOOL CopyFileA(LPCSTR from, LPCSTR to, BOOL fail_if_exists);
DWORD GetEnvironmentVariableA(LPCSTR name, LPSTR out, DWORD size);
BOOL SetEnvironmentVariableA(LPCSTR name, LPCSTR value);
int EnumFontFamiliesExA(HDC hdc, void *lf, FONTENUMPROCA proc, LPARAM lParam,
                        DWORD flags);

/* ---- previously implicit declarations ---------------------------------- */
/* These are called throughout the engine and MUST be prototyped: an
 * implicit declaration truncates pointer/handle returns to 32 bits on
 * LP64 (found the hard way with CreateFontIndirect during startup). */

typedef struct tagLOGFONT *LPLOGFONT;
HFONT CreateFontIndirect(const struct tagLOGFONT *lf);
HFONT CreateFontIndirectA(const struct tagLOGFONT *lf);
HFONT CreateFontA(int h, int w, int esc, int orient, int weight, DWORD italic,
                  DWORD underline, DWORD strikeout, DWORD charset,
                  DWORD out_prec, DWORD clip_prec, DWORD quality,
                  DWORD pitch_family, LPCSTR face);
HFONT CreateFont(int h, int w, int esc, int orient, int weight, DWORD italic,
                 DWORD underline, DWORD strikeout, DWORD charset,
                 DWORD out_prec, DWORD clip_prec, DWORD quality,
                 DWORD pitch_family, LPCSTR face);

BOOL PatBlt(HDC hdc, int x, int y, int w, int h, DWORD rop);
BOOL TextOutA(HDC hdc, int x, int y, LPCSTR text, int count);
BOOL TextOut(HDC hdc, int x, int y, LPCSTR text, int count);
BOOL ExtTextOutA(HDC hdc, int x, int y, UINT options, const RECT *rect,
                 LPCSTR text, UINT count, const INT *dx);
BOOL ExtTextOut(HDC hdc, int x, int y, UINT options, const RECT *rect,
                LPCSTR text, UINT count, const INT *dx);
BOOL GetTextMetricsA(HDC hdc, struct tagTEXTMETRIC *out);
DWORD SetMapperFlags(HDC hdc, DWORD flags);
BOOL GetTextMetrics(HDC hdc, struct tagTEXTMETRIC *out);
DWORD GetTextExtent(HDC hdc, LPCSTR text, int count);
BOOL MoveTo(HDC hdc, int x, int y); /* engine wrapper in opus_win16_platform */
int GetDeviceCaps(HDC hdc, int index);
int GetClipBox(HDC hdc, LPRECT rect);
BOOL Yield(void);
int SetROP2(HDC hdc, int mode);
COLORREF SetBkColor(HDC hdc, COLORREF color);
HBITMAP CreateBitmap(int w, int h, UINT planes, UINT bpp, const void *bits);
HBITMAP LoadBitmapA(HINSTANCE instance, LPCSTR name);
HBITMAP LoadBitmap(HINSTANCE instance, LPCSTR name);
HBRUSH CreatePatternBrush(HBITMAP bitmap);
BOOL InvertRect(HDC hdc, const RECT *rect);

BOOL CreateCaret(HWND hwnd, HBITMAP bitmap, int w, int h);
BOOL ShowCaret(HWND hwnd);
BOOL HideCaret(HWND hwnd);
BOOL SetCaretPos(int x, int y);
BOOL DestroyCaret(void);

ATOM RegisterClassA(const WNDCLASS *wc);
ATOM RegisterClass(const WNDCLASS *wc);
HWND CreateWindowA(LPCSTR cls, LPCSTR title, DWORD style, int x, int y,
                   int w, int h, HWND parent, HMENU menu, HINSTANCE instance,
                   LPVOID param);
HWND CreateWindow(LPCSTR cls, LPCSTR title, DWORD style, int x, int y,
                  int w, int h, HWND parent, HMENU menu, HINSTANCE instance,
                  LPVOID param);
SHORT GetKeyState(int vk);
SHORT VkKeyScanA(CHAR ch);
SHORT VkKeyScan(CHAR ch);
int ShowCursor(BOOL show);
BOOL AdjustWindowRect(RECT *rc, DWORD style, BOOL menu);
SHORT GetAsyncKeyState(int vk);
BOOL GetMessage(MSG *msg, HWND hwnd, UINT first, UINT last);
BOOL PeekMessage(MSG *msg, HWND hwnd, UINT first, UINT last, UINT remove);
LRESULT DispatchMessage(const MSG *msg);
BOOL IsDialogMessage(HWND dlg, MSG *msg);

/* Handle-returning stubs that must not be implicitly declared either. */
HDC CreateDC(LPCSTR driver, LPCSTR device, LPCSTR port, const void *init);
HDC CreateIC(LPCSTR driver, LPCSTR device, LPCSTR port, const void *init);
HBITMAP CreateBitmapIndirect(const struct tagBITMAP *bm);
HPEN CreatePenIndirect(const LOGPEN *lp);
HCURSOR LoadCursor(HINSTANCE instance, LPCSTR name);
HICON LoadIconA(HINSTANCE instance, LPCSTR name);
HICON LoadIcon(HINSTANCE instance, LPCSTR name);
LPSTR AnsiUpper(LPSTR text);
LPSTR AnsiLower(LPSTR text);
LPSTR AnsiNext(LPCSTR p);
LPSTR AnsiPrev(LPCSTR start, LPCSTR p);
LONG_PTR GetWindowLongPtr(HWND hwnd, int index);
LONG_PTR SetWindowLongPtr(HWND hwnd, int index, LONG_PTR value);

/* Handle-returning Win16 calls served by stubs: must not be implicitly
 * declared (int return truncates the 64-bit handle). */
HCURSOR CreateCursor(HINSTANCE inst, int xhot, int yhot, int w, int h,
                     const void *and_mask, const void *xor_mask);
HICON CreateIcon(HINSTANCE inst, int w, int h, BYTE planes, BYTE bpp,
                 const BYTE *and_bits, const BYTE *xor_bits);
HRGN CreateRectRgn(int l, int t, int r, int b);
HBITMAP CreateDIBitmap(HDC hdc, const void *hdr, DWORD init,
                       const void *bits, const void *bmi, UINT usage);
HMENU GetSystemMenu(HWND hwnd, BOOL revert);
HANDLE LoadLibraryA(LPCSTR name);
#define LoadLibrary LoadLibraryA
HWND FindWindowA(LPCSTR cls, LPCSTR title);
#define FindWindow FindWindowA
HWND GetTopWindow(HWND hwnd);
HWND GetNextWindow(HWND hwnd, UINT cmd);
HWND WindowFromPoint(POINT pt);
HANDLE GetClipboardData(UINT format);
FARPROC SetWindowsHook(int type, FARPROC proc);
BOOL UnhookWindowsHook(int type, FARPROC proc);
LRESULT DefHookProc(int code, WPARAM wParam, LPARAM lParam, FARPROC *next);
HANDLE GlobalWire(HGLOBAL mem);

/* Scroll-bar state (wb_user2.c). Set* variants stay unprototyped: the
 * K&R weak stubs in win32_stubs2.c would conflict with a prototype. */
int GetScrollPos(HWND hwnd, int bar);
BOOL GetScrollRange(HWND hwnd, int bar, LPINT min, LPINT max);

/* ---- to be grown on demand -------------------------------------------- */

/* The remaining declarations (GDI structs and functions, USER functions,
 * kernel memory/file APIs, resources, clipboard, dialogs) are added as the
 * engine's compile errors demand them, each implemented or stubbed in the
 * SDL2 backend. */

#ifdef __cplusplus
}
#endif
