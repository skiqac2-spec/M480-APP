/*
 * M480Share PC - SCH-M480 <-> PC 파일 주고받기 (PC 쪽 프로그램)
 *
 *  - M480 이 같은 와이파이(아이폰 핫스팟 등)에서 이 PC 를 자동으로 찾음 (UDP 48481)
 *  - M480 에서 보낸 파일(캡처 자동 보내기 포함)을 '받는 폴더'에 저장 (TCP 48480)
 *  - 이 창에 파일을 끌어 놓거나 [파일 고르기] 하면 M480 이 가져감
 *
 * 프로토콜 (HTTP/1.0, Connection: close)
 *   GET  /hello            -> "OK\t<PC 이름>\n"
 *   PUT  /up?name=<utf8%>  -> 본문을 받는 폴더에 저장, "OK\t<저장된 이름>\n"
 *   GET  /out              -> 보낼 파일 목록 "id\t크기\t이름\n" ...
 *   GET  /get?id=N         -> 파일 내용 (다 보내면 완료로 표시)
 *   UDP  "M480SHARE?"      -> "M480SHARE!48480\t<PC 이름>"
 */
#ifdef NET_TEST
#include "../test/shim.h"
#else
#define WIN32_LEAN_AND_MEAN
#define _WIN32_IE 0x0600
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define TCP_PORT 48480
#define UDP_PORT 48481
#define APP_TITLE L"M480Share PC 1.0 - M480 파일 주고받기"

#define WM_LOGRECV  (WM_APP + 1)   /* lParam = wchar_t* (malloc) */
#define WM_QCHANGED (WM_APP + 2)
#define WM_STATUS   (WM_APP + 3)   /* lParam = wchar_t* (malloc) */

enum { ID_OPEN = 101, ID_CHDIR, ID_PICK, ID_CLEAR, ID_RECV, ID_SENDQ };

static HWND g_hwnd, hStatus, hAddr, hDir, hRecv, hSendQ, hProg, hRecvLab, hSendLab, hHint;
static HFONT g_font, g_fontBig;
static wchar_t g_dir[MAX_PATH], g_ini[MAX_PATH], g_pcname[64];
static volatile LONG g_lastSeen;     /* GetTickCount */
static wchar_t g_devName[64], g_devIp[32];
static CRITICAL_SECTION g_cs;
static int g_recvCount;

typedef struct { int id; wchar_t path[MAX_PATH]; wchar_t name[MAX_PATH]; unsigned long long size; int state; int pct; } QItem;
#define QMAX 512
static QItem g_q[QMAX];
static int g_qn, g_qnext = 1;

/* ------------------------------------------------------------------ */
static wchar_t *wdup(const wchar_t *s) { size_t n = wcslen(s) + 1; wchar_t *d = malloc(n * sizeof(wchar_t)); memcpy(d, s, n * sizeof(wchar_t)); return d; }
static const char *u64s(unsigned long long v, char *b)   /* printf 마다 64비트 표기가 달라서 직접 */
{
    char t[24];
    int n = 0, i = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) b[i++] = t[--n];
    b[i] = 0;
    return b;
}
static void post_status(const wchar_t *s) { PostMessageW(g_hwnd, WM_STATUS, 0, (LPARAM)wdup(s)); }

static void size_text(wchar_t *o, int n, unsigned long long b)
{
    if (b < 1024) _snwprintf(o, n, L"%u B", (unsigned)b);
    else if (b < 1024 * 1024) _snwprintf(o, n, L"%.1f KB", b / 1024.0);
    else if (b < 1024ull * 1024 * 1024) _snwprintf(o, n, L"%.1f MB", b / 1048576.0);
    else _snwprintf(o, n, L"%.2f GB", b / 1073741824.0);
}

static void save_ini(void)
{
    char u[MAX_PATH * 4];
    FILE *f = _wfopen(g_ini, L"wb");
    if (!f) return;
    WideCharToMultiByte(CP_UTF8, 0, g_dir, -1, u, sizeof(u), NULL, NULL);
    fprintf(f, "dir=%s\r\n", u);
    fclose(f);
}
static void load_ini(void)
{
    char line[MAX_PATH * 4];
    FILE *f = _wfopen(g_ini, L"rb");
    g_dir[0] = 0;
    if (f) {
        while (fgets(line, sizeof(line), f)) {
            char *e = line + strlen(line);
            while (e > line && (e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
            if (!strncmp(line, "dir=", 4) && line[4])
                MultiByteToWideChar(CP_UTF8, 0, line + 4, -1, g_dir, MAX_PATH);
        }
        fclose(f);
    }
    if (!g_dir[0]) {
        wchar_t base[MAX_PATH];
#ifdef NET_TEST
        wcscpy(base, L"\\pc");
#else
        if (SHGetFolderPathW(NULL, CSIDL_MYPICTURES, NULL, 0, base) != S_OK) GetCurrentDirectoryW(MAX_PATH, base);
#endif
        _snwprintf(g_dir, MAX_PATH, L"%s\\M480 받은 파일", base);
    }
    CreateDirectoryW(g_dir, NULL);
}

/* ------------------------------------------------------------------ */
/* 네트워크 도우미                                                       */
/* ------------------------------------------------------------------ */
static int send_all(SOCKET s, const char *b, int n)
{
    while (n > 0) {
        int k = send(s, b, n, 0);
        if (k <= 0) return 0;
        b += k; n -= k;
    }
    return 1;
}
static int send_str(SOCKET s, const char *b) { return send_all(s, b, (int)strlen(b)); }

static void reply_text(SOCKET s, int code, const char *body)
{
    char h[256];
    _snprintf(h, sizeof(h), "HTTP/1.0 %d %s\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %d\r\nConnection: close\r\n\r\n",
              code, code == 200 ? "OK" : "Error", (int)strlen(body));
    send_str(s, h);
    send_str(s, body);
}

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static void url_decode(char *s)
{
    char *o = s;
    while (*s) {
        if (*s == '%' && hexv(s[1]) >= 0 && hexv(s[2]) >= 0) { *o++ = (char)(hexv(s[1]) * 16 + hexv(s[2])); s += 3; }
        else if (*s == '+') { *o++ = ' '; s++; }
        else *o++ = *s++;
    }
    *o = 0;
}
static int query_get(const char *q, const char *key, char *out, int n)
{
    size_t kl = strlen(key);
    while (q && *q) {
        if (!strncmp(q, key, kl) && q[kl] == '=') {
            const char *v = q + kl + 1;
            int i = 0;
            while (v[i] && v[i] != '&' && i < n - 1) { out[i] = v[i]; i++; }
            out[i] = 0;
            url_decode(out);
            return 1;
        }
        q = strchr(q, '&');
        if (q) q++;
    }
    return 0;
}

/* 파일 이름 정리 + 같은 이름 있으면 (2), (3) ... */
static void make_target(const char *uname, wchar_t *out)
{
    wchar_t nm[MAX_PATH], base[MAX_PATH], ext[64];
    wchar_t *p, *dot;
    int i;
    if (!MultiByteToWideChar(CP_UTF8, 0, uname, -1, nm, MAX_PATH) || !nm[0]) wcscpy(nm, L"file");
    p = wcsrchr(nm, L'\\'); if (p) memmove(nm, p + 1, (wcslen(p + 1) + 1) * 2);
    p = wcsrchr(nm, L'/'); if (p) memmove(nm, p + 1, (wcslen(p + 1) + 1) * 2);
    for (p = nm; *p; p++) if (wcschr(L":*?\"<>|", *p) || *p < 32) *p = L'_';
    while (nm[0] == L'.' || nm[0] == L' ') memmove(nm, nm + 1, wcslen(nm) * 2);
    if (!nm[0]) wcscpy(nm, L"file");
    if (wcslen(nm) > 150) nm[150] = 0;
    wcscpy(base, nm); ext[0] = 0;
    dot = wcsrchr(base, L'.');
    if (dot && wcslen(dot) < 60) { wcscpy(ext, dot); *dot = 0; }
    _snwprintf(out, MAX_PATH, L"%s\\%s", g_dir, nm);
    for (i = 2; GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES && i < 10000; i++)
        _snwprintf(out, MAX_PATH, L"%s\\%s (%d)%s", g_dir, base, i, ext);
}

static void mark_seen(const char *hdr, struct sockaddr_in *from)
{
    const char *d = strstr(hdr, "\r\nX-Dev: ");
    g_lastSeen = (LONG)GetTickCount();
    EnterCriticalSection(&g_cs);
    if (d) {
        char t[64]; int i = 0;
        d += 9;
        while (d[i] && d[i] != '\r' && i < 63) { t[i] = d[i]; i++; }
        t[i] = 0;
        MultiByteToWideChar(CP_UTF8, 0, t, -1, g_devName, 64);
    }
    _snwprintf(g_devIp, 32, L"%hs", inet_ntoa(from->sin_addr));
    LeaveCriticalSection(&g_cs);
}

static void handle_up(SOCKET s, const char *query, char *body0, int body0n, long long clen)
{
    char uname[MAX_PATH * 4];
    wchar_t target[MAX_PATH], part[MAX_PATH + 8], msg[MAX_PATH + 80], sz[32];
    HANDLE f;
    long long got = 0;
    char buf[65536];
    DWORD wr;
    DWORD t0 = GetTickCount(), tlast = 0;
    if (!query_get(query, "name", uname, sizeof(uname))) strcpy(uname, "file");
    if (clen < 0) { reply_text(s, 411, "need length\n"); return; }
    make_target(uname, target);
    _snwprintf(part, MAX_PATH + 8, L"%s.part", target);
    f = CreateFileW(part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { reply_text(s, 500, "cannot write\n"); return; }
    if (body0n > 0) {
        int k = body0n > clen ? (int)clen : body0n;
        WriteFile(f, body0, k, &wr, NULL);
        got += k;
    }
    while (got < clen) {
        int want = clen - got > (long long)sizeof(buf) ? (int)sizeof(buf) : (int)(clen - got);
        int k = recv(s, buf, want, 0);
        if (k <= 0) break;
        if (!WriteFile(f, buf, k, &wr, NULL) || (int)wr != k) break;
        got += k;
        g_lastSeen = (LONG)GetTickCount();
        if (GetTickCount() - tlast > 300 && clen > 0) {
            wchar_t st[MAX_PATH + 40];
            const wchar_t *bn = wcsrchr(target, L'\\');
            tlast = GetTickCount();
            _snwprintf(st, MAX_PATH + 40, L"받는 중: %s  %d%%", bn ? bn + 1 : target, (int)(got * 100 / clen));
            post_status(st);
        }
    }
    CloseHandle(f);
    if (got < clen) {
        DeleteFileW(part);
        post_status(L"받다가 끊겼습니다 (M480 이 다시 보냅니다)");
        return;
    }
    if (!MoveFileW(part, target)) { DeleteFileW(part); reply_text(s, 500, "rename failed\n"); return; }
    {
        char ok[MAX_PATH * 4 + 8];
        const wchar_t *bn = wcsrchr(target, L'\\');
        bn = bn ? bn + 1 : target;
        strcpy(ok, "OK\t");
        WideCharToMultiByte(CP_UTF8, 0, bn, -1, ok + 3, MAX_PATH * 4, NULL, NULL);
        strcat(ok, "\n");
        reply_text(s, 200, ok);
        {
            SYSTEMTIME st;
            GetLocalTime(&st);
            size_text(sz, 32, (unsigned long long)clen);
            _snwprintf(msg, MAX_PATH + 80, L"%02d:%02d:%02d   %s   (%s)\t%s", st.wHour, st.wMinute, st.wSecond, bn, sz, target);
            PostMessageW(g_hwnd, WM_LOGRECV, 0, (LPARAM)wdup(msg));
        }
    }
    (void)t0;
}

static void handle_out(SOCKET s)
{
    char *b = malloc(QMAX * (MAX_PATH * 4 + 40) + 16);
    int n = 0, i;
    b[0] = 0;
    EnterCriticalSection(&g_cs);
    for (i = 0; i < g_qn; i++) {
        char u[MAX_PATH * 4];
        if (g_q[i].state >= 2) continue;
        WideCharToMultiByte(CP_UTF8, 0, g_q[i].name, -1, u, sizeof(u), NULL, NULL);
        {
            char nb[24];
            n += sprintf(b + n, "%d\t%s\t%s\n", g_q[i].id, u64s(g_q[i].size, nb), u);
        }
    }
    LeaveCriticalSection(&g_cs);
    reply_text(s, 200, b);
    free(b);
}

static void handle_get(SOCKET s, const char *query)
{
    char v[32], h[256];
    int id, i, idx = -1;
    wchar_t path[MAX_PATH];
    HANDLE f;
    LARGE_INTEGER sz;
    unsigned long long sent = 0;
    static char buf[65536];
    DWORD rd, tlast = 0;
    if (!query_get(query, "id", v, sizeof(v))) { reply_text(s, 400, "id\n"); return; }
    id = atoi(v);
    EnterCriticalSection(&g_cs);
    for (i = 0; i < g_qn; i++) if (g_q[i].id == id) { idx = i; wcscpy(path, g_q[i].path); g_q[i].state = 1; g_q[i].pct = 0; }
    LeaveCriticalSection(&g_cs);
    if (idx < 0) { reply_text(s, 404, "gone\n"); return; }
    PostMessageW(g_hwnd, WM_QCHANGED, 0, 0);
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE || !GetFileSizeEx(f, &sz)) {
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        reply_text(s, 404, "cannot open\n");
        EnterCriticalSection(&g_cs);
        for (i = 0; i < g_qn; i++) if (g_q[i].id == id) g_q[i].state = 3;
        LeaveCriticalSection(&g_cs);
        PostMessageW(g_hwnd, WM_QCHANGED, 0, 0);
        return;
    }
    {
        char nb[24];
        _snprintf(h, sizeof(h), "HTTP/1.0 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: %s\r\nConnection: close\r\n\r\n",
                  u64s((unsigned long long)sz.QuadPart, nb));
    }
    if (send_str(s, h)) {
        while (ReadFile(f, buf, sizeof(buf), &rd, NULL) && rd > 0) {
            if (!send_all(s, buf, (int)rd)) break;
            sent += rd;
            g_lastSeen = (LONG)GetTickCount();
            if (GetTickCount() - tlast > 300) {
                tlast = GetTickCount();
                EnterCriticalSection(&g_cs);
                for (i = 0; i < g_qn; i++) if (g_q[i].id == id) g_q[i].pct = sz.QuadPart ? (int)(sent * 100 / sz.QuadPart) : 100;
                LeaveCriticalSection(&g_cs);
                PostMessageW(g_hwnd, WM_QCHANGED, 0, 0);
            }
        }
    }
    CloseHandle(f);
    EnterCriticalSection(&g_cs);
    for (i = 0; i < g_qn; i++) if (g_q[i].id == id) g_q[i].state = sent == (unsigned long long)sz.QuadPart ? 2 : 0;
    LeaveCriticalSection(&g_cs);
    PostMessageW(g_hwnd, WM_QCHANGED, 0, 0);
    if (sent == (unsigned long long)sz.QuadPart) post_status(L"M480 으로 보냈습니다");
}

static DWORD WINAPI client_thread(LPVOID p)
{
    SOCKET s = (SOCKET)(UINT_PTR)p;
    char hdr[8192 + 1];
    int n = 0, k;
    char *end = NULL;
    struct sockaddr_in from;
    int fl = sizeof(from);
    DWORD to = 30000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof(to));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&to, sizeof(to));
    getpeername(s, (struct sockaddr *)&from, &fl);
    while (n < 8192) {
        k = recv(s, hdr + n, 8192 - n, 0);
        if (k <= 0) break;
        n += k;
        hdr[n] = 0;
        if ((end = strstr(hdr, "\r\n\r\n")) != NULL) break;
    }
    if (end) {
        char method[8] = "", path[4096] = "", *q;
        long long clen = -1;
        const char *cl;
        int hlen = (int)(end - hdr) + 4;
        *end = 0;   /* 헤더만 문자열로 */
        sscanf(hdr, "%7s %4095s", method, path);
        cl = strstr(hdr, "\r\nContent-Length:");
        if (!cl) cl = strstr(hdr, "\r\ncontent-length:");
        if (cl) clen = _atoi64(cl + 17);
        q = strchr(path, '?');
        if (q) *q++ = 0; else q = "";
        mark_seen(hdr, &from);
        if (!strcmp(path, "/hello")) {
            char b[200];
            strcpy(b, "OK\t");
            WideCharToMultiByte(CP_UTF8, 0, g_pcname, -1, b + 3, 180, NULL, NULL);
            strcat(b, "\n");
            reply_text(s, 200, b);
        } else if (!strcmp(path, "/up") && (!strcmp(method, "PUT") || !strcmp(method, "POST"))) {
            handle_up(s, q, hdr + hlen, n - hlen, clen);
        } else if (!strcmp(path, "/out")) {
            handle_out(s);
        } else if (!strcmp(path, "/get")) {
            handle_get(s, q);
        } else if (!strcmp(path, "/")) {
            reply_text(s, 200, "M480Share PC\n");
        } else {
            reply_text(s, 404, "not found\n");
        }
    }
    shutdown(s, SD_SEND);
    closesocket(s);
    return 0;
}

static DWORD WINAPI tcp_thread(LPVOID p)
{
    SOCKET ls = (SOCKET)(UINT_PTR)p;
    (void)p;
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
        if (!strncmp(b, "M480SHARE?", 10)) {
            int n = sprintf(r, "M480SHARE!%d\t", TCP_PORT);
            WideCharToMultiByte(CP_UTF8, 0, g_pcname, -1, r + n, 180 - n, NULL, NULL);
            sendto(u, r, (int)strlen(r), 0, (struct sockaddr *)&from, fl);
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
    a.sin_addr.s_addr = INADDR_ANY;
    if (ls == INVALID_SOCKET || bind(ls, (struct sockaddr *)&a, sizeof(a)) || listen(ls, 8)) return -1;
    us = socket(AF_INET, SOCK_DGRAM, 0);
    a.sin_port = htons(UDP_PORT);
    setsockopt(us, SOL_SOCKET, SO_BROADCAST, (const char *)&one, sizeof(one));
    if (us == INVALID_SOCKET || bind(us, (struct sockaddr *)&a, sizeof(a))) return -2;
    CloseHandle(CreateThread(NULL, 0, tcp_thread, (LPVOID)(UINT_PTR)ls, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, udp_thread, (LPVOID)(UINT_PTR)us, 0, NULL));
    return 1;
}

#ifndef NET_TEST
static void fill_addr(void)
{
    char host[256];
    wchar_t s[512];
    int n;
    struct addrinfo hints, *res = NULL, *r;
    n = _snwprintf(s, 512, L"이 PC: %s   주소: ", g_pcname);
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    if (gethostname(host, sizeof(host)) == 0 && getaddrinfo(host, NULL, &hints, &res) == 0) {
        int first = 1;
        for (r = res; r && n < 480; r = r->ai_next) {
            struct sockaddr_in *sa = (struct sockaddr_in *)r->ai_addr;
            n += _snwprintf(s + n, 512 - n, L"%s%hs", first ? L"" : L", ", inet_ntoa(sa->sin_addr));
            first = 0;
        }
        freeaddrinfo(res);
    }
    SetWindowTextW(hAddr, s);
}

#endif
/* ------------------------------------------------------------------ */
/* 보낼 목록                                                            */
/* ------------------------------------------------------------------ */
static void queue_add(const wchar_t *path)
{
    WIN32_FILE_ATTRIBUTE_DATA fa;
    const wchar_t *bn;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fa)) return;
    if (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        /* 폴더면 안의 파일들 (한 단계) */
        wchar_t pat[MAX_PATH], sub[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        _snwprintf(pat, MAX_PATH, L"%s\\*", path);
        h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) return;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            _snwprintf(sub, MAX_PATH, L"%s\\%s", path, fd.cFileName);
            queue_add(sub);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        return;
    }
    EnterCriticalSection(&g_cs);
    if (g_qn >= QMAX) {   /* 다 보낸 것부터 비움 */
        int i, j = 0;
        for (i = 0; i < g_qn; i++) if (g_q[i].state < 2) g_q[j++] = g_q[i];
        g_qn = j;
    }
    if (g_qn < QMAX) {
        QItem *q = &g_q[g_qn++];
        q->id = g_qnext++;
        wcsncpy(q->path, path, MAX_PATH - 1); q->path[MAX_PATH - 1] = 0;
        bn = wcsrchr(path, L'\\');
        wcsncpy(q->name, bn ? bn + 1 : path, MAX_PATH - 1); q->name[MAX_PATH - 1] = 0;
        q->size = ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
        q->state = 0;
        q->pct = 0;
    }
    LeaveCriticalSection(&g_cs);
}

#ifndef NET_TEST
static void queue_refresh(void)
{
    int i, top = (int)SendMessageW(hSendQ, LB_GETTOPINDEX, 0, 0), waiting = 0;
    wchar_t s[MAX_PATH + 80], sz[32], lab[80];
    SendMessageW(hSendQ, WM_SETREDRAW, FALSE, 0);
    SendMessageW(hSendQ, LB_RESETCONTENT, 0, 0);
    EnterCriticalSection(&g_cs);
    for (i = 0; i < g_qn; i++) {
        const wchar_t *st;
        wchar_t pc[24];
        size_text(sz, 32, g_q[i].size);
        if (g_q[i].state == 0) { st = L"[기다리는 중]"; waiting++; }
        else if (g_q[i].state == 1) { _snwprintf(pc, 24, L"[보내는 중 %d%%]", g_q[i].pct); st = pc; waiting++; }
        else if (g_q[i].state == 2) st = L"[보냄]";
        else st = L"[파일 못 읽음]";
        _snwprintf(s, MAX_PATH + 80, L"%s   %s   (%s)", st, g_q[i].name, sz);
        SendMessageW(hSendQ, LB_ADDSTRING, 0, (LPARAM)s);
    }
    LeaveCriticalSection(&g_cs);
    SendMessageW(hSendQ, LB_SETTOPINDEX, top, 0);
    SendMessageW(hSendQ, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hSendQ, NULL, TRUE);
    _snwprintf(lab, 80, L"M480 으로 보내기 — 기다리는 파일 %d개 (M480 에서 앱이 켜져 있으면 자동으로 가져감)", waiting);
    SetWindowTextW(hSendLab, lab);
}

static void pick_files(void)
{
    OPENFILENAMEW of;
    wchar_t *buf = calloc(65536, 2);
    memset(&of, 0, sizeof(of));
    of.lStructSize = sizeof(of);
    of.hwndOwner = g_hwnd;
    of.lpstrFile = buf;
    of.nMaxFile = 65536;
    of.lpstrFilter = L"모든 파일\0*.*\0";
    of.lpstrTitle = L"M480 으로 보낼 파일 고르기 (여러 개 가능)";
    of.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST;
    if (GetOpenFileNameW(&of)) {
        wchar_t *p = buf + wcslen(buf) + 1;
        if (!*p) queue_add(buf);
        else {
            wchar_t full[MAX_PATH];
            for (; *p; p += wcslen(p) + 1) { _snwprintf(full, MAX_PATH, L"%s\\%s", buf, p); queue_add(full); }
        }
        queue_refresh();
    }
    free(buf);
}

static void change_dir(void)
{
    BROWSEINFOW bi;
    LPITEMIDLIST il;
    wchar_t p[MAX_PATH];
    memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = g_hwnd;
    bi.lpszTitle = L"M480 에서 받은 파일을 저장할 폴더를 고르세요";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    il = SHBrowseForFolderW(&bi);
    if (il && SHGetPathFromIDListW(il, p)) {
        EnterCriticalSection(&g_cs);
        wcscpy(g_dir, p);
        LeaveCriticalSection(&g_cs);
        save_ini();
        SetWindowTextW(hDir, g_dir);
    }
    if (il) CoTaskMemFree(il);
}

/* ------------------------------------------------------------------ */
static void layout(int w, int h)
{
    int m = 12, y = 10, bw = 120, half;
    MoveWindow(hStatus, m, y, w - 2 * m, 30, TRUE); y += 32;
    MoveWindow(hAddr, m, y, w - 2 * m, 20, TRUE); y += 20;
    MoveWindow(hHint, m, y, w - 2 * m, 20, TRUE); y += 28;
    half = (h - y - 40) / 2;
    MoveWindow(hRecvLab, m, y, w - 2 * m, 20, TRUE); y += 22;
    MoveWindow(hDir, m, y + 4, w - 2 * m - 2 * (bw + 6), 20, TRUE);
    MoveWindow(GetDlgItem(g_hwnd, ID_OPEN), w - m - 2 * bw - 6, y, bw, 28, TRUE);
    MoveWindow(GetDlgItem(g_hwnd, ID_CHDIR), w - m - bw, y, bw, 28, TRUE); y += 32;
    MoveWindow(hRecv, m, y, w - 2 * m, half - 60, TRUE); y += half - 60 + 8;
    MoveWindow(hSendLab, m, y, w - 2 * m, 20, TRUE); y += 22;
    MoveWindow(GetDlgItem(g_hwnd, ID_PICK), m, y, bw + 40, 28, TRUE);
    MoveWindow(GetDlgItem(g_hwnd, ID_CLEAR), m + bw + 46, y, bw + 40, 28, TRUE); y += 32;
    MoveWindow(hSendQ, m, y, w - 2 * m, h - y - 34, TRUE);
    MoveWindow(hProg, m, h - 28, w - 2 * m, 20, TRUE);
}

static HWND mk(const wchar_t *cls, const wchar_t *txt, DWORD st, int id, HFONT f)
{
    HWND c = CreateWindowExW(!wcscmp(cls, L"LISTBOX") ? WS_EX_CLIENTEDGE : 0, cls, txt, WS_CHILD | WS_VISIBLE | st,
                             0, 0, 10, 10, g_hwnd, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)f, TRUE);
    return c;
}

static void update_status(void)
{
    wchar_t s[200];
    LONG last = g_lastSeen;
    if (last && GetTickCount() - (DWORD)last < 9000) {
        EnterCriticalSection(&g_cs);
        _snwprintf(s, 200, L"●  M480 연결됨  —  %s (%s)", g_devName[0] ? g_devName : L"M480", g_devIp);
        LeaveCriticalSection(&g_cs);
    } else if (last) {
        wcscpy(s, L"○  M480 연결 끊김 — M480 에서 M480Share 를 켜 주세요");
    } else {
        wcscpy(s, L"○  M480 기다리는 중… (M480 에서 M480Share 를 켜 주세요)");
    }
    {
        wchar_t old[200];
        GetWindowTextW(hStatus, old, 200);
        if (wcscmp(old, s)) SetWindowTextW(hStatus, s);
    }
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        hStatus = mk(L"STATIC", L"", SS_LEFTNOWORDWRAP, 0, g_fontBig);
        hAddr = mk(L"STATIC", L"", SS_LEFTNOWORDWRAP, 0, g_font);
        hHint = mk(L"STATIC", L"M480 과 이 PC 를 같은 와이파이(또는 아이폰 핫스팟)에 연결하면 자동으로 찾아 연결합니다.", SS_LEFTNOWORDWRAP, 0, g_font);
        hRecvLab = mk(L"STATIC", L"M480 에서 받은 파일 (두 번 누르면 열기)", SS_LEFTNOWORDWRAP, 0, g_font);
        hDir = mk(L"STATIC", g_dir, SS_LEFTNOWORDWRAP | SS_PATHELLIPSIS, 0, g_font);
        mk(L"BUTTON", L"받는 폴더 열기", BS_PUSHBUTTON, ID_OPEN, g_font);
        mk(L"BUTTON", L"폴더 바꾸기", BS_PUSHBUTTON, ID_CHDIR, g_font);
        hRecv = mk(L"LISTBOX", L"", WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_USETABSTOPS, ID_RECV, g_font);
        hSendLab = mk(L"STATIC", L"", SS_LEFTNOWORDWRAP, 0, g_font);
        mk(L"BUTTON", L"보낼 파일 고르기…", BS_PUSHBUTTON, ID_PICK, g_font);
        mk(L"BUTTON", L"보낸 것 목록에서 지우기", BS_PUSHBUTTON, ID_CLEAR, g_font);
        hSendQ = mk(L"LISTBOX", L"", WS_VSCROLL | LBS_NOINTEGRALHEIGHT, ID_SENDQ, g_font);
        hProg = mk(L"STATIC", L"파일을 이 창에 끌어다 놓으면 M480 으로 보냅니다.", SS_LEFTNOWORDWRAP, 0, g_font);
        {   /* 받은 목록 탭: 경로는 화면 밖으로 */
            int tabs = 2000;
            SendMessageW(hRecv, LB_SETTABSTOPS, 1, (LPARAM)&tabs);
        }
        DragAcceptFiles(hwnd, TRUE);
        SetTimer(hwnd, 1, 1000, NULL);
        fill_addr();
        update_status();
        queue_refresh();
        return 0;
    case WM_SIZE:
        layout(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)lp)->ptMinTrackSize.x = 520;
        ((MINMAXINFO *)lp)->ptMinTrackSize.y = 420;
        return 0;
    case WM_TIMER:
        update_status();
        if (++g_recvCount % 15 == 0) fill_addr();
        return 0;
    case WM_DROPFILES: {
        HDROP d = (HDROP)wp;
        UINT i, n = DragQueryFileW(d, 0xFFFFFFFF, NULL, 0);
        wchar_t p[MAX_PATH];
        for (i = 0; i < n; i++) if (DragQueryFileW(d, i, p, MAX_PATH)) queue_add(p);
        DragFinish(d);
        queue_refresh();
        SetWindowTextW(hProg, L"보낼 목록에 넣었습니다. M480 이 곧 가져갑니다.");
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_OPEN: ShellExecuteW(hwnd, L"open", g_dir, NULL, NULL, SW_SHOWNORMAL); break;
        case ID_CHDIR: change_dir(); break;
        case ID_PICK: pick_files(); break;
        case ID_CLEAR: {
            int i, j = 0;
            EnterCriticalSection(&g_cs);
            for (i = 0; i < g_qn; i++) if (g_q[i].state < 2) g_q[j++] = g_q[i];
            g_qn = j;
            LeaveCriticalSection(&g_cs);
            queue_refresh();
            break;
        }
        case ID_RECV:
            if (HIWORD(wp) == LBN_DBLCLK) {
                int sel = (int)SendMessageW(hRecv, LB_GETCURSEL, 0, 0);
                wchar_t s[MAX_PATH * 2 + 100], *tab;
                if (sel >= 0 && SendMessageW(hRecv, LB_GETTEXTLEN, sel, 0) < MAX_PATH * 2 + 90) {
                    SendMessageW(hRecv, LB_GETTEXT, sel, (LPARAM)s);
                    tab = wcschr(s, L'\t');
                    if (tab) ShellExecuteW(hwnd, L"open", tab + 1, NULL, NULL, SW_SHOWNORMAL);
                }
            }
            break;
        }
        return 0;
    case WM_LOGRECV: {
        wchar_t *s = (wchar_t *)lp, st[MAX_PATH + 40], *tab;
        SendMessageW(hRecv, LB_INSERTSTRING, 0, (LPARAM)s);
        tab = wcschr(s, L'\t');
        if (tab) *tab = 0;
        _snwprintf(st, MAX_PATH + 40, L"받음: %s", s + 11);
        SetWindowTextW(hProg, st);
        FlashWindow(hwnd, TRUE);
        free(s);
        return 0;
    }
    case WM_STATUS:
        SetWindowTextW(hProg, (wchar_t *)lp);
        free((void *)lp);
        return 0;
    case WM_QCHANGED:
        queue_refresh();
        return 0;
    case WM_CTLCOLORSTATIC:
        if ((HWND)lp == hStatus) {
            LONG last = g_lastSeen;
            SetTextColor((HDC)wp, last && GetTickCount() - (DWORD)last < 9000 ? RGB(0, 140, 60) : RGB(160, 90, 0));
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        break;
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
    wchar_t *sl;
    DWORD n = 64;
    int r;
    (void)hp; (void)cmd;
    prev = FindWindowW(L"M480SharePC", NULL);
    if (prev) { ShowWindow(prev, SW_RESTORE); SetForegroundWindow(prev); return 0; }
    {   /* 작은 글씨 흐림 방지 */
        typedef BOOL (WINAPI *PFN)(void);
        PFN f = (PFN)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDPIAware");
        if (f) f();
    }
    CoInitialize(NULL);
    InitializeCriticalSection(&g_cs);
    GetModuleFileNameW(NULL, g_ini, MAX_PATH);
    sl = wcsrchr(g_ini, L'\\');
    if (sl) wcscpy(sl + 1, L"M480Share_PC.ini"); else wcscpy(g_ini, L"M480Share_PC.ini");
    if (!GetComputerNameW(g_pcname, &n)) wcscpy(g_pcname, L"PC");
    load_ini();
    r = start_net();
    {
        HDC dc = GetDC(NULL);
        int dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(NULL, dc);
        g_font = CreateFontW(-MulDiv(10, dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"맑은 고딕");
        g_fontBig = CreateFontW(-MulDiv(14, dpi, 72), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"맑은 고딕");
    }
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"M480SharePC";
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
    RegisterClassW(&wc);
    CreateWindowW(L"M480SharePC", APP_TITLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 760, 640, NULL, NULL, hi, NULL);
    if (r <= 0) {
        MessageBoxW(g_hwnd, r == 0 ? L"네트워크를 시작하지 못했습니다." :
                    L"통신 단추(포트 48480/48481)를 열지 못했습니다.\nM480Share PC 가 이미 켜져 있거나 다른 프로그램이 쓰고 있습니다.",
                    L"M480Share PC", MB_ICONWARNING);
    }
    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
#endif /* NET_TEST */
