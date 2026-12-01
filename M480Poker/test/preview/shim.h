/* 리눅스에서 화면 미리보기용: poker.c 가 쓰는 GDI 함수만 cairo 로 흉내 */
#ifndef SHIM_H
#define SHIM_H
#include <cairo.h>
#include <wchar.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

typedef unsigned int DWORD, COLORREF, UINT;
typedef int BOOL;
typedef struct { long left, top, right, bottom; } RECT;
typedef struct { long x, y; } POINT;
typedef struct { long cx, cy; } SIZE;
#define MAX_PATH 260
#define WINAPI
#define RGB(r, g, b) ((COLORREF)((r) | ((g) << 8) | ((b) << 16)))
#define TRANSPARENT 1
#define PS_SOLID 0
#define NULL_PEN 1
#define NULL_BRUSH 2
#define BLACK_BRUSH 3

typedef struct GObj { int kind; COLORREF c; int w; int nul; int px; int bold; } GObj;   /* kind 1 brush 2 pen 3 font */
typedef GObj *HGDIOBJ, *HBRUSH, *HPEN, *HFONT;
typedef struct DCs { cairo_t *cr; HBRUSH br; HPEN pen; HFONT font; COLORREF tc; double cx, cy; } *HDC;
typedef void *HANDLE, *HWND, *HBITMAP;
#define INVALID_HANDLE_VALUE ((HANDLE)0)

static GObj shim_nullpen = { 2, 0, 0, 1, 0, 0 }, shim_nullbr = { 1, 0, 0, 1, 0, 0 }, shim_blackbr = { 1, 0, 0, 0, 0, 0 };
static HBRUSH CreateSolidBrush(COLORREF c) { GObj *o = calloc(1, sizeof(GObj)); o->kind = 1; o->c = c; return o; }
static HPEN CreatePen(int st, int w, COLORREF c) { GObj *o = calloc(1, sizeof(GObj)); (void)st; o->kind = 2; o->c = c; o->w = w; return o; }
static HFONT shim_font(int px, int bold) { GObj *o = calloc(1, sizeof(GObj)); o->kind = 3; o->px = px; o->bold = bold; return o; }
static HGDIOBJ GetStockObject(int i) { return i == NULL_PEN ? &shim_nullpen : i == NULL_BRUSH ? &shim_nullbr : &shim_blackbr; }
static void DeleteObject(HGDIOBJ o) { if (o != &shim_nullpen && o != &shim_nullbr && o != &shim_blackbr) free(o); }
static HGDIOBJ SelectObject(HDC dc, HGDIOBJ o)
{
    HGDIOBJ old;
    if (o->kind == 1) { old = dc->br; dc->br = o; }
    else if (o->kind == 2) { old = dc->pen; dc->pen = o; }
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
static void FillRect(HDC dc, RECT *r, HBRUSH b) { shim_col(dc->cr, b->c); cairo_rectangle(dc->cr, r->left, r->top, r->right - r->left, r->bottom - r->top); cairo_fill(dc->cr); }
static void RoundRect(HDC dc, int x1, int y1, int x2, int y2, int ew, int eh)
{
    double r = ew / 2.0, x = x1 + 0.5, y = y1 + 0.5, w = x2 - x1 - 1, h = y2 - y1 - 1;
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
}
static void Ellipse(HDC dc, int x1, int y1, int x2, int y2)
{
    cairo_t *cr = dc->cr;
    cairo_save(cr);
    cairo_translate(cr, (x1 + x2) / 2.0, (y1 + y2) / 2.0);
    cairo_scale(cr, (x2 - x1) / 2.0, (y2 - y1) / 2.0);
    cairo_arc(cr, 0, 0, 1, 0, 6.2832);
    cairo_restore(cr);
    shim_fillstroke(dc);
}
static void Polygon(HDC dc, POINT *p, int n)
{
    int i;
    cairo_move_to(dc->cr, p[0].x, p[0].y);
    for (i = 1; i < n; i++) cairo_line_to(dc->cr, p[i].x, p[i].y);
    cairo_close_path(dc->cr);
    shim_fillstroke(dc);
}
static void MoveToEx(HDC dc, int x, int y, void *o) { (void)o; dc->cx = x; dc->cy = y; }
static void LineTo(HDC dc, int x, int y)
{
    shim_col(dc->cr, dc->pen->c); cairo_set_line_width(dc->cr, 1);
    cairo_move_to(dc->cr, dc->cx + 0.5, dc->cy + 0.5); cairo_line_to(dc->cr, x + 0.5, y + 0.5); cairo_stroke(dc->cr);
    dc->cx = x; dc->cy = y;
}
static void SetBkMode(HDC dc, int m) { (void)dc; (void)m; }
static void SetTextColor(HDC dc, COLORREF c) { dc->tc = c; }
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
    cairo_select_font_face(dc->cr, "Noto Sans CJK KR", CAIRO_FONT_SLANT_NORMAL, dc->font->bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(dc->cr, dc->font->px);
}
static void GetTextExtentPoint32W(HDC dc, const wchar_t *s, int n, SIZE *sz)
{
    char u[1024]; cairo_text_extents_t e;
    shim_utf8(s, n, u); shim_setfont(dc);
    cairo_text_extents(dc->cr, u, &e);
    sz->cx = (long)(e.x_advance + 0.5); sz->cy = dc->font->px;
}
static void ExtTextOutW(HDC dc, int x, int y, int fl, void *r, const wchar_t *s, int n, void *dx)
{
    char u[1024]; cairo_font_extents_t fe;
    (void)fl; (void)r; (void)dx;
    shim_utf8(s, n, u); shim_setfont(dc);
    cairo_font_extents(dc->cr, &fe);
    shim_col(dc->cr, dc->tc);
    cairo_move_to(dc->cr, x, y + dc->font->px * 0.88);
    cairo_show_text(dc->cr, u);
}
static DWORD GetTickCount(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (DWORD)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
static int wsprintfW(wchar_t *buf, const wchar_t *fmt, ...)
{
    /* Win32 의 %s(와이드) -> %ls */
    wchar_t f2[256]; int i, j = 0, r; va_list ap;
    for (i = 0; fmt[i] && j < 250; i++) { f2[j++] = fmt[i]; if (fmt[i] == L'%' && fmt[i + 1] == L's') f2[j++] = L'l'; }
    f2[j] = 0;
    va_start(ap, fmt); r = vswprintf(buf, 256, f2, ap); va_end(ap);
    return r;
}
/* 파일: 설정 저장/불러오기는 미리보기에서 하지 않음 */
#define GENERIC_READ 1
#define GENERIC_WRITE 2
#define FILE_SHARE_READ 1
#define OPEN_EXISTING 3
#define CREATE_ALWAYS 2
#define FILE_ATTRIBUTE_NORMAL 0
static HANDLE CreateFileW(const wchar_t *p, int a, int b, void *c, int d, int e, void *f) { (void)p; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; return INVALID_HANDLE_VALUE; }
static BOOL ReadFile(HANDLE f, void *b, DWORD n, DWORD *r, void *o) { (void)f; (void)b; (void)n; (void)o; *r = 0; return 0; }
static BOOL WriteFile(HANDLE f, const void *b, DWORD n, DWORD *w, void *o) { (void)f; (void)b; (void)n; (void)o; *w = 0; return 0; }
static void CloseHandle(HANDLE h) { (void)h; }
static DWORD GetModuleFileNameW(void *m, wchar_t *p, DWORD n) { (void)m; (void)n; wcscpy(p, L".\\poker.exe"); return 11; }
#endif
