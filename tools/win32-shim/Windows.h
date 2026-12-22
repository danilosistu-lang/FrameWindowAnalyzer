#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>

#define __declspec(x)
#define __forceinline __attribute__((always_inline))
#define __cdecl
#define __stdcall
#define APIENTRY
#define WINAPI
#define CALLBACK
#define DECLSPEC_IMPORT
#define STDMETHODCALLTYPE
#define WINBASEAPI

typedef unsigned long DWORD;
typedef unsigned long ULONG;
typedef int BOOL;
typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef void* HMODULE;
typedef void* HINSTANCE;
typedef void* HWND;
typedef void* HANDLE;
typedef void* HDC;
typedef unsigned int UINT;
typedef long LONG;
typedef unsigned int ULONG_PTR;
typedef char* LPSTR;
typedef const char* LPCSTR;
typedef wchar_t* LPWSTR;
typedef const wchar_t* LPCWSTR;
typedef void* LPVOID;
typedef const void* LPCVOID;
typedef intptr_t INT_PTR;
typedef void* HACCEL;
typedef void* HICON;
typedef void* HMENU;
typedef void* HBRUSH;
typedef void* HBITMAP;
typedef void* HMONITOR;
typedef void* HPEN;
typedef void* HFONT;
typedef void* HGDIOBJ;
typedef void* HGLRC;
typedef void* HDC_S;
typedef void* HRGN;
typedef void* HGLOBAL;
typedef void* HLOCAL;
typedef struct { union { struct { DWORD LowPart; LONG HighPart; }; long long QuadPart; }; } LARGE_INTEGER;
typedef struct { union { struct { DWORD LowPart; LONG HighPart; }; long long QuadPart; }; } ULARGE_INTEGER;
struct POINT { LONG x; LONG y; };
typedef struct tagRECT { LONG left; LONG top; LONG right; LONG bottom; } RECT, *LPRECT;
typedef struct tagMSG { HWND hwnd; UINT message; uintptr_t wParam; intptr_t lParam; DWORD time; POINT pt; } MSG, *LPMSG;
typedef struct tagPAINTSTRUCT { HDC hdc; BOOL fErase; RECT rcPaint; BOOL fRestore; BOOL fIncUpdate; BYTE rgbReserved[32]; } PAINTSTRUCT, *LPPAINTSTRUCT;
typedef struct tagWNDCLASSA { UINT style; void* lpfnWndProc; int cbClsExtra; int cbWndExtra; HINSTANCE hInstance; HICON hIcon; void* hCursor; HBRUSH hbrBackground; LPCSTR lpszMenuName; LPCSTR lpszClassName; } WNDCLASSA, *LPWNDCLASSA;
typedef struct tagWNDCLASSW { UINT style; void* lpfnWndProc; int cbClsExtra; int cbWndExtra; HINSTANCE hInstance; HICON hIcon; void* hCursor; HBRUSH hbrBackground; LPCWSTR lpszMenuName; LPCWSTR lpszClassName; } WNDCLASSW, *LPWNDCLASSW;
typedef struct { DWORD dwLowDateTime; DWORD dwHighDateTime; } FILETIME;
typedef struct { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1; char cFileName[260]; char cAlternateFileName[14]; } WIN32_FIND_DATAA;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1; wchar_t cFileName[260]; wchar_t cAlternateFileName[14]; } WIN32_FIND_DATAW;
typedef void* WNDPROC;
typedef void* LPFN;
typedef struct HINSTANCE__* HINST;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef intptr_t LRESULT;
typedef void* HHOOK;
typedef unsigned int UINT_PTR;
typedef unsigned long DWORD_PTR;
#define LOBYTE(w) ((BYTE)((w) & 0xff))
#define HIWORD(l) ((WORD)(((DWORD)(l) >> 16) & 0xffff))
#define LOWORD(l) ((WORD)((DWORD)(l) & 0xffff))
#define MAKEWORD(a,b) ((WORD)(((BYTE)(a)) | (((WORD)((BYTE)(b))) << 8)))
#define MAKEINTRESOURCEA(i) ((LPCSTR)((INT_PTR)((WORD)(i))))
#define MAKEINTRESOURCE MAKEINTRESOURCEA
#define MAKEINTRESOURCEW(i) ((LPCWSTR)((INT_PTR)((WORD)(i))))
#define _countof(a) (sizeof(a)/sizeof((a)[0]))
#define ZeroMemory(p,n) std::memset((p),0,(n))
#define CopyMemory(d,s,n) std::memcpy((d),(s),(n))
#define RtlZeroMemory(p,n) std::memset((p),0,(n))
#define MAXIMUM_WAIT_OBJECTS 64
#define INFINITE 0xFFFFFFFF
typedef struct { DWORD type; union { struct { WORD wVk; WORD wScan; DWORD dwFlags; DWORD time; ULONG_PTR dwExtraInfo; } ki; struct { DWORD x; DWORD y; DWORD mouseData; DWORD dwFlags; DWORD time; ULONG_PTR dwExtraInfo; } mi; struct { WORD wVk; WORD wScan; DWORD dwFlags; DWORD time; ULONG_PTR dwExtraInfo; } hi; } u; } INPUT;
#define CP_ACP 0
#define CP_UTF8 65001

#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define DLL_PROCESS_ATTACH 1

struct SYSTEM_INFO {
    union { DWORD dwOemId; struct { WORD wProcessorArchitecture; WORD wReserved; }; };
    DWORD dwPageSize; LPVOID lpMinimumApplicationAddress; LPVOID lpMaximumApplicationAddress;
    ULONG_PTR dwActiveProcessorMask; DWORD dwNumberOfProcessors; DWORD dwProcessorType;
    DWORD dwAllocationGranularity; WORD wProcessorLevel; WORD wProcessorRevision;
};

inline HMODULE GetModuleHandleA(LPCSTR) { return (HMODULE)0x10000000; }
inline HMODULE GetModuleHandleW(LPCWSTR) { return (HMODULE)0x10000000; }
#define GetModuleHandle GetModuleHandleA
inline void* GetProcAddress(HMODULE, LPCSTR) { return nullptr; }
inline BOOL FreeLibrary(HMODULE) { return 1; }
inline void OutputDebugStringA(LPCSTR) {}
inline void OutputDebugStringW(LPCWSTR) {}
inline void GetSystemInfo(SYSTEM_INFO* si) { if (si) { std::memset(si, 0, sizeof(*si)); si->dwPageSize = 4096; si->dwNumberOfProcessors = 2; si->wProcessorArchitecture = 9; } }

class CStringAProxy {};
