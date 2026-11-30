/*
 * M480Share - SCH-M480(WM6.1) <-> PC 파일 주고받기 (M480 쪽 앱)
 *
 *  - 같은 와이파이(아이폰 핫스팟 등)에 있는 PC(M480Share PC)를 자동으로 찾아 연결
 *  - 캡처 자동 보내기: M480Cap 저장 폴더에 새 사진·영상이 생기면 바로 PC 로 보냄
 *  - 파일 골라 보내기: 저장 카드의 아무 파일이나 골라서 PC 로
 *  - PC 에서 끌어 놓은 파일은 자동으로 받아 '받은 파일 폴더'에 저장
 *  - 숨기기 하면 뒤에서 계속 돌아감 (다른 앱 테스트하면서 캡처 → 바로 PC 에)
 *
 * 통신: PC 쪽이 TCP 48480 (HTTP) / UDP 48481 (찾기 응답)
 */
#ifdef NET_TEST
#include "../test/shim.h"
#else
#include <winsock2.h>
#include <windows.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP_CLASS L"M480ShareWnd"
#define APP_TITLE L"PC 주고받기"
#define APP_VER   L"1.0"
#define TCP_PORT 48480
#define UDP_PORT 48481

#define WM_SHOWME  (WM_APP + 1)
#define WM_NETUPD  (WM_APP + 2)

#define T_SIP 1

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
#define C_ACCENT  RGB(70, 150, 255)
#define C_OK      RGB(90, 210, 120)
#define C_WARN    RGB(255, 196, 60)
#define C_BAD     RGB(240, 70, 70)
#define C_SEL     RGB(30, 70, 130)

/* ------------------------------------------------------------------ */
typedef BOOL (WINAPI *PFN_FullScreen)(HWND, DWORD);
static PFN_FullScreen pFullScreen;

#ifndef NET_TEST
static void load_funcs(void)
{
    HMODULE h = LoadLibraryW(L"aygshell.dll");
    if (h) pFullScreen = (PFN_FullScreen)GetProcAddressW(h, L"SHFullScreen");
}
#endif

/* ------------------------------------------------------------------ */
/* 설정                                                                */
/* ------------------------------------------------------------------ */
typedef struct {
    int autosend;
    wchar_t watch[MAX_PATH];    /* 비면 M480Cap 폴더 자동 */
    wchar_t recv[MAX_PATH];     /* 비면 저장 카드\M480Share */
    char ip[32];                /* 비면 자동으로 찾기 */
    char lastip[32];
} Settings;
static Settings g_set = {1, L"", L"", "", ""};

static HWND g_hwnd, g_edit;
static HINSTANCE g_inst;
static wchar_t g_exeDir[MAX_PATH], g_iniPath[MAX_PATH], g_sentPath[MAX_PATH];
static wchar_t g_watch[MAX_PATH], g_recv[MAX_PATH], g_card[MAX_PATH];
static int g_scale = 1;
#define S(x) ((x) * g_scale)
static int W, H;
static HDC g_dc;
static HFONT fBig, fHead, fBold, fNorm, fSmall;
static HWND g_sipHidden;

static CRITICAL_SECTION g_cs;

static int is_dir(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != 0xFFFFFFFF && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static void hex_put(FILE *f, const char *key, const wchar_t *s)
{
    int i;
    fprintf(f, "%s=", key);
    for (i = 0; s[i]; i++) fprintf(f, "%04X", (unsigned)s[i]);
    fprintf(f, "\r\n");
}
static void hex_get(const char *p, wchar_t *out)
{
    int n = 0;
    while (n < MAX_PATH - 1 && p[0] && p[1] && p[2] && p[3] && p[0] != '\r' && p[0] != '\n') {
        char hx[5];
        memcpy(hx, p, 4); hx[4] = 0;
        out[n++] = (wchar_t)strtoul(hx, NULL, 16);
        p += 4;
    }
    out[n] = 0;
}
static void str_get(const char *p, char *out, int n)
{
    int i = 0;
    while (p[i] && p[i] != '\r' && p[i] != '\n' && i < n - 1) { out[i] = p[i]; i++; }
    out[i] = 0;
}

static void save_settings(void)
{
    FILE *f = _wfopen(g_iniPath, L"wb");
    if (!f) return;
    EnterCriticalSection(&g_cs);
    fprintf(f, "autosend=%d\r\nip=%s\r\nlastip=%s\r\n", g_set.autosend, g_set.ip, g_set.lastip);
    hex_put(f, "watch", g_set.watch);
    hex_put(f, "recv", g_set.recv);
    LeaveCriticalSection(&g_cs);
    fclose(f);
}
static void load_settings(void)
{
    char line[MAX_PATH * 4 + 16];
    FILE *f = _wfopen(g_iniPath, L"rb");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        char *e = strchr(line, '=');
        if (!e) continue;
        *e++ = 0;
        if (!strcmp(line, "autosend")) g_set.autosend = atoi(e) & 1;
        else if (!strcmp(line, "ip")) str_get(e, g_set.ip, sizeof(g_set.ip));
        else if (!strcmp(line, "lastip")) str_get(e, g_set.lastip, sizeof(g_set.lastip));
        else if (!strcmp(line, "watch")) hex_get(e, g_set.watch);
        else if (!strcmp(line, "recv")) hex_get(e, g_set.recv);
    }
    fclose(f);
}

/* 저장 카드 찾기 (임시 속성이 붙은 최상위 폴더) */
static void find_card(void)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(L"\\*", &fd);
    g_card[0] = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY)) {
                _snwprintf(g_card, MAX_PATH, L"\\%s", fd.cFileName);
                break;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}

/* M480Cap 설정 파일에서 저장 폴더 읽기 */
static int cap_dir_from_ini(const wchar_t *ini, wchar_t *out)
{
    char line[MAX_PATH * 4 + 16];
    FILE *f = _wfopen(ini, L"rb");
    int ok = 0;
    if (!f) return 0;
    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, "dir=", 4) && line[4] && line[4] != '\r') {
            hex_get(line + 4, out);
            ok = out[0] && is_dir(out);
        }
    }
    fclose(f);
    return ok;
}

static void resolve_dirs(void)
{
    wchar_t p[MAX_PATH], d[MAX_PATH];
    find_card();
    EnterCriticalSection(&g_cs);
    if (g_set.watch[0] && is_dir(g_set.watch)) wcscpy(g_watch, g_set.watch);
    else {
        int ok = 0;
        g_watch[0] = 0;
        if (cap_dir_from_ini(L"\\Program Files\\M480Cap\\M480Cap.ini", d)) ok = 1;
        if (!ok && g_card[0]) {
            _snwprintf(p, MAX_PATH, L"%s\\Program Files\\M480Cap\\M480Cap.ini", g_card);
            if (cap_dir_from_ini(p, d)) ok = 1;
        }
        if (!ok && g_card[0]) {
            _snwprintf(p, MAX_PATH, L"%s\\M480Cap\\M480Cap.ini", g_card);
            if (cap_dir_from_ini(p, d)) ok = 1;
        }
        if (ok) wcscpy(g_watch, d);
        else if (g_card[0]) _snwprintf(g_watch, MAX_PATH, L"%s\\M480Cap", g_card);
        else wcscpy(g_watch, L"\\My Documents\\M480Cap");
#ifdef PREVIEW_W
        wcscpy(g_watch, L"Z:\\tmp\\M480Cap");
#endif
        CreateDirectoryW(g_watch, NULL);
    }
    if (g_set.recv[0] && is_dir(g_set.recv)) wcscpy(g_recv, g_set.recv);
    else {
        if (g_card[0]) _snwprintf(g_recv, MAX_PATH, L"%s\\M480Share", g_card);
        else wcscpy(g_recv, L"\\My Documents\\M480Share");
#ifdef PREVIEW_W
        wcscpy(g_recv, L"Z:\\tmp\\M480Share");
#endif
        CreateDirectoryW(g_recv, NULL);
    }
    LeaveCriticalSection(&g_cs);
}

/* ------------------------------------------------------------------ */
/* 보낸 기록 (경로+크기+시간 해시)                                       */
/* ------------------------------------------------------------------ */
static DWORD *g_sent;
static int g_sentN, g_sentCap;

static DWORD fhash(const wchar_t *path, DWORD size, FILETIME ft)
{
    DWORD h = 2166136261u;
    for (; *path; path++) { wchar_t c = *path; if (c >= L'A' && c <= L'Z') c += 32; h = (h ^ c) * 16777619u; }
    h = (h ^ size) * 16777619u;
    h = (h ^ ft.dwLowDateTime) * 16777619u;
    return h ? h : 1;
}
static int sent_has(DWORD h)
{
    int i;
    for (i = 0; i < g_sentN; i++) if (g_sent[i] == h) return 1;
    return 0;
}
static void sent_add(DWORD h, int persist)
{
    if (sent_has(h)) return;
    if (g_sentN >= g_sentCap) {
        int nc = g_sentCap ? g_sentCap * 2 : 1024;
        DWORD *n = (DWORD *)realloc(g_sent, nc * sizeof(DWORD));
        if (!n) return;
        g_sent = n; g_sentCap = nc;
    }
    g_sent[g_sentN++] = h;
    if (persist) {
        FILE *f = _wfopen(g_sentPath, L"ab");
        if (f) { fwrite(&h, 4, 1, f); fclose(f); }
    }
}
static void sent_load(void)
{
    FILE *f = _wfopen(g_sentPath, L"rb");
    DWORD h;
    if (!f) return;
    while (fread(&h, 4, 1, f) == 1) sent_add(h, 0);
    fclose(f);
}
static void sent_clear(void)
{
    g_sentN = 0;
    DeleteFileW(g_sentPath);
}

/* ------------------------------------------------------------------ */
/* 공유 상태 (작업 스레드 <-> 화면)                                       */
/* ------------------------------------------------------------------ */
enum { CN_START, CN_SEARCH, CN_OK, CN_NONE, CN_NOWIFI };
static int g_conn = CN_START;
static wchar_t g_pcName[64];
static char g_pcIp[32];
static wchar_t g_curName[MAX_PATH];
static int g_curDir;        /* 0 없음, 1 보내는 중, 2 받는 중 */
static int g_curPct;
static int g_waitN;          /* 자동 보내기 대기 */
static int g_nSent, g_nRecv;
static volatile int g_wake;
static volatile int g_baseline = 1;   /* 처음 한 번: 이미 있던 파일은 보낸 것으로 */

#define LOGN 40
typedef struct { int dir; int ok; wchar_t t[8]; wchar_t s[80]; } LogE;
static LogE g_log[LOGN];
static int g_logN;

/* 골라서 보낼 목록 */
#define MQ 256
static wchar_t *g_mq[MQ];
static int g_mqN;

static void post_upd(void) { if (g_hwnd) PostMessageW(g_hwnd, WM_NETUPD, 0, 0); }

static void log_add(int dir, int ok, const wchar_t *s)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    EnterCriticalSection(&g_cs);
    if (g_logN == LOGN) { memmove(g_log, g_log + 1, sizeof(LogE) * (LOGN - 1)); g_logN--; }
    g_log[g_logN].dir = dir;
    g_log[g_logN].ok = ok;
    _snwprintf(g_log[g_logN].t, 8, L"%02d:%02d", st.wHour, st.wMinute);
    wcsncpy(g_log[g_logN].s, s, 79); g_log[g_logN].s[79] = 0;
    g_logN++;
    LeaveCriticalSection(&g_cs);
    post_upd();
}

static const wchar_t *base_name(const wchar_t *p)
{
    const wchar_t *s = wcsrchr(p, L'\\');
    return s ? s + 1 : p;
}

/* ------------------------------------------------------------------ */
/* 네트워크                                                            */
/* ------------------------------------------------------------------ */
static int wait_sock(SOCKET s, int wr, int ms)
{
    fd_set fs;
    struct timeval tv;
    FD_ZERO(&fs);
    FD_SET(s, &fs);
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    return select(0, wr ? NULL : &fs, wr ? &fs : NULL, NULL, &tv) > 0;
}

static SOCKET tcp_open(const char *ip, int ms)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    u_long nb = 1;
    if (s == INVALID_SOCKET) return s;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(TCP_PORT);
    a.sin_addr.s_addr = inet_addr(ip);
    ioctlsocket(s, FIONBIO, &nb);
    if (connect(s, (struct sockaddr *)&a, sizeof(a)) != 0 && WSAGetLastError() != WSAEWOULDBLOCK) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    if (!wait_sock(s, 1, ms)) { closesocket(s); return INVALID_SOCKET; }
    {   /* 연결 실패 확인 */
        int err = 0, el = sizeof(err);
        getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &el);
        if (err) { closesocket(s); return INVALID_SOCKET; }
    }
    nb = 0;
    ioctlsocket(s, FIONBIO, &nb);
    return s;
}

static int send_all(SOCKET s, const char *b, int n)
{
    while (n > 0) {
        int k;
        if (!wait_sock(s, 1, 20000)) return 0;
        k = send(s, b, n, 0);
        if (k <= 0) return 0;
        b += k; n -= k;
    }
    return 1;
}
static int recv_t(SOCKET s, char *b, int n, int ms)
{
    if (!wait_sock(s, 0, ms)) return -1;
    return recv(s, b, n, 0);
}

/* 응답 머리 읽기. 상태 코드 돌려줌, 본문 앞부분은 extra 에 */
typedef struct { int code; long clen; char extra[4096]; int extraN; } Resp;
static int read_head(SOCKET s, Resp *r)
{
    char h[4096];   /* extra 와 같은 크기: 머리 뒤에 딸려 온 본문이 잘리지 않게 */
    int n = 0, k;
    char *e = NULL, *cl;
    r->code = 0; r->clen = -1; r->extraN = 0;
    while (n < (int)sizeof(h) - 1) {
        k = recv_t(s, h + n, sizeof(h) - 1 - n, 20000);
        if (k <= 0) return 0;
        n += k;
        h[n] = 0;
        if ((e = strstr(h, "\r\n\r\n")) != NULL) break;
    }
    if (!e) return 0;
    r->extraN = n - (int)(e + 4 - h);
    memcpy(r->extra, e + 4, r->extraN);
    *e = 0;
    if (strncmp(h, "HTTP/", 5)) return 0;
    r->code = atoi(strchr(h, ' ') ? strchr(h, ' ') + 1 : "0");
    cl = strstr(h, "Content-Length:");
    if (cl) r->clen = atol(cl + 15);
    return r->code;
}

static int send_req(SOCKET s, const char *method, const char *path, long clen)
{
    char h[2400];
    if (clen >= 0)
        _snprintf(h, sizeof(h), "%s %s HTTP/1.0\r\nX-Dev: SCH-M480\r\nContent-Length: %ld\r\nConnection: close\r\n\r\n", method, path, clen);
    else
        _snprintf(h, sizeof(h), "%s %s HTTP/1.0\r\nX-Dev: SCH-M480\r\nConnection: close\r\n\r\n", method, path);
    h[sizeof(h) - 1] = 0;
    return send_all(s, h, (int)strlen(h));
}

/* 짧은 글 응답 받기 (최대 n-1 바이트) */
static int get_text(const char *ip, const char *path, char *out, int n)
{
    SOCKET s = tcp_open(ip, 1500);
    Resp r;
    int got = 0, k;
    if (s == INVALID_SOCKET) return 0;
    if (!send_req(s, "GET", path, -1) || read_head(s, &r) != 200) { closesocket(s); return 0; }
    if (r.extraN > n - 1) r.extraN = n - 1;
    memcpy(out, r.extra, r.extraN);
    got = r.extraN;
    while (got < n - 1 && (r.clen < 0 || got < r.clen)) {
        k = recv_t(s, out + got, n - 1 - got, 10000);
        if (k <= 0) break;
        got += k;
    }
    out[got] = 0;
    closesocket(s);
    return 1;
}

static void url_enc(const wchar_t *w, char *out, int n)
{
    char u[MAX_PATH * 4];
    const unsigned char *p;
    int o = 0;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof(u), NULL, NULL);
    for (p = (const unsigned char *)u; *p && o < n - 4; p++) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.')
            out[o++] = (char)*p;
        else o += sprintf(out + o, "%%%02X", *p);
    }
    out[o] = 0;
}

static int hello(const char *ip)
{
    char b[300];
    if (!get_text(ip, "/hello", b, sizeof(b)) || strncmp(b, "OK\t", 3)) return 0;
    {
        char *e = b + 3;
        char *nl = strchr(e, '\n');
        wchar_t nm[64];
        if (nl) *nl = 0;
        if (!MultiByteToWideChar(CP_UTF8, 0, e, -1, nm, 64)) wcscpy(nm, L"PC");
        EnterCriticalSection(&g_cs);
        wcscpy(g_pcName, nm);
        LeaveCriticalSection(&g_cs);
    }
    return 1;
}

static void set_cur(int dir, const wchar_t *name, int pct)
{
    EnterCriticalSection(&g_cs);
    g_curDir = dir;
    if (name) { wcsncpy(g_curName, name, MAX_PATH - 1); g_curName[MAX_PATH - 1] = 0; }
    g_curPct = pct;
    LeaveCriticalSection(&g_cs);
    post_upd();
}

/* 파일 하나 보내기. 1 성공, 0 네트워크 실패, -1 파일 못 읽음 */
static int upload(const char *ip, const wchar_t *path)
{
    HANDLE f;
    DWORD size, rd, sent = 0, tl = 0;
    SOCKET s;
    char q[MAX_PATH * 12 + 32];
    static char buf[16384];
    Resp r;
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return -1;
    size = GetFileSize(f, NULL);
    if (size == 0xFFFFFFFF) { CloseHandle(f); return -1; }
    s = tcp_open(ip, 3000);
    if (s == INVALID_SOCKET) { CloseHandle(f); return 0; }
    strcpy(q, "/up?name=");
    url_enc(base_name(path), q + 9, sizeof(q) - 9);
    set_cur(1, base_name(path), 0);
    if (!send_req(s, "PUT", q, (long)size)) goto fail;
    while (sent < size) {
        if (!ReadFile(f, buf, sizeof(buf), &rd, NULL) || rd == 0) goto fail;
        if (!send_all(s, buf, (int)rd)) goto fail;
        sent += rd;
        if (GetTickCount() - tl > 250) { tl = GetTickCount(); set_cur(1, NULL, (int)((unsigned __int64)sent * 100 / (size ? size : 1))); }
    }
    CloseHandle(f);
    f = INVALID_HANDLE_VALUE;
    if (read_head(s, &r) != 200) goto fail;
    closesocket(s);
    set_cur(0, NULL, 0);
    return 1;
fail:
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    closesocket(s);
    set_cur(0, NULL, 0);
    return 0;
}

static void unique_target(const wchar_t *dir, const wchar_t *name0, wchar_t *out)
{
    wchar_t nm[MAX_PATH], base[MAX_PATH], ext[40], *p, *dot;
    int i;
    wcsncpy(nm, name0, 150); nm[150] = 0;
    for (p = nm; *p; p++) if (wcschr(L"\\/:*?\"<>|", *p) || *p < 32) *p = L'_';
    if (!nm[0]) wcscpy(nm, L"file");
    wcscpy(base, nm); ext[0] = 0;
    dot = wcsrchr(base, L'.');
    if (dot && wcslen(dot) < 38) { wcscpy(ext, dot); *dot = 0; }
    _snwprintf(out, MAX_PATH, L"%s\\%s", dir, nm);
    for (i = 2; GetFileAttributesW(out) != 0xFFFFFFFF && i < 1000; i++)
        _snwprintf(out, MAX_PATH, L"%s\\%s (%d)%s", dir, base, i, ext);
}

/* PC 가 올려 둔 파일 하나 받기 */
static int download(const char *ip, int id, const wchar_t *name, DWORD size)
{
    SOCKET s;
    Resp r;
    char q[40];
    wchar_t target[MAX_PATH], part[MAX_PATH + 8], dir[MAX_PATH];
    HANDLE f;
    DWORD got = 0, wr, tl = 0;
    static char buf[16384];
    ULARGE_INTEGER fa, tot, fr;
    EnterCriticalSection(&g_cs);
    wcscpy(dir, g_recv);
    LeaveCriticalSection(&g_cs);
    CreateDirectoryW(dir, NULL);
    if (GetDiskFreeSpaceExW(dir, &fa, &tot, &fr) && fa.QuadPart < (unsigned __int64)size + 65536) {
        wchar_t m[100];
        _snwprintf(m, 100, L"공간 부족: %s", name);
        log_add(2, 0, m);
        return -1;
    }
    unique_target(dir, name, target);
    _snwprintf(part, MAX_PATH + 8, L"%s.part", target);
    s = tcp_open(ip, 3000);
    if (s == INVALID_SOCKET) return 0;
    sprintf(q, "/get?id=%d", id);
    if (!send_req(s, "GET", q, -1) || read_head(s, &r) != 200) { closesocket(s); return r.code == 404 ? -1 : 0; }
    if (r.clen >= 0) size = (DWORD)r.clen;
    f = CreateFileW(part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { closesocket(s); log_add(2, 0, L"받은 파일 폴더에 쓸 수 없음"); return -1; }
    set_cur(2, name, 0);
    if (r.extraN > 0) { WriteFile(f, r.extra, r.extraN, &wr, NULL); got += r.extraN; }
    while (got < size) {
        int k = recv_t(s, buf, sizeof(buf), 20000);
        if (k <= 0) break;
        if (!WriteFile(f, buf, k, &wr, NULL) || (int)wr != k) break;
        got += k;
        if (GetTickCount() - tl > 250) { tl = GetTickCount(); set_cur(2, NULL, (int)((unsigned __int64)got * 100 / (size ? size : 1))); }
    }
    CloseHandle(f);
    closesocket(s);
    set_cur(0, NULL, 0);
    if (got < size) { DeleteFileW(part); return 0; }
    DeleteFileW(target);
    if (!MoveFileW(part, target)) { DeleteFileW(part); return -1; }
    return 1;
}

/* PC 찾기: 브로드캐스트로 묻고 대답한 곳 */
static int my_ip(char *out)
{
    char host[128];
    struct hostent *he;
    int i;
    out[0] = 0;
    if (gethostname(host, sizeof(host))) return 0;
    he = gethostbyname(host);
    if (!he) return 0;
    for (i = 0; he->h_addr_list[i]; i++) {
        struct in_addr a;
        memcpy(&a, he->h_addr_list[i], 4);
        if ((ntohl(a.s_addr) >> 24) == 127) continue;
        if ((ntohl(a.s_addr) >> 16) == 0xA9FE) continue;   /* 169.254 (주소 못 받음) */
        strcpy(out, inet_ntoa(a));
        return 1;
    }
    return 0;
}

static int discover(char *ipOut)
{
    SOCKET u = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a;
    int one = 1, tries;
    char me[32];
    DWORD bc2 = 0;
    if (u == INVALID_SOCKET) return 0;
    setsockopt(u, SOL_SOCKET, SO_BROADCAST, (const char *)&one, sizeof(one));
    if (my_ip(me)) {
        DWORD ip = ntohl(inet_addr(me));
        if ((ip >> 8) == 0xAC140A) bc2 = (ip & 0xFFFFFFF0u) | 0x0F;   /* 아이폰 핫스팟 172.20.10.x/28 */
        else bc2 = ip | 0xFF;
    }
    for (tries = 0; tries < 2; tries++) {
        DWORD t0;
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_port = htons(UDP_PORT);
        a.sin_addr.s_addr = INADDR_BROADCAST;
        sendto(u, "M480SHARE?", 10, 0, (struct sockaddr *)&a, sizeof(a));
        if (bc2) { a.sin_addr.s_addr = htonl(bc2); sendto(u, "M480SHARE?", 10, 0, (struct sockaddr *)&a, sizeof(a)); }
        t0 = GetTickCount();
        while (GetTickCount() - t0 < 900) {
            char b[256];
            struct sockaddr_in from;
            int fl = sizeof(from), k;
            if (!wait_sock(u, 0, 300)) continue;
            k = recvfrom(u, b, sizeof(b) - 1, 0, (struct sockaddr *)&from, &fl);
            if (k > 10 && !strncmp(b, "M480SHARE!", 10)) {
                strcpy(ipOut, inet_ntoa(from.sin_addr));
                closesocket(u);
                return 1;
            }
        }
    }
    closesocket(u);
    return 0;
}

/* ------------------------------------------------------------------ */
/* 자동 보내기 폴더 살피기                                               */
/* ------------------------------------------------------------------ */
typedef struct { DWORD h; DWORD size; int seen; } Cand;
#define CANDN 64
static Cand g_cand[CANDN];
static int g_candN;

static int skip_name(const wchar_t *n)
{
    const wchar_t *e = wcsrchr(n, L'.');
    if (!e) return 0;
    return !_wcsicmp(e, L".tmp") || !_wcsicmp(e, L".part") || !_wcsicmp(e, L".ini");
}

/* 보낼 차례인 파일 하나 찾기 (크기가 2번 연속 같아야 = 다 저장됨) */
static int scan_watch(wchar_t *out, int *waiting)
{
    wchar_t dir[MAX_PATH], pat[MAX_PATH + 4], p[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    Cand nc[CANDN];
    int ncN = 0, found = 0, wait = 0, base;
    EnterCriticalSection(&g_cs);
    wcscpy(dir, g_watch);
    LeaveCriticalSection(&g_cs);
    base = g_baseline;
    _snwprintf(pat, MAX_PATH + 4, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            DWORD hs;
            int i;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (skip_name(fd.cFileName)) continue;
            _snwprintf(p, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
            hs = fhash(p, fd.nFileSizeLow, fd.ftLastWriteTime);
            if (base) { sent_add(hs, 1); continue; }
            if (sent_has(hs)) continue;
            /* 같은 경로로 크기가 같았는지 (경로만 해시) */
            {
                FILETIME z = {0, 0};
                DWORD ph = fhash(p, 0, z);
                int stable = 0;
                for (i = 0; i < g_candN; i++)
                    if (g_cand[i].h == ph && g_cand[i].size == fd.nFileSizeLow && fd.nFileSizeLow > 0) stable = g_cand[i].seen + 1;
                if (ncN < CANDN) { nc[ncN].h = ph; nc[ncN].size = fd.nFileSizeLow; nc[ncN].seen = stable; ncN++; }
                wait++;
                if (!found && stable >= 1) {
                    /* 쓰고 있는 중이면 열리지 않음 */
                    HANDLE t = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
                    if (t != INVALID_HANDLE_VALUE) {
                        CloseHandle(t);
                        wcscpy(out, p);
                        found = 1;
                    }
                }
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    memcpy(g_cand, nc, sizeof(Cand) * ncN);
    g_candN = ncN;
    if (base) g_baseline = 0;
    *waiting = wait;
    return found;
}

static void mark_path_sent(const wchar_t *p)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    FindClose(h);
    sent_add(fhash(p, fd.nFileSizeLow, fd.ftLastWriteTime), 1);
}

static void size_text(wchar_t *o, int n, DWORD b)
{
    if (b < 1024) _snwprintf(o, n, L"%luB", (unsigned long)b);
    else if (b < 1024 * 1024) _snwprintf(o, n, L"%luKB", (unsigned long)(b / 1024));
    else _snwprintf(o, n, L"%lu.%luMB", (unsigned long)(b / 1048576), (unsigned long)(b % 1048576 * 10 / 1048576));
}

static void set_conn(int c)
{
    EnterCriticalSection(&g_cs);
    if (g_conn != c) { g_conn = c; LeaveCriticalSection(&g_cs); post_upd(); return; }
    LeaveCriticalSection(&g_cs);
}

static DWORD WINAPI net_thread(LPVOID unused)
{
    WSADATA wd;
    char ip[32] = "";
    int fails = 0;
    DWORD lastOut = 0, lastHello = 0;
    (void)unused;
    WSAStartup(MAKEWORD(2, 2), &wd);
    for (;;) {
        int busy = 0;
        if (!ip[0]) {
            char me[32], man[32], last[32];
            EnterCriticalSection(&g_cs);
            strcpy(man, g_set.ip);
            strcpy(last, g_set.lastip);
            LeaveCriticalSection(&g_cs);
            if (!my_ip(me)) {
                set_conn(CN_NOWIFI);
                Sleep(2500);
                continue;
            }
            if (g_conn != CN_NONE) set_conn(CN_SEARCH);
            if (man[0] && hello(man)) strcpy(ip, man);
            else if (!man[0] && last[0] && hello(last)) strcpy(ip, last);
            else if (!man[0]) {
                char f[32];
                if (discover(f) && hello(f)) strcpy(ip, f);
            }
            if (ip[0]) {
                EnterCriticalSection(&g_cs);
                strcpy(g_pcIp, ip);
                if (strcmp(g_set.lastip, ip)) { strcpy(g_set.lastip, ip); LeaveCriticalSection(&g_cs); save_settings(); }
                else LeaveCriticalSection(&g_cs);
                set_conn(CN_OK);
                fails = 0;
                lastHello = GetTickCount();
                log_add(0, 1, L"PC 에 연결됨");
            } else {
                set_conn(CN_NONE);
                for (fails = 0; fails < 30 && !g_wake; fails++) Sleep(100);
                g_wake = 0;
                continue;
            }
        }

        /* 1) 골라서 보낼 파일 */
        {
            wchar_t *p = NULL;
            EnterCriticalSection(&g_cs);
            if (g_mqN > 0) p = g_mq[0];
            LeaveCriticalSection(&g_cs);
            if (p) {
                int r = upload(ip, p);
                wchar_t m[100], sz[16];
                WIN32_FIND_DATAW fd;
                HANDLE fh = FindFirstFileW(p, &fd);
                if (fh != INVALID_HANDLE_VALUE) FindClose(fh);
                if (r == 0) { ip[0] = 0; set_conn(CN_SEARCH); continue; }
                size_text(sz, 16, fh != INVALID_HANDLE_VALUE ? fd.nFileSizeLow : 0);
                _snwprintf(m, 100, r > 0 ? L"%s (%s)" : L"못 읽음: %s", base_name(p), sz);
                log_add(1, r > 0, m);
                if (r > 0) { mark_path_sent(p); EnterCriticalSection(&g_cs); g_nSent++; LeaveCriticalSection(&g_cs); }
                EnterCriticalSection(&g_cs);
                if (g_mqN > 0 && g_mq[0] == p) { memmove(g_mq, g_mq + 1, sizeof(wchar_t *) * (g_mqN - 1)); g_mqN--; }
                LeaveCriticalSection(&g_cs);
                free(p);
                continue;
            }
        }

        /* 2) 자동 보내기 */
        if (g_set.autosend) {
            wchar_t p[MAX_PATH];
            int waiting = 0;
            if (scan_watch(p, &waiting)) {
                int r = upload(ip, p);
                wchar_t m[100], sz[16];
                WIN32_FIND_DATAW fd;
                HANDLE fh = FindFirstFileW(p, &fd);
                if (fh != INVALID_HANDLE_VALUE) FindClose(fh);
                if (r == 0) { ip[0] = 0; set_conn(CN_SEARCH); continue; }
                mark_path_sent(p);
                size_text(sz, 16, fh != INVALID_HANDLE_VALUE ? fd.nFileSizeLow : 0);
                _snwprintf(m, 100, r > 0 ? L"%s (%s)" : L"못 읽음: %s", base_name(p), sz);
                log_add(1, r > 0, m);
                if (r > 0) { EnterCriticalSection(&g_cs); g_nSent++; LeaveCriticalSection(&g_cs); }
                busy = 1;
                waiting--;
            }
            if (g_waitN != waiting) { g_waitN = waiting; post_upd(); }
        } else {
            g_baseline = 1;   /* 다시 켜면 그때부터 새로 찍은 것만 */
            if (g_waitN) { g_waitN = 0; post_upd(); }
        }
        if (busy) continue;

        /* 3) PC 에서 보낼 파일 있나 */
        if (GetTickCount() - lastOut > 2000) {
            char *b = (char *)malloc(32768);
            lastOut = GetTickCount();
            if (b && get_text(ip, "/out", b, 32768)) {
                char *line = b;
                lastHello = GetTickCount();
                fails = 0;
                while (line && *line) {
                    char *nl = strchr(line, '\n');
                    int id;
                    unsigned long sz;
                    char *t1, *t2;
                    if (nl) *nl = 0;
                    t1 = strchr(line, '\t');
                    t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
                    if (t1 && t2) {
                        wchar_t nm[MAX_PATH], m[100], szt[16];
                        int r;
                        id = atoi(line);
                        sz = strtoul(t1 + 1, NULL, 10);
                        if (!MultiByteToWideChar(CP_UTF8, 0, t2 + 1, -1, nm, MAX_PATH)) wcscpy(nm, L"file");
                        r = download(ip, id, nm, (DWORD)sz);
                        if (r == 0) { ip[0] = 0; set_conn(CN_SEARCH); break; }
                        size_text(szt, 16, (DWORD)sz);
                        _snwprintf(m, 100, r > 0 ? L"%s (%s)" : L"못 받음: %s", nm, szt);
                        log_add(2, r > 0, m);
                        if (r > 0) { EnterCriticalSection(&g_cs); g_nRecv++; LeaveCriticalSection(&g_cs); }
                        break;   /* 하나 받고 다시 처음부터 (보낼 파일 우선) */
                    }
                    line = nl ? nl + 1 : NULL;
                }
            } else if (++fails >= 2) {
                ip[0] = 0;
                set_conn(CN_SEARCH);
                log_add(0, 0, L"PC 연결 끊김 — 다시 찾는 중");
            }
            free(b);
            if (!ip[0]) continue;
        }
        (void)lastHello;
        {
            int i;
            for (i = 0; i < 10 && !g_wake; i++) Sleep(100);
            g_wake = 0;
        }
    }
    return 0;
}

#ifndef NET_TEST
/* ------------------------------------------------------------------ */
/* 화면                                                                */
/* ------------------------------------------------------------------ */
enum { SCR_MAIN, SCR_SET, SCR_BROWSE, SCR_IP };
static int g_scr = SCR_MAIN;
static int g_scroll, g_contentH, g_scroll0, g_downY, g_dragged;
static int g_down = -1;
static int g_listTop;   /* 스크롤 영역 시작 y */

typedef struct { RECT r; int id; } Hit;
static Hit g_hit[96];
static int g_hitN;

enum {
    B_AUTO = 1, B_PICK, B_SET, B_HIDE, B_QUIT, B_BACK, B_OPENRECV,
    B_S_WATCH, B_S_RECV, B_S_IP, B_S_ALL, B_S_CLEAR, B_S_WATCHAUTO, B_S_RECVAUTO, B_S_RETRY,
    B_B_UP, B_B_OK, B_B_CANCEL, B_I_SAVE, B_I_AUTO,
    B_ITEM = 1000
};

/* 탐색기 */
enum { BR_FILES, BR_WATCH, BR_RECV };
static int g_brMode;
static wchar_t g_bpath[MAX_PATH];
typedef struct { wchar_t name[MAX_PATH]; int dir; DWORD size; int sel; } BEnt;
static BEnt *g_be;
static int g_beN, g_selN;

static void redraw(void) { if (g_hwnd) InvalidateRect(g_hwnd, NULL, FALSE); }

static void hit_add(int x, int y, int w, int h, int id)
{
    if (g_hitN >= 96) return;
    g_hit[g_hitN].r.left = x; g_hit[g_hitN].r.top = y;
    g_hit[g_hitN].r.right = x + w; g_hit[g_hitN].r.bottom = y + h;
    g_hit[g_hitN].id = id;
    g_hitN++;
}
static int hit_at(int x, int y)
{
    int i;
    for (i = g_hitN - 1; i >= 0; i--)
        if (x >= g_hit[i].r.left && x < g_hit[i].r.right && y >= g_hit[i].r.top && y < g_hit[i].r.bottom) return g_hit[i].id;
    return -1;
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
/* 경로는 앞쪽을 줄여서 (끝 폴더 이름이 보이게) */
static void text_path(HFONT f, COLORREF c, int x, int y, int w, int h, const wchar_t *s)
{
    SIZE sz;
    const wchar_t *p = s;
    wchar_t buf[MAX_PATH + 2];
    SelectObject(g_dc, f);
    GetTextExtentPoint32W(g_dc, s, (int)wcslen(s), &sz);
    if (sz.cx <= w) { text(f, c, x, y, w, h, s, 0); return; }
    while (*p) {
        p++;
        buf[0] = 0x2026; wcscpy(buf + 1, p);
        GetTextExtentPoint32W(g_dc, buf, (int)wcslen(buf), &sz);
        if (sz.cx <= w) break;
    }
    text(f, c, x, y, w, h, buf, 0);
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
static void arrow_up(int cx, int cy, int s, COLORREF c)
{
    tri(cx, cy - s, cx - s, cy, cx + s, cy, c);
    fill(cx - s / 3, cy, s * 2 / 3 + 1, s, c);
}
static void arrow_down(int cx, int cy, int s, COLORREF c)
{
    tri(cx, cy + s, cx - s, cy, cx + s, cy, c);
    fill(cx - s / 3, cy - s, s * 2 / 3 + 1, s, c);
}
static void icon_folder(int x, int y, int w, int h, COLORREF c)
{
    rrect(x, y, w * 2 / 5, h / 3, S(1), c);
    rrect(x, y + h / 5, w, h * 4 / 5, S(2), c);
}
static void icon_file(int x, int y, int w, int h, COLORREF c)
{
    fill(x + w / 6, y, w * 2 / 3, h, c);
    fill(x + w / 6 + S(2), y + h / 4, w * 2 / 3 - S(4), S(1), C_CARD);
    fill(x + w / 6 + S(2), y + h / 2, w * 2 / 3 - S(4), S(1), C_CARD);
}

static void header(const wchar_t *title, int back)
{
    fill(0, 0, W, S(34), C_BG);
    hit_add(0, 0, W, S(34), 0);   /* 아래로 스크롤된 항목이 눌리지 않게 */
    if (back) {
        rrect(S(6), S(4), S(54), S(26), S(6), pressed(B_BACK, C_CARD));
        text(fBold, C_TEXT, S(6), S(4), S(54), S(26), L"‹ 뒤로", 1);
        hit_add(0, 0, S(64), S(34), B_BACK);
        text(fHead, C_TEXT, S(68), 0, W - S(76), S(34), title, 0);
    } else {
        text(fHead, C_TEXT, S(10), 0, W - S(60), S(34), title, 0);
        text(fSmall, C_DIM, W - S(60), 0, S(52), S(34), L"v" APP_VER, 2);
    }
}

static void draw_main(void)
{
    int x = S(8), w = W - S(16), y, conn, curDir, curPct, i, waitN, nS, nR, logN;
    wchar_t pcName[64], curName[MAX_PATH], line[200], watch[MAX_PATH], recv[MAX_PATH];
    char pcIp[32];
    LogE lg[LOGN];
    COLORREF dot;
    EnterCriticalSection(&g_cs);
    conn = g_conn; curDir = g_curDir; curPct = g_curPct; waitN = g_waitN; nS = g_nSent; nR = g_nRecv;
    wcscpy(pcName, g_pcName); strcpy(pcIp, g_pcIp); wcscpy(curName, g_curName);
    wcscpy(watch, g_watch); wcscpy(recv, g_recv);
    logN = g_logN; memcpy(lg, g_log, sizeof(LogE) * logN);
    LeaveCriticalSection(&g_cs);

    header(L"PC 주고받기", 0);
    y = S(36);
    /* 연결 상태 */
    rrect(x, y, w, S(54), S(10), C_CARD);
    dot = conn == CN_OK ? C_OK : conn == CN_NOWIFI || conn == CN_NONE ? C_BAD : C_WARN;
    circle(x + S(18), y + S(19), S(6), dot);
    if (conn == CN_OK) {
        _snwprintf(line, 200, L"PC 연결됨 · %s", pcName);
        text(fBold, C_TEXT, x + S(32), y + S(6), w - S(40), S(24), line, 0);
        _snwprintf(line, 200, L"%hs   보냄 %d · 받음 %d", pcIp, nS, nR);
        text(fSmall, C_SUB, x + S(32), y + S(28), w - S(40), S(20), line, 0);
    } else if (conn == CN_NOWIFI) {
        text(fBold, C_TEXT, x + S(32), y + S(6), w - S(40), S(24), L"와이파이 연결 안 됨", 0);
        text(fSmall, C_SUB, x + S(32), y + S(28), w - S(40), S(20), L"아이폰 핫스팟 등 와이파이에 먼저 연결하세요", 0);
    } else if (conn == CN_NONE) {
        text(fBold, C_TEXT, x + S(32), y + S(6), w - S(40), S(24), L"PC 를 못 찾음 (계속 찾는 중)", 0);
        text(fSmall, C_SUB, x + S(32), y + S(28), w - S(40), S(20), L"PC 에서 M480Share PC 를 켜고 같은 와이파이로", 0);
        hit_add(x, y, w, S(54), B_S_RETRY);
    } else {
        text(fBold, C_TEXT, x + S(32), y + S(6), w - S(40), S(24), L"PC 찾는 중…", 0);
        text(fSmall, C_SUB, x + S(32), y + S(28), w - S(40), S(20), L"같은 와이파이에 있는 PC 를 찾고 있습니다", 0);
    }
    y += S(58);

    /* 주고받는 중 */
    if (curDir) {
        rrect(x, y, w, S(40), S(10), C_CARD);
        if (curDir == 1) arrow_up(x + S(16), y + S(20), S(7), C_ACCENT);
        else arrow_down(x + S(16), y + S(20), S(7), C_OK);
        text(fNorm, C_TEXT, x + S(30), y + S(3), w - S(80), S(20), curName, 0);
        _snwprintf(line, 20, L"%d%%", curPct);
        text(fBold, C_SUB, x + w - S(52), y + S(3), S(44), S(20), line, 2);
        fill(x + S(30), y + S(26), w - S(40), S(5), C_SEP);
        fill(x + S(30), y + S(26), (w - S(40)) * curPct / 100, S(5), curDir == 1 ? C_ACCENT : C_OK);
        y += S(44);
    }

    /* 자동 보내기 */
    rrect(x, y, w, S(48), S(10), pressed(B_AUTO, C_CARD));
    text(fBold, C_TEXT, x + S(10), y + S(4), w - S(80), S(22), L"캡처 자동 보내기", 0);
    if (g_set.autosend && waitN > 0) _snwprintf(line, 200, L"대기 %d · %s", waitN, watch);
    else wcscpy(line, watch);
    text_path(fSmall, C_SUB, x + S(10), y + S(26), w - S(84), S(18), line);
    rrect(x + w - S(62), y + S(12), S(52), S(24), S(12), g_set.autosend ? C_OK : C_DIM);
    circle(g_set.autosend ? x + w - S(22) : x + w - S(50), y + S(24), S(9), C_TEXT);
    hit_add(x, y, w, S(48), B_AUTO);
    y += S(52);

    /* 버튼들 */
    {
        int bw = (w - S(6)) / 2;
        button(x, y, bw, S(36), B_PICK, L"파일 골라 보내기", C_ACCENT, C_TEXT);
        button(x + bw + S(6), y, w - bw - S(6), S(36), B_OPENRECV, L"받은 파일 보기", C_CARD, C_TEXT);
        y += S(40);
    }
    text_path(fSmall, C_DIM, x + S(4), y, w - S(8), S(16), recv);
    y += S(18);

    /* 기록 */
    {
        int bottom = H - S(40), ly = y + S(4);
        text(fSmall, C_SUB, x + S(4), ly, w, S(16), L"최근 기록", 0);
        ly += S(18);
        if (logN == 0) text(fSmall, C_DIM, x + S(4), ly, w, S(18), L"아직 없음", 0);
        for (i = logN - 1; i >= 0 && ly + S(20) <= bottom; i--) {
            COLORREF c = lg[i].ok ? C_TEXT : C_BAD;
            if (lg[i].dir == 1) arrow_up(x + S(10), ly + S(10), S(5), lg[i].ok ? C_ACCENT : C_BAD);
            else if (lg[i].dir == 2) arrow_down(x + S(10), ly + S(10), S(5), lg[i].ok ? C_OK : C_BAD);
            else { circle(x + S(10), ly + S(10), S(3), lg[i].ok ? C_SUB : C_BAD); c = C_SUB; }
            text(fSmall, C_DIM, x + S(20), ly, S(38), S(20), lg[i].t, 0);
            text(fSmall, c, x + S(58), ly, w - S(62), S(20), lg[i].s, 0);
            ly += S(20);
        }
    }

    /* 아래 줄 */
    {
        int bw = (w - S(12)) / 3, by = H - S(36);
        button(x, by, bw, S(32), B_SET, L"설정", C_CARD, C_TEXT);
        button(x + bw + S(6), by, bw, S(32), B_HIDE, L"숨기기", C_CARD, C_TEXT);
        button(x + 2 * (bw + S(6)), by, w - 2 * (bw + S(6)), S(32), B_QUIT, L"끝내기", C_CARD, C_SUB);
    }
}

static int set_row(int y, int id, const wchar_t *label, const wchar_t *val, int path)
{
    int x = S(8), w = W - S(16);
    rrect(x, y - g_scroll, w, S(48), S(10), pressed(id, C_CARD));
    text(fBold, C_TEXT, x + S(10), y - g_scroll + S(4), w - S(20), S(22), label, 0);
    if (path) text_path(fSmall, C_SUB, x + S(10), y - g_scroll + S(26), w - S(20), S(18), val);
    else text(fSmall, C_SUB, x + S(10), y - g_scroll + S(26), w - S(20), S(18), val, 0);
    hit_add(x, y - g_scroll, w, S(48), id);
    return y + S(52);
}

static void draw_settings(void)
{
    int y = S(38), x = S(8), w = W - S(16);
    wchar_t v[MAX_PATH + 40];
    EnterCriticalSection(&g_cs);
    _snwprintf(v, MAX_PATH + 40, L"%s%s", g_set.watch[0] ? L"" : L"(자동: M480Cap 저장 폴더) ", g_watch);
    LeaveCriticalSection(&g_cs);
    y = set_row(y, B_S_WATCH, L"자동 보내기 폴더 바꾸기", v, 1);
    if (g_set.watch[0]) y = set_row(y, B_S_WATCHAUTO, L"자동 보내기 폴더: 자동으로 되돌리기", L"M480Cap 에서 고른 저장 폴더를 따라감", 0);
    EnterCriticalSection(&g_cs);
    wcscpy(v, g_recv);
    LeaveCriticalSection(&g_cs);
    y = set_row(y, B_S_RECV, L"PC 에서 받은 파일 저장 폴더", v, 1);
    if (g_set.recv[0]) y = set_row(y, B_S_RECVAUTO, L"받는 폴더: 기본으로 되돌리기", L"저장 카드\\M480Share", 0);
    if (g_set.ip[0]) _snwprintf(v, 60, L"직접 입력: %hs", g_set.ip);
    else wcscpy(v, L"자동으로 찾기 (보통은 이대로)");
    y = set_row(y, B_S_IP, L"PC 주소", v, 0);
    y = set_row(y, B_S_ALL, L"폴더에 있는 것 전부 보내기", L"자동 보내기 폴더의 파일을 지금 모두 PC 로", 0);
    y = set_row(y, B_S_CLEAR, L"보낸 기록 지우기", L"이미 보낸 파일도 다시 보낼 수 있게 됨", 0);
    y += S(4);
    g_contentH = y + para(fSmall, C_DIM, x + S(4), y - g_scroll, w - S(8),
        L"캡처 자동 보내기를 켜면, 켠 다음에 새로 찍은 사진·영상만 PC 로 보냅니다. 녹화 영상은 녹화가 끝나 파일이 다 저장된 뒤 보냅니다.\n"
        L"PC 에는 M480Share_PC.exe 를 켜 두세요. 처음 켤 때 Windows 방화벽 창이 뜨면 '허용'을 누르세요.", 1) + S(12);
    header(L"설정", 1);
}

static void draw_browse(void)
{
    int x = S(8), w = W - S(16), y = S(64), i, rowH = S(34), barH = S(44);
    wchar_t s[80];
    g_listTop = S(64);
    for (i = 0; i < g_beN; i++) {
        int ry = y + i * rowH - g_scroll;
        if (ry + rowH < g_listTop || ry > H - barH) continue;
        if (g_be[i].sel) rrect(x, ry + S(1), w, rowH - S(2), S(6), C_SEL);
        else if (g_down == B_ITEM + i && !g_dragged) rrect(x, ry + S(1), w, rowH - S(2), S(6), C_PRESS);
        if (g_be[i].dir) icon_folder(x + S(6), ry + S(10), S(18), S(14), C_WARN);
        else icon_file(x + S(6), ry + S(8), S(18), S(18), g_be[i].sel ? C_TEXT : C_SUB);
        if (g_be[i].dir) text(fNorm, C_TEXT, x + S(30), ry, w - S(36), rowH, g_be[i].name, 0);
        else {
            size_text(s, 20, g_be[i].size);
            text(fNorm, C_TEXT, x + S(30), ry, w - S(100), rowH, g_be[i].name, 0);
            text(fSmall, C_SUB, x + w - S(68), ry, S(62), rowH, s, 2);
        }
        hit_add(x, ry, w, rowH, B_ITEM + i);
        fill(x + S(30), ry + rowH - 1, w - S(30), 1, C_SEP);
    }
    if (g_beN == 0) text(fNorm, C_DIM, x, y, w, S(30), L"(비어 있음)", 1);
    g_contentH = g_listTop + g_beN * rowH + barH + S(8);

    /* 위 */
    fill(0, S(34), W, S(30), C_BG);
    hit_add(0, S(34), W, S(30), 0);
    header(g_brMode == BR_FILES ? L"보낼 파일 고르기" : g_brMode == BR_WATCH ? L"자동 보내기 폴더 고르기" : L"받는 폴더 고르기", 1);
    if (g_bpath[0]) {
        rrect(x, S(36), S(52), S(24), S(6), pressed(B_B_UP, C_CARD));
        text(fBold, C_TEXT, x, S(36), S(52), S(24), L"↑ 위로", 1);
        hit_add(x, S(34), S(60), S(30), B_B_UP);
    }
    text_path(fSmall, C_SUB, x + S(60), S(34), w - S(60), S(30), g_bpath[0] ? g_bpath : L"\\ (맨 위)");

    /* 아래 */
    fill(0, H - barH, W, barH, C_BG);
    fill(0, H - barH, W, 1, C_SEP);
    hit_add(0, H - barH, W, barH, 0);
    {
        int bw = (w - S(6)) * 3 / 5;
        if (g_brMode == BR_FILES) {
            _snwprintf(s, 80, g_selN ? L"보내기 (%d개)" : L"파일을 누르세요", g_selN);
            button(x, H - barH + S(6), bw, S(32), B_B_OK, s, g_selN ? C_ACCENT : C_CARD, g_selN ? C_TEXT : C_DIM);
        } else {
            button(x, H - barH + S(6), bw, S(32), B_B_OK, g_bpath[0] ? L"이 폴더로 정하기" : L"폴더를 여세요",
                   g_bpath[0] ? C_ACCENT : C_CARD, g_bpath[0] ? C_TEXT : C_DIM);
        }
        button(x + bw + S(6), H - barH + S(6), w - bw - S(6), S(32), B_B_CANCEL, L"취소", C_CARD, C_TEXT);
    }
}

static void draw_ip(void)
{
    int x = S(8), w = W - S(16), y = S(40);
    header(L"PC 주소", 1);
    para(fNorm, C_SUB, x + S(4), y, w - S(8),
         L"보통은 자동으로 찾습니다. 못 찾을 때만 PC 창 위쪽에 나오는 주소(예: 172.20.10.3)를 넣으세요.", 1);
    y += S(92);
    /* 편집칸 자리 (S(30)) */
    y += S(38);
    {
        int bw = (w - S(6)) / 2;
        button(x, y, bw, S(36), B_I_SAVE, L"저장", C_ACCENT, C_TEXT);
        button(x + bw + S(6), y, w - bw - S(6), S(36), B_I_AUTO, L"자동으로 찾기", C_CARD, C_TEXT);
    }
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
    else if (g_scr == SCR_BROWSE) draw_browse();
    else draw_ip();
    BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, ob);
    DeleteObject(bmp);
    DeleteDC(mem);
}

/* ------------------------------------------------------------------ */
/* 탐색기                                                              */
/* ------------------------------------------------------------------ */
static int be_cmp(const void *a, const void *b)
{
    const BEnt *x = (const BEnt *)a, *y = (const BEnt *)b;
    if (x->dir != y->dir) return y->dir - x->dir;
    if (!x->dir) return _wcsicmp(y->name, x->name);   /* 파일은 이름 거꾸로 = 최근 캡처가 위 */
    return _wcsicmp(x->name, y->name);
}
static void browse_load(void)
{
    wchar_t pat[MAX_PATH + 4];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int cap = 64;
    free(g_be);
    g_be = (BEnt *)malloc(sizeof(BEnt) * cap);
    g_beN = 0; g_selN = 0; g_scroll = 0;
    _snwprintf(pat, MAX_PATH + 4, L"%s\\*", g_bpath);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            int d = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            if (!d && g_brMode != BR_FILES) continue;
            if (g_beN >= 2000) break;
            if (g_beN >= cap) {
                BEnt *n = (BEnt *)realloc(g_be, sizeof(BEnt) * cap * 2);
                if (!n) break;
                g_be = n; cap *= 2;
            }
            wcsncpy(g_be[g_beN].name, fd.cFileName, MAX_PATH - 1);
            g_be[g_beN].name[MAX_PATH - 1] = 0;
            g_be[g_beN].dir = d;
            g_be[g_beN].size = fd.nFileSizeLow;
            g_be[g_beN].sel = 0;
            g_beN++;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (g_beN > 1) qsort(g_be, g_beN, sizeof(BEnt), be_cmp);
}

static void go(int scr);

static void browse_open(int mode, const wchar_t *start)
{
    g_brMode = mode;
    if (start && start[0] && is_dir(start)) wcscpy(g_bpath, start);
    else g_bpath[0] = 0;
    go(SCR_BROWSE);
    browse_load();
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

static void edit_show(int on)
{
    if (on) {
        wchar_t w[32];
        if (!g_edit) {
            g_edit = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_BORDER | ES_AUTOHSCROLL, 0, 0, 10, 10, g_hwnd, (HMENU)50, g_inst, NULL);
            SendMessageW(g_edit, WM_SETFONT, (WPARAM)fHead, TRUE);
        }
        MoveWindow(g_edit, S(12), S(40) + S(96), W - S(24), S(30), TRUE);
        _snwprintf(w, 32, L"%hs", g_set.ip);
        SetWindowTextW(g_edit, w);
        ShowWindow(g_edit, SW_SHOW);
        SetFocus(g_edit);
        sip_button(0);
    } else if (g_edit) {
        ShowWindow(g_edit, SW_HIDE);
        SetFocus(g_hwnd);
        sip_button(1);
    }
}

static void go(int scr)
{
    if (g_scr == SCR_IP && scr != SCR_IP) edit_show(0);
    g_scr = scr;
    g_scroll = 0;
    if (scr == SCR_IP) edit_show(1);
    redraw();
}

static void show_main(void)
{
    ShowWindow(g_hwnd, SW_SHOW);
    SetForegroundWindow(g_hwnd);
    redraw();
}
static void hide_me(void)
{
    if (g_scr != SCR_MAIN) go(SCR_MAIN);
    sip_button(0);
    ShowWindow(g_hwnd, SW_HIDE);
}

static void queue_files(wchar_t **paths, int n)
{
    int i;
    EnterCriticalSection(&g_cs);
    for (i = 0; i < n; i++) {
        if (g_mqN < MQ) g_mq[g_mqN++] = paths[i];
        else free(paths[i]);
    }
    LeaveCriticalSection(&g_cs);
    g_wake = 1;
}

static void send_all_in_watch(void)
{
    wchar_t pat[MAX_PATH + 4], dir[MAX_PATH], *list[MQ];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0;
    EnterCriticalSection(&g_cs);
    wcscpy(dir, g_watch);
    LeaveCriticalSection(&g_cs);
    _snwprintf(pat, MAX_PATH + 4, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || skip_name(fd.cFileName)) continue;
            if (n >= MQ) break;
            list[n] = (wchar_t *)malloc(MAX_PATH * sizeof(wchar_t));
            _snwprintf(list[n], MAX_PATH, L"%s\\%s", dir, fd.cFileName);
            n++;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    queue_files(list, n);
    {
        wchar_t m[60];
        _snwprintf(m, 60, L"%d개 보낼 목록에 넣음", n);
        log_add(0, 1, m);
    }
}

static void open_recv(void)
{
    PROCESS_INFORMATION pi;
    wchar_t d[MAX_PATH + 4];
    EnterCriticalSection(&g_cs);
    _snwprintf(d, MAX_PATH + 4, L"\"%s\"", g_recv);
    LeaveCriticalSection(&g_cs);
    if (CreateProcessW(L"\\Windows\\fexplore.exe", d, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

static void quit_app(void)
{
    sip_button(0);
    DestroyWindow(g_hwnd);
}

static void act(int id)
{
    if (id >= B_ITEM && g_scr == SCR_BROWSE) {
        int i = id - B_ITEM;
        if (i < 0 || i >= g_beN) return;
        if (g_be[i].dir) {
            wchar_t np[MAX_PATH];
            _snwprintf(np, MAX_PATH, L"%s\\%s", g_bpath, g_be[i].name);
            wcscpy(g_bpath, np);
            browse_load();
        } else if (g_brMode == BR_FILES) {
            g_be[i].sel = !g_be[i].sel;
            g_selN += g_be[i].sel ? 1 : -1;
        }
        redraw();
        return;
    }
    switch (id) {
    case B_AUTO:
        EnterCriticalSection(&g_cs);
        g_set.autosend = !g_set.autosend;
        if (g_set.autosend) g_baseline = 1;
        LeaveCriticalSection(&g_cs);
        save_settings();
        g_wake = 1;
        log_add(0, 1, g_set.autosend ? L"자동 보내기 켬 (지금부터 찍는 것)" : L"자동 보내기 끔");
        break;
    case B_PICK: {
        wchar_t st[MAX_PATH];
        EnterCriticalSection(&g_cs);
        wcscpy(st, g_watch);
        LeaveCriticalSection(&g_cs);
        browse_open(BR_FILES, st);
        break;
    }
    case B_OPENRECV: open_recv(); break;
    case B_SET: go(SCR_SET); break;
    case B_HIDE: hide_me(); break;
    case B_QUIT: quit_app(); break;
    case B_BACK:
        if (g_scr == SCR_BROWSE) go(g_brMode == BR_FILES ? SCR_MAIN : SCR_SET);
        else if (g_scr == SCR_IP) go(SCR_SET);
        else go(SCR_MAIN);
        break;
    case B_S_RETRY: g_wake = 1; break;
    case B_S_WATCH: browse_open(BR_WATCH, g_watch); break;
    case B_S_RECV: browse_open(BR_RECV, g_recv); break;
    case B_S_WATCHAUTO:
        g_set.watch[0] = 0; save_settings(); resolve_dirs(); g_baseline = 1; redraw(); break;
    case B_S_RECVAUTO:
        g_set.recv[0] = 0; save_settings(); resolve_dirs(); redraw(); break;
    case B_S_IP: go(SCR_IP); break;
    case B_S_ALL: send_all_in_watch(); go(SCR_MAIN); break;
    case B_S_CLEAR:
        EnterCriticalSection(&g_cs);
        sent_clear();
        g_baseline = 1;   /* 지금 있는 것은 다시 보내지 않음, 필요하면 '전부 보내기' */
        LeaveCriticalSection(&g_cs);
        log_add(0, 1, L"보낸 기록 지움");
        go(SCR_MAIN);
        break;
    case B_B_UP: {
        wchar_t *s = wcsrchr(g_bpath, L'\\');
        if (s) *s = 0; else g_bpath[0] = 0;
        browse_load();
        redraw();
        break;
    }
    case B_B_CANCEL: go(g_brMode == BR_FILES ? SCR_MAIN : SCR_SET); break;
    case B_B_OK:
        if (g_brMode == BR_FILES) {
            wchar_t *list[MQ];
            int i, n = 0;
            if (!g_selN) break;
            for (i = 0; i < g_beN && n < MQ; i++) if (g_be[i].sel) {
                list[n] = (wchar_t *)malloc(MAX_PATH * sizeof(wchar_t));
                _snwprintf(list[n], MAX_PATH, L"%s\\%s", g_bpath, g_be[i].name);
                n++;
            }
            queue_files(list, n);
            {
                wchar_t m[60];
                _snwprintf(m, 60, L"%d개 보낼 목록에 넣음", n);
                log_add(0, 1, m);
            }
            go(SCR_MAIN);
        } else if (g_bpath[0]) {
            EnterCriticalSection(&g_cs);
            if (g_brMode == BR_WATCH) wcscpy(g_set.watch, g_bpath); else wcscpy(g_set.recv, g_bpath);
            LeaveCriticalSection(&g_cs);
            save_settings();
            resolve_dirs();
            if (g_brMode == BR_WATCH) g_baseline = 1;
            go(SCR_SET);
        }
        break;
    case B_I_SAVE: {
        wchar_t w[32];
        char a[32];
        int i, ok = 1, dots = 0;
        GetWindowTextW(g_edit, w, 32);
        for (i = 0; w[i] && i < 31; i++) {
            if (w[i] == L'.') dots++;
            else if (w[i] < L'0' || w[i] > L'9') ok = 0;
            a[i] = (char)w[i];
        }
        a[i] = 0;
        if (a[0] && (!ok || dots != 3)) { MessageBoxW(g_hwnd, L"숫자와 점으로 된 주소를 넣으세요.\n예) 172.20.10.3", APP_TITLE, MB_OK); break; }
        EnterCriticalSection(&g_cs);
        strcpy(g_set.ip, a);
        LeaveCriticalSection(&g_cs);
        save_settings();
        g_wake = 1;
        go(SCR_SET);
        break;
    }
    case B_I_AUTO:
        EnterCriticalSection(&g_cs);
        g_set.ip[0] = 0;
        LeaveCriticalSection(&g_cs);
        save_settings();
        g_wake = 1;
        go(SCR_SET);
        break;
    }
    redraw();
}

static int scrollable(void) { return g_scr == SCR_SET || g_scr == SCR_BROWSE; }
static void clamp_scroll(void)
{
    int mx = g_contentH - H;
    if (g_scroll > mx) g_scroll = mx;
    if (g_scroll < 0) g_scroll = 0;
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
        if (g_scr == SCR_IP && g_edit) MoveWindow(g_edit, S(12), S(40) + S(96), W - S(24), S(30), TRUE);
        redraw();
        return 0;
    case WM_NETUPD:
        if (IsWindowVisible(hwnd) && g_scr == SCR_MAIN) redraw();
        return 0;
    case WM_SHOWME:
        show_main();
        return 0;
    case WM_TIMER:
        if (wp == T_SIP) { KillTimer(hwnd, T_SIP); if (GetForegroundWindow() == hwnd && g_scr != SCR_IP) sip_button(1); }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) { if (g_scr != SCR_IP) sip_button(1); SetTimer(hwnd, T_SIP, 300, NULL); redraw(); }
        else sip_button(0);
        break;
    case WM_LBUTTONDOWN:
        g_down = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        g_downY = (short)HIWORD(lp);
        g_scroll0 = g_scroll;
        g_dragged = 0;
        SetCapture(hwnd);
        redraw();
        return 0;
    case WM_MOUSEMOVE:
        if (GetCapture() == hwnd && scrollable()) {
            int dy = (short)HIWORD(lp) - g_downY;
            if (dy > S(6) || dy < -S(6)) g_dragged = 1;
            if (g_dragged) { g_scroll = g_scroll0 - dy; clamp_scroll(); redraw(); }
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
        case VK_TSOFT1: if (g_scr == SCR_MAIN) act(B_PICK); else act(B_BACK); break;
        case VK_TSOFT2: act(B_HIDE); break;
        case VK_ESCAPE: case VK_BACK:
            if (g_scr == SCR_MAIN) act(B_HIDE); else act(B_BACK);
            break;
        case VK_UP: if (scrollable()) { g_scroll -= S(40); clamp_scroll(); redraw(); } break;
        case VK_DOWN: if (scrollable()) { g_scroll += S(40); clamp_scroll(); redraw(); } break;
        case VK_RETURN: if (g_scr == SCR_IP) act(B_I_SAVE); break;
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
    HANDLE th;
    (void)hPrev; (void)cmd;

    prev = FindWindowW(APP_CLASS, NULL);
    if (prev) { PostMessageW(prev, WM_SHOWME, 0, 0); return 0; }
    g_inst = hInst;
    InitializeCriticalSection(&g_cs);

    GetModuleFileNameW(NULL, g_exeDir, MAX_PATH);
    slash = wcsrchr(g_exeDir, L'\\');
    if (slash) slash[1] = 0; else wcscpy(g_exeDir, L"\\");
    _snwprintf(g_iniPath, MAX_PATH, L"%sM480Share.ini", g_exeDir);
    _snwprintf(g_sentPath, MAX_PATH, L"%sM480Share_sent.dat", g_exeDir);
    load_settings();
    resolve_dirs();
    sent_load();
    g_baseline = g_set.autosend ? 0 : 1;   /* 꺼 둔 사이 찍은 건 안 보냄, 켜 둔 상태면 이어서 */
    if (GetFileAttributesW(g_sentPath) == 0xFFFFFFFF) g_baseline = 1;   /* 처음 실행 */

    sdc = GetDC(NULL);
    g_scale = GetDeviceCaps(sdc, LOGPIXELSY) >= 150 ? 2 : 1;
    ReleaseDC(NULL, sdc);
#ifdef PREVIEW_SCALE
    g_scale = PREVIEW_SCALE;
#endif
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

#ifdef PREVIEW_SCR
    if (PREVIEW_SCR == 1) {
        g_conn = CN_OK; wcscpy(g_pcName, L"DESKTOP-M480"); strcpy(g_pcIp, "172.20.10.3");
        g_nSent = 12; g_nRecv = 1; g_curDir = 1; g_curPct = 63; wcscpy(g_curName, L"rec_20261201_011520.avi");
        log_add(0, 1, L"PC 에 연결됨");
        log_add(1, 1, L"shot_20261201_011203.png (84KB)");
        log_add(1, 1, L"shot_20261201_011347.png (91KB)");
        log_add(2, 1, L"M480Emu.cab (1.2MB)");
    }
    if (PREVIEW_SCR == 2) g_scr = SCR_SET;
#endif
    th = CreateThread(NULL, 0, net_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);

    ShowWindow(g_hwnd, show ? show : SW_SHOW);
    UpdateWindow(g_hwnd);

    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
#endif /* NET_TEST */
