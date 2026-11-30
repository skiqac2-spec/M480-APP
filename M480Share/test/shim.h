/* 리눅스에서 통신 부분만 시험하기 위한 Win32 대체 (화면 코드는 빼고 컴파일) */
#ifndef SHIM_H
#define SHIM_H
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <pthread.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <fnmatch.h>
#include <locale.h>

typedef uint32_t DWORD; typedef int BOOL; typedef int32_t LONG; typedef uint32_t UINT; typedef unsigned short WORD;
typedef void *HANDLE; typedef void *HWND; typedef void *HINSTANCE; typedef void *LPVOID; typedef uintptr_t WPARAM; typedef intptr_t LPARAM;
typedef int SOCKET; typedef unsigned long u_long; typedef unsigned long long __int64_u;
#define __int64 long long
typedef wchar_t *LPWSTR; typedef void *HDC; typedef void *HFONT; typedef uint32_t COLORREF;
#define RGB(r,g,b) ((r)|((g)<<8)|((b)<<16))
#define WINAPI
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define INVALID_SOCKET (-1)
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_TEMPORARY 0x100
#define FILE_ATTRIBUTE_NORMAL 0x80
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define CP_UTF8 65001
#define WSAEWOULDBLOCK EINPROGRESS
#define SD_SEND SHUT_WR
#define WM_APP 0x8000
#define FIONBIO_ 1
#ifndef FIONBIO
#define FIONBIO FIONBIO_
#endif
typedef struct { DWORD dwLowDateTime, dwHighDateTime; } FILETIME;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow; wchar_t cFileName[MAX_PATH]; } WIN32_FIND_DATAW;
typedef struct { DWORD dwFileAttributes; FILETIME a, b, c; DWORD nFileSizeHigh, nFileSizeLow; } WIN32_FILE_ATTRIBUTE_DATA;
#define GetFileExInfoStandard 0
typedef union { struct { DWORD LowPart, HighPart; } u; unsigned long long QuadPart; } ULARGE_INTEGER;
typedef union { struct { DWORD LowPart; LONG HighPart; } u; long long QuadPart; } LARGE_INTEGER;
typedef struct { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME;
typedef pthread_mutex_t CRITICAL_SECTION;
typedef struct { int x; } WSADATA;
#define MAKEWORD(a, b) ((a) | ((b) << 8))
static inline int WSAStartup(int v, WSADATA *d) { (void)v; (void)d; return 0; }
static inline int WSAGetLastError(void) { return errno; }
#define closesocket close
static inline int ioctlsocket(int s, long cmd, u_long *v) { int f = fcntl(s, F_GETFL); (void)cmd; return fcntl(s, F_SETFL, *v ? f | O_NONBLOCK : f & ~O_NONBLOCK); }
#define select(n, r, w, e, t) select(FD_SETSIZE, r, w, e, t)
static inline void InitializeCriticalSection(CRITICAL_SECTION *c) { pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(c, &a); }
#define EnterCriticalSection pthread_mutex_lock
#define LeaveCriticalSection pthread_mutex_unlock
static inline DWORD GetTickCount(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (DWORD)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
static inline void Sleep(DWORD ms) { usleep(ms * 1000); }
static inline void GetLocalTime(SYSTEMTIME *s) { time_t t = time(0); struct tm m; localtime_r(&t, &m); s->wYear = m.tm_year + 1900; s->wMonth = m.tm_mon + 1; s->wDay = m.tm_mday; s->wHour = m.tm_hour; s->wMinute = m.tm_min; s->wSecond = m.tm_sec; }
static inline BOOL PostMessageW(HWND h, UINT m, WPARAM w, LPARAM l) { (void)h; (void)m; (void)w; if (m == WM_APP + 1 || m == WM_APP + 3) free((void *)l); return 1; }
#define FlashWindow(a, b)
#define _snprintf snprintf
#define _atoi64 atoll
#define _wcsicmp wcscasecmp
static inline HANDLE CreateThread(void *a, int b, DWORD (*f)(LPVOID), LPVOID p, int c, void *d)
{ pthread_t t; (void)a; (void)b; (void)c; (void)d; pthread_create(&t, 0, (void *(*)(void *))f, p); pthread_detach(t); return (HANDLE)1; }
#define CloseHandle_thread(h)

/* 와이드 형식 문자열: Windows 의 %s(넓은)/%hs(좁은) → glibc 의 %ls/%s */
static inline int _snwprintf(wchar_t *o, size_t n, const wchar_t *fmt, ...)
{
    wchar_t f2[1024];
    size_t i = 0, j = 0;
    va_list ap;
    int r;
    while (fmt[i] && j < 1000) {
        if (fmt[i] == L'%') {
            f2[j++] = fmt[i++];
            while (fmt[i] && wcschr(L"-+ #0123456789.lI", fmt[i])) f2[j++] = fmt[i++];
            if (fmt[i] == L'h' && fmt[i + 1] == L's') { f2[j++] = L's'; i += 2; continue; }
            if (fmt[i] == L's') { f2[j++] = L'l'; f2[j++] = L's'; i++; continue; }
            if (fmt[i]) f2[j++] = fmt[i++];
        } else f2[j++] = fmt[i++];
    }
    f2[j] = 0;
    va_start(ap, fmt);
    r = vswprintf(o, n, f2, ap);
    va_end(ap);
    if (r < 0 && n) o[n - 1] = 0;
    return r;
}

/* 경로: "\Storage Card\x" → "$SHIM_ROOT/Storage Card/x" */
static inline void upath(const wchar_t *w, char *out)
{
    char t[1024];
    const char *root = getenv("SHIM_ROOT");
    size_t i;
    wcstombs(t, w, sizeof(t));
    for (i = 0; t[i]; i++) if (t[i] == '\\') t[i] = '/';
    snprintf(out, 1100, "%s%s%s", root ? root : "", t[0] == '/' ? "" : "/", t);
}
static inline int MultiByteToWideChar(int cp, int f, const char *s, int n, wchar_t *o, int on)
{ size_t r; (void)cp; (void)f; (void)n; r = mbstowcs(o, s, on); if (r == (size_t)-1) return 0; if ((int)r >= on) o[on - 1] = 0; return (int)r + 1; }
static inline int WideCharToMultiByte(int cp, int f, const wchar_t *s, int n, char *o, int on, void *a, void *b)
{ size_t r; (void)cp; (void)f; (void)n; (void)a; (void)b; r = wcstombs(o, s, on); if (r == (size_t)-1) return 0; if ((int)r >= on) o[on - 1] = 0; return (int)r + 1; }
static inline FILE *_wfopen(const wchar_t *p, const wchar_t *m) { char u[1100], mm[8]; upath(p, u); wcstombs(mm, m, 8); return fopen(u, mm); }
static inline DWORD GetFileAttributesW(const wchar_t *p)
{ char u[1100]; struct stat st; upath(p, u); if (stat(u, &st)) return INVALID_FILE_ATTRIBUTES; return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL; }
static inline BOOL GetFileAttributesExW(const wchar_t *p, int lv, WIN32_FILE_ATTRIBUTE_DATA *d)
{ char u[1100]; struct stat st; (void)lv; upath(p, u); if (stat(u, &st)) return 0; memset(d, 0, sizeof(*d)); d->dwFileAttributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL; d->nFileSizeLow = (DWORD)st.st_size; d->nFileSizeHigh = (DWORD)((unsigned long long)st.st_size >> 32); return 1; }
static inline BOOL CreateDirectoryW(const wchar_t *p, void *a) { char u[1100]; (void)a; upath(p, u); return mkdir(u, 0755) == 0; }
static inline BOOL DeleteFileW(const wchar_t *p) { char u[1100]; upath(p, u); return unlink(u) == 0; }
static inline BOOL MoveFileW(const wchar_t *a, const wchar_t *b)
{ char x[1100], y[1100]; struct stat st; upath(a, x); upath(b, y); if (!stat(y, &st)) return 0; return rename(x, y) == 0; }
static inline BOOL GetDiskFreeSpaceExW(const wchar_t *p, ULARGE_INTEGER *a, ULARGE_INTEGER *t, ULARGE_INTEGER *f)
{ char u[1100]; struct statvfs v; upath(p, u); if (statvfs(u, &v)) return 0; a->QuadPart = (unsigned long long)v.f_bavail * v.f_frsize; t->QuadPart = 0; f->QuadPart = a->QuadPart; return 1; }

/* 파일 핸들 = fd + 1 */
static inline HANDLE CreateFileW(const wchar_t *p, DWORD acc, DWORD share, void *sa, DWORD disp, DWORD attr, void *t)
{
    char u[1100];
    int fd;
    (void)share; (void)sa; (void)attr; (void)t;
    upath(p, u);
    if (acc & GENERIC_WRITE) fd = open(u, O_WRONLY | O_CREAT | (disp == CREATE_ALWAYS ? O_TRUNC : 0), 0644);
    else fd = open(u, O_RDONLY);
    if (fd < 0) return INVALID_HANDLE_VALUE;
    /* 쓰는 중 흉내: 같은 이름 + ".lock" 이 있으면 공유 거부 */
    if (!(acc & GENERIC_WRITE) && !(share & FILE_SHARE_WRITE)) {
        char l[1110]; struct stat st;
        snprintf(l, sizeof(l), "%s.lock", u);
        if (!stat(l, &st)) { close(fd); return INVALID_HANDLE_VALUE; }
    }
    return (HANDLE)(intptr_t)(fd + 1);
}
static inline BOOL CloseHandle(HANDLE h) { intptr_t v = (intptr_t)h; if (v > 1) close((int)v - 1); return 1; }
static inline BOOL ReadFile(HANDLE h, void *b, DWORD n, DWORD *rd, void *o) { ssize_t r = read((int)(intptr_t)h - 1, b, n); (void)o; if (r < 0) { *rd = 0; return 0; } *rd = (DWORD)r; return 1; }
static inline BOOL WriteFile(HANDLE h, const void *b, DWORD n, DWORD *wr, void *o) { ssize_t r = write((int)(intptr_t)h - 1, b, n); (void)o; if (r < 0) { *wr = 0; return 0; } *wr = (DWORD)r; return 1; }
static inline DWORD GetFileSize(HANDLE h, DWORD *hi) { struct stat st; (void)hi; if (fstat((int)(intptr_t)h - 1, &st)) return 0xFFFFFFFF; return (DWORD)st.st_size; }
static inline BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER *s) { struct stat st; if (fstat((int)(intptr_t)h - 1, &st)) return 0; s->QuadPart = st.st_size; return 1; }

/* FindFirstFile: "dir\*" 또는 정확한 경로 */
typedef struct { DIR *d; char dir[1100]; int single; } FindH;
static inline int find_fill(FindH *f, const char *name, WIN32_FIND_DATAW *fd)
{
    char full[1200]; struct stat st;
    snprintf(full, sizeof(full), "%s/%s", f->dir, name);
    if (stat(full, &st)) return 0;
    memset(fd, 0, sizeof(*fd));
    fd->dwFileAttributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (!strcmp(name, "Storage Card")) fd->dwFileAttributes |= FILE_ATTRIBUTE_TEMPORARY;
    fd->nFileSizeLow = (DWORD)st.st_size;
    fd->ftLastWriteTime.dwLowDateTime = (DWORD)(st.st_mtim.tv_sec * 1000 + st.st_mtim.tv_nsec / 1000000);
    mbstowcs(fd->cFileName, name, MAX_PATH);
    return 1;
}
static inline BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW *fd)
{
    FindH *f = (FindH *)h; struct dirent *e;
    if (f->single) return 0;
    while ((e = readdir(f->d))) if (find_fill(f, e->d_name, fd)) return 1;
    return 0;
}
static inline HANDLE FindFirstFileW(const wchar_t *p, WIN32_FIND_DATAW *fd)
{
    char u[1100], *sl;
    FindH *f = (FindH *)calloc(1, sizeof(FindH));
    upath(p, u);
    sl = strrchr(u, '/');
    if (sl && !strcmp(sl, "/*")) {
        *sl = 0;
        strcpy(f->dir, u[0] ? u : "/");
        f->d = opendir(f->dir);
        if (!f->d || !FindNextFileW((HANDLE)f, fd)) { if (f->d) closedir(f->d); free(f); return INVALID_HANDLE_VALUE; }
        return (HANDLE)f;
    }
    f->single = 1;
    if (sl) { *sl = 0; strcpy(f->dir, u); } else strcpy(f->dir, ".");
    if (!find_fill(f, sl ? sl + 1 : u, fd)) { free(f); return INVALID_HANDLE_VALUE; }
    return (HANDLE)f;
}
static inline BOOL FindClose(HANDLE h) { FindH *f = (FindH *)h; if (f->d) closedir(f->d); free(f); return 1; }
#endif
#ifndef SHIM_GHBN
#define SHIM_GHBN
/* 시험 환경에서는 자기 주소를 SHIM_MYIP 로 */
static inline struct hostent *shim_ghbn(const char *h)
{
    static struct hostent he; static char *lst[2]; static struct in_addr a;
    const char *e = getenv("SHIM_MYIP");
    if (!e) return gethostbyname(h);
    a.s_addr = inet_addr(e); lst[0] = (char *)&a; lst[1] = 0;
    he.h_addr_list = lst; he.h_length = 4; he.h_addrtype = AF_INET;
    return &he;
}
#define gethostbyname shim_ghbn
#endif
#ifndef SHIM_BIND
#define SHIM_BIND
/* 리눅스는 TIME_WAIT 때문에 다시 켤 때 bind 실패 → 시험에서만 재사용 허용 (Windows 는 기본 동작이 이와 같음) */
static inline int shim_bind(int s, const struct sockaddr *a, socklen_t l) { int one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)); return bind(s, a, l); }
#define bind shim_bind
#endif
