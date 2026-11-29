/*
 * M480BTCheck - SCH-M480(WM6.1) 블루투스 마우스·키보드 진단
 * 1.0: M480Mouse(블루투스 마우스 지원 앱)를 만들기 전에 기기 상태를 확인하는 앱
 *
 * 확인하는 것
 *  1. 블루투스 스택 종류 (마이크로소프트 / 위드컴)
 *  2. 내장 입력장치(HID) 드라이버가 롬에 있는지 (파일·레지스트리·드라이버 목록)
 *  3. 일반 앱이 L2CAP(마우스가 쓰는 연결 방식) 소켓을 열 수 있는지
 *  4. 주변 마우스/키보드 찾기 (기기 종류 표시), 페어링, 연결 시험
 *  5. 마우스 시험 화면: 내장 드라이버가 마우스 움직임·키보드 입력을 넘겨주는지
 *  모든 과정은 exe 옆 M480BTCheck_log.txt 에 기록
 */
#include <windows.h>
#include <winsock2.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define APP_CLASS L"M480BTCheckWnd"
#define APP_TITLE L"M480 블루투스 진단"
#define APP_VER   L"1.0"
#define LOG_NAME  L"M480BTCheck_log.txt"

#define WM_APP_REFRESH (WM_APP + 1)

#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif
#ifndef SOCK_SEQPACKET
#define SOCK_SEQPACKET 5
#endif
#ifndef MK_LBUTTON
#define MK_LBUTTON 1
#endif

typedef unsigned long long BTADDR;

/* ------------------------------------------------------------------ */
/* 전역 상태                                                            */
/* ------------------------------------------------------------------ */
static HWND g_hwnd;
static HINSTANCE g_inst;
static wchar_t g_exeDir[MAX_PATH];
static DWORD g_t0;
static int g_scale = 1;
static CRITICAL_SECTION g_cs;
static volatile int g_quit;
static volatile int g_busy;            /* 작업 중 */
static wchar_t g_busyWhat[48];

/* 기기 목록 */
#define MAX_DEV 24
typedef struct { BTADDR a; wchar_t name[64]; unsigned int cod; int paired; } Dev;
static Dev g_dev[MAX_DEV];
static int g_devN, g_devSel = -1;

/* 검사 결과 (-1 = 아직 모름) */
typedef struct {
    int stack;          /* 0 모름 1 MS 2 위드컴 3 둘 다 */
    int btOn;           /* 0 꺼짐 1 켜짐 */
    BTADDR me;
    int hidFile;        /* bthhid 류 파일 */
    int hidReg;         /* HID 레지스트리 */
    int hidDrv;         /* 드라이버 목록에 HID */
    int l2capSock;      /* L2CAP 소켓 만들기 */
    int l2capConn;      /* L2CAP 연결 (마우스) */
    int rfcommSock;
    int acl;            /* 마우스와 기본 연결 */
    int pair;           /* 페어링 */
    int widcommSdk;     /* 위드컴 SDK DLL */
    int checked;
} Res;
static Res g_res;

/* 마우스 시험 */
static volatile int g_hover, g_curMove, g_rbtn, g_mbtn, g_wheel, g_keys;
static int g_lastVk, g_touchDown;
static DWORD g_upTick;
static POINT g_dot = { -1, -1 }, g_lastCur;
static int g_curValid;

/* btdrt / bthutil / ws2 */
typedef int (*PFN_ReadLocalAddr)(BTADDR *);
typedef int (*PFN_CreateACL)(BTADDR *, unsigned short *);
typedef int (*PFN_CloseConn)(unsigned short);
typedef int (*PFN_GetMode)(DWORD *);
typedef int (*PFN_SetMode)(DWORD);
typedef int (*PFN_SetPIN)(BTADDR *, int, unsigned char *);
typedef int (*PFN_PairReq)(BTADDR *, int, unsigned char *);
typedef int (*PFN_ReadCOD)(unsigned int *);
static PFN_ReadLocalAddr pReadLocalAddr;
static PFN_CreateACL pCreateACL;
static PFN_CloseConn pCloseConn;
static PFN_GetMode pGetMode;
static PFN_SetMode pSetMode;
static PFN_SetPIN pSetPIN;
static PFN_PairReq pPairReq;
static PFN_ReadCOD pReadCOD;

typedef struct {
    DWORD dwSize; LPWSTR lpszServiceInstanceName; LPGUID lpServiceClassId; void *lpVersion;
    LPWSTR lpszComment; DWORD dwNameSpace; LPGUID lpNSProviderId; LPWSTR lpszContext;
    DWORD dwNumberOfProtocols; void *lpafpProtocols; LPWSTR lpszQueryString;
    DWORD dwNumberOfCsAddrs; void *lpcsaBuffer; DWORD dwOutputFlags; void *lpBlob;
} MYQS;
typedef struct { ULONG cbSize; BYTE *pBlobData; } MYBLOB;
typedef struct { struct sockaddr *lpSockaddr; INT iSockaddrLength; } MYSOCKADDR;
typedef struct { MYSOCKADDR LocalAddr, RemoteAddr; INT iSocketType, iProtocol; } MYCSADDR;
typedef INT (WINAPI *PFN_LBegin)(MYQS *, DWORD, HANDLE *);
typedef INT (WINAPI *PFN_LNext)(HANDLE, DWORD, DWORD *, MYQS *);
typedef INT (WINAPI *PFN_LEnd)(HANDLE);
static PFN_LBegin pLBegin;
static PFN_LNext pLNext;
static PFN_LEnd pLEnd;

/* 화면 */
enum { SCR_MAIN, SCR_TEST, SCR_LOG };
static int g_scr = SCR_MAIN;
static int g_logScroll;
static HFONT fBig, fNorm, fBold, fSmall, fTiny;

/* ------------------------------------------------------------------ */
/* 기록                                                                 */
/* ------------------------------------------------------------------ */
#define LOG_MAX 900
static wchar_t *g_log[LOG_MAX];
static int g_logN;
static HANDLE g_logFile = INVALID_HANDLE_VALUE;

static void redraw(void) { if (g_hwnd) PostMessageW(g_hwnd, WM_APP_REFRESH, 0, 0); }

static void logw(const wchar_t *fmt, ...)
{
    wchar_t buf[400], line[440];
    char u8[1400];
    va_list ap;
    DWORD t = GetTickCount() - g_t0, wr;
    int n;
    va_start(ap, fmt);
    _vsnwprintf(buf, 399, fmt, ap);
    va_end(ap);
    buf[399] = 0;
    _snwprintf(line, 439, L"%3lu.%lu %s", t / 1000, (t % 1000) / 100, buf);
    line[439] = 0;
    EnterCriticalSection(&g_cs);
    if (g_logN == LOG_MAX) {
        free(g_log[0]);
        memmove(g_log, g_log + 1, sizeof(g_log[0]) * (LOG_MAX - 1));
        g_logN--;
    }
    {
        size_t L = (wcslen(line) + 1) * sizeof(wchar_t);
        wchar_t *d = (wchar_t *)malloc(L);
        if (d) { memcpy(d, line, L); g_log[g_logN++] = d; }
    }
    if (g_logFile != INVALID_HANDLE_VALUE) {
        n = WideCharToMultiByte(CP_UTF8, 0, line, -1, u8, sizeof(u8) - 3, NULL, NULL);
        if (n > 0) {
            n--;
            u8[n++] = '\r'; u8[n++] = '\n';
            WriteFile(g_logFile, u8, n, &wr, NULL);
            FlushFileBuffers(g_logFile);
        }
    }
    LeaveCriticalSection(&g_cs);
    redraw();
}

static void log_open(void)
{
    wchar_t p[MAX_PATH];
    DWORD wr;
    static const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    wcscpy(p, g_exeDir); wcscat(p, LOG_NAME);
    g_logFile = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_logFile != INVALID_HANDLE_VALUE) WriteFile(g_logFile, bom, 3, &wr, NULL);
}

static void addr_str(BTADDR a, wchar_t *out)
{
    _snwprintf(out, 18, L"%02X:%02X:%02X:%02X:%02X:%02X",
               (int)((a >> 40) & 0xFF), (int)((a >> 32) & 0xFF), (int)((a >> 24) & 0xFF),
               (int)((a >> 16) & 0xFF), (int)((a >> 8) & 0xFF), (int)(a & 0xFF));
    out[17] = 0;
}

static void lower_copy(const wchar_t *s, wchar_t *d, int max)
{
    int i;
    for (i = 0; s[i] && i < max - 1; i++) d[i] = (s[i] >= L'A' && s[i] <= L'Z') ? s[i] + 32 : s[i];
    d[i] = 0;
}

static int icontains(const wchar_t *s, const wchar_t *sub)
{
    wchar_t a[260], b[64];
    lower_copy(s, a, 260);
    lower_copy(sub, b, 64);
    return wcsstr(a, b) != NULL;
}

/* 기기 종류(Class of Device) 풀이 */
static const wchar_t *cod_kind(unsigned int cod)
{
    unsigned major = (cod >> 8) & 0x1F, minor = (cod >> 2) & 0x3F;
    if (cod == 0) return L"종류 모름";
    switch (major) {
    case 1: return L"컴퓨터";
    case 2: return L"휴대폰";
    case 3: return L"네트워크";
    case 4: return L"오디오";
    case 5:
        switch ((minor >> 4) & 3) {
        case 1: return L"키보드";
        case 2: return L"마우스";
        case 3: return L"키보드+마우스";
        default: return L"입력장치";
        }
    case 6: return L"영상기기";
    default: return L"기타";
    }
}

static int cod_is_mouse(unsigned int cod) { return ((cod >> 8) & 0x1F) == 5 && (((cod >> 2) & 0x3F) & 0x20); }
static int cod_is_input(unsigned int cod) { return ((cod >> 8) & 0x1F) == 5; }

/* ------------------------------------------------------------------ */
/* 블루투스 함수 불러오기                                                */
/* ------------------------------------------------------------------ */
static void bt_load(void)
{
    HMODULE h;
    h = LoadLibraryW(L"btdrt.dll");
    if (h) {
        pReadLocalAddr = (PFN_ReadLocalAddr)GetProcAddressW(h, L"BthReadLocalAddr");
        pCreateACL = (PFN_CreateACL)GetProcAddressW(h, L"BthCreateACLConnection");
        pCloseConn = (PFN_CloseConn)GetProcAddressW(h, L"BthCloseConnection");
        pSetPIN = (PFN_SetPIN)GetProcAddressW(h, L"BthSetPIN");
        pPairReq = (PFN_PairReq)GetProcAddressW(h, L"BthPairRequest");
        pReadCOD = (PFN_ReadCOD)GetProcAddressW(h, L"BthReadCOD");
    }
    logw(L"btdrt.dll %s: 주소 %d, 기본연결 %d, 끊기 %d, PIN %d, 페어링 %d",
         h ? L"있음" : L"없음", pReadLocalAddr != NULL, pCreateACL != NULL, pCloseConn != NULL,
         pSetPIN != NULL, pPairReq != NULL);
    h = LoadLibraryW(L"bthutil.dll");
    if (h) {
        pGetMode = (PFN_GetMode)GetProcAddressW(h, L"BthGetMode");
        pSetMode = (PFN_SetMode)GetProcAddressW(h, L"BthSetMode");
    }
    logw(L"bthutil.dll %s: 모드읽기 %d, 모드바꾸기 %d", h ? L"있음" : L"없음", pGetMode != NULL, pSetMode != NULL);
    h = LoadLibraryW(L"ws2.dll");
    if (h) {
        pLBegin = (PFN_LBegin)GetProcAddressW(h, L"WSALookupServiceBeginW");
        if (!pLBegin) pLBegin = (PFN_LBegin)GetProcAddressW(h, L"WSALookupServiceBegin");
        pLNext = (PFN_LNext)GetProcAddressW(h, L"WSALookupServiceNextW");
        if (!pLNext) pLNext = (PFN_LNext)GetProcAddressW(h, L"WSALookupServiceNext");
        pLEnd = (PFN_LEnd)GetProcAddressW(h, L"WSALookupServiceEnd");
    }
    logw(L"ws2.dll: 기기찾기 함수 %d/%d/%d", pLBegin != NULL, pLNext != NULL, pLEnd != NULL);
}

static int reg_exists(const wchar_t *path)
{
    HKEY k;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, 0, &k) == ERROR_SUCCESS) { RegCloseKey(k); return 1; }
    return 0;
}

/* ------------------------------------------------------------------ */
/* 레지스트리 기록                                                      */
/* ------------------------------------------------------------------ */
static int g_dumpBudget;

static void dump_values(HKEY k, const wchar_t *ind)
{
    DWORD i, nl, dl, type;
    wchar_t name[128];
    BYTE data[600];
    for (i = 0; g_dumpBudget > 0; i++) {
        nl = 128; dl = sizeof(data) - 4;
        if (RegEnumValueW(k, i, name, &nl, NULL, &type, data, &dl) != ERROR_SUCCESS) break;
        name[127] = 0;
        g_dumpBudget--;
        if (icontains(name, L"key") || icontains(name, L"pin") || icontains(name, L"psk")) {
            logw(L"%s  %s = (비공개, %lu바이트)", ind, name[0] ? name : L"(기본)", dl);
            continue;
        }
        if (type == REG_DWORD && dl >= 4) {
            DWORD v; memcpy(&v, data, 4);
            logw(L"%s  %s = 0x%lX (%lu)", ind, name[0] ? name : L"(기본)", v, v);
        } else if (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ) {
            wchar_t *s = (wchar_t *)data;
            data[sizeof(data) - 2] = 0; data[sizeof(data) - 1] = 0;
            if (dl / 2 < 290) s[dl / 2] = 0;
            if (wcslen(s) > 90) s[90] = 0;
            logw(L"%s  %s = \"%s\"", ind, name[0] ? name : L"(기본)", s);
        } else {
            logw(L"%s  %s = (자료 %lu바이트, 종류 %lu)", ind, name[0] ? name : L"(기본)", dl, type);
        }
    }
}

static void dump_key(const wchar_t *path, int depth, int maxDepth)
{
    HKEY k;
    DWORD i, len;
    wchar_t sub[128], child[300], ind[16];
    int j;
    if (g_dumpBudget <= 0) return;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, 0, &k) != ERROR_SUCCESS) {
        if (depth == 0) logw(L"[없음] HKLM\\%s", path);
        return;
    }
    for (j = 0; j < depth && j < 7; j++) { ind[j * 2] = L' '; ind[j * 2 + 1] = L' '; }
    ind[j * 2] = 0;
    logw(L"%s[%s]", ind, depth == 0 ? path : wcsrchr(path, L'\\') + 1);
    g_dumpBudget--;
    dump_values(k, ind);
    if (depth < maxDepth) {
        for (i = 0; g_dumpBudget > 0; i++) {
            len = 128;
            if (RegEnumKeyExW(k, i, sub, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            sub[127] = 0;
            _snwprintf(child, 299, L"%s\\%s", path, sub);
            child[299] = 0;
            dump_key(child, depth + 1, maxDepth);
        }
    } else {
        DWORD nsub = 0;
        if (RegQueryInfoKeyW(k, NULL, NULL, NULL, &nsub, NULL, NULL, NULL, NULL, NULL, NULL, NULL) == ERROR_SUCCESS && nsub)
            logw(L"%s  (하위 키 %lu개 생략)", ind, nsub);
    }
    RegCloseKey(k);
}

/* 드라이버 목록에서 블루투스/HID 관련만 */
static void scan_drivers(void)
{
    HKEY k, sk;
    DWORD i, len, type, sz;
    wchar_t sub[128], v[200], v2[200];
    logw(L"--- 드라이버 목록 (BuiltIn) ---");
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Drivers\\BuiltIn", 0, 0, &k) == ERROR_SUCCESS) {
        for (i = 0; ; i++) {
            len = 128;
            if (RegEnumKeyExW(k, i, sub, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            v[0] = 0;
            if (RegOpenKeyExW(k, sub, 0, 0, &sk) == ERROR_SUCCESS) {
                sz = sizeof(v);
                if (RegQueryValueExW(sk, L"Dll", NULL, &type, (LPBYTE)v, &sz) != ERROR_SUCCESS) v[0] = 0;
                v[199] = 0;
                RegCloseKey(sk);
            }
            if (icontains(sub, L"bt") || icontains(sub, L"blue") || icontains(sub, L"hid") ||
                icontains(v, L"bt") || icontains(v, L"hid") || icontains(sub, L"mouse") || icontains(sub, L"keyb")) {
                logw(L"  %s : %s", sub, v[0] ? v : L"-");
                if (icontains(sub, L"hid") || icontains(v, L"hid")) g_res.hidDrv = 1;
            }
        }
        RegCloseKey(k);
    }
    logw(L"--- 실행 중 드라이버 (Active) ---");
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Drivers\\Active", 0, 0, &k) == ERROR_SUCCESS) {
        for (i = 0; ; i++) {
            len = 128;
            if (RegEnumKeyExW(k, i, sub, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            v[0] = 0; v2[0] = 0;
            if (RegOpenKeyExW(k, sub, 0, 0, &sk) == ERROR_SUCCESS) {
                sz = sizeof(v);
                if (RegQueryValueExW(sk, L"Key", NULL, &type, (LPBYTE)v, &sz) != ERROR_SUCCESS) v[0] = 0;
                sz = sizeof(v2);
                if (RegQueryValueExW(sk, L"Name", NULL, &type, (LPBYTE)v2, &sz) != ERROR_SUCCESS) v2[0] = 0;
                v[199] = 0; v2[199] = 0;
                RegCloseKey(sk);
            }
            if (icontains(v, L"bt") || icontains(v, L"blue") || icontains(v, L"hid") ||
                icontains(v, L"mouse") || icontains(v, L"keyb")) {
                logw(L"  %s %s", v2[0] ? v2 : L"-", v);
                if (icontains(v, L"hid")) g_res.hidDrv = 1;
            }
        }
        RegCloseKey(k);
    }
}

/* \Windows 의 블루투스·HID 관련 파일 */
static void scan_files(void)
{
    static const wchar_t *pat[] = { L"\\Windows\\*bt*.dll", L"\\Windows\\*bth*.exe", L"\\Windows\\*hid*.dll",
                                    L"\\Windows\\*blue*.*", L"\\Windows\\*widcomm*.*", L"\\Windows\\btsdk*.*", NULL };
    static const wchar_t *want[] = { L"btdrt.dll", L"bthutil.dll", L"bthhid.dll", L"bthid.dll", L"bthhidkb.dll",
                                     L"bthlink.dll", L"btsdkce50.dll", L"btsdkce30.dll", L"btcoreif.dll",
                                     L"btstackserver.exe", L"btsdkce.dll", NULL };
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int i;
    wchar_t seen[40][64];
    int ns = 0;
    logw(L"--- \\Windows 블루투스·HID 파일 ---");
    for (i = 0; pat[i]; i++) {
        h = FindFirstFileW(pat[i], &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            int j, dup = 0;
            for (j = 0; j < ns; j++) { wchar_t x1[64], x2[64]; lower_copy(seen[j], x1, 64); lower_copy(fd.cFileName, x2, 64); if (!wcscmp(x1, x2)) dup = 1; }
            if (dup) continue;
            if (ns < 40) { wcsncpy(seen[ns], fd.cFileName, 63); seen[ns][63] = 0; ns++; }
            logw(L"  %s (%lu바이트%s)", fd.cFileName, fd.nFileSizeLow,
                 (fd.dwFileAttributes & 0x40 /*INROM*/) ? L", 롬" : L"");
            if (icontains(fd.cFileName, L"hid")) g_res.hidFile = 1;
            if (icontains(fd.cFileName, L"btsdkce") || icontains(fd.cFileName, L"btcoreif")) g_res.widcommSdk = 1;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    for (i = 0; want[i]; i++) {
        wchar_t p[MAX_PATH];
        _snwprintf(p, MAX_PATH - 1, L"\\Windows\\%s", want[i]);
        p[MAX_PATH - 1] = 0;
        if (GetFileAttributesW(p) != 0xFFFFFFFF) {
            if (icontains(want[i], L"hid")) g_res.hidFile = 1;
            if (icontains(want[i], L"btsdkce") || icontains(want[i], L"btcoreif")) g_res.widcommSdk = 1;
            logw(L"  확인: %s 있음", want[i]);
        }
    }
    if (!ns) logw(L"  (찾은 파일 없음)");
}

/* L2CAP 소켓을 일반 앱이 만들 수 있는지 */
static SOCKET try_sock(int type, int proto, int *err)
{
    SOCKET s;
    SetLastError(0);
    s = socket(32 /*AF_BT*/, type, proto);
    *err = (s == INVALID_SOCKET) ? WSAGetLastError() : 0;
    return s;
}

static void sock_check(void)
{
    SOCKET s;
    int err;
    s = try_sock(SOCK_STREAM, 3 /*BTHPROTO_RFCOMM*/, &err);
    g_res.rfcommSock = (s != INVALID_SOCKET);
    logw(L"RFCOMM 소켓 (비교용): %s (오류 %d)", g_res.rfcommSock ? L"[성공]" : L"[실패]", err);
    if (s != INVALID_SOCKET) closesocket(s);

    g_res.l2capSock = 0;
    s = try_sock(SOCK_SEQPACKET, 0x0100 /*BTHPROTO_L2CAP*/, &err);
    logw(L"L2CAP 소켓 (순서 패킷): %s (오류 %d)", s != INVALID_SOCKET ? L"[성공]" : L"[실패]", err);
    if (s != INVALID_SOCKET) { g_res.l2capSock = 1; closesocket(s); }
    s = try_sock(SOCK_STREAM, 0x0100, &err);
    logw(L"L2CAP 소켓 (스트림): %s (오류 %d)", s != INVALID_SOCKET ? L"[성공]" : L"[실패]", err);
    if (s != INVALID_SOCKET) { g_res.l2capSock = 1; closesocket(s); }
    s = try_sock(SOCK_RAW, 0x0100, &err);
    logw(L"L2CAP 소켓 (원시): %s (오류 %d)", s != INVALID_SOCKET ? L"[성공]" : L"[실패]", err);
    if (s != INVALID_SOCKET) { g_res.l2capSock = 1; closesocket(s); }
}

/* 페어링된 기기 */
static void load_paired(void)
{
    HKEY k, sk;
    DWORD i, len, type, sz;
    wchar_t kn[64], nm[64], as[20];
    EnterCriticalSection(&g_cs);
    g_devN = 0;
    g_devSel = -1;
    LeaveCriticalSection(&g_cs);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Bluetooth\\Device", 0, 0, &k) != ERROR_SUCCESS) {
        logw(L"페어링 목록 레지스트리 없음");
        return;
    }
    for (i = 0; g_devN < MAX_DEV; i++) {
        BTADDR a = 0;
        unsigned int cod = 0;
        int j, ok = 0;
        len = 64;
        if (RegEnumKeyExW(k, i, kn, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        for (j = 0; kn[j]; j++) {
            wchar_t c = kn[j];
            int v = -1;
            if (c >= L'0' && c <= L'9') v = c - L'0';
            else if (c >= L'a' && c <= L'f') v = c - L'a' + 10;
            else if (c >= L'A' && c <= L'F') v = c - L'A' + 10;
            if (v < 0) continue;
            a = (a << 4) | (BTADDR)v; ok++;
        }
        if (ok < 12) continue;
        nm[0] = 0;
        if (RegOpenKeyExW(k, kn, 0, 0, &sk) == ERROR_SUCCESS) {
            DWORD dv = 0;
            sz = sizeof(nm);
            if (RegQueryValueExW(sk, L"name", NULL, &type, (LPBYTE)nm, &sz) != ERROR_SUCCESS || type != REG_SZ) nm[0] = 0;
            nm[63] = 0;
            sz = sizeof(dv);
            if (RegQueryValueExW(sk, L"cod", NULL, &type, (LPBYTE)&dv, &sz) == ERROR_SUCCESS && type == REG_DWORD) cod = dv;
            else {
                sz = sizeof(dv);
                if (RegQueryValueExW(sk, L"class", NULL, &type, (LPBYTE)&dv, &sz) == ERROR_SUCCESS && type == REG_DWORD) cod = dv;
            }
            RegCloseKey(sk);
        }
        addr_str(a, as);
        EnterCriticalSection(&g_cs);
        g_dev[g_devN].a = a & 0xFFFFFFFFFFFFULL;
        if (nm[0]) wcscpy(g_dev[g_devN].name, nm); else wcscpy(g_dev[g_devN].name, as);
        g_dev[g_devN].cod = cod;
        g_dev[g_devN].paired = 1;
        if (g_devSel < 0 || (cod_is_mouse(cod) && !cod_is_mouse(g_dev[g_devSel].cod))) g_devSel = g_devN;
        g_devN++;
        LeaveCriticalSection(&g_cs);
        logw(L"페어링된 기기: %s (%s, %s %06X)", nm[0] ? nm : as, as, cod_kind(cod), cod);
    }
    RegCloseKey(k);
    if (!g_devN) logw(L"페어링된 기기 없음");
}

/* ------------------------------------------------------------------ */
/* 전체 검사                                                            */
/* ------------------------------------------------------------------ */
static DWORD WINAPI check_thread(LPVOID p)
{
    OSVERSIONINFOW ov;
    DWORD mode = 99;
    int ms, wc, bc;
    (void)p;
    wcscpy(g_busyWhat, L"검사 중...");
    memset(&ov, 0, sizeof(ov)); ov.dwOSVersionInfoSize = sizeof(ov);
    GetVersionExW(&ov);
    logw(L"===== M480BTCheck %s / OS %lu.%lu.%lu =====", APP_VER, ov.dwMajorVersion, ov.dwMinorVersion, ov.dwBuildNumber);
    g_res.hidFile = g_res.hidReg = g_res.hidDrv = g_res.widcommSdk = 0;

    ms = reg_exists(L"Software\\Microsoft\\Bluetooth");
    wc = reg_exists(L"Software\\Widcomm");
    bc = reg_exists(L"Software\\Broadcom");
    g_res.stack = (ms ? 1 : 0) | ((wc || bc) ? 2 : 0);
    logw(L"블루투스 스택 레지스트리: 마이크로소프트=%d 위드컴=%d 브로드컴=%d", ms, wc, bc);

    if (pGetMode && pGetMode(&mode) == 0) {
        logw(L"블루투스 모드: %lu (0=꺼짐 1=켜짐 2=검색허용)", mode);
        if (mode == 0 && pSetMode) {
            logw(L"블루투스 켜기 → %d", pSetMode(1));
            Sleep(2000);
            if (pGetMode(&mode) == 0) logw(L"지금 모드: %lu", mode);
        }
        g_res.btOn = (mode != 0);
    } else { logw(L"블루투스 모드 확인 불가"); g_res.btOn = -1; }
    g_res.me = 0;
    if (pReadLocalAddr && pReadLocalAddr(&g_res.me) == 0) {
        wchar_t as[20]; addr_str(g_res.me, as);
        logw(L"M480 블루투스 주소: %s", as);
        if (g_res.btOn < 0) g_res.btOn = 1;
    } else logw(L"M480 주소 읽기 실패");
    if (pReadCOD) {
        unsigned int c = 0;
        if (pReadCOD(&c) == 0) logw(L"M480 기기 종류: %06X (%s)", c, cod_kind(c));
    }

    scan_files();
    g_res.hidReg = reg_exists(L"Software\\Microsoft\\Bluetooth\\Hid") || reg_exists(L"Software\\Microsoft\\Bluetooth\\HidDevice");
    logw(L"HID 레지스트리 (Bluetooth\\Hid): %s", g_res.hidReg ? L"있음" : L"없음");
    scan_drivers();

    logw(L"--- 소켓 시험 ---");
    sock_check();

    logw(L"--- 레지스트리: Software\\Microsoft\\Bluetooth ---");
    g_dumpBudget = 260;
    dump_key(L"Software\\Microsoft\\Bluetooth", 0, 3);
    if (wc) { logw(L"--- 레지스트리: Software\\Widcomm ---"); g_dumpBudget = 120; dump_key(L"Software\\Widcomm", 0, 2); }
    if (bc) { logw(L"--- 레지스트리: Software\\Broadcom ---"); g_dumpBudget = 80; dump_key(L"Software\\Broadcom", 0, 2); }
    logw(L"--- 보안 정책 (확장 드라이버 설치 가능성) ---");
    g_dumpBudget = 60;
    dump_key(L"Security\\Policies\\Policies", 0, 0);

    logw(L"--- 페어링된 기기 ---");
    load_paired();

    g_res.checked = 1;
    logw(L"===== 기본 검사 끝 =====");
    logw(L"다음: 마우스를 페어링 모드로 두고 [기기 찾기] → [페어링] → [연결 시험], 그리고 [마우스 시험] 탭에서 움직여 보기");
    g_busy = 0;
    redraw();
    return 0;
}

/* 주변 기기 찾기 (기기 종류 포함) */
static DWORD WINAPI inquiry_thread(LPVOID p)
{
    MYQS qs;
    HANDLE h;
    union { MYQS q; unsigned char b[4096]; } res;
    DWORD len;
    int found = 0;
    (void)p;
    wcscpy(g_busyWhat, L"기기 찾는 중...");
    logw(L"주변 기기 찾는 중... (10~15초, 마우스는 페어링 모드로)");
    if (!pLBegin || !pLNext || !pLEnd) { logw(L"[실패] 기기찾기 함수 없음"); g_busy = 0; redraw(); return 0; }
    memset(&qs, 0, sizeof(qs));
    qs.dwSize = sizeof(qs);
    qs.dwNameSpace = 16; /* NS_BTH */
    if (pLBegin(&qs, 0x0002 /*LUP_CONTAINERS*/ | 0x1000 /*LUP_FLUSHCACHE*/, &h) != 0) {
        if (pLBegin(&qs, 0x0002, &h) != 0) {
            logw(L"[실패] 찾기 시작 실패 (오류 %d)", WSAGetLastError());
            g_busy = 0; redraw(); return 0;
        }
    }
    for (;;) {
        len = sizeof(res);
        memset(&res, 0, sizeof(res));
        res.q.dwSize = sizeof(MYQS);
        if (pLNext(h, 0x0010 | 0x0100 | 0x0200 /*NAME|ADDR|BLOB*/, &len, &res.q) != 0) break;
        if (res.q.lpcsaBuffer) {
            MYCSADDR *ca = (MYCSADDR *)res.q.lpcsaBuffer;
            unsigned char *sa = (unsigned char *)ca->RemoteAddr.lpSockaddr;
            int sl = ca->RemoteAddr.iSockaddrLength;
            BTADDR a = 0;
            unsigned int cod = 0;
            int i, dup = -1;
            wchar_t as[20];
            if (sa) memcpy(&a, sa + (sl >= 40 ? 8 : 2), 8);
            a &= 0xFFFFFFFFFFFFULL;
            if (res.q.lpBlob) {
                MYBLOB *b = (MYBLOB *)res.q.lpBlob;
                if (b->cbSize >= 12 && b->pBlobData) memcpy(&cod, b->pBlobData + 8, 4);
            }
            addr_str(a, as);
            logw(L"발견: %s (%s, %s %06X)", res.q.lpszServiceInstanceName ? res.q.lpszServiceInstanceName : L"?",
                 as, cod_kind(cod), cod);
            found++;
            EnterCriticalSection(&g_cs);
            for (i = 0; i < g_devN; i++) if (g_dev[i].a == a) dup = i;
            if (dup < 0 && g_devN < MAX_DEV) { dup = g_devN++; g_dev[dup].a = a; g_dev[dup].paired = 0; g_dev[dup].name[0] = 0; }
            if (dup >= 0) {
                if (cod) g_dev[dup].cod = cod;
                if (res.q.lpszServiceInstanceName && res.q.lpszServiceInstanceName[0]) {
                    wcsncpy(g_dev[dup].name, res.q.lpszServiceInstanceName, 63);
                    g_dev[dup].name[63] = 0;
                } else if (!g_dev[dup].name[0]) wcscpy(g_dev[dup].name, as);
                if (g_devSel < 0 || (cod_is_mouse(g_dev[dup].cod) && !cod_is_mouse(g_dev[g_devSel].cod))) g_devSel = dup;
            }
            LeaveCriticalSection(&g_cs);
        }
    }
    pLEnd(h);
    logw(L"찾기 끝: %d대", found);
    g_busy = 0;
    redraw();
    return 0;
}

static int sel_dev(BTADDR *a, wchar_t *name)
{
    int ok = 0;
    EnterCriticalSection(&g_cs);
    if (g_devSel >= 0 && g_devSel < g_devN) {
        *a = g_dev[g_devSel].a;
        if (name) wcscpy(name, g_dev[g_devSel].name);
        ok = 1;
    }
    LeaveCriticalSection(&g_cs);
    return ok;
}

static DWORD WINAPI pair_thread(LPVOID p)
{
    BTADDR a;
    wchar_t nm[64];
    unsigned char pin[4] = { '0', '0', '0', '0' };
    int r;
    (void)p;
    wcscpy(g_busyWhat, L"페어링 중...");
    if (!sel_dev(&a, nm)) { g_busy = 0; redraw(); return 0; }
    logw(L"%s 페어링 요청 (PIN 0000)", nm);
    if (pSetPIN) logw(L"PIN 미리 설정 → %d", pSetPIN(&a, 4, pin));
    if (!pPairReq) { logw(L"[실패] 페어링 함수 없음 - 블루투스 설정에서 페어링해 보세요"); g_res.pair = 0; }
    else {
        SetLastError(0);
        r = pPairReq(&a, 4, pin);
        if (r == 0) {
            int i;
            logw(L"[성공] 페어링 완료");
            g_res.pair = 1;
            EnterCriticalSection(&g_cs);
            for (i = 0; i < g_devN; i++) if (g_dev[i].a == a) g_dev[i].paired = 1;
            LeaveCriticalSection(&g_cs);
        } else {
            logw(L"[실패] 페어링 실패 (결과 %d, 오류 %lu) - 마우스가 페어링 모드인지 확인", r, GetLastError());
            g_res.pair = 0;
        }
    }
    g_busy = 0;
    redraw();
    return 0;
}

/* 마우스와 연결 시험: 기본 연결(ACL) + L2CAP 직접 연결(PSM 0x11 제어 / 0x13 입력) */
static int l2cap_connect(BTADDR a, unsigned long psm, int type, int layout)
{
    unsigned char sa[40];
    SOCKET s;
    int err, sl, r;
    s = try_sock(type, 0x0100, &err);
    if (s == INVALID_SOCKET) return -1;
    memset(sa, 0, sizeof(sa));
    sa[0] = 32;
    if (layout == 0) { memcpy(sa + 8, &a, 8); memcpy(sa + 32, &psm, 4); sl = 40; }
    else { memcpy(sa + 2, &a, 8); memcpy(sa + 26, &psm, 4); sl = 30; }
    r = connect(s, (struct sockaddr *)sa, sl);
    err = r ? WSAGetLastError() : 0;
    logw(L"  L2CAP 연결 PSM 0x%02lX (종류 %d, 주소형식 %d): %s (오류 %d)", psm, type, layout,
         r == 0 ? L"[성공]" : L"[실패]", err);
    if (r == 0) {
        /* 입력 채널이면 잠깐 데이터가 오는지 */
        if (psm == 0x13) {
            fd_set fs; struct timeval tv; char buf[64]; int n, got = 0;
            DWORD t0 = GetTickCount();
            logw(L"  3초 동안 마우스를 움직여 보세요...");
            while (GetTickCount() - t0 < 3000) {
                FD_ZERO(&fs); FD_SET(s, &fs);
                tv.tv_sec = 0; tv.tv_usec = 300000;
                if (select(0, &fs, NULL, NULL, &tv) > 0) {
                    n = recv(s, buf, sizeof(buf), 0);
                    if (n <= 0) break;
                    if (got < 5) logw(L"  받은 자료 %d바이트: %02X %02X %02X %02X %02X", n,
                                      (unsigned char)buf[0], n > 1 ? (unsigned char)buf[1] : 0, n > 2 ? (unsigned char)buf[2] : 0,
                                      n > 3 ? (unsigned char)buf[3] : 0, n > 4 ? (unsigned char)buf[4] : 0);
                    got++;
                }
            }
            logw(L"  마우스 자료 묶음 %d개 받음", got);
        }
    }
    closesocket(s);
    return r == 0 ? 1 : 0;
}

static DWORD WINAPI conn_thread(LPVOID p)
{
    BTADDR a;
    wchar_t nm[64];
    (void)p;
    wcscpy(g_busyWhat, L"연결 시험 중...");
    if (!sel_dev(&a, nm)) { g_busy = 0; redraw(); return 0; }
    logw(L"=== %s 연결 시험 ===", nm);
    if (pCreateACL) {
        unsigned short hd = 0;
        int r;
        SetLastError(0);
        r = pCreateACL(&a, &hd);
        logw(L"기본 연결(ACL): %s (결과 %d, 오류 %lu)", r == 0 ? L"[성공]" : L"[실패]", r, GetLastError());
        g_res.acl = (r == 0);
        if (r == 0) { Sleep(800); if (pCloseConn) pCloseConn(hd); }
    } else { logw(L"기본 연결 함수 없음"); g_res.acl = -1; }
    g_res.l2capConn = 0;
    if (g_res.l2capSock) {
        int t, l;
        static const int types[3] = { SOCK_SEQPACKET, SOCK_STREAM, SOCK_RAW };
        for (t = 0; t < 3 && g_res.l2capConn <= 0; t++)
            for (l = 0; l < 2 && g_res.l2capConn <= 0; l++) {
                int r = l2cap_connect(a, 0x11, types[t], l);
                if (r == 1) { g_res.l2capConn = 1; l2cap_connect(a, 0x13, types[t], l); }
            }
    } else logw(L"L2CAP 소켓을 만들 수 없어 직접 연결 시험은 건너뜀");
    logw(L"=== 연결 시험 끝 ===");
    g_busy = 0;
    redraw();
    return 0;
}

static void start_job(LPTHREAD_START_ROUTINE fn)
{
    HANDLE h;
    DWORD tid;
    if (g_busy) return;
    g_busy = 1;
    h = CreateThread(NULL, 0, fn, NULL, 0, &tid);
    if (h) CloseHandle(h); else g_busy = 0;
    redraw();
}

static void open_bt_settings(void)
{
    PROCESS_INFORMATION pi;
    static const wchar_t *args[] = { L"cplmain.cpl,15", L"cplmain.cpl,17", NULL };
    if (CreateProcessW(L"\\Windows\\ctlpnl.exe", (LPWSTR)args[0], NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        logw(L"블루투스 설정 열기 (%s)", args[0]);
    } else logw(L"[실패] 블루투스 설정 열기 (오류 %lu) - 시작 > 설정 > 연결 > 블루투스", GetLastError());
}

/* ------------------------------------------------------------------ */
/* 종합 판정                                                            */
/* ------------------------------------------------------------------ */
static int g_moveOk(void) { return g_hover + g_curMove >= 5; }

static void verdict(wchar_t *out, int max, COLORREF *c);

/* ------------------------------------------------------------------ */
/* 화면                                                                */
/* ------------------------------------------------------------------ */
#define MAX_BTN 32
typedef struct { RECT r; int id; } Btn;
static Btn g_btn[MAX_BTN];
static int g_btnN;
static int g_pressId = -1;

enum {
    B_TAB_MAIN = 1, B_TAB_TEST, B_TAB_LOG, B_QUIT, B_PREV, B_NEXT, B_FIND, B_PAIR, B_CONN,
    B_RECHECK, B_BTSET, B_RESET, B_LUP, B_LDOWN, B_LEND
};

#define C_BG   RGB(18, 20, 26)
#define C_PAN  RGB(34, 38, 48)
#define C_BTN  RGB(52, 58, 72)
#define C_BTNP RGB(90, 100, 124)
#define C_TXT  RGB(235, 238, 245)
#define C_DIM  RGB(140, 148, 165)
#define C_OK   RGB(80, 210, 120)
#define C_BAD  RGB(240, 90, 80)
#define C_WARN RGB(250, 190, 70)
#define C_BLUE RGB(40, 90, 170)

static void fill(HDC dc, const RECT *r, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, r, b);
    DeleteObject(b);
}

static void text(HDC dc, const wchar_t *s, RECT *r, HFONT f, COLORREF c, UINT fl)
{
    SelectObject(dc, f);
    SetTextColor(dc, c);
    DrawTextW(dc, s, -1, r, fl | DT_NOPREFIX);
}

static void button(HDC dc, int x, int y, int w, int h, int id, const wchar_t *label, COLORREF bg, HFONT f)
{
    RECT r;
    int m = g_scale;
    SetRect(&r, x + m, y + m, x + w - m, y + h - m);
    fill(dc, &r, g_pressId == id ? C_BTNP : bg);
    text(dc, label, &r, f, C_TXT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (g_btnN < MAX_BTN) { SetRect(&g_btn[g_btnN].r, x, y, x + w, y + h); g_btn[g_btnN].id = id; g_btnN++; }
}

static void row(HDC dc, int W, int *y, const wchar_t *label, const wchar_t *val, COLORREF c)
{
    RECT r;
    int h = 17 * g_scale, pad = 4 * g_scale, lw = W * 45 / 100;
    SetRect(&r, pad, *y, lw, *y + h);
    text(dc, label, &r, fSmall, C_DIM, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SetRect(&r, lw, *y, W - pad, *y + h);
    text(dc, val, &r, fSmall, c, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    *y += h;
}

static const wchar_t *yesno(int v, const wchar_t *yes, const wchar_t *no, const wchar_t *unk, COLORREF *c, int goodIsYes)
{
    if (v < 0) { *c = C_DIM; return unk; }
    if (v) { *c = goodIsYes ? C_OK : C_WARN; return yes; }
    *c = goodIsYes ? C_BAD : C_OK;
    return no;
}

static void verdict(wchar_t *out, int max, COLORREF *c)
{
    if (!g_res.checked) { wcsncpy(out, L"검사 중입니다. 잠시 기다려 주세요.", max); *c = C_DIM; return; }
    if (g_moveOk()) {
        _snwprintf(out, max, L"가능성 매우 높음: 마우스 움직임이 이미 들어옵니다. "
                   L"M480Mouse는 화면에 커서만 그려 주면 됩니다.");
        *c = C_OK;
    } else if (g_res.l2capConn == 1) {
        _snwprintf(out, max, L"가능성 높음: 앱이 마우스와 직접 연결됩니다. "
                   L"M480Mouse가 신호를 받아 커서·클릭을 만들 수 있습니다.");
        *c = C_OK;
    } else if (g_res.l2capSock == 1) {
        _snwprintf(out, max, L"가능성 있음: 직접 연결 소켓은 열립니다. 마우스를 페어링 모드로 두고 [연결 시험]을 해 주세요.");
        *c = C_WARN;
    } else if (g_res.stack & 2) {
        _snwprintf(out, max, L"가능성 중간: 위드컴 스택입니다. 위드컴 기능으로 직접 연결하는 방식을 시도해야 합니다. "
                   L"[기록]을 보내 주세요.");
        *c = C_WARN;
    } else if (g_res.stack & 1) {
        _snwprintf(out, max, L"가능성 중간: 마이크로소프트 스택이라 일반 앱은 직접 연결이 막혀 있습니다. "
                   L"블루투스 확장 드라이버를 설치하는 방식이 필요합니다%s. [기록]을 보내 주세요.",
                   g_res.hidFile ? L" (내장 HID 파일은 있음 → 마우스 시험도 꼭 해 보세요)" : L"");
        *c = C_WARN;
    } else {
        _snwprintf(out, max, L"가능성 낮음: 블루투스 스택을 알아내지 못했습니다. 아이폰 터치패드 방식을 추천합니다.");
        *c = C_BAD;
    }
    out[max - 1] = 0;
}

static void paint_main(HDC dc, int W, int H, int y0)
{
    wchar_t s[300], as[20];
    RECT r;
    COLORREF c;
    int pad = 4 * g_scale, y = y0 + pad, bh = 28 * g_scale, bw;
    const wchar_t *v;

    SetRect(&r, pad, y, W - pad, y + 20 * g_scale);
    _snwprintf(s, 299, L"블루투스 마우스·키보드 진단 %s%s%s", APP_VER, g_busy ? L"  - " : L"", g_busy ? g_busyWhat : L"");
    text(dc, s, &r, fBold, g_busy ? C_WARN : C_TXT, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    y += 22 * g_scale;

    switch (g_res.stack) {
    case 1: v = L"마이크로소프트"; c = C_TXT; break;
    case 2: v = L"위드컴"; c = C_TXT; break;
    case 3: v = L"마이크로소프트+위드컴"; c = C_TXT; break;
    default: v = g_res.checked ? L"알 수 없음" : L"검사 전"; c = C_DIM;
    }
    row(dc, W, &y, L"블루투스 스택", v, c);
    if (g_res.btOn == 1) {
        addr_str(g_res.me, as);
        _snwprintf(s, 299, L"켜짐 %s", g_res.me ? as : L"");
        row(dc, W, &y, L"블루투스", s, C_OK);
    } else row(dc, W, &y, L"블루투스", g_res.btOn == 0 ? L"꺼짐" : L"확인 불가", g_res.btOn == 0 ? C_BAD : C_DIM);
    if (!g_res.checked) row(dc, W, &y, L"내장 HID 드라이버", L"검사 전", C_DIM);
    else {
        _snwprintf(s, 299, L"%s (파일 %s, 설정 %s, 목록 %s)",
                   (g_res.hidFile || g_res.hidReg || g_res.hidDrv) ? L"있음" : L"없음",
                   g_res.hidFile ? L"O" : L"X", g_res.hidReg ? L"O" : L"X", g_res.hidDrv ? L"O" : L"X");
        row(dc, W, &y, L"내장 HID 드라이버", s, (g_res.hidFile || g_res.hidReg || g_res.hidDrv) ? C_OK : C_BAD);
    }
    v = yesno(g_res.checked ? g_res.l2capSock : -1, L"열림", L"막힘", L"검사 전", &c, 1);
    row(dc, W, &y, L"직접 연결 소켓", v, c);

    EnterCriticalSection(&g_cs);
    if (g_devSel >= 0 && g_devSel < g_devN) {
        _snwprintf(s, 299, L"%s (%s%s)", g_dev[g_devSel].name, cod_kind(g_dev[g_devSel].cod),
                   g_dev[g_devSel].paired ? L", 페어링됨" : L"");
        c = cod_is_mouse(g_dev[g_devSel].cod) ? C_OK : cod_is_input(g_dev[g_devSel].cod) ? C_WARN : C_TXT;
    } else { wcscpy(s, L"없음 - [기기 찾기]"); c = C_DIM; }
    LeaveCriticalSection(&g_cs);
    row(dc, W, &y, L"고른 기기", s, c);

    if (g_res.acl < 0 && g_res.l2capConn <= 0) row(dc, W, &y, L"연결 시험", L"안 함", C_DIM);
    else {
        _snwprintf(s, 299, L"기본 %s / 직접 %s", g_res.acl == 1 ? L"성공" : g_res.acl == 0 ? L"실패" : L"-",
                   g_res.l2capConn == 1 ? L"성공" : g_res.l2capConn == 0 ? L"실패" : L"-");
        row(dc, W, &y, L"연결 시험", s, g_res.l2capConn == 1 ? C_OK : g_res.acl == 1 ? C_WARN : C_BAD);
    }
    _snwprintf(s, 299, L"%s (움직임 %d, 오른쪽 %d, 휠 %d)", g_moveOk() ? L"감지됨" : L"아직",
               g_hover + g_curMove, g_rbtn, g_wheel);
    row(dc, W, &y, L"마우스 움직임", s, g_moveOk() ? C_OK : C_DIM);
    _snwprintf(s, 299, L"%s (%d번)", g_keys ? L"감지됨" : L"아직", g_keys);
    row(dc, W, &y, L"키 입력", s, g_keys ? C_OK : C_DIM);

    y += pad;
    /* 기기 고르기 */
    bw = W / 6;
    button(dc, 0, y, bw, bh, B_PREV, L"◀", C_BTN, fBold);
    button(dc, W - bw, y, bw, bh, B_NEXT, L"▶", C_BTN, fBold);
    EnterCriticalSection(&g_cs);
    _snwprintf(s, 299, L"기기 %d / %d", g_devSel >= 0 ? g_devSel + 1 : 0, g_devN);
    LeaveCriticalSection(&g_cs);
    SetRect(&r, bw, y, W - bw, y + bh);
    text(dc, s, &r, fSmall, C_TXT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    y += bh;
    bw = W / 3;
    button(dc, 0, y, bw, bh, B_FIND, L"기기 찾기", C_BLUE, fSmall);
    button(dc, bw, y, bw, bh, B_PAIR, L"페어링", C_BTN, fSmall);
    button(dc, bw * 2, y, W - bw * 2, bh, B_CONN, L"연결 시험", C_BTN, fSmall);
    y += bh;
    bw = W / 2;
    button(dc, 0, y, bw, bh, B_RECHECK, L"다시 검사", C_BTN, fSmall);
    button(dc, bw, y, W - bw, bh, B_BTSET, L"블루투스 설정 열기", C_BTN, fSmall);
    y += bh + pad;

    /* 종합 판정 */
    SetRect(&r, 0, y, W, H);
    fill(dc, &r, C_PAN);
    SetRect(&r, pad, y + pad, W - pad, y + pad + 18 * g_scale);
    text(dc, L"종합 판정", &r, fBold, C_TXT, DT_LEFT | DT_SINGLELINE);
    verdict(s, 300, &c);
    SetRect(&r, pad, y + pad + 19 * g_scale, W - pad, H - 16 * g_scale);
    text(dc, s, &r, fSmall, c, DT_LEFT | DT_WORDBREAK);
    SetRect(&r, pad, H - 15 * g_scale, W - pad, H);
    text(dc, L"결과는 [기록] 탭 사진 또는 " LOG_NAME L" 파일로 보내 주세요", &r, fTiny, C_DIM,
         DT_LEFT | DT_SINGLELINE);
}

static void paint_test(HDC dc, int W, int H, int y0)
{
    wchar_t s[200];
    RECT r;
    int pad = 4 * g_scale, bh = 28 * g_scale, y = y0 + pad;
    SetRect(&r, pad, y, W - pad, y + 50 * g_scale);
    text(dc, L"블루투스 설정에서 마우스·키보드를 연결한 뒤(입력 장치 서비스 체크), "
             L"화면을 건드리지 말고 마우스를 움직이거나 오른쪽 단추·휠, 키보드를 눌러 보세요.",
         &r, fSmall, C_DIM, DT_LEFT | DT_WORDBREAK);
    y += 52 * g_scale;
    _snwprintf(s, 199, L"움직임(화면 안 누름) %d   커서 위치 변화 %d", g_hover, g_curMove);
    SetRect(&r, pad, y, W - pad, y + 18 * g_scale);
    text(dc, s, &r, fSmall, (g_hover + g_curMove) ? C_OK : C_TXT, DT_LEFT | DT_SINGLELINE);
    y += 18 * g_scale;
    _snwprintf(s, 199, L"오른쪽 단추 %d   가운데 단추 %d   휠 %d", g_rbtn, g_mbtn, g_wheel);
    SetRect(&r, pad, y, W - pad, y + 18 * g_scale);
    text(dc, s, &r, fSmall, (g_rbtn + g_mbtn + g_wheel) ? C_OK : C_TXT, DT_LEFT | DT_SINGLELINE);
    y += 18 * g_scale;
    _snwprintf(s, 199, L"키 입력 %d   마지막 키 코드 %d", g_keys, g_lastVk);
    SetRect(&r, pad, y, W - pad, y + 18 * g_scale);
    text(dc, s, &r, fSmall, g_keys ? C_OK : C_TXT, DT_LEFT | DT_SINGLELINE);
    y += 20 * g_scale;
    /* 시험 영역 */
    SetRect(&r, pad, y, W - pad, H - bh - pad);
    fill(dc, &r, C_PAN);
    if (g_dot.x >= 0) {
        RECT d;
        int e = 5 * g_scale;
        SetRect(&d, g_dot.x - e, g_dot.y - e, g_dot.x + e, g_dot.y + e);
        fill(dc, &d, C_OK);
        SetRect(&d, g_dot.x - 1, r.top, g_dot.x + 1, r.bottom); fill(dc, &d, C_BTN);
        SetRect(&d, r.left, g_dot.y - 1, r.right, g_dot.y + 1); fill(dc, &d, C_BTN);
    } else {
        text(dc, L"여기에 마우스 위치가 표시됩니다", &r, fSmall, C_DIM, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    button(dc, 0, H - bh, W / 2, bh, B_RESET, L"숫자 지우기", C_BTN, fSmall);
    button(dc, W / 2, H - bh, W - W / 2, bh, B_BTSET, L"블루투스 설정 열기", C_BTN, fSmall);
}

static void paint_log(HDC dc, int W, int H, int y0)
{
    RECT r;
    int bh = 28 * g_scale, y, i, last;
    int pad = 3 * g_scale;
    int bw = W / 3;
    button(dc, 0, H - bh, bw, bh, B_LUP, L"▲ 위로", C_BTN, fSmall);
    button(dc, bw, H - bh, bw, bh, B_LDOWN, L"▼ 아래로", C_BTN, fSmall);
    button(dc, bw * 2, H - bh, W - bw * 2, bh, B_LEND, L"맨 끝", C_BTN, fSmall);
    EnterCriticalSection(&g_cs);
    last = g_logN - 1 - g_logScroll;
    y = H - bh - pad;
    SelectObject(dc, fTiny);
    for (i = last; i >= 0 && y > y0; i--) {
        RECT m;
        int h;
        COLORREF c = C_TXT;
        SetRect(&m, pad, 0, W - pad, 0);
        DrawTextW(dc, g_log[i], -1, &m, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        h = m.bottom - m.top;
        SetRect(&r, pad, y - h, W - pad, y);
        if (wcsstr(g_log[i], L"[성공]")) c = C_OK;
        else if (wcsstr(g_log[i], L"[실패]")) c = C_BAD;
        else if (wcsstr(g_log[i], L"---") || wcsstr(g_log[i], L"===")) c = C_WARN;
        text(dc, g_log[i], &r, fTiny, c, DT_LEFT | DT_WORDBREAK);
        y -= h + g_scale;
    }
    LeaveCriticalSection(&g_cs);
}

static void paint(HDC wdc)
{
    RECT cr, r;
    HDC dc;
    HBITMAP bm, old;
    int W, H, th, tw;
    GetClientRect(g_hwnd, &cr);
    W = cr.right; H = cr.bottom;
    dc = CreateCompatibleDC(wdc);
    bm = CreateCompatibleBitmap(wdc, W, H);
    old = (HBITMAP)SelectObject(dc, bm);
    SetBkMode(dc, TRANSPARENT);
    fill(dc, &cr, C_BG);
    g_btnN = 0;

    th = 24 * g_scale;
    tw = (W - W / 6) / 3;
    SetRect(&r, 0, 0, W, th); fill(dc, &r, C_PAN);
    button(dc, 0, 0, tw, th, B_TAB_MAIN, L"검사", g_scr == SCR_MAIN ? C_BTNP : C_PAN, fBold);
    button(dc, tw, 0, tw, th, B_TAB_TEST, L"마우스 시험", g_scr == SCR_TEST ? C_BTNP : C_PAN, fBold);
    button(dc, tw * 2, 0, tw, th, B_TAB_LOG, L"기록", g_scr == SCR_LOG ? C_BTNP : C_PAN, fBold);
    button(dc, tw * 3, 0, W - tw * 3, th, B_QUIT, L"종료", C_PAN, fSmall);

    if (g_scr == SCR_MAIN) paint_main(dc, W, H, th);
    else if (g_scr == SCR_TEST) paint_test(dc, W, H, th);
    else paint_log(dc, W, H, th);

    BitBlt(wdc, 0, 0, W, H, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bm);
    DeleteDC(dc);
}

static int hit(int x, int y)
{
    int i;
    for (i = 0; i < g_btnN; i++) {
        RECT *r = &g_btn[i].r;
        if (x >= r->left && x < r->right && y >= r->top && y < r->bottom) return g_btn[i].id;
    }
    return -1;
}

static void reset_test(void)
{
    g_hover = g_curMove = g_rbtn = g_mbtn = g_wheel = g_keys = 0;
    g_lastVk = 0;
    g_dot.x = g_dot.y = -1;
}

static void do_button(int id)
{
    switch (id) {
    case B_TAB_MAIN: g_scr = SCR_MAIN; break;
    case B_TAB_TEST: g_scr = SCR_TEST; break;
    case B_TAB_LOG: g_scr = SCR_LOG; g_logScroll = 0; break;
    case B_QUIT: g_quit = 1; DestroyWindow(g_hwnd); return;
    case B_PREV:
        EnterCriticalSection(&g_cs);
        if (!g_busy && g_devN) g_devSel = (g_devSel + g_devN - 1) % g_devN;
        LeaveCriticalSection(&g_cs);
        g_res.acl = -1; g_res.l2capConn = -1;
        break;
    case B_NEXT:
        EnterCriticalSection(&g_cs);
        if (!g_busy && g_devN) g_devSel = (g_devSel + 1) % g_devN;
        LeaveCriticalSection(&g_cs);
        g_res.acl = -1; g_res.l2capConn = -1;
        break;
    case B_FIND: start_job(inquiry_thread); break;
    case B_PAIR: if (g_devSel >= 0) start_job(pair_thread); else logw(L"먼저 [기기 찾기]로 마우스를 고르세요"); break;
    case B_CONN: if (g_devSel >= 0) start_job(conn_thread); else logw(L"먼저 [기기 찾기]로 마우스를 고르세요"); break;
    case B_RECHECK: start_job(check_thread); break;
    case B_BTSET: open_bt_settings(); break;
    case B_RESET: reset_test(); break;
    case B_LUP: g_logScroll += 8; if (g_logScroll > g_logN - 1) g_logScroll = g_logN > 0 ? g_logN - 1 : 0; break;
    case B_LDOWN: g_logScroll -= 8; if (g_logScroll < 0) g_logScroll = 0; break;
    case B_LEND: g_logScroll = 0; break;
    }
    redraw();
}

static void note_pos(int x, int y)
{
    g_dot.x = x; g_dot.y = y;
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        paint(dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_APP_REFRESH: InvalidateRect(hwnd, NULL, FALSE); return 0;
    case WM_TIMER: {
        POINT p;
        if (!g_touchDown && GetTickCount() - g_upTick > 400 && GetCursorPos(&p)) {
            if (g_curValid && (p.x != g_lastCur.x || p.y != g_lastCur.y)) {
                g_curMove++;
                if (g_curMove == 1 || g_curMove % 50 == 0) logw(L"커서 위치 변화 감지 (%d번째, %ld,%ld)", g_curMove, p.x, p.y);
                ScreenToClient(hwnd, &p);
                note_pos(p.x, p.y);
                redraw();
            }
            if (GetCursorPos(&p)) { g_lastCur = p; g_curValid = 1; }
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (!(wp & MK_LBUTTON) && !g_touchDown && GetTickCount() - g_upTick > 400) {
            g_hover++;
            if (g_hover == 1 || g_hover % 50 == 0) logw(L"[성공] 화면을 누르지 않은 움직임 감지 (%d번째)", g_hover);
            note_pos((short)LOWORD(lp), (short)HIWORD(lp));
            redraw();
        }
        return 0;
    case WM_LBUTTONDOWN:
        g_touchDown = 1;
        g_pressId = hit((short)LOWORD(lp), (short)HIWORD(lp));
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONUP: {
        int id = hit((short)LOWORD(lp), (short)HIWORD(lp));
        int was = g_pressId;
        POINT p;
        g_touchDown = 0;
        g_upTick = GetTickCount();
        g_pressId = -1;
        if (GetCursorPos(&p)) { g_lastCur = p; g_curValid = 1; }
        if (id >= 0 && id == was) do_button(id);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_RBUTTONDOWN:
        g_rbtn++;
        logw(L"[성공] 오른쪽 단추 감지 (%d번째)", g_rbtn);
        note_pos((short)LOWORD(lp), (short)HIWORD(lp));
        redraw();
        return 0;
    case WM_MBUTTONDOWN:
        g_mbtn++;
        logw(L"[성공] 가운데 단추 감지 (%d번째)", g_mbtn);
        redraw();
        return 0;
    case WM_MOUSEWHEEL:
        g_wheel++;
        if (g_wheel == 1 || g_wheel % 20 == 0) logw(L"[성공] 휠 감지 (%d번째, %d)", g_wheel, (short)HIWORD(wp));
        redraw();
        return 0;
    case WM_KEYDOWN:
        g_keys++;
        g_lastVk = (int)wp;
        if (g_keys <= 10) logw(L"키 입력 감지: 코드 %d", (int)wp);
        if (g_scr == SCR_LOG && wp == VK_UP) { do_button(B_LUP); return 0; }
        if (g_scr == SCR_LOG && wp == VK_DOWN) { do_button(B_LDOWN); return 0; }
        redraw();
        break;
    case WM_DESTROY:
        KillTimer(hwnd, 1);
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
    lf.lfQuality = 5;
    return CreateFontIndirectW(&lf);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmd, int show)
{
    WNDCLASSW wc;
    MSG m;
    HWND prev;
    HDC sdc;
    RECT wa;
    WSADATA wd;
    wchar_t *slash;
    (void)hPrev; (void)cmd;

    prev = FindWindowW(APP_CLASS, NULL);
    if (prev) { SetForegroundWindow((HWND)((ULONG_PTR)prev | 1)); return 0; }
    g_inst = hInst;
    g_t0 = GetTickCount();
    InitializeCriticalSection(&g_cs);
    memset(&g_res, 0, sizeof(g_res));
    g_res.btOn = -1; g_res.l2capSock = -1; g_res.l2capConn = -1; g_res.acl = -1; g_res.pair = -1; g_res.rfcommSock = -1;

    GetModuleFileNameW(NULL, g_exeDir, MAX_PATH);
    slash = wcsrchr(g_exeDir, L'\\');
    if (slash) slash[1] = 0; else wcscpy(g_exeDir, L"\\");
    log_open();

    sdc = GetDC(NULL);
    g_scale = GetDeviceCaps(sdc, LOGPIXELSY) >= 150 ? 2 : 1;
    ReleaseDC(NULL, sdc);
    fBig = make_font(18 * g_scale, 1);
    fBold = make_font(14 * g_scale, 1);
    fNorm = make_font(13 * g_scale, 0);
    fSmall = make_font(12 * g_scale, 0);
    fTiny = make_font(11 * g_scale, 0);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = APP_CLASS;
    RegisterClassW(&wc);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    g_hwnd = CreateWindowW(APP_CLASS, APP_TITLE, WS_VISIBLE, wa.left, wa.top,
                           wa.right - wa.left, wa.bottom - wa.top, NULL, NULL, hInst, NULL);
    if (!g_hwnd) return 0;
    ShowWindow(g_hwnd, show);
    UpdateWindow(g_hwnd);

    WSAStartup(MAKEWORD(2, 2), &wd);
    bt_load();
    {
        wchar_t lp[MAX_PATH];
        wcscpy(lp, g_exeDir); wcscat(lp, LOG_NAME);
        logw(L"기록 파일: %s", lp);
    }
    start_job(check_thread);
    SetTimer(g_hwnd, 1, 100, NULL);

    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    g_quit = 1;
    logw(L"종료");
    Sleep(200);
    if (g_logFile != INVALID_HANDLE_VALUE) CloseHandle(g_logFile);
    return 0;
}
