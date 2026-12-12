/*
 * M480Rom - SCH-M480(WM6.1) 순정 롬 백업 (M480 쪽 도우미)
 *
 *  - 내장 플래시 디스크(DSKn:)를 처음부터 끝까지 그대로 읽어 메모리카드에 저장 (읽기만 함, 쓰지 않음)
 *      저장 카드\M480RomBackup\날짜_시각\DSK1.bin, info.txt, md5.txt
 *  - info.txt : 디스크 크기, 섹터 크기, MBR 파티션 표 (PC 프로그램이 PartNN.raw 로 나눌 때 씀)
 *  - [PC로 보내기] : 같은 와이파이의 'M480 롬 도구(PC)' 를 찾아 백업을 통째로 보냄
 *
 * 통신: PC 쪽이 TCP 48490 (HTTP) / UDP 48491 (찾기 응답) — M480Share(48480)와 겹치지 않음
 */
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "md5.h"

#define APP_CLASS L"M480RomWnd"
#define APP_TITLE L"롬 백업"
#define APP_VER   L"0.1"
#define TCP_PORT 48490
#define UDP_PORT 48491

#define WM_PROG (WM_APP + 1)
#define WM_DONE (WM_APP + 2)
#define T_TOAST 3
#define T_SIP   4

#ifndef VK_TSOFT1
#define VK_TSOFT1 VK_F1
#define VK_TSOFT2 VK_F2
#endif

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

/* 디스크 IOCTL (diskio.h) */
#define IOCTL_DISK_GETINFO_ 0x00071C00
#define IOCTL_DISK_READ_    0x00071C08
#define DISK_IOCTL_GETINFO_ 1
#define DISK_IOCTL_READ_    2
typedef struct { DWORD total, bps, cyl, heads, spt, flags; } DiskInfo;
typedef struct { BYTE *buf; DWORD len; } SgBuf;
typedef struct { DWORD start, num, nsg, status; void *cb; SgBuf sg[1]; } SgReq;

typedef HANDLE (WINAPI *PFN_OpenStore)(LPCWSTR);
typedef BOOL   (WINAPI *PFN_FullScreen)(HWND, DWORD);
static PFN_OpenStore pOpenStore;
static PFN_FullScreen pFullScreen;

#ifdef PREVIEW_W
#define IS_PREVIEW 1
#else
#define IS_PREVIEW 0
#endif

/* ------------------------------------------------------------------ */
/* 전역                                                                */
/* ------------------------------------------------------------------ */
static HWND g_hwnd;
static HINSTANCE g_inst;
static int g_scale = 1;
#define S(x) ((x) * g_scale)
static int W, H;
static HDC g_dc;
static HFONT fBig, fHead, fBold, fNorm, fSmall;
static CRITICAL_SECTION g_cs;

typedef struct {
    wchar_t name[8];       /* DSK1: */
    DWORD total, bps;
    int rom;               /* 1 = 롬 파티션(XIP/IMGFS)이 있는 내장 플래시 */
    int nPart;
    BYTE ptype[4];
    DWORD pstart[4], plen[4];
    int how;               /* 0 CreateFile, 1 OpenStore */
    int io;                /* 1 새 IOCTL, 2 옛 IOCTL */
} Disk;
#define DISKN 8
static Disk g_disk[DISKN];
static int g_diskN;

static wchar_t g_card[MAX_PATH];     /* 저장 카드 */
static wchar_t g_last[MAX_PATH];     /* 마지막 백업 폴더 */
static volatile int g_busy;          /* 1 백업 중, 2 보내는 중 */
static volatile int g_cancel;
static volatile LONG g_pct;
static wchar_t g_stat[160];
static int g_statColor;              /* 0 보통 1 좋음 2 나쁨 */
static wchar_t g_toast[100];
static DWORD g_toastUntil;

typedef struct { RECT r; int id; } Hit;
static Hit g_hit[24];
static int g_hitN;
static int g_down = -1;
enum { B_BACKUP = 1, B_SEND, B_CANCEL, B_RESCAN, B_QUIT };

static void redraw(void) { if (g_hwnd) InvalidateRect(g_hwnd, NULL, FALSE); }
static void set_stat(int color, const wchar_t *fmt, ...)
{
    va_list ap;
    EnterCriticalSection(&g_cs);
    va_start(ap, fmt);
    _vsnwprintf(g_stat, 159, fmt, ap);
    va_end(ap);
    g_stat[159] = 0;
    g_statColor = color;
    LeaveCriticalSection(&g_cs);
    if (g_hwnd) PostMessageW(g_hwnd, WM_PROG, 0, 0);
}
static void toast(const wchar_t *s)
{
    wcsncpy(g_toast, s, 99); g_toast[99] = 0;
    g_toastUntil = GetTickCount() + 2200;
    SetTimer(g_hwnd, T_TOAST, 300, NULL);
    redraw();
}

/* ------------------------------------------------------------------ */
/* 디스크 읽기                                                          */
/* ------------------------------------------------------------------ */
static HANDLE disk_open(Disk *d)
{
    HANDLE h;
    if (d->how == 1) return pOpenStore ? pOpenStore(d->name) : INVALID_HANDLE_VALUE;
    h = CreateFileW(d->name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    return h;
}

static int disk_read(HANDLE h, int how, DWORD sec, DWORD n, DWORD bps, BYTE *buf)
{
    SgReq r;
    DWORD ret = 0;
    memset(&r, 0, sizeof(r));
    r.start = sec; r.num = n; r.nsg = 1;
    r.sg[0].buf = buf; r.sg[0].len = n * bps;
    if (how == 2) return DeviceIoControl(h, DISK_IOCTL_READ_, &r, sizeof(r), NULL, 0, &ret, NULL) && r.status == 0;
    return DeviceIoControl(h, IOCTL_DISK_READ_, &r, sizeof(r), NULL, 0, &ret, NULL) && r.status == 0;
}

static int disk_info(HANDLE h, DiskInfo *di, int *how)
{
    DWORD ret = 0;
    memset(di, 0, sizeof(*di));
    if (DeviceIoControl(h, IOCTL_DISK_GETINFO_, NULL, 0, di, sizeof(*di), &ret, NULL) && di->total && di->bps) { *how = 1; return 1; }
    memset(di, 0, sizeof(*di));
    if (DeviceIoControl(h, DISK_IOCTL_GETINFO_, di, sizeof(*di), NULL, 0, &ret, NULL) && di->total && di->bps) { *how = 2; return 1; }
    memset(di, 0, sizeof(*di));
    if (DeviceIoControl(h, DISK_IOCTL_GETINFO_, di, sizeof(*di), di, sizeof(*di), &ret, NULL) && di->total && di->bps) { *how = 2; return 1; }
    return 0;
}

/* MBR 파티션 표 읽기. CE 롬 파티션 종류: 0x20 BOOT, 0x21 BINFS, 0x22 XIP?, 0x23 XIP, 0x25 IMGFS */
static void parse_mbr(Disk *d, const BYTE *s)
{
    int i;
    d->nPart = 0;
    d->rom = 0;
    if (s[510] != 0x55 || s[511] != 0xAA) return;
    for (i = 0; i < 4; i++) {
        const BYTE *e = s + 446 + i * 16;
        BYTE t = e[4];
        DWORD st = e[8] | (e[9] << 8) | (e[10] << 16) | ((DWORD)e[11] << 24);
        DWORD ln = e[12] | (e[13] << 8) | (e[14] << 16) | ((DWORD)e[15] << 24);
        if (!t || !ln) continue;
        d->ptype[d->nPart] = t; d->pstart[d->nPart] = st; d->plen[d->nPart] = ln;
        d->nPart++;
        if (t >= 0x20 && t <= 0x27) d->rom = 1;
    }
}

static const wchar_t *ptype_name(BYTE t)
{
    switch (t) {
    case 0x20: return L"부트";
    case 0x21: return L"BINFS";
    case 0x22: return L"XIP";
    case 0x23: return L"XIP(커널)";
    case 0x25: return L"IMGFS(OS)";
    case 0x04: case 0x06: case 0x0B: case 0x0C: return L"사용자 저장소";
    default: return L"기타";
    }
}

static void scan_disks(void)
{
    int i;
    g_diskN = 0;
#ifdef PREVIEW_W
    {
        Disk *d = &g_disk[0];
        memset(d, 0, sizeof(*d));
        wcscpy(d->name, L"DSK1:"); d->total = 520192; d->bps = 512; d->rom = 1; d->nPart = 4;
        d->ptype[0] = 0x20; d->ptype[1] = 0x23; d->ptype[2] = 0x25; d->ptype[3] = 0x04;
        d->plen[0] = 2560; d->plen[1] = 7168; d->plen[2] = 155648; d->plen[3] = 354816;
        d = &g_disk[1];
        memset(d, 0, sizeof(*d));
        wcscpy(d->name, L"DSK3:"); d->total = 15523840; d->bps = 512; d->nPart = 1; d->ptype[0] = 0x0B;
        g_diskN = 2;
        wcscpy(g_card, L"\\Storage Card");
        return;
    }
#endif
    for (i = 0; i <= 9 && g_diskN < DISKN; i++) {
        Disk *d = &g_disk[g_diskN];
        HANDLE h;
        DiskInfo di;
        int how = 0, k;
        BYTE *sec;
        memset(d, 0, sizeof(*d));
        _snwprintf(d->name, 8, L"DSK%d:", i);
        for (k = 0; k < 2; k++) {
            d->how = k;
            h = disk_open(d);
            if (h == INVALID_HANDLE_VALUE || !h) continue;
            if (disk_info(h, &di, &how)) {
                d->total = di.total; d->bps = di.bps; d->io = how;
                sec = (BYTE *)malloc(di.bps < 512 ? 512 : di.bps);
                if (sec) {
                    if (disk_read(h, d->io, 0, 1, di.bps, sec)) parse_mbr(d, sec);
                    free(sec);
                }
                CloseHandle(h);
                g_diskN++;
                break;
            }
            CloseHandle(h);
        }
    }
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

static unsigned long long card_free(void)
{
    ULARGE_INTEGER fr, tot, tf;
    if (!g_card[0] || !GetDiskFreeSpaceExW(g_card, &fr, &tot, &tf)) return 0;
    return fr.QuadPart;
}

/* ------------------------------------------------------------------ */
/* 백업 (작업 스레드)                                                    */
/* ------------------------------------------------------------------ */
static void wputs_file(HANDLE f, const wchar_t *fmt, ...)
{
    wchar_t w[400];
    char u[1200];
    DWORD wr;
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(w, 399, fmt, ap);
    va_end(ap);
    w[399] = 0;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof(u), NULL, NULL);
    WriteFile(f, u, (DWORD)strlen(u), &wr, NULL);
}

static DWORD WINAPI backup_thread(LPVOID p)
{
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    SYSTEMTIME st;
    HANDLE inf, md;
    int i, ok = 1, done = 0, nrom = 0;
    unsigned long long need = 0, all = 0, cur = 0;
    (void)p;
    for (i = 0; i < g_diskN; i++) if (g_disk[i].rom) { need += (unsigned long long)g_disk[i].total * g_disk[i].bps; nrom++; }
    if (!nrom) { set_stat(2, L"롬 디스크를 찾지 못했습니다"); goto end; }
    if (card_free() < need + 4 * 1024 * 1024) {
        set_stat(2, L"메모리카드 공간이 모자랍니다 (%dMB 필요)", (int)(need / (1024 * 1024)) + 4);
        goto end;
    }
    all = need;
    GetLocalTime(&st);
    _snwprintf(dir, MAX_PATH, L"%s\\M480RomBackup", g_card);
    CreateDirectoryW(dir, NULL);
    _snwprintf(dir, MAX_PATH, L"%s\\M480RomBackup\\%04d%02d%02d_%02d%02d", g_card, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    CreateDirectoryW(dir, NULL);
    _snwprintf(path, MAX_PATH, L"%s\\info.txt", dir);
    inf = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    _snwprintf(path, MAX_PATH, L"%s\\md5.txt", dir);
    md = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (inf == INVALID_HANDLE_VALUE || md == INVALID_HANDLE_VALUE) { set_stat(2, L"메모리카드에 쓸 수 없습니다"); goto end; }
    wputs_file(inf, L"M480ROM 1\r\nmodel=SCH-M480\r\napp=M480Rom %s\r\ndate=%04d-%02d-%02d %02d:%02d\r\n",
               APP_VER, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);

    for (i = 0; i < g_diskN && ok; i++) {
        Disk *d = &g_disk[i];
        HANDLE h, f;
        BYTE *buf;
        DWORD sec, chunk, wr;
        int rh, k, fails = 0;
        Md5 m;
        BYTE dg[16];
        wchar_t fname[16];
        if (!d->rom) continue;
        _snwprintf(fname, 16, L"DSK%c.bin", d->name[3]);
        wputs_file(inf, L"disk=%s file=%s sectors=%u bps=%u\r\n", d->name, fname, (unsigned)d->total, (unsigned)d->bps);
        for (k = 0; k < d->nPart; k++)
            wputs_file(inf, L"part=%d type=0x%02X start=%u count=%u\r\n", k, d->ptype[k], (unsigned)d->pstart[k], (unsigned)d->plen[k]);
        h = disk_open(d);
        if (h == INVALID_HANDLE_VALUE || !h) { set_stat(2, L"%s 를 열 수 없습니다", d->name); ok = 0; break; }
        _snwprintf(path, MAX_PATH, L"%s\\%s", dir, fname);
        f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) { CloseHandle(h); set_stat(2, L"파일을 만들 수 없습니다"); ok = 0; break; }
        chunk = 65536 / d->bps;
        if (chunk < 1) chunk = 1;
        buf = (BYTE *)malloc(chunk * d->bps);
        rh = d->io;
        md5_init(&m);
        for (sec = 0; sec < d->total && buf; sec += chunk) {
            DWORD n = d->total - sec < chunk ? d->total - sec : chunk;
            if (g_cancel) { ok = 0; break; }
            if (!disk_read(h, rh, sec, n, d->bps, buf)) {
                /* 한 섹터씩 다시 시도, 그래도 안 되면 0으로 채우고 기록 */
                DWORD j;
                for (j = 0; j < n; j++) {
                    if (!disk_read(h, rh, sec + j, 1, d->bps, buf + j * d->bps)) {
                        memset(buf + j * d->bps, 0, d->bps);
                        fails++;
                    }
                }
            }
            if (!WriteFile(f, buf, n * d->bps, &wr, NULL) || wr != n * d->bps) { set_stat(2, L"메모리카드에 쓰다가 실패했습니다"); ok = 0; break; }
            md5_update(&m, buf, n * d->bps);
            cur += (unsigned long long)n * d->bps;
            g_pct = (LONG)(cur * 1000 / (all ? all : 1));
            if ((sec / chunk) % 8 == 0)
                set_stat(0, L"%s 읽는 중 %d / %dMB", d->name, (int)(cur / (1024 * 1024)), (int)(all / (1024 * 1024)));
        }
        free(buf);
        CloseHandle(f);
        CloseHandle(h);
        if (!ok) break;
        md5_final(&m, dg);
        {
            char line[80];
            int b;
            for (b = 0; b < 16; b++) sprintf(line + b * 2, "%02x", dg[b]);
            sprintf(line + 32, "  DSK%c.bin\r\n", (char)d->name[3]);
            WriteFile(md, line, (DWORD)strlen(line), &wr, NULL);
        }
        wputs_file(inf, L"badsectors=%d\r\n", fails);
        done++;
    }
    CloseHandle(inf);
    CloseHandle(md);
    if (ok && done) {
        EnterCriticalSection(&g_cs);
        wcscpy(g_last, dir);
        LeaveCriticalSection(&g_cs);
        set_stat(1, L"백업 끝: %s", wcsrchr(dir, L'\\') + 1);
    } else if (g_cancel) {
        set_stat(2, L"취소했습니다 (만들던 백업은 쓰지 마세요)");
    }
end:
    g_busy = 0;
    g_cancel = 0;
    PostMessageW(g_hwnd, WM_DONE, 0, 0);
    return 0;
}

/* ------------------------------------------------------------------ */
/* PC 로 보내기                                                          */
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

static int my_ip(char *out)
{
    char hn[128];
    struct hostent *he;
    if (gethostname(hn, sizeof(hn))) return 0;
    he = gethostbyname(hn);
    if (!he || !he->h_addr_list[0]) return 0;
    {
        struct in_addr a;
        memcpy(&a, he->h_addr_list[0], 4);
        if (a.s_addr == htonl(0x7F000001)) return 0;
        strcpy(out, inet_ntoa(a));
    }
    return 1;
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
    for (tries = 0; tries < 3; tries++) {
        DWORD t0;
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_port = htons(UDP_PORT);
        a.sin_addr.s_addr = INADDR_BROADCAST;
        sendto(u, "M480ROM?", 8, 0, (struct sockaddr *)&a, sizeof(a));
        if (bc2) { a.sin_addr.s_addr = htonl(bc2); sendto(u, "M480ROM?", 8, 0, (struct sockaddr *)&a, sizeof(a)); }
        t0 = GetTickCount();
        while (GetTickCount() - t0 < 900) {
            char b[256];
            struct sockaddr_in from;
            int fl = sizeof(from), k;
            if (!wait_sock(u, 0, 300)) continue;
            k = recvfrom(u, b, sizeof(b) - 1, 0, (struct sockaddr *)&from, &fl);
            if (k >= 8 && !strncmp(b, "M480ROM!", 8)) {
                strcpy(ipOut, inet_ntoa(from.sin_addr));
                closesocket(u);
                return 1;
            }
        }
    }
    closesocket(u);
    return 0;
}

static SOCKET tcp_open(const char *ip)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    if (s == INVALID_SOCKET) return s;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(TCP_PORT);
    a.sin_addr.s_addr = inet_addr(ip);
    if (connect(s, (struct sockaddr *)&a, sizeof(a)) != 0) { closesocket(s); return INVALID_SOCKET; }
    return s;
}

static int send_all(SOCKET s, const char *b, int n)
{
    while (n > 0) {
        int k;
        if (!wait_sock(s, 1, 30000)) return 0;
        k = send(s, b, n, 0);
        if (k <= 0) return 0;
        b += k; n -= k;
    }
    return 1;
}

/* 파일 하나 보내기: POST /up?set=폴더&name=파일 */
static int send_file(const char *ip, const char *set, const wchar_t *path, const char *name,
                     unsigned long long *sent, unsigned long long all)
{
    HANDLE f;
    SOCKET s;
    DWORD sz, rd;
    char h[512], *buf;
    int ok = 0, k;
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    sz = GetFileSize(f, NULL);
    s = tcp_open(ip);
    if (s == INVALID_SOCKET) { CloseHandle(f); return 0; }
    _snprintf(h, sizeof(h), "POST /up?set=%s&name=%s HTTP/1.0\r\nX-Dev: SCH-M480\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n",
              set, name, (unsigned long)sz);
    buf = (char *)malloc(32768);
    if (buf && send_all(s, h, (int)strlen(h))) {
        DWORD left = sz;
        ok = 1;
        while (left > 0) {
            DWORD n = left > 32768 ? 32768 : left;
            if (g_cancel || !ReadFile(f, buf, n, &rd, NULL) || rd != n || !send_all(s, buf, (int)n)) { ok = 0; break; }
            left -= n;
            *sent += n;
            g_pct = (LONG)(*sent * 1000 / (all ? all : 1));
            if (((sz - left) / 32768) % 16 == 0)
                set_stat(0, L"PC로 보내는 중 %d / %dMB", (int)(*sent / (1024 * 1024)), (int)(all / (1024 * 1024)));
        }
        if (ok) {
            /* 응답 확인 */
            char r[256];
            int n = 0;
            ok = 0;
            while (n < 255 && wait_sock(s, 0, 60000)) {
                k = recv(s, r + n, 255 - n, 0);
                if (k <= 0) break;
                n += k;
            }
            r[n] = 0;
            if (strstr(r, " 200 ")) ok = 1;
        }
    }
    free(buf);
    closesocket(s);
    CloseHandle(f);
    return ok;
}

static DWORD WINAPI send_thread(LPVOID p)
{
    char ip[32], set[64];
    wchar_t dir[MAX_PATH], pat[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    unsigned long long all = 0, sent = 0;
    int ok = 1, n = 0, pass;
    (void)p;
    EnterCriticalSection(&g_cs);
    wcscpy(dir, g_last);
    LeaveCriticalSection(&g_cs);
    WideCharToMultiByte(CP_ACP, 0, wcsrchr(dir, L'\\') + 1, -1, set, sizeof(set), NULL, NULL);
    set_stat(0, L"PC 찾는 중... (PC에서 'M480 롬 도구'를 켜 두세요)");
    if (!discover(ip)) { set_stat(2, L"PC를 못 찾았습니다 - 같은 와이파이인지, PC 프로그램이 켜져 있는지 확인"); goto end; }
    _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) all += fd.nFileSizeLow; while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    /* md5.txt 는 마지막에 (PC가 받자마자 검사) */
    for (pass = 0; pass < 2 && ok; pass++) {
        h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) break;
        do {
            char name[MAX_PATH];
            int isMd5;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            isMd5 = _wcsicmp(fd.cFileName, L"md5.txt") == 0;
            if ((pass == 0) == isMd5) continue;
            WideCharToMultiByte(CP_ACP, 0, fd.cFileName, -1, name, sizeof(name), NULL, NULL);
            _snwprintf(path, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
            if (!send_file(ip, set, path, name, &sent, all)) { ok = 0; break; }
            n++;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (ok && n) set_stat(1, L"PC로 보냈습니다 (%d개). PC 화면에서 검사 결과를 확인하세요", n);
    else if (g_cancel) set_stat(2, L"보내기를 취소했습니다");
    else set_stat(2, L"보내다가 끊겼습니다. 다시 [PC로 보내기]를 누르세요");
end:
    g_busy = 0;
    g_cancel = 0;
    PostMessageW(g_hwnd, WM_DONE, 0, 0);
    return 0;
}

/* 메모리카드에 있는 가장 최근 백업 찾기 */
static void find_last(void)
{
    wchar_t pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    wchar_t best[64] = L"";
    if (!g_card[0]) return;
    _snwprintf(pat, MAX_PATH, L"%s\\M480RomBackup\\*", g_card);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.' && wcscmp(fd.cFileName, best) > 0)
            wcsncpy(best, fd.cFileName, 63);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (best[0]) _snwprintf(g_last, MAX_PATH, L"%s\\M480RomBackup\\%s", g_card, best);
}

/* ------------------------------------------------------------------ */
/* 그리기                                                               */
/* ------------------------------------------------------------------ */
static void hit_add(int x, int y, int w, int h, int id)
{
    if (g_hitN >= 24) return;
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
static int para(HFONT f, COLORREF c, int x, int y, int w, const wchar_t *s)
{
    RECT r;
    SelectObject(g_dc, f);
    SetTextColor(g_dc, c);
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + 2000;
    DrawTextW(g_dc, s, -1, &r, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    {
        RECT r2 = r;
        r2.right = x + w;
        DrawTextW(g_dc, s, -1, &r2, DT_WORDBREAK | DT_NOPREFIX);
    }
    return r.bottom - r.top;
}
static void button(int x, int y, int w, int h, int id, const wchar_t *lab, COLORREF bg, COLORREF fg, int enabled)
{
    rrect(x, y, w, h, S(8), !enabled ? C_CARD : g_down == id ? C_PRESS : bg);
    text(fBold, enabled ? fg : C_DIM, x + S(4), y, w - S(8), h, lab, 1);
    if (enabled) hit_add(x, y, w, h, id);
}

static void paint(HDC hdc)
{
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H), ob = (HBITMAP)SelectObject(mem, bmp);
    int x = S(8), w = W - S(16), y, i, busy = g_busy;
    wchar_t s[200];
    g_dc = mem;
    g_hitN = 0;
    SetBkMode(mem, TRANSPARENT);
    fill(0, 0, W, H, C_BG);
    text(fHead, C_TEXT, S(10), 0, W - S(60), S(30), L"순정 롬 백업", 0);
    text(fSmall, C_SUB, W - S(60), 0, S(50), S(30), L"v" APP_VER, 2);
    y = S(32);

    /* 디스크 목록 */
    for (i = 0; i < g_diskN && y < H - S(120); i++) {
        Disk *d = &g_disk[i];
        int k, mb = (int)((unsigned long long)d->total * d->bps / (1024 * 1024));
        rrect(x, y, w, S(40), S(8), C_CARD);
        _snwprintf(s, 200, L"%s  %s  %dMB", d->name, d->rom ? L"내장 롬" : L"다른 저장소 (백업 안 함)", mb);
        text(fBold, d->rom ? C_TEXT : C_SUB, x + S(10), y + S(3), w - S(20), S(18), s, 0);
        s[0] = 0;
        for (k = 0; k < d->nPart; k++) {
            wchar_t t[48];
            _snwprintf(t, 48, L"%s%s %dMB", k ? L" · " : L"", ptype_name(d->ptype[k]),
                       (int)((unsigned long long)d->plen[k] * d->bps / (1024 * 1024)));
            wcsncat(s, t, 199 - wcslen(s));
        }
        if (!d->nPart) wcscpy(s, L"파티션 표 없음");
        text(fSmall, C_SUB, x + S(10), y + S(21), w - S(20), S(16), s, 0);
        y += S(44);
    }
    if (g_diskN == 0) {
        rrect(x, y, w, S(40), S(8), C_CARD);
        text(fNorm, C_BAD, x + S(10), y, w - S(20), S(40), L"디스크를 읽을 수 없습니다 (아래 설명 참고)", 0);
        y += S(44);
    }
    {
        unsigned long long fr = IS_PREVIEW ? 7400ull * 1024 * 1024 : card_free();
        if (g_card[0]) _snwprintf(s, 200, L"메모리카드 남은 공간 %d.%dGB", (int)(fr / (1024ull * 1024 * 1024)),
                                  (int)(fr % (1024ull * 1024 * 1024) * 10 / (1024ull * 1024 * 1024)));
        else wcscpy(s, L"메모리카드가 없습니다 - 넣고 [다시 찾기]");
        text(fSmall, g_card[0] ? C_SUB : C_BAD, S(12), y, w, S(18), s, 0);
        y += S(20);
    }

    /* 진행 */
    rrect(x, y, w, S(44), S(8), C_CARD);
    {
        COLORREF sc;
        EnterCriticalSection(&g_cs);
        wcscpy(s, g_stat[0] ? g_stat : (g_last[0] ? L"메모리카드에 백업이 있습니다" : L"아직 백업이 없습니다"));
        sc = g_statColor == 1 ? C_OK : g_statColor == 2 ? C_BAD : C_TEXT;
        LeaveCriticalSection(&g_cs);
        text(fSmall, sc, x + S(10), y + S(3), w - S(20), S(20), s, 0);
    }
    {
        int bw = w - S(20), pw = busy ? (int)((long long)bw * g_pct / 1000) : (g_statColor == 1 ? bw : 0);
        rrect(x + S(10), y + S(27), bw, S(8), S(4), C_SEP);
        if (pw > S(8)) rrect(x + S(10), y + S(27), pw, S(8), S(4), busy == 2 ? C_ACCENT : C_OK);
    }
    y += S(50);

    if (busy) {
        button(x, y, w, S(34), B_CANCEL, L"취소", C_PRESS, C_TEXT, 1);
        y += S(40);
    } else {
        int bw = (w - S(6)) / 2, anyRom = 0;
        for (i = 0; i < g_diskN; i++) if (g_disk[i].rom) anyRom = 1;
        button(x, y, bw, S(34), B_BACKUP, L"메모리카드에 백업", C_ACCENT, C_TEXT, anyRom && g_card[0]);
        button(x + bw + S(6), y, bw, S(34), B_SEND, L"PC로 보내기", C_CARD, C_TEXT, g_last[0] != 0);
        y += S(40);
        button(x, y, bw, S(28), B_RESCAN, L"다시 찾기", C_CARD, C_SUB, 1);
        button(x + bw + S(6), y, bw, S(28), B_QUIT, L"끝내기", C_CARD, C_SUB, 1);
        y += S(34);
    }
    para(fSmall, C_DIM, S(12), y, w - S(4),
         L"롬을 읽기만 하고 아무것도 바꾸지 않습니다. 충전기를 꽂고 하세요 (약 5~10분).");

    if (g_toast[0] && GetTickCount() < g_toastUntil) {
        int tw = W - S(24), th = S(34), ty = H - th - S(14);
        rrect((W - tw) / 2, ty, tw, th, S(10), RGB(60, 60, 70));
        text(fBold, C_TEXT, (W - tw) / 2 + S(8), ty, tw - S(16), th, g_toast, 1);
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

#ifndef PREVIEW_W
void WINAPI SystemIdleTimerReset(void);
#endif
static void keep_awake(void)
{
    /* 백업 중에 잠들지 않게 */
    SystemIdleTimerReset();
}

static void act(int id)
{
    HANDLE t;
    switch (id) {
    case B_BACKUP:
        if (g_busy) break;
        if (IS_PREVIEW) { set_stat(1, L"백업 끝: 20261212_2010"); wcscpy(g_last, L"\\Storage Card\\M480RomBackup\\20261212_2010"); break; }
        g_busy = 1; g_cancel = 0; g_pct = 0;
        set_stat(0, L"백업 시작...");
        t = CreateThread(NULL, 0, backup_thread, NULL, 0, NULL);
        if (t) CloseHandle(t); else g_busy = 0;
        SetTimer(g_hwnd, 9, 20000, NULL);
        break;
    case B_SEND:
        if (g_busy || !g_last[0]) break;
        if (IS_PREVIEW) { g_busy = 2; g_pct = 420; set_stat(0, L"PC로 보내는 중 107 / 254MB"); break; }
        g_busy = 2; g_cancel = 0; g_pct = 0;
        t = CreateThread(NULL, 0, send_thread, NULL, 0, NULL);
        if (t) CloseHandle(t); else g_busy = 0;
        SetTimer(g_hwnd, 9, 20000, NULL);
        break;
    case B_CANCEL: g_cancel = 1; break;
    case B_RESCAN:
        find_card(g_card);
        scan_disks();
        find_last();
        toast(g_diskN ? L"다시 찾았습니다" : L"디스크를 못 찾았습니다");
        break;
    case B_QUIT:
        if (!g_busy) { sip_button(0); PostQuitMessage(0); }
        break;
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
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: W = LOWORD(lp); H = HIWORD(lp); redraw(); return 0;
    case WM_PROG: redraw(); return 0;
    case WM_DONE: KillTimer(hwnd, 9); redraw(); return 0;
    case WM_TIMER:
        if (wp == T_TOAST) {
            if (GetTickCount() >= g_toastUntil) { KillTimer(hwnd, T_TOAST); g_toast[0] = 0; }
            redraw();
        } else if (wp == T_SIP) {
            KillTimer(hwnd, T_SIP);
            if (GetForegroundWindow() == hwnd) sip_button(1);
        } else if (wp == 9) {
            if (g_busy) keep_awake(); else KillTimer(hwnd, 9);
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) { sip_button(1); SetTimer(hwnd, T_SIP, 300, NULL); }
        else sip_button(0);
        break;
    case WM_LBUTTONDOWN:
        g_down = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        SetCapture(hwnd);
        redraw();
        return 0;
    case WM_LBUTTONUP: {
        int id = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        ReleaseCapture();
        if (id > 0 && id == g_down) act(id);
        g_down = -1;
        redraw();
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_TSOFT1 || wp == VK_RETURN) act(g_busy ? B_CANCEL : B_BACKUP);
        else if (wp == VK_TSOFT2) act(B_SEND);
        else if (wp == VK_ESCAPE || wp == VK_BACK) act(g_busy ? B_CANCEL : B_QUIT);
        return 0;
    case WM_CLOSE:
        if (!g_busy) { sip_button(0); PostQuitMessage(0); }
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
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
    WSADATA wd;
    HMODULE hm;
    (void)hPrev; (void)cmd;
    prev = FindWindowW(APP_CLASS, NULL);
    if (prev) { SetForegroundWindow(prev); return 0; }
    g_inst = hInst;
    InitializeCriticalSection(&g_cs);
    WSAStartup(MAKEWORD(1, 1), &wd);
    hm = LoadLibraryW(L"coredll.dll");
    if (hm) pOpenStore = (PFN_OpenStore)GetProcAddressW(hm, L"OpenStore");
    hm = LoadLibraryW(L"aygshell.dll");
    if (hm) pFullScreen = (PFN_FullScreen)GetProcAddressW(hm, L"SHFullScreen");

    sdc = GetDC(NULL);
    g_scale = GetDeviceCaps(sdc, LOGPIXELSY) >= 150 ? 2 : 1;
    ReleaseDC(NULL, sdc);
    fBig = make_font(S(24), 1);
    fHead = make_font(S(16), 1);
    fBold = make_font(S(13), 1);
    fNorm = make_font(S(13), 0);
    fSmall = make_font(S(11), 0);

    find_card(g_card);
    scan_disks();
    find_last();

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
    if (PREVIEW_SCR == 1) act(B_BACKUP);
    if (PREVIEW_SCR == 2) { act(B_BACKUP); act(B_SEND); }
#else
    g_hwnd = CreateWindowW(APP_CLASS, APP_TITLE, WS_VISIBLE | WS_CLIPCHILDREN,
                           wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top, NULL, NULL, hInst, NULL);
#endif
    if (!g_hwnd) return 0;
    ShowWindow(g_hwnd, show ? show : SW_SHOW);
    UpdateWindow(g_hwnd);
    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
