/*
 * M480Slim - SCH-M480(WM6.1) 경량화 도구 (플래시 없이, 언제든 되돌리기)
 *
 * 하는 일
 *   - 상태: 남은 메모리·저장 공간·돌아가는 프로그램 수
 *   - 자동실행: 켤 때 자동으로 켜지는 앱 끄기/켜기 (끈 바로 가기는 이 폴더의 '꺼진자동실행'에 보관)
 *   - 오늘화면: 오늘 화면 항목(플러그인) 끄기/켜기 → 메모리 확보
 *   - 튜닝: 글자 캐시, 파일 캐시, 애니메이션, 오류 보고, 화면 꺼짐, 휴대폰 전파, 메모리 자동 확보
 *   - 정리: 켜진 앱 모두 닫기, 임시 파일 지우기, 돌아가는 프로그램 보기·끝내기
 *   - 바꾼 레지스트리 값은 처음 값을 M480Slim_backup.txt 에 적어 두고, [모두 원래대로]로 되돌림
 *   - 보고서: 자동실행·Init·서비스·오늘화면·프로세스 목록 → 2단계(커스텀 롬) 준비용
 *
 * 실행 인자 /bg : 화면 없이 상주 (메모리 자동 확보, 켤 때 전파 끄기)
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define APP_CLASS L"M480SlimWnd"
#define APP_TITLE L"M480 경량화"
#define APP_VER   L"1.0"

#define WM_SHOWME (WM_APP + 2)
#define T_TOAST   3
#define T_REFRESH 4
#define T_AUTOMEM 5
#define T_RADIOBOOT 6
#define T_SIP     7

#define AUTOMEM_MB   8      /* 남은 메모리가 이보다 적으면 오래된 앱 닫기 */
#define AUTOMEM_MS   10000

#ifndef VK_TSOFT1
#define VK_TSOFT1 VK_F1
#define VK_TSOFT2 VK_F2
#endif

#ifndef SPI_GETOEMINFO
#define SPI_GETOEMINFO 258
#endif

#ifdef PREVIEW_W
#define IS_PREVIEW 1
#else
#define IS_PREVIEW 0
#endif

/* 색 (M480Home·M480Batt와 같은 어두운 테마) */
#define C_BG      RGB(12, 12, 14)
#define C_CARD    RGB(30, 30, 34)
#define C_PRESS   RGB(58, 58, 66)
#define C_TEXT    RGB(246, 246, 248)
#define C_SUB     RGB(150, 150, 158)
#define C_DIM     RGB(90, 90, 98)
#define C_SEP     RGB(48, 48, 54)
#define C_ACCENT  RGB(70, 150, 255)
#define C_OK      RGB(90, 210, 120)
#define C_WARN    RGB(255, 196, 60)
#define C_BAD     RGB(240, 70, 70)

/* ------------------------------------------------------------------ */
/* CE 전용 함수 (실행 중에 불러옴)                                       */
/* ------------------------------------------------------------------ */
typedef BOOL   (WINAPI *PFN_Special)(HWND, LPWSTR, int, BOOL);
typedef BOOL   (WINAPI *PFN_FullScreen)(HWND, DWORD);
typedef DWORD  (WINAPI *PFN_SetPower)(LPCWSTR, DWORD, DWORD);
typedef HANDLE (WINAPI *PFN_Snap)(DWORD, DWORD);
typedef BOOL   (WINAPI *PFN_ProcIt)(HANDLE, void *);
typedef BOOL   (WINAPI *PFN_CloseSnap)(HANDLE);
/* TAPI */
typedef LONG (WINAPI *PFN_lineInitEx)(DWORD *, HINSTANCE, void *, LPCWSTR, DWORD *, DWORD *, void *);
typedef LONG (WINAPI *PFN_lineNegAPI)(DWORD, DWORD, DWORD, DWORD, DWORD *, void *);
typedef LONG (WINAPI *PFN_lineNegExt)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD *);
typedef LONG (WINAPI *PFN_lineDevCaps)(DWORD, DWORD, DWORD, DWORD, void *);
typedef LONG (WINAPI *PFN_lineOpen)(DWORD, DWORD, DWORD *, DWORD, DWORD, DWORD, DWORD, DWORD, void *);
typedef LONG (WINAPI *PFN_lineClose)(DWORD);
typedef LONG (WINAPI *PFN_lineShutdown)(DWORD);
typedef LONG (WINAPI *PFN_lineSetEq)(DWORD, DWORD);
typedef LONG (WINAPI *PFN_lineGetEq)(DWORD, DWORD *, DWORD *);

static PFN_Special pSpecial;
static PFN_FullScreen pFullScreen;
static PFN_SetPower pSetPower;
static PFN_Snap pSnap;
static PFN_ProcIt pProcFirst, pProcNext;
static PFN_CloseSnap pCloseSnap;
static PFN_lineInitEx pLineInit;
static PFN_lineNegAPI pLineNegAPI;
static PFN_lineNegExt pLineNegExt;
static PFN_lineDevCaps pLineDevCaps;
static PFN_lineOpen pLineOpen;
static PFN_lineClose pLineClose;
static PFN_lineShutdown pLineShutdown;
static PFN_lineSetEq pLineSetEq;
static PFN_lineGetEq pLineGetEq;

static void load_funcs(void)
{
    HMODULE h = LoadLibraryW(L"coredll.dll");
    if (h) {
        pSpecial = (PFN_Special)GetProcAddressW(h, L"SHGetSpecialFolderPath");
        pSetPower = (PFN_SetPower)GetProcAddressW(h, L"SetSystemPowerState");
        pLineInit = (PFN_lineInitEx)GetProcAddressW(h, L"lineInitializeEx");
        pLineNegAPI = (PFN_lineNegAPI)GetProcAddressW(h, L"lineNegotiateAPIVersion");
        pLineNegExt = (PFN_lineNegExt)GetProcAddressW(h, L"lineNegotiateExtVersion");
        pLineDevCaps = (PFN_lineDevCaps)GetProcAddressW(h, L"lineGetDevCaps");
        pLineOpen = (PFN_lineOpen)GetProcAddressW(h, L"lineOpen");
        pLineClose = (PFN_lineClose)GetProcAddressW(h, L"lineClose");
        pLineShutdown = (PFN_lineShutdown)GetProcAddressW(h, L"lineShutdown");
    }
    h = LoadLibraryW(L"aygshell.dll");
    if (h) pFullScreen = (PFN_FullScreen)GetProcAddressW(h, L"SHFullScreen");
    h = LoadLibraryW(L"toolhelp.dll");
    if (h) {
        pSnap = (PFN_Snap)GetProcAddressW(h, L"CreateToolhelp32Snapshot");
        pProcFirst = (PFN_ProcIt)GetProcAddressW(h, L"Process32First");
        pProcNext = (PFN_ProcIt)GetProcAddressW(h, L"Process32Next");
        pCloseSnap = (PFN_CloseSnap)GetProcAddressW(h, L"CloseToolhelp32Snapshot");
    }
    h = LoadLibraryW(L"cellcore.dll");
    if (h) {
        pLineSetEq = (PFN_lineSetEq)GetProcAddressW(h, L"lineSetEquipmentState");
        pLineGetEq = (PFN_lineGetEq)GetProcAddressW(h, L"lineGetEquipmentState");
    }
}

/* ------------------------------------------------------------------ */
/* 전역                                                                */
/* ------------------------------------------------------------------ */
static HWND g_hwnd;
static HINSTANCE g_inst;
static wchar_t g_exeDir[MAX_PATH], g_exePath[MAX_PATH];
static wchar_t g_bakPath[MAX_PATH], g_setPath[MAX_PATH], g_offDir[MAX_PATH], g_startDir[MAX_PATH];
static int g_scale = 1;
#define S(x) ((x) * g_scale)
static int W, H;
static HDC g_dc;
static HFONT fBig, fHead, fBold, fNorm, fSmall;
static int g_bg;              /* /bg 로 켜짐 (화면 없이 상주) */

static int g_tab;             /* 0 상태 1 자동실행 2 오늘화면 3 튜닝 4 정리 */
#define NTAB 5
static int g_scroll[NTAB], g_contentH;
static wchar_t g_toast[100];
static DWORD g_toastUntil;
static int g_armId;
static DWORD g_armTime;
static int g_needReboot;
static int g_autoClosed;      /* 메모리 자동 확보로 닫은 앱 수 */

typedef struct { RECT r; int id; } Hit;
#define HITN 96
static Hit g_hit[HITN];
static int g_hitN;
static int g_down = -1, g_downY, g_dragged, g_scroll0;

enum {
    B_TAB = 1,            /* 1..5 */
    B_PRESET = 10, B_RESTORE, B_REBOOT, B_REPORT, B_CLOSEALL, B_TEMP, B_HIDE,
    B_START = 100, B_TODAY = 200, B_TWEAK = 300, B_KILL = 400
};

#define CONTENT_TOP (S(30) + S(30))

/* 설정 (M480Slim_set.txt) */
static int g_setAutoMem, g_setRadioOff;

/* ------------------------------------------------------------------ */
/* 작은 도우미                                                          */
/* ------------------------------------------------------------------ */
static int file_exists(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != 0xFFFFFFFF && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static int dir_exists(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != 0xFFFFFFFF && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static void redraw(void) { if (g_hwnd) InvalidateRect(g_hwnd, NULL, FALSE); }
static void toast(const wchar_t *s)
{
    wcsncpy(g_toast, s, 99); g_toast[99] = 0;
    g_toastUntil = GetTickCount() + 2200;
    if (g_hwnd) SetTimer(g_hwnd, T_TOAST, 300, NULL);
    redraw();
}
/* 위험한 동작: 3초 안에 한 번 더 눌러야 실행 */
static int armed(int id, const wchar_t *msg)
{
    DWORD now = GetTickCount();
    if (g_armId == id && now - g_armTime < 3000) { g_armId = 0; return 1; }
    g_armId = id; g_armTime = now;
    toast(msg);
    return 0;
}
static int lower_eq(const wchar_t *a, const wchar_t *b)
{
    return _wcsicmp(a, b) == 0;
}

/* ------------------------------------------------------------------ */
/* 메모리·저장 공간                                                     */
/* ------------------------------------------------------------------ */
static int mem_avail_mb(void)
{
    MEMORYSTATUS ms;
    memset(&ms, 0, sizeof(ms));
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatus(&ms);
#ifdef PREVIEW_W
    return 21;
#else
    return (int)(ms.dwAvailPhys / (1024 * 1024));
#endif
}
static int mem_total_mb(void)
{
    MEMORYSTATUS ms;
    memset(&ms, 0, sizeof(ms));
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatus(&ms);
#ifdef PREVIEW_W
    return 53;
#else
    return (int)(ms.dwTotalPhys / (1024 * 1024));
#endif
}
static int disk_free_mb(const wchar_t *path, int *total)
{
    ULARGE_INTEGER fr, tot, tf;
    *total = 0;
    if (!GetDiskFreeSpaceExW(path, &fr, &tot, &tf)) return -1;
    *total = (int)(tot.QuadPart / (1024 * 1024));
    return (int)(fr.QuadPart / (1024 * 1024));
}
static int find_card(wchar_t *out)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(L"\\*", &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY)) {
            _snwprintf(out, MAX_PATH, L"\\%s", fd.cFileName);
            FindClose(h);
            return 1;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return 0;
}

/* ------------------------------------------------------------------ */
/* 설정 파일                                                            */
/* ------------------------------------------------------------------ */
static void set_load(void)
{
    char buf[256];
    DWORD rd = 0;
    HANDLE f = CreateFileW(g_setPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    g_setAutoMem = g_setRadioOff = 0;
    if (f == INVALID_HANDLE_VALUE) return;
    ReadFile(f, buf, sizeof(buf) - 1, &rd, NULL);
    CloseHandle(f);
    buf[rd] = 0;
    if (strstr(buf, "automem=1")) g_setAutoMem = 1;
    if (strstr(buf, "radio_off=1")) g_setRadioOff = 1;
}

static void startup_dir(wchar_t *d)
{
    static const wchar_t *const fb[] = { L"\\Windows\\StartUp", L"\\Windows\\시작프로그램", L"\\Windows\\시작 프로그램", NULL };
    int i;
    d[0] = 0;
    if (pSpecial && pSpecial(NULL, d, 7 /* CSIDL_STARTUP */, FALSE) && d[0]) return;
    wcscpy(d, fb[0]);
    for (i = 0; fb[i]; i++)
        if (dir_exists(fb[i])) { wcscpy(d, fb[i]); break; }
}

/* 자동 상주(/bg) 바로 가기: 메모리 자동 확보 또는 전파 끄기가 켜져 있으면 둠 */
static void self_lnk_update(void)
{
    wchar_t p[MAX_PATH];
    _snwprintf(p, MAX_PATH, L"%s\\M480Slim.lnk", g_startDir);
    if (IS_PREVIEW) return;
    if (g_setAutoMem || g_setRadioOff) {
        char a[MAX_PATH * 2], body[MAX_PATH * 2 + 16], s[MAX_PATH * 2 + 32];
        HANDLE f;
        DWORD wr;
        WideCharToMultiByte(CP_ACP, 0, g_exePath, -1, a, sizeof(a), NULL, NULL);
        _snprintf(body, sizeof(body), "\"%s\" /bg", a);
        _snprintf(s, sizeof(s), "%d#%s", (int)strlen(body), body);
        f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) { WriteFile(f, s, (DWORD)strlen(s), &wr, NULL); CloseHandle(f); }
    } else {
        DeleteFileW(p);
    }
}

static void set_save(void)
{
    char buf[64];
    DWORD wr;
    HANDLE f;
    if (!IS_PREVIEW) {
        f = CreateFileW(g_setPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            _snprintf(buf, sizeof(buf), "automem=%d\r\nradio_off=%d\r\n", g_setAutoMem, g_setRadioOff);
            WriteFile(f, buf, (DWORD)strlen(buf), &wr, NULL);
            CloseHandle(f);
        }
    }
    self_lnk_update();
    if (g_hwnd) {
        if (g_setAutoMem) SetTimer(g_hwnd, T_AUTOMEM, AUTOMEM_MS, NULL);
        else KillTimer(g_hwnd, T_AUTOMEM);
    }
}

/* ------------------------------------------------------------------ */
/* 레지스트리 백업 (M480Slim_backup.txt, UTF-16)                          */
/*   한 줄: R<TAB>HKLM|HKCU<TAB>키<TAB>값이름<TAB>형식(-1 = 원래 없음)<TAB>16진수 */
/* ------------------------------------------------------------------ */
typedef struct {
    int cu;                 /* 1 = HKCU */
    wchar_t key[120];
    wchar_t val[40];
    int type;               /* -1 = 원래 없던 값 */
    int len;
    BYTE data[128];
} Bak;
#define BAKN 96
static Bak g_bak[BAKN];
static int g_bakN;

static HKEY root_of(int cu) { return cu ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE; }

static void bak_save(void)
{
    HANDLE f;
    DWORD wr;
    int i, j;
    wchar_t line[600], hex[300];
    static const wchar_t bom = 0xFEFF;
    if (IS_PREVIEW) return;
    if (g_bakN == 0) { DeleteFileW(g_bakPath); return; }
    f = CreateFileW(g_bakPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    WriteFile(f, &bom, 2, &wr, NULL);
    for (i = 0; i < g_bakN; i++) {
        Bak *b = &g_bak[i];
        hex[0] = 0;
        for (j = 0; j < b->len && j < 128; j++) _snwprintf(hex + j * 2, 3, L"%02X", b->data[j]);
        hex[b->len * 2] = 0;
        _snwprintf(line, 600, L"R\t%s\t%s\t%s\t%d\t%s\r\n", b->cu ? L"HKCU" : L"HKLM", b->key, b->val, b->type, hex);
        line[599] = 0;
        WriteFile(f, line, (DWORD)(wcslen(line) * 2), &wr, NULL);
    }
    CloseHandle(f);
}

static int hexv(wchar_t c)
{
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (c >= L'A' && c <= L'F') return c - L'A' + 10;
    if (c >= L'a' && c <= L'f') return c - L'a' + 10;
    return 0;
}

static void bak_load(void)
{
    HANDLE f;
    DWORD sz, rd = 0;
    wchar_t *buf, *p, *e;
    g_bakN = 0;
    f = CreateFileW(g_bakPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    sz = GetFileSize(f, NULL);
    if (sz == 0xFFFFFFFF || sz > 256 * 1024) { CloseHandle(f); return; }
    buf = (wchar_t *)malloc(sz + 4);
    if (!buf) { CloseHandle(f); return; }
    ReadFile(f, buf, sz, &rd, NULL);
    CloseHandle(f);
    buf[rd / 2] = 0;
    p = buf;
    if (*p == 0xFEFF) p++;
    while (*p && g_bakN < BAKN) {
        wchar_t *fld[6];
        int n = 0;
        e = p;
        while (*e && *e != L'\r' && *e != L'\n') e++;
        if (*e) { *e = 0; e++; }
        fld[n++] = p;
        {
            wchar_t *q = p;
            while (*q && n < 6) { if (*q == L'\t') { *q = 0; fld[n++] = q + 1; } q++; }
        }
        if (n == 6 && fld[0][0] == L'R') {
            Bak *b = &g_bak[g_bakN];
            int k, hl = (int)wcslen(fld[5]);
            memset(b, 0, sizeof(*b));
            b->cu = wcscmp(fld[1], L"HKCU") == 0;
            wcsncpy(b->key, fld[2], 119);
            wcsncpy(b->val, fld[3], 39);
            b->type = (int)wcstol(fld[4], NULL, 10);
            b->len = hl / 2;
            if (b->len > 128) b->len = 128;
            for (k = 0; k < b->len; k++) b->data[k] = (BYTE)(hexv(fld[5][k * 2]) * 16 + hexv(fld[5][k * 2 + 1]));
            g_bakN++;
        }
        while (*e == L'\r' || *e == L'\n') e++;
        p = e;
    }
    free(buf);
}

static int bak_find(int cu, const wchar_t *key, const wchar_t *val)
{
    int i;
    for (i = 0; i < g_bakN; i++)
        if (g_bak[i].cu == cu && lower_eq(g_bak[i].key, key) && lower_eq(g_bak[i].val, val)) return i;
    return -1;
}

/* 처음 바꿀 때만 원래 값을 적어 둠 */
static void bak_take(int cu, const wchar_t *key, const wchar_t *val)
{
    HKEY k;
    Bak *b;
    DWORD type = 0, len = 128;
    if (bak_find(cu, key, val) >= 0 || g_bakN >= BAKN) return;
    b = &g_bak[g_bakN];
    memset(b, 0, sizeof(*b));
    b->cu = cu;
    wcsncpy(b->key, key, 119);
    wcsncpy(b->val, val, 39);
    b->type = -1;
    if (RegOpenKeyExW(root_of(cu), key, 0, 0, &k) == ERROR_SUCCESS) {
        if (RegQueryValueExW(k, val, NULL, &type, b->data, &len) == ERROR_SUCCESS && len <= 128) {
            b->type = (int)type;
            b->len = (int)len;
        }
        RegCloseKey(k);
    }
    g_bakN++;
    bak_save();
}

static void reg_flush(void)
{
    RegFlushKey(HKEY_LOCAL_MACHINE);
    RegFlushKey(HKEY_CURRENT_USER);
}

static int reg_get_dword(int cu, const wchar_t *key, const wchar_t *val, DWORD *out)
{
    HKEY k;
    DWORD type = 0, len = 4, v = 0;
    int ok = 0;
    if (RegOpenKeyExW(root_of(cu), key, 0, 0, &k) != ERROR_SUCCESS) return 0;
    if (RegQueryValueExW(k, val, NULL, &type, (BYTE *)&v, &len) == ERROR_SUCCESS && type == REG_DWORD) { *out = v; ok = 1; }
    RegCloseKey(k);
    return ok;
}

static void reg_set_dword(int cu, const wchar_t *key, const wchar_t *val, DWORD v)
{
    HKEY k;
    DWORD disp;
    if (IS_PREVIEW) return;
    bak_take(cu, key, val);
    if (RegCreateKeyExW(root_of(cu), key, 0, NULL, 0, 0, NULL, &k, &disp) == ERROR_SUCCESS) {
        RegSetValueExW(k, val, 0, REG_DWORD, (const BYTE *)&v, 4);
        RegCloseKey(k);
    }
}

/* 백업 항목 하나를 원래대로 (i 번째), 목록에서 뺌 */
static void bak_restore_at(int i)
{
    Bak *b = &g_bak[i];
    HKEY k;
    DWORD disp;
    if (!IS_PREVIEW && RegCreateKeyExW(root_of(b->cu), b->key, 0, NULL, 0, 0, NULL, &k, &disp) == ERROR_SUCCESS) {
        if (b->type < 0) RegDeleteValueW(k, b->val);
        else RegSetValueExW(k, b->val, 0, (DWORD)b->type, b->data, (DWORD)b->len);
        RegCloseKey(k);
    }
    memmove(&g_bak[i], &g_bak[i + 1], (g_bakN - i - 1) * sizeof(Bak));
    g_bakN--;
}
static void reg_restore(int cu, const wchar_t *key, const wchar_t *val)
{
    int i = bak_find(cu, key, val);
    if (i >= 0) { bak_restore_at(i); bak_save(); }
}

/* ------------------------------------------------------------------ */
/* 알림 (오늘 화면 새로 그리기, 화면 꺼짐 시간 적용)                     */
/* ------------------------------------------------------------------ */
static void notify_today(void)
{
    if (IS_PREVIEW) return;
    PostMessageW(HWND_BROADCAST, WM_WININICHANGE, 0xF2, 0);
}
static void notify_backlight(void)
{
    HANDLE e;
    if (IS_PREVIEW) return;
    e = CreateEventW(NULL, FALSE, FALSE, L"BackLightChangeEvent");
    if (e) { SetEvent(e); CloseHandle(e); }
}

/* ------------------------------------------------------------------ */
/* 휴대폰 전파 (TAPI / ExTAPI)                                           */
/* ------------------------------------------------------------------ */
static DWORD g_lineApp, g_line;
static int g_radioOpen = -1;   /* -1 아직, 0 실패, 1 열림 */
static int g_radioState = -1;  /* -1 모름, 0 꺼짐, 1 켜짐 */

static int radio_open(void)
{
    DWORD nDev = 0, apiVer = 0x00020000, dev, ver, extVer;
    BYTE ext[16];
    DWORD params[6];
    if (g_radioOpen >= 0) return g_radioOpen;
    g_radioOpen = 0;
    if (!pLineInit || !pLineNegAPI || !pLineDevCaps || !pLineOpen || !pLineSetEq) return 0;
    memset(params, 0, sizeof(params));
    params[0] = sizeof(params);
    params[3] = 2; /* LINEINITIALIZEEXOPTION_USEEVENT */
    if (pLineInit(&g_lineApp, g_inst, NULL, L"M480Slim", &nDev, &apiVer, params) != 0) return 0;
    for (dev = 0; dev < nDev; dev++) {
        DWORD caps[256];
        wchar_t name[64];
        ver = 0;
        memset(ext, 0, sizeof(ext));
        if (pLineNegAPI(g_lineApp, dev, 0x00010003, 0x00020002, &ver, ext) != 0) continue;
        memset(caps, 0, sizeof(caps));
        caps[0] = sizeof(caps);
        if (pLineDevCaps(g_lineApp, dev, ver, 0, caps) != 0) continue;
        name[0] = 0;
        if (caps[8] > 0 && caps[9] + caps[8] <= sizeof(caps)) {
            int n = (int)(caps[8] / 2);
            if (n > 63) n = 63;
            memcpy(name, (BYTE *)caps + caps[9], n * 2);
            name[n] = 0;
        }
        if (!wcsstr(name, L"Cellular")) continue;
        extVer = 0;
        if (pLineNegExt) pLineNegExt(g_lineApp, dev, ver, 0x00010000, 0x00010000, &extVer);
        if (pLineOpen(g_lineApp, dev, &g_line, ver, extVer, 0, 4 /* OWNER */, 4 /* INTERACTIVEVOICE */, NULL) == 0) {
            g_radioOpen = 1;
            return 1;
        }
        if (pLineOpen(g_lineApp, dev, &g_line, ver, extVer, 0, 1 /* NONE */, 0, NULL) == 0) {
            g_radioOpen = 1;
            return 1;
        }
    }
    if (pLineShutdown) pLineShutdown(g_lineApp);
    g_lineApp = 0;
    return 0;
}
static void radio_close(void)
{
    if (g_radioOpen == 1) {
        if (pLineClose) pLineClose(g_line);
        if (pLineShutdown) pLineShutdown(g_lineApp);
    }
    g_radioOpen = -1;
}
static int radio_get(void)
{
    DWORD eq = 0, rs = 0;
    if (IS_PREVIEW) return g_setRadioOff ? 0 : 1;
    if (!radio_open() || !pLineGetEq) return -1;
    if (pLineGetEq(g_line, &eq, &rs) != 0) return -1;
    return eq == 5 ? 1 : 0;   /* LINEEQUIPSTATE_FULL */
}
static int radio_set(int on)
{
    if (IS_PREVIEW) { g_radioState = on; return 1; }
    if (!radio_open()) return 0;
    if (pLineSetEq(g_line, on ? 5 : 1 /* MINIMUM */) != 0) return 0;
    g_radioState = on;
    return 1;
}
/* 직접 끌 수 없을 때: 무선 관리자 열기 */
static void open_wireless_mgr(void)
{
    static const wchar_t *const ex[] = { L"\\Windows\\wrlsmgr.exe", L"\\Windows\\CommMgr.exe", L"\\Windows\\WirelessMgr.exe", NULL };
    int i;
    for (i = 0; ex[i]; i++) {
        PROCESS_INFORMATION pi;
        if (!file_exists(ex[i])) continue;
        if (CreateProcessW(ex[i], NULL, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi)) {
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            return;
        }
    }
}

/* ------------------------------------------------------------------ */
/* 튜닝 항목                                                            */
/* ------------------------------------------------------------------ */
enum { K_REG, K_RADIO, K_AUTOMEM };
typedef struct {
    const wchar_t *name, *desc;
    int kind;
    int cu;
    const wchar_t *key, *val;   /* 첫 번째 값 (켜짐 판정 기준) */
    const wchar_t *key2, *val2; /* 같이 바꾸는 두 번째 값 (없으면 NULL) */
    DWORD on;
    int reboot;
    int cat;                    /* 0 속도 1 메모리 2 배터리 */
} Tweak;

static const Tweak g_tw[] = {
    { L"글자 그리기 캐시 늘리기", L"글자가 많은 화면(웹·메뉴)이 덜 버벅입니다",
      K_REG, 0, L"System\\GDI\\GLYPHCACHE", L"limit", NULL, NULL, 16384, 1, 0 },
    { L"파일 읽기 캐시 켜기", L"내장 메모리·SD카드에서 앱과 파일을 더 빨리 읽습니다 (메모리 약 2MB 사용)",
      K_REG, 0, L"System\\StorageManager\\FATFS", L"CacheSize",
      L"System\\StorageManager\\Profiles\\SDMemory\\FATFS", L"CacheSize", 2048, 1, 0 },
    { L"메뉴·창 애니메이션 끄기", L"메뉴와 창이 움직이는 효과 없이 바로 뜹니다",
      K_REG, 0, L"System\\GWE\\Menu", L"AniType", L"System\\GWE", L"Animate", 0, 1, 0 },
    { L"오류 보고 끄기", L"앱이 튕길 때 오류 보고서를 만드느라 멈추는 시간과 저장 공간 낭비를 없앱니다",
      K_REG, 0, L"System\\ErrorReporting\\DumpSettings", L"DumpEnabled", NULL, NULL, 0, 0, 1 },
    { L"메모리 자동 확보", L"남은 메모리가 8MB 아래로 떨어지면 뒤에 숨은 오래된 앱부터 닫습니다 (음악·라디오·통화·홈·캡처는 안 닫음)",
      K_AUTOMEM, 0, NULL, NULL, NULL, NULL, 0, 0, 1 },
    { L"휴대폰 전파 끄기", L"통화망을 안 쓰니 신호 찾기로 새는 배터리·발열을 막습니다 (Wi-Fi·블루투스는 그대로, 켤 때마다 다시 꺼 줌)",
      K_RADIO, 0, NULL, NULL, NULL, NULL, 0, 0, 2 },
    { L"화면 빨리 끄기", L"배터리로 쓸 때 30초 동안 안 만지면 화면이 꺼집니다 (충전 중에는 그대로)",
      K_REG, 1, L"ControlPanel\\Backlight", L"BatteryTimeout", NULL, NULL, 30, 0, 2 },
};
#define NTW (int)(sizeof(g_tw) / sizeof(g_tw[0]))
static int g_pvTw[NTW];   /* 미리보기용 */

static int tweak_on(int i)
{
    const Tweak *t = &g_tw[i];
    DWORD v;
    if (IS_PREVIEW && t->kind == K_REG) return g_pvTw[i];
    switch (t->kind) {
    case K_AUTOMEM: return g_setAutoMem;
    case K_RADIO: return g_setRadioOff;
    default:
        if (!reg_get_dword(t->cu, t->key, t->val, &v)) return 0;
        return v == t->on;
    }
}

static void tweak_set(int i, int on)
{
    const Tweak *t = &g_tw[i];
    switch (t->kind) {
    case K_AUTOMEM:
        g_setAutoMem = on;
        set_save();
        break;
    case K_RADIO:
        if (on) {
            if (!radio_set(0)) {
                toast(L"전파를 직접 못 꿉니다 - 무선 관리자에서 '전화'를 꺼 주세요");
                open_wireless_mgr();
            }
        } else {
            radio_set(1);
        }
        g_setRadioOff = on;
        set_save();
        break;
    default:
        if (IS_PREVIEW) { g_pvTw[i] = on; break; }
        if (on) {
            reg_set_dword(t->cu, t->key, t->val, t->on);
            if (t->key2) reg_set_dword(t->cu, t->key2, t->val2, t->on);
        } else {
            reg_restore(t->cu, t->key, t->val);
            if (t->key2) reg_restore(t->cu, t->key2, t->val2);
        }
        reg_flush();
        if (t->cu == 1 && wcsstr(t->key, L"Backlight")) notify_backlight();
        break;
    }
    if (t->reboot) g_needReboot = 1;
}

/* ------------------------------------------------------------------ */
/* 오늘 화면 항목                                                        */
/* ------------------------------------------------------------------ */
#define TODAY_KEY L"Software\\Microsoft\\Today\\Items"
typedef struct { wchar_t key[80]; wchar_t disp[64]; int on; } TodayItem;
#define TODAYN 32
static TodayItem g_today[TODAYN];
static int g_todayN;

static void today_name(const wchar_t *k, wchar_t *out)
{
    static const wchar_t *const map[][2] = {
        { L"Date", L"날짜" }, { L"Owner", L"소유자 정보" }, { L"Calendar", L"일정" },
        { L"Appointment", L"일정" }, { L"Tasks", L"작업" }, { L"Mail", L"메일" },
        { L"Messaging", L"메시지" }, { L"Inbox", L"메시지" }, { L"Windows Live", L"윈도우 라이브" },
        { L"Wireless", L"무선 상태" }, { L"Device Lock", L"기기 잠금" }, { L"Getting Started", L"시작하기" },
        { L"Music", L"음악" }, { L"Weather", L"날씨" }, { L"Clock", L"시계" }, { NULL, NULL }
    };
    wchar_t raw[80];
    int i, n;
    const wchar_t *s = k;
    while (*s == L'"') s++;
    wcsncpy(raw, s, 79); raw[79] = 0;
    n = (int)wcslen(raw);
    while (n > 0 && raw[n - 1] == L'"') raw[--n] = 0;
    for (i = 0; map[i][0]; i++) {
        if (lower_eq(raw, map[i][0])) { _snwprintf(out, 63, L"%s (%s)", map[i][1], raw); out[63] = 0; return; }
    }
    wcsncpy(out, raw, 63); out[63] = 0;
}

static void today_load(void)
{
    HKEY k;
    DWORD i;
    g_todayN = 0;
#ifdef PREVIEW_W
    {
        static const wchar_t *const pv[] = { L"\"Date\"", L"\"Owner\"", L"\"Calendar\"", L"\"Messaging\"",
                                             L"\"Tasks\"", L"\"Samsung Widget\"", L"\"Wireless\"", NULL };
        for (i = 0; pv[i]; i++) {
            wcscpy(g_today[i].key, pv[i]);
            today_name(pv[i], g_today[i].disp);
            g_today[i].on = (i % 3) != 2;
            g_todayN++;
        }
        return;
    }
#endif
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, TODAY_KEY, 0, 0, &k) != ERROR_SUCCESS) return;
    for (i = 0; g_todayN < TODAYN; i++) {
        wchar_t name[80], sub[200];
        DWORD nl = 80, v = 1;
        if (RegEnumKeyExW(k, i, name, &nl, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        wcscpy(g_today[g_todayN].key, name);
        today_name(name, g_today[g_todayN].disp);
        _snwprintf(sub, 200, L"%s\\%s", TODAY_KEY, name);
        if (!reg_get_dword(0, sub, L"Enabled", &v)) v = 1;
        g_today[g_todayN].on = v != 0;
        g_todayN++;
    }
    RegCloseKey(k);
}

static void today_set(int i, int on)
{
    wchar_t sub[200];
    if (i < 0 || i >= g_todayN) return;
    g_today[i].on = on;
    if (IS_PREVIEW) return;
    _snwprintf(sub, 200, L"%s\\%s", TODAY_KEY, g_today[i].key);
    if (on) {
        if (bak_find(0, sub, L"Enabled") >= 0) reg_restore(0, sub, L"Enabled");
        else reg_set_dword(0, sub, L"Enabled", 1);
    } else {
        reg_set_dword(0, sub, L"Enabled", 0);
    }
    reg_flush();
    notify_today();
}

/* ------------------------------------------------------------------ */
/* 자동 실행 (시작 프로그램 폴더의 바로 가기)                             */
/* ------------------------------------------------------------------ */
typedef struct { wchar_t file[64]; wchar_t disp[64]; int on; int warn; } StartItem;
#define STARTN 40
static StartItem g_start[STARTN];
static int g_startN;

static void start_add(const wchar_t *file, int on)
{
    StartItem *s;
    wchar_t *dot;
    if (g_startN >= STARTN) return;
    if (lower_eq(file, L"M480Slim.lnk")) return;  /* 내 것은 튜닝 탭에서 관리 */
    s = &g_start[g_startN++];
    wcsncpy(s->file, file, 63); s->file[63] = 0;
    wcsncpy(s->disp, file, 63); s->disp[63] = 0;
    dot = wcsrchr(s->disp, L'.');
    if (dot && lower_eq(dot, L".lnk")) *dot = 0;
    s->on = on;
    s->warn = wcsstr(file, L"M480Home") != NULL || wcsstr(file, L"Home") != NULL;
}

static void start_scan(const wchar_t *dir, int on)
{
    WIN32_FIND_DATAW fd;
    wchar_t pat[MAX_PATH];
    HANDLE h;
    _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (lower_eq(fd.cFileName, L"desktop.ini")) continue;
        start_add(fd.cFileName, on);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void start_load(void)
{
    g_startN = 0;
#ifdef PREVIEW_W
    start_add(L"M480Home.lnk", 1);
    start_add(L"M480Batt.lnk", 1);
    start_add(L"Samsung Widget.lnk", 1);
    start_add(L"ActiveSync.lnk", 1);
    start_add(L"Mobile Messenger.lnk", 0);
    return;
#endif
    start_scan(g_startDir, 1);
    start_scan(g_offDir, 0);
}

static void start_set(int i, int on)
{
    wchar_t a[MAX_PATH], b[MAX_PATH];
    if (i < 0 || i >= g_startN) return;
    if (IS_PREVIEW) { g_start[i].on = on; return; }
    CreateDirectoryW(g_offDir, NULL);
    _snwprintf(a, MAX_PATH, L"%s\\%s", on ? g_offDir : g_startDir, g_start[i].file);
    _snwprintf(b, MAX_PATH, L"%s\\%s", on ? g_startDir : g_offDir, g_start[i].file);
    DeleteFileW(b);
    if (MoveFileW(a, b)) g_start[i].on = on;
    else toast(L"옮기지 못했습니다");
}

/* ------------------------------------------------------------------ */
/* 프로세스                                                             */
/* ------------------------------------------------------------------ */
typedef struct {
    DWORD dwSize, cntUsage, th32ProcessID, th32DefaultHeapID, th32ModuleID, cntThreads, th32ParentProcessID;
    LONG pcPriClassBase;
    DWORD dwFlags;
    WCHAR szExeFile[MAX_PATH];
    DWORD th32MemoryBase, th32AccessKey;
} PE32;

typedef struct { wchar_t name[40]; DWORD pid; int threads; int prot; } ProcItem;
#define PROCN 64
static ProcItem g_proc[PROCN];
static int g_procN;

/* 끄면 기기가 멈추거나 이상해지는 시스템 프로그램 */
static int is_protected(const wchar_t *n)
{
    static const wchar_t *const sys[] = {
        L"nk.exe", L"filesys.exe", L"device.exe", L"gwes.exe", L"services.exe", L"shell32.exe",
        L"connmgr.exe", L"cprog.exe", L"udevice.exe", L"srvtrust.exe", L"rapiclnt.exe", L"repllog.exe",
        L"cellcore.exe", L"rilgsm.exe", L"sddaemon.exe", L"bthelper.exe", L"btmgr.exe",
        L"M480Slim.exe", L"M480Home.exe", L"poutlook.exe", L"wavedev.exe", NULL
    };
    int i;
    for (i = 0; sys[i]; i++) if (lower_eq(n, sys[i])) return 1;
    return 0;
}

static void proc_add(const wchar_t *n, DWORD pid, int th)
{
    ProcItem *p;
    if (g_procN >= PROCN) return;
    p = &g_proc[g_procN++];
    wcsncpy(p->name, n, 39); p->name[39] = 0;
    p->pid = pid;
    p->threads = th;
    p->prot = is_protected(n);
}

static void proc_load_raw(void)
{
    HANDLE s;
    PE32 pe;
    g_procN = 0;
#ifdef PREVIEW_W
    proc_add(L"nk.exe", 1, 12); proc_add(L"filesys.exe", 2, 9); proc_add(L"device.exe", 3, 40);
    proc_add(L"gwes.exe", 4, 14); proc_add(L"services.exe", 5, 18); proc_add(L"shell32.exe", 6, 11);
    proc_add(L"connmgr.exe", 7, 6); proc_add(L"cprog.exe", 8, 7); proc_add(L"SamsungWidget.exe", 9, 5);
    proc_add(L"tmail.exe", 10, 4); proc_add(L"M480Home.exe", 11, 3); proc_add(L"M480Web.exe", 12, 6);
    return;
#endif
    if (!pSnap || !pProcFirst || !pProcNext) return;
    s = pSnap(0x00000002 | 0x40000000, 0);   /* SNAPPROCESS | SNAPNOHEAPS */
    if (s == INVALID_HANDLE_VALUE || !s) return;
    memset(&pe, 0, sizeof(pe));
    pe.dwSize = sizeof(pe);
    if (pProcFirst(s, &pe)) {
        do {
            proc_add(pe.szExeFile, pe.th32ProcessID, (int)pe.cntThreads);
            pe.dwSize = sizeof(pe);
        } while (pProcNext(s, &pe));
    }
    if (pCloseSnap) pCloseSnap(s); else CloseHandle(s);
}

/* 끌 수 있는 프로그램을 위로 */
static void proc_sort(void)
{
    ProcItem tmp[PROCN];
    int i, n = 0;
    for (i = 0; i < g_procN; i++) if (!g_proc[i].prot) tmp[n++] = g_proc[i];
    for (i = 0; i < g_procN; i++) if (g_proc[i].prot) tmp[n++] = g_proc[i];
    memcpy(g_proc, tmp, n * sizeof(ProcItem));
}

static void proc_load(void)
{
    proc_load_raw();
    proc_sort();
}

static const wchar_t *proc_name_of(DWORD pid)
{
    int i;
    for (i = 0; i < g_procN; i++) if (g_proc[i].pid == pid) return g_proc[i].name;
    return L"";
}

static void proc_kill(int i)
{
    HANDLE h;
    if (i < 0 || i >= g_procN || g_proc[i].prot) return;
    if (IS_PREVIEW) { toast(L"끝냈습니다"); return; }
    h = OpenProcess(0, FALSE, g_proc[i].pid);
    if (h) {
        if (TerminateProcess(h, 0)) toast(L"끝냈습니다");
        else toast(L"끝내지 못했습니다");
        CloseHandle(h);
    }
    Sleep(300);
    proc_load();
}

/* ------------------------------------------------------------------ */
/* 앱 창 닫기 (켜진 앱 모두 닫기 / 메모리 자동 확보)                      */
/* ------------------------------------------------------------------ */
#define WINN 32
static HWND g_wins[WINN];
static int g_winN;

/* 자동 확보 때 안 닫는 앱 (뒤에서 소리 내거나 상주하는 것) */
static int keep_alive(const wchar_t *exe)
{
    static const wchar_t *const keep[] = {
        L"M480Music.exe", L"M480Radio.exe", L"M480Call.exe", L"M480Home.exe", L"M480Batt.exe",
        L"M480Cap.exe", L"M480Slim.exe", L"M480Share.exe", L"M480Player.exe", NULL
    };
    int i;
    for (i = 0; keep[i]; i++) if (lower_eq(exe, keep[i])) return 1;
    return 0;
}

static BOOL CALLBACK enum_app(HWND h, LPARAM lp)
{
    wchar_t cls[64], title[8];
    DWORD pid = 0;
    const wchar_t *exe;
    (void)lp;
    if (g_winN >= WINN) return FALSE;
    if (h == g_hwnd || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    if (GetWindowTextW(h, title, 8) <= 0) return TRUE;
    cls[0] = 0;
    GetClassNameW(h, cls, 64);
    if (lower_eq(cls, L"HHTaskBar") || lower_eq(cls, L"DesktopExplorerWindow") || lower_eq(cls, L"MS_SIPBUTTON") ||
        lower_eq(cls, L"menu_worker"))
        return TRUE;
    GetWindowThreadProcessId(h, &pid);
    exe = proc_name_of(pid);
    if (exe[0] && is_protected(exe)) return TRUE;      /* 시스템·홈·나 */
    if (lp == 1 && exe[0] && keep_alive(exe)) return TRUE;
    g_wins[g_winN++] = h;
    return TRUE;
}

static int collect_apps(int forAuto)
{
    g_winN = 0;
    proc_load();
    EnumWindows(enum_app, forAuto ? 1 : 0);
    return g_winN;
}

static void close_all_apps(void)
{
    int i, n, before, after;
    wchar_t s[100];
    before = mem_avail_mb();
    n = IS_PREVIEW ? 4 : collect_apps(0);
    for (i = 0; i < g_winN; i++) PostMessageW(g_wins[i], WM_CLOSE, 0, 0);
    if (!IS_PREVIEW && n) Sleep(1500);
    after = IS_PREVIEW ? before + 9 : mem_avail_mb();
    if (n == 0) wcscpy(s, L"닫을 앱이 없습니다");
    else _snwprintf(s, 100, L"앱 %d개를 닫았습니다 · 메모리 %+dMB", n, after - before);
    toast(s);
    proc_load();
}

/* 메모리 자동 확보: 맨 뒤(가장 오래 안 쓴) 앱 하나 닫기 */
static void automem_tick(void)
{
    HWND fg;
    int i;
    if (!g_setAutoMem || IS_PREVIEW) return;
    if (mem_avail_mb() >= AUTOMEM_MB) return;
    collect_apps(1);
    fg = GetForegroundWindow();
    for (i = g_winN - 1; i >= 0; i--) {
        if (g_wins[i] == fg) continue;
        PostMessageW(g_wins[i], WM_CLOSE, 0, 0);
        g_autoClosed++;
        break;
    }
}

/* ------------------------------------------------------------------ */
/* 임시 파일 지우기                                                      */
/* ------------------------------------------------------------------ */
static void del_tree(const wchar_t *dir, int self, DWORD *bytes, int *files, int depth)
{
    WIN32_FIND_DATAW fd;
    wchar_t pat[MAX_PATH], p[MAX_PATH];
    HANDLE h;
    if (depth > 8) return;
    _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf(p, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                del_tree(p, 1, bytes, files, depth + 1);
            } else {
                SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
                if (DeleteFileW(p)) { *bytes += fd.nFileSizeLow; (*files)++; }
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (self) RemoveDirectoryW(dir);
}

static void clean_temp(void)
{
    static const wchar_t *const dirs[] = {
        L"\\Temp", L"\\Windows\\Temp",
        L"\\Windows\\Profiles\\guest\\Temporary Internet Files",
        L"\\Windows\\Profiles\\guest\\History",
        L"\\Windows\\DumpFiles", NULL
    };
    DWORD bytes = 0;
    int files = 0, i;
    wchar_t s[100];
    if (IS_PREVIEW) { toast(L"파일 312개 · 4.8MB 지웠습니다"); return; }
    for (i = 0; dirs[i]; i++) if (dir_exists(dirs[i])) del_tree(dirs[i], 0, &bytes, &files, 0);
    if (files == 0) wcscpy(s, L"지울 임시 파일이 없습니다");
    else _snwprintf(s, 100, L"파일 %d개 · %d.%dMB 지웠습니다", files,
                    (int)(bytes / (1024 * 1024)), (int)(bytes % (1024 * 1024) * 10 / (1024 * 1024)));
    toast(s);
}

/* ------------------------------------------------------------------ */
/* 한 번에 적용 / 모두 되돌리기 / 다시 켜기                               */
/* ------------------------------------------------------------------ */
static int applied_count(void)
{
    int i, n = 0;
    for (i = 0; i < NTW; i++) if (tweak_on(i)) n++;
    return n;
}

static void apply_preset(void)
{
    int i, n = 0;
    wchar_t s[100];
    for (i = 0; i < NTW; i++) if (!tweak_on(i)) { tweak_set(i, 1); n++; }
    for (i = 0; i < g_todayN; i++) if (g_today[i].on) { today_set(i, 0); n++; }
    _snwprintf(s, 100, L"%d가지를 적용했습니다 · 다시 켜면 모두 적용", n);
    toast(s);
}

static void restore_all(void)
{
    int i;
    /* 전파·상주 */
    if (g_setRadioOff) radio_set(1);
    g_setAutoMem = g_setRadioOff = 0;
    set_save();
    /* 레지스트리: 나중에 바꾼 것부터 */
    for (i = g_bakN - 1; i >= 0; i--) bak_restore_at(i);
    g_bakN = 0;
    bak_save();
    if (!IS_PREVIEW) { reg_flush(); notify_today(); notify_backlight(); }
    /* 끈 자동실행 다시 켜기 */
    for (i = 0; i < g_startN; i++) if (!g_start[i].on) start_set(i, 1);
    if (IS_PREVIEW) { memset(g_pvTw, 0, sizeof(g_pvTw)); for (i = 0; i < g_todayN; i++) g_today[i].on = 1; }
    today_load();
    start_load();
    g_needReboot = 1;
    toast(L"모두 원래대로 돌렸습니다 · 다시 켜면 끝");
}

static void soft_reset(void)
{
    if (IS_PREVIEW) { toast(L"(미리보기) 다시 켜기"); return; }
    reg_flush();
    if (pSetPower) pSetPower(NULL, 0x00800000 /* POWER_STATE_RESET */, 0x00001000 /* POWER_FORCE */);
}

/* ------------------------------------------------------------------ */
/* 보고서 (2단계 커스텀 롬 준비용)                                        */
/* ------------------------------------------------------------------ */
static HANDLE g_rep;
static void rep(const wchar_t *fmt, ...)
{
    wchar_t b[600];
    DWORD wr;
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(b, 599, fmt, ap);
    va_end(ap);
    b[599] = 0;
    WriteFile(g_rep, b, (DWORD)(wcslen(b) * 2), &wr, NULL);
}

static void write_report(void)
{
    wchar_t path[MAX_PATH], oem[128], card[MAX_PATH];
    static const wchar_t bom = 0xFEFF;
    DWORD wr, i;
    SYSTEMTIME st;
    OSVERSIONINFOW ov;
    HKEY k;
    int tot, fr;
    _snwprintf(path, MAX_PATH, L"%sM480Slim_보고서.txt", g_exeDir);
    if (IS_PREVIEW) { toast(L"보고서를 저장했습니다"); return; }
    g_rep = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (g_rep == INVALID_HANDLE_VALUE) { toast(L"보고서를 저장하지 못했습니다"); return; }
    WriteFile(g_rep, &bom, 2, &wr, NULL);
    GetLocalTime(&st);
    rep(L"M480 경량화 보고서 (M480Slim %s)\r\n%04d-%02d-%02d %02d:%02d\r\n\r\n", APP_VER,
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    memset(&ov, 0, sizeof(ov));
    ov.dwOSVersionInfoSize = sizeof(ov);
    GetVersionExW(&ov);
    oem[0] = 0;
    SystemParametersInfoW(SPI_GETOEMINFO, 128, oem, 0);
    rep(L"[기기]\r\nOEM: %s\r\nOS: %d.%d.%d\r\n", oem, (int)ov.dwMajorVersion, (int)ov.dwMinorVersion, (int)ov.dwBuildNumber);
    rep(L"메모리: %dMB 남음 / %dMB\r\n", mem_avail_mb(), mem_total_mb());
    fr = disk_free_mb(L"\\", &tot);
    rep(L"내장 저장 공간: %dMB 남음 / %dMB\r\n", fr, tot);
    if (find_card(card)) { fr = disk_free_mb(card, &tot); rep(L"메모리카드(%s): %dMB 남음 / %dMB\r\n", card, fr, tot); }
    {
        int rs = radio_get();
        rep(L"휴대폰 전파: %s\r\n", rs < 0 ? L"확인 못 함" : rs ? L"켜짐" : L"꺼짐");
    }
    rep(L"\r\n[적용한 튜닝]\r\n");
    for (i = 0; i < (DWORD)NTW; i++) rep(L"%s %s\r\n", tweak_on(i) ? L"[켬]" : L"[  ]", g_tw[i].name);
    rep(L"\r\n[자동 실행 - %s]\r\n", g_startDir);
    for (i = 0; i < (DWORD)g_startN; i++) rep(L"%s %s\r\n", g_start[i].on ? L"[켬]" : L"[끔]", g_start[i].file);
    rep(L"\r\n[HKLM\\Init 시작 프로그램]\r\n");
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Init", 0, 0, &k) == ERROR_SUCCESS) {
        for (i = 0;; i++) {
            wchar_t name[64], data[200];
            DWORD nl = 64, dl = sizeof(data), type = 0;
            if (RegEnumValueW(k, i, name, &nl, NULL, &type, (BYTE *)data, &dl) != ERROR_SUCCESS) break;
            if (type == REG_SZ && _wcsnicmp(name, L"Launch", 6) == 0) { data[199] = 0; rep(L"%s = %s\r\n", name, data); }
        }
        RegCloseKey(k);
    }
    rep(L"\r\n[HKLM\\Services 서비스]\r\n");
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Services", 0, 0, &k) == ERROR_SUCCESS) {
        for (i = 0;; i++) {
            wchar_t name[64], sub[120], dll[100];
            DWORD nl = 64, dl = sizeof(dll), type = 0, fl = 0;
            HKEY sk;
            if (RegEnumKeyExW(k, i, name, &nl, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            dll[0] = 0;
            _snwprintf(sub, 120, L"Services\\%s", name);
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, sub, 0, 0, &sk) == ERROR_SUCCESS) {
                if (RegQueryValueExW(sk, L"Dll", NULL, &type, (BYTE *)dll, &dl) != ERROR_SUCCESS) dll[0] = 0;
                dll[99] = 0;
                RegCloseKey(sk);
            }
            reg_get_dword(0, sub, L"Flags", &fl);
            rep(L"%s  Dll=%s  Flags=0x%X\r\n", name, dll, (unsigned)fl);
        }
        RegCloseKey(k);
    }
    rep(L"\r\n[오늘 화면 항목]\r\n");
    for (i = 0; i < (DWORD)g_todayN; i++) rep(L"%s %s\r\n", g_today[i].on ? L"[켬]" : L"[끔]", g_today[i].key);
    proc_load();
    rep(L"\r\n[돌아가는 프로그램 %d개]\r\n", g_procN);
    for (i = 0; i < (DWORD)g_procN; i++) rep(L"%-20s 스레드 %d%s\r\n", g_proc[i].name, g_proc[i].threads, g_proc[i].prot ? L"  (시스템)" : L"");
    rep(L"\r\n[\\Windows 안 롬 패키지(.dsm) 수]\r\n");
    {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(L"\\Windows\\*.dsm", &fd);
        int n = 0;
        if (h != INVALID_HANDLE_VALUE) { do n++; while (FindNextFileW(h, &fd)); FindClose(h); }
        rep(L"%d개\r\n", n);
    }
    CloseHandle(g_rep);
    toast(L"보고서를 저장했습니다 (M480Slim 폴더)");
}

/* ------------------------------------------------------------------ */
/* 그리기 도우미                                                        */
/* ------------------------------------------------------------------ */
static int g_clipTop;
static void hit_add(int x, int y, int w, int h, int id)
{
    if (g_hitN >= HITN) return;
    if (y < g_clipTop) { h -= g_clipTop - y; y = g_clipTop; }
    if (h <= 0 || y >= H) return;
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
static int pressed(int id) { return g_down == id && !g_dragged; }
static void button(int x, int y, int w, int h, int id, const wchar_t *lab, COLORREF bg, COLORREF fg)
{
    int arm = g_armId == id && GetTickCount() - g_armTime < 3000;
    rrect(x, y, w, h, S(8), pressed(id) ? C_PRESS : arm ? C_BAD : bg);
    text(fBold, arm ? C_TEXT : fg, x + S(4), y, w - S(8), h, lab, 1);
    hit_add(x, y, w, h, id);
}
static void toggle(int x, int y, int on)
{
    int w = S(40), h = S(22);
    rrect(x, y, w, h, h / 2, on ? C_OK : C_DIM);
    circle(on ? x + w - h / 2 : x + h / 2, y + h / 2, h / 2 - S(3), C_TEXT);
}
/* 이름 + 설명 + 스위치 한 줄, 쓴 높이를 돌려줌 */
static int row_switch(int y, const wchar_t *name, const wchar_t *desc, const wchar_t *tag, COLORREF tagc, int on, int id)
{
    int x = S(8), w = W - S(16), tx = x + S(10), tw = w - S(10) - S(54), h, dh = 0, nw;
    if (desc) dh = para(fSmall, C_SUB, tx, 0, tw, desc, 0);
    h = S(10) + S(18) + (desc ? dh + S(2) : 0) + S(10);
    if (h < S(42)) h = S(42);
    if (y + h > g_clipTop && y < H) {
        rrect(x, y, w, h, S(8), pressed(id) ? C_PRESS : C_CARD);
        nw = text(fBold, C_TEXT, tx, y + S(10), tw, S(18), name, 0);
        if (tag) text(fSmall, tagc, tx + nw + S(6), y + S(10), tw - nw - S(6), S(18), tag, 0);
        if (desc) para(fSmall, C_SUB, tx, y + S(10) + S(19), tw, desc, 1);
        toggle(x + w - S(50), y + (h - S(22)) / 2, on);
        hit_add(x, y, w, h, id);
    }
    return h + S(6);
}
static int section(int y, const wchar_t *s)
{
    text(fSmall, C_SUB, S(12), y, W - S(24), S(20), s, 0);
    return S(22);
}
static int note(int y, const wchar_t *s)
{
    int h = para(fSmall, C_DIM, S(12), y, W - S(24), s, 1);
    return h + S(8);
}
static void bar(int x, int y, int w, int h, int pct, COLORREF c)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    rrect(x, y, w, h, h / 2, C_SEP);
    if (pct > 0) rrect(x, y, w * pct / 100 < h ? h : w * pct / 100, h, h / 2, c);
}

/* ------------------------------------------------------------------ */
/* 화면별 그리기                                                         */
/* ------------------------------------------------------------------ */
static int draw_status(int y)
{
    int y0 = y, av = mem_avail_mb(), tot = mem_total_mb(), x = S(8), w = W - S(16), fr, dt, used;
    wchar_t s[120], card[MAX_PATH];
    COLORREF mc = av < AUTOMEM_MB ? C_BAD : av < 16 ? C_WARN : C_OK;

    /* 메모리·저장 공간 카드 */
    rrect(x, y, w, S(98), S(8), C_CARD);
    text(fSmall, C_SUB, x + S(10), y + S(5), w - S(20), S(16), L"남은 메모리", 0);
    _snwprintf(s, 120, L"%dMB", av);
    fr = text(fBig, mc, x + S(10), y + S(19), w / 2, S(28), s, 0);
    _snwprintf(s, 120, L"/ 전체 %dMB", tot);
    text(fNorm, C_SUB, x + S(14) + fr, y + S(23), w - fr - S(24), S(24), s, 0);
    used = tot > 0 ? (tot - av) * 100 / tot : 0;
    bar(x + S(10), y + S(50), w - S(20), S(6), used, mc);
    fr = disk_free_mb(L"\\", &dt);
#ifdef PREVIEW_W
    fr = 38; dt = 110;
#endif
    _snwprintf(s, 120, L"내장 %dMB 남음", fr);
    if (find_card(card) || IS_PREVIEW) {
        int cf, ct;
        cf = IS_PREVIEW ? 2810 : disk_free_mb(card, &ct);
        _snwprintf(s + wcslen(s), 120 - wcslen(s), L" · 카드 %d.%dGB", cf / 1024, cf % 1024 * 10 / 1024);
    }
    text(fNorm, C_TEXT, x + S(10), y + S(60), w - S(20), S(18), s, 0);
    _snwprintf(s, 120, L"돌아가는 프로그램 %d개 · 경량화 %d/%d 적용", g_procN, applied_count(), NTW);
    text(fSmall, C_SUB, x + S(10), y + S(78), w - S(20), S(16), s, 0);
    y += S(104);

    if (g_autoClosed > 0) {
        _snwprintf(s, 120, L"메모리 자동 확보로 닫은 앱: %d개", g_autoClosed);
        text(fSmall, C_SUB, S(12), y, W - S(24), S(18), s, 0);
        y += S(20);
    }

    if (g_needReboot) {
        rrect(x, y, w, S(34), S(8), RGB(70, 56, 20));
        text(fSmall, C_WARN, x + S(10), y, w - S(110), S(34), L"다시 켜야 적용되는 설정이 있어요", 0);
        button(x + w - S(92), y + S(4), S(86), S(26), B_REBOOT, L"다시 켜기", RGB(110, 86, 30), C_TEXT);
        y += S(40);
    }

    button(x, y, w, S(34), B_PRESET, L"추천 경량화 한 번에 적용", C_ACCENT, C_TEXT);
    y += S(40);
    button(x, y, (w - S(6)) / 2, S(32), B_RESTORE, L"모두 원래대로", C_CARD, C_TEXT);
    button(x + (w + S(6)) / 2, y, (w - S(6)) / 2, S(32), B_REPORT, L"보고서 저장", C_CARD, C_TEXT);
    y += S(38);
    y += note(y, L"바꾼 설정은 처음 값을 적어 두었다가 [모두 원래대로]로 언제든 되돌립니다. "
                 L"[보고서 저장]은 2단계(커스텀 롬)를 준비할 때 쓰는 기기 정보입니다.");
    return y - y0;
}

static int draw_start(int y)
{
    int y0 = y, i;
    y += section(y, L"켤 때 자동으로 켜지는 앱");
    if (g_startN == 0) y += note(y, L"자동으로 켜지는 앱이 없습니다.");
    for (i = 0; i < g_startN; i++)
        y += row_switch(y, g_start[i].disp, g_start[i].on ? NULL : L"꺼 둠 (M480Slim 폴더에 보관)",
                        g_start[i].warn ? L"홈 화면" : NULL, C_WARN, g_start[i].on, B_START + i);
    y += note(y, L"끈 앱은 지워지지 않고 보관됩니다. 다시 켜면 다음에 켤 때부터 자동으로 켜집니다. "
                 L"M480 홈은 끄지 마세요.");
    return y - y0;
}

static int draw_today(int y)
{
    int y0 = y, i;
    y += section(y, L"오늘 화면 항목");
    if (g_todayN == 0) y += note(y, L"오늘 화면 항목을 찾지 못했습니다.");
    for (i = 0; i < g_todayN; i++)
        y += row_switch(y, g_today[i].disp, NULL, NULL, 0, g_today[i].on, B_TODAY + i);
    y += note(y, L"M480 홈을 쓰면 오늘 화면은 보이지 않으니 모두 꺼도 됩니다. "
                 L"항목을 끄면 뒤에서 도는 플러그인이 멈춰 메모리와 배터리가 늘어납니다.");
    return y - y0;
}

static int draw_tweak(int y)
{
    static const wchar_t *const catn[] = { L"속도", L"메모리", L"배터리·발열" };
    int y0 = y, i, c;
    for (c = 0; c < 3; c++) {
        y += section(y, catn[c]);
        for (i = 0; i < NTW; i++) {
            if (g_tw[i].cat != c) continue;
            y += row_switch(y, g_tw[i].name, g_tw[i].desc, g_tw[i].reboot ? L"다시 켜야 적용" : NULL,
                            C_WARN, tweak_on(i), B_TWEAK + i);
        }
    }
    y += note(y, L"끄면 처음 값으로 돌아갑니다.");
    return y - y0;
}

static int draw_clean(int y)
{
    int y0 = y, i, x = S(8), w = W - S(16);
    wchar_t s[80];
    button(x, y, (w - S(6)) / 2, S(36), B_CLOSEALL, L"켜진 앱 모두 닫기", C_ACCENT, C_TEXT);
    button(x + (w + S(6)) / 2, y, (w - S(6)) / 2, S(36), B_TEMP, L"임시 파일 지우기", C_CARD, C_TEXT);
    y += S(42);
    _snwprintf(s, 80, L"돌아가는 프로그램 %d개", g_procN);
    y += section(y, s);
    for (i = 0; i < g_procN; i++) {
        int h = S(30);
        if (y + h > g_clipTop && y < H) {
            rrect(x, y, w, h, S(6), C_CARD);
            text(fNorm, g_proc[i].prot ? C_SUB : C_TEXT, x + S(10), y, w - S(110), h, g_proc[i].name, 0);
            if (g_proc[i].prot) text(fSmall, C_DIM, x + w - S(90), y, S(80), h, L"시스템", 2);
            else button(x + w - S(74), y + S(3), S(68), h - S(6), B_KILL + i, L"끝내기", C_PRESS, C_TEXT);
        }
        y += h + S(4);
    }
    y += note(y, L"'시스템' 프로그램은 끄면 기기가 멈출 수 있어 막아 두었습니다. "
                 L"모르는 프로그램은 끄지 말고 보고서로 확인하세요. [끝내기]는 두 번 눌러야 합니다.");
    return y - y0;
}

static void draw_header(void)
{
    static const wchar_t *const tabs[NTAB] = { L"상태", L"자동실행", L"오늘화면", L"튜닝", L"정리" };
    wchar_t s[40];
    int i, tw = W / NTAB;
    fill(0, 0, W, CONTENT_TOP, C_BG);
    text(fHead, C_TEXT, S(10), 0, W - S(100), S(30), APP_TITLE, 0);
    _snwprintf(s, 40, L"메모리 %dMB", mem_avail_mb());
    text(fSmall, C_SUB, W - S(110), 0, S(100), S(30), s, 2);
    for (i = 0; i < NTAB; i++) {
        int x = i * tw, on = g_tab == i;
        if (pressed(B_TAB + i)) fill(x, S(30), tw, S(28), C_PRESS);
        text(on ? fBold : fSmall, on ? C_TEXT : C_SUB, x, S(30), tw, S(26), tabs[i], 1);
        if (on) fill(x + S(8), S(30) + S(26), tw - S(16), S(3), C_ACCENT);
        g_clipTop = 0;
        hit_add(x, S(30), tw, S(28), B_TAB + i);
    }
    fill(0, CONTENT_TOP - 1, W, 1, C_SEP);
}

static void paint(HDC hdc)
{
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H), ob = (HBITMAP)SelectObject(mem, bmp);
    HRGN rg;
    int y;
    g_dc = mem;
    g_hitN = 0;
    SetBkMode(mem, TRANSPARENT);
    fill(0, 0, W, H, C_BG);

    /* 내용 (스크롤, 위쪽 잘라 내기) */
    g_clipTop = CONTENT_TOP;
    rg = CreateRectRgn(0, CONTENT_TOP, W, H);
    SelectClipRgn(mem, rg);
    y = CONTENT_TOP + S(6) - g_scroll[g_tab];
    switch (g_tab) {
    case 0: g_contentH = draw_status(y); break;
    case 1: g_contentH = draw_start(y); break;
    case 2: g_contentH = draw_today(y); break;
    case 3: g_contentH = draw_tweak(y); break;
    default: g_contentH = draw_clean(y); break;
    }
    g_contentH += S(12);
    SelectClipRgn(mem, NULL);
    DeleteObject(rg);

    draw_header();

    if (g_toast[0] && GetTickCount() < g_toastUntil) {
        int tw = W - S(24), th, ty;
        th = para(fBold, C_TEXT, 0, 0, tw - S(20), g_toast, 0) + S(16);
        ty = H - th - S(14);
        rrect((W - tw) / 2, ty, tw, th, S(10), RGB(60, 60, 70));
        {
            RECT r;
            SelectObject(mem, fBold);
            SetTextColor(mem, C_TEXT);
            r.left = (W - tw) / 2 + S(10); r.right = r.left + tw - S(20);
            r.top = ty + S(8); r.bottom = ty + th;
            DrawTextW(mem, g_toast, -1, &r, DT_WORDBREAK | DT_CENTER | DT_NOPREFIX);
        }
    }
    BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, ob);
    DeleteObject(bmp);
    DeleteDC(mem);
}

/* ------------------------------------------------------------------ */
/* 동작                                                                */
/* ------------------------------------------------------------------ */
static HWND g_sipHidden;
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

static void clamp_scroll(void)
{
    int view = H - CONTENT_TOP;
    int mx = g_contentH - view;
    if (mx < 0) mx = 0;
    if (g_scroll[g_tab] > mx) g_scroll[g_tab] = mx;
    if (g_scroll[g_tab] < 0) g_scroll[g_tab] = 0;
}

static void refresh_tab(void)
{
    switch (g_tab) {
    case 1: start_load(); break;
    case 2: today_load(); break;
    case 0: case 4: proc_load(); break;
    }
}

static void go_tab(int t)
{
    if (t < 0) t = NTAB - 1;
    if (t >= NTAB) t = 0;
    g_tab = t;
    refresh_tab();
    redraw();
}

/* 창 숨기기: 상주할 일이 없으면 끝냄 */
static void hide_or_quit(void)
{
    sip_button(0);
    if (g_setAutoMem) ShowWindow(g_hwnd, SW_HIDE);
    else PostQuitMessage(0);
}

static void act(int id)
{
    if (id >= B_TAB && id < B_TAB + NTAB) { go_tab(id - B_TAB); return; }
    if (id >= B_START && id < B_START + STARTN) { int i = id - B_START; start_set(i, !g_start[i].on); redraw(); return; }
    if (id >= B_TODAY && id < B_TODAY + TODAYN) { int i = id - B_TODAY; today_set(i, !g_today[i].on); redraw(); return; }
    if (id >= B_TWEAK && id < B_TWEAK + NTW) {
        int i = id - B_TWEAK, on = !tweak_on(i);
        tweak_set(i, on);
        if (g_tw[i].reboot) toast(on ? L"켰습니다 · 다시 켜면 적용됩니다" : L"처음 값으로 돌렸습니다 · 다시 켜면 적용");
        redraw();
        return;
    }
    if (id >= B_KILL && id < B_KILL + PROCN) {
        if (armed(id, L"한 번 더 누르면 끝냅니다")) proc_kill(id - B_KILL);
        redraw();
        return;
    }
    switch (id) {
    case B_PRESET:
        if (armed(id, L"한 번 더 누르면 추천 설정을 모두 적용합니다")) apply_preset();
        break;
    case B_RESTORE:
        if (armed(id, L"한 번 더 누르면 모두 원래대로 돌립니다")) restore_all();
        break;
    case B_REBOOT:
        if (armed(id, L"한 번 더 누르면 기기를 다시 켭니다")) soft_reset();
        break;
    case B_REPORT: write_report(); break;
    case B_CLOSEALL: close_all_apps(); break;
    case B_TEMP: clean_temp(); break;
    }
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
        redraw();
        return 0;
    case WM_TIMER:
        if (wp == T_TOAST) {
            DWORD now = GetTickCount();
            int busy = (g_toast[0] && now < g_toastUntil) || (g_armId && now - g_armTime < 3000);
            if (!busy) { KillTimer(hwnd, T_TOAST); g_toast[0] = 0; g_armId = 0; }
            redraw();
        } else if (wp == T_REFRESH) {
            if (IsWindowVisible(hwnd)) redraw();
        } else if (wp == T_AUTOMEM) {
            automem_tick();
        } else if (wp == T_RADIOBOOT) {
            KillTimer(hwnd, T_RADIOBOOT);
            if (g_setRadioOff) radio_set(0);
            if (!g_setAutoMem && g_bg && !IsWindowVisible(hwnd)) PostQuitMessage(0);
        } else if (wp == T_SIP) {
            KillTimer(hwnd, T_SIP);
            if (GetForegroundWindow() == hwnd) sip_button(1);
        }
        return 0;
    case WM_SHOWME:
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        refresh_tab();
        sip_button(1);
        redraw();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) { sip_button(1); SetTimer(hwnd, T_SIP, 300, NULL); }
        else sip_button(0);
        break;
    case WM_LBUTTONDOWN:
        g_down = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        g_downY = (short)HIWORD(lp);
        g_scroll0 = g_scroll[g_tab];
        g_dragged = 0;
        SetCapture(hwnd);
        redraw();
        return 0;
    case WM_MOUSEMOVE:
        if (GetCapture() == hwnd && g_downY >= CONTENT_TOP) {
            int dy = (short)HIWORD(lp) - g_downY;
            if (dy > S(8) || dy < -S(8)) g_dragged = 1;
            if (g_dragged) { g_scroll[g_tab] = g_scroll0 - dy; clamp_scroll(); redraw(); }
        }
        return 0;
    case WM_LBUTTONUP: {
        int id = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        ReleaseCapture();
        if (!g_dragged && id > 0 && id == g_down) act(id);
        g_down = -1;
        redraw();
        return 0;
    }
    case WM_KEYDOWN:
        switch (wp) {
        case VK_LEFT: go_tab(g_tab - 1); break;
        case VK_RIGHT: go_tab(g_tab + 1); break;
        case VK_UP: g_scroll[g_tab] -= S(40); clamp_scroll(); redraw(); break;
        case VK_DOWN: g_scroll[g_tab] += S(40); clamp_scroll(); redraw(); break;
        case VK_TSOFT1: go_tab(0); break;
        case VK_TSOFT2: case VK_ESCAPE: case VK_BACK: hide_or_quit(); break;
        }
        return 0;
    case WM_CLOSE:
        hide_or_quit();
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
    (void)hPrev;
    g_bg = cmd && wcsstr(cmd, L"/bg") != NULL;

    prev = FindWindowW(APP_CLASS, NULL);
    if (prev) {
        if (!g_bg) PostMessageW(prev, WM_SHOWME, 0, 0);
        return 0;
    }
    g_inst = hInst;

    GetModuleFileNameW(NULL, g_exePath, MAX_PATH);
    wcscpy(g_exeDir, g_exePath);
    slash = wcsrchr(g_exeDir, L'\\');
    if (slash) slash[1] = 0; else wcscpy(g_exeDir, L"\\");
    _snwprintf(g_bakPath, MAX_PATH, L"%sM480Slim_backup.txt", g_exeDir);
    _snwprintf(g_setPath, MAX_PATH, L"%sM480Slim_set.txt", g_exeDir);
    _snwprintf(g_offDir, MAX_PATH, L"%s꺼진자동실행", g_exeDir);

    load_funcs();
    startup_dir(g_startDir);
    set_load();
    bak_load();

    /* 화면 없이 상주: 할 일이 없으면 바로 끝 */
    if (g_bg && !g_setAutoMem && !g_setRadioOff) return 0;

    sdc = GetDC(NULL);
    g_scale = GetDeviceCaps(sdc, LOGPIXELSY) >= 150 ? 2 : 1;
    ReleaseDC(NULL, sdc);
    fBig = make_font(S(24), 1);
    fHead = make_font(S(16), 1);
    fBold = make_font(S(13), 1);
    fNorm = make_font(S(13), 0);
    fSmall = make_font(S(11), 0);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.hbrBackground = NULL;
    wc.lpszClassName = APP_CLASS;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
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
    g_hwnd = CreateWindowW(APP_CLASS, APP_TITLE, WS_CLIPCHILDREN | (g_bg ? 0 : WS_VISIBLE),
                           wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top, NULL, NULL, hInst, NULL);
#endif
    if (!g_hwnd) return 0;

    proc_load();
    start_load();
    today_load();
#ifdef PREVIEW_W
    g_tab = PREVIEW_TAB;
    if (PREVIEW_TAB == 0) { g_needReboot = 1; g_pvTw[0] = g_pvTw[2] = 1; g_setAutoMem = 1; }
    if (PREVIEW_TAB == 3) { g_pvTw[0] = g_pvTw[3] = 1; g_setAutoMem = 1; }
#endif

    SetTimer(g_hwnd, T_REFRESH, 3000, NULL);
    if (g_setAutoMem) SetTimer(g_hwnd, T_AUTOMEM, AUTOMEM_MS, NULL);
    /* 켤 때: 통신 모듈이 준비된 뒤 전파 끄기 */
    if (g_setRadioOff) SetTimer(g_hwnd, T_RADIOBOOT, g_bg ? 20000 : 500, NULL);
    if (!g_bg) {
        ShowWindow(g_hwnd, show ? show : SW_SHOW);
        UpdateWindow(g_hwnd);
    }

    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    radio_close();
    return 0;
}
