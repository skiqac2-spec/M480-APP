/*
 * M480Cap - SCH-M480(WM6.1)용 화면 캡처 · 화면 녹화
 *
 *  - 화면 캡처: PNG(선명) 또는 JPG(작게). 바로 / 3·5·10초 뒤
 *  - 화면 녹화: MJPEG AVI (절반/원본 크기, 초당 5·10·15장), 마이크 소리 선택
 *    제때 못 찍은 장면은 빈 조각으로 채워 시간이 정확히 맞음
 *  - 떠 있는 단추: 다른 앱 위에 항상 떠 있음 (위 = 캡처, 아래 = 녹화/끝내기, 끌어서 옮기기,
 *    길게 누르면 앱 화면)
 *  - 하드웨어 단추 지정: 캡처 키 / 녹화 키
 *  - 갤러리: 찍은 사진 보기, 녹화 영상 재생(소리 포함), 지우기
 *
 * 저장 위치: 저장 카드\M480Cap  (없으면 \My Documents\M480Cap)
 */
#include <windows.h>
#include <mmsystem.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jpeg.h"
#include "avi.h"
#include "png.h"
#include "hookshm.h"

#define APP_CLASS   L"M480CapWnd"
#define FLOAT_CLASS L"M480CapFloat"
#define TOAST_CLASS L"M480CapToast"
#define APP_TITLE   L"캡처·녹화"
#define APP_VER     L"1.5"

#define WM_SHOWME   (WM_APP + 1)
#define WM_RECDONE  (WM_APP + 2)

#define T_UI     1   /* 녹화 중 화면 갱신 */
#define T_SHOT   2   /* 캡처 카운트다운 */
#define T_SHOT2  3   /* 실제 캡처 */
#define T_TOAST  4
#define T_PLAY   5   /* 영상 재생 */
#define T_LONG   6   /* 떠 있는 단추 길게 누르기 */
#define T_RECGO  7   /* 녹화 시작 대기 */
#define T_SIP    8
#define T_FG     9   /* 앞에 있는 앱 기억 */

#ifndef WS_EX_NOACTIVATE
#define WS_EX_NOACTIVATE 0x08000000L
#endif

#define HK_SHOT 0x5101
#define HK_REC  0x5102

#ifndef VK_TSOFT1
#define VK_TSOFT1 VK_F1
#define VK_TSOFT2 VK_F2
#endif

/* 색 (M480 앱들과 같은 어두운 테마) */
#define C_BG      RGB(12, 12, 14)
#define C_CARD    RGB(30, 30, 34)
#define C_PRESS   RGB(58, 58, 66)
#define C_TEXT    RGB(246, 246, 248)
#define C_SUB     RGB(150, 150, 158)
#define C_DIM     RGB(90, 90, 98)
#define C_SEP     RGB(48, 48, 54)
#define C_ACCENT  RGB(255, 112, 84)
#define C_OK      RGB(90, 210, 120)
#define C_WARN    RGB(255, 196, 60)
#define C_BAD     RGB(240, 70, 70)
#define C_REC     RGB(232, 48, 48)
#define C_LINE    RGB(110, 180, 255)

/* ------------------------------------------------------------------ */
/* CE 함수 (coredll / aygshell / ole32 에서 직접)                        */
/* ------------------------------------------------------------------ */
typedef BOOL (WINAPI *PFN_FullScreen)(HWND, DWORD);
typedef BOOL (WINAPI *PFN_Unreg)(UINT, UINT);
typedef BOOL (WINAPI *PFN_AllKeys)(BOOL);
typedef void (WINAPI *PFN_Idle)(void);
typedef HRESULT (WINAPI *PFN_CoInit)(LPVOID, DWORD);
typedef HRESULT (WINAPI *PFN_CoCreate)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
static PFN_FullScreen pFullScreen;
static PFN_Unreg pUnreg;
static PFN_AllKeys pAllKeys;
static PFN_Idle pIdle;
static PFN_CoInit pCoInit;
static PFN_CoCreate pCoCreate;

static void load_funcs(void)
{
    HMODULE h = LoadLibraryW(L"coredll.dll");
    if (h) {
        pUnreg = (PFN_Unreg)GetProcAddressW(h, L"UnregisterFunc1");
        pAllKeys = (PFN_AllKeys)GetProcAddressW(h, L"AllKeys");
        pIdle = (PFN_Idle)GetProcAddressW(h, L"SystemIdleTimerReset");
    }
    h = LoadLibraryW(L"aygshell.dll");
    if (h) pFullScreen = (PFN_FullScreen)GetProcAddressW(h, L"SHFullScreen");
    h = LoadLibraryW(L"ole32.dll");
    if (h) {
        pCoInit = (PFN_CoInit)GetProcAddressW(h, L"CoInitializeEx");
        pCoCreate = (PFN_CoCreate)GetProcAddressW(h, L"CoCreateInstance");
    }
}
static void keep_awake(void) { if (pIdle) pIdle(); }

/* ------------------------------------------------------------------ */
/* 이미지 해독 (WM 내장 Imaging API, C 에서 쓰려고 함수표를 직접 선언)   */
/* ------------------------------------------------------------------ */
typedef struct IImg IImg;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IImg *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IImg *);
    ULONG (STDMETHODCALLTYPE *Release)(IImg *);
    HRESULT (STDMETHODCALLTYPE *GetPhysicalDimension)(IImg *, SIZE *);
    HRESULT (STDMETHODCALLTYPE *GetImageInfo)(IImg *, void *);
    HRESULT (STDMETHODCALLTYPE *SetImageFlags)(IImg *, UINT);
    HRESULT (STDMETHODCALLTYPE *Draw)(IImg *, HDC, const RECT *, const RECT *);
} IImgVtbl;
struct IImg { const IImgVtbl *v; };

typedef struct IFac IFac;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IFac *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IFac *);
    ULONG (STDMETHODCALLTYPE *Release)(IFac *);
    HRESULT (STDMETHODCALLTYPE *CreateImageFromStream)(IFac *, void *, IImg **);
    HRESULT (STDMETHODCALLTYPE *CreateImageFromFile)(IFac *, const WCHAR *, IImg **);
    HRESULT (STDMETHODCALLTYPE *CreateImageFromBuffer)(IFac *, const void *, UINT, int, IImg **);
} IFacVtbl;
struct IFac { const IFacVtbl *v; };

static const GUID CLSID_ImgFac = {0x327abda8, 0x072b, 0x11d3, {0x9d, 0x7b, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
static const GUID IID_ImgFac   = {0x327abda7, 0x072b, 0x11d3, {0x9d, 0x7b, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
static IFac *g_fac;
static int g_facTried;

static IFac *factory(void)
{
    if (g_fac || g_facTried) return g_fac;
    g_facTried = 1;
    if (!pCoInit || !pCoCreate) return NULL;
    pCoInit(NULL, 0);
    if (pCoCreate(&CLSID_ImgFac, NULL, 1 /* CLSCTX_INPROC_SERVER */, &IID_ImgFac, (void **)&g_fac) != S_OK)
        g_fac = NULL;
    return g_fac;
}

/* ------------------------------------------------------------------ */
/* 설정                                                                */
/* ------------------------------------------------------------------ */
typedef struct {
    int fmt;        /* 0 PNG, 1 JPG */
    int delay;      /* 0..3 → 0,3,5,10초 */
    int size;       /* 0 절반, 1 원본 */
    int fps;        /* 0..2 → 5,10,15 */
    int qual;       /* 0 보통, 1 높음 */
    int mic;        /* 녹음할 소리: 0 안 함, 1 마이크, 2 앱(게임) 소리 */
    int fl_on;      /* 떠 있는 단추 */
    int fl_hide;    /* 녹화 시작하면 자동으로 접기 */
    int fl_x, fl_y;
    int fl_col;     /* 접힘 */
    int fl_side;    /* 1 오른쪽, 0 왼쪽 */
    int key_shot, key_rec;
    int sscale;     /* 사진 크기: 0 원본, 1 2배, 2 3배 (점을 그대로 키움) */
    wchar_t dir[MAX_PATH];   /* 사용자가 고른 저장 폴더 (비면 자동) */
} Settings;
static Settings g_set = {0, 0, 0, 1, 0, 2, 1, 1, -1, -1, 0, 1, 0, 0, 0, L""};
static const int DELAYS[4] = {0, 3, 5, 10};
static const int FPSS[3] = {5, 10, 15};

/* 전역 */
static HWND g_hwnd, g_float, g_toastW;
static HINSTANCE g_inst;
static wchar_t g_exeDir[MAX_PATH], g_iniPath[MAX_PATH], g_dir[MAX_PATH];
static int g_scale = 1;
#define S(x) ((x) * g_scale)
static int W, H;
static HDC g_dc;
static HFONT fHuge, fBig, fHead, fBold, fNorm, fSmall;
static HWND g_sipHidden;

enum { SCR_MAIN, SCR_SET, SCR_GAL, SCR_VIEW, SCR_DIR, SCR_LOG };
static int g_scr = SCR_MAIN;
static int g_scroll, g_contentH, g_scroll0, g_downY, g_dragged;
static int g_down = -1;
static int g_assign;          /* 0, 1 캡처 키 지정 중, 2 녹화 키 */
static DWORD g_delArm;

typedef struct { RECT r; int id; } Hit;
static Hit g_hit[64];
static int g_hitN;

static wchar_t g_toast[120];

/* 버튼 번호 */
enum {
    B_SHOT = 1, B_REC, B_FLOAT, B_GAL, B_SET, B_HIDE, B_QUIT, B_BACK,
    B_S_FMT, B_S_DELAY, B_S_SIZE, B_S_FPS, B_S_QUAL, B_S_MIC, B_S_FLHIDE, B_S_KSHOT, B_S_KREC,
    B_G_REFRESH, B_V_PREV, B_V_NEXT, B_V_DEL, B_V_PLAY, B_V_BAR,
    B_S_DIR, B_D_UP, B_D_NEW, B_D_OK, B_S_SCALE, B_S_LOG, B_L_CLEAR,
    B_ITEM = 100, B_DIR = 1000
};

static void redraw(void) { if (g_hwnd) InvalidateRect(g_hwnd, NULL, FALSE); }
static void float_redraw(void) { if (g_float) InvalidateRect(g_float, NULL, FALSE); }

/* ------------------------------------------------------------------ */
/* 설정 파일 (exe 폴더의 M480Cap.ini, 영문 key=value)                    */
/* ------------------------------------------------------------------ */
static void save_settings(void)
{
    int i;
    FILE *f = _wfopen(g_iniPath, L"wb");
    if (!f) return;
    fprintf(f, "fmt=%d\r\ndelay=%d\r\nsize=%d\r\nfps=%d\r\nqual=%d\r\nsound=%d\r\nfloat=%d\r\nfloat_hide=%d\r\n"
               "float_x=%d\r\nfloat_y=%d\r\nfloat_col=%d\r\nfloat_side=%d\r\nkey_shot=%d\r\nkey_rec=%d\r\n",
            g_set.fmt, g_set.delay, g_set.size, g_set.fps, g_set.qual, g_set.mic, g_set.fl_on, g_set.fl_hide,
            g_set.fl_x, g_set.fl_y, g_set.fl_col, g_set.fl_side, g_set.key_shot, g_set.key_rec);
    /* 폴더 경로는 한글이 있을 수 있어 UTF-16 글자를 16진수로 */
    fprintf(f, "shot_scale=%d\r\n", g_set.sscale);
    fprintf(f, "dir=");
    for (i = 0; g_set.dir[i]; i++) fprintf(f, "%04X", (unsigned)g_set.dir[i]);
    fprintf(f, "\r\n");
    fclose(f);
}

static void load_settings(void)
{
    char line[MAX_PATH * 4 + 16];
    int got_sound = 0;
    FILE *f = _wfopen(g_iniPath, L"rb");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        char *e = strchr(line, '=');
        int v;
        if (!e) continue;
        *e = 0; v = atoi(e + 1);
        if (!strcmp(line, "fmt")) g_set.fmt = v & 1;
        else if (!strcmp(line, "delay")) g_set.delay = v >= 0 && v < 4 ? v : 0;
        else if (!strcmp(line, "size")) g_set.size = v & 1;
        else if (!strcmp(line, "fps")) g_set.fps = v >= 0 && v < 3 ? v : 1;
        else if (!strcmp(line, "qual")) g_set.qual = v & 1;
        else if (!strcmp(line, "mic")) { if (!got_sound) g_set.mic = (v & 1) ? 1 : 2; }
        else if (!strcmp(line, "sound")) { g_set.mic = v >= 0 && v <= 2 ? v : 2; got_sound = 1; }
        else if (!strcmp(line, "float")) g_set.fl_on = v & 1;
        else if (!strcmp(line, "float_hide")) g_set.fl_hide = v & 1;
        else if (!strcmp(line, "float_x")) g_set.fl_x = v;
        else if (!strcmp(line, "float_y")) g_set.fl_y = v;
        else if (!strcmp(line, "shot_scale")) g_set.sscale = v >= 0 && v <= 2 ? v : 0;
        else if (!strcmp(line, "float_col")) g_set.fl_col = v & 1;
        else if (!strcmp(line, "float_side")) g_set.fl_side = v & 1;
        else if (!strcmp(line, "dir")) {
            const char *p = e + 1;
            int n = 0;
            while (n < MAX_PATH - 1 && p[0] && p[1] && p[2] && p[3] && p[0] != '\r' && p[0] != '\n') {
                char hx[5];
                memcpy(hx, p, 4); hx[4] = 0;
                g_set.dir[n++] = (wchar_t)strtoul(hx, NULL, 16);
                p += 4;
            }
            g_set.dir[n] = 0;
        }
        else if (!strcmp(line, "key_shot")) g_set.key_shot = v & 0xFF;
        else if (!strcmp(line, "key_rec")) g_set.key_rec = v & 0xFF;
    }
    fclose(f);
}

/* ------------------------------------------------------------------ */
/* 저장 폴더                                                            */
/* ------------------------------------------------------------------ */
static int is_dir(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != 0xFFFFFFFF && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static void find_dir(void)
{
    WIN32_FIND_DATAW fd;
    HANDLE h;
    g_dir[0] = 0;
    if (g_set.dir[0] && is_dir(g_set.dir)) { wcscpy(g_dir, g_set.dir); return; }
    h = FindFirstFileW(L"\\*", &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                (fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY)) {
                _snwprintf(g_dir, MAX_PATH, L"\\%s\\M480Cap", fd.cFileName);
                break;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
#ifdef PREVIEW_W
    wcscpy(g_dir, L"Z:\\tmp\\M480Cap");
#endif
    if (!g_dir[0]) wcscpy(g_dir, L"\\My Documents\\M480Cap");
    CreateDirectoryW(g_dir, NULL);
}

static void make_name(wchar_t *out, const wchar_t *prefix, const wchar_t *ext)
{
    SYSTEMTIME t;
    int n = 0;
    GetLocalTime(&t);
    for (;;) {
        if (n == 0)
            _snwprintf(out, MAX_PATH, L"%s\\%s_%04d%02d%02d_%02d%02d%02d.%s", g_dir, prefix,
                       t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, ext);
        else
            _snwprintf(out, MAX_PATH, L"%s\\%s_%04d%02d%02d_%02d%02d%02d_%d.%s", g_dir, prefix,
                       t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, n, ext);
        if (GetFileAttributesW(out) == 0xFFFFFFFF) return;
        n++;
    }
}

static const wchar_t *base_name(const wchar_t *p)
{
    const wchar_t *s = wcsrchr(p, L'\\');
    return s ? s + 1 : p;
}

static void free_space_text(wchar_t *out, int n)
{
    ULARGE_INTEGER a, t, f;
    if (GetDiskFreeSpaceExW(g_dir, &a, &t, &f)) {
        unsigned int mb = (unsigned int)(a.QuadPart / (1024 * 1024));
        if (mb >= 1024) _snwprintf(out, n, L"%u.%uGB", mb / 1024, (mb % 1024) * 10 / 1024);
        else _snwprintf(out, n, L"%uMB", mb);
    } else wcscpy(out, L"?");
}

static void size_text(wchar_t *out, int n, DWORD bytes)
{
    if (bytes >= 1024 * 1024) _snwprintf(out, n, L"%lu.%luMB", (unsigned long)(bytes >> 20),
                                         (unsigned long)((bytes & 0xFFFFF) * 10 >> 20));
    else _snwprintf(out, n, L"%luKB", (unsigned long)((bytes + 1023) >> 10));
}

/* ------------------------------------------------------------------ */
/* 화면 잡기 (RGB565 DIB 로 BitBlt)                                      */
/* ------------------------------------------------------------------ */
typedef struct {
    HDC dc;
    HBITMAP bmp, old;
    unsigned short *px;
    int w, h, stride;   /* stride: 점 단위 */
} Grab;

static int grab_init(Grab *g)
{
    struct { BITMAPINFOHEADER h; DWORD m[3]; } bi;
    HDC sdc;
    void *bits = NULL;
    memset(g, 0, sizeof(*g));
    g->w = GetSystemMetrics(SM_CXSCREEN);
    g->h = GetSystemMetrics(SM_CYSCREEN);
    if (g->w < 16 || g->h < 16) return 0;
    g->stride = (g->w + 1) & ~1;
    memset(&bi, 0, sizeof(bi));
    bi.h.biSize = sizeof(BITMAPINFOHEADER);
    bi.h.biWidth = g->w;
    bi.h.biHeight = -g->h;             /* 위에서 아래로 */
    bi.h.biPlanes = 1;
    bi.h.biBitCount = 16;
    bi.h.biCompression = BI_BITFIELDS;
    bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
    sdc = GetDC(NULL);
    g->dc = CreateCompatibleDC(sdc);
    g->bmp = CreateDIBSection(sdc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, sdc);
    if (!g->dc || !g->bmp || !bits) {
        if (g->bmp) DeleteObject(g->bmp);
        if (g->dc) DeleteDC(g->dc);
        memset(g, 0, sizeof(*g));
        return 0;
    }
    g->px = (unsigned short *)bits;
    g->old = (HBITMAP)SelectObject(g->dc, g->bmp);
    return 1;
}

static void grab_now(Grab *g)
{
    HDC sdc = GetDC(NULL);
    BitBlt(g->dc, 0, 0, g->w, g->h, sdc, 0, 0, SRCCOPY);
    ReleaseDC(NULL, sdc);
}

static void grab_free(Grab *g)
{
    if (g->dc) {
        SelectObject(g->dc, g->old);
        DeleteObject(g->bmp);
        DeleteDC(g->dc);
    }
    memset(g, 0, sizeof(*g));
}

static int write_file(const wchar_t *path, const void *data, DWORD len)
{
    DWORD wr = 0;
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    WriteFile(h, data, len, &wr, NULL);
    CloseHandle(h);
    if (wr != len) { DeleteFileW(path); return 0; }
    return 1;
}

/* 지금 화면을 파일로. 성공 1 */
static int save_shot(wchar_t *path)
{
    Grab g;
    int ok = 0, k = g_set.sscale + 1;
    if (!grab_init(&g)) return 0;
    grab_now(&g);
    if (g_set.fmt == 0) {
        int w = g.w, h = g.h, ow = w * k, oh = h * k;
        unsigned char *rgb = (unsigned char *)malloc((size_t)ow * oh * 3);
        if (rgb) {
            int x, y, i;
            size_t len = 0;
            void *png;
            for (y = 0; y < h; y++) {
                const unsigned short *sp = g.px + y * g.stride;
                unsigned char *d = rgb + (size_t)y * k * ow * 3;
                for (x = 0; x < w; x++) {
                    unsigned p = sp[x];
                    unsigned char r = (unsigned char)((((p >> 11) & 31) * 527 + 23) >> 6);
                    unsigned char gg = (unsigned char)((((p >> 5) & 63) * 259 + 33) >> 6);
                    unsigned char b = (unsigned char)(((p & 31) * 527 + 23) >> 6);
                    for (i = 0; i < k; i++) { d[0] = r; d[1] = gg; d[2] = b; d += 3; }
                }
                /* 같은 줄을 k번 */
                for (i = 1; i < k; i++)
                    memcpy(rgb + ((size_t)y * k + i) * ow * 3, rgb + (size_t)y * k * ow * 3, (size_t)ow * 3);
            }
            grab_free(&g);   /* 메모리 먼저 돌려줌 */
            png = png_make(rgb, ow, oh, &len);
            free(rgb);
            if (png && len) {
                make_name(path, L"SHOT", L"png");
                ok = write_file(path, png, (DWORD)len);
            }
            if (png) png_free(png);
            return ok;
        }
    } else {
        int w = g.w * k, h = g.h * k, cap = w * h * 2 + 8192, n, x, y, i;
        unsigned short *src = g.px, *big = NULL;
        int stride = g.stride;
        unsigned char *buf;
        if (k > 1) {
            big = (unsigned short *)malloc((size_t)w * h * 2);
            if (!big) { grab_free(&g); return 0; }
            for (y = 0; y < g.h; y++) {
                const unsigned short *sp = g.px + y * g.stride;
                unsigned short *d = big + (size_t)y * k * w;
                for (x = 0; x < g.w; x++) for (i = 0; i < k; i++) *d++ = sp[x];
                for (i = 1; i < k; i++) memcpy(big + ((size_t)y * k + i) * w, big + (size_t)y * k * w, (size_t)w * 2);
            }
            src = big; stride = w;
        }
        buf = (unsigned char *)malloc((size_t)cap);
        if (buf) {
            n = jpeg_encode565(src, w, h, stride, 0, 92, buf, cap);
            if (n > 0) {
                make_name(path, L"SHOT", L"jpg");
                ok = write_file(path, buf, (DWORD)n);
            }
            free(buf);
        }
        free(big);
    }
    grab_free(&g);
    return ok;
}

/* ------------------------------------------------------------------ */
/* 녹화                                                                */
/* ------------------------------------------------------------------ */
#define AUD_RATE   11025
#define APP_RATE   22050                    /* 앱 소리는 22050Hz 스테레오로 맞춰 넣음 */
#define AUD_NBUF   4
#define AUD_BUFLEN (AUD_RATE * 2 / 4)       /* 0.25초 */
#define PART_LIMIT (1000u * 1024 * 1024)    /* 파일 하나 최대 1000MB, 넘으면 다음 파일 */

typedef struct {
    volatile int on, stop;
    HANDLE th, ath;
    CRITICAL_SECTION cs;
    AviW avi;
    FILE *f;
    wchar_t path[MAX_PATH], first[MAX_PATH];
    int part;
    int fps, half, quality, mic;    /* mic: 0 없음, 1 마이크, 2 앱 소리 */
    DWORD tpid;                      /* 앱 소리: 대상 프로세스 */
    DWORD outFrames;                 /* 앱 소리: AVI에 넣은 소리 묶음 수 (22050Hz) */
    DWORD t0;
    volatile DWORD frames, shots, bytes, elapsed;
    volatile int err;               /* 1 디스크 가득/쓰기 실패, 2 메모리 */
    HWAVEIN hwi;
    WAVEHDR wh[AUD_NBUF];
    char *abuf;
    HANDLE aev;
    int ow, oh;
} Rec;
static Rec R;

static int rec_open_file(int w, int h)
{
    if (R.part == 0) make_name(R.path, L"REC", L"avi");
    else {
        wchar_t base[MAX_PATH], *dot;
        wcscpy(base, R.first);
        dot = wcsrchr(base, L'.');
        if (dot) *dot = 0;
        _snwprintf(R.path, MAX_PATH, L"%s_%d.avi", base, R.part + 1);
    }
    if (R.part == 0) wcscpy(R.first, R.path);
    R.f = _wfopen(R.path, L"wb");
    if (!R.f) return 0;
    setvbuf(R.f, NULL, _IOFBF, 64 * 1024);
    if (!avi_open(&R.avi, R.f, w, h, R.fps, 1, R.mic == 1 ? AUD_RATE : R.mic == 2 ? APP_RATE : 0, R.mic == 2 ? 2 : 1)) {
        fclose(R.f); R.f = NULL;
        return 0;
    }
    return 1;
}

static void rec_close_file(void)
{
    if (!R.f) return;
    avi_close(&R.avi);
    fclose(R.f);
    R.f = NULL;
}

static DWORD WINAPI audio_thread(LPVOID p)
{
    int i;
    (void)p;
    while (!R.stop) {
        WaitForSingleObject(R.aev, 300);
        for (i = 0; i < AUD_NBUF; i++) {
            WAVEHDR *h = &R.wh[i];
            if (!(h->dwFlags & WHDR_DONE)) continue;
            if (h->dwBytesRecorded && R.f) {
                EnterCriticalSection(&R.cs);
                if (R.f && !avi_audio(&R.avi, h->lpData, h->dwBytesRecorded & ~1u)) R.err = 1;
                LeaveCriticalSection(&R.cs);
            }
            h->dwFlags &= ~WHDR_DONE;
            h->dwBytesRecorded = 0;
            if (!R.stop) waveInAddBuffer(R.hwi, h, sizeof(WAVEHDR));
        }
    }
    return 0;
}

static int audio_start(void)
{
    WAVEFORMATEX wf;
    int i;
    memset(&wf, 0, sizeof(wf));
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 1;
    wf.nSamplesPerSec = AUD_RATE;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 2;
    wf.nAvgBytesPerSec = AUD_RATE * 2;
    R.aev = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (waveInOpen(&R.hwi, WAVE_MAPPER, &wf, (DWORD_PTR)R.aev, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        R.hwi = NULL;
        CloseHandle(R.aev); R.aev = NULL;
        return 0;
    }
    R.abuf = (char *)malloc(AUD_NBUF * AUD_BUFLEN);
    if (!R.abuf) { waveInClose(R.hwi); R.hwi = NULL; return 0; }
    for (i = 0; i < AUD_NBUF; i++) {
        memset(&R.wh[i], 0, sizeof(WAVEHDR));
        R.wh[i].lpData = R.abuf + i * AUD_BUFLEN;
        R.wh[i].dwBufferLength = AUD_BUFLEN;
        waveInPrepareHeader(R.hwi, &R.wh[i], sizeof(WAVEHDR));
        waveInAddBuffer(R.hwi, &R.wh[i], sizeof(WAVEHDR));
    }
    waveInStart(R.hwi);
    R.ath = CreateThread(NULL, 0, audio_thread, NULL, 0, NULL);
    return 1;
}

static void audio_stop(void)
{
    int i;
    if (!R.hwi) return;
    if (R.aev) SetEvent(R.aev);
    if (R.ath) { WaitForSingleObject(R.ath, 3000); CloseHandle(R.ath); R.ath = NULL; }
    waveInStop(R.hwi);
    waveInReset(R.hwi);
    for (i = 0; i < AUD_NBUF; i++) waveInUnprepareHeader(R.hwi, &R.wh[i], sizeof(WAVEHDR));
    waveInClose(R.hwi);
    R.hwi = NULL;
    free(R.abuf); R.abuf = NULL;
    if (R.aev) { CloseHandle(R.aev); R.aev = NULL; }
}

/* ------------------------------------------------------------------ */
/* 앱 소리 (M480CapHook.dll 을 대상 앱에 넣어 소리를 받아 옴)              */
/* ------------------------------------------------------------------ */
typedef struct { HANDLE hProc; FARPROC pfn; PVOID arg0; } CbInfo;
typedef DWORD (WINAPI *PFN_PCB4)(CbInfo *, DWORD, DWORD, DWORD);
typedef BOOL (WINAPI *PFN_KMode)(BOOL);
typedef DWORD (WINAPI *PFN_Perm)(DWORD);
typedef LPVOID (WINAPI *PFN_MapPtr)(LPVOID, HANDLE);

static CapShm *g_shm;
static HANDLE g_shmMap;
static HANDLE g_aath;
static wchar_t g_hookPath[MAX_PATH];
static wchar_t g_tname[80];          /* 대상 앱 창 제목 (기록용) */
static int g_injectRes;              /* 0 안 함, 1 연결됨, -n 실패 단계 */

static void snd_log(const char *fmt, DWORD a, DWORD b, DWORD c)
{
    wchar_t p[MAX_PATH];
    FILE *f;
    SYSTEMTIME t;
    _snwprintf(p, MAX_PATH, L"%sM480Cap_sound.txt", g_exeDir);
    f = _wfopen(p, L"ab");
    if (!f) return;
    GetLocalTime(&t);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    fprintf(f, fmt, a, b, c);
    fprintf(f, "\r\n");
    fclose(f);
}

static int shm_open(void)
{
    if (g_shm) return 1;
    g_shmMap = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(CapShm), CAP_SHM_NAME);
    if (!g_shmMap) return 0;
    g_shm = (CapShm *)MapViewOfFile(g_shmMap, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    return g_shm != NULL;
}

/* 녹화할 앱 고르기: 지금 앞에 있는 창 (이 앱·작업 표시줄·바탕 화면 빼고) */
static HWND g_lastFg;     /* 마지막으로 앞에 있던 다른 앱 창 (떠 있는 단추를 눌러도 기억) */
static int own_window(HWND h) { return h == g_hwnd || h == g_float || h == g_toastW; }
static void track_fg(void)
{
    HWND f = GetForegroundWindow();
    if (f && !own_window(f)) g_lastFg = f;
}
static DWORD pick_target(void)
{
    HWND fg = GetForegroundWindow(), tb, desk;
    if (!fg || own_window(fg)) fg = g_lastFg;
    if (fg && !IsWindow(fg)) fg = NULL;
    DWORD pid = 0, me = GetCurrentProcessId(), sp = 0;
    if (!fg) return 0;
    GetWindowThreadProcessId(fg, &pid);
    if (!pid || pid == me) return 0;
    tb = FindWindowW(L"HHTaskBar", NULL);
    desk = FindWindowW(L"DesktopExplorerWindow", NULL);
    if (tb) { GetWindowThreadProcessId(tb, &sp); if (sp == pid) return 0; }
    if (desk) { GetWindowThreadProcessId(desk, &sp); if (sp == pid) return 0; }
    g_tname[0] = 0;
    GetWindowTextW(fg, g_tname, 50);
    {
        wchar_t cls[40];
        int n = (int)wcslen(g_tname);
        cls[0] = 0;
        GetClassNameW(fg, cls, 39);
        _snwprintf(g_tname + n, 79 - n, L" [%s]", cls);
    }
    return pid;
}

static int inject(DWORD pid)
{
    HMODULE core = LoadLibraryW(L"coredll.dll"), hk;
    PFN_PCB4 pcb; PFN_KMode km; PFN_Perm perm; PFN_MapPtr map;
    FARPROC init, ll;
    HANDLE hp;
    CbInfo ci;
    BOOL oldK;
    DWORD oldP, r1, r2;
    char tn[80];
    WideCharToMultiByte(CP_ACP, 0, g_tname, -1, tn, 80, NULL, NULL);
    if (!core) return -1;
    pcb = (PFN_PCB4)GetProcAddressW(core, L"PerformCallBack4");
    km = (PFN_KMode)GetProcAddressW(core, L"SetKMode");
    perm = (PFN_Perm)GetProcAddressW(core, L"SetProcPermissions");
    map = (PFN_MapPtr)GetProcAddressW(core, L"MapPtrToProcess");
    ll = GetProcAddressW(core, L"LoadLibraryW");
    if (!pcb || !perm || !map || !ll) { snd_log("no callback api (%lu %lu %lu)", pcb != NULL, perm != NULL, map != NULL); return -2; }
    hk = LoadLibraryW(g_hookPath);
    if (!hk) { snd_log("hook dll not found (err %lu)", GetLastError(), 0, 0); return -3; }
    init = GetProcAddressW(hk, L"HookInit");
    if (!init) { snd_log("HookInit missing", 0, 0, 0); return -4; }
    hp = OpenProcess(0, FALSE, pid);
    if (!hp) { snd_log("OpenProcess failed pid %lu err %lu", pid, GetLastError(), 0); return -5; }
    oldK = km ? km(TRUE) : FALSE;
    oldP = perm(0xFFFFFFFF);
    memset(&ci, 0, sizeof(ci));
    ci.hProc = hp;
    ci.pfn = (FARPROC)map((LPVOID)ll, hp);
    ci.arg0 = map((LPVOID)g_hookPath, GetCurrentProcess());
    SetLastError(0);
    r1 = pcb(&ci, 0, 0, 0);
    if (r1) {
        ci.pfn = (FARPROC)map((LPVOID)init, hp);
        ci.arg0 = (PVOID)(DWORD_PTR)pid;
        r2 = pcb(&ci, 0, 0, 0);
    } else r2 = 0;
    perm(oldP);
    if (km) km(oldK);
    CloseHandle(hp);
    snd_log("inject pid %lu: load %08lx, hooks %lx", pid, r1, r2);
    {
        typedef HANDLE (WINAPI *PSnap)(DWORD, DWORD);
        typedef BOOL (WINAPI *PP)(HANDLE, LPPROCESSENTRY32);
        HMODULE th = LoadLibraryW(L"toolhelp.dll");
        PSnap sn = th ? (PSnap)GetProcAddressW(th, L"CreateToolhelp32Snapshot") : NULL;
        PP p1 = th ? (PP)GetProcAddressW(th, L"Process32First") : NULL, p2 = th ? (PP)GetProcAddressW(th, L"Process32Next") : NULL;
        if (sn && p1 && p2) {
            HANDLE s = sn(TH32CS_SNAPPROCESS, 0);
            PROCESSENTRY32 pe;
            memset(&pe, 0, sizeof(pe)); pe.dwSize = sizeof(pe);
            if (s != INVALID_HANDLE_VALUE) {
                if (p1(s, &pe)) do {
                    if (pe.th32ProcessID == pid) {
                        char en[MAX_PATH];
                        wchar_t lp[MAX_PATH];
                        FILE *f;
                        WideCharToMultiByte(CP_ACP, 0, pe.szExeFile, -1, en, MAX_PATH, NULL, NULL);
                        _snwprintf(lp, MAX_PATH, L"%sM480Cap_sound.txt", g_exeDir);
                        f = _wfopen(lp, L"ab");
                        if (f) { fprintf(f, "  target exe: %s\r\n", en); fclose(f); }
                        break;
                    }
                } while (p2(s, &pe));
                CloseHandle(s);
            }
        }
    }
    {
        wchar_t p[MAX_PATH];
        FILE *f;
        _snwprintf(p, MAX_PATH, L"%sM480Cap_sound.txt", g_exeDir);
        f = _wfopen(p, L"ab");
        if (f) { fprintf(f, "  target window: %s\r\n", tn); fclose(f); }
    }
    if (!r1) return -6;
    if ((r2 & 0xFFFF) == 0) return -7;      /* 소리 함수를 못 찾음 */
    return 1;
}

/* 원본 PCM → 22050Hz 스테레오 16비트 (가장 가까운 샘플) */
typedef struct {
    DWORD rate, ch, bits, acc;
    unsigned char carry[4]; int nc;
    short out[4096 * 2]; int no;
} Conv;
static Conv g_cv;

static void conv_flush(void)
{
    if (!g_cv.no) return;
    EnterCriticalSection(&R.cs);
    if (R.f && !avi_audio(&R.avi, g_cv.out, (unsigned)g_cv.no * 4)) R.err = 1;
    LeaveCriticalSection(&R.cs);
    R.outFrames += (DWORD)g_cv.no;
    g_cv.no = 0;
}
static void conv_frame(const unsigned char *p)
{
    int l, r;
    if (g_cv.bits == 8) { l = (p[0] - 128) << 8; r = g_cv.ch == 2 ? (p[1] - 128) << 8 : l; }
    else { l = (short)(p[0] | (p[1] << 8)); r = g_cv.ch == 2 ? (short)(p[2] | (p[3] << 8)) : l; }
    g_cv.acc += APP_RATE;
    while (g_cv.acc >= g_cv.rate) {
        g_cv.acc -= g_cv.rate;
        g_cv.out[g_cv.no * 2] = (short)l;
        g_cv.out[g_cv.no * 2 + 1] = (short)r;
        if (++g_cv.no >= 4096) conv_flush();
    }
}
static void conv_bytes(const unsigned char *p, DWORD n)
{
    int fb = (int)(g_cv.ch * g_cv.bits / 8);
    while (n) {
        if (g_cv.nc || n < (DWORD)fb) {
            g_cv.carry[g_cv.nc++] = *p++; n--;
            if (g_cv.nc == fb) { conv_frame(g_cv.carry); g_cv.nc = 0; }
            continue;
        }
        conv_frame(p); p += fb; n -= (DWORD)fb;
    }
}
static void put_silence_ms(DWORD ms)
{
    DWORD fr = ms * APP_RATE / 1000;
    while (fr) {
        DWORD k = fr > 4096 - (DWORD)g_cv.no ? 4096 - (DWORD)g_cv.no : fr;
        memset(&g_cv.out[g_cv.no * 2], 0, k * 4);
        g_cv.no += (int)k; fr -= k;
        if (g_cv.no >= 4096) conv_flush();
    }
    conv_flush();
}
static DWORD out_ms(void) { return (DWORD)((unsigned long long)(R.outFrames + (DWORD)g_cv.no) * 1000 / APP_RATE); }

static DWORD WINAPI app_audio_thread(LPVOID p)
{
    DWORD rpos = g_shm->wpos, skipBytes = 0;
    int fmtOk = 0;
    (void)p;
    memset(&g_cv, 0, sizeof(g_cv));
    while (!R.stop) {
        DWORD el = GetTickCount() - R.t0, w, n;
        Sleep(100);
        if (!fmtOk && g_shm->fmt_state && g_shm->fmt_pid == R.tpid && g_shm->rate >= 4000 && g_shm->rate <= 96000) {
            DWORD bps, lat, done;
            g_cv.rate = g_shm->rate; g_cv.ch = g_shm->ch; g_cv.bits = g_shm->bits;
            g_cv.acc = 0; g_cv.nc = 0;
            bps = g_cv.rate * g_cv.ch * g_cv.bits / 8;
            /* 앱이 미리 쌓아 둔 만큼 소리가 늦게 남 → 앞에 조용함 넣기 */
            lat = bps ? (DWORD)((unsigned long long)g_shm->queued * 1000 / bps) : 0;
            if (lat > 1000) lat = 1000;
            done = out_ms();
            if (done < lat) put_silence_ms(lat - done);
            else if (done > lat) skipBytes = (DWORD)((unsigned long long)(done - lat) * bps / 1000);  /* 이미 조용함으로 채운 만큼 건너뜀 */
            skipBytes -= skipBytes % (g_cv.ch * g_cv.bits / 8);
            fmtOk = 1;
            snd_log("app sound %lu Hz, %lu ch, state %lu", g_cv.rate, g_cv.ch, g_shm->fmt_state);
        }
        w = g_shm->wpos;
        if (w - rpos > CAP_RING) rpos = w - CAP_RING;     /* 너무 밀리면 버림 */
        if (fmtOk) {
            n = w - rpos;
            if (skipBytes) {
                DWORD k = n < skipBytes ? n : skipBytes;
                rpos += k; skipBytes -= k; n -= k;
            }
            while (n) {
                DWORD off = rpos % CAP_RING, k = CAP_RING - off;
                if (k > n) k = n;
                conv_bytes((const unsigned char *)g_shm->data + off, k);
                rpos += k; n -= k;
            }
            conv_flush();
            /* 앱이 소리를 멈췄으면(일시 정지 등) 조용함으로 시간을 맞춤 */
            if (el > out_ms() + 700) put_silence_ms(el - 300 - out_ms());
        } else if (el > 3000 && el > out_ms() + 2500) {
            put_silence_ms(el - 2000 - out_ms());          /* 형식을 아직 모름: 조용함으로 자리만 */
        }
        if (R.err) break;
    }
    conv_flush();
    return 0;
}

static void app_audio_start(void)
{
    g_injectRes = 0;
    R.outFrames = 0;
    snd_log("record start: sound mode app, target pid %lu", R.tpid, 0, 0);
    if (!R.tpid || !shm_open()) { if (!R.tpid) snd_log("no target app (foreground is shell or this app)", 0, 0, 0); g_injectRes = -9; return; }
    g_shm->active = 0;
    g_shm->target_pid = R.tpid;
    g_shm->writes = 0;
    g_injectRes = inject(R.tpid);
    g_shm->active = 1;
    g_aath = CreateThread(NULL, 0, app_audio_thread, NULL, 0, NULL);
}

static void app_audio_stop(void)
{
    if (g_aath) { WaitForSingleObject(g_aath, 3000); CloseHandle(g_aath); g_aath = NULL; }
    if (g_shm) {
        g_shm->active = 0;
        snd_log("record end: copied %lu, audio %lu ms, result %ld", g_shm->writes, out_ms(), (DWORD)g_injectRes);
        snd_log("  hooked calls %lu, format %lu (%lu Hz)", g_shm->d_calls, g_shm->fmt_state, g_shm->rate);
        snd_log("  modules %lu, exe hooks %lu, dll hooks %lu", g_shm->d_mods, g_shm->d_exe, g_shm->d_dll);
        snd_log("  dsound %lu, sdl %lu, gapi %lu", (g_shm->d_flags & 1) != 0, (g_shm->d_flags & 2) != 0, (g_shm->d_flags & 4) != 0);
    }
}

static DWORD WINAPI rec_thread(LPVOID p)
{
    Grab g;
    unsigned char *jbuf;
    int cap, ow, oh;
    DWORD interval, n = 0, lastAwake = 0;
    (void)p;
    if (!grab_init(&g)) { R.err = 2; PostMessageW(g_hwnd, WM_RECDONE, 0, 0); return 0; }
    ow = R.half ? g.w / 2 : g.w;
    oh = R.half ? g.h / 2 : g.h;
    R.ow = ow; R.oh = oh;
    cap = ow * oh * 2 + 16384;
    jbuf = (unsigned char *)malloc((size_t)cap);
    if (!jbuf) { grab_free(&g); R.err = 2; PostMessageW(g_hwnd, WM_RECDONE, 0, 0); return 0; }
    EnterCriticalSection(&R.cs);
    if (!rec_open_file(ow, oh)) R.err = 1;
    LeaveCriticalSection(&R.cs);
    if (R.err) { free(jbuf); grab_free(&g); PostMessageW(g_hwnd, WM_RECDONE, 0, 0); return 0; }
    interval = 1000 / (DWORD)R.fps;
    R.t0 = GetTickCount();
    if (R.mic == 1 && !audio_start()) R.mic = 0;
    if (R.mic == 2) app_audio_start();

    while (!R.stop && !R.err) {
        DWORD now = GetTickCount() - R.t0, due = n * interval;
        int len;
        if (now < due) { Sleep(due - now); continue; }
        /* 늦었으면 놓친 칸을 빈 장면으로 */
        EnterCriticalSection(&R.cs);
        while (now >= (n + 1) * interval && R.f) {
            if (!avi_video(&R.avi, NULL, 0)) { R.err = 1; break; }
            n++;
        }
        LeaveCriticalSection(&R.cs);
        if (R.err) break;
        grab_now(&g);
        len = jpeg_encode565(g.px, g.w, g.h, g.stride, R.half, R.quality, jbuf, cap);
        EnterCriticalSection(&R.cs);
        if (!avi_video(&R.avi, jbuf, (unsigned)len)) R.err = 1;
        n++;
        R.frames = n;
        R.shots++;
        R.bytes = R.avi.pos;
        /* 파일이 너무 커지면 다음 파일로 */
        if (!R.err && R.avi.pos > PART_LIMIT) {
            rec_close_file();
            R.part++;
            if (!rec_open_file(ow, oh)) R.err = 1;
        }
        LeaveCriticalSection(&R.cs);
        R.elapsed = GetTickCount() - R.t0;
        if (R.elapsed - lastAwake > 5000) { keep_awake(); lastAwake = R.elapsed; }
    }
    R.elapsed = GetTickCount() - R.t0;
    audio_stop();
    app_audio_stop();
    EnterCriticalSection(&R.cs);
    rec_close_file();
    LeaveCriticalSection(&R.cs);
    free(jbuf);
    grab_free(&g);
    PostMessageW(g_hwnd, WM_RECDONE, 0, 0);
    return 0;
}

static void float_update(void);
static void float_collapse(int side);
static void float_expand(void);
static int g_autoCol;      /* 녹화 시작 때 자동으로 접었음 → 끝나면 다시 펼침 */
static void show_toast(const wchar_t *s, int ms);

static void rec_begin(void)
{
    if (R.on) return;
    R.frames = R.shots = R.bytes = R.elapsed = 0;
    R.stop = 0; R.err = 0; R.part = 0; R.first[0] = 0;
    R.fps = FPSS[g_set.fps];
    R.half = g_set.size == 0;
    R.quality = g_set.qual ? 80 : 60;
    R.mic = g_set.mic;
    R.tpid = R.mic == 2 ? pick_target() : 0;
    R.on = 1;
    R.th = CreateThread(NULL, 0, rec_thread, NULL, 0, NULL);
    if (!R.th) { R.on = 0; show_toast(L"녹화를 시작할 수 없습니다", 2000); return; }
    SetTimer(g_hwnd, T_UI, 500, NULL);
    g_autoCol = g_set.fl_hide && g_set.fl_on && !g_set.fl_col;
    if (g_autoCol) float_collapse(-1);
    float_update();
    redraw();
}

static void rec_end(void)
{
    if (!R.on || R.stop) return;
    R.stop = 1;
    if (R.aev) SetEvent(R.aev);
}

static void rec_finished(void)
{
    wchar_t s[160];
    DWORD sec;
    if (R.th) { WaitForSingleObject(R.th, 5000); CloseHandle(R.th); R.th = NULL; }
    KillTimer(g_hwnd, T_UI);
    R.on = 0;
    sec = R.elapsed / 1000;
    if (R.err == 2) wcscpy(s, L"메모리가 부족해 녹화하지 못했습니다");
    else if (R.err && R.shots == 0) wcscpy(s, L"저장 공간이 없어 녹화하지 못했습니다");
    else if (R.err) _snwprintf(s, 160, L"공간이 모자라 멈춤 — %lu:%02lu 저장됨", (unsigned long)(sec / 60), (unsigned long)(sec % 60));
    else if (R.part > 0)
        _snwprintf(s, 160, L"녹화 저장 (%lu:%02lu, 파일 %d개)", (unsigned long)(sec / 60), (unsigned long)(sec % 60), R.part + 1);
    else
        _snwprintf(s, 160, L"녹화 저장: %s (%lu:%02lu)", base_name(R.first), (unsigned long)(sec / 60), (unsigned long)(sec % 60));
    if (R.mic == 2 && !R.err) {
        if (g_injectRes < 0 || !g_shm || !g_shm->writes) wcscat(s, L" · 앱 소리 못 잡음");
    }
    if (R.shots == 0 && R.first[0]) DeleteFileW(R.first);
    show_toast(s, 2500);
    if (g_autoCol && g_set.fl_col) float_expand();
    g_autoCol = 0;
    float_update();
    redraw();
}

/* ------------------------------------------------------------------ */
/* 그리기 도우미                                                        */
/* ------------------------------------------------------------------ */
static void hit_add(int x, int y, int w, int h, int id)
{
    if (g_hitN >= 64) return;
    g_hit[g_hitN].r.left = x; g_hit[g_hitN].r.top = y;
    g_hit[g_hitN].r.right = x + w; g_hit[g_hitN].r.bottom = y + h;
    g_hit[g_hitN].id = id;
    g_hitN++;
}
static void fill(int x, int y, int w, int h, COLORREF c)
{
    RECT r;
    HBRUSH b = CreateSolidBrush(c);
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    FillRect(g_dc, &r, b);
    DeleteObject(b);
}
static void rrect(int x, int y, int w, int h, int rad, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c), ob;
    HPEN op = (HPEN)SelectObject(g_dc, GetStockObject(NULL_PEN));
    ob = (HBRUSH)SelectObject(g_dc, b);
    RoundRect(g_dc, x, y, x + w + 1, y + h + 1, rad * 2, rad * 2);
    SelectObject(g_dc, ob);
    SelectObject(g_dc, op);
    DeleteObject(b);
}
static void circle(int cx, int cy, int r, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c), ob;
    HPEN op = (HPEN)SelectObject(g_dc, GetStockObject(NULL_PEN));
    ob = (HBRUSH)SelectObject(g_dc, b);
    Ellipse(g_dc, cx - r, cy - r, cx + r + 1, cy + r + 1);
    SelectObject(g_dc, ob);
    SelectObject(g_dc, op);
    DeleteObject(b);
}
static void ring(int cx, int cy, int r, int th, COLORREF c, COLORREF inner)
{
    circle(cx, cy, r, c);
    circle(cx, cy, r - th, inner);
}
static void tri(int x0, int y0, int x1, int y1, int x2, int y2, COLORREF c)
{
    POINT p[3];
    HBRUSH b = CreateSolidBrush(c), ob;
    HPEN op = (HPEN)SelectObject(g_dc, GetStockObject(NULL_PEN));
    ob = (HBRUSH)SelectObject(g_dc, b);
    p[0].x = x0; p[0].y = y0; p[1].x = x1; p[1].y = y1; p[2].x = x2; p[2].y = y2;
    Polygon(g_dc, p, 3);
    SelectObject(g_dc, ob);
    SelectObject(g_dc, op);
    DeleteObject(b);
}
static int text(HFONT f, COLORREF c, int x, int y, int w, int h, const wchar_t *s, int align)
{
    wchar_t buf[200];
    SIZE sz;
    int n = (int)wcslen(s);
    RECT r;
    UINT fl = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX;
    SelectObject(g_dc, f);
    SetTextColor(g_dc, c);
    if (n > 190) n = 190;
    wcsncpy(buf, s, n); buf[n] = 0;
    GetTextExtentPoint32W(g_dc, buf, n, &sz);
    if (sz.cx > w) {
        while (n > 0) {
            n--;
            buf[n] = 0x2026; buf[n + 1] = 0;
            GetTextExtentPoint32W(g_dc, buf, n + 1, &sz);
            if (sz.cx <= w) break;
        }
    }
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    fl |= align == 1 ? DT_CENTER : align == 2 ? DT_RIGHT : DT_LEFT;
    DrawTextW(g_dc, buf, -1, &r, fl);
    return sz.cx;
}
static int para(HFONT f, COLORREF c, int x, int y, int w, const wchar_t *s, int draw)
{
    RECT r;
    SelectObject(g_dc, f);
    SetTextColor(g_dc, c);
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + 2000;
    DrawTextW(g_dc, s, -1, &r, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    if (draw) {
        RECT r2 = r;
        r2.right = x + w;
        DrawTextW(g_dc, s, -1, &r2, DT_WORDBREAK | DT_NOPREFIX);
    }
    return r.bottom - r.top;
}
static COLORREF pressed(int id, COLORREF c) { return g_down == id && !g_dragged ? C_PRESS : c; }
static void button(int x, int y, int w, int h, int id, const wchar_t *lab, COLORREF bg, COLORREF fg)
{
    rrect(x, y, w, h, S(8), pressed(id, bg));
    text(fBold, fg, x, y, w, h, lab, 1);
    hit_add(x, y, w, h, id);
}

/* 아이콘 */
static void icon_camera(int cx, int cy, int s, COLORREF c, COLORREF bg)
{
    rrect(cx - s, cy - s * 3 / 4 + s / 6, s * 2, s * 3 / 2, s / 4, c);
    fill(cx - s / 3, cy - s * 3 / 4 - s / 6, s * 2 / 3, s / 3 + 1, c);
    ring(cx, cy + s / 6, s / 2, s / 6 > 1 ? s / 6 : 1, bg, c);
    circle(cx, cy + s / 6, s / 2 - s / 6 - s / 8, bg);
}
static void icon_rec(int cx, int cy, int s, int recording)
{
    if (recording) {
        rrect(cx - s * 2 / 3, cy - s * 2 / 3, s * 4 / 3, s * 4 / 3, s / 6, C_TEXT);
    } else {
        ring(cx, cy, s, s / 5 > 1 ? s / 5 : 1, C_TEXT, C_CARD);
        circle(cx, cy, s * 3 / 5, C_REC);
    }
}
static void icon_image(int x, int y, int w, int h, COLORREF c)
{
    rrect(x, y, w, h, S(2), c);
    fill(x + S(2), y + S(2), w - S(4), h - S(4), C_CARD);
    tri(x + S(3), y + h - S(3), x + w * 2 / 5, y + h / 2, x + w * 3 / 4, y + h - S(3), c);
    circle(x + w * 3 / 4, y + h / 3, h / 8 + 1, c);
}
static void icon_film(int x, int y, int w, int h, COLORREF c)
{
    rrect(x, y, w, h, S(2), c);
    tri(x + w * 2 / 5, y + h / 4, x + w * 2 / 5, y + h * 3 / 4, x + w * 3 / 4, y + h / 2, C_CARD);
}

static void time_text(wchar_t *out, int n, DWORD ms)
{
    DWORD s = ms / 1000;
    if (s >= 3600) _snwprintf(out, n, L"%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    else _snwprintf(out, n, L"%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}

/* ------------------------------------------------------------------ */
/* 알림 띠 (화면 위쪽에 잠깐, 캡처에 안 찍히도록 캡처 뒤에만 띄움)         */
/* ------------------------------------------------------------------ */
static void show_toast(const wchar_t *s, int ms)
{
    int tw, th;
    wcsncpy(g_toast, s, 119); g_toast[119] = 0;
    if (!g_toastW) return;
    tw = GetSystemMetrics(SM_CXSCREEN) - S(24);
    th = S(34);
    SetWindowPos(g_toastW, HWND_TOPMOST, S(12), S(30), tw, th, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_toastW, NULL, FALSE);
    UpdateWindow(g_toastW);
    KillTimer(g_hwnd, T_TOAST);
    if (ms > 0) SetTimer(g_hwnd, T_TOAST, (UINT)ms, NULL);
}
static void hide_toast(void)
{
    KillTimer(g_hwnd, T_TOAST);
    if (g_toastW) ShowWindow(g_toastW, SW_HIDE);
}

static LRESULT CALLBACK toast_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        RECT rc;
        HDC hdc = BeginPaint(hwnd, &ps), old = g_dc;
        GetClientRect(hwnd, &rc);
        g_dc = hdc;
        SetBkMode(hdc, TRANSPARENT);
        fill(0, 0, rc.right, rc.bottom, RGB(50, 50, 58));
        fill(0, 0, S(4), rc.bottom, C_ACCENT);
        text(fBold, C_TEXT, S(10), 0, rc.right - S(16), rc.bottom, g_toast, 0);
        g_dc = old;
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_LBUTTONUP) { hide_toast(); return 0; }
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ------------------------------------------------------------------ */
/* 캡처 흐름                                                            */
/* ------------------------------------------------------------------ */
static int g_countdown;      /* 남은 초 */
static int g_shotBusy;
static int g_floatWasVisible;
static int g_floatFlash;     /* 캡처 직후 잠깐 초록 */

static void float_hide_temp(void)
{
    g_floatWasVisible = g_float && IsWindowVisible(g_float);
    if (g_floatWasVisible) ShowWindow(g_float, SW_HIDE);
}

static void shot_do(void)
{
    wchar_t path[MAX_PATH], s[160];
    int ok;
    path[0] = 0;
    hide_toast();
    ok = save_shot(path);
    g_shotBusy = 0;
    if (ok) {
        _snwprintf(s, 160, L"캡처 저장: %s", base_name(path));
        g_floatFlash = 1;
    } else wcscpy(s, L"캡처하지 못했습니다 (공간·메모리 확인)");
    float_update();
    show_toast(s, 2000);
    redraw();
}

/* 캡처 시작. 앱 화면에서 눌렀으면 앱을 숨기고 뒤 화면을 찍음 */
static void shot_start(void)
{
    int hid = 0;
    if (g_shotBusy) return;
    g_shotBusy = 1;
    hide_toast();
    if (IsWindowVisible(g_hwnd) && GetForegroundWindow() == g_hwnd) {
        ShowWindow(g_hwnd, SW_HIDE);
        hid = 1;
    }
    g_countdown = DELAYS[g_set.delay];
    if (g_countdown > 0) {
        wchar_t s[60];
        _snwprintf(s, 60, L"%d초 뒤 캡처합니다", g_countdown);
        float_hide_temp();
        show_toast(s, 0);
        SetTimer(g_hwnd, T_SHOT, 1000, NULL);
        return;
    }
    float_hide_temp();
    /* 숨긴 창 아래 화면이 다시 그려질 시간 */
    SetTimer(g_hwnd, T_SHOT2, (hid || g_floatWasVisible) ? (hid ? 700 : 250) : 10, NULL);
}

static void shot_tick(void)
{
    wchar_t s[60];
    g_countdown--;
    if (g_countdown > 0) {
        _snwprintf(s, 60, L"%d초 뒤 캡처합니다", g_countdown);
        show_toast(s, 0);
        return;
    }
    KillTimer(g_hwnd, T_SHOT);
    hide_toast();
    SetTimer(g_hwnd, T_SHOT2, 300, NULL);
}

/* 녹화 시작/끝 (앱 화면에서 누르면 앱을 숨기고 1.5초 뒤 시작) */
static void rec_toggle(void)
{
    if (R.on) { rec_end(); return; }
    if (IsWindowVisible(g_hwnd) && GetForegroundWindow() == g_hwnd) {
        ShowWindow(g_hwnd, SW_HIDE);
        if (!g_set.fl_on && !g_set.key_rec)
            show_toast(L"곧 녹화 시작 — 끝내려면 이 앱을 다시 여세요", 1300);
        else
            show_toast(L"곧 녹화를 시작합니다", 1300);
        SetTimer(g_hwnd, T_RECGO, 1500, NULL);
        return;
    }
    rec_begin();
}

/* ------------------------------------------------------------------ */
/* 떠 있는 단추 (캡처 / 녹화 / 접기)                                     */
/*  - 접으면 화면 가장자리에 작은 화살표 탭만 남음 (누르면 다시 펼침)      */
/*  - 단추를 화면 밖으로 밀어도 접힘, 탭을 안쪽으로 끌어도 펼쳐짐          */
/* ------------------------------------------------------------------ */
static int g_fdown = -1, g_fdrag, g_flong;
static POINT g_fdownPt, g_fwinPt;
static int g_rawX;                 /* 끄는 중 실제 손가락 위치 기준 x (가장자리 넘김 판정) */
#define FBW  S(46)
#define FPART S(44)
#define FBH  (FPART * 3)
#define TBW  S(14)
#define TBH  S(46)

static int fl_w(void) { return g_set.fl_col ? TBW : FBW; }
static int fl_h(void) { return g_set.fl_col ? TBH : FBH; }

/* 지금 상태(펼침/접힘)에 맞춰 창 위치 계산 */
static void float_place(void)
{
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    if (g_set.fl_x < 0 || g_set.fl_y < 0) { g_set.fl_x = sw - FBW - S(4); g_set.fl_y = sh / 2 - FBH / 2; g_set.fl_side = 1; }
    if (g_set.fl_col) {
        g_set.fl_x = g_set.fl_side ? sw - TBW : 0;
    } else {
        if (g_set.fl_x > sw - FBW) g_set.fl_x = sw - FBW;
        if (g_set.fl_x < 0) g_set.fl_x = 0;
    }
    if (g_set.fl_y > sh - fl_h()) g_set.fl_y = sh - fl_h();
    if (g_set.fl_y < 0) g_set.fl_y = 0;
}

static void float_update(void)
{
    int want = g_set.fl_on && !g_shotBusy;
    if (!g_float) return;
    if (want) {
        float_place();
        SetWindowPos(g_float, HWND_TOPMOST, g_set.fl_x, g_set.fl_y, fl_w(), fl_h(), SWP_NOACTIVATE | SWP_SHOWWINDOW);
        float_redraw();
    } else ShowWindow(g_float, SW_HIDE);
}

/* 접기: 가까운 쪽 가장자리로 (side -1 = 알아서) */
static void float_collapse(int side)
{
    int sw = GetSystemMetrics(SM_CXSCREEN);
    if (g_set.fl_col) return;
    if (side < 0) side = (g_set.fl_x + FBW / 2) > sw / 2;
    g_set.fl_side = side;
    g_set.fl_y += (FBH - TBH) / 2;
    g_set.fl_col = 1;
    float_update();
}
static void float_expand(void)
{
    int sw = GetSystemMetrics(SM_CXSCREEN);
    if (!g_set.fl_col) return;
    g_set.fl_col = 0;
    g_set.fl_y -= (FBH - TBH) / 2;
    g_set.fl_x = g_set.fl_side ? sw - FBW - S(4) : S(4);
    float_update();
}

static void float_paint(HDC hdc)
{
    int w = fl_w(), h = fl_h();
    HDC mem = CreateCompatibleDC(hdc), old = g_dc;
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h), ob = (HBITMAP)SelectObject(mem, bmp);
    g_dc = mem;
    SetBkMode(mem, TRANSPARENT);
    if (g_set.fl_col) {
        /* 화살표 탭: 어두운 반쯤 띠 + 안쪽을 가리키는 화살표 (녹화 중이면 빨간 화살표) */
        COLORREF ac = R.on ? C_REC : C_SUB;
        int cy = h / 2, ax = w / 2;
        fill(0, 0, w, h, g_fdown >= 0 && !g_fdrag ? C_PRESS : RGB(28, 28, 32));
        if (g_set.fl_side) fill(0, 0, 1, h, C_SEP); else fill(w - 1, 0, 1, h, C_SEP);
        if (g_set.fl_side) tri(ax + S(3), cy - S(7), ax + S(3), cy + S(7), ax - S(4), cy, ac);
        else tri(ax - S(3), cy - S(7), ax - S(3), cy + S(7), ax + S(4), cy, ac);
    } else {
        int i;
        fill(0, 0, w, h, C_SEP);
        fill(1, 1, w - 2, h - 2, C_CARD);
        for (i = 0; i < 3; i++)
            if (g_fdown == i && !g_fdrag) fill(1, 1 + i * FPART, w - 2, FPART - 2, C_PRESS);
        fill(S(6), FPART, w - S(12), 1, C_SEP);
        fill(S(6), FPART * 2, w - S(12), 1, C_SEP);
        /* 1: 캡처 */
        icon_camera(w / 2, FPART / 2, S(11), g_floatFlash ? C_OK : C_TEXT, (g_fdown == 0 && !g_fdrag) ? C_PRESS : C_CARD);
        /* 2: 녹화 */
        if (R.on) {
            wchar_t t[16];
            fill(1, FPART + 1, w - 2, FPART - 2, C_REC);
            rrect(w / 2 - S(7), FPART + S(7), S(14), S(14), S(2), C_TEXT);
            time_text(t, 16, R.elapsed);
            text(fSmall, C_TEXT, 0, FPART + S(24), w, S(16), t, 1);
        } else {
            COLORREF b = (g_fdown == 1 && !g_fdrag) ? C_PRESS : C_CARD;
            ring(w / 2, FPART + FPART / 2, S(12), S(2), C_TEXT, b);
            circle(w / 2, FPART + FPART / 2, S(7), C_REC);
        }
        /* 3: 접기 (가장자리 쪽 화살표) */
        {
            int cy = FPART * 2 + FPART / 2 - S(6), cx = w / 2;
            if (g_set.fl_side) tri(cx - S(5), cy - S(7), cx - S(5), cy + S(7), cx + S(6), cy, C_SUB);
            else tri(cx + S(5), cy - S(7), cx + S(5), cy + S(7), cx - S(6), cy, C_SUB);
            text(fSmall, C_SUB, 0, FPART * 2 + S(24), w, S(16), L"숨기기", 1);
        }
    }
    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, ob);
    DeleteObject(bmp);
    DeleteDC(mem);
    g_dc = old;
}

static void show_main(void);

static LRESULT CALLBACK float_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        float_paint(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN: {
        POINT p;
        p.x = (short)LOWORD(lp); p.y = (short)HIWORD(lp);
        track_fg();
        g_fdown = g_set.fl_col ? 9 : (p.y < FPART ? 0 : p.y < FPART * 2 ? 1 : 2);
        ClientToScreen(hwnd, &p);
        g_fdownPt = p;
        g_fwinPt.x = g_set.fl_x; g_fwinPt.y = g_set.fl_y;
        g_rawX = g_set.fl_x;
        g_fdrag = 0; g_flong = 0;
        SetCapture(hwnd);
        if (!g_set.fl_col) SetTimer(g_hwnd, T_LONG, 800, NULL);
        float_redraw();
        return 0;
    }
    case WM_MOUSEMOVE:
        if (GetCapture() == hwnd) {
            POINT p;
            int dx, dy;
            p.x = (short)LOWORD(lp); p.y = (short)HIWORD(lp);
            ClientToScreen(hwnd, &p);
            dx = p.x - g_fdownPt.x; dy = p.y - g_fdownPt.y;
            if (!g_fdrag && (dx > S(8) || dx < -S(8) || dy > S(8) || dy < -S(8))) {
                g_fdrag = 1;
                KillTimer(g_hwnd, T_LONG);
            }
            if (g_fdrag) {
                if (g_set.fl_col) {
                    /* 탭: 위아래로만 움직임, 안쪽으로 끌면 펼침 */
                    int in = g_set.fl_side ? -dx : dx;
                    if (in > S(24)) {
                        ReleaseCapture();
                        g_fdown = -1; g_fdrag = 0;
                        float_expand();
                        save_settings();
                        return 0;
                    }
                    g_set.fl_y = g_fwinPt.y + dy;
                } else {
                    g_rawX = g_fwinPt.x + dx;
                    g_set.fl_x = g_rawX; g_set.fl_y = g_fwinPt.y + dy;
                }
                float_place();
                SetWindowPos(hwnd, HWND_TOPMOST, g_set.fl_x, g_set.fl_y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
        return 0;
    case WM_LBUTTONUP: {
        int part = g_fdown;
        KillTimer(g_hwnd, T_LONG);
        ReleaseCapture();
        g_fdown = -1;
        if (g_fdrag) {
            /* 화면 밖으로 밀었으면 그쪽으로 접기 */
            int sw = GetSystemMetrics(SM_CXSCREEN);
            if (!g_set.fl_col && g_rawX + FBW > sw + FBW / 3) float_collapse(1);
            else if (!g_set.fl_col && g_rawX < -FBW / 3) float_collapse(0);
            else if (!g_set.fl_col) g_set.fl_side = (g_set.fl_x + FBW / 2) > sw / 2;
            save_settings();
        } else if (!g_flong) {
            g_floatFlash = 0;
            if (part == 9) { float_expand(); save_settings(); }
            else if (part == 0) shot_start();
            else if (part == 1) rec_toggle();
            else if (part == 2) { float_collapse(-1); save_settings(); }
        }
        g_fdrag = 0; g_flong = 0;
        float_redraw();
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ------------------------------------------------------------------ */
/* 하드웨어 단추                                                        */
/* ------------------------------------------------------------------ */
static void keys_unreg(void)
{
    UnregisterHotKey(g_hwnd, HK_SHOT);
    UnregisterHotKey(g_hwnd, HK_REC);
}
static void keys_reg(void)
{
    keys_unreg();
    if (g_set.key_shot) {
        if (pUnreg) pUnreg(0, (UINT)g_set.key_shot);
        RegisterHotKey(g_hwnd, HK_SHOT, 0, (UINT)g_set.key_shot);
    }
    if (g_set.key_rec && g_set.key_rec != g_set.key_shot) {
        if (pUnreg) pUnreg(0, (UINT)g_set.key_rec);
        RegisterHotKey(g_hwnd, HK_REC, 0, (UINT)g_set.key_rec);
    }
}
static void key_name(int vk, wchar_t *out, int n)
{
    if (!vk) { wcscpy(out, L"없음"); return; }
    if (vk >= 0xC1 && vk <= 0xCF) _snwprintf(out, n, L"앱 단추 %d", vk - 0xC0);
    else if (vk >= 'A' && vk <= 'Z') _snwprintf(out, n, L"글자 %c", vk);
    else if (vk >= '0' && vk <= '9') _snwprintf(out, n, L"숫자 %c", vk);
    else if (vk == VK_RETURN) wcscpy(out, L"확인(가운데)");
    else if (vk == VK_UP) wcscpy(out, L"위");
    else if (vk == VK_DOWN) wcscpy(out, L"아래");
    else if (vk == VK_LEFT) wcscpy(out, L"왼쪽");
    else if (vk == VK_RIGHT) wcscpy(out, L"오른쪽");
    else if (vk == VK_SPACE) wcscpy(out, L"스페이스");
    else _snwprintf(out, n, L"단추 %d", vk);
}

/* ------------------------------------------------------------------ */
/* 갤러리                                                              */
/* ------------------------------------------------------------------ */
#define MAX_FILES 600
typedef struct {
    wchar_t name[64];
    DWORD size;
    SYSTEMTIME st;
    int video;
} GFile;
static GFile *g_files;
static int g_nfiles;

static int cmp_files(const void *a, const void *b)
{
    return -wcscmp(((const GFile *)a)->name, ((const GFile *)b)->name);   /* 새것 먼저 */
}

static int ext_is(const wchar_t *n, const wchar_t *e)
{
    const wchar_t *d = wcsrchr(n, L'.');
    return d && !_wcsicmp(d + 1, e);
}

static void scan_files(void)
{
    WIN32_FIND_DATAW fd;
    HANDLE h;
    wchar_t pat[MAX_PATH];
    if (!g_files) g_files = (GFile *)malloc(sizeof(GFile) * MAX_FILES);
    g_nfiles = 0;
    if (!g_files) return;
    _snwprintf(pat, MAX_PATH, L"%s\\*", g_dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        GFile *f;
        FILETIME lt;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (!ext_is(fd.cFileName, L"png") && !ext_is(fd.cFileName, L"jpg") && !ext_is(fd.cFileName, L"avi")) continue;
        if (wcslen(fd.cFileName) >= 64 || g_nfiles >= MAX_FILES) continue;
        f = &g_files[g_nfiles++];
        wcscpy(f->name, fd.cFileName);
        f->size = fd.nFileSizeLow;
        f->video = ext_is(fd.cFileName, L"avi");
        FileTimeToLocalFileTime(&fd.ftLastWriteTime, &lt);
        FileTimeToSystemTime(&lt, &f->st);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (g_nfiles > 1) qsort(g_files, (size_t)g_nfiles, sizeof(GFile), cmp_files);
}

/* ------------------------------------------------------------------ */
/* 보기 / 재생                                                          */
/* ------------------------------------------------------------------ */
typedef struct { DWORD off, len; } Ent;
typedef struct {
    HANDLE fh;
    int w, h;
    DWORD rate, scale;        /* 초당 장면 = rate/scale */
    Ent *vid; int nvid;
    Ent *aud; int naud;
    int arate, ach;
    DWORD abytes;
    unsigned char *fbuf; DWORD fcap;
} Vid;
static Vid V;
static int g_vi = -1;             /* 보고 있는 파일 */
static HDC g_vdc;
static HBITMAP g_vbmp, g_vold;
static int g_vw, g_vh;            /* 캐시 크기 */
static int g_viewOk;              /* 0 못 엶, 1 엶 */
static int g_play, g_shown = -1;
static DWORD g_posMs, g_t0, g_durMs;
static HWAVEOUT g_hwo;
#define PB_N   6
#define PB_LEN 16384
static WAVEHDR g_pwh[PB_N];
static char *g_pbuf;
static int g_aChunk; static DWORD g_aOff;
static int g_uiHide;              /* 재생 화면에서 단추 숨김 */

static DWORD rd32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((DWORD)p[3] << 24); }

static int fread_at(HANDLE h, DWORD off, void *buf, DWORD len)
{
    DWORD got = 0;
    if (SetFilePointer(h, (LONG)off, NULL, FILE_BEGIN) == 0xFFFFFFFF) return 0;
    return ReadFile(h, buf, len, &got, NULL) && got == len;
}

static void vid_close(void)
{
    if (V.fh && V.fh != INVALID_HANDLE_VALUE) CloseHandle(V.fh);
    free(V.vid); free(V.aud); free(V.fbuf);
    memset(&V, 0, sizeof(V));
}

/* 우리 AVI (그리고 보통 MJPEG AVI) 열기 */
static int vid_open(const wchar_t *path)
{
    unsigned char hd[12], *buf = NULL;
    DWORD fsize, pos = 12, movi = 0, i;
    int vstream = -1, astream = -1, sidx = 0;
    vid_close();
    V.fh = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (V.fh == INVALID_HANDLE_VALUE) { V.fh = NULL; return 0; }
    fsize = GetFileSize(V.fh, NULL);
    if (!fread_at(V.fh, 0, hd, 12) || memcmp(hd, "RIFF", 4) || memcmp(hd + 8, "AVI ", 4)) return 0;
    while (pos + 8 <= fsize) {
        DWORD sz;
        if (!fread_at(V.fh, pos, hd, 12)) break;
        sz = rd32(hd + 4);
        if (!memcmp(hd, "LIST", 4) && !memcmp(hd + 8, "hdrl", 4) && sz < 65536) {
            DWORD p = 4, q;
            buf = (unsigned char *)malloc(sz);
            if (!buf || !fread_at(V.fh, pos + 8, buf, sz)) { free(buf); return 0; }
            /* strl 들 */
            while (p + 8 <= sz) {
                DWORD csz = rd32(buf + p + 4);
                if (!memcmp(buf + p, "LIST", 4) && !memcmp(buf + p + 8, "strl", 4)) {
                    q = p + 12;
                    while (q + 8 <= p + 8 + csz && q + 8 <= sz) {
                        DWORD ssz = rd32(buf + q + 4);
                        if (!memcmp(buf + q, "strh", 4) && ssz >= 48) {
                            if (!memcmp(buf + q + 8, "vids", 4) && vstream < 0) {
                                vstream = sidx;
                                V.scale = rd32(buf + q + 8 + 20);
                                V.rate = rd32(buf + q + 8 + 24);
                            } else if (!memcmp(buf + q + 8, "auds", 4) && astream < 0) astream = sidx;
                        } else if (!memcmp(buf + q, "strf", 4)) {
                            if (sidx == vstream && ssz >= 12) {
                                V.w = (int)rd32(buf + q + 12);
                                V.h = (int)rd32(buf + q + 16);
                                if (V.h < 0) V.h = -V.h;
                            } else if (sidx == astream && ssz >= 16) {
                                if ((buf[q + 8] | (buf[q + 9] << 8)) == 1 && (buf[q + 22] | (buf[q + 23] << 8)) == 16) {
                                    V.ach = buf[q + 10] | (buf[q + 11] << 8);
                                    V.arate = (int)rd32(buf + q + 12);
                                } else astream = -2;   /* PCM 아니면 소리 없이 */
                            }
                        }
                        q += 8 + ((ssz + 1) & ~1u);
                    }
                    sidx++;
                }
                p += 8 + ((csz + 1) & ~1u);
            }
            free(buf); buf = NULL;
        } else if (!memcmp(hd, "LIST", 4) && !memcmp(hd + 8, "movi", 4)) {
            movi = pos + 8;   /* 'movi' 글자 위치 */
        } else if (!memcmp(hd, "idx1", 4) && sz < 64 * 1024 * 1024) {
            DWORD n = sz / 16, base = 0;
            char vid_id[2], aud_id[2];
            buf = (unsigned char *)malloc(sz);
            if (!buf || !fread_at(V.fh, pos + 8, buf, sz)) { free(buf); return 0; }
            V.vid = (Ent *)malloc(sizeof(Ent) * (n + 1));
            V.aud = (Ent *)malloc(sizeof(Ent) * (n + 1));
            if (!V.vid || !V.aud) { free(buf); return 0; }
            vid_id[0] = (char)('0' + vstream / 10); vid_id[1] = (char)('0' + vstream % 10);
            aud_id[0] = (char)('0' + astream / 10); aud_id[1] = (char)('0' + astream % 10);
            if (n && rd32(buf + 8) < movi) base = movi;   /* 'movi' 기준 상대 위치 */
            for (i = 0; i < n; i++) {
                const unsigned char *e = buf + i * 16;
                DWORD off = rd32(e + 8) + base + 8, len = rd32(e + 12);
                if (vstream >= 0 && e[0] == vid_id[0] && e[1] == vid_id[1] && (e[2] == 'd')) {
                    V.vid[V.nvid].off = off; V.vid[V.nvid].len = len; V.nvid++;
                    if (len > V.fcap) V.fcap = len;
                } else if (astream >= 0 && e[0] == aud_id[0] && e[1] == aud_id[1] && e[2] == 'w') {
                    V.aud[V.naud].off = off; V.aud[V.naud].len = len; V.naud++;
                    V.abytes += len;
                }
            }
            free(buf); buf = NULL;
        }
        pos += 8 + ((sz + 1) & ~1u);
    }
    if (vstream < 0 || V.nvid == 0 || V.w <= 0 || V.h <= 0) return 0;
    if (!V.rate || !V.scale) { V.rate = 10; V.scale = 1; }
    if (astream < 0 || !V.arate) V.naud = 0;
    V.fbuf = (unsigned char *)malloc(V.fcap + 16);
    return V.fbuf != NULL;
}

static void cache_free(void)
{
    if (g_vdc) { SelectObject(g_vdc, g_vold); DeleteObject(g_vbmp); DeleteDC(g_vdc); }
    g_vdc = NULL; g_vbmp = NULL; g_vw = g_vh = 0;
}
static void cache_make(int w, int h)
{
    HDC sdc;
    if (g_vdc && g_vw == w && g_vh == h) return;
    cache_free();
    sdc = GetDC(g_hwnd);
    g_vdc = CreateCompatibleDC(sdc);
    g_vbmp = CreateCompatibleBitmap(sdc, w, h);
    ReleaseDC(g_hwnd, sdc);
    g_vold = (HBITMAP)SelectObject(g_vdc, g_vbmp);
    g_vw = w; g_vh = h;
    {
        RECT r; HBRUSH b = (HBRUSH)GetStockObject(BLACK_BRUSH);
        r.left = 0; r.top = 0; r.right = w; r.bottom = h;
        FillRect(g_vdc, &r, b);
    }
}

static void fit_rect(int iw, int ih, int aw, int ah, RECT *r)
{
    int w = aw, h = ah;
    if (iw <= 0 || ih <= 0) { iw = aw; ih = ah; }
    if ((long)iw * ah > (long)ih * aw) h = (int)((long)ih * aw / iw);
    else w = (int)((long)iw * ah / ih);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    r->left = (aw - w) / 2; r->top = (ah - h) / 2;
    r->right = r->left + w; r->bottom = r->top + h;
}

static int view_h(void) { return H; }

/* 사진: 캐시 비트맵에 그려 둠 */
static void view_load_image(void)
{
    wchar_t path[MAX_PATH];
    IFac *f = factory();
    IImg *img = NULL;
    SIZE sz;
    RECT r;
    cache_make(W, view_h());
    g_viewOk = 0;
    if (!f) return;
    _snwprintf(path, MAX_PATH, L"%s\\%s", g_dir, g_files[g_vi].name);
    if (f->v->CreateImageFromFile(f, path, &img) != S_OK || !img) return;
    sz.cx = sz.cy = 0;
    img->v->GetPhysicalDimension(img, &sz);
    fit_rect(sz.cx, sz.cy, g_vw, g_vh - S(66), &r);
    OffsetRect(&r, 0, S(26));
    img->v->Draw(img, g_vdc, &r, NULL);
    img->v->Release(img);
    g_viewOk = 1;
}

/* 영상 장면 하나를 캐시에 */
static void view_draw_frame(int fi)
{
    IFac *f = factory();
    IImg *img = NULL;
    RECT r;
    if (!f || fi < 0 || fi >= V.nvid || !V.vid[fi].len) return;
    if (!fread_at(V.fh, V.vid[fi].off, V.fbuf, V.vid[fi].len)) return;
    if (f->v->CreateImageFromBuffer(f, V.fbuf, V.vid[fi].len, 0, &img) != S_OK || !img) return;
    fit_rect(V.w, V.h, g_vw, g_vh, &r);
    img->v->Draw(img, g_vdc, &r, NULL);
    img->v->Release(img);
    g_shown = fi;
}

static int frame_at(DWORD ms)
{
    int fi = (int)((unsigned long long)ms * V.rate / ((unsigned long long)V.scale * 1000));
    if (fi >= V.nvid) fi = V.nvid - 1;
    if (fi < 0) fi = 0;
    while (fi > 0 && V.vid[fi].len == 0) fi--;     /* 빈 장면 = 앞 장면 */
    return fi;
}

/* 소리 */
static void aud_fill(WAVEHDR *h)
{
    DWORD got = 0;
    while (got < PB_LEN && g_aChunk < V.naud) {
        DWORD left = V.aud[g_aChunk].len - g_aOff, take = PB_LEN - got;
        if (take > left) take = left;
        if (take && !fread_at(V.fh, V.aud[g_aChunk].off + g_aOff, h->lpData + got, take)) { g_aChunk = V.naud; break; }
        got += take; g_aOff += take;
        if (g_aOff >= V.aud[g_aChunk].len) { g_aChunk++; g_aOff = 0; }
    }
    h->dwBufferLength = got & ~1u;
}
static void aud_stop(void)
{
    int i;
    if (!g_hwo) return;
    waveOutReset(g_hwo);
    for (i = 0; i < PB_N; i++) waveOutUnprepareHeader(g_hwo, &g_pwh[i], sizeof(WAVEHDR));
    waveOutClose(g_hwo);
    g_hwo = NULL;
    {   /* 멈출 때 쌓인 '다 들었음' 알림 버리기 */
        MSG m;
        while (PeekMessageW(&m, g_hwnd, MM_WOM_DONE, MM_WOM_DONE, PM_REMOVE)) ;
    }
}
static void aud_start(DWORD ms)
{
    WAVEFORMATEX wf;
    DWORD target, acc = 0;
    int i;
    aud_stop();
    if (!V.naud) return;
    if (!g_pbuf) g_pbuf = (char *)malloc(PB_N * PB_LEN);
    if (!g_pbuf) return;
    memset(&wf, 0, sizeof(wf));
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = (WORD)V.ach;
    wf.nSamplesPerSec = (DWORD)V.arate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = (WORD)(2 * V.ach);
    wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;
    if (waveOutOpen(&g_hwo, WAVE_MAPPER, &wf, (DWORD_PTR)g_hwnd, 0, CALLBACK_WINDOW) != MMSYSERR_NOERROR) { g_hwo = NULL; return; }
    target = (DWORD)((unsigned long long)ms * wf.nAvgBytesPerSec / 1000) & ~(DWORD)(wf.nBlockAlign - 1);
    g_aChunk = 0; g_aOff = 0;
    while (g_aChunk < V.naud && acc + V.aud[g_aChunk].len <= target) { acc += V.aud[g_aChunk].len; g_aChunk++; }
    if (g_aChunk < V.naud) g_aOff = target - acc;
    for (i = 0; i < PB_N; i++) {
        memset(&g_pwh[i], 0, sizeof(WAVEHDR));
        g_pwh[i].lpData = g_pbuf + i * PB_LEN;
        aud_fill(&g_pwh[i]);
        g_pwh[i].dwFlags = 0;
        if (!g_pwh[i].dwBufferLength) { g_pwh[i].dwBufferLength = PB_LEN; g_pwh[i].dwUser = 1; continue; }
        waveOutPrepareHeader(g_hwo, &g_pwh[i], sizeof(WAVEHDR));
        waveOutWrite(g_hwo, &g_pwh[i], sizeof(WAVEHDR));
    }
}
static void aud_done(HWAVEOUT hw, WAVEHDR *h)
{
    if (!g_hwo || hw != g_hwo || !g_play) return;
    waveOutUnprepareHeader(g_hwo, h, sizeof(WAVEHDR));
    h->dwBufferLength = PB_LEN;
    aud_fill(h);
    if (!h->dwBufferLength) return;
    h->dwFlags = 0;
    waveOutPrepareHeader(g_hwo, h, sizeof(WAVEHDR));
    waveOutWrite(g_hwo, h, sizeof(WAVEHDR));
}

static void play_stop(void)
{
    if (g_play) g_posMs = GetTickCount() - g_t0;
    g_play = 0;
    KillTimer(g_hwnd, T_PLAY);
    aud_stop();
}
static void play_start(void)
{
    DWORD iv;
    if (g_posMs >= g_durMs) g_posMs = 0;
    g_play = 1;
    g_t0 = GetTickCount() - g_posMs;
    aud_start(g_posMs);
    iv = V.scale * 1000 / (V.rate ? V.rate : 10);
    if (iv > 66) iv = 66;
    if (iv < 30) iv = 30;
    SetTimer(g_hwnd, T_PLAY, iv, NULL);
}
static void play_seek(DWORD ms)
{
    int was = g_play;
    play_stop();
    g_posMs = ms > g_durMs ? g_durMs : ms;
    view_draw_frame(frame_at(g_posMs));
    if (was) play_start();
    redraw();
}
static void play_tick(void)
{
    int fi;
    if (!g_play) return;
    g_posMs = GetTickCount() - g_t0;
    if (g_posMs >= g_durMs) {
        g_posMs = g_durMs;
        play_stop();
        g_uiHide = 0;
        redraw();
        return;
    }
    fi = frame_at(g_posMs);
    if (fi != g_shown) view_draw_frame(fi);
    keep_awake();
    redraw();
}

static void view_close(void)
{
    play_stop();
    vid_close();
    cache_free();
    g_vi = -1;
}

static void view_open(int i)
{
    view_close();
    if (i < 0 || i >= g_nfiles) return;
    g_vi = i;
    g_scr = SCR_VIEW;
    g_delArm = 0;
    g_uiHide = 0;
    g_posMs = 0; g_shown = -1; g_durMs = 0;
    if (g_files[i].video) {
        wchar_t path[MAX_PATH];
        _snwprintf(path, MAX_PATH, L"%s\\%s", g_dir, g_files[i].name);
        cache_make(W, view_h());
        g_viewOk = vid_open(path) && factory();
        if (g_viewOk) {
            g_durMs = (DWORD)((unsigned long long)V.nvid * V.scale * 1000 / V.rate);
            view_draw_frame(frame_at(0));
            play_start();
            g_uiHide = 1;
        }
    } else view_load_image();
    redraw();
}

static void view_delete(void)
{
    wchar_t path[MAX_PATH];
    int i = g_vi;
    if (i < 0) return;
    _snwprintf(path, MAX_PATH, L"%s\\%s", g_dir, g_files[i].name);
    view_close();
    DeleteFileW(path);
    scan_files();
    if (g_nfiles == 0) { g_scr = SCR_GAL; redraw(); return; }
    if (i >= g_nfiles) i = g_nfiles - 1;
    view_open(i);
}

/* ------------------------------------------------------------------ */
/* 화면: 처음                                                          */
/* ------------------------------------------------------------------ */
static void draw_header(const wchar_t *title, const wchar_t *sub)
{
    text(fBig, C_TEXT, S(12), S(4), W - S(24), S(34), title, 0);
    if (sub) text(fSmall, C_SUB, S(12), S(4), W - S(24), S(34), sub, 2);
}

static void big_button(int x, int y, int w, int h, int id, int kind, const wchar_t *t1, const wchar_t *t2, COLORREF bg)
{
    int ic = h / 2, cx = x + S(14) + S(20), cy = y + ic;
    rrect(x, y, w, h, S(12), pressed(id, bg));
    if (kind == 0) icon_camera(cx, cy, S(14), C_TEXT, pressed(id, bg));
    else if (kind == 1) {
        ring(cx, cy, S(15), S(2), C_TEXT, pressed(id, bg));
        circle(cx, cy, S(9), C_REC);
    } else rrect(cx - S(10), cy - S(10), S(20), S(20), S(3), C_TEXT);
    text(fHead, C_TEXT, x + S(62), y + S(8), w - S(68), h / 2 - S(6), t1, 0);
    text(fSmall, kind == 2 ? C_TEXT : C_SUB, x + S(62), y + h / 2, w - S(68), h / 2 - S(8), t2, 0);
    hit_add(x, y, w, h, id);
}

/* 작은 단추 (제목 + 작은 글) */
static void tile(int x, int y, int w, int h, int id, const wchar_t *t1, const wchar_t *t2, COLORREF c2)
{
    rrect(x, y, w, h, S(10), pressed(id, C_CARD));
    if (t2) {
        text(fBold, C_TEXT, x + S(8), y + S(3), w - S(14), h / 2, t1, 0);
        text(fSmall, c2, x + S(8), y + h / 2, w - S(14), h / 2 - S(3), t2, 0);
    } else text(fBold, C_TEXT, x, y, w, h, t1, 1);
    hit_add(x, y, w, h, id);
}

static void draw_main(void)
{
    wchar_t s1[120], s2[120], s3[120], fs[24], cnt[20];
    int x = S(10), w = W - S(20), y, hw, bottom = H - S(40);
    /* 세로가 짧은 화면(가로 화면 등)은 단추를 옆으로 나란히 */
    int compact = H < S(330);
    int bh = compact ? S(62) : S(68);
    draw_header(APP_TITLE, L"M480Cap " APP_VER);
    y = S(42);
    if (DELAYS[g_set.delay]) _snwprintf(s2, 120, L"%d초 뒤 · %s%s", DELAYS[g_set.delay], g_set.fmt ? L"JPG" : L"PNG",
                                        g_set.sscale == 2 ? L" · 3배" : g_set.sscale == 1 ? L" · 2배" : L"");
    else _snwprintf(s2, 120, L"바로 찍기 · %s%s", g_set.fmt ? L"JPG" : L"PNG",
                    g_set.sscale == 2 ? L" · 3배" : g_set.sscale == 1 ? L" · 2배" : L"");
    if (R.on) {
        wchar_t t[20], sz[20];
        time_text(t, 20, R.elapsed);
        size_text(sz, 20, R.bytes);
        _snwprintf(s1, 120, L"녹화 끝내기 %s", t);
        _snwprintf(s3, 120, L"%lu장 · %s%s", (unsigned long)R.shots, sz,
                   R.mic == 1 ? L" · 마이크" : R.mic == 2 ? L" · 앱 소리" : L"");
    } else {
        wcscpy(s1, L"화면 녹화");
        _snwprintf(s3, 120, L"%s · 초당 %d장%s", g_set.size ? L"원본" : L"절반", FPSS[g_set.fps],
                   g_set.mic == 1 ? L" · 마이크" : g_set.mic == 2 ? L" · 앱 소리" : L"");
    }
    _snwprintf(cnt, 20, L"%d개", g_nfiles);
    if (compact) {
        /* 제목 줄 오른쪽에 숨기기·종료, 아래 줄 없음 */
        int bw2 = S(52);
        fill(0, 0, W, S(40), C_BG);
        text(fHead, C_TEXT, x + S(2), S(4), w - bw2 * 2 - S(10), S(32), APP_TITLE, 0);
        button(W - S(10) - bw2 * 2 - S(4), S(6), bw2, S(28), B_HIDE, L"숨기기", C_CARD, C_TEXT);
        button(W - S(10) - bw2, S(6), bw2, S(28), B_QUIT, L"종료", C_CARD, C_SUB);
        y = S(40);
        bh = (H - y - S(44) - S(16)) / 2;
        if (bh > S(62)) bh = S(62);
        if (bh < S(40)) bh = S(40);
        big_button(x, y, w, bh, B_SHOT, 0, L"화면 캡처", s2, C_CARD);
        y += bh + S(6);
        big_button(x, y, w, bh, B_REC, R.on ? 2 : 1, s1, s3, R.on ? C_REC : C_CARD);
        y += bh + S(8);
        hw = (w - S(12)) / 3;
        tile(x, y, hw, S(44), B_FLOAT, L"단추", g_set.fl_on ? L"켜짐" : L"꺼짐", g_set.fl_on ? C_OK : C_DIM);
        tile(x + hw + S(6), y, hw, S(44), B_GAL, L"갤러리", cnt, C_SUB);
        tile(x + (hw + S(6)) * 2, y, w - (hw + S(6)) * 2, S(44), B_SET, L"설정", L"저장 폴더", C_SUB);
        y += S(50);
        if (y + S(16) <= H - S(2)) {
            _snwprintf(s1, 120, L"저장: %s", g_dir);
            text(fSmall, C_SUB, x + S(4), y, w - S(8), S(16), s1, 0);
        }
        return;
    } else {
        big_button(x, y, w, bh, B_SHOT, 0, L"화면 캡처", s2, C_CARD);
        y += bh + S(8);
        big_button(x, y, w, bh, B_REC, R.on ? 2 : 1, s1, s3, R.on ? C_REC : C_CARD);
        y += bh + S(10);
        hw = (w - S(8)) / 2;
        tile(x, y, hw, S(44), B_FLOAT, L"떠 있는 단추", g_set.fl_on ? L"켜짐" : L"꺼짐", g_set.fl_on ? C_OK : C_DIM);
        tile(x + hw + S(8), y, w - hw - S(8), S(44), B_GAL, L"갤러리", cnt, C_SUB);
        y += S(52);
        tile(x, y, w, S(40), B_SET, L"설정 (저장 폴더·소리·단추)", NULL, C_SUB);
        y += S(48);
        free_space_text(fs, 24);
        _snwprintf(s1, 120, L"저장 위치: %s\n남은 공간: %s", g_dir, fs);
        if (y + S(30) < bottom) para(fSmall, C_SUB, x + S(4), y, w - S(8), s1, 1);
    }
    hw = (w - S(4)) / 2;
    button(x, H - S(38), hw, S(32), B_HIDE, L"숨기기", C_CARD, C_TEXT);
    button(x + hw + S(4), H - S(38), w - hw - S(4), S(32), B_QUIT, L"종료", C_CARD, C_SUB);
}

/* ------------------------------------------------------------------ */
/* 화면: 설정                                                          */
/* ------------------------------------------------------------------ */
static int set_row(int y, int id, const wchar_t *lab, const wchar_t *val, COLORREF vc)
{
    int x = S(10), w = W - S(20), h = S(40);
    rrect(x, y, w, h, S(8), pressed(id, C_CARD));
    text(fBold, C_TEXT, x + S(12), y, w / 2, h, lab, 0);
    text(fNorm, vc, x + w / 2, y, w / 2 - S(12), h, val, 2);
    hit_add(x, y, w, h, id);
    return y + h + S(6);
}

static void draw_settings(void)
{
    wchar_t v[40];
    int y, top = S(42);
    HRGN rg;
    draw_header(L"설정", L"누르면 바뀜");
    rg = CreateRectRgn(0, top, W, H - S(44));
    SelectClipRgn(g_dc, rg);
    y = top - g_scroll;
    text(fSmall, C_ACCENT, S(14), y, W, S(20), L"저장", 0); y += S(22);
    y = set_row(y, B_S_DIR, L"저장 폴더", g_dir, C_LINE);
    text(fSmall, C_ACCENT, S(14), y, W, S(20), L"캡처", 0); y += S(22);
    y = set_row(y, B_S_FMT, L"저장 형식", g_set.fmt ? L"JPG (작게)" : L"PNG (원본 화질)", C_LINE);
    y = set_row(y, B_S_SCALE, L"사진 크기", g_set.sscale == 2 ? L"3배 (크게 봐도 선명)" : g_set.sscale == 1 ? L"2배 (크게 봐도 선명)" : L"원본",
                g_set.sscale ? C_OK : C_LINE);
    if (DELAYS[g_set.delay]) _snwprintf(v, 40, L"%d초 뒤", DELAYS[g_set.delay]); else wcscpy(v, L"바로");
    y = set_row(y, B_S_DELAY, L"찍는 때", v, C_LINE);
    text(fSmall, C_ACCENT, S(14), y, W, S(20), L"녹화", 0); y += S(22);
    y = set_row(y, B_S_SIZE, L"영상 크기", g_set.size ? L"원본 (느림)" : L"절반 (빠름)", C_LINE);
    _snwprintf(v, 40, L"%d장", FPSS[g_set.fps]);
    y = set_row(y, B_S_FPS, L"초당 장면", v, C_LINE);
    y = set_row(y, B_S_QUAL, L"화질", g_set.qual ? L"높음" : L"보통", C_LINE);
    y = set_row(y, B_S_MIC, L"녹음할 소리", g_set.mic == 2 ? L"앱 소리 (게임)" : g_set.mic == 1 ? L"마이크" : L"안 함",
                g_set.mic ? C_OK : C_SUB);
    y = set_row(y, B_S_LOG, L"소리 기록 보기", L"문제 확인용", C_SUB);
    y = set_row(y, B_S_FLHIDE, L"녹화하면 단추 접기", g_set.fl_hide ? L"접기 (화살표만)" : L"그대로", C_LINE);
    text(fSmall, C_ACCENT, S(14), y, W, S(20), L"단추 지정 (다시 누르면 지움)", 0); y += S(22);
    if (g_assign == 1) wcscpy(v, L"단추를 누르세요…"); else key_name(g_set.key_shot, v, 40);
    y = set_row(y, B_S_KSHOT, L"캡처 키", v, g_assign == 1 ? C_WARN : C_LINE);
    if (g_assign == 2) wcscpy(v, L"단추를 누르세요…"); else key_name(g_set.key_rec, v, 40);
    y = set_row(y, B_S_KREC, L"녹화 키", v, g_assign == 2 ? C_WARN : C_LINE);
    y += para(fSmall, C_DIM, S(14), y, W - S(28),
              L"· 지정한 단추는 다른 앱을 쓰는 중에도 바로 캡처/녹화합니다 (원래 기능 대신).\n"
              L"· 녹화 키는 한 번 = 시작, 한 번 더 = 끝.\n"
              L"· 앱 소리: 녹화를 시작할 때 앞에 있던 앱(게임·에뮬레이터)의 소리를 그대로 넣습니다. "
              L"처음 1~2초는 소리 형식을 알아내느라 조용할 수 있습니다.", 1) + S(8);
    g_contentH = y + g_scroll - top;
    SelectClipRgn(g_dc, NULL);
    DeleteObject(rg);
    button(S(10), H - S(38), W - S(20), S(32), B_BACK, L"← 돌아가기", C_CARD, C_TEXT);
}

/* ------------------------------------------------------------------ */
/* 화면: 갤러리                                                         */
/* ------------------------------------------------------------------ */
#define ROW_H S(50)
static void draw_gallery(void)
{
    wchar_t s[120], sz[20];
    int i, y, top = S(42), x = S(10), w = W - S(20), hw;
    HRGN rg;
    _snwprintf(s, 120, L"%d개", g_nfiles);
    draw_header(L"갤러리", s);
    rg = CreateRectRgn(0, top, W, H - S(44));
    SelectClipRgn(g_dc, rg);
    y = top - g_scroll;
    if (!g_nfiles) {
        para(fNorm, C_SUB, x + S(4), y + S(20), w - S(8), L"아직 찍은 사진·영상이 없습니다.\n처음 화면에서 [화면 캡처]나 [화면 녹화]를 눌러 보세요.", 1);
    }
    for (i = 0; i < g_nfiles; i++, y += ROW_H + S(4)) {
        GFile *f = &g_files[i];
        if (y + ROW_H < top || y > H) continue;
        rrect(x, y, w, ROW_H, S(8), pressed(B_ITEM + i, C_CARD));
        if (f->video) icon_film(x + S(10), y + S(13), S(30), S(24), C_ACCENT);
        else icon_image(x + S(10), y + S(13), S(30), S(24), C_LINE);
        text(fBold, C_TEXT, x + S(50), y + S(5), w - S(58), S(22), f->name, 0);
        size_text(sz, 20, f->size);
        _snwprintf(s, 120, L"%04d-%02d-%02d %02d:%02d · %s · %s", f->st.wYear, f->st.wMonth, f->st.wDay,
                   f->st.wHour, f->st.wMinute, sz, f->video ? L"영상" : L"사진");
        text(fSmall, C_SUB, x + S(50), y + S(26), w - S(58), S(20), s, 0);
        hit_add(x, y, w, ROW_H, B_ITEM + i);
    }
    g_contentH = y + g_scroll - top;
    SelectClipRgn(g_dc, NULL);
    DeleteObject(rg);
    hw = (w - S(4)) / 2;
    button(x, H - S(38), hw, S(32), B_BACK, L"← 돌아가기", C_CARD, C_TEXT);
    button(x + hw + S(4), H - S(38), w - hw - S(4), S(32), B_G_REFRESH, L"새로 고침", C_CARD, C_TEXT);
}

/* ------------------------------------------------------------------ */
/* 화면: 저장 폴더 고르기                                               */
/* ------------------------------------------------------------------ */
#define MAX_BDIRS 300
static wchar_t g_bpath[MAX_PATH];            /* "" = 맨 위(\) */
static wchar_t (*g_bdirs)[80];
static unsigned char g_bcard[MAX_BDIRS];
static int g_nbdirs;

static int cmp_names(const void *a, const void *b) { return _wcsicmp((const wchar_t *)a, (const wchar_t *)b); }

static void browse_scan(void)
{
    WIN32_FIND_DATAW fd;
    HANDLE h;
    wchar_t pat[MAX_PATH];
    int i, j;
    if (!g_bdirs) g_bdirs = (wchar_t (*)[80])malloc(sizeof(wchar_t) * 80 * MAX_BDIRS);
    g_nbdirs = 0;
    if (!g_bdirs) return;
    _snwprintf(pat, MAX_PATH, L"%s\\*", g_bpath);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            if (wcslen(fd.cFileName) >= 79 || g_nbdirs >= MAX_BDIRS) continue;
            wcscpy(g_bdirs[g_nbdirs], fd.cFileName);
            g_bcard[g_nbdirs] = !g_bpath[0] && (fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY);
            g_nbdirs++;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    /* 이름순, 저장 카드는 맨 위 */
    if (g_nbdirs > 1) {
        for (i = 0; i < g_nbdirs; i++)        /* 간단 정렬 (몇백 개라 충분) */
            for (j = i + 1; j < g_nbdirs; j++) {
                int sw = g_bcard[j] > g_bcard[i] ||
                         (g_bcard[j] == g_bcard[i] && cmp_names(g_bdirs[j], g_bdirs[i]) < 0);
                if (sw) {
                    wchar_t t[80];
                    unsigned char c = g_bcard[i];
                    wcscpy(t, g_bdirs[i]); wcscpy(g_bdirs[i], g_bdirs[j]); wcscpy(g_bdirs[j], t);
                    g_bcard[i] = g_bcard[j]; g_bcard[j] = c;
                }
            }
    }
}

static void browse_open(const wchar_t *path)
{
    if (!path || !path[0] || !wcscmp(path, L"\\")) g_bpath[0] = 0;
    else {
        wcsncpy(g_bpath, path, MAX_PATH - 1);
        g_bpath[MAX_PATH - 1] = 0;
        if (g_bpath[wcslen(g_bpath) - 1] == L'\\') g_bpath[wcslen(g_bpath) - 1] = 0;
    }
    g_scroll = 0;
    browse_scan();
}

static void browse_up(void)
{
    wchar_t *s = wcsrchr(g_bpath, L'\\');
    if (s) *s = 0; else g_bpath[0] = 0;
    browse_open(g_bpath);
}

static void browse_new(void)
{
    wchar_t p[MAX_PATH];
    int n = 1;
    for (;;) {
        if (n == 1) _snwprintf(p, MAX_PATH, L"%s\\M480Cap", g_bpath);
        else _snwprintf(p, MAX_PATH, L"%s\\M480Cap%d", g_bpath, n);
        if (GetFileAttributesW(p) == 0xFFFFFFFF) break;
        n++;
    }
    if (CreateDirectoryW(p, NULL)) {
        wchar_t s[MAX_PATH + 20];
        browse_open(p);
        _snwprintf(s, MAX_PATH + 20, L"새 폴더: %s", base_name(p));
        show_toast(s, 1500);
    } else show_toast(L"폴더를 만들 수 없습니다", 1500);
}

static void browse_ok(void)
{
    wchar_t s[MAX_PATH + 20];
    if (!g_bpath[0]) { show_toast(L"맨 위에는 저장할 수 없습니다. 폴더를 고르세요", 2000); return; }
    wcscpy(g_set.dir, g_bpath);
    find_dir();
    save_settings();
    _snwprintf(s, MAX_PATH + 20, L"저장 폴더: %s", g_dir);
    show_toast(s, 2000);
    g_scr = SCR_SET;
    g_scroll = 0;
}

static void draw_browse(void)
{
    wchar_t s[MAX_PATH + 20];
    int i, y, top, x = S(10), w = W - S(20), bw, rh = S(40);
    HRGN rg;
    draw_header(L"저장 폴더 고르기", NULL);
    _snwprintf(s, MAX_PATH + 20, L"지금: %s", g_bpath[0] ? g_bpath : L"\\ (맨 위)");
    top = S(42) + para(fSmall, C_LINE, x + S(4), S(40), w - S(8), s, 1) + S(6);
    rg = CreateRectRgn(0, top, W, H - S(44));
    SelectClipRgn(g_dc, rg);
    y = top - g_scroll;
    if (g_bpath[0]) {
        rrect(x, y, w, rh, S(8), pressed(B_D_UP, C_CARD));
        tri(x + S(14), y + rh / 2 + S(5), x + S(24), y + rh / 2 - S(6), x + S(34), y + rh / 2 + S(5), C_SUB);
        text(fBold, C_SUB, x + S(46), y, w - S(54), rh, L"위 폴더로", 0);
        hit_add(x, y, w, rh, B_D_UP);
        y += rh + S(4);
    }
    if (!g_nbdirs)
        y += para(fSmall, C_DIM, x + S(4), y + S(8), w - S(8), L"안에 폴더가 없습니다. [여기에 저장]하거나 [새 폴더]를 누르세요.", 1) + S(12);
    for (i = 0; i < g_nbdirs; i++, y += rh + S(4)) {
        if (y + rh < top || y > H) continue;
        rrect(x, y, w, rh, S(8), pressed(B_DIR + i, C_CARD));
        /* 폴더 모양 */
        fill(x + S(12), y + S(12), S(10), S(4), g_bcard[i] ? C_OK : C_WARN);
        rrect(x + S(12), y + S(15), S(24), S(15), S(2), g_bcard[i] ? C_OK : C_WARN);
        if (g_bcard[i]) {
            _snwprintf(s, MAX_PATH + 20, L"%s  (저장 카드)", g_bdirs[i]);
            text(fBold, C_TEXT, x + S(46), y, w - S(54), rh, s, 0);
        } else text(fBold, C_TEXT, x + S(46), y, w - S(54), rh, g_bdirs[i], 0);
        hit_add(x, y, w, rh, B_DIR + i);
    }
    g_contentH = y + g_scroll - top + S(40);
    SelectClipRgn(g_dc, NULL);
    DeleteObject(rg);
    bw = (w - S(8)) / 3;
    button(x, H - S(38), bw, S(32), B_BACK, L"취소", C_CARD, C_SUB);
    button(x + bw + S(4), H - S(38), bw, S(32), B_D_NEW, L"새 폴더", C_CARD, g_bpath[0] ? C_TEXT : C_DIM);
    button(x + (bw + S(4)) * 2, H - S(38), w - (bw + S(4)) * 2, S(32), B_D_OK, L"여기에 저장", C_ACCENT, C_TEXT);
}

/* ------------------------------------------------------------------ */
/* 화면: 소리 기록 (문제 확인용)                                         */
/* ------------------------------------------------------------------ */
static wchar_t *g_logText;

static void log_load(void)
{
    wchar_t p[MAX_PATH];
    HANDLE h;
    DWORD sz, got = 0, start = 0;
    char *b;
    free(g_logText); g_logText = NULL;
    _snwprintf(p, MAX_PATH, L"%sM480Cap_sound.txt", g_exeDir);
    h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    sz = GetFileSize(h, NULL);
    if (sz > 6000) start = sz - 6000;   /* 끝부분만 */
    b = (char *)malloc(6001);
    if (b) {
        SetFilePointer(h, (LONG)start, NULL, FILE_BEGIN);
        ReadFile(h, b, sz - start, &got, NULL);
        b[got] = 0;
        g_logText = (wchar_t *)malloc((got + 1) * sizeof(wchar_t));
        if (g_logText) MultiByteToWideChar(CP_ACP, 0, b, -1, g_logText, (int)got + 1);
        free(b);
    }
    CloseHandle(h);
}

static void log_clear(void)
{
    wchar_t p[MAX_PATH];
    _snwprintf(p, MAX_PATH, L"%sM480Cap_sound.txt", g_exeDir);
    DeleteFileW(p);
    log_load();
}

static void draw_log(void)
{
    int top = S(42), y, hw, x = S(10), w = W - S(20);
    HRGN rg;
    draw_header(L"소리 기록", L"캡처해서 보내 주세요");
    rg = CreateRectRgn(0, top, W, H - S(44));
    SelectClipRgn(g_dc, rg);
    y = top - g_scroll;
    y += para(fSmall, C_TEXT, x, y, w, g_logText && g_logText[0] ? g_logText :
              L"기록이 없습니다. 녹음할 소리를 '앱 소리'로 두고 게임에서 녹화해 보세요.", 1);
    g_contentH = y + g_scroll - top + S(10);
    SelectClipRgn(g_dc, NULL);
    DeleteObject(rg);
    hw = (w - S(4)) / 2;
    button(x, H - S(38), hw, S(32), B_BACK, L"← 돌아가기", C_CARD, C_TEXT);
    button(x + hw + S(4), H - S(38), w - hw - S(4), S(32), B_L_CLEAR, L"기록 지우기", C_CARD, C_BAD);
}

/* ------------------------------------------------------------------ */
/* 화면: 보기                                                          */
/* ------------------------------------------------------------------ */
static void draw_view(void)
{
    GFile *f;
    int bw, by = H - S(40), x = S(6);
    if (g_vi < 0 || g_vi >= g_nfiles) return;
    f = &g_files[g_vi];
    fill(0, 0, W, H, RGB(0, 0, 0));
    if (g_vdc) BitBlt(g_dc, 0, 0, g_vw, g_vh, g_vdc, 0, 0, SRCCOPY);
    if (!g_viewOk) {
        para(fNorm, C_SUB, S(20), H / 3, W - S(40),
             f->video ? L"이 영상을 열 수 없습니다.\n(녹화가 중간에 끊긴 파일일 수 있습니다)"
                      : L"이 사진을 열 수 없습니다.", 1);
    }
    if (g_uiHide && g_play) {
        hit_add(0, 0, W, H, B_V_PLAY);
        return;
    }
    /* 위: 이름 */
    fill(0, 0, W, S(26), RGB(20, 20, 24));
    {
        wchar_t s[100];
        _snwprintf(s, 100, L"%d/%d  %s", g_vi + 1, g_nfiles, f->name);
        text(fSmall, C_TEXT, S(8), 0, W - S(16), S(26), s, 0);
    }
    /* 영상: 재생 단추 + 진행 막대 */
    if (f->video && g_viewOk) {
        wchar_t a[20], b[20], s[44];
        int bx = S(10), bwid = W - S(20), py = by - S(30), pw;
        hit_add(0, S(26), W, py - S(26), B_V_PLAY);
        if (!g_play) {
            circle(W / 2, (S(26) + py) / 2, S(28), RGB(40, 40, 46));
            tri(W / 2 - S(9), (S(26) + py) / 2 - S(14), W / 2 - S(9), (S(26) + py) / 2 + S(14),
                W / 2 + S(15), (S(26) + py) / 2, C_TEXT);
        }
        fill(0, py, W, S(30), RGB(20, 20, 24));
        time_text(a, 20, g_posMs); time_text(b, 20, g_durMs);
        _snwprintf(s, 44, L"%s / %s", a, b);
        text(fSmall, C_TEXT, bx, py + S(2), bwid, S(14), s, 2);
        fill(bx, py + S(20), bwid, S(4), C_SEP);
        pw = g_durMs ? (int)((unsigned long long)bwid * g_posMs / g_durMs) : 0;
        fill(bx, py + S(20), pw, S(4), C_ACCENT);
        circle(bx + pw, py + S(22), S(5), C_TEXT);
        hit_add(0, py, W, S(30), B_V_BAR);
    }
    /* 아래 단추 */
    fill(0, by, W, S(40), RGB(20, 20, 24));
    bw = (W - x * 2 - S(12)) / 4;
    button(x, by + S(4), bw, S(32), B_BACK, L"← 목록", C_CARD, C_TEXT);
    button(x + (bw + S(4)), by + S(4), bw, S(32), B_V_PREV, L"◀ 앞", C_CARD, g_vi > 0 ? C_TEXT : C_DIM);
    button(x + (bw + S(4)) * 2, by + S(4), bw, S(32), B_V_NEXT, L"뒤 ▶", C_CARD, g_vi < g_nfiles - 1 ? C_TEXT : C_DIM);
    button(x + (bw + S(4)) * 3, by + S(4), W - x * 2 - (bw + S(4)) * 3, S(32), B_V_DEL,
           g_delArm && GetTickCount() - g_delArm < 3000 ? L"한 번 더" : L"지우기", C_CARD, C_BAD);
}

static void paint(HDC hdc)
{
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H), ob = (HBITMAP)SelectObject(mem, bmp);
    g_dc = mem;
    g_hitN = 0;
    SetBkMode(mem, TRANSPARENT);
    fill(0, 0, W, H, C_BG);
    if (g_scr == SCR_MAIN) draw_main();
    else if (g_scr == SCR_SET) draw_settings();
    else if (g_scr == SCR_GAL) draw_gallery();
    else if (g_scr == SCR_DIR) draw_browse();
    else if (g_scr == SCR_LOG) draw_log();
    else draw_view();
    BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, ob);
    DeleteObject(bmp);
    DeleteDC(mem);
}

/* ------------------------------------------------------------------ */
/* 동작                                                                */
/* ------------------------------------------------------------------ */
static void sip_button(int hide)
{
    HWND sb;
    if (pFullScreen) pFullScreen(g_hwnd, hide ? 0x0008 : 0x0004);
    if (hide) {
        sb = FindWindowW(L"MS_SIPBUTTON", NULL);
        if (sb && IsWindowVisible(sb)) { ShowWindow(sb, SW_HIDE); g_sipHidden = sb; }
    } else if (g_sipHidden) {
        if (IsWindow(g_sipHidden)) ShowWindow(g_sipHidden, SW_SHOW);
        g_sipHidden = NULL;
    }
}

static void assign_end(void)
{
    if (!g_assign) return;
    g_assign = 0;
    if (pAllKeys) pAllKeys(FALSE);
    keys_reg();
}
static void assign_begin(int which)
{
    keys_unreg();
    g_assign = which;
    if (pAllKeys) pAllKeys(TRUE);   /* 하드웨어 단추도 이 창으로 */
}

static void go(int scr)
{
    assign_end();
    if (g_scr == SCR_VIEW && scr != SCR_VIEW) view_close();
    g_scr = scr;
    g_scroll = 0;
    if (scr == SCR_GAL || scr == SCR_MAIN) scan_files();
    redraw();
}

static void show_main(void)
{
    ShowWindow(g_hwnd, SW_SHOW);
    SetForegroundWindow(g_hwnd);
    if (g_scr != SCR_VIEW) scan_files();
    redraw();
}

static void hide_me(void)
{
    assign_end();
    if (g_scr == SCR_VIEW) { view_close(); g_scr = SCR_GAL; }
    sip_button(0);
    ShowWindow(g_hwnd, SW_HIDE);
}

static void quit_app(void)
{
    if (R.on) {
        rec_end();
        if (R.th) { WaitForSingleObject(R.th, 8000); }
    }
    assign_end();
    view_close();
    keys_unreg();
    sip_button(0);
    save_settings();
    PostQuitMessage(0);
}

static void act(int id)
{
    switch (id) {
    case B_SHOT: shot_start(); break;
    case B_REC: rec_toggle(); break;
    case B_FLOAT:
        g_set.fl_on = !g_set.fl_on;
        save_settings();
        float_update();
        if (g_set.fl_on && g_set.fl_col) float_expand();
        show_toast(g_set.fl_on ? L"떠 있는 단추 켬 — 끌어서 옮기고, 화면 밖으로 밀면 접힘" : L"떠 있는 단추 끔", 1800);
        break;
    case B_GAL: go(SCR_GAL); break;
    case B_SET: go(SCR_SET); break;
    case B_HIDE: hide_me(); break;
    case B_QUIT: quit_app(); break;
    case B_BACK:
        if (g_scr == SCR_VIEW) go(SCR_GAL);
        else if (g_scr == SCR_DIR || g_scr == SCR_LOG) go(SCR_SET);
        else go(SCR_MAIN);
        break;
    case B_S_DIR: go(SCR_DIR); browse_open(g_dir); break;
    case B_S_LOG: go(SCR_LOG); log_load(); g_scroll = 1 << 20; break;   /* 끝부터 보이게 */
    case B_L_CLEAR: log_clear(); g_scroll = 0; break;
    case B_D_UP: browse_up(); break;
    case B_D_NEW: if (g_bpath[0]) browse_new(); break;
    case B_D_OK: browse_ok(); break;
    case B_S_FMT: g_set.fmt ^= 1; break;
    case B_S_SCALE: g_set.sscale = (g_set.sscale + 1) % 3; save_settings(); break;
    case B_S_DELAY: g_set.delay = (g_set.delay + 1) % 4; break;
    case B_S_SIZE: if (!R.on) g_set.size ^= 1; else show_toast(L"녹화 중에는 바꿀 수 없습니다", 1500); break;
    case B_S_FPS: if (!R.on) g_set.fps = (g_set.fps + 1) % 3; else show_toast(L"녹화 중에는 바꿀 수 없습니다", 1500); break;
    case B_S_QUAL: if (!R.on) g_set.qual ^= 1; else show_toast(L"녹화 중에는 바꿀 수 없습니다", 1500); break;
    case B_S_MIC: if (!R.on) g_set.mic = g_set.mic == 2 ? 0 : g_set.mic == 0 ? 1 : 2; else show_toast(L"녹화 중에는 바꿀 수 없습니다", 1500); break;
    case B_S_FLHIDE: g_set.fl_hide ^= 1; float_update(); break;
    case B_S_KSHOT:
        if (g_assign == 1) assign_end();
        else if (g_set.key_shot && !g_assign) { g_set.key_shot = 0; keys_reg(); }
        else { assign_end(); assign_begin(1); }
        break;
    case B_S_KREC:
        if (g_assign == 2) assign_end();
        else if (g_set.key_rec && !g_assign) { g_set.key_rec = 0; keys_reg(); }
        else { assign_end(); assign_begin(2); }
        break;
    case B_G_REFRESH: scan_files(); break;
    case B_V_PREV: if (g_vi > 0) view_open(g_vi - 1); break;
    case B_V_NEXT: if (g_vi < g_nfiles - 1) view_open(g_vi + 1); break;
    case B_V_DEL:
        if (g_delArm && GetTickCount() - g_delArm < 3000) { g_delArm = 0; view_delete(); }
        else g_delArm = GetTickCount();
        break;
    case B_V_PLAY:
        if (g_vi >= 0 && g_files[g_vi].video && g_viewOk) {
            if (g_play) { play_stop(); g_uiHide = 0; }
            else { play_start(); g_uiHide = 1; }
        }
        break;
    default:
        if (id >= B_DIR && id < B_DIR + g_nbdirs) {
            wchar_t p[MAX_PATH];
            _snwprintf(p, MAX_PATH, L"%s\%s", g_bpath, g_bdirs[id - B_DIR]);
            browse_open(p);
        } else if (id >= B_ITEM && id < B_ITEM + g_nfiles) view_open(id - B_ITEM);
        break;
    }
    if (id >= B_S_FMT && id <= B_S_KREC) save_settings();
    redraw();
}

static int hit_at(int x, int y)
{
    int i;
    for (i = g_hitN - 1; i >= 0; i--) {
        RECT *r = &g_hit[i].r;
        if (x >= r->left && x < r->right && y >= r->top && y < r->bottom) return g_hit[i].id;
    }
    return -1;
}

static void clamp_scroll(void)
{
    int view = H - S(42) - S(44);
    int mx = g_contentH - view;
    if (mx < 0) mx = 0;
    if (g_scroll > mx) g_scroll = mx;
    if (g_scroll < 0) g_scroll = 0;
}

static int scrollable(void) { return g_scr == SCR_SET || g_scr == SCR_GAL || g_scr == SCR_DIR || g_scr == SCR_LOG; }

static void bar_seek(int x)
{
    int bx = S(10), bw = W - S(20);
    if (x < bx) x = bx;
    if (x > bx + bw) x = bx + bw;
    play_seek((DWORD)((unsigned long long)(x - bx) * g_durMs / (unsigned)bw));
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        paint(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        W = LOWORD(lp); H = HIWORD(lp);
        if (g_scr == SCR_VIEW && g_vi >= 0 && (g_vw != W || g_vh != H)) {
            int i = g_vi;
            DWORD pos = g_posMs;
            view_open(i);
            if (g_files[i].video && g_viewOk) play_seek(pos);
        }
        redraw();
        return 0;
    case WM_TIMER:
        switch (wp) {
        case T_UI:
            if (R.on) { float_redraw(); if (IsWindowVisible(hwnd) && g_scr == SCR_MAIN) redraw(); }
            break;
        case T_SHOT: shot_tick(); break;
        case T_SHOT2: KillTimer(hwnd, T_SHOT2); shot_do(); break;
        case T_TOAST: hide_toast(); break;
        case T_PLAY: play_tick(); break;
        case T_RECGO: KillTimer(hwnd, T_RECGO); rec_begin(); break;
        case T_FG: track_fg(); break;
        case T_SIP: KillTimer(hwnd, T_SIP); if (GetForegroundWindow() == hwnd) sip_button(1); break;
        case T_LONG:
            KillTimer(hwnd, T_LONG);
            if (g_fdown >= 0 && !g_fdrag) {
                g_flong = 1;
                g_fdown = -1;
                float_redraw();
                show_main();
            }
            break;
        }
        return 0;
    case WM_HOTKEY:
        if (wp == HK_SHOT) shot_start();
        else if (wp == HK_REC) rec_toggle();
        return 0;
    case WM_RECDONE:
        rec_finished();
        return 0;
    case MM_WOM_DONE:
        aud_done((HWAVEOUT)wp, (WAVEHDR *)lp);
        return 0;
    case WM_SHOWME:
        show_main();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) { sip_button(1); SetTimer(hwnd, T_SIP, 300, NULL); }
        else { sip_button(0); assign_end(); if (g_play) { play_stop(); g_uiHide = 0; } }
        break;
    case WM_LBUTTONDOWN:
        if (g_assign) {   /* 화면을 누르면 지정 그만 */
            int id = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
            if (id != B_S_KSHOT && id != B_S_KREC) { assign_end(); redraw(); return 0; }
        }
        g_down = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        g_downY = (short)HIWORD(lp);
        g_scroll0 = g_scroll;
        g_dragged = 0;
        SetCapture(hwnd);
        if (g_down == B_V_BAR) { int was = g_play; bar_seek((short)LOWORD(lp)); if (!was) g_uiHide = 0; }
        redraw();
        return 0;
    case WM_MOUSEMOVE:
        if (GetCapture() == hwnd) {
            int dy = (short)HIWORD(lp) - g_downY;
            if (g_down == B_V_BAR) { g_dragged = 1; bar_seek((short)LOWORD(lp)); return 0; }
            if (scrollable()) {
                if (dy > S(6) || dy < -S(6)) g_dragged = 1;
                if (g_dragged) { g_scroll = g_scroll0 - dy; clamp_scroll(); redraw(); }
            }
        }
        return 0;
    case WM_LBUTTONUP: {
        int id = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        ReleaseCapture();
        if (g_down == B_V_BAR) { g_down = -1; redraw(); return 0; }
        if (!g_dragged && id > 0 && id == g_down) act(id);
        g_down = -1;
        redraw();
        return 0;
    }
    case WM_KEYDOWN:
        if (g_assign) {
            int vk = (int)wp;
            if (vk == VK_TSOFT1 || vk == VK_TSOFT2 || vk == VK_ESCAPE) { assign_end(); redraw(); return 0; }
            if (vk == VK_BACK || vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU) return 0;
            if (g_assign == 1) { g_set.key_shot = vk; if (g_set.key_rec == vk) g_set.key_rec = 0; }
            else { g_set.key_rec = vk; if (g_set.key_shot == vk) g_set.key_shot = 0; }
            assign_end();
            save_settings();
            {
                wchar_t n[30], s[60];
                key_name(vk, n, 30);
                _snwprintf(s, 60, L"%s 로 지정했습니다", n);
                show_toast(s, 1500);
            }
            redraw();
            return 0;
        }
        switch (wp) {
        case VK_TSOFT1:
            if (g_scr == SCR_MAIN) act(B_SHOT); else act(B_BACK);
            break;
        case VK_TSOFT2: act(B_HIDE); break;
        case VK_ESCAPE: case VK_BACK:
            if (g_scr == SCR_MAIN) act(B_HIDE); else act(B_BACK);
            break;
        case VK_UP:
            if (scrollable()) { g_scroll -= S(40); clamp_scroll(); redraw(); }
            break;
        case VK_DOWN:
            if (scrollable()) { g_scroll += S(40); clamp_scroll(); redraw(); }
            break;
        case VK_LEFT: if (g_scr == SCR_VIEW) act(B_V_PREV); else if (g_scr == SCR_DIR && g_bpath[0]) act(B_D_UP); break;
        case VK_RIGHT: if (g_scr == SCR_VIEW) act(B_V_NEXT); break;
        case VK_RETURN:
            if (g_scr == SCR_VIEW) act(B_V_PLAY);
            else if (g_scr == SCR_MAIN) act(B_SHOT);
            break;
        }
        return 0;
    case WM_CLOSE:
        hide_me();
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HFONT make_font(int px, int bold)
{
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -px;
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = 5; /* CLEARTYPE_QUALITY */
#ifdef PREVIEW_FONT
    wcscpy(lf.lfFaceName, PREVIEW_FONT);
#endif
    return CreateFontIndirectW(&lf);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmd, int show)
{
    WNDCLASSW wc;
    MSG m;
    HWND prev;
    HDC sdc;
    RECT wa;
    wchar_t *slash;
    (void)hPrev; (void)cmd;

    prev = FindWindowW(APP_CLASS, NULL);
    if (prev) { PostMessageW(prev, WM_SHOWME, 0, 0); return 0; }
    g_inst = hInst;

    GetModuleFileNameW(NULL, g_exeDir, MAX_PATH);
    slash = wcsrchr(g_exeDir, L'\\');
    if (slash) slash[1] = 0; else wcscpy(g_exeDir, L"\\");
    _snwprintf(g_iniPath, MAX_PATH, L"%sM480Cap.ini", g_exeDir);
    _snwprintf(g_hookPath, MAX_PATH, L"%sM480CapHook.dll", g_exeDir);
    load_settings();
    find_dir();
    InitializeCriticalSection(&R.cs);

    sdc = GetDC(NULL);
    g_scale = GetDeviceCaps(sdc, LOGPIXELSY) >= 150 ? 2 : 1;
    ReleaseDC(NULL, sdc);
#ifdef PREVIEW_SCALE
    g_scale = PREVIEW_SCALE;
#endif
    fHuge = make_font(S(30), 1);
    fBig = make_font(S(20), 1);
    fHead = make_font(S(16), 1);
    fBold = make_font(S(13), 1);
    fNorm = make_font(S(13), 0);
    fSmall = make_font(S(11), 0);
    load_funcs();

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = APP_CLASS;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    RegisterClassW(&wc);
    wc.lpfnWndProc = float_proc;
    wc.lpszClassName = FLOAT_CLASS;
    wc.hIcon = NULL;
    RegisterClassW(&wc);
    wc.lpfnWndProc = toast_proc;
    wc.lpszClassName = TOAST_CLASS;
    RegisterClassW(&wc);

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
#ifdef PREVIEW_W
    {
        RECT r;
        r.left = 0; r.top = 0; r.right = PREVIEW_W; r.bottom = PREVIEW_H;
        AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE);
        g_hwnd = CreateWindowW(APP_CLASS, APP_TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                               0, 0, r.right - r.left, r.bottom - r.top, NULL, NULL, hInst, NULL);
    }
#else
    g_hwnd = CreateWindowW(APP_CLASS, APP_TITLE, WS_CLIPCHILDREN | WS_VISIBLE,
                           wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top, NULL, NULL, hInst, NULL);
#endif
    if (!g_hwnd) return 0;
    g_float = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, FLOAT_CLASS, L"", WS_POPUP, 0, 0, FBW, FBH, NULL, NULL, hInst, NULL);
    g_toastW = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOAST_CLASS, L"", WS_POPUP, 0, 0, S(100), S(30), NULL, NULL, hInst, NULL);

    scan_files();
    keys_reg();
    SetTimer(g_hwnd, T_FG, 400, NULL);
#ifdef PREVIEW_SCR
    if (PREVIEW_SCR == 1) g_scr = SCR_SET;
    if (PREVIEW_SCR == 2) g_scr = SCR_GAL;
    if (PREVIEW_SCR == 3) { R.on = 1; R.elapsed = 83000; R.shots = 412; R.bytes = 5300000; }
#endif
    ShowWindow(g_hwnd, show ? show : SW_SHOW);
    UpdateWindow(g_hwnd);
    float_update();

    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
