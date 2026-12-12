/*
 * M480 롬 도구 (PC, 윈도우 11) - SCH-M480 순정 롬 백업 받기·검사·나누기 + 롬 설치 준비
 *
 *  [순정 롬 백업] M480 의 'M480 롬 백업'(M480Rom) 앱이 와이파이로 보내는 백업을 받아
 *                 문서\M480RomTool\백업\날짜_시각 폴더에 저장하고 MD5 로 검사
 *                 (메모리카드 리더로 옮긴 폴더에서 가져오기도 됨)
 *  [백업 목록]   검사 다시 하기, 파티션별 PartNN.raw 로 나누기(롬 부엌용), 폴더 열기
 *  [롬 설치]     설치할 롬 파일 고르기·분석(크기·MD5·형식), USB 로 M480 찾기, 진단 정보 저장
 *                실제 쓰기는 M480 다운로드 모드 통신 방식을 확인한 뒤 열림 (지금은 잠겨 있음)
 *
 * 통신: TCP 48490 (HTTP, /hello /up) / UDP 48491 (찾기 "M480ROM?" → "M480ROM!")
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <setupapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <wchar.h>
#include "../src/md5.h"

#define APP_TITLE L"M480 롬 도구"
#define APP_VER   L"0.1"
#define TCP_PORT 48490
#define UDP_PORT 48491

#define WM_LOG     (WM_APP + 1)    /* lParam = wchar_t* (free) */
#define WM_STAT    (WM_APP + 2)    /* lParam = wchar_t* (free), wParam = 진행률(0~1000, -1 그대로) */
#define WM_REFRESH (WM_APP + 3)
#define WM_FILEINFO (WM_APP + 4)   /* lParam = wchar_t* (free) */

enum {
    ID_TAB = 100,
    ID_B_IMPORT = 200, ID_B_OPENDATA, ID_B_LOG,
    ID_L_LIST = 300, ID_B_VERIFY, ID_B_SPLIT, ID_B_OPENSET, ID_B_RELOAD, ID_S_DETAIL,
    ID_E_ROM = 400, ID_B_BROWSE, ID_S_ROMINFO, ID_B_USB, ID_L_USB, ID_B_DIAG, ID_B_INSTALL, ID_S_WARN, ID_S_LOCK, ID_S_PART
};

static HWND g_hwnd, hTab, hTitle, hNet;
static HWND hInstr, hStat, hProg, hLog, hImport, hOpenData;                 /* 탭 0 */
static HWND hList, hVerify, hSplit, hOpenSet, hReload, hDetail;             /* 탭 1 */
static HWND hWarn, hRomLab, hRom, hBrowse, hRomInfo, hPart, hUsb, hUsbList, hDiag, hInstall, hLock; /* 탭 2 */
static HFONT g_font, g_fontBig, g_fontBold;
static int g_dpi = 96;
#define D(x) MulDiv((x), g_dpi, 96)
static wchar_t g_data[MAX_PATH], g_pcname[64];
static CRITICAL_SECTION g_cs;
static volatile LONG g_lastSeen;
static wchar_t g_devIp[32];
static volatile LONG g_jobs;     /* 돌고 있는 검사·나누기 작업 수 */

/* ------------------------------------------------------------------ */
/* 도우미                                                              */
/* ------------------------------------------------------------------ */
static wchar_t *wdup(const wchar_t *s) { size_t n = wcslen(s) + 1; wchar_t *d = malloc(n * sizeof(wchar_t)); memcpy(d, s, n * sizeof(wchar_t)); return d; }
static void plog(const wchar_t *fmt, ...)
{
    wchar_t b[600], t[640];
    SYSTEMTIME st;
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(b, 599, fmt, ap);
    va_end(ap);
    b[599] = 0;
    GetLocalTime(&st);
    _snwprintf(t, 640, L"%02d:%02d:%02d  %s", st.wHour, st.wMinute, st.wSecond, b);
    PostMessageW(g_hwnd, WM_LOG, 0, (LPARAM)wdup(t));
}
static void statf(int pct, const wchar_t *fmt, ...)
{
    wchar_t b[400];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(b, 399, fmt, ap);
    va_end(ap);
    b[399] = 0;
    PostMessageW(g_hwnd, WM_STAT, (WPARAM)pct, (LPARAM)wdup(b));
}
static void size_text(wchar_t *o, int n, unsigned long long b)
{
    if (b >= 1024ull * 1024 * 1024) _snwprintf(o, n, L"%.2f GB", b / 1073741824.0);
    else if (b >= 1024 * 1024) _snwprintf(o, n, L"%.1f MB", b / 1048576.0);
    else if (b >= 1024) _snwprintf(o, n, L"%.0f KB", b / 1024.0);
    else _snwprintf(o, n, L"%llu B", b);
}
static int file_exists(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static unsigned long long file_size(const wchar_t *p)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &a)) return 0;
    return ((unsigned long long)a.nFileSizeHigh << 32) | a.nFileSizeLow;
}
static void open_folder(const wchar_t *p) { ShellExecuteW(NULL, L"open", p, NULL, NULL, SW_SHOWNORMAL); }

/* 파일 MD5 (진행률 표시) */
static int file_md5(const wchar_t *p, char hex[33], const wchar_t *label)
{
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    unsigned long long all, done = 0;
    unsigned char *buf, dg[16];
    DWORD rd, t = 0;
    Md5 m;
    int i;
    if (f == INVALID_HANDLE_VALUE) return 0;
    all = file_size(p);
    buf = malloc(1 << 20);
    md5_init(&m);
    while (buf && ReadFile(f, buf, 1 << 20, &rd, NULL) && rd > 0) {
        md5_update(&m, buf, rd);
        done += rd;
        if (label && GetTickCount() - t > 250) {
            t = GetTickCount();
            statf((int)(done * 1000 / (all ? all : 1)), L"%s 검사 중… %d%%", label, (int)(done * 100 / (all ? all : 1)));
        }
    }
    free(buf);
    CloseHandle(f);
    md5_final(&m, dg);
    for (i = 0; i < 16; i++) sprintf(hex + i * 2, "%02x", dg[i]);
    hex[32] = 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* 백업 검사 / 나누기                                                    */
/* ------------------------------------------------------------------ */
/* 결과를 set\검사결과.txt 에 적음. 1 = 모두 맞음 */
static int verify_set(const wchar_t *set)
{
    wchar_t dir[MAX_PATH], p[MAX_PATH], wname[MAX_PATH];
    char *txt, *line, *ctx = NULL;
    HANDLE f;
    DWORD sz, rd;
    int ok = 1, n = 0;
    _snwprintf(dir, MAX_PATH, L"%s\\%s", g_data, set);
    _snwprintf(p, MAX_PATH, L"%s\\md5.txt", dir);
    f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { plog(L"[%s] md5.txt 가 없어 검사할 수 없습니다", set); return 0; }
    sz = GetFileSize(f, NULL);
    txt = calloc(1, sz + 1);
    ReadFile(f, txt, sz, &rd, NULL);
    CloseHandle(f);
    for (line = strtok_s(txt, "\r\n", &ctx); line; line = strtok_s(NULL, "\r\n", &ctx)) {
        char want[33], name[MAX_PATH], got[33];
        if (sscanf(line, "%32s %259s", want, name) != 2) continue;
        MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, MAX_PATH);
        _snwprintf(p, MAX_PATH, L"%s\\%s", dir, wname);
        n++;
        if (!file_exists(p)) { ok = 0; plog(L"[%s] %s 파일이 없습니다", set, wname); continue; }
        if (!file_md5(p, got, wname)) { ok = 0; continue; }
        if (_stricmp(got, want)) { ok = 0; plog(L"[%s] %s 가 망가졌습니다 (MD5 다름) — 다시 받으세요", set, wname); }
        else plog(L"[%s] %s 검사 통과", set, wname);
    }
    free(txt);
    if (!n) ok = 0;
    _snwprintf(p, MAX_PATH, L"%s\\검사결과.txt", dir);
    f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        const char *s = ok ? "OK\r\n" : "FAIL\r\n";
        WriteFile(f, s, (DWORD)strlen(s), &rd, NULL);
        CloseHandle(f);
    }
    statf(ok ? 1000 : 0, ok ? L"[통과] 백업 검사 통과: %s — 안전하게 보관하세요" : L"[실패] 백업 검사 실패: %s — 다시 받으세요", set);
    PostMessageW(g_hwnd, WM_REFRESH, 0, 0);
    return ok;
}

/* info.txt 의 part= 줄로 PartNN.raw 만들기 */
static int split_set(const wchar_t *set)
{
    wchar_t dir[MAX_PATH], p[MAX_PATH], img[MAX_PATH];
    char *txt, *line, *ctx = NULL;
    HANDLE f;
    DWORD sz, rd;
    unsigned bps = 512;
    int made = 0;
    _snwprintf(dir, MAX_PATH, L"%s\\%s", g_data, set);
    _snwprintf(p, MAX_PATH, L"%s\\info.txt", dir);
    f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { plog(L"[%s] info.txt 가 없습니다", set); return 0; }
    sz = GetFileSize(f, NULL);
    txt = calloc(1, sz + 1);
    ReadFile(f, txt, sz, &rd, NULL);
    CloseHandle(f);
    img[0] = 0;
    for (line = strtok_s(txt, "\r\n", &ctx); line; line = strtok_s(NULL, "\r\n", &ctx)) {
        unsigned secs, b, k, type, start, count;
        char disk[16], file[64];
        if (sscanf(line, "disk=%15s file=%63s sectors=%u bps=%u", disk, file, &secs, &b) == 4) {
            bps = b;
            _snwprintf(img, MAX_PATH, L"%s\\%hs", dir, file);
        } else if (sscanf(line, "part=%u type=0x%x start=%u count=%u", &k, &type, &start, &count) == 4 && img[0]) {
            HANDLE in, out;
            LARGE_INTEGER pos;
            unsigned long long left = (unsigned long long)count * bps, all = left;
            unsigned char *buf = malloc(1 << 20);
            DWORD t = 0;
            _snwprintf(p, MAX_PATH, L"%s\\Part%02u.raw", dir, k);
            in = CreateFileW(img, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            out = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
            if (in == INVALID_HANDLE_VALUE || out == INVALID_HANDLE_VALUE || !buf) {
                if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
                if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
                free(buf);
                plog(L"[%s] Part%02u.raw 를 만들 수 없습니다", set, k);
                continue;
            }
            pos.QuadPart = (long long)start * bps;
            SetFilePointerEx(in, pos, NULL, FILE_BEGIN);
            while (left > 0) {
                DWORD want = left > (1 << 20) ? (1 << 20) : (DWORD)left, wr;
                if (!ReadFile(in, buf, want, &rd, NULL) || rd == 0) break;
                WriteFile(out, buf, rd, &wr, NULL);
                left -= rd;
                if (GetTickCount() - t > 250) {
                    t = GetTickCount();
                    statf((int)((all - left) * 1000 / (all ? all : 1)), L"Part%02u.raw 만드는 중…", k);
                }
            }
            CloseHandle(in);
            CloseHandle(out);
            free(buf);
            plog(L"[%s] Part%02u.raw 만듦 (종류 0x%02X, %u 섹터)%s", set, k, type, count, left ? L" — 이미지보다 짧음!" : L"");
            made++;
        }
    }
    free(txt);
    statf(made ? 1000 : 0, made ? L"파티션 %d개로 나눴습니다 (롬 부엌에서 씀)" : L"나눌 파티션 정보가 없습니다", made);
    return made;
}

typedef struct { int kind; wchar_t set[MAX_PATH]; wchar_t src[MAX_PATH]; } Job;   /* kind 0 검사 1 나누기 2 가져오기+검사 */

static DWORD WINAPI job_thread(LPVOID p)
{
    Job *j = (Job *)p;
    if (j->kind == 2) {
        wchar_t pat[MAX_PATH], from[MAX_PATH], to[MAX_PATH], dir[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        int n = 0;
        _snwprintf(dir, MAX_PATH, L"%s\\%s", g_data, j->set);
        CreateDirectoryW(dir, NULL);
        _snwprintf(pat, MAX_PATH, L"%s\\*", j->src);
        h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                _snwprintf(from, MAX_PATH, L"%s\\%s", j->src, fd.cFileName);
                _snwprintf(to, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
                statf(-1, L"복사 중: %s", fd.cFileName);
                if (CopyFileW(from, to, FALSE)) n++;
                else plog(L"복사 실패: %s", fd.cFileName);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        plog(L"[%s] 파일 %d개 가져옴", j->set, n);
        verify_set(j->set);
    } else if (j->kind == 0) {
        verify_set(j->set);
    } else {
        split_set(j->set);
    }
    free(j);
    InterlockedDecrement(&g_jobs);
    PostMessageW(g_hwnd, WM_REFRESH, 0, 0);
    return 0;
}
static void start_job(int kind, const wchar_t *set, const wchar_t *src)
{
    Job *j = calloc(1, sizeof(Job));
    HANDLE t;
    j->kind = kind;
    wcsncpy(j->set, set, MAX_PATH - 1);
    if (src) wcsncpy(j->src, src, MAX_PATH - 1);
    InterlockedIncrement(&g_jobs);
    t = CreateThread(NULL, 0, job_thread, j, 0, NULL);
    if (t) CloseHandle(t); else { free(j); InterlockedDecrement(&g_jobs); }
}

/* ------------------------------------------------------------------ */
/* 네트워크 (M480 → PC)                                                 */
/* ------------------------------------------------------------------ */
static int send_all(SOCKET s, const char *b, int n)
{
    while (n > 0) { int k = send(s, b, n, 0); if (k <= 0) return 0; b += k; n -= k; }
    return 1;
}
static void reply_text(SOCKET s, int code, const char *body)
{
    char h[256];
    sprintf(h, "HTTP/1.0 %d %s\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %d\r\nConnection: close\r\n\r\n",
            code, code == 200 ? "OK" : "ERR", (int)strlen(body));
    send_all(s, h, (int)strlen(h));
    send_all(s, body, (int)strlen(body));
}
static int query_get(const char *q, const char *key, char *out, int n)
{
    size_t kl = strlen(key);
    while (q && *q) {
        if (!strncmp(q, key, kl) && q[kl] == '=') {
            int i = 0;
            q += kl + 1;
            while (*q && *q != '&' && i < n - 1) out[i++] = *q++;
            out[i] = 0;
            return 1;
        }
        q = strchr(q, '&');
        if (q) q++;
    }
    return 0;
}
/* 폴더·파일 이름은 영문·숫자·_.- 만 (경로 장난 막기) */
static int safe_name(const char *s)
{
    if (!*s || !strcmp(s, ".") || !strcmp(s, "..")) return 0;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_' || *s == '.' || *s == '-')) return 0;
    return 1;
}

static void handle_up(SOCKET s, const char *q, char *body0, int body0n, long long clen)
{
    char set[64], name[128];
    wchar_t dir[MAX_PATH], path[MAX_PATH], part[MAX_PATH + 8], wset[64], wname[128];
    HANDLE f;
    long long got = 0;
    static char buf[1 << 16];
    DWORD wr, t = 0;
    if (!query_get(q, "set", set, sizeof(set)) || !query_get(q, "name", name, sizeof(name)) || !safe_name(set) || !safe_name(name) || clen < 0) {
        reply_text(s, 400, "bad request\n");
        return;
    }
    MultiByteToWideChar(CP_ACP, 0, set, -1, wset, 64);
    MultiByteToWideChar(CP_ACP, 0, name, -1, wname, 128);
    _snwprintf(dir, MAX_PATH, L"%s\\%s", g_data, wset);
    CreateDirectoryW(dir, NULL);
    _snwprintf(path, MAX_PATH, L"%s\\%s", dir, wname);
    _snwprintf(part, MAX_PATH + 8, L"%s.part", path);
    f = CreateFileW(part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { reply_text(s, 500, "cannot write\n"); return; }
    if (body0n > 0) { int k = body0n > clen ? (int)clen : body0n; WriteFile(f, body0, k, &wr, NULL); got += k; }
    while (got < clen) {
        int want = clen - got > (long long)sizeof(buf) ? (int)sizeof(buf) : (int)(clen - got);
        int k = recv(s, buf, want, 0);
        if (k <= 0) break;
        if (!WriteFile(f, buf, k, &wr, NULL) || (int)wr != k) break;
        got += k;
        g_lastSeen = (LONG)GetTickCount();
        if (GetTickCount() - t > 300) {
            t = GetTickCount();
            statf((int)(got * 1000 / (clen ? clen : 1)), L"받는 중: %s / %s  %d%%", wset, wname, (int)(got * 100 / (clen ? clen : 1)));
        }
    }
    CloseHandle(f);
    if (got < clen) { DeleteFileW(part); statf(0, L"받다가 끊겼습니다 — M480 에서 [PC로 보내기]를 다시 누르세요"); return; }
    DeleteFileW(path);
    MoveFileW(part, path);
    reply_text(s, 200, "OK\n");
    {
        wchar_t sz[32];
        size_text(sz, 32, (unsigned long long)clen);
        plog(L"[%s] %s 받음 (%s)", wset, wname, sz);
    }
    PostMessageW(g_hwnd, WM_REFRESH, 0, 0);
    if (!_stricmp(name, "md5.txt")) start_job(0, wset, NULL);   /* 마지막 파일 → 검사 */
}

static DWORD WINAPI client_thread(LPVOID p)
{
    SOCKET s = (SOCKET)(UINT_PTR)p;
    char hdr[8193];
    int n = 0, k;
    char *end = NULL;
    struct sockaddr_in from;
    int fl = sizeof(from);
    DWORD to = 60000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof(to));
    getpeername(s, (struct sockaddr *)&from, &fl);
    while (n < 8192) {
        k = recv(s, hdr + n, 8192 - n, 0);
        if (k <= 0) break;
        n += k;
        hdr[n] = 0;
        if ((end = strstr(hdr, "\r\n\r\n")) != NULL) break;
    }
    if (end) {
        char method[8] = "", path[1024] = "", *q;
        long long clen = -1;
        const char *cl;
        int hlen = (int)(end - hdr) + 4;
        *end = 0;
        sscanf(hdr, "%7s %1023s", method, path);
        cl = strstr(hdr, "\r\nContent-Length:");
        if (cl) clen = _atoi64(cl + 17);
        q = strchr(path, '?');
        if (q) *q++ = 0; else q = "";
        g_lastSeen = (LONG)GetTickCount();
        EnterCriticalSection(&g_cs);
        _snwprintf(g_devIp, 32, L"%hs", inet_ntoa(from.sin_addr));
        LeaveCriticalSection(&g_cs);
        if (!strcmp(path, "/up") && !strcmp(method, "POST")) handle_up(s, q, hdr + hlen, n - hlen, clen);
        else if (!strcmp(path, "/hello")) reply_text(s, 200, "OK\n");
        else reply_text(s, 404, "not found\n");
    }
    shutdown(s, SD_SEND);
    closesocket(s);
    return 0;
}
static DWORD WINAPI tcp_thread(LPVOID p)
{
    SOCKET ls = (SOCKET)(UINT_PTR)p;
    for (;;) {
        SOCKET c = accept(ls, NULL, NULL);
        HANDLE t;
        if (c == INVALID_SOCKET) { Sleep(200); continue; }
        t = CreateThread(NULL, 0, client_thread, (LPVOID)(UINT_PTR)c, 0, NULL);
        if (t) CloseHandle(t); else closesocket(c);
    }
    return 0;
}
static DWORD WINAPI udp_thread(LPVOID p)
{
    SOCKET u = (SOCKET)(UINT_PTR)p;
    char b[256], r[200];
    for (;;) {
        struct sockaddr_in from;
        int fl = sizeof(from);
        int k = recvfrom(u, b, sizeof(b) - 1, 0, (struct sockaddr *)&from, &fl);
        if (k <= 0) { Sleep(100); continue; }
        b[k] = 0;
        if (!strncmp(b, "M480ROM?", 8)) {
            int n = sprintf(r, "M480ROM!%d\t", TCP_PORT);
            WideCharToMultiByte(CP_UTF8, 0, g_pcname, -1, r + n, 180 - n, NULL, NULL);
            sendto(u, r, (int)strlen(r), 0, (struct sockaddr *)&from, fl);
            g_lastSeen = (LONG)GetTickCount();
            EnterCriticalSection(&g_cs);
            _snwprintf(g_devIp, 32, L"%hs", inet_ntoa(from.sin_addr));
            LeaveCriticalSection(&g_cs);
        }
    }
    return 0;
}
static int start_net(void)
{
    WSADATA wd;
    SOCKET ls, us;
    struct sockaddr_in a;
    int one = 1;
    if (WSAStartup(MAKEWORD(2, 2), &wd)) return 0;
    ls = socket(AF_INET, SOCK_STREAM, 0);
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(TCP_PORT);
    if (ls == INVALID_SOCKET || bind(ls, (struct sockaddr *)&a, sizeof(a)) || listen(ls, 8)) return -1;
    us = socket(AF_INET, SOCK_DGRAM, 0);
    a.sin_port = htons(UDP_PORT);
    setsockopt(us, SOL_SOCKET, SO_BROADCAST, (const char *)&one, sizeof(one));
    if (us == INVALID_SOCKET || bind(us, (struct sockaddr *)&a, sizeof(a))) return -2;
    CloseHandle(CreateThread(NULL, 0, tcp_thread, (LPVOID)(UINT_PTR)ls, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, udp_thread, (LPVOID)(UINT_PTR)us, 0, NULL));
    return 1;
}
static void my_ips(wchar_t *out, int n)
{
    char hn[256];
    struct hostent *he;
    int i;
    out[0] = 0;
    if (gethostname(hn, sizeof(hn))) return;
    he = gethostbyname(hn);
    for (i = 0; he && he->h_addr_list[i] && i < 4; i++) {
        struct in_addr a;
        wchar_t t[24];
        memcpy(&a, he->h_addr_list[i], 4);
        _snwprintf(t, 24, L"%s%hs", out[0] ? L", " : L"", inet_ntoa(a));
        wcsncat(out, t, n - wcslen(out) - 1);
    }
}

/* ------------------------------------------------------------------ */
/* 백업 목록                                                            */
/* ------------------------------------------------------------------ */
static void read_small(const wchar_t *p, char *out, int n)
{
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD rd = 0;
    out[0] = 0;
    if (f == INVALID_HANDLE_VALUE) return;
    ReadFile(f, out, n - 1, &rd, NULL);
    out[rd] = 0;
    CloseHandle(f);
}

static void list_reload(void)
{
    wchar_t pat[MAX_PATH], sel[MAX_PATH] = L"";
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int i = ListView_GetNextItem(hList, -1, LVNI_SELECTED), row = 0;
    if (i >= 0) ListView_GetItemText(hList, i, 0, sel, MAX_PATH);
    ListView_DeleteAllItems(hList);
    _snwprintf(pat, MAX_PATH, L"%s\\*", g_data);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        wchar_t dir[MAX_PATH], p[MAX_PATH], sz[32], parts[16], chk[40];
        char vr[16], info[4096];
        unsigned long long total = 0;
        WIN32_FIND_DATAW f2;
        HANDLE h2;
        LVITEMW it;
        int np = 0;
        char *q;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        _snwprintf(dir, MAX_PATH, L"%s\\%s", g_data, fd.cFileName);
        _snwprintf(p, MAX_PATH, L"%s\\DSK*.bin", dir);
        h2 = FindFirstFileW(p, &f2);
        if (h2 != INVALID_HANDLE_VALUE) {
            do total += ((unsigned long long)f2.nFileSizeHigh << 32) | f2.nFileSizeLow; while (FindNextFileW(h2, &f2));
            FindClose(h2);
        }
        _snwprintf(p, MAX_PATH, L"%s\\검사결과.txt", dir);
        read_small(p, vr, sizeof(vr));
        if (!strncmp(vr, "OK", 2)) wcscpy(chk, L"통과");
        else if (!strncmp(vr, "FAIL", 4)) wcscpy(chk, L"실패 (다시 받기)");
        else {
            _snwprintf(p, MAX_PATH, L"%s\\md5.txt", dir);
            wcscpy(chk, file_exists(p) ? L"검사 안 함" : L"받는 중/불완전");
        }
        _snwprintf(p, MAX_PATH, L"%s\\info.txt", dir);
        read_small(p, info, sizeof(info));
        for (q = info; (q = strstr(q, "part=")) != NULL; q += 5) np++;
        _snwprintf(parts, 16, L"%d개", np);
        size_text(sz, 32, total);
        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = row;
        it.pszText = fd.cFileName;
        ListView_InsertItem(hList, &it);
        ListView_SetItemText(hList, row, 1, sz);
        ListView_SetItemText(hList, row, 2, parts);
        ListView_SetItemText(hList, row, 3, chk);
        if (!wcscmp(sel, fd.cFileName)) ListView_SetItemState(hList, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        row++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (row == 0) SetWindowTextW(hDetail, L"아직 백업이 없습니다. '순정 롬 백업' 탭의 순서대로 받아 오세요.");
}

static int list_sel(wchar_t *set)
{
    int i = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
    if (i < 0) return 0;
    ListView_GetItemText(hList, i, 0, set, MAX_PATH);
    return 1;
}

static void show_detail(void)
{
    wchar_t set[MAX_PATH], p[MAX_PATH], w[4096];
    char info[4096];
    if (!list_sel(set)) return;
    _snwprintf(p, MAX_PATH, L"%s\\%s\\info.txt", g_data, set);
    read_small(p, info, sizeof(info));
    if (!info[0]) { SetWindowTextW(hDetail, L"info.txt 가 없습니다"); return; }
    MultiByteToWideChar(CP_UTF8, 0, info, -1, w, 4096);
    SetWindowTextW(hDetail, w);
}

/* ------------------------------------------------------------------ */
/* 롬 설치 탭                                                           */
/* ------------------------------------------------------------------ */
static DWORD WINAPI rominfo_thread(LPVOID p)
{
    wchar_t *path = (wchar_t *)p, out[1200], sz[32];
    unsigned char head[512];
    char hex[33] = "";
    const wchar_t *kind = L"알 수 없음 (삼성 PDA 롬인지 확인 필요)";
    HANDLE f;
    DWORD rd = 0;
    unsigned long long n = file_size(path);
    int i;
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) { ReadFile(f, head, sizeof(head), &rd, NULL); CloseHandle(f); }
    if (rd >= 7 && !memcmp(head, "B000FF\n", 7)) kind = L"윈도우 CE 롬 이미지 (B000FF 형식)";
    else if (rd >= 8 && !memcmp(head, "MSFLSH50", 8)) kind = L"MS 플래시 이미지 (MSFLSH50)";
    else if (rd >= 512 && head[510] == 0x55 && head[511] == 0xAA) kind = L"디스크 이미지 (MBR 있음 — 백업 이미지일 수 있음)";
    else {
        for (i = 0; i + 3 < (int)rd; i++) if (!memcmp(head + i, "PDA", 3)) { kind = L"삼성 PDA 롬 (.bin)으로 보임"; break; }
    }
    file_md5(path, hex, L"롬 파일");
    size_text(sz, 32, n);
    _snwprintf(out, 1200, L"크기: %s (%llu 바이트)\r\nMD5: %hs\r\n형식: %s", sz, n, hex, kind);
    PostMessageW(g_hwnd, WM_FILEINFO, 0, (LPARAM)wdup(out));
    statf(1000, L"롬 파일 분석 끝");
    free(path);
    return 0;
}

static void browse_rom(void)
{
    OPENFILENAMEW of;
    wchar_t f[MAX_PATH] = L"";
    memset(&of, 0, sizeof(of));
    of.lStructSize = sizeof(of);
    of.hwndOwner = g_hwnd;
    of.lpstrFilter = L"롬 파일 (*.bin;*.nb0;*.nb)\0*.bin;*.nb0;*.nb\0모든 파일\0*.*\0";
    of.lpstrFile = f;
    of.nMaxFile = MAX_PATH;
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&of)) return;
    SetWindowTextW(hRom, f);
    SetWindowTextW(hRomInfo, L"분석 중…");
    CloseHandle(CreateThread(NULL, 0, rominfo_thread, wdup(f), 0, NULL));
}

/* USB 장치 목록: 삼성(VID_04E8)·윈도우 모바일 장치 표시. all=1 이면 전부 (진단용) */
static int usb_scan(HANDLE logf_, int all)
{
    HDEVINFO di = SetupDiGetClassDevsW(NULL, L"USB", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    SP_DEVINFO_DATA dd;
    DWORD i;
    int found = 0;
    if (!logf_) SendMessageW(hUsbList, LB_RESETCONTENT, 0, 0);
    if (di == INVALID_HANDLE_VALUE) return 0;
    dd.cbSize = sizeof(dd);
    for (i = 0; SetupDiEnumDeviceInfo(di, i, &dd); i++) {
        wchar_t hw[512] = L"", desc[256] = L"", svc[64] = L"", line[900];
        int sam, wm;
        SetupDiGetDeviceRegistryPropertyW(di, &dd, SPDRP_HARDWAREID, NULL, (BYTE *)hw, sizeof(hw) - 2, NULL);
        SetupDiGetDeviceRegistryPropertyW(di, &dd, SPDRP_DEVICEDESC, NULL, (BYTE *)desc, sizeof(desc) - 2, NULL);
        SetupDiGetDeviceRegistryPropertyW(di, &dd, SPDRP_SERVICE, NULL, (BYTE *)svc, sizeof(svc) - 2, NULL);
        sam = wcsstr(hw, L"VID_04E8") != NULL || wcsstr(desc, L"Samsung") != NULL || wcsstr(desc, L"SAMSUNG") != NULL;
        wm = wcsstr(desc, L"Windows Mobile") != NULL || wcsstr(desc, L"RNDIS") != NULL || wcsstr(desc, L"ActiveSync") != NULL;
        _snwprintf(line, 900, L"%s%s  |  %s  |  드라이버: %s", sam ? L"[삼성] " : wm ? L"[WM] " : L"", desc, hw, svc[0] ? svc : L"없음");
        if (logf_) {
            if (all || sam || wm) {
                char u[2000];
                DWORD wr;
                WideCharToMultiByte(CP_UTF8, 0, line, -1, u, sizeof(u), NULL, NULL);
                strcat(u, "\r\n");
                WriteFile(logf_, u, (DWORD)strlen(u), &wr, NULL);
            }
        } else if (sam || wm) {
            SendMessageW(hUsbList, LB_ADDSTRING, 0, (LPARAM)line);
        }
        if (sam || wm) found++;
    }
    SetupDiDestroyDeviceInfoList(di);
    if (!logf_ && !found)
        SendMessageW(hUsbList, LB_ADDSTRING, 0, (LPARAM)L"M480(삼성 USB 장치)을 찾지 못했습니다 — 케이블을 꽂고 다시 누르세요");
    return found;
}

static void save_diag(void)
{
    wchar_t p[MAX_PATH], rom[MAX_PATH], info[1200];
    HANDLE f;
    SYSTEMTIME st;
    char u[4000];
    DWORD wr;
    OSVERSIONINFOW ov;
    GetLocalTime(&st);
    _snwprintf(p, MAX_PATH, L"%s\\진단_%04d%02d%02d_%02d%02d.txt", g_data, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { MessageBoxW(g_hwnd, L"진단 파일을 만들 수 없습니다", APP_TITLE, MB_ICONWARNING); return; }
    memset(&ov, 0, sizeof(ov));
    ov.dwOSVersionInfoSize = sizeof(ov);
    {   /* GetVersionEx 는 윈도우 8 이후 값을 숨기므로 RtlGetVersion 사용 */
        typedef LONG (WINAPI *PFN)(OSVERSIONINFOW *);
        PFN fn = (PFN)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
        if (fn) fn(&ov);
    }
    GetWindowTextW(hRom, rom, MAX_PATH);
    GetWindowTextW(hRomInfo, info, 1200);
    sprintf(u, "M480 롬 도구 %ls 진단\r\n%04d-%02d-%02d %02d:%02d\r\nWindows %lu.%lu.%lu\r\n\r\n[롬 파일]\r\n",
            APP_VER, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, ov.dwMajorVersion, ov.dwMinorVersion, ov.dwBuildNumber);
    WriteFile(f, u, (DWORD)strlen(u), &wr, NULL);
    WideCharToMultiByte(CP_UTF8, 0, rom, -1, u, sizeof(u), NULL, NULL);
    strcat(u, "\r\n");
    WriteFile(f, u, (DWORD)strlen(u), &wr, NULL);
    WideCharToMultiByte(CP_UTF8, 0, info, -1, u, sizeof(u), NULL, NULL);
    strcat(u, "\r\n\r\n[USB 장치 전체]\r\n");
    WriteFile(f, u, (DWORD)strlen(u), &wr, NULL);
    usb_scan(f, 1);
    CloseHandle(f);
    plog(L"진단 정보를 저장했습니다: %s", wcsrchr(p, L'\\') + 1);
    {
        wchar_t sel[MAX_PATH + 16];
        _snwprintf(sel, MAX_PATH + 16, L"/select,\"%s\"", p);
        ShellExecuteW(NULL, L"open", L"explorer.exe", sel, NULL, SW_SHOWNORMAL);
    }
}

/* ------------------------------------------------------------------ */
/* 화면                                                                */
/* ------------------------------------------------------------------ */
static HWND mk(const wchar_t *cls, const wchar_t *txt, DWORD st, DWORD ex, int id, HFONT f)
{
    HWND c = CreateWindowExW(ex, cls, txt, WS_CHILD | st, 0, 0, 10, 10, g_hwnd, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)f, TRUE);
    return c;
}

static void show_tab(int t)
{
    int i;
    HWND t0[] = { hInstr, hStat, hProg, hLog, hImport, hOpenData };
    HWND t1[] = { hList, hVerify, hSplit, hOpenSet, hReload, hDetail };
    HWND t2[] = { hWarn, hRomLab, hRom, hBrowse, hRomInfo, hPart, hUsb, hUsbList, hDiag, hInstall, hLock };
    for (i = 0; i < 6; i++) ShowWindow(t0[i], t == 0 ? SW_SHOW : SW_HIDE);
    for (i = 0; i < 6; i++) ShowWindow(t1[i], t == 1 ? SW_SHOW : SW_HIDE);
    for (i = 0; i < 11; i++) ShowWindow(t2[i], t == 2 ? SW_SHOW : SW_HIDE);
    /* 진행 막대·상태는 어느 탭에서나 보이게 아래에 둠 */
    ShowWindow(hStat, SW_SHOW);
    ShowWindow(hProg, SW_SHOW);
    if (t == 1) list_reload();
}

static void layout(int w, int h)
{
    int m = D(14), y, x, cw, bw = D(170), bh = D(32), top, bottom;
    MoveWindow(hTitle, m, D(10), w / 2, D(30), TRUE);
    MoveWindow(hNet, w / 2, D(14), w / 2 - m, D(24), TRUE);
    MoveWindow(hTab, m, D(46), w - 2 * m, h - D(46) - D(70), TRUE);
    bottom = h - D(64);
    MoveWindow(hStat, m, bottom + D(6), w - 2 * m, D(22), TRUE);
    MoveWindow(hProg, m, bottom + D(32), w - 2 * m, D(18), TRUE);
    top = D(46) + D(36);
    x = m + D(12);
    cw = w - 2 * m - D(24);
    /* 탭 0 */
    y = top;
    MoveWindow(hInstr, x, y, cw, D(132), TRUE); y += D(138);
    MoveWindow(hImport, x, y, bw + D(40), bh, TRUE);
    MoveWindow(hOpenData, x + bw + D(48), y, bw, bh, TRUE); y += bh + D(8);
    MoveWindow(hLog, x, y, cw, bottom - y - D(12), TRUE);
    /* 탭 1 */
    y = top;
    MoveWindow(hList, x, y, cw, D(170), TRUE); y += D(176);
    MoveWindow(hVerify, x, y, D(150), bh, TRUE);
    MoveWindow(hSplit, x + D(156), y, D(210), bh, TRUE);
    MoveWindow(hOpenSet, x + D(372), y, D(120), bh, TRUE);
    MoveWindow(hReload, x + D(498), y, D(110), bh, TRUE); y += bh + D(8);
    MoveWindow(hDetail, x, y, cw, bottom - y - D(12), TRUE);
    /* 탭 2 */
    y = top;
    MoveWindow(hWarn, x, y, cw, D(42), TRUE); y += D(48);
    MoveWindow(hRomLab, x, y + D(6), D(70), D(22), TRUE);
    MoveWindow(hRom, x + D(72), y + D(2), cw - D(72) - D(126), D(28), TRUE);
    MoveWindow(hBrowse, x + cw - D(120), y, D(120), bh, TRUE); y += bh + D(6);
    MoveWindow(hRomInfo, x, y, cw, D(60), TRUE); y += D(64);
    MoveWindow(hPart, x, y, cw, D(22), TRUE); y += D(28);
    MoveWindow(hUsb, x, y, D(170), bh, TRUE);
    MoveWindow(hDiag, x + D(176), y, D(150), bh, TRUE); y += bh + D(6);
    MoveWindow(hUsbList, x, y, cw, D(70), TRUE); y += D(76);
    MoveWindow(hInstall, x, y, D(150), D(36), TRUE);
    MoveWindow(hLock, x + D(160), y, cw - D(160), bottom - y - D(10), TRUE);
}

static void update_net(void)
{
    wchar_t s[200], old[200];
    LONG last = g_lastSeen;
    if (last && GetTickCount() - (DWORD)last < 10000) {
        EnterCriticalSection(&g_cs);
        _snwprintf(s, 200, L"●  M480 연결됨 (%s)", g_devIp);
        LeaveCriticalSection(&g_cs);
    } else {
        wcscpy(s, L"○  M480 기다리는 중");
    }
    GetWindowTextW(hNet, old, 200);
    if (wcscmp(old, s)) SetWindowTextW(hNet, s);
}

static void import_folder(void)
{
    BROWSEINFOW bi;
    LPITEMIDLIST il;
    wchar_t src[MAX_PATH], chk[MAX_PATH];
    const wchar_t *name;
    memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = g_hwnd;
    bi.lpszTitle = L"메모리카드의 M480RomBackup 안 백업 폴더(예: 20261212_2010)를 고르세요";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    il = SHBrowseForFolderW(&bi);
    if (!il) return;
    SHGetPathFromIDListW(il, src);
    CoTaskMemFree(il);
    _snwprintf(chk, MAX_PATH, L"%s\\info.txt", src);
    if (!file_exists(chk)) {
        MessageBoxW(g_hwnd, L"이 폴더에는 info.txt 가 없습니다.\nM480 롬 백업 앱이 만든 폴더(날짜_시각)를 골라 주세요.", APP_TITLE, MB_ICONWARNING);
        return;
    }
    name = wcsrchr(src, L'\\');
    name = name ? name + 1 : src;
    plog(L"가져오기 시작: %s", src);
    start_job(2, name, src);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        TCITEMW ti;
        LVCOLUMNW c;
        g_hwnd = hwnd;
        hTitle = mk(L"STATIC", APP_TITLE L"  " APP_VER, WS_VISIBLE, 0, 0, g_fontBig);
        hNet = mk(L"STATIC", L"", WS_VISIBLE | SS_RIGHT, 0, 0, g_fontBold);
        hTab = mk(WC_TABCONTROLW, L"", WS_VISIBLE | WS_CLIPSIBLINGS, 0, ID_TAB, g_font);
        memset(&ti, 0, sizeof(ti));
        ti.mask = TCIF_TEXT;
        ti.pszText = L"  순정 롬 백업  "; TabCtrl_InsertItem(hTab, 0, &ti);
        ti.pszText = L"  백업 목록  "; TabCtrl_InsertItem(hTab, 1, &ti);
        ti.pszText = L"  롬 설치  "; TabCtrl_InsertItem(hTab, 2, &ti);

        hInstr = mk(L"STATIC",
            L"순정 롬 백업 받는 순서\r\n"
            L"1.  M480 에 'M480 롬 백업' 앱을 설치합니다 (M480Web > 내 파일함 > M480Rom > M480Rom.cab).\r\n"
            L"2.  M480 과 이 PC 를 같은 와이파이(아이폰 핫스팟이면 PC 도 같은 핫스팟)에 연결합니다.\r\n"
            L"3.  M480 에서 [메모리카드에 백업], 끝나면 [PC로 보내기] 를 누릅니다. (충전기 꽂고, 5~10분)\r\n"
            L"4.  받기가 끝나면 이 프로그램이 MD5 로 검사하고 '백업 목록' 탭에 넣습니다.\r\n"
            L"※ 와이파이가 안 되면 메모리카드를 PC 에 꽂고 [메모리카드 폴더에서 가져오기] 를 쓰세요.\r\n"
            L"※ 처음 켤 때 '방화벽' 창이 뜨면 [허용] 을 눌러야 M480 이 이 PC 를 찾습니다.",
            WS_VISIBLE, 0, 0, g_font);
        hImport = mk(L"BUTTON", L"메모리카드 폴더에서 가져오기…", WS_VISIBLE | WS_TABSTOP, 0, ID_B_IMPORT, g_font);
        hOpenData = mk(L"BUTTON", L"백업 폴더 열기", WS_VISIBLE | WS_TABSTOP, 0, ID_B_OPENDATA, g_font);
        hLog = mk(L"LISTBOX", L"", WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_NOSEL, WS_EX_CLIENTEDGE, ID_B_LOG, g_font);
        hStat = mk(L"STATIC", L"준비됨", WS_VISIBLE | SS_LEFTNOWORDWRAP, 0, 0, g_fontBold);
        hProg = mk(PROGRESS_CLASSW, L"", WS_VISIBLE, 0, 0, g_font);
        SendMessageW(hProg, PBM_SETRANGE32, 0, 1000);

        hList = mk(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, WS_EX_CLIENTEDGE, ID_L_LIST, g_font);
        ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT);
        memset(&c, 0, sizeof(c));
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = L"백업 (날짜_시각)"; c.cx = D(200); ListView_InsertColumn(hList, 0, &c);
        c.pszText = L"크기"; c.cx = D(110); ListView_InsertColumn(hList, 1, &c);
        c.pszText = L"파티션"; c.cx = D(80); ListView_InsertColumn(hList, 2, &c);
        c.pszText = L"검사"; c.cx = D(140); ListView_InsertColumn(hList, 3, &c);
        hVerify = mk(L"BUTTON", L"다시 검사 (MD5)", WS_TABSTOP, 0, ID_B_VERIFY, g_font);
        hSplit = mk(L"BUTTON", L"파티션 나누기 (PartNN.raw)", WS_TABSTOP, 0, ID_B_SPLIT, g_font);
        hOpenSet = mk(L"BUTTON", L"폴더 열기", WS_TABSTOP, 0, ID_B_OPENSET, g_font);
        hReload = mk(L"BUTTON", L"새로 고침", WS_TABSTOP, 0, ID_B_RELOAD, g_font);
        hDetail = mk(L"EDIT", L"백업을 고르면 내용(info.txt)이 여기 나옵니다.", ES_MULTILINE | ES_READONLY | WS_VSCROLL, WS_EX_CLIENTEDGE, ID_S_DETAIL, g_font);

        hWarn = mk(L"STATIC",
            L"주의: 롬 설치는 잘못되면 M480 이 켜지지 않을 수 있습니다. 반드시 '백업 목록'에 검사 통과한 순정 롬 백업이 있어야 하고, "
            L"배터리를 가득 채운 뒤 진행하세요.", WS_VISIBLE, 0, ID_S_WARN, g_fontBold);
        hRomLab = mk(L"STATIC", L"롬 파일:", WS_VISIBLE, 0, 0, g_font);
        hRom = mk(L"EDIT", L"", ES_AUTOHSCROLL | ES_READONLY | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_E_ROM, g_font);
        hBrowse = mk(L"BUTTON", L"찾아보기…", WS_TABSTOP, 0, ID_B_BROWSE, g_font);
        hRomInfo = mk(L"STATIC", L"설치할 롬 파일(.bin)을 고르면 크기·MD5·형식을 보여 줍니다.", 0, 0, ID_S_ROMINFO, g_font);
        hPart = mk(L"STATIC", L"설치하는 부분: PDA(윈도우 모바일)만 — 부트로더·전화 부분은 절대 건드리지 않습니다.", 0, 0, ID_S_PART, g_font);
        hUsb = mk(L"BUTTON", L"USB로 M480 찾기", WS_TABSTOP, 0, ID_B_USB, g_font);
        hDiag = mk(L"BUTTON", L"진단 정보 저장", WS_TABSTOP, 0, ID_B_DIAG, g_font);
        hUsbList = mk(L"LISTBOX", L"", WS_VSCROLL | WS_HSCROLL | LBS_NOINTEGRALHEIGHT | LBS_NOSEL, WS_EX_CLIENTEDGE, ID_L_USB, g_font);
        SendMessageW(hUsbList, LB_SETHORIZONTALEXTENT, D(1400), 0);
        hInstall = mk(L"BUTTON", L"설치 시작", WS_TABSTOP | WS_DISABLED, 0, ID_B_INSTALL, g_fontBold);
        hLock = mk(L"STATIC",
            L"[잠김] 지금은 잠겨 있습니다. M480 의 '다운로드 모드' 통신 방식(옛 Mirage 업데이터가 쓰던 방식)을 확인한 뒤 "
            L"다음 판에서 열립니다. 그 전까지 [USB로 M480 찾기], [진단 정보 저장] 결과를 보내 주시면 준비에 씁니다.",
            0, 0, ID_S_LOCK, g_font);
        show_tab(0);
        SetTimer(hwnd, 1, 1000, NULL);
        list_reload();
        return 0;
    }
    case WM_SIZE:
        layout(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = D(760);
        mm->ptMinTrackSize.y = D(600);
        return 0;
    }
    case WM_NOTIFY: {
        NMHDR *nh = (NMHDR *)lp;
        if (nh->idFrom == ID_TAB && nh->code == TCN_SELCHANGE) show_tab(TabCtrl_GetCurSel(hTab));
        else if (nh->idFrom == ID_L_LIST && nh->code == LVN_ITEMCHANGED) show_detail();
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        if ((HWND)lp == hWarn) { SetTextColor(dc, RGB(190, 40, 30)); SetBkMode(dc, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_WINDOW); }
        if ((HWND)lp == hNet) { SetTextColor(dc, g_lastSeen && GetTickCount() - (DWORD)g_lastSeen < 10000 ? RGB(20, 140, 60) : RGB(110, 110, 110)); SetBkMode(dc, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_BTNFACE); }
        if ((HWND)lp == hLock) { SetTextColor(dc, RGB(120, 90, 20)); SetBkMode(dc, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_WINDOW); }
        SetBkMode(dc, TRANSPARENT);
        return (LRESULT)GetSysColorBrush((HWND)lp == hTitle || (HWND)lp == hStat ? COLOR_BTNFACE : COLOR_WINDOW);
    }
    case WM_COMMAND: {
        wchar_t set[MAX_PATH], p[MAX_PATH];
        switch (LOWORD(wp)) {
        case ID_B_IMPORT: import_folder(); break;
        case ID_B_OPENDATA: open_folder(g_data); break;
        case ID_B_VERIFY: if (list_sel(set)) start_job(0, set, NULL); else MessageBoxW(hwnd, L"검사할 백업을 고르세요", APP_TITLE, MB_ICONINFORMATION); break;
        case ID_B_SPLIT: if (list_sel(set)) start_job(1, set, NULL); else MessageBoxW(hwnd, L"나눌 백업을 고르세요", APP_TITLE, MB_ICONINFORMATION); break;
        case ID_B_OPENSET: if (list_sel(set)) { _snwprintf(p, MAX_PATH, L"%s\\%s", g_data, set); open_folder(p); } break;
        case ID_B_RELOAD: list_reload(); break;
        case ID_B_BROWSE: browse_rom(); break;
        case ID_B_USB: {
            int n = usb_scan(NULL, 0);
            plog(L"USB 장치 찾기: 삼성/윈도우 모바일 장치 %d개", n);
            break;
        }
        case ID_B_DIAG: save_diag(); break;
        }
        return 0;
    }
    case WM_LOG: {
        wchar_t *s = (wchar_t *)lp;
        int n = (int)SendMessageW(hLog, LB_ADDSTRING, 0, (LPARAM)s);
        SendMessageW(hLog, LB_SETTOPINDEX, n, 0);
        free(s);
        return 0;
    }
    case WM_STAT: {
        wchar_t *s = (wchar_t *)lp;
        SetWindowTextW(hStat, s);
        if ((int)wp >= 0) SendMessageW(hProg, PBM_SETPOS, (int)wp, 0);
        free(s);
        return 0;
    }
    case WM_FILEINFO: {
        wchar_t *s = (wchar_t *)lp;
        SetWindowTextW(hRomInfo, s);
        free(s);
        return 0;
    }
    case WM_REFRESH:
        if (TabCtrl_GetCurSel(hTab) == 1) list_reload();
        return 0;
    case WM_TIMER:
        update_net();
        InvalidateRect(hNet, NULL, TRUE);
        return 0;
    case WM_CLOSE:
        if (g_jobs > 0 && MessageBoxW(hwnd, L"검사·나누기 작업이 아직 돌고 있습니다. 그래도 끌까요?", APP_TITLE, MB_YESNO | MB_ICONQUESTION) != IDYES)
            return 0;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE hp, LPWSTR cmd, int show)
{
    WNDCLASSW wc;
    MSG m;
    HWND prev;
    DWORD n = 64;
    int r;
    INITCOMMONCONTROLSEX icc;
    PWSTR docs = NULL;
    (void)hp; (void)cmd; (void)show;
    prev = FindWindowW(L"M480RomToolPC", NULL);
    if (prev) { ShowWindow(prev, SW_RESTORE); SetForegroundWindow(prev); return 0; }
    {
        typedef BOOL (WINAPI *PFN)(void);
        PFN f = (PFN)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDPIAware");
        if (f) f();
    }
    CoInitialize(NULL);
    InitializeCriticalSection(&g_cs);
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);
    if (!GetComputerNameW(g_pcname, &n)) wcscpy(g_pcname, L"PC");
    /* 문서\M480RomTool\백업 */
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Documents, 0, NULL, &docs)) && docs) {
        _snwprintf(g_data, MAX_PATH, L"%s\\M480RomTool", docs);
        CoTaskMemFree(docs);
    } else {
        GetModuleFileNameW(NULL, g_data, MAX_PATH);
        if (wcsrchr(g_data, L'\\')) *wcsrchr(g_data, L'\\') = 0;
        wcscat(g_data, L"\\M480RomTool");
    }
    CreateDirectoryW(g_data, NULL);
    wcscat(g_data, L"\\백업");
    CreateDirectoryW(g_data, NULL);
    r = start_net();
    {
        HDC dc = GetDC(NULL);
        g_dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(NULL, dc);
        g_font = CreateFontW(-MulDiv(10, g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"맑은 고딕");
        g_fontBold = CreateFontW(-MulDiv(10, g_dpi, 72), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"맑은 고딕");
        g_fontBig = CreateFontW(-MulDiv(15, g_dpi, 72), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"맑은 고딕");
    }
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"M480RomToolPC";
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
    RegisterClassW(&wc);
    CreateWindowW(L"M480RomToolPC", APP_TITLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN,
                  CW_USEDEFAULT, CW_USEDEFAULT, D(820), D(660), NULL, NULL, hi, NULL);
    {
        wchar_t ips[120];
        my_ips(ips, 120);
        plog(L"백업 저장 위치: %s", g_data);
        if (r > 0) plog(L"M480 기다리는 중 — 이 PC 주소: %s (포트 %d)", ips[0] ? ips : L"알 수 없음", TCP_PORT);
    }
    if (r <= 0)
        MessageBoxW(g_hwnd, r == 0 ? L"네트워크를 시작하지 못했습니다." :
                    L"통신 포트(48490/48491)를 열지 못했습니다.\n이 프로그램이 이미 켜져 있는지 확인하세요.\n(메모리카드 폴더에서 가져오기는 쓸 수 있습니다)",
                    APP_TITLE, MB_ICONWARNING);
    while (GetMessageW(&m, NULL, 0, 0)) {
        if (!IsDialogMessageW(g_hwnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    return 0;
}
