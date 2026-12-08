/* Windows Mobile 6.1 (+ PC 테스트판) 플랫폼 층 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#ifdef _WIN32_WCE
#include <aygshell.h>
#endif
#include <mmsystem.h>
#include "nv.h"

static HWND hwnd;
static HDC memdc;
static HBITMAP dib, olddib;
static u16 *bits;
static HFONT fSmall, fMid, fBig;
static int scrW, scrH, dstX, dstY, dstW, dstH;
static const wchar_t *CLS = L"M480NovelWnd";

#ifdef _WIN32_WCE
#define GDIFLUSH()
#else
#define GDIFLUSH() GdiFlush()
#endif

static COLORREF cref(u16 c) { return RGB(((c >> 11) & 31) << 3, ((c >> 5) & 63) << 2, (c & 31) << 3); }
static HFONT pick(int fl) { return (fl & T_BIG) ? fBig : (fl & T_MID) ? fMid : fSmall; }

int plat_text_w(const wchar_t *s, int n, int fl)
{
    SIZE sz;
    HFONT o;
    if (n < 0) n = (int)wcslen(s);
    if (!n) return 0;
    o = (HFONT)SelectObject(memdc, pick(fl));
    GetTextExtentPoint32W(memdc, s, n, &sz);
    SelectObject(memdc, o);
    return sz.cx;
}
int plat_font_h(int fl) { return (fl & T_BIG) ? 20 : (fl & T_MID) ? 15 : 12; }

void plat_text(int x, int y, const wchar_t *s, int n, u16 c, int fl)
{
    HFONT o;
    if (n < 0) n = (int)wcslen(s);
    if (!n) return;
    o = (HFONT)SelectObject(memdc, pick(fl));
    if (fl & (T_CENTER | T_RIGHT)) {
        SIZE sz;
        GetTextExtentPoint32W(memdc, s, n, &sz);
        x -= (fl & T_CENTER) ? sz.cx / 2 : sz.cx;
    }
    SetBkMode(memdc, TRANSPARENT);
    if (fl & T_SHADOW) {
        SetTextColor(memdc, RGB(0, 0, 0));
        ExtTextOutW(memdc, x + 1, y + 1, 0, NULL, s, n, NULL);
    }
    SetTextColor(memdc, cref(c));
    ExtTextOutW(memdc, x, y, 0, NULL, s, n, NULL);
    SelectObject(memdc, o);
    GDIFLUSH();
}

int plat_mb2w(const u8 *s, int n, wchar_t *out, int max)
{
    int r = MultiByteToWideChar(949, 0, (LPCSTR)s, n, out, max - 1);
    if (r <= 0) r = MultiByteToWideChar(CP_ACP, 0, (LPCSTR)s, n, out, max - 1);
    if (r < 0) r = 0;
    out[r] = 0;
    return r;
}

/* ---------- 파일 ---------- */
void plat_exedir(wchar_t *p)
{
    wchar_t *s;
    GetModuleFileNameW(NULL, p, MAX_PATH);
    s = wcsrchr(p, L'\\');
    if (s) s[1] = 0; else p[0] = 0;
}
int plat_storage_roots(wchar_t roots[][64], int max)
{
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0;
#ifdef _WIN32_WCE
    h = FindFirstFileW(L"\\*", &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY) && n < max) {
            roots[n][0] = L'\\';
            w_cpy(roots[n] + 1, fd.cFileName, 60);
            w_cat(roots[n], L"\\", 64);
            n++;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    (void)fd; (void)h; (void)roots; (void)max;
#endif
    return n;
}
void *plat_fopen(const wchar_t *path)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    return h == INVALID_HANDLE_VALUE ? NULL : (void *)h;
}
void *plat_fcreate(const wchar_t *path)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    return h == INVALID_HANDLE_VALUE ? NULL : (void *)h;
}
int plat_fread(void *f, void *buf, int n)
{
    DWORD r = 0;
    if (n <= 0) return 0;
    if (!ReadFile((HANDLE)f, buf, (DWORD)n, &r, NULL)) return 0;
    return (int)r;
}
int plat_fwrite(void *f, const void *buf, int n)
{
    DWORD w = 0;
    if (n <= 0) return 0;
    WriteFile((HANDLE)f, buf, (DWORD)n, &w, NULL);
    return (int)w;
}
int plat_fseek(void *f, long off) { return SetFilePointer((HANDLE)f, off, NULL, FILE_BEGIN) != 0xFFFFFFFF; }
long plat_fsize(void *f) { return (long)GetFileSize((HANDLE)f, NULL); }
void plat_fclose(void *f) { CloseHandle((HANDLE)f); }
int plat_fstat(const wchar_t *path, u32 *size, u32 *mtime)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FindClose(h);
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 0;
    *size = fd.nFileSizeLow;
    *mtime = fd.ftLastWriteTime.dwLowDateTime ^ (fd.ftLastWriteTime.dwHighDateTime << 7);
    return 1;
}
void plat_mkdir(const wchar_t *path) { CreateDirectoryW(path, NULL); }
void plat_delete(const wchar_t *path) { DeleteFileW(path); }
int plat_listdir(const wchar_t *dir, int dirs, void (*cb)(const wchar_t *, void *), void *u)
{
    WIN32_FIND_DATAW fd;
    wchar_t p[300];
    HANDLE h;
    int n = 0;
    w_cpy(p, dir, 300);
    w_cat(p, L"*", 300);
    h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        int isd = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (fd.cFileName[0] == '.') continue;
        if (isd == (dirs != 0)) { cb(fd.cFileName, u); n++; }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}
u32 plat_ms(void) { return GetTickCount(); }
int plat_keydown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

/* 시작 기록 (기기에서 안 켜질 때 원인 찾기용) */
void plat_log(const char *msg)
{
    wchar_t p[MAX_PATH + 32];
    HANDLE h;
    DWORD w;
    plat_exedir(p);
    wcscat(p, L"m480novel_log.txt");
    h = CreateFileW(p, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    if (GetFileSize(h, NULL) > 30000) { SetFilePointer(h, 0, NULL, FILE_BEGIN); SetEndOfFile(h); }
    SetFilePointer(h, 0, NULL, FILE_END);
    WriteFile(h, msg, (DWORD)strlen(msg), &w, NULL);
    WriteFile(h, "\r\n", 2, &w, NULL);
    CloseHandle(h);
}

/* ---------- 소리: waveOut 4버퍼 ---------- */
#define ABUF 4
#define ALEN 1024
static CRITICAL_SECTION acs;
static HWAVEOUT hwo;
static WAVEHDR whdr[ABUF];
static short abuf[ABUF][ALEN];
static HANDLE aevt, athr;
static volatile int arun;
void plat_audio_lock(void) { EnterCriticalSection(&acs); }
void plat_audio_unlock(void) { LeaveCriticalSection(&acs); }
static DWORD WINAPI audio_thread(LPVOID p)
{
    int i;
    (void)p;
    for (i = 0; i < ABUF; i++) {
        plat_audio_lock(); audio_mix(abuf[i], ALEN); plat_audio_unlock();
        whdr[i].lpData = (LPSTR)abuf[i]; whdr[i].dwBufferLength = ALEN * 2; whdr[i].dwFlags = 0;
        waveOutPrepareHeader(hwo, &whdr[i], sizeof(WAVEHDR));
        waveOutWrite(hwo, &whdr[i], sizeof(WAVEHDR));
    }
    while (arun) {
        WaitForSingleObject(aevt, 200);
        for (i = 0; i < ABUF && arun; i++) if (whdr[i].dwFlags & WHDR_DONE) {
            plat_audio_lock(); audio_mix(abuf[i], ALEN); plat_audio_unlock();
            whdr[i].dwFlags &= ~WHDR_DONE;
            waveOutWrite(hwo, &whdr[i], sizeof(WAVEHDR));
        }
    }
    return 0;
}
static void audio_start(void)
{
    WAVEFORMATEX wf;
    DWORD tid;
    audio_init();
    memset(&wf, 0, sizeof(wf));
    wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 1; wf.nSamplesPerSec = SND_RATE;
    wf.wBitsPerSample = 16; wf.nBlockAlign = 2; wf.nAvgBytesPerSec = SND_RATE * 2;
    aevt = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (waveOutOpen(&hwo, WAVE_MAPPER, &wf, (DWORD)aevt, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) { hwo = 0; plat_log("waveOut FAILED"); return; }
    arun = 1;
    athr = CreateThread(NULL, 0, audio_thread, NULL, 0, &tid);
    if (athr) SetThreadPriority(athr, THREAD_PRIORITY_ABOVE_NORMAL);
}
static void audio_stop(void)
{
    int i;
    if (!hwo) return;
    arun = 0; SetEvent(aevt);
    if (athr) { WaitForSingleObject(athr, 1000); CloseHandle(athr); }
    waveOutReset(hwo);
    for (i = 0; i < ABUF; i++) waveOutUnprepareHeader(hwo, &whdr[i], sizeof(WAVEHDR));
    waveOutClose(hwo); hwo = 0;
}
static void audio_pause(int p) { if (hwo) { if (p) waveOutPause(hwo); else waveOutRestart(hwo); } }

static HFONT mkfont(int h, int bold)
{
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -h;
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfCharSet = HANGEUL_CHARSET;
    lf.lfQuality = DEFAULT_QUALITY;
    return CreateFontIndirectW(&lf);
}

static void calc_dst(void)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    scrW = rc.right - rc.left;
    scrH = rc.bottom - rc.top;
    if (scrW <= 0 || scrH <= 0) return;
    if (scrW * GH <= scrH * GW) { dstW = scrW; dstH = GH * scrW / GW; }
    else { dstH = scrH; dstW = GW * scrH / GH; }
    dstX = (scrW - dstW) / 2;
    dstY = (scrH - dstH) / 2;
}
static void create_dib(void)
{
    struct { BITMAPINFOHEADER h; DWORD m[3]; } bi;
    HDC dc = GetDC(hwnd);
    memset(&bi, 0, sizeof(bi));
    bi.h.biSize = sizeof(BITMAPINFOHEADER);
    bi.h.biWidth = GW;
    bi.h.biHeight = -GH;
    bi.h.biPlanes = 1;
    bi.h.biBitCount = 16;
    bi.h.biCompression = BI_BITFIELDS;
    bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
    dib = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    memdc = CreateCompatibleDC(dc);
    olddib = (HBITMAP)SelectObject(memdc, dib);
    ReleaseDC(hwnd, dc);
}
/* 그린 화면을 바로 화면에 옮김 (WM_PAINT 를 기다리지 않음) */
static void present(void)
{
    HDC dc = GetDC(hwnd);
    if (!dc) return;
    if (dstW == GW && dstH == GH) BitBlt(dc, dstX, dstY, GW, GH, memdc, 0, 0, SRCCOPY);
    else StretchBlt(dc, dstX, dstY, dstW, dstH, memdc, 0, 0, GW, GH, SRCCOPY);
    ReleaseDC(hwnd, dc);
}
static void redraw(void)
{
    nv_render();
    GDIFLUSH();
    present();
}
static int app_active = 1, need_draw;
static void fullscreen(void)
{
#ifdef _WIN32_WCE
    SHFullScreen(hwnd, SHFS_HIDETASKBAR | SHFS_HIDESIPBUTTON | SHFS_HIDESTARTICON);
    MoveWindow(hwnd, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), TRUE);
#endif
}

static int mapkey(WPARAM vk)
{
    switch (vk) {
    case VK_UP: return K_UP;
    case VK_DOWN: return K_DOWN;
    case VK_LEFT: return K_LEFT;
    case VK_RIGHT: return K_RIGHT;
    case VK_RETURN: case VK_SPACE: case 'Z': return K_OK;
    case VK_BACK: case 'X': return K_BACK;
    case VK_ESCAPE: case 'M': return K_MENU;
    case VK_F1: return K_SOFTL;
    case VK_F2: return K_SOFTR;
    case 'A': return K_AUTO;
    case 'F': return K_SKIP;
    case 'L': return K_LOG;
    case 'H': return K_HIDE;
    case 'S': return K_SAVE;
    case 'O': return K_LOADK;
    }
    if (vk >= '1' && vk <= '8') return (int)vk;
    return 0;
}

typedef BOOL (WINAPI *PFN_ALLKEYS)(BOOL);
typedef HANDLE (WINAPI *PFN_IMMASSOC)(HWND, HANDLE);
typedef UINT (WINAPI *PFN_IMMGETVK)(HWND);
static PFN_IMMGETVK pImmGetVirtualKey;
static PFN_ALLKEYS pAllKeys;
static int hotkeys_on, allkeys_on;
static void keys_setup(HWND h)
{
    HMODULE m = LoadLibraryW(L"coredll.dll");
    if (!m) m = LoadLibraryW(L"imm32.dll");
    if (m) {
        PFN_IMMASSOC a;
#ifdef _WIN32_WCE
        a = (PFN_IMMASSOC)GetProcAddressW(m, L"ImmAssociateContext");
        pImmGetVirtualKey = (PFN_IMMGETVK)GetProcAddressW(m, L"ImmGetVirtualKey");
        pAllKeys = (PFN_ALLKEYS)GetProcAddressW(m, L"AllKeys");
#else
        a = (PFN_IMMASSOC)GetProcAddress(m, "ImmAssociateContext");
        pImmGetVirtualKey = (PFN_IMMGETVK)GetProcAddress(m, "ImmGetVirtualKey");
#endif
        if (a) a(h, NULL);
    }
}
static void softkeys(HWND h, int on)
{
#ifdef _WIN32_WCE
    if (pAllKeys && on != allkeys_on) { pAllKeys(on ? TRUE : FALSE); allkeys_on = on; }
    if (!pAllKeys) {
        if (on && !hotkeys_on) { RegisterHotKey(h, 0xB001, MOD_KEYUP, VK_F1); RegisterHotKey(h, 0xB002, MOD_KEYUP, VK_F2); hotkeys_on = 1; }
        else if (!on && hotkeys_on) { UnregisterHotKey(h, 0xB001); UnregisterHotKey(h, 0xB002); hotkeys_on = 0; }
    }
#else
    (void)h; (void)on;
#endif
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) { app_active = 1; fullscreen(); audio_pause(0); softkeys(h, 1); InvalidateRect(h, NULL, TRUE); }
        else { app_active = 0; audio_pause(1); softkeys(h, 0); nv_release_all(); }
        break;
    case WM_SIZE:
        calc_dst();
        InvalidateRect(h, NULL, TRUE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        HBRUSH bk = (HBRUSH)GetStockObject(BLACK_BRUSH);
        if (dstY > 0) { SetRect(&r, 0, 0, scrW, dstY); FillRect(dc, &r, bk); SetRect(&r, 0, dstY + dstH, scrW, scrH); FillRect(dc, &r, bk); }
        if (dstX > 0) { SetRect(&r, 0, 0, dstX, scrH); FillRect(dc, &r, bk); SetRect(&r, dstX + dstW, 0, scrW, scrH); FillRect(dc, &r, bk); }
        if (dstW == GW && dstH == GH) BitBlt(dc, dstX, dstY, GW, GH, memdc, 0, 0, SRCCOPY);
        else StretchBlt(dc, dstX, dstY, dstW, dstH, memdc, 0, 0, GW, GH, SRCCOPY);
        EndPaint(h, &ps);
        return 0;
    }
#ifdef _WIN32_WCE
    case WM_SETCURSOR:
        SetCursor(NULL);
        return TRUE;
#endif
    case WM_LBUTTONDOWN: case WM_MOUSEMOVE: case WM_LBUTTONUP: {
        static int down;
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp), gx, gy;
#ifdef _WIN32_WCE
        SetCursor(NULL);                 /* 광학 마우스로 움직여도 화살표가 다시 뜨지 않게 */
#endif
        if (dstW <= 0 || dstH <= 0) return 0;
        if (msg == WM_MOUSEMOVE && (!down || !(wp & MK_LBUTTON))) return 0;
        gx = (x - dstX) * GW / dstW; gy = (y - dstY) * GH / dstH;
        if (gx < 0) gx = 0; if (gy < 0) gy = 0; if (gx >= GW) gx = GW - 1; if (gy >= GH) gy = GH - 1;
        if (msg == WM_LBUTTONDOWN) { down = 1; SetCapture(h); nv_touch(gx, gy, 0); }
        else if (msg == WM_MOUSEMOVE) nv_touch(gx, gy, 1);
        else { if (!down) return 0; down = 0; ReleaseCapture(); nv_touch(gx, gy, 2); }
        need_draw = 1;
        if (nv_wants_quit()) DestroyWindow(h);
        return 0;
    }
    case WM_HOTKEY:
        if (wp == 0xB001 || wp == 0xB002) {
            nv_key(wp == 0xB001 ? K_SOFTL : K_SOFTR); need_draw = 1;
            if (nv_wants_quit()) DestroyWindow(h);
            return 0;
        }
        break;
    case WM_KEYUP:
        if (wp == 0xE5 && pImmGetVirtualKey) wp = pImmGetVirtualKey(h);
        if (nv_rawkey((int)wp, 0)) need_draw = 1;
        return 0;
    case WM_KEYDOWN: {
        int k;
        if (wp == 0xE5 && pImmGetVirtualKey) wp = pImmGetVirtualKey(h);
#ifdef _WIN32_WCE
        if (wp == VK_F4) { nv_suspend(); softkeys(h, 0); DestroyWindow(h); return 0; }   /* 종료 버튼: 저장하고 끝 */
        if (wp == VK_F3) return 0;
#endif
        if (nv_rawkey((int)wp, 1)) { need_draw = 1; if (nv_wants_quit()) DestroyWindow(h); return 0; }
        k = mapkey(wp);
        if (k) { nv_key(k); need_draw = 1; }
        if (nv_wants_quit()) DestroyWindow(h);
        return 0;
    }
    case WM_CLOSE:
        nv_suspend();
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        softkeys(h, 0);
        audio_stop();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

#ifdef _WIN32_WCE
int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPWSTR cmd, int show)
#else
int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
#endif
{
    WNDCLASSW wc;
    MSG m;
    int sw, sh, w, hgt;
    (void)hp; (void)cmd;

    plat_log("--- start");
    hwnd = FindWindowW(CLS, NULL);
    if (hwnd) { SetForegroundWindow(hwnd); return 0; }
    InitializeCriticalSection(&acs);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hi;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = CLS;
#ifndef _WIN32_WCE
#ifdef _WIN32_WCE
    wc.hCursor = NULL;                   /* 화살표 없음 */
#else
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
#endif
#endif
    RegisterClassW(&wc);

    sw = GetSystemMetrics(SM_CXSCREEN);
    sh = GetSystemMetrics(SM_CYSCREEN);
#ifdef _WIN32_WCE
    /* 정사각 320x320 (SCH-M480) 기준. 세로 화면은 240 폭, 가로 화면은 320 높이 */
    if (sw == sh) { w = 320; hgt = 320; }
    else if (sw < sh) { w = 240; hgt = sh * 240 / sw; if (hgt > GHMAX) hgt = GHMAX; if (hgt < 320) hgt = 320; }
    else { hgt = 320; w = sw * 320 / sh; if (w > GWMAX) w = GWMAX; }
    GW = w; GH = hgt;
    hwnd = CreateWindowW(CLS, L"M480 노벨", WS_VISIBLE, 0, 0, sw, sh, NULL, NULL, hi, NULL);
#else
    {
        RECT r;
        w = 320; hgt = 320;
        GW = w; GH = hgt;
        r.left = 0; r.top = 0; r.right = GW * 2; r.bottom = GH * 2;
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        hwnd = CreateWindowW(CLS, L"M480 노벨 (PC 테스트판)", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, hi, NULL);
        (void)sw; (void)sh;
    }
#endif
    if (!hwnd) { plat_log("CreateWindow failed"); return 1; }
    keys_setup(hwnd);
    fSmall = mkfont(12, 0);
    fMid = mkfont(15, 0);
    fBig = mkfont(20, 1);
    create_dib();
    if (!bits) { plat_log("dib FAILED"); return 1; }
    calc_dst();
    fullscreen();
    audio_start();
    plat_log("init...");
    nv_init(GW, GH, bits, GetTickCount());
    plat_log("init ok");
    redraw();
    ShowWindow(hwnd, show);
#ifdef _WIN32_WCE
    SetCursor(NULL);                     /* 휴대폰 화면에 화살표가 남지 않게 */
    { int k; for (k = 0; k < 16 && ShowCursor(FALSE) >= 0; k++) ; }   /* 표시 횟수가 0 밑으로 내려갈 때까지 */
#endif
    UpdateWindow(hwnd);
    /* 게임 반복: 메시지를 다 처리하고, 25ms 마다 진행. 그리기가 늦어도 진행 속도는 시계에 맞춤 */
    {
        DWORD last = GetTickCount();
        for (;;) {
            DWORD now;
            int quitmsg = 0;
            while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
                if (m.message == WM_QUIT) { quitmsg = 1; break; }
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
            if (quitmsg || !IsWindow(hwnd)) break;
            if (!app_active) { MsgWaitForMultipleObjects(0, NULL, FALSE, INFINITE, QS_ALLINPUT); last = GetTickCount(); continue; }
            now = GetTickCount();
            if (now - last >= 25) {
                int n = (int)((now - last) / 25), r = 0;
                if (n > 4) { n = 4; last = now; } else last += (DWORD)n * 25;
                while (n--) r |= nv_tick();
                if (r || need_draw) { need_draw = 0; redraw(); }
                if (nv_wants_quit()) { DestroyWindow(hwnd); continue; }
            } else if (need_draw) { need_draw = 0; redraw(); }
            else {
                DWORD w = 25 - (now - last);
                MsgWaitForMultipleObjects(0, NULL, FALSE, w > 2 ? w - 1 : 1, QS_ALLINPUT);
            }
        }
    }
    SelectObject(memdc, olddib);
    DeleteObject(dib);
    DeleteDC(memdc);
    DeleteObject(fSmall); DeleteObject(fMid); DeleteObject(fBig);
    return 0;
}
