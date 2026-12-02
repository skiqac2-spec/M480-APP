/* 리눅스 화면 미리보기용: main.c 가 쓰는 Win32 함수를 cairo / 빈 함수로 흉내 (M480Poker 방식) */
#ifndef SHIM_WIN_H
#define SHIM_WIN_H
#include <cairo.h>
#include <wchar.h>
#include <wctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

typedef unsigned int DWORD, COLORREF, UINT;
typedef unsigned short WORD;
typedef unsigned char BYTE;
typedef int BOOL, LONG;
typedef long LRESULT, LPARAM, LONG_PTR;
typedef unsigned long WPARAM, ULONG_PTR, DWORD_PTR, ULONG;
typedef void *PVOID, *LPVOID, *HMODULE, *HINSTANCE, *HKEY, *FARPROC;
typedef wchar_t *LPWSTR;
typedef const wchar_t *LPCWSTR;
typedef char *LPSTR;
typedef struct { long left, top, right, bottom; } RECT;
typedef struct { long x, y; } POINT;
#define MAX_PATH 260
#define WINAPI
#define CALLBACK
#define TRUE 1
#define FALSE 0
#define RGB(r, g, b) ((COLORREF)((r) | ((g) << 8) | ((b) << 16)))
#define GetRValue(c) ((c) & 255)
#define GetGValue(c) (((c) >> 8) & 255)
#define GetBValue(c) (((c) >> 16) & 255)
#define LOWORD(l) ((WORD)((l) & 0xFFFF))
#define HIWORD(l) ((WORD)(((l) >> 16) & 0xFFFF))
#define TRANSPARENT 1
#define PS_SOLID 0
#define NULL_PEN 1
#define NULL_BRUSH 2
#define BLACK_BRUSH 3
#define CP_UTF8 65001

/* ---- GDI 객체 */
typedef struct GObj { int kind; COLORREF c; int w; int nul; int px; int bold; cairo_surface_t *s; } GObj;  /* 1 brush 2 pen 3 font 4 bitmap */
typedef GObj *HGDIOBJ, *HBRUSH, *HPEN, *HFONT, *HBITMAP;
typedef struct DCs { cairo_t *cr; HBRUSH br; HPEN pen; HFONT font; COLORREF tc; HBITMAP bmp; } *HDC;
typedef void *HANDLE, *HWND, *HWAVEOUT;
static GObj shim_nullpen = { 2, 0, 0, 1, 0, 0, 0 }, shim_nullbr = { 1, 0, 0, 1, 0, 0, 0 }, shim_blackbr = { 1, 0, 0, 0, 0, 0, 0 };
static HBRUSH CreateSolidBrush(COLORREF c) { GObj *o = calloc(1, sizeof(GObj)); o->kind = 1; o->c = c; return o; }
static HPEN CreatePen(int st, int w, COLORREF c) { GObj *o = calloc(1, sizeof(GObj)); (void)st; o->kind = 2; o->c = c; o->w = w; return o; }
static HGDIOBJ GetStockObject(int i) { return i == NULL_PEN ? &shim_nullpen : i == NULL_BRUSH ? &shim_nullbr : &shim_blackbr; }
static void DeleteObject(void *p)
{
    GObj *o = (GObj *)p;
    if (o == &shim_nullpen || o == &shim_nullbr || o == &shim_blackbr || !o) return;
    if (o->kind == 3 || o->kind == 4) return;   /* 글꼴·비트맵은 미리보기 동안 유지 */
    free(o);
}
static void *SelectObject(HDC dc, void *p)
{
    GObj *o = (GObj *)p;
    HGDIOBJ old;
    if (!o) return NULL;
    if (o->kind == 1) { old = dc->br; dc->br = o; }
    else if (o->kind == 2) { old = dc->pen; dc->pen = o; }
    else if (o->kind == 4) { old = dc->bmp; dc->bmp = o; if (dc->cr) cairo_destroy(dc->cr); dc->cr = cairo_create(o->s); cairo_set_antialias(dc->cr, CAIRO_ANTIALIAS_NONE); }
    else { old = dc->font; dc->font = o; }
    return old;
}
static void shim_col(cairo_t *cr, COLORREF c) { cairo_set_source_rgb(cr, (c & 255) / 255.0, ((c >> 8) & 255) / 255.0, ((c >> 16) & 255) / 255.0); }
static void shim_fillstroke(HDC dc)
{
    if (dc->br && !dc->br->nul) { shim_col(dc->cr, dc->br->c); cairo_fill_preserve(dc->cr); }
    if (dc->pen && !dc->pen->nul) { shim_col(dc->cr, dc->pen->c); cairo_set_line_width(dc->cr, dc->pen->w ? dc->pen->w : 1); cairo_stroke_preserve(dc->cr); }
    cairo_new_path(dc->cr);
}
static int FillRect(HDC dc, RECT *r, HBRUSH b) { shim_col(dc->cr, b->c); cairo_rectangle(dc->cr, r->left, r->top, r->right - r->left, r->bottom - r->top); cairo_fill(dc->cr); return 1; }
static int RoundRect(HDC dc, int x1, int y1, int x2, int y2, int ew, int eh)
{
    double r = ew / 2.0, x = x1, y = y1, w = x2 - x1 - 1, h = y2 - y1 - 1;
    cairo_t *cr = dc->cr;
    (void)eh;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -1.5708, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, 1.5708);
    cairo_arc(cr, x + r, y + h - r, r, 1.5708, 3.14159);
    cairo_arc(cr, x + r, y + r, r, 3.14159, 4.71239);
    cairo_close_path(cr);
    shim_fillstroke(dc);
    return 1;
}
static int Ellipse(HDC dc, int x1, int y1, int x2, int y2)
{
    cairo_t *cr = dc->cr;
    cairo_save(cr);
    cairo_translate(cr, (x1 + x2 - 1) / 2.0, (y1 + y2 - 1) / 2.0);
    cairo_scale(cr, (x2 - x1 - 1) / 2.0, (y2 - y1 - 1) / 2.0);
    cairo_arc(cr, 0, 0, 1, 0, 6.2832);
    cairo_restore(cr);
    shim_fillstroke(dc);
    return 1;
}
static int Polygon(HDC dc, POINT *p, int n)
{
    int i;
    cairo_move_to(dc->cr, p[0].x, p[0].y);
    for (i = 1; i < n; i++) cairo_line_to(dc->cr, p[i].x, p[i].y);
    cairo_close_path(dc->cr);
    shim_fillstroke(dc);
    return 1;
}
static int Polyline(HDC dc, POINT *p, int n)
{
    int i;
    shim_col(dc->cr, dc->pen->c);
    cairo_set_line_width(dc->cr, dc->pen->w ? dc->pen->w : 1);
    cairo_move_to(dc->cr, p[0].x + 0.5, p[0].y + 0.5);
    for (i = 1; i < n; i++) cairo_line_to(dc->cr, p[i].x + 0.5, p[i].y + 0.5);
    cairo_stroke(dc->cr);
    return 1;
}
static COLORREF SetPixel(HDC dc, int x, int y, COLORREF c) { shim_col(dc->cr, c); cairo_rectangle(dc->cr, x, y, 1, 1); cairo_fill(dc->cr); return c; }
static int SetBkMode(HDC dc, int m) { (void)dc; (void)m; return 1; }
static COLORREF SetTextColor(HDC dc, COLORREF c) { COLORREF o = dc->tc; dc->tc = c; return o; }

/* ---- 글꼴 / 글자 */
#define FW_BOLD 700
#define FW_NORMAL 400
#define DEFAULT_CHARSET 1
typedef struct { long lfHeight, lfWidth, lfEscapement, lfOrientation, lfWeight; BYTE lfItalic, lfUnderline, lfStrikeOut, lfCharSet, lfOutPrecision, lfClipPrecision, lfQuality, lfPitchAndFamily; wchar_t lfFaceName[32]; } LOGFONTW;
static HFONT CreateFontIndirectW(const LOGFONTW *lf) { GObj *o = calloc(1, sizeof(GObj)); o->kind = 3; o->px = lf->lfHeight < 0 ? -lf->lfHeight : lf->lfHeight; o->bold = lf->lfWeight >= 600; return o; }
static void shim_utf8(const wchar_t *s, int n, char *out)
{
    int i; char *o = out;
    for (i = 0; i < n; i++) {
        unsigned c = (unsigned)s[i];
        if (c < 0x80) *o++ = (char)c;
        else if (c < 0x800) { *o++ = (char)(0xC0 | (c >> 6)); *o++ = (char)(0x80 | (c & 63)); }
        else { *o++ = (char)(0xE0 | (c >> 12)); *o++ = (char)(0x80 | ((c >> 6) & 63)); *o++ = (char)(0x80 | (c & 63)); }
    }
    *o = 0;
}
static void shim_setfont(HDC dc)
{
    cairo_select_font_face(dc->cr, "NanumGothic", CAIRO_FONT_SLANT_NORMAL, dc->font && dc->font->bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(dc->cr, dc->font ? dc->font->px : 12);
}
static double shim_tw(HDC dc, const wchar_t *s, int n)
{
    char u[2048]; cairo_text_extents_t e;
    if (n <= 0) return 0;
    shim_utf8(s, n, u); shim_setfont(dc);
    cairo_text_extents(dc->cr, u, &e);
    return e.x_advance;
}
#define DT_LEFT 0
#define DT_CENTER 1
#define DT_RIGHT 2
#define DT_VCENTER 4
#define DT_WORDBREAK 0x10
#define DT_SINGLELINE 0x20
#define DT_CALCRECT 0x400
#define DT_NOPREFIX 0x800
#define DT_END_ELLIPSIS 0x8000
static void shim_line(HDC dc, const wchar_t *s, int n, RECT *r, double y, UINT fmt)
{
    wchar_t buf[512];
    char u[2048];
    double w, maxw = r->right - r->left, x;
    if (n > 500) n = 500;
    wmemcpy(buf, s, n);
    w = shim_tw(dc, buf, n);
    if (w > maxw && (fmt & DT_END_ELLIPSIS)) {
        while (n > 0 && shim_tw(dc, buf, n) + shim_tw(dc, L"...", 3) > maxw) n--;
        wcscpy(buf + n, L"...");
        n += 3;
        w = shim_tw(dc, buf, n);
    }
    x = r->left;
    if (fmt & DT_CENTER) x = r->left + (maxw - w) / 2;
    else if (fmt & DT_RIGHT) x = r->right - w;
    shim_utf8(buf, n, u);
    shim_setfont(dc);
    shim_col(dc->cr, dc->tc);
    cairo_save(dc->cr);
    cairo_rectangle(dc->cr, r->left, r->top, r->right - r->left, r->bottom - r->top);
    cairo_clip(dc->cr);
    cairo_move_to(dc->cr, x, y);
    cairo_show_text(dc->cr, u);
    cairo_restore(dc->cr);
}
static int DrawTextW(HDC dc, const wchar_t *s, int n, RECT *r, UINT fmt)
{
    double px = dc->font ? dc->font->px : 12, lh = px * 1.25;
    if (n < 0) n = (int)wcslen(s);
    if (fmt & DT_CALCRECT) {
        r->right = r->left + (long)(shim_tw(dc, s, n) + 0.5);
        r->bottom = r->top + (long)lh;
        return (int)lh;
    }
    if (fmt & DT_SINGLELINE || !(fmt & DT_WORDBREAK)) {
        double y = (fmt & DT_VCENTER) ? (r->top + r->bottom) / 2.0 + px * 0.36 : r->top + px * 0.9;
        shim_line(dc, s, n, r, y, fmt);
        return (int)lh;
    }
    {   /* 줄바꿈: 너비에 맞게 (공백 우선, 없으면 글자 단위) */
        int start = 0, lines = 0;
        double maxw = r->right - r->left;
        while (start < n) {
            int end = start, lastSp = -1;
            while (end < n && shim_tw(dc, s + start, end - start + 1) <= maxw) { if (s[end] == L' ') lastSp = end; end++; }
            if (end < n && lastSp > start) end = lastSp + 1;
            if (end == start) end = start + 1;
            if (r->top + (lines + 1) * lh > r->bottom + 1 && lines > 0) break;
            shim_line(dc, s + start, end - start, r, r->top + lines * lh + px * 0.9, fmt & ~DT_CENTER);
            lines++;
            start = end;
            while (start < n && s[start] == L' ') start++;
        }
        return (int)(lines * lh);
    }
}

/* ---- 비트맵 */
typedef struct { DWORD biSize; long biWidth, biHeight; WORD biPlanes, biBitCount; DWORD biCompression, biSizeImage; long biXPelsPerMeter, biYPelsPerMeter; DWORD biClrUsed, biClrImportant; } BITMAPINFOHEADER;
typedef struct { BITMAPINFOHEADER bmiHeader; DWORD bmiColors[3]; } BITMAPINFO;
#define BI_BITFIELDS 3
#define DIB_RGB_COLORS 0
#define SRCCOPY 0
static int g_shimStride;
static HBITMAP CreateDIBSection(HDC dc, const BITMAPINFO *bi, int u, void **bits, HANDLE h, DWORD o)
{
    GObj *b = calloc(1, sizeof(GObj));
    int w = bi->bmiHeader.biWidth, hh = bi->bmiHeader.biHeight < 0 ? -bi->bmiHeader.biHeight : bi->bmiHeader.biHeight;
    (void)dc; (void)u; (void)h; (void)o;
    b->kind = 4;
    b->s = cairo_image_surface_create(CAIRO_FORMAT_RGB16_565, w, hh);
    *bits = cairo_image_surface_get_data(b->s);
    g_shimStride = cairo_image_surface_get_stride(b->s);
    return b;
}
static HBITMAP CreateCompatibleBitmap(HDC dc, int w, int h) { BITMAPINFO bi; void *b; (void)dc; memset(&bi, 0, sizeof bi); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = h; return CreateDIBSection(NULL, &bi, 0, &b, NULL, 0); }
static HDC CreateCompatibleDC(HDC dc) { HDC d = calloc(1, sizeof(struct DCs)); (void)dc; return d; }
static int DeleteDC(HDC dc) { if (dc->cr) cairo_destroy(dc->cr); free(dc); return 1; }
static HBITMAP g_shimLast;
static int BitBlt(HDC d, int x, int y, int w, int h, HDC s, int sx, int sy, DWORD op) { (void)d; (void)x; (void)y; (void)w; (void)h; (void)sx; (void)sy; (void)op; if (s->bmp) { cairo_surface_flush(s->bmp->s); g_shimLast = s->bmp; } return 1; }

/* ---- 창·메시지 (미리보기에선 아무것도 안 함) */
typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef struct { UINT style; WNDPROC lpfnWndProc; int a, b; HINSTANCE hInstance; HANDLE hIcon, hCursor; HBRUSH hbrBackground; LPCWSTR lpszMenuName, lpszClassName; } WNDCLASSW;
typedef struct { HWND h; UINT message; WPARAM wParam; LPARAM lParam; } MSG;
typedef struct { HDC hdc; int e; RECT rc; } PAINTSTRUCT;
typedef struct { WORD wFormatTag, nChannels; DWORD nSamplesPerSec, nAvgBytesPerSec; WORD nBlockAlign, wBitsPerSample, cbSize; } WAVEFORMATEX;
typedef struct { LPSTR lpData; DWORD dwBufferLength, dwBytesRecorded; DWORD_PTR dwUser; DWORD dwFlags, dwLoops; void *lpNext; DWORD_PTR reserved; } WAVEHDR;
typedef struct { WORD wMid, wPid; UINT v; wchar_t szPname[32]; DWORD dwFormats; WORD wChannels, r; DWORD dwSupport; } WAVEOUTCAPS;
typedef int CRITICAL_SECTION;
#define WM_APP 0x8000
#define WM_CREATE 1
#define WM_DESTROY 2
#define WM_SIZE 5
#define WM_PAINT 15
#define WM_ERASEBKGND 20
#define WM_KEYDOWN 0x100
#define WM_TIMER 0x113
#define WM_MOUSEMOVE 0x200
#define WM_LBUTTONDOWN 0x201
#define WM_LBUTTONUP 0x202
#define VK_BACK 8
#define VK_RETURN 13
#define VK_ESCAPE 27
#define VK_LEFT 37
#define VK_UP 38
#define VK_RIGHT 39
#define VK_DOWN 40
#define VK_F1 0x70
#define VK_F2 0x71
#define WS_VISIBLE 0x10000000
#define WS_OVERLAPPED 0
#define WS_CAPTION 0
#define WS_SYSMENU 0
#define SPI_GETWORKAREA 48
#define LOGPIXELSY 90
#define WHDR_DONE 1
#define WHDR_PREPARED 2
#define WAVE_FORMAT_PCM 1
#define WAVE_MAPPER ((UINT)-1)
#define CALLBACK_EVENT 0x50000
#define MMSYSERR_NOERROR 0
#define THREAD_PRIORITY_NORMAL 0
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define INFINITE 0xFFFFFFFF
static DWORD GetTickCount(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (DWORD)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
static void Sleep(DWORD ms) { usleep(ms * 1000); }
static void InitializeCriticalSection(CRITICAL_SECTION *c) { (void)c; }
static void EnterCriticalSection(CRITICAL_SECTION *c) { (void)c; }
static void LeaveCriticalSection(CRITICAL_SECTION *c) { (void)c; }
static HANDLE CreateEventW(void *a, BOOL b, BOOL c, void *d) { (void)a; (void)b; (void)c; (void)d; return (HANDLE)1; }
static BOOL SetEvent(HANDLE h) { (void)h; return 1; }
static DWORD WaitForSingleObject(HANDLE h, DWORD ms) { (void)h; (void)ms; return 0; }
static DWORD WaitForMultipleObjects(DWORD n, HANDLE *h, BOOL a, DWORD ms) { (void)n; (void)h; (void)a; (void)ms; return 0; }
static HANDLE CreateThread(void *a, DWORD b, DWORD (*f)(LPVOID), LPVOID p, DWORD c, DWORD *id) { (void)a; (void)b; (void)f; (void)p; (void)c; (void)id; return NULL; }
static BOOL CloseHandle(HANDLE h) { (void)h; return 1; }
static HANDLE GetCurrentThread(void) { return NULL; }
static BOOL SetThreadPriority(HANDLE h, int p) { (void)h; (void)p; return 1; }
static HMODULE LoadLibraryW(LPCWSTR s) { (void)s; return NULL; }
#define GetProcAddressW(h, n) ((FARPROC)0)
static UINT waveOutGetNumDevs(void) { return 1; }
static UINT waveOutGetDevCaps(UINT i, WAVEOUTCAPS *c, UINT n) { (void)i; (void)n; wcscpy(c->szPname, L"Audio Output"); return 0; }
static UINT waveOutOpen(HWAVEOUT *h, UINT d, WAVEFORMATEX *f, DWORD_PTR cb, DWORD_PTR i, DWORD fl) { (void)d; (void)f; (void)cb; (void)i; (void)fl; *h = (HWAVEOUT)1; return 0; }
static UINT waveOutClose(HWAVEOUT h) { (void)h; return 0; }
static UINT waveOutReset(HWAVEOUT h) { (void)h; return 0; }
static UINT waveOutRestart(HWAVEOUT h) { (void)h; return 0; }
static UINT waveOutPrepareHeader(HWAVEOUT h, WAVEHDR *w, UINT n) { (void)h; (void)n; w->dwFlags |= WHDR_PREPARED; return 0; }
static UINT waveOutUnprepareHeader(HWAVEOUT h, WAVEHDR *w, UINT n) { (void)h; (void)w; (void)n; return 0; }
static UINT waveOutWrite(HWAVEOUT h, WAVEHDR *w, UINT n) { (void)h; (void)n; w->dwFlags |= WHDR_DONE; return 0; }
static int MultiByteToWideChar(UINT cp, DWORD f, const char *s, int n, wchar_t *o, int on)
{
    /* UTF-8 → wchar_t */
    int i = 0, k = 0;
    (void)cp; (void)f; (void)n;
    while (s[i] && k < on - 1) {
        unsigned c = (unsigned char)s[i];
        if (c < 0x80) { o[k++] = (wchar_t)c; i++; }
        else if ((c & 0xE0) == 0xC0) { o[k++] = (wchar_t)(((c & 31) << 6) | (s[i + 1] & 63)); i += 2; }
        else { o[k++] = (wchar_t)(((c & 15) << 12) | ((s[i + 1] & 63) << 6) | (s[i + 2] & 63)); i += 3; }
    }
    o[k] = 0;
    return k + 1;
}
static int wsprintfW(wchar_t *buf, const wchar_t *fmt, ...)
{
    wchar_t f2[256]; int i, j = 0, r; va_list ap;
    for (i = 0; fmt[i] && j < 250; i++) { f2[j++] = fmt[i]; if (fmt[i] == L'%' && fmt[i + 1] == L's') f2[j++] = L'l'; }
    f2[j] = 0;
    va_start(ap, fmt); r = vswprintf(buf, 256, f2, ap); va_end(ap);
    return r;
}
static int _snwprintf(wchar_t *buf, size_t n, const wchar_t *fmt, ...)
{
    wchar_t f2[256]; int i, j = 0, r; va_list ap;
    for (i = 0; fmt[i] && j < 250; i++) { f2[j++] = fmt[i]; if (fmt[i] == L'%' && fmt[i + 1] == L's') f2[j++] = L'l'; }
    f2[j] = 0;
    va_start(ap, fmt); r = vswprintf(buf, n, f2, ap); va_end(ap);
    return r;
}
static FILE *_wfopen(const wchar_t *p, const wchar_t *m) { (void)p; (void)m; return NULL; }   /* 미리보기에선 파일 안 씀 */
static DWORD GetModuleFileNameW(void *m, wchar_t *p, DWORD n) { (void)m; (void)n; wcscpy(p, L".\\M480Radio.exe"); return 15; }
static HWND FindWindowW(LPCWSTR a, LPCWSTR b) { (void)a; (void)b; return NULL; }
static BOOL SetForegroundWindow(HWND h) { (void)h; return 1; }
static BOOL PostMessageW(HWND h, UINT m, WPARAM w, LPARAM l) { (void)h; (void)m; (void)w; (void)l; return 1; }
static BOOL InvalidateRect(HWND h, const RECT *r, BOOL e) { (void)h; (void)r; (void)e; return 1; }
static UINT SetTimer(HWND h, UINT i, UINT ms, void *f) { (void)h; (void)ms; (void)f; return i; }
static BOOL KillTimer(HWND h, UINT i) { (void)h; (void)i; return 1; }
static HWND SetCapture(HWND h) { return h; }
static BOOL ReleaseCapture(void) { return 1; }
static BOOL PtInRect(const RECT *r, POINT p) { return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom; }
static BOOL InflateRect(RECT *r, int dx, int dy) { r->left -= dx; r->right += dx; r->top -= dy; r->bottom += dy; return 1; }
static BOOL SetRect(RECT *r, int a, int b, int c, int d) { r->left = a; r->top = b; r->right = c; r->bottom = d; return 1; }
static LRESULT DefWindowProcW(HWND h, UINT m, WPARAM w, LPARAM l) { (void)h; (void)m; (void)w; (void)l; return 0; }
static void PostQuitMessage(int c) { (void)c; }
static HDC BeginPaint(HWND h, PAINTSTRUCT *p) { (void)h; (void)p; return NULL; }
static BOOL EndPaint(HWND h, PAINTSTRUCT *p) { (void)h; (void)p; return 1; }
static HDC GetDC(HWND h) { (void)h; return NULL; }
static int ReleaseDC(HWND h, HDC d) { (void)h; (void)d; return 1; }
static int GetDeviceCaps(HDC d, int i) { (void)d; (void)i; return 96; }
static int RegisterClassW(const WNDCLASSW *w) { (void)w; return 1; }
static BOOL SystemParametersInfoW(UINT a, UINT b, void *p, UINT c) { RECT *r = (RECT *)p; (void)a; (void)b; (void)c; r->left = 0; r->top = 0; r->right = 320; r->bottom = 294; return 1; }
static HWND CreateWindowW(LPCWSTR a, LPCWSTR b, DWORD c, int x, int y, int w, int h, HWND p, void *m, HINSTANCE i, void *l) { (void)a; (void)b; (void)c; (void)x; (void)y; (void)w; (void)h; (void)p; (void)m; (void)i; (void)l; return (HWND)1; }
static BOOL ShowWindow(HWND h, int s) { (void)h; (void)s; return 1; }
static BOOL UpdateWindow(HWND h) { (void)h; return 1; }
static BOOL GetMessageW(MSG *m, HWND h, UINT a, UINT b) { (void)m; (void)h; (void)a; (void)b; return 0; }
static BOOL TranslateMessage(const MSG *m) { (void)m; return 1; }
static LRESULT DispatchMessageW(const MSG *m) { (void)m; return 0; }
static BOOL DestroyWindow(HWND h) { (void)h; return 1; }
static BOOL IsWindowVisible(HWND h) { (void)h; return 1; }
#define _wcsicmp wcscasecmp
#endif
