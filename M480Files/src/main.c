/*
 * M480Files - SCH-M480(WM6.1)용 파일 탐색기 (아이폰 '파일' 앱 모양)
 *
 *  - 둘러보기: 위치(내 기기·저장 카드·내 문서), 즐겨찾기, 최근 삭제된 항목
 *  - 최근 항목: 이 앱으로 연 파일
 *  - 폴더: 큰 제목, 검색, 목록/아이콘 보기, 정렬(이름·날짜·크기·종류), 자연스러운 숫자 순서
 *  - 꾹 누르기(또는 오른쪽 방향키): 열기·이름 변경·복제·이동·복사·압축·압축 풀기·즐겨찾기·정보·삭제
 *  - 선택: 여러 개 골라 복사·이동·압축·삭제
 *  - 이동/복사: '위치 고르기' 화면에서 폴더를 찾아 들어가 [이동] (다른 카드로도, 진행 표시·취소)
 *  - 압축: ZIP·7Z·RAR(RAR5 포함)·TAR·GZ·TGZ 풀기 / 안을 들여다보고 파일 하나만 열기, ZIP 만들기
 *  - 휴지통(최근 삭제된 항목): 지운 것 되살리기
 *  - 소프트키: 왼쪽 = 선택/모두 선택/취소, 오른쪽 = 메뉴/완료/확인 (화면 아래 구석에 이름 표시)
 *  - 스크롤 버튼: 오른쪽 아래 ▲▼ (불투명/반투명/숨김), 누르고 있으면 빨라짐
 */
#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "arc.h"

#define APP_CLASS L"M480FilesWnd"
#define APP_TITLE L"파일"
#define APP_VER   L"1.0"

#ifndef MOD_KEYUP
#define MOD_KEYUP 0x1000
#endif
#define HK_SOFT1 0xB101
#define HK_SOFT2 0xB102
#define WM_APP_PROG  (WM_APP + 1)
#define WM_APP_DONE  (WM_APP + 2)
#define WM_APP_INFO  (WM_APP + 3)
#define ID_EDIT 1001

/* ------------------------------------------------------------------ 색 */
typedef struct {
    COLORREF bg, group, cell, text, sub, sep, accent, red, bar, barline, search, press, dim, folder, folderTab, ok;
} Theme;
static const Theme T_LIGHT = {
    RGB(255,255,255), RGB(242,242,247), RGB(255,255,255), RGB(0,0,0), RGB(138,138,142), RGB(218,218,222),
    RGB(0,122,255), RGB(255,59,48), RGB(248,248,250), RGB(204,204,208), RGB(228,228,233), RGB(222,222,228),
    RGB(190,190,196), RGB(98,178,244), RGB(70,150,226), RGB(52,199,89)
};
static const Theme T_DARK = {
    RGB(0,0,0), RGB(0,0,0), RGB(28,28,30), RGB(255,255,255), RGB(142,142,147), RGB(56,56,58),
    RGB(10,132,255), RGB(255,69,58), RGB(22,22,24), RGB(50,50,54), RGB(36,36,40), RGB(58,58,62),
    RGB(90,90,96), RGB(80,166,240), RGB(56,136,214), RGB(48,209,88)
};
static Theme C;

/* ------------------------------------------------------------------ 전역 */
static HWND g_hwnd, g_edit;
static HINSTANCE g_inst;
static wchar_t g_exeDir[MAX_PATH];
static int g_scale = 1;
#define S(x) ((x) * g_scale)
static int W, H;
static HFONT fTitle, fNav, fNavB, fRow, fRowB, fSub, fSmall, fTab, fBadge, fHead, fMenu;

/* 설정 */
static struct {
    int dark;
    int sbMode;       /* 0 불투명, 1 반투명, 2 숨김 */
    int useTrash;     /* 1: 지우면 휴지통으로 */
    int conflict;     /* 0 둘 다 남기기, 1 덮어쓰기, 2 건너뛰기 */
    int hidden;       /* 숨김 파일 보기 */
    int sort;         /* 0 이름, 1 날짜, 2 크기, 3 종류 */
    int grid;         /* 아이콘 보기 */
    int level;        /* 압축 정도 0 빠르게(1) 1 보통(5) 2 작게(9) */
    int folderFirst;
} g_set = { 0, 0, 1, 0, 0, 0, 0, 0, 1 };

#define MAX_REC 40
#define MAX_FAV 30
static wchar_t *g_rec[MAX_REC];
static int g_recN;
static wchar_t *g_fav[MAX_FAV];
static int g_favN;

/* 항목 */
enum { IK_FILE, IK_LOC, IK_FAV, IK_TRASH, IK_SET, IK_HEADER };
enum { LOC_DEVICE, LOC_CARD, LOC_DOCS };
typedef struct {
    wchar_t *path;      /* 전체 경로 (압축 보기: 압축 안 경로) */
    const wchar_t *name;
    wchar_t *label;     /* 보이는 이름 (NULL이면 name) */
    wchar_t *sub2;      /* 따로 보이는 둘째 줄 (휴지통 원래 위치 등) */
    u64 size;
    FILETIME mt;
    DWORD attr;
    int isdir, kind, loc, arcIdx, sel, nsub;
} Item;

static Item *g_it;
static int g_itN, g_itCap;
static int *g_vis;          /* 보이는 항목 번호 (검색·숨김 거른 뒤) */
static int g_visN;

/* 화면 */
enum { V_BROWSE, V_FOLDER, V_RECENT, V_ARCHIVE, V_TRASH, V_SETTINGS };
typedef struct {
    int view;
    wchar_t path[MAX_PATH];     /* 폴더 / 압축 파일 */
    wchar_t inner[MAX_PATH];    /* 압축 안 위치 */
    int scroll;
    int focus;
} Nav;
#define MAX_DEPTH 48
static Nav g_nav[MAX_DEPTH];
static int g_depth;             /* g_nav[g_depth] = 지금 */
static int g_tab = 1;           /* 0 최근 항목, 1 둘러보기 */
#define CUR (g_nav[g_depth])

static Archive *g_arc;          /* 열려 있는 압축 파일 */
static wchar_t g_arcPath[MAX_PATH];

static int g_selMode;
static int g_selCount;
static wchar_t g_query[128];
static int g_searchOn;

/* 위치 고르기 (이동·복사·풀기 대상) */
enum { PK_NONE, PK_MOVE, PK_COPY, PK_EXTRACT };
static struct {
    int op;
    wchar_t **src;
    int n;
    int *arcSel, arcSelN, arcStrip;
    wchar_t arcFile[MAX_PATH];
    Nav saved[MAX_DEPTH];
    int savedDepth, savedTab, savedSel;
} g_pick;

/* 겹쳐 뜨는 것들 */
enum { OV_NONE, OV_MENU, OV_INPUT, OV_CONFIRM, OV_PROGRESS, OV_INFO };
static int g_ov;
typedef struct { const wchar_t *label; int id; int red; int check; int sepAfter; } MenuItem;
static MenuItem g_menu[24];
static int g_menuN;
static wchar_t g_menuTitle[MAX_PATH];
static int g_menuTarget = -1;   /* 메뉴가 가리키는 항목 (g_it 번호, -1: 선택한 것들/폴더) */
static int g_ovFocus;
static int g_inputKind;         /* 1 이름 변경, 2 새 폴더, 3 ZIP 이름 */
static wchar_t g_inputTitle[64], g_inputMsg[128];
static int g_confirmKind;       /* 1 삭제, 2 휴지통 비우기, 3 영구 삭제 */
static wchar_t g_confirmTitle[96], g_confirmMsg[160], g_confirmBtn[16];

/* 정보 */
static struct {
    wchar_t path[MAX_PATH];
    int isdir, busy;
    u64 size;
    int files, dirs;
    FILETIME ct, mt;
    DWORD attr;
    int gen;
} g_info;

static wchar_t g_toast[160];
static DWORD g_toastUntil;

/* 스크롤 */
static int g_scroll, g_listTop, g_listBot;
static int g_focus = -1, g_keyMode;

/* 손가락 */
static int t_down, t_moved, t_x0, t_y0, t_lastY, t_scroll0, t_hit = -1, t_long, t_vel;
static DWORD t_lastT;

/* 눌림 영역 */
enum { H_NONE, H_ROW, H_BACK, H_NAVR, H_NAVL2, H_TAB, H_SOFTL, H_SOFTR, H_SEARCH, H_SEARCHX, H_TOOL,
       H_MENUITEM, H_OVBG, H_BTN, H_SBUP, H_SBDN, H_PICKNEW, H_SETROW };
typedef struct { RECT r; int id, arg; } Hit;
static Hit g_hit[256];
static int g_hitN;
static int g_pressId = -1, g_pressArg = -1;

/* 작업 */
enum { OP_COPY = 1, OP_MOVE, OP_DELETE, OP_TRASH, OP_ZIP, OP_UNZIP, OP_RESTORE, OP_EMPTY, OP_PURGE };
typedef struct {
    int op;
    wchar_t **src;
    int n;
    wchar_t dest[MAX_PATH];
    wchar_t arcFile[MAX_PATH];
    int *sel, nsel, strip;
    int sameDir;              /* 복제: 같은 폴더에 둘 다 남기기 */
    volatile int cancel;
    volatile u64 done, total;
    volatile int files;
    wchar_t cur[MAX_PATH];
    wchar_t err[256];
    wchar_t result[MAX_PATH];  /* 만든 것 (압축·풀기 결과) */
    int ok;
    DWORD lastPost;
} Job;
static Job *g_job;
static wchar_t g_progTitle[64];

static void redraw(void) { InvalidateRect(g_hwnd, NULL, FALSE); }
static void reload(int keepScroll);
static void paint_all(HDC hdc);

/* ------------------------------------------------------------------ 글자 도우미 */
static wchar_t *wdup(const wchar_t *s)
{
    size_t n = wcslen(s) + 1;
    wchar_t *d = (wchar_t *)malloc(n * sizeof(wchar_t));
    if (d) memcpy(d, s, n * sizeof(wchar_t));
    return d;
}

static void path_join(wchar_t *out, const wchar_t *dir, const wchar_t *name)
{
    int n = (int)wcslen(dir);
    if (n && dir[n - 1] == L'\\') _snwprintf(out, MAX_PATH - 1, L"%s%s", dir, name);
    else _snwprintf(out, MAX_PATH - 1, L"%s\\%s", dir, name);
    out[MAX_PATH - 1] = 0;
}

static const wchar_t *base_name(const wchar_t *p)
{
    const wchar_t *s = wcsrchr(p, L'\\');
    return s ? s + 1 : p;
}

static void parent_dir(const wchar_t *p, wchar_t *out)
{
    wchar_t *s;
    wcsncpy(out, p, MAX_PATH - 1);
    out[MAX_PATH - 1] = 0;
    s = wcsrchr(out, L'\\');
    if (s && s != out) *s = 0;
    else wcscpy(out, L"\\");
}

static const wchar_t *ext_of(const wchar_t *n)
{
    const wchar_t *d = wcsrchr(n, L'.');
    if (!d || d == n) return L"";
    return d + 1;
}

static int ext_in(const wchar_t *n, const wchar_t *const *list)
{
    const wchar_t *e = ext_of(n);
    int i;
    if (!e[0]) return 0;
    for (i = 0; list[i]; i++) if (!_wcsicmp(e, list[i])) return 1;
    return 0;
}

static void fmt_size(u64 v, wchar_t *out)
{
    if (v < 1000) _snwprintf(out, 31, L"%u바이트", (unsigned)v);
    else if (v < 1000 * 1000) _snwprintf(out, 31, L"%uKB", (unsigned)((v + 512) / 1024));
    else if (v < (u64)1000 * 1000 * 1000) {
        unsigned x = (unsigned)(v * 10 / (1024 * 1024));
        _snwprintf(out, 31, L"%u.%uMB", x / 10, x % 10);
    } else {
        unsigned x = (unsigned)(v * 100 / ((u64)1024 * 1024 * 1024));
        _snwprintf(out, 31, L"%u.%02uGB", x / 100, x % 100);
    }
    out[31] = 0;
}

static void fmt_date(const FILETIME *ft, wchar_t *out)
{
    FILETIME lf;
    SYSTEMTIME st, now;
    out[0] = 0;
    if (!ft->dwHighDateTime && !ft->dwLowDateTime) return;
    if (!FileTimeToLocalFileTime(ft, &lf) || !FileTimeToSystemTime(&lf, &st)) return;
    GetLocalTime(&now);
    if (st.wYear == now.wYear && st.wMonth == now.wMonth && st.wDay == now.wDay)
        _snwprintf(out, 31, L"오늘 %s %d:%02d", st.wHour < 12 ? L"오전" : L"오후", st.wHour % 12 ? st.wHour % 12 : 12, st.wMinute);
    else
        _snwprintf(out, 31, L"%d. %d. %d.", st.wYear, st.wMonth, st.wDay);
    out[31] = 0;
}

/* 숫자를 숫자로 비교하는 이름 순서 (1, 2, 10) */
static int ncmp(const wchar_t *a, const wchar_t *b)
{
    while (*a && *b) {
        if (*a >= L'0' && *a <= L'9' && *b >= L'0' && *b <= L'9') {
            const wchar_t *a0, *b0;
            int la, lb;
            while (*a == L'0' && a[1] >= L'0' && a[1] <= L'9') a++;
            while (*b == L'0' && b[1] >= L'0' && b[1] <= L'9') b++;
            a0 = a; b0 = b;
            while (*a >= L'0' && *a <= L'9') a++;
            while (*b >= L'0' && *b <= L'9') b++;
            la = (int)(a - a0); lb = (int)(b - b0);
            if (la != lb) return la - lb;
            for (; a0 < a; a0++, b0++) if (*a0 != *b0) return *a0 - *b0;
        } else {
            wchar_t ca = *a, cb = *b;
            if (ca >= L'A' && ca <= L'Z') ca += 32;
            if (cb >= L'A' && cb <= L'Z') cb += 32;
            if (ca != cb) return ca - cb;
            a++; b++;
        }
    }
    return *a - *b;
}

/* ------------------------------------------------------------------ 종류 */
enum { FT_FOLDER, FT_IMAGE, FT_AUDIO, FT_VIDEO, FT_ARCHIVE, FT_TEXT, FT_DOC, FT_APP, FT_GAME, FT_WEB, FT_OTHER };
static const wchar_t *E_IMG[] = { L"jpg", L"jpeg", L"png", L"gif", L"bmp", L"webp", L"ico", NULL };
static const wchar_t *E_AUD[] = { L"mp3", L"wav", L"wma", L"m4a", L"aac", L"ogg", L"flac", L"mid", L"midi", L"amr", NULL };
static const wchar_t *E_VID[] = { L"mp4", L"avi", L"3gp", L"wmv", L"mkv", L"mpg", L"mov", L"flv", L"asf", NULL };
static const wchar_t *E_ARC[] = { L"zip", L"7z", L"rar", L"tar", L"gz", L"tgz", L"cbz", L"cbr", L"cb7", L"alz", L"egg", NULL };
static const wchar_t *E_TXT[] = { L"txt", L"log", L"ini", L"cfg", L"md", L"csv", L"xml", L"json", L"c", L"h", NULL };
static const wchar_t *E_DOC[] = { L"doc", L"docx", L"xls", L"xlsx", L"ppt", L"pptx", L"pdf", L"hwp", L"rtf", L"pwi", L"psw", NULL };
static const wchar_t *E_APP[] = { L"exe", L"cab", L"lnk", L"dll", L"mui", NULL };
static const wchar_t *E_GAME[] = { L"gba", L"gb", L"gbc", L"nes", L"sfc", L"smc", L"md", L"gen", L"iso", L"cso", L"bin", L"cue", L"sav", L"jar", L"jad", NULL };
static const wchar_t *E_WEB[] = { L"htm", L"html", L"url", L"mht", NULL };

static int ftype(const Item *it)
{
    if (it->isdir) return FT_FOLDER;
    if (ext_in(it->name, E_IMG)) return FT_IMAGE;
    if (ext_in(it->name, E_AUD)) return FT_AUDIO;
    if (ext_in(it->name, E_VID)) return FT_VIDEO;
    if (ext_in(it->name, E_ARC)) return FT_ARCHIVE;
    if (ext_in(it->name, E_TXT)) return FT_TEXT;
    if (ext_in(it->name, E_DOC)) return FT_DOC;
    if (ext_in(it->name, E_APP)) return FT_APP;
    if (ext_in(it->name, E_GAME)) return FT_GAME;
    if (ext_in(it->name, E_WEB)) return FT_WEB;
    return FT_OTHER;
}

static COLORREF ftype_color(int t)
{
    switch (t) {
    case FT_IMAGE: return RGB(52, 170, 90);
    case FT_AUDIO: return RGB(250, 60, 90);
    case FT_VIDEO: return RGB(150, 80, 220);
    case FT_ARCHIVE: return RGB(150, 120, 90);
    case FT_TEXT: return RGB(120, 120, 128);
    case FT_DOC: return RGB(40, 110, 230);
    case FT_APP: return RGB(70, 70, 80);
    case FT_GAME: return RGB(245, 140, 30);
    case FT_WEB: return RGB(20, 160, 200);
    }
    return RGB(150, 150, 158);
}

/* ------------------------------------------------------------------ 설정 파일 */
static void settings_path(wchar_t *out) { path_join(out, g_exeDir, L"M480Files.ini"); }

static void save_settings(void)
{
    wchar_t p[MAX_PATH], line[MAX_PATH + 16];
    HANDLE f;
    DWORD w;
    int i;
    settings_path(p);
    f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    WriteFile(f, "\xFF\xFE", 2, &w, NULL);
#define PUTL(...) do { _snwprintf(line, MAX_PATH + 15, __VA_ARGS__); line[MAX_PATH + 15] = 0; WriteFile(f, line, (DWORD)wcslen(line) * 2, &w, NULL); } while (0)
    PUTL(L"dark=%d\r\nsb=%d\r\ntrash=%d\r\nconflict=%d\r\nhidden=%d\r\nsort=%d\r\ngrid=%d\r\nlevel=%d\r\nfolderfirst=%d\r\n",
         g_set.dark, g_set.sbMode, g_set.useTrash, g_set.conflict, g_set.hidden, g_set.sort, g_set.grid, g_set.level, g_set.folderFirst);
    for (i = 0; i < g_favN; i++) PUTL(L"fav=%s\r\n", g_fav[i]);
    for (i = 0; i < g_recN; i++) PUTL(L"rec=%s\r\n", g_rec[i]);
#undef PUTL
    CloseHandle(f);
}

static int load_settings(void)
{
    wchar_t p[MAX_PATH];
    HANDLE f;
    DWORD sz, got;
    wchar_t *buf, *s;
    settings_path(p);
    f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    sz = GetFileSize(f, NULL);
    if (sz > 200000) { CloseHandle(f); return 0; }
    buf = (wchar_t *)calloc(sz / 2 + 2, sizeof(wchar_t));
    if (!buf) { CloseHandle(f); return 0; }
    ReadFile(f, buf, sz, &got, NULL);
    CloseHandle(f);
    s = buf;
    if (*s == 0xFEFF) s++;
    while (*s) {
        wchar_t *e = s, *eq;
        while (*e && *e != L'\n') e++;
        if (*e) *e++ = 0;
        if (e - s > 1 && e[-2] == L'\r') e[-2] = 0;
        { size_t L = wcslen(s); if (L && s[L - 1] == L'\r') s[L - 1] = 0; }
        eq = wcschr(s, L'=');
        if (eq) {
            int v;
            *eq++ = 0;
            v = (int)wcstol(eq, NULL, 10);
            if (!wcscmp(s, L"dark")) g_set.dark = v;
            else if (!wcscmp(s, L"sb")) g_set.sbMode = v;
            else if (!wcscmp(s, L"trash")) g_set.useTrash = v;
            else if (!wcscmp(s, L"conflict")) g_set.conflict = v;
            else if (!wcscmp(s, L"hidden")) g_set.hidden = v;
            else if (!wcscmp(s, L"sort")) g_set.sort = v;
            else if (!wcscmp(s, L"grid")) g_set.grid = v;
            else if (!wcscmp(s, L"level")) g_set.level = v;
            else if (!wcscmp(s, L"folderfirst")) g_set.folderFirst = v;
            else if (!wcscmp(s, L"fav") && g_favN < MAX_FAV && eq[0]) g_fav[g_favN++] = wdup(eq);
            else if (!wcscmp(s, L"rec") && g_recN < MAX_REC && eq[0]) g_rec[g_recN++] = wdup(eq);
        }
        s = e;
    }
    free(buf);
    return 1;
}

static void recent_add(const wchar_t *path)
{
    int i;
    for (i = 0; i < g_recN; i++) if (!_wcsicmp(g_rec[i], path)) break;
    if (i < g_recN) { wchar_t *p = g_rec[i]; memmove(g_rec + 1, g_rec, i * sizeof(wchar_t *)); g_rec[0] = p; }
    else {
        if (g_recN == MAX_REC) free(g_rec[--g_recN]);
        memmove(g_rec + 1, g_rec, g_recN * sizeof(wchar_t *));
        g_rec[0] = wdup(path);
        g_recN++;
    }
    save_settings();
}

static int fav_index(const wchar_t *path)
{
    int i;
    for (i = 0; i < g_favN; i++) if (!_wcsicmp(g_fav[i], path)) return i;
    return -1;
}

/* ------------------------------------------------------------------ 저장 장치·휴지통 */
#define MAX_VOL 8
static wchar_t g_vol[MAX_VOL][MAX_PATH];   /* 카드들 ("\Storage Card") */
static int g_volN;

static void scan_volumes(void)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(L"\\*", &fd);
    g_volN = 0;
#ifdef PREVIEW_W
    if (h != INVALID_HANDLE_VALUE) FindClose(h);
    wcscpy(g_vol[0], L"\\Storage Card");
    g_volN = 1;
    return;
#endif
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY) && g_volN < MAX_VOL) {
            _snwprintf(g_vol[g_volN], MAX_PATH - 1, L"\\%s", fd.cFileName);
            g_volN++;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

/* 경로가 들어 있는 저장 장치 뿌리 ("\" 또는 "\Storage Card") */
static void volume_of(const wchar_t *p, wchar_t *out)
{
    int i;
    for (i = 0; i < g_volN; i++) {
        size_t n = wcslen(g_vol[i]);
        if (!_wcsnicmp(p, g_vol[i], n) && (p[n] == 0 || p[n] == L'\\')) { wcscpy(out, g_vol[i]); return; }
    }
    wcscpy(out, L"\\");
}

static void trash_dir(const wchar_t *vol, wchar_t *out)
{
    if (!wcscmp(vol, L"\\")) wcscpy(out, L"\\.M480Trash");
    else _snwprintf(out, MAX_PATH - 1, L"%s\\.M480Trash", vol), out[MAX_PATH - 1] = 0;
}

static int is_in_trash(const wchar_t *p)
{
    return wcsstr(p, L"\\.M480Trash\\") != NULL;
}

/* 휴지통 목록 파일: id<TAB>원래 경로<TAB>지운 시각(hex) */
static void trash_index_add(const wchar_t *tdir, const wchar_t *id, const wchar_t *orig)
{
    wchar_t ip[MAX_PATH], line[MAX_PATH * 2];
    HANDLE f;
    DWORD w;
    FILETIME now;
    SYSTEMTIME st;
    GetSystemTime(&st);
    SystemTimeToFileTime(&st, &now);
    path_join(ip, tdir, L"index.txt");
    f = CreateFileW(ip, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    if (GetFileSize(f, NULL) == 0) WriteFile(f, "\xFF\xFE", 2, &w, NULL);
    SetFilePointer(f, 0, NULL, FILE_END);
    _snwprintf(line, MAX_PATH * 2 - 1, L"%s\t%s\t%08X%08X\r\n", id, orig, (unsigned)now.dwHighDateTime, (unsigned)now.dwLowDateTime);
    line[MAX_PATH * 2 - 1] = 0;
    WriteFile(f, line, (DWORD)wcslen(line) * 2, &w, NULL);
    CloseHandle(f);
}

/* 목록 읽기: 줄마다 cb(id, orig, time) */
typedef void (*TrashCb)(void *ctx, const wchar_t *tdir, wchar_t *id, wchar_t *orig, FILETIME *t);
static void trash_index_read(const wchar_t *tdir, TrashCb cb, void *ctx)
{
    wchar_t ip[MAX_PATH], *buf, *s;
    HANDLE f;
    DWORD sz, got;
    path_join(ip, tdir, L"index.txt");
    f = CreateFileW(ip, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    sz = GetFileSize(f, NULL);
    buf = (wchar_t *)calloc(sz / 2 + 2, sizeof(wchar_t));
    if (!buf) { CloseHandle(f); return; }
    ReadFile(f, buf, sz, &got, NULL);
    CloseHandle(f);
    s = buf;
    if (*s == 0xFEFF) s++;
    while (*s) {
        wchar_t *e = s, *t1, *t2;
        while (*e && *e != L'\n') e++;
        if (*e) *e++ = 0;
        { size_t L = wcslen(s); if (L && s[L - 1] == L'\r') s[L - 1] = 0; }
        t1 = wcschr(s, L'\t');
        t2 = t1 ? wcschr(t1 + 1, L'\t') : NULL;
        if (t1 && t2) {
            FILETIME ft;
            unsigned long hi = 0, lo = 0;
            wchar_t hx[9];
            *t1 = 0; *t2 = 0;
            wcsncpy(hx, t2 + 1, 8); hx[8] = 0;
            hi = wcstoul(hx, NULL, 16);
            lo = wcslen(t2 + 1) >= 16 ? wcstoul(t2 + 9, NULL, 16) : 0;
            ft.dwHighDateTime = hi; ft.dwLowDateTime = lo;
            cb(ctx, tdir, s, t1 + 1, &ft);
        }
        s = e;
    }
    free(buf);
}

/* 한 줄 빼기 (id가 같은 줄) */
typedef struct { const wchar_t *skip; HANDLE f; } TrashRew;
static void trash_rew_cb(void *ctx, const wchar_t *tdir, wchar_t *id, wchar_t *orig, FILETIME *t)
{
    TrashRew *r = (TrashRew *)ctx;
    wchar_t line[MAX_PATH * 2];
    DWORD w;
    (void)tdir;
    if (r->skip && !_wcsicmp(id, r->skip)) return;
    _snwprintf(line, MAX_PATH * 2 - 1, L"%s\t%s\t%08X%08X\r\n", id, orig, (unsigned)t->dwHighDateTime, (unsigned)t->dwLowDateTime);
    line[MAX_PATH * 2 - 1] = 0;
    WriteFile(r->f, line, (DWORD)wcslen(line) * 2, &w, NULL);
}
static void trash_index_remove(const wchar_t *tdir, const wchar_t *id)
{
    wchar_t ip[MAX_PATH], tp[MAX_PATH];
    TrashRew r;
    DWORD w;
    path_join(ip, tdir, L"index.txt");
    path_join(tp, tdir, L"index.tmp");
    r.skip = id;
    r.f = CreateFileW(tp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (r.f == INVALID_HANDLE_VALUE) return;
    WriteFile(r.f, "\xFF\xFE", 2, &w, NULL);
    trash_index_read(tdir, trash_rew_cb, &r);
    CloseHandle(r.f);
    DeleteFileW(ip);
    MoveFileW(tp, ip);
}

/* ------------------------------------------------------------------ 항목 목록 */
static void items_clear(void)
{
    int i;
    for (i = 0; i < g_itN; i++) { free(g_it[i].path); free(g_it[i].label); free(g_it[i].sub2); }
    g_itN = 0;
    g_selCount = 0;
}

static Item *item_add(const wchar_t *path)
{
    Item *it;
    if (g_itN == g_itCap) {
        int nc = g_itCap ? g_itCap * 2 : 128;
        Item *ni = (Item *)realloc(g_it, nc * sizeof(Item));
        if (!ni) return NULL;
        g_it = ni; g_itCap = nc;
    }
    it = &g_it[g_itN];
    memset(it, 0, sizeof(*it));
    it->path = wdup(path);
    if (!it->path) return NULL;
    it->name = base_name(it->path);
    it->nsub = -1;
    it->arcIdx = -1;
    g_itN++;
    return it;
}

static int cmp_items(const void *pa, const void *pb)
{
    const Item *a = &g_it[*(const int *)pa], *b = &g_it[*(const int *)pb];
    int r = 0;
    if (a->kind != IK_FILE || b->kind != IK_FILE) return *(const int *)pa - *(const int *)pb;
    if (g_set.folderFirst && a->isdir != b->isdir) return a->isdir ? -1 : 1;
    switch (g_set.sort) {
    case 1: r = CompareFileTime(&b->mt, &a->mt); break;
    case 2: r = a->size < b->size ? 1 : a->size > b->size ? -1 : 0; break;
    case 3: r = ncmp(ext_of(a->name), ext_of(b->name)); break;
    }
    if (!r) r = ncmp(a->label ? a->label : a->name, b->label ? b->label : b->name);
    return r;
}

static int contains_ci(const wchar_t *s, const wchar_t *q)
{
    size_t n = wcslen(q);
    if (!n) return 1;
    for (; *s; s++) if (!_wcsnicmp(s, q, n)) return 1;
    return 0;
}

static void build_vis(void)
{
    int i;
    free(g_vis);
    g_vis = (int *)malloc((g_itN + 1) * sizeof(int));
    g_visN = 0;
    if (!g_vis) return;
    for (i = 0; i < g_itN; i++) {
        Item *it = &g_it[i];
        if (it->kind == IK_FILE && g_query[0] && !contains_ci(it->label ? it->label : it->name, g_query)) continue;
        if (it->kind == IK_HEADER && g_query[0]) continue;
        g_vis[g_visN++] = i;
    }
    if (CUR.view == V_FOLDER || CUR.view == V_ARCHIVE || CUR.view == V_TRASH)
        qsort(g_vis, g_visN, sizeof(int), cmp_items);
}

static void load_folder(const wchar_t *dir)
{
    wchar_t pat[MAX_PATH], p[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    path_join(pat, dir, L"*");
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        Item *it;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (!g_set.hidden && (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN))) continue;
        if (!_wcsicmp(fd.cFileName, L".M480Trash") || !_wcsicmp(fd.cFileName, L".M480Temp")) continue;
        path_join(p, dir, fd.cFileName);
        it = item_add(p);
        if (!it) break;
        it->isdir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        it->attr = fd.dwFileAttributes;
        it->size = ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        it->mt = fd.ftLastWriteTime;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void add_header(const wchar_t *t)
{
    Item *it = item_add(L"");
    if (!it) return;
    it->kind = IK_HEADER;
    it->label = wdup(t);
}

static void load_browse(void)
{
    Item *it;
    int i;
    wchar_t t[MAX_PATH];
    scan_volumes();
    add_header(L"위치");
    it = item_add(L"\\");
    if (it) { it->kind = IK_LOC; it->loc = LOC_DEVICE; it->isdir = 1; it->label = wdup(L"내 기기"); }
    for (i = 0; i < g_volN; i++) {
        it = item_add(g_vol[i]);
        if (it) { it->kind = IK_LOC; it->loc = LOC_CARD; it->isdir = 1; }
    }
    if (path_exists(L"\\My Documents")) {
        it = item_add(L"\\My Documents");
        if (it) { it->kind = IK_LOC; it->loc = LOC_DOCS; it->isdir = 1; it->label = wdup(L"내 문서"); }
    }
    it = item_add(L"");
    if (it) { it->kind = IK_TRASH; it->label = wdup(L"최근 삭제된 항목"); }
    if (g_favN) {
        add_header(L"즐겨찾기");
        for (i = 0; i < g_favN; i++) {
            it = item_add(g_fav[i]);
            if (it) { it->kind = IK_FAV; it->isdir = 1; }
        }
    }
    add_header(L"앱");
    it = item_add(L"");
    if (it) { it->kind = IK_SET; it->label = wdup(L"설정"); }
    (void)t;
}

static void load_recent(void)
{
    int i;
    for (i = 0; i < g_recN; i++) {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(g_rec[i], &fd);
        Item *it;
        if (h == INVALID_HANDLE_VALUE) continue;
        FindClose(h);
        it = item_add(g_rec[i]);
        if (!it) break;
        it->isdir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        it->size = ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        it->mt = fd.ftLastWriteTime;
        it->attr = fd.dwFileAttributes;
    }
}

/* 압축 안 보기: inner 아래 바로 있는 것만 (폴더는 이름에서 만들어 냄) */
static void load_archive(const wchar_t *inner)
{
    int i, n = arc_count(g_arc), pl = (int)wcslen(inner);
    for (i = 0; i < n; i++) {
        const ArcEnt *e = arc_ent(g_arc, i);
        const wchar_t *rest, *sl;
        wchar_t nm[MAX_PATH];
        int k, isdir;
        if (pl) {
            if (_wcsnicmp(e->name, inner, pl) || e->name[pl] != L'\\') continue;
            rest = e->name + pl + 1;
        } else rest = e->name;
        if (!rest[0]) continue;
        sl = wcschr(rest, L'\\');
        isdir = sl ? 1 : e->isdir;
        k = sl ? (int)(sl - rest) : (int)wcslen(rest);
        if (k >= MAX_PATH - pl - 2) continue;
        if (pl) { wcsncpy(nm, inner, pl); nm[pl] = L'\\'; wcsncpy(nm + pl + 1, rest, k); nm[pl + 1 + k] = 0; }
        else { wcsncpy(nm, rest, k); nm[k] = 0; }
        /* 이미 있나 (폴더) */
        if (isdir) {
            int j, dup = 0;
            for (j = 0; j < g_itN; j++) if (g_it[j].isdir && !_wcsicmp(g_it[j].path, nm)) { dup = 1; break; }
            if (dup) continue;
        }
        {
            Item *it = item_add(nm);
            if (!it) break;
            it->isdir = isdir;
            it->size = isdir ? 0 : e->size;
            it->mt = e->mtime;
            it->arcIdx = isdir ? -1 : i;
        }
    }
}

typedef struct { int dummy; } TrashLoad;
static void trash_load_cb(void *ctx, const wchar_t *tdir, wchar_t *id, wchar_t *orig, FILETIME *t)
{
    wchar_t p[MAX_PATH], par[MAX_PATH];
    DWORD a;
    Item *it;
    (void)ctx;
    path_join(p, tdir, id);
    a = GetFileAttributesW(p);
    if (a == 0xFFFFFFFF) return;
    it = item_add(p);
    if (!it) return;
    it->kind = IK_FILE;
    it->isdir = (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
    it->label = wdup(base_name(orig));
    parent_dir(orig, par);
    it->sub2 = wdup(par);
    it->mt = *t;
    if (!it->isdir) {
        HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) { DWORD hi = 0, lo = GetFileSize(h, &hi); it->size = ((u64)hi << 32) | lo; CloseHandle(h); }
    }
}

static void load_trash(void)
{
    wchar_t td[MAX_PATH];
    int i;
    scan_volumes();
    trash_dir(L"\\", td);
    trash_index_read(td, trash_load_cb, NULL);
    for (i = 0; i < g_volN; i++) { trash_dir(g_vol[i], td); trash_index_read(td, trash_load_cb, NULL); }
}

static void reload(int keepScroll)
{
    items_clear();
    switch (CUR.view) {
    case V_BROWSE: load_browse(); break;
    case V_FOLDER: load_folder(CUR.path); break;
    case V_RECENT: load_recent(); break;
    case V_ARCHIVE: if (g_arc) load_archive(CUR.inner); break;
    case V_TRASH: load_trash(); break;
    case V_SETTINGS: break;
    }
    build_vis();
    if (!keepScroll) { g_scroll = 0; g_focus = -1; }
    redraw();
}

/* ------------------------------------------------------------------ 그리기 기본 */
static HDC g_dc;
static HBITMAP g_bb;
static unsigned short *g_bbBits;
static int g_bbW, g_bbH, g_bbStride;

static void fill(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    RECT r;
    HBRUSH b;
    if (w <= 0 || h <= 0) return;
    SetRect(&r, x, y, x + w, y + h);
    b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

static void rrect(HDC dc, int x, int y, int w, int h, int rad, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c), ob;
    HPEN p = CreatePen(PS_SOLID, 1, c), op;
    ob = (HBRUSH)SelectObject(dc, b);
    op = (HPEN)SelectObject(dc, p);
    RoundRect(dc, x, y, x + w + 1, y + h + 1, rad * 2, rad * 2);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(b); DeleteObject(p);
}

static void rrect_line(HDC dc, int x, int y, int w, int h, int rad, COLORREF fillc, COLORREF line)
{
    HBRUSH b = CreateSolidBrush(fillc), ob;
    HPEN p = CreatePen(PS_SOLID, 1, line), op;
    ob = (HBRUSH)SelectObject(dc, b);
    op = (HPEN)SelectObject(dc, p);
    RoundRect(dc, x, y, x + w, y + h, rad * 2, rad * 2);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(b); DeleteObject(p);
}

static void circle(HDC dc, int cx, int cy, int r, COLORREF fillc, COLORREF line)
{
    HBRUSH b = CreateSolidBrush(fillc), ob;
    HPEN p = CreatePen(PS_SOLID, 1, line), op;
    ob = (HBRUSH)SelectObject(dc, b);
    op = (HPEN)SelectObject(dc, p);
    Ellipse(dc, cx - r, cy - r, cx + r + 1, cy + r + 1);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(b); DeleteObject(p);
}

static void line(HDC dc, int x0, int y0, int x1, int y1, int wd, COLORREF c)
{
    HPEN p = CreatePen(PS_SOLID, wd, c), op = (HPEN)SelectObject(dc, p);
    POINT pt[2];
    pt[0].x = x0; pt[0].y = y0; pt[1].x = x1; pt[1].y = y1;
    Polyline(dc, pt, 2);
    SelectObject(dc, op);
    DeleteObject(p);
}

static void poly(HDC dc, POINT *pt, int n, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c), ob = (HBRUSH)SelectObject(dc, b);
    HPEN p = CreatePen(PS_SOLID, 1, c), op = (HPEN)SelectObject(dc, p);
    Polygon(dc, pt, n);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(b); DeleteObject(p);
}

#define TL (DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX)
#define TC (DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX)
#define TR (DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX)
static int text(HDC dc, const wchar_t *s, int x, int y, int w, int h, HFONT f, COLORREF c, UINT fl)
{
    RECT r;
    HFONT of;
    SIZE sz;
    SetRect(&r, x, y, x + w, y + h);
    of = (HFONT)SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s, -1, &r, fl | DT_END_ELLIPSIS);
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    SelectObject(dc, of);
    return sz.cx;
}

static int text_w(HDC dc, const wchar_t *s, HFONT f)
{
    SIZE sz;
    HFONT of = (HFONT)SelectObject(dc, f);
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    SelectObject(dc, of);
    return sz.cx;
}

/* 백버퍼 위 색 섞기 (반투명) */
static unsigned short to565(COLORREF c) { return (unsigned short)(((GetRValue(c) >> 3) << 11) | ((GetGValue(c) >> 2) << 5) | (GetBValue(c) >> 3)); }
static void blend_rect(HDC dc, int x0, int y0, int x1, int y1, COLORREF col, int a)
{
    int x, y;
    unsigned short c = to565(col);
    int cr = c >> 11, cg = (c >> 5) & 63, cb = c & 31;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_bbW) x1 = g_bbW;
    if (y1 > g_bbH) y1 = g_bbH;
    if (x0 >= x1 || y0 >= y1) return;
    if (!g_bbBits || a >= 256) { fill(dc, x0, y0, x1 - x0, y1 - y0, col); return; }
    for (y = y0; y < y1; y++) {
        unsigned short *p = g_bbBits + y * g_bbStride;
        for (x = x0; x < x1; x++) {
            unsigned v = p[x];
            int r = v >> 11, g = (v >> 5) & 63, b = v & 31;
            r += ((cr - r) * a) >> 8;
            g += ((cg - g) * a) >> 8;
            b += ((cb - b) * a) >> 8;
            p[x] = (unsigned short)((r << 11) | (g << 5) | b);
        }
    }
}

static void add_hit(int x, int y, int w, int h, int id, int arg)
{
    if (g_hitN >= (int)(sizeof(g_hit) / sizeof(g_hit[0]))) return;
    SetRect(&g_hit[g_hitN].r, x, y, x + w, y + h);
    g_hit[g_hitN].id = id;
    g_hit[g_hitN].arg = arg;
    g_hitN++;
}

static int pressed(int id, int arg) { return g_pressId == id && g_pressArg == arg; }

/* ------------------------------------------------------------------ 그림 (아이콘) */
static void icon_chevron_left(HDC dc, int x, int cy, COLORREF c)
{
    int k = S(6);
    line(dc, x + k, cy - k, x, cy, S(2), c);
    line(dc, x, cy, x + k, cy + k, S(2), c);
}
static void icon_chevron_right(HDC dc, int x, int cy, COLORREF c)
{
    int k = S(4);
    line(dc, x, cy - k, x + k, cy, S(2) > 1 ? S(2) : 2, c);
    line(dc, x + k, cy, x, cy + k, S(2) > 1 ? S(2) : 2, c);
}

static void icon_folder(HDC dc, int x, int y, int w, int h, COLORREF body, COLORREF tab)
{
    int tw = w * 2 / 5, th = h / 6 + 1;
    rrect(dc, x, y, tw, th * 2, S(2), tab);
    rrect(dc, x, y + th, w, h - th, S(3), tab);
    rrect(dc, x, y + th + th / 2 + 1, w, h - th - th / 2 - 1, S(3), body);
}

static void icon_file(HDC dc, int x, int y, int w, int h, const wchar_t *name, int t)
{
    int fold = w / 3;
    POINT pt[5];
    COLORREF band = ftype_color(t);
    wchar_t ex[8];
    const wchar_t *e = ext_of(name);
    int i;
    pt[0].x = x; pt[0].y = y;
    pt[1].x = x + w - fold; pt[1].y = y;
    pt[2].x = x + w; pt[2].y = y + fold;
    pt[3].x = x + w; pt[3].y = y + h;
    pt[4].x = x; pt[4].y = y + h;
    poly(dc, pt, 5, g_set.dark ? RGB(70, 70, 76) : RGB(210, 210, 216));
    pt[0].x = x + 1; pt[0].y = y + 1;
    pt[1].x = x + w - fold; pt[1].y = y + 1;
    pt[2].x = x + w - 1; pt[2].y = y + fold;
    pt[3].x = x + w - 1; pt[3].y = y + h - 1;
    pt[4].x = x + 1; pt[4].y = y + h - 1;
    poly(dc, pt, 5, g_set.dark ? RGB(44, 44, 48) : RGB(255, 255, 255));
    /* 접힌 귀퉁이 */
    pt[0].x = x + w - fold; pt[0].y = y + 1;
    pt[1].x = x + w - fold; pt[1].y = y + fold;
    pt[2].x = x + w - 1; pt[2].y = y + fold;
    poly(dc, pt, 3, g_set.dark ? RGB(80, 80, 86) : RGB(220, 220, 226));
    /* 색 띠 + 확장자 */
    fill(dc, x + 1, y + h - h * 2 / 5, w - 2, h * 2 / 5 - 1, band);
    for (i = 0; i < 4 && e[i]; i++) ex[i] = (e[i] >= L'a' && e[i] <= L'z') ? e[i] - 32 : e[i];
    ex[i] = 0;
    if (!ex[0]) wcscpy(ex, t == FT_FOLDER ? L"" : L"—");
    text(dc, ex, x, y + h - h * 2 / 5, w, h * 2 / 5 - 1, fBadge, RGB(255, 255, 255), TC);
    if (t == FT_AUDIO) {                     /* 음표 */
        int cx = x + w / 2, cy = y + h / 3;
        circle(dc, cx - S(2), cy + S(3), S(2), band, band);
        fill(dc, cx, cy - S(4), S(1) > 0 ? S(1) + 1 : 2, S(7), band);
    } else if (t == FT_IMAGE) {              /* 산 */
        POINT m[3];
        m[0].x = x + S(4); m[0].y = y + h / 2 + S(1);
        m[1].x = x + w / 2 - S(1); m[1].y = y + S(6);
        m[2].x = x + w - S(4); m[2].y = y + h / 2 + S(1);
        poly(dc, m, 3, band);
    } else if (t == FT_ARCHIVE) {            /* 지퍼 */
        int k;
        for (k = 0; k < 4; k++) fill(dc, x + w / 2 - S(2) + (k & 1) * S(2), y + S(2) + k * S(3), S(2), S(2), band);
    } else if (t == FT_VIDEO) {
        POINT m[3];
        m[0].x = x + w / 2 - S(3); m[0].y = y + S(5);
        m[1].x = x + w / 2 + S(4); m[1].y = y + S(9);
        m[2].x = x + w / 2 - S(3); m[2].y = y + S(13);
        poly(dc, m, 3, band);
    } else if (t == FT_TEXT || t == FT_DOC) {
        int k;
        for (k = 0; k < 3; k++) fill(dc, x + S(4), y + S(5) + k * S(3), w - S(10) - (k == 2 ? S(4) : 0), 1, band);
    }
}

static void icon_device(HDC dc, int cx, int cy, COLORREF c)
{
    rrect(dc, cx - S(6), cy - S(9), S(12), S(18), S(2), c);
    fill(dc, cx - S(4), cy - S(6), S(8), S(10), C.cell);
    fill(dc, cx - S(1), cy + S(6), S(2), S(1), C.cell);
}
static void icon_card(HDC dc, int cx, int cy, COLORREF c)
{
    POINT pt[5];
    pt[0].x = cx - S(6); pt[0].y = cy - S(5);
    pt[1].x = cx - S(2); pt[1].y = cy - S(9);
    pt[2].x = cx + S(6); pt[2].y = cy - S(9);
    pt[3].x = cx + S(6); pt[3].y = cy + S(9);
    pt[4].x = cx - S(6); pt[4].y = cy + S(9);
    poly(dc, pt, 5, c);
    {
        int k;
        for (k = 0; k < 3; k++) fill(dc, cx - S(1) + k * S(2) + k, cy - S(7), S(1) > 0 ? S(1) : 1, S(4), C.cell);
    }
}
static void icon_trash(HDC dc, int cx, int cy, COLORREF c)
{
    fill(dc, cx - S(7), cy - S(7), S(14), S(2), c);
    fill(dc, cx - S(2), cy - S(9), S(4), S(2), c);
    rrect(dc, cx - S(5), cy - S(4), S(10), S(13), S(1), c);
    fill(dc, cx - S(2), cy - S(2), 1, S(9), C.cell);
    fill(dc, cx + S(1), cy - S(2), 1, S(9), C.cell);
}
static void icon_gear(HDC dc, int cx, int cy, COLORREF c)
{
    int k;
    for (k = 0; k < 4; k++) {
        if (k == 0) fill(dc, cx - S(2), cy - S(9), S(4), S(18), c);
        if (k == 1) fill(dc, cx - S(9), cy - S(2), S(18), S(4), c);
    }
    line(dc, cx - S(6), cy - S(6), cx + S(6), cy + S(6), S(4), c);
    line(dc, cx + S(6), cy - S(6), cx - S(6), cy + S(6), S(4), c);
    circle(dc, cx, cy, S(6), c, c);
    circle(dc, cx, cy, S(2), C.cell, C.cell);
}
static void icon_clock(HDC dc, int cx, int cy, COLORREF c, COLORREF bg)
{
    circle(dc, cx, cy, S(8), c, c);
    circle(dc, cx, cy, S(6), bg, bg);
    fill(dc, cx, cy - S(4), S(1) + 1, S(5), c);
    fill(dc, cx, cy, S(3), S(1) + 1, c);
}
static void icon_search(HDC dc, int cx, int cy, COLORREF c, COLORREF bg)
{
    circle(dc, cx - S(1), cy - S(1), S(4), c, c);
    circle(dc, cx - S(1), cy - S(1), S(3) - 1, bg, bg);
    line(dc, cx + S(2), cy + S(2), cx + S(5), cy + S(5), S(2), c);
}
static void icon_check(HDC dc, int cx, int cy, COLORREF c)
{
    line(dc, cx - S(4), cy, cx - S(1), cy + S(3), S(2), c);
    line(dc, cx - S(1), cy + S(3), cx + S(4), cy - S(3), S(2), c);
}
static void icon_dots(HDC dc, int cx, int cy, COLORREF c)
{
    circle(dc, cx, cy, S(9), C.bg, c);
    circle(dc, cx - S(4), cy, S(1), c, c);
    circle(dc, cx, cy, S(1), c, c);
    circle(dc, cx + S(4), cy, S(1), c, c);
}

/* ------------------------------------------------------------------ 배치 */
#define NAV_H    S(30)
#define TAB_H    S(38)
#define TITLE_H  S(32)
#define SEARCH_H S(32)
#define ROW_H    S(40)
#define GROW_H   S(38)
#define HEAD_H   S(28)
#define GRID_H   S(84)

static int view_has_search(void) { return CUR.view == V_FOLDER || CUR.view == V_ARCHIVE || CUR.view == V_RECENT || CUR.view == V_TRASH; }
static int view_grouped(void) { return CUR.view == V_BROWSE || CUR.view == V_SETTINGS; }
static int view_grid(void) { return g_set.grid && (CUR.view == V_FOLDER || CUR.view == V_ARCHIVE) && !g_pick.op; }

static int doc_head_h(void) { return TITLE_H + (view_has_search() ? SEARCH_H : S(4)); }

/* 보이는 항목 k의 문서 안 y (그룹 목록은 머리줄 높이 다름) */
static int grid_cols(void) { return W >= S(300) ? 3 : 2; }
static int row_y(int k)
{
    int y = doc_head_h(), i;
    if (view_grid()) return y + (k / grid_cols()) * GRID_H;
    if (!view_grouped()) return y + k * ROW_H;
    for (i = 0; i < k; i++) y += g_it[g_vis[i]].kind == IK_HEADER ? HEAD_H : GROW_H;
    return y;
}
static int row_h(int k)
{
    if (view_grid()) return GRID_H;
    if (!view_grouped()) return ROW_H;
    return g_it[g_vis[k]].kind == IK_HEADER ? HEAD_H : GROW_H;
}

static int settings_rows(void);
static int sb_visible(void);
static int doc_height(void)
{
    if (CUR.view == V_SETTINGS) return doc_head_h() + settings_rows() * GROW_H + S(60);
    if (view_grid()) return doc_head_h() + ((g_visN + grid_cols() - 1) / grid_cols()) * GRID_H + S(40);
    return row_y(g_visN) + S(40);
}

static int max_scroll(void)
{
    int m = doc_height() - (g_listBot - g_listTop);
    return m > 0 ? m : 0;
}
static void clamp_scroll(void)
{
    int m = max_scroll();
    if (g_scroll > m) g_scroll = m;
    if (g_scroll < 0) g_scroll = 0;
}

/* ------------------------------------------------------------------ 제목 */
static void view_title(wchar_t *out)
{
    if (g_pick.op && CUR.view == V_BROWSE) { wcscpy(out, L"위치"); return; }
    switch (CUR.view) {
    case V_BROWSE: wcscpy(out, L"둘러보기"); return;
    case V_RECENT: wcscpy(out, L"최근 항목"); return;
    case V_TRASH: wcscpy(out, L"최근 삭제된 항목"); return;
    case V_SETTINGS: wcscpy(out, L"설정"); return;
    case V_ARCHIVE:
        wcscpy(out, CUR.inner[0] ? base_name(CUR.inner) : base_name(CUR.path));
        return;
    }
    if (!wcscmp(CUR.path, L"\\")) wcscpy(out, L"내 기기");
    else if (!_wcsicmp(CUR.path, L"\\My Documents")) wcscpy(out, L"내 문서");
    else wcscpy(out, base_name(CUR.path));
}

static void prev_title(wchar_t *out)
{
    Nav save;
    if (g_depth == 0) { out[0] = 0; return; }
    save = g_nav[g_depth];
    g_depth--;
    view_title(out);
    g_depth++;
    g_nav[g_depth] = save;
}

/* ------------------------------------------------------------------ 설정 화면 */
static const wchar_t *set_label(int i, wchar_t *val)
{
    static const wchar_t *SB[] = { L"불투명", L"반투명", L"숨김" };
    static const wchar_t *CF[] = { L"둘 다 남기기", L"덮어쓰기", L"건너뛰기" };
    static const wchar_t *LV[] = { L"빠르게", L"보통", L"작게" };
    static const wchar_t *SO[] = { L"이름", L"날짜", L"크기", L"종류" };
    val[0] = 0;
    switch (i) {
    case 0: wcscpy(val, g_set.dark ? L"켬" : L"끔"); return L"다크 모드";
    case 1: wcscpy(val, SB[g_set.sbMode % 3]); return L"스크롤 버튼";
    case 2: wcscpy(val, g_set.useTrash ? L"휴지통으로" : L"바로 지우기"); return L"삭제하면";
    case 3: wcscpy(val, CF[g_set.conflict % 3]); return L"같은 이름이 있으면";
    case 4: wcscpy(val, g_set.hidden ? L"보기" : L"숨기기"); return L"숨김 파일";
    case 5: wcscpy(val, g_set.folderFirst ? L"켬" : L"끔"); return L"폴더 먼저";
    case 6: wcscpy(val, SO[g_set.sort % 4]); return L"정렬";
    case 7: wcscpy(val, LV[g_set.level % 3]); return L"ZIP 압축 정도";
    case 8: wcscpy(val, L""); return L"최근 항목 지우기";
    case 9: wcscpy(val, L"닫기"); return L"파일 앱 끝내기";
    }
    return L"";
}
static int settings_rows(void) { return 10; }

static void apply_theme(void) { C = g_set.dark ? T_DARK : T_LIGHT; }

static void settings_tap(int i)
{
    switch (i) {
    case 0: g_set.dark = !g_set.dark; apply_theme(); break;
    case 1: g_set.sbMode = (g_set.sbMode + 1) % 3; break;
    case 2: g_set.useTrash = !g_set.useTrash; break;
    case 3: g_set.conflict = (g_set.conflict + 1) % 3; break;
    case 4: g_set.hidden = !g_set.hidden; break;
    case 5: g_set.folderFirst = !g_set.folderFirst; break;
    case 6: g_set.sort = (g_set.sort + 1) % 4; break;
    case 7: g_set.level = (g_set.level + 1) % 3; break;
    case 8: { int k; for (k = 0; k < g_recN; k++) free(g_rec[k]); g_recN = 0; wcscpy(g_toast, L"최근 항목을 지웠어요"); g_toastUntil = GetTickCount() + 2000; SetTimer(g_hwnd, 4, 300, NULL); break; }
    case 9: save_settings(); DestroyWindow(g_hwnd); return;
    }
    save_settings();
    redraw();
}

/* ------------------------------------------------------------------ 그리기: 목록 */
static int item_count_cached(Item *it)
{
    if (it->nsub < 0 && it->kind == IK_FILE && it->isdir && CUR.view == V_FOLDER) {
        wchar_t pat[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        int n = 0;
        path_join(pat, it->path, L"*");
        h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
                if (!g_set.hidden && (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) continue;
                if (++n >= 9999) break;
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        it->nsub = n;
    }
    return it->nsub;
}

static void item_sub(Item *it, wchar_t *out)
{
    wchar_t d[32], s[32];
    out[0] = 0;
    fmt_date(&it->mt, d);
    if (CUR.view == V_TRASH) {
        _snwprintf(out, 127, L"%s%s%s", it->sub2 ? it->sub2 : L"", d[0] ? L" · " : L"", d);
        out[127] = 0;
        return;
    }
    if (CUR.view == V_RECENT) {
        wchar_t par[MAX_PATH];
        parent_dir(it->path, par);
        fmt_size(it->size, s);
        _snwprintf(out, 127, L"%s · %s", base_name(par)[0] ? base_name(par) : L"내 기기", it->isdir ? d : s);
        out[127] = 0;
        return;
    }
    if (it->isdir) {
        int n = item_count_cached(it);
        if (CUR.view == V_ARCHIVE) wcscpy(out, L"폴더");
        else if (n >= 0) {
            if (d[0]) _snwprintf(out, 127, L"%s · %d개 항목", d, n);
            else _snwprintf(out, 127, L"%d개 항목", n);
        } else wcscpy(out, d);
        out[127] = 0;
        return;
    }
    fmt_size(it->size, s);
    if (d[0]) _snwprintf(out, 127, L"%s · %s", d, s);
    else wcscpy(out, s);
    out[127] = 0;
}

static int item_dimmed(const Item *it)
{
    if (g_pick.op && it->kind == IK_FILE && !it->isdir) return 1;
    if (g_pick.op && (it->kind == IK_TRASH || it->kind == IK_SET)) return 1;
    if (g_pick.op == PK_MOVE && it->isdir) {           /* 옮기는 폴더 자신에게는 못 넣음 */
        int k;
        for (k = 0; k < g_pick.n; k++) if (!_wcsicmp(g_pick.src[k], it->path)) return 1;
    }
    return 0;
}

static void paint_check(HDC dc, int cx, int cy, int on)
{
    if (on) { circle(dc, cx, cy, S(9), C.accent, C.accent); icon_check(dc, cx, cy, RGB(255, 255, 255)); }
    else circle(dc, cx, cy, S(9), C.bg, C.dim);
}

static void paint_row(HDC dc, int k, int y)
{
    Item *it = &g_it[g_vis[k]];
    int x = S(14), h = ROW_H, t = ftype(it), dim = item_dimmed(it), foc = g_keyMode && g_focus == k;
    wchar_t sub[128];
    COLORREF tc = dim ? C.dim : C.text;
    if (pressed(H_ROW, k) || foc) fill(dc, 0, y, W, h, C.press);
    else if (it->sel) fill(dc, 0, y, W, h, g_set.dark ? RGB(20, 40, 70) : RGB(225, 238, 255));
    if (g_selMode) { paint_check(dc, x + S(9), y + h / 2, it->sel); x += S(26); }
    if (it->isdir) icon_folder(dc, x, y + S(9), S(28), S(22), dim ? C.dim : C.folder, dim ? C.sep : C.folderTab);
    else icon_file(dc, x + S(3), y + S(5), S(22), S(29), it->name, t);
    x += S(38);
    item_sub(it, sub);
    text(dc, it->label ? it->label : it->name, x, y + S(4), W - x - S(28), S(18), fRow, tc, TL);
    text(dc, sub, x, y + S(21), W - x - S(28), S(15), fSub, dim ? C.dim : C.sub, TL);
    if (it->isdir && !g_selMode) icon_chevron_right(dc, W - S(20), y + h / 2, C.dim);
    if (k < g_visN - 1) fill(dc, x, y + h - 1, W - x, 1, C.sep);
    add_hit(0, y, W, h, H_ROW, k);
}

static void paint_grid_cell(HDC dc, int k, int y)
{
    Item *it = &g_it[g_vis[k]];
    int cols = grid_cols(), cw = (W - S(8)) / cols, x = S(4) + (k % cols) * cw;
    int t = ftype(it), foc = g_keyMode && g_focus == k;
    wchar_t sub[32];
    RECT r;
    HFONT of;
    if (pressed(H_ROW, k) || foc || it->sel) rrect(dc, x + S(3), y + S(2), cw - S(6), GRID_H - S(4), S(8), it->sel ? (g_set.dark ? RGB(20, 40, 70) : RGB(225, 238, 255)) : C.press);
    if (it->isdir) icon_folder(dc, x + cw / 2 - S(22), y + S(8), S(44), S(34), C.folder, C.folderTab);
    else icon_file(dc, x + cw / 2 - S(16), y + S(4), S(32), S(40), it->name, t);
    SetRect(&r, x + S(4), y + S(46), x + cw - S(4), y + S(72));
    of = (HFONT)SelectObject(dc, fSub);
    SetTextColor(dc, C.text);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, it->label ? it->label : it->name, -1, &r, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, of);
    if (it->isdir) { int n = item_count_cached(it); if (n >= 0 && CUR.view == V_FOLDER) _snwprintf(sub, 31, L"%d개 항목", n); else wcscpy(sub, L""); }
    else fmt_size(it->size, sub);
    sub[31] = 0;
    text(dc, sub, x, y + S(70), cw, S(13), fSmall, C.sub, TC);
    if (g_selMode) paint_check(dc, x + cw - S(16), y + S(12), it->sel);
    add_hit(x, y, cw, GRID_H, H_ROW, k);
}

static void paint_group_row(HDC dc, int k, int y)
{
    Item *it = &g_it[g_vis[k]];
    int x0 = S(10), w = W - S(20), h = GROW_H, first, last, foc = g_keyMode && g_focus == k, dim = item_dimmed(it);
    COLORREF ic = dim ? C.dim : C.accent;
    const wchar_t *lab;
    wchar_t lb[MAX_PATH];
    if (it->kind == IK_HEADER) {
        text(dc, it->label, x0 + S(6), y + S(8), w, HEAD_H - S(8), fHead, C.text, TL);
        return;
    }
    first = k == 0 || g_it[g_vis[k - 1]].kind == IK_HEADER;
    last = k == g_visN - 1 || g_it[g_vis[k + 1]].kind == IK_HEADER;
    /* 둥근 카드: 처음·끝 줄만 둥글게 */
    {
        COLORREF bgc = (pressed(H_ROW, k) || foc) ? C.press : C.cell;
        if (first && last) rrect(dc, x0, y, w, h - 1, S(9), bgc);
        else if (first) { rrect(dc, x0, y, w, h + S(10), S(9), bgc); }
        else if (last) { rrect(dc, x0, y - S(10), w, h + S(9), S(9), bgc); fill(dc, x0, y, w, S(2), bgc); }
        else fill(dc, x0, y, w, h, bgc);
        if (first && !last) fill(dc, x0, y + h - S(2), w, S(2), bgc);
    }
    switch (it->kind) {
    case IK_LOC:
        if (it->loc == LOC_DEVICE) icon_device(dc, x0 + S(20), y + h / 2, ic);
        else if (it->loc == LOC_CARD) icon_card(dc, x0 + S(20), y + h / 2, ic);
        else icon_folder(dc, x0 + S(9), y + h / 2 - S(8), S(22), S(17), dim ? C.dim : C.folder, dim ? C.sep : C.folderTab);
        break;
    case IK_FAV: icon_folder(dc, x0 + S(9), y + h / 2 - S(8), S(22), S(17), C.folder, C.folderTab); break;
    case IK_TRASH: icon_trash(dc, x0 + S(20), y + h / 2, ic); break;
    case IK_SET: icon_gear(dc, x0 + S(20), y + h / 2, ic); break;
    }
    lab = it->label ? it->label : it->name;
    if (it->kind == IK_FAV && !wcscmp(it->path, L"\\")) lab = L"내 기기";
    if (it->kind == IK_LOC && it->loc == LOC_CARD) {
        ULARGE_INTEGER fr, tot, tf;
        wchar_t a[32], b[32];
        if (GetDiskFreeSpaceExW(it->path, &fr, &tot, &tf)) {
            fmt_size(fr.QuadPart, a); fmt_size(tot.QuadPart, b);
            _snwprintf(lb, MAX_PATH - 1, L"%s", it->name);
            text(dc, lb, x0 + S(42), y + S(3), w - S(70), S(18), fRow, dim ? C.dim : C.text, TL);
            _snwprintf(lb, MAX_PATH - 1, L"%s 사용 가능 / %s", a, b);
            text(dc, lb, x0 + S(42), y + S(20), w - S(70), S(14), fSmall, C.sub, TL);
            lab = NULL;
        }
    }
    if (lab) text(dc, lab, x0 + S(42), y, w - S(70), h, fRow, dim ? C.dim : C.text, TL);
    icon_chevron_right(dc, x0 + w - S(16), y + h / 2, C.dim);
    if (!last) fill(dc, x0 + S(42), y + h - 1, w - S(42), 1, C.sep);
    add_hit(x0, y, w, h, H_ROW, k);
}

static void paint_settings(HDC dc, int y0)
{
    int i, n = settings_rows(), x0 = S(10), w = W - S(20);
    for (i = 0; i < n; i++) {
        int y = y0 + i * GROW_H, foc = g_keyMode && g_focus == i;
        wchar_t val[32];
        const wchar_t *lab = set_label(i, val);
        COLORREF bgc = (pressed(H_SETROW, i) || foc) ? C.press : C.cell;
        if (y + GROW_H < g_listTop || y > g_listBot) continue;
        if (i == 0) rrect(dc, x0, y, w, GROW_H + S(10), S(9), bgc);
        else if (i == n - 1) { rrect(dc, x0, y - S(10), w, GROW_H + S(9), S(9), bgc); fill(dc, x0, y, w, S(2), bgc); }
        else fill(dc, x0, y, w, GROW_H, bgc);
        if (i == 0) fill(dc, x0, y + GROW_H - S(2), w, S(2), bgc);
        text(dc, lab, x0 + S(14), y, w / 2 + S(20), GROW_H, fRow, i == 9 ? C.red : (i == 8 ? C.accent : C.text), TL);
        if (i < 8) {
            text(dc, val, x0 + w / 2 - S(30), y, w / 2 - S(28) - (sb_visible() ? S(16) : 0) + S(30), GROW_H, fRow, C.sub, TR);
            icon_chevron_right(dc, x0 + w - S(16), y + GROW_H / 2, C.dim);
        }
        if (i < n - 1) fill(dc, x0 + S(14), y + GROW_H - 1, w - S(14), 1, C.sep);
        add_hit(x0, y, w, GROW_H, H_SETROW, i);
    }
    {
        wchar_t v[96];
        _snwprintf(v, 95, L"M480 파일 %s · 압축: ZIP 7Z RAR TAR GZ", APP_VER);
        text(dc, v, 0, y0 + n * GROW_H + S(10), W, S(16), fSmall, C.sub, TC);
    }
}

static void paint_search(HDC dc, int y)
{
    int x = S(10), w = W - S(20), h = S(26);
    if (g_searchOn) w -= S(46);
    rrect(dc, x, y + S(3), w, h, S(8), C.search);
    icon_search(dc, x + S(14), y + S(3) + h / 2, C.sub, C.search);
    if (!g_edit) text(dc, g_query[0] ? g_query : L"검색", x + S(26), y + S(3), w - S(30), h, fRow, g_query[0] ? C.text : C.sub, TL);
    add_hit(x, y + S(3), w, h, H_SEARCH, 0);
    if (g_searchOn) {
        text(dc, L"취소", x + w, y + S(3), S(46), h, fNav, C.accent, TC);
        add_hit(x + w, y, S(46), SEARCH_H, H_SEARCHX, 0);
    }
}

static void paint_list(HDC dc)
{
    int y0 = g_listTop - g_scroll, k;
    wchar_t t[MAX_PATH];
    fill(dc, 0, g_listTop, W, g_listBot - g_listTop, view_grouped() ? C.group : C.bg);
    /* 큰 제목 */
    view_title(t);
    text(dc, t, S(14), y0, W - S(28), TITLE_H, fTitle, C.text, TL);
    if (view_has_search()) paint_search(dc, y0 + TITLE_H);
    if (CUR.view == V_SETTINGS) { paint_settings(dc, y0 + doc_head_h()); return; }
    for (k = 0; k < g_visN; k++) {
        int y = y0 + row_y(k), h = row_h(k);
        if (y + h < g_listTop) continue;
        if (y > g_listBot) break;
        if (view_grid()) paint_grid_cell(dc, k, y);
        else if (view_grouped()) paint_group_row(dc, k, y);
        else paint_row(dc, k, y);
    }
    /* 끝: n개 항목 */
    if (!view_grouped()) {
        int y = y0 + (view_grid() ? doc_head_h() + ((g_visN + grid_cols() - 1) / grid_cols()) * GRID_H : row_y(g_visN));
        wchar_t s[96];
        if (g_visN == 0) {
            const wchar_t *msg = g_query[0] ? L"찾는 항목이 없어요" : CUR.view == V_RECENT ? L"최근에 연 파일이 없어요" :
                                 CUR.view == V_TRASH ? L"최근 삭제된 항목이 없어요" : L"폴더가 비어 있어요";
            text(dc, msg, 0, y + S(30), W, S(20), fRow, C.sub, TC);
        } else if (y < g_listBot) {
            if (CUR.view == V_FOLDER) {
                ULARGE_INTEGER fr, tot, tf;
                wchar_t a[32], vol[MAX_PATH];
                volume_of(CUR.path, vol);
                if (GetDiskFreeSpaceExW(vol, &fr, &tot, &tf)) { fmt_size(fr.QuadPart, a); _snwprintf(s, 95, L"%d개 항목, %s 사용 가능", g_visN, a); }
                else _snwprintf(s, 95, L"%d개 항목", g_visN);
            } else _snwprintf(s, 95, L"%d개 항목", g_visN);
            s[95] = 0;
            text(dc, s, 0, y + S(6), W, S(20), fSmall, C.sub, TC);
        }
    }
}

/* ------------------------------------------------------------------ 위·아래 줄 */
static int nav_right_label(wchar_t *out)
{
    out[0] = 0;
    if (g_pick.op) {
        if (CUR.view == V_FOLDER) wcscpy(out, g_pick.op == PK_MOVE ? L"이동" : g_pick.op == PK_COPY ? L"복사" : L"풀기");
        return out[0] != 0;
    }
    if (g_selMode) { wcscpy(out, L"완료"); return 1; }
    if (CUR.view == V_ARCHIVE) { wcscpy(out, L"모두 풀기"); return 1; }
    return 0;
}

static void paint_nav(HDC dc)
{
    wchar_t t[MAX_PATH], pt[MAX_PATH], rl[32];
    int smallT = g_scroll > TITLE_H - S(6), bx = 0;
    fill(dc, 0, 0, W, NAV_H, view_grouped() ? C.group : C.bg);
    if (smallT || g_selMode) fill(dc, 0, NAV_H - 1, W, 1, C.sep);
    /* 왼쪽 */
    if (g_selMode && !g_pick.op) {
        int all = g_selCount == g_visN && g_visN;
        text(dc, all ? L"선택 해제" : L"모두 선택", S(10), 0, S(90), NAV_H, fNav, C.accent, TL);
        add_hit(0, 0, S(96), NAV_H, H_NAVL2, 0);
        bx = S(90);
    } else if (g_depth > 0) {
        prev_title(pt);
        if (pressed(H_BACK, 0)) fill(dc, 0, 0, S(110), NAV_H, C.press);
        icon_chevron_left(dc, S(8), NAV_H / 2, C.accent);
        bx = S(20) + text(dc, pt, S(20), 0, S(90), NAV_H, fNav, C.accent, TL);
        if (bx > S(110)) bx = S(110);
        add_hit(0, 0, S(112), NAV_H, H_BACK, 0);
    } else if (g_pick.op) {
        text(dc, L"취소", S(10), 0, S(60), NAV_H, fNav, C.accent, TL);
        add_hit(0, 0, S(70), NAV_H, H_BACK, 0);
        bx = S(50);
    }
    /* 오른쪽 */
    if (nav_right_label(rl)) {
        int w = text_w(dc, rl, fNavB) + S(16);
        if (pressed(H_NAVR, 0)) fill(dc, W - w - S(4), 0, w + S(4), NAV_H, C.press);
        text(dc, rl, W - w - S(4), 0, w, NAV_H, fNavB, C.accent, TC);
        add_hit(W - w - S(8), 0, w + S(8), NAV_H, H_NAVR, 0);
    } else if (!g_pick.op && CUR.view != V_SETTINGS) {
        icon_dots(dc, W - S(20), NAV_H / 2, C.accent);
        add_hit(W - S(40), 0, S(40), NAV_H, H_NAVR, 1);
    }
    /* 가운데 작은 제목 */
    if (g_selMode && !g_pick.op) {
        _snwprintf(t, MAX_PATH - 1, L"%d개 선택됨", g_selCount);
        text(dc, t, S(96), 0, W - S(192), NAV_H, fNavB, C.text, TC);
    } else if (smallT || g_pick.op) {
        if (g_pick.op && !smallT) {
            if (g_pick.op == PK_EXTRACT) _snwprintf(t, MAX_PATH - 1, L"어디에 풀까요?");
            else _snwprintf(t, MAX_PATH - 1, L"%d개 항목 %s", g_pick.n, g_pick.op == PK_MOVE ? L"이동" : L"복사");
        } else view_title(t);
        {
            int side = bx > S(64) ? bx : S(64);
            text(dc, t, side, 0, W - side * 2, NAV_H, fNavB, C.text, TC);
        }
    }
}

static void softkey_hint(HDC dc, const wchar_t *l, const wchar_t *r)
{
    int y = H - TAB_H, h = TAB_H;
    if (l && l[0]) {
        text(dc, l, S(6), y, S(58), h, fSmall, C.accent, TL);
        add_hit(0, y, S(60), h, H_SOFTL, 0);
    }
    if (r && r[0]) {
        text(dc, r, W - S(64), y, S(58), h, fSmall, C.accent, TR);
        add_hit(W - S(60), y, S(60), h, H_SOFTR, 0);
    }
}

static void soft_labels(const wchar_t **l, const wchar_t **r)
{
    static wchar_t rl[16];
    *l = L""; *r = L"";
    if (g_ov == OV_MENU) { *l = L"닫기"; *r = L"고르기"; return; }
    if (g_ov == OV_INPUT) { *l = L"취소"; *r = L"확인"; return; }
    if (g_ov == OV_CONFIRM) { *l = L"취소"; *r = g_confirmBtn; return; }
    if (g_ov == OV_PROGRESS) { *l = L"취소"; return; }
    if (g_ov == OV_INFO) { *l = L""; *r = L"닫기"; return; }
    if (g_pick.op) { *l = L"취소"; nav_right_label(rl); *r = rl; return; }
    if (g_selMode) { *l = (g_selCount == g_visN && g_visN) ? L"선택 해제" : L"모두 선택"; *r = L"완료"; return; }
    if (CUR.view == V_SETTINGS) { *l = L""; *r = L"뒤로"; return; }
    if (CUR.view == V_BROWSE) { *l = L""; *r = L"메뉴"; return; }
    *l = L"선택"; *r = L"메뉴";
}

static void paint_tabbar(HDC dc)
{
    int y = H - TAB_H, cx;
    const wchar_t *sl, *sr;
    fill(dc, 0, y, W, TAB_H, C.bar);
    fill(dc, 0, y, W, 1, C.barline);
    soft_labels(&sl, &sr);
    if (g_pick.op) {
        /* 새 폴더 + 안내 */
        if (CUR.view == V_FOLDER) {
            text(dc, L"새로운 폴더", W / 2 - S(50), y, S(100), TAB_H, fRow, C.accent, TC);
            add_hit(W / 2 - S(50), y, S(100), TAB_H, H_PICKNEW, 0);
        } else text(dc, L"폴더를 골라 들어가세요", S(60), y, W - S(120), TAB_H, fSmall, C.sub, TC);
        softkey_hint(dc, sl, sr);
        return;
    }
    if (g_selMode) {
        static const wchar_t *TB[] = { L"복사", L"이동", L"압축", L"삭제" };
        static const wchar_t *TBA[] = { L"풀기", L"다른 곳에", NULL, NULL };
        static const wchar_t *TBT[] = { L"복구", L"영구 삭제", NULL, NULL };
        const wchar_t **tb = CUR.view == V_ARCHIVE ? TBA : CUR.view == V_TRASH ? TBT : TB;
        int n = 0, i, cw;
        while (n < 4 && tb[n]) n++;
        cw = (W - S(8)) / n;
        for (i = 0; i < n; i++) {
            COLORREF c = g_selCount ? ((tb == TB && i == 3) || (tb == TBT && i == 1) ? C.red : C.accent) : C.dim;
            if (pressed(H_TOOL, i)) fill(dc, S(4) + i * cw, y + 1, cw, TAB_H - 1, C.press);
            text(dc, tb[i], S(4) + i * cw, y, cw, TAB_H, fRow, c, TC);
            add_hit(S(4) + i * cw, y, cw, TAB_H, H_TOOL, i);
        }
        return;
    }
    /* 탭 두 개 + 소프트키 이름 */
    cx = W / 2 - S(52);
    {
        COLORREF c0 = g_tab == 0 ? C.accent : C.sub, c1 = g_tab == 1 ? C.accent : C.sub;
        icon_clock(dc, cx, y + S(13), c0, C.bar);
        text(dc, L"최근 항목", cx - S(40), y + S(23), S(80), S(13), fTab, c0, TC);
        add_hit(cx - S(46), y, S(92), TAB_H, H_TAB, 0);
        cx = W / 2 + S(52);
        icon_folder(dc, cx - S(9), y + S(6), S(19), S(14), c1, c1);
        text(dc, L"둘러보기", cx - S(40), y + S(23), S(80), S(13), fTab, c1, TC);
        add_hit(cx - S(46), y, S(92), TAB_H, H_TAB, 1);
    }
    softkey_hint(dc, sl, sr);
}

/* ------------------------------------------------------------------ 스크롤 버튼 */
#define SB_BS  S(34)
#define SB_GAP S(6)
static int g_sbdrag;
static DWORD g_sbt0;
static int g_slideTo = -1;

static int sb_visible(void)
{
    return g_set.sbMode != 2 && !g_ov && max_scroll() > 0 && (g_listBot - g_listTop) > 2 * SB_BS + 3 * SB_GAP;
}
static void sb_rects(RECT *up, RECT *dn)
{
    int b = g_listBot;
    SetRect(dn, W - SB_BS - SB_GAP, b - SB_BS - SB_GAP, W - SB_GAP, b - SB_GAP);
    SetRect(up, dn->left, dn->top - SB_BS - SB_GAP, dn->right, dn->top - SB_GAP);
}
static void sb_draw(HDC dc, const RECT *r, int up, int pr, int en)
{
    int cx = (r->left + r->right) / 2, cy = (r->top + r->bottom) / 2, k, rad = S(8), i, hgt = r->bottom - r->top;
    COLORREF bg, ac;
    int a;
    if (g_set.sbMode == 0) {             /* 불투명: 잘 보이는 단색 */
        bg = pr ? C.accent : (g_set.dark ? RGB(72, 72, 78) : RGB(96, 96, 104));
        a = 256;
    } else {
        bg = pr ? C.accent : (g_set.dark ? RGB(255, 255, 255) : RGB(0, 0, 0));
        a = pr ? 200 : (g_set.dark ? 60 : 70);
    }
    ac = en ? RGB(255, 255, 255) : RGB(170, 170, 176);
    if (g_set.sbMode == 1 && !g_set.dark && !pr) ac = en ? RGB(255, 255, 255) : RGB(200, 200, 204);
    for (i = 0; i < hgt; i++) {
        int d = 0, inset = 0;
        if (i < rad) d = rad - i;
        else if (i >= hgt - rad) d = i - (hgt - rad) + 1;
        if (d > 0) {
            int q = 0;
            while ((q + 1) * (q + 1) <= rad * rad - (d - 1) * (d - 1)) q++;
            inset = rad - q;
        }
        blend_rect(dc, r->left + inset, r->top + i, r->right - inset, r->top + i + 1, bg, a);
    }
    for (k = 0; k < S(8); k++) {
        int yy = up ? cy - S(4) + k : cy + S(3) - k;
        blend_rect(dc, cx - k, yy, cx + k + 1, yy + 1, ac, 256);
    }
}
static void sb_paint(HDC dc)
{
    RECT up, dn;
    if (!sb_visible()) return;
    sb_rects(&up, &dn);
    sb_draw(dc, &up, 1, g_sbdrag == 1, g_scroll > 0);
    sb_draw(dc, &dn, 0, g_sbdrag == 2, g_scroll < max_scroll());
    add_hit(up.left - S(4), up.top - S(3), up.right - up.left + S(8), up.bottom - up.top + S(6), H_SBUP, 0);
    add_hit(dn.left - S(4), dn.top - S(3), dn.right - dn.left + S(8), dn.bottom - dn.top + S(6), H_SBDN, 0);
}
static void sb_step(int dir)
{
    int ms = (int)(GetTickCount() - g_sbt0), step = S(3) + S(ms / 45);
    if (step > S(26)) step = S(26);
    g_scroll += dir * step;
    clamp_scroll();
    redraw();
}

/* ------------------------------------------------------------------ 겹침 화면 */
static void dim_all(HDC dc)
{
    blend_rect(dc, 0, 0, W, H, RGB(0, 0, 0), g_set.dark ? 150 : 110);
    add_hit(0, 0, W, H, H_OVBG, 0);
}

static int g_menuScroll, g_menuMax, g_menuRh, g_menuTop, g_menuBoxH;
static void paint_menu(HDC dc)
{
    int i, n = g_menuN, rh = S(30), w = W - S(36), x = S(18), th = g_menuTitle[0] ? S(28) : 0, hh, y, avail, boxh;
    hh = th + n * rh;
    avail = H - TAB_H - S(12);
    boxh = hh > avail ? avail : hh;
    y = (H - TAB_H - boxh) / 2;
    if (y < S(6)) y = S(6);
    g_menuMax = hh - boxh;
    if (g_menuScroll > g_menuMax) g_menuScroll = g_menuMax;
    if (g_menuScroll < 0) g_menuScroll = 0;
    g_menuRh = rh; g_menuTop = y + th; g_menuBoxH = boxh - th;
    dim_all(dc);
    rrect(dc, x, y, w, boxh, S(12), g_set.dark ? RGB(44, 44, 48) : RGB(250, 250, 252));
    if (th) {
        text(dc, g_menuTitle, x + S(14), y, w - S(28), th, fSub, C.sub, TC);
        fill(dc, x, y + th - 1, w, 1, C.sep);
    }
    IntersectClipRect(dc, x, y + th, x + w, y + boxh - S(2));
    for (i = 0; i < n; i++) {
        int ry = y + th + i * rh - g_menuScroll, foc = g_keyMode ? g_ovFocus == i : 0;
        MenuItem *m = &g_menu[i];
        if (ry + rh < y + th || ry > y + boxh) continue;
        if (pressed(H_MENUITEM, i) || foc) fill(dc, x, ry, w, rh, C.press);
        if (m->check) icon_check(dc, x + S(16), ry + rh / 2, C.accent);
        text(dc, m->label, x + S(30), ry, w - S(44), rh, fMenu, m->red ? C.red : C.text, TL);
        if (i < n - 1) fill(dc, x + (m->sepAfter ? 0 : S(30)), ry + rh - (m->sepAfter ? S(3) : 1), w - (m->sepAfter ? 0 : S(30)), m->sepAfter ? S(3) : 1, m->sepAfter ? (g_set.dark ? RGB(30, 30, 32) : RGB(228, 228, 232)) : C.sep);
        {
            int top = ry < y + th ? y + th : ry, bot = ry + rh > y + boxh ? y + boxh : ry + rh;
            if (bot > top) add_hit(x, top, w, bot - top, H_MENUITEM, i);
        }
    }
    SelectClipRgn(dc, NULL);
    if (g_menuMax > 0) {          /* 더 있음 표시 */
        int bar = (boxh - th) * (boxh - th) / hh, by = y + th + (boxh - th - bar) * g_menuScroll / g_menuMax;
        rrect(dc, x + w - S(5), by, S(3), bar, S(1), C.dim);
        if (g_menuScroll < g_menuMax) text(dc, L"▼ 더 보기", x, y + boxh - S(16), w - S(10), S(14), fSmall, C.sub, TR);
    }
}

static void card_buttons(HDC dc, int x, int y, int w, const wchar_t *b0, const wchar_t *b1, int red1)
{
    int bh = S(36), half = w / 2;
    fill(dc, x, y, w, 1, C.sep);
    if (b1) {
        fill(dc, x + half, y, 1, bh, C.sep);
        if (pressed(H_BTN, 0)) fill(dc, x, y + 1, half, bh - S(6), C.press);
        if (pressed(H_BTN, 1)) fill(dc, x + half + 1, y + 1, half - 1, bh - S(6), C.press);
        text(dc, b0, x, y, half, bh, fNav, C.accent, TC);
        text(dc, b1, x + half, y, half, bh, fNavB, red1 ? C.red : C.accent, TC);
        add_hit(x, y, half, bh, H_BTN, 0);
        add_hit(x + half, y, w - half, bh, H_BTN, 1);
    } else {
        if (pressed(H_BTN, 0)) fill(dc, x, y + 1, w, bh - S(6), C.press);
        text(dc, b0, x, y, w, bh, fNavB, C.accent, TC);
        add_hit(x, y, w, bh, H_BTN, 0);
    }
}

static RECT g_editRect;
static void paint_input(HDC dc)
{
    int w = W - S(44), x = S(22), y = S(12), h = S(132);
    dim_all(dc);
    rrect(dc, x, y, w, h, S(12), g_set.dark ? RGB(44, 44, 48) : RGB(250, 250, 252));
    text(dc, g_inputTitle, x, y + S(8), w, S(20), fNavB, C.text, TC);
    text(dc, g_inputMsg, x + S(10), y + S(28), w - S(20), S(16), fSmall, C.sub, TC);
    rrect_line(dc, x + S(12), y + S(50), w - S(24), S(28), S(5), g_set.dark ? RGB(28, 28, 30) : RGB(255, 255, 255), C.sep);
    SetRect(&g_editRect, x + S(17), y + S(54), x + w - S(17), y + S(74));
    card_buttons(dc, x, y + h - S(40), w, L"취소", L"확인", 0);
}

static void paint_confirm(HDC dc)
{
    int w = W - S(44), x = S(22), h = S(118), y = (H - h) / 2 - S(10);
    RECT r;
    HFONT of;
    dim_all(dc);
    rrect(dc, x, y, w, h, S(12), g_set.dark ? RGB(44, 44, 48) : RGB(250, 250, 252));
    text(dc, g_confirmTitle, x + S(8), y + S(10), w - S(16), S(20), fNavB, C.text, TC);
    SetRect(&r, x + S(12), y + S(32), x + w - S(12), y + h - S(42));
    of = (HFONT)SelectObject(dc, fSub);
    SetTextColor(dc, C.sub);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, g_confirmMsg, -1, &r, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, of);
    card_buttons(dc, x, y + h - S(40), w, L"취소", g_confirmBtn, g_confirmKind != 0);
}

static void paint_progress(HDC dc)
{
    int w = W - S(44), x = S(22), h = S(124), y = (H - h) / 2 - S(10), bw;
    wchar_t a[32], b[32], s[96];
    u64 d = g_job ? g_job->done : 0, t = g_job ? g_job->total : 0;
    dim_all(dc);
    rrect(dc, x, y, w, h, S(12), g_set.dark ? RGB(44, 44, 48) : RGB(250, 250, 252));
    text(dc, g_progTitle, x, y + S(10), w, S(20), fNavB, C.text, TC);
    text(dc, g_job ? g_job->cur : L"", x + S(12), y + S(32), w - S(24), S(16), fSmall, C.sub, TC);
    bw = w - S(32);
    rrect(dc, x + S(16), y + S(54), bw, S(6), S(3), C.search);
    if (t) {
        int pw = (int)(bw * (d > t ? t : d) / t);
        if (pw > S(4)) rrect(dc, x + S(16), y + S(54), pw, S(6), S(3), C.accent);
        fmt_size(d, a); fmt_size(t, b);
        _snwprintf(s, 95, L"%s / %s  (%d%%)", a, b, (int)(d * 100 / t));
    } else _snwprintf(s, 95, L"%d개 처리", g_job ? g_job->files : 0);
    s[95] = 0;
    text(dc, s, x, y + S(62), w, S(18), fSmall, C.sub, TC);
    card_buttons(dc, x, y + h - S(40), w, g_job && g_job->cancel ? L"그만두는 중…" : L"취소", NULL, 0);
}

static void paint_info(HDC dc)
{
    int w = W - S(28), x = S(14), h = S(220), y = (H - TAB_H - h) / 2, ry, i;
    wchar_t v[MAX_PATH], a[32];
    const wchar_t *lab[6];
    wchar_t val[6][MAX_PATH];
    Item fake;
    int t;
    memset(&fake, 0, sizeof(fake));
    fake.name = base_name(g_info.path);
    fake.isdir = g_info.isdir;
    t = ftype(&fake);
    dim_all(dc);
    rrect(dc, x, y, w, h, S(12), g_set.dark ? RGB(44, 44, 48) : RGB(250, 250, 252));
    if (g_info.isdir) icon_folder(dc, x + S(14), y + S(14), S(32), S(25), C.folder, C.folderTab);
    else icon_file(dc, x + S(18), y + S(10), S(24), S(32), fake.name, t);
    text(dc, fake.name, x + S(56), y + S(10), w - S(66), S(18), fRowB, C.text, TL);
    {
        static const wchar_t *TN[] = { L"폴더", L"이미지", L"오디오", L"동영상", L"압축 파일", L"텍스트", L"문서", L"앱/설치 파일", L"게임 파일", L"웹 페이지", L"파일" };
        const wchar_t *e = ext_of(fake.name);
        if (!g_info.isdir && e[0]) _snwprintf(v, MAX_PATH - 1, L"%s (%s)", TN[t], e);
        else wcscpy(v, TN[t]);
        text(dc, v, x + S(56), y + S(28), w - S(66), S(16), fSmall, C.sub, TL);
    }
    lab[0] = L"크기";
    if (g_info.busy) wcscpy(val[0], L"계산하는 중…");
    else {
        fmt_size(g_info.size, a);
        if (g_info.isdir) _snwprintf(val[0], MAX_PATH - 1, L"%s (파일 %d개, 폴더 %d개)", a, g_info.files, g_info.dirs);
        else wcscpy(val[0], a);
    }
    lab[1] = L"위치"; parent_dir(g_info.path, val[1]);
    lab[2] = L"수정일";
    {
        FILETIME lf; SYSTEMTIME st;
        val[2][0] = 0;
        if (FileTimeToLocalFileTime(&g_info.mt, &lf) && FileTimeToSystemTime(&lf, &st) && g_info.mt.dwHighDateTime)
            _snwprintf(val[2], MAX_PATH - 1, L"%d. %d. %d. %s %d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour < 12 ? L"오전" : L"오후", st.wHour % 12 ? st.wHour % 12 : 12, st.wMinute);
    }
    lab[3] = L"만든 날";
    {
        FILETIME lf; SYSTEMTIME st;
        val[3][0] = 0;
        if (FileTimeToLocalFileTime(&g_info.ct, &lf) && FileTimeToSystemTime(&lf, &st) && g_info.ct.dwHighDateTime)
            _snwprintf(val[3], MAX_PATH - 1, L"%d. %d. %d. %s %d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour < 12 ? L"오전" : L"오후", st.wHour % 12 ? st.wHour % 12 : 12, st.wMinute);
    }
    lab[4] = L"속성";
    _snwprintf(val[4], MAX_PATH - 1, L"%s%s%s%s", (g_info.attr & FILE_ATTRIBUTE_READONLY) ? L"읽기 전용 " : L"",
               (g_info.attr & FILE_ATTRIBUTE_HIDDEN) ? L"숨김 " : L"", (g_info.attr & FILE_ATTRIBUTE_SYSTEM) ? L"시스템 " : L"",
               (g_info.attr & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) ? L"" : L"보통");
    ry = y + S(50);
    for (i = 0; i < 5; i++) {
        fill(dc, x + S(14), ry, w - S(28), 1, C.sep);
        text(dc, lab[i], x + S(14), ry, S(60), S(26), fSub, C.sub, TL);
        text(dc, val[i], x + S(70), ry, w - S(84), S(26), fSub, C.text, TR);
        ry += S(26);
    }
    card_buttons(dc, x, y + h - S(40), w, L"닫기", NULL, 0);
}

static void paint_toast(HDC dc)
{
    int w, h = S(28), y;
    if (!g_toast[0]) return;
    w = text_w(dc, g_toast, fSub) + S(28);
    if (w > W - S(16)) w = W - S(16);
    y = H - TAB_H - h - S(10);
    rrect(dc, (W - w) / 2, y, w, h, S(14), g_set.dark ? RGB(70, 70, 76) : RGB(50, 50, 56));
    text(dc, g_toast, (W - w) / 2 + S(10), y, w - S(20), h, fSub, RGB(255, 255, 255), TC);
}

static void paint_all(HDC hdc)
{
    HDC dc;
    HBITMAP old;
    if (!g_bb || g_bbW != W || g_bbH != H) {
        struct { BITMAPINFOHEADER h; DWORD m[3]; } bi;
        if (g_bb) DeleteObject(g_bb);
        memset(&bi, 0, sizeof(bi));
        bi.h.biSize = sizeof(BITMAPINFOHEADER);
        bi.h.biWidth = W;
        bi.h.biHeight = -H;
        bi.h.biPlanes = 1;
        bi.h.biBitCount = 16;
        bi.h.biCompression = BI_BITFIELDS;
        bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
        g_bbBits = NULL;
        g_bb = CreateDIBSection(hdc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&g_bbBits, NULL, 0);
        if (!g_bb) { g_bb = CreateCompatibleBitmap(hdc, W, H); g_bbBits = NULL; }
        g_bbStride = ((W * 2 + 3) & ~3) / 2;
        g_bbW = W; g_bbH = H;
    }
    dc = CreateCompatibleDC(hdc);
    old = (HBITMAP)SelectObject(dc, g_bb);
    g_dc = dc;
    g_hitN = 0;
    g_listTop = NAV_H;
    g_listBot = H - TAB_H;
    clamp_scroll();
    paint_list(dc);
    paint_nav(dc);
    paint_tabbar(dc);
    sb_paint(dc);
    if (g_ov != OV_PROGRESS) paint_toast(dc);
    switch (g_ov) {
    case OV_MENU: paint_menu(dc); break;
    case OV_INPUT: paint_input(dc); break;
    case OV_CONFIRM: paint_confirm(dc); break;
    case OV_PROGRESS: paint_progress(dc); break;
    case OV_INFO: paint_info(dc); break;
    }
    if (g_ov) {                 /* 겹침 화면에서도 소프트키 이름은 보이게 */
        const wchar_t *sl, *sr;
        int y = H - TAB_H;
        soft_labels(&sl, &sr);
        if (g_ov != OV_INPUT) {
            fill(dc, 0, y, W, TAB_H, C.bar);
            fill(dc, 0, y, W, 1, C.barline);
            softkey_hint(dc, sl, sr);
        }
    }
    BitBlt(hdc, 0, 0, W, H, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteDC(dc);
    g_dc = NULL;
    if (g_edit) {
        if (g_ov == OV_INPUT) MoveWindow(g_edit, g_editRect.left, g_editRect.top, g_editRect.right - g_editRect.left, g_editRect.bottom - g_editRect.top, FALSE);
        else if (g_searchOn) {
            int y = NAV_H - g_scroll + TITLE_H + S(3);
            MoveWindow(g_edit, S(36), y + S(4), W - S(20) - S(46) - S(30), S(18), FALSE);
        }
    }
}

/* ------------------------------------------------------------------ 토스트 */
static void toast(const wchar_t *s)
{
    wcsncpy(g_toast, s, 159);
    g_toast[159] = 0;
    g_toastUntil = GetTickCount() + 2600;
    SetTimer(g_hwnd, 4, 300, NULL);
    redraw();
}

/* ------------------------------------------------------------------ 이동 */
static void close_archive(void)
{
    if (g_arc) { arc_close(g_arc); g_arc = NULL; g_arcPath[0] = 0; }
}

static void search_end(void);

static void push_view(int view, const wchar_t *path, const wchar_t *inner)
{
    if (g_depth >= MAX_DEPTH - 1) return;
    search_end();
    CUR.scroll = g_scroll;
    CUR.focus = g_focus;
    g_depth++;
    memset(&CUR, 0, sizeof(Nav));
    CUR.view = view;
    if (path) wcsncpy(CUR.path, path, MAX_PATH - 1);
    if (inner) wcsncpy(CUR.inner, inner, MAX_PATH - 1);
    g_selMode = 0;
    reload(0);
}

static void ensure_arc_for_view(void)
{
    if (CUR.view == V_ARCHIVE && (!g_arc || _wcsicmp(g_arcPath, CUR.path))) {
        wchar_t err[200];
        close_archive();
        g_arc = arc_open(CUR.path, err, 200);
        if (g_arc) wcscpy(g_arcPath, CUR.path);
    }
    if (CUR.view != V_ARCHIVE) {
        int i, any = 0;
        for (i = 0; i <= g_depth; i++) if (g_nav[i].view == V_ARCHIVE) any = 1;
        if (!any) close_archive();
    }
}

static void go_back(void)
{
    if (g_depth == 0) return;
    search_end();
    g_depth--;
    g_selMode = 0;
    ensure_arc_for_view();
    reload(1);
    g_scroll = CUR.scroll;
    g_focus = CUR.focus;
    clamp_scroll();
    redraw();
}

static void set_tab(int t)
{
    search_end();
    g_selMode = 0;
    close_archive();
    g_tab = t;
    g_depth = 0;
    memset(&g_nav[0], 0, sizeof(Nav));
    g_nav[0].view = t == 0 ? V_RECENT : V_BROWSE;
    reload(0);
}

/* ------------------------------------------------------------------ 글 입력 (검색·이름) */
typedef BOOL (WINAPI *PSipShowIM)(DWORD);
static void sip_show(int on)
{
#ifdef _WIN32_WCE
    static PSipShowIM f;
    if (!f) { HMODULE h = LoadLibraryW(L"coredll.dll"); if (h) f = (PSipShowIM)GetProcAddressW(h, L"SipShowIM"); }
    if (f) f(on ? 1 : 0);
#else
    (void)on;
#endif
}

static WNDPROC g_editProc;
static void input_done(int ok);
static LRESULT CALLBACK edit_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_KEYDOWN && w == VK_RETURN) { if (g_ov == OV_INPUT) input_done(1); else { SetFocus(g_hwnd); sip_show(0); } return 0; }
    if (m == WM_CHAR && (w == VK_RETURN || w == 27)) return 0;
    if (m == WM_KEYDOWN && w == VK_ESCAPE) { if (g_ov == OV_INPUT) input_done(0); else search_end(); return 0; }
    return CallWindowProcW(g_editProc, h, m, w, l);
}

static HWND edit_make(const wchar_t *init)
{
    HWND e = CreateWindowExW(0, L"EDIT", init, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, S(100), S(18), g_hwnd, (HMENU)ID_EDIT, g_inst, NULL);
    if (!e) return NULL;
    SendMessageW(e, WM_SETFONT, (WPARAM)fRow, TRUE);
#ifdef _WIN32_WCE
    g_editProc = (WNDPROC)SetWindowLongW(e, GWL_WNDPROC, (LONG)edit_proc);
#else
    g_editProc = (WNDPROC)SetWindowLongPtrW(e, GWLP_WNDPROC, (LONG_PTR)edit_proc);
#endif
    return e;
}

static void search_begin(void)
{
    if (g_edit) return;
    g_searchOn = 1;
    g_scroll = 0;
    g_edit = edit_make(g_query);
    redraw();
    UpdateWindow(g_hwnd);
    if (g_edit) { SetFocus(g_edit); sip_show(1); }
}

static void search_end(void)
{
    if (!g_searchOn) return;
    g_searchOn = 0;
    g_query[0] = 0;
    if (g_edit) { HWND e = g_edit; g_edit = NULL; DestroyWindow(e); }
    sip_show(0);
    SetFocus(g_hwnd);
    build_vis();
    redraw();
}

static void input_begin(int kind, const wchar_t *title, const wchar_t *msg, const wchar_t *init, int selEnd)
{
    if (g_searchOn) search_end();
    g_ov = OV_INPUT;
    g_inputKind = kind;
    wcsncpy(g_inputTitle, title, 63); g_inputTitle[63] = 0;
    wcsncpy(g_inputMsg, msg, 127); g_inputMsg[127] = 0;
    redraw();
    UpdateWindow(g_hwnd);
    g_edit = edit_make(init);
    if (g_edit) {
        MoveWindow(g_edit, g_editRect.left, g_editRect.top, g_editRect.right - g_editRect.left, g_editRect.bottom - g_editRect.top, TRUE);
        SetFocus(g_edit);
        SendMessageW(g_edit, EM_SETSEL, 0, selEnd < 0 ? -1 : selEnd);
        sip_show(1);
    }
}

/* ------------------------------------------------------------------ 작업 스레드 */
static int job_tick(Job *j)
{
    DWORD now = GetTickCount();
    if (now - j->lastPost > 120) { j->lastPost = now; PostMessageW(g_hwnd, WM_APP_PROG, 0, 0); }
    return !j->cancel;
}

static int arc_cb(void *ctx, u64 done, u64 total, const wchar_t *cur)
{
    Job *j = (Job *)ctx;
    j->done = done;
    j->total = total;
    if (cur) { wcsncpy(j->cur, cur, MAX_PATH - 1); j->cur[MAX_PATH - 1] = 0; }
    return job_tick(j);
}

static void tree_size(const wchar_t *p, u64 *total, int *files)
{
    DWORD a = GetFileAttributesW(p);
    if (a == 0xFFFFFFFF) return;
    if (a & FILE_ATTRIBUTE_DIRECTORY) {
        wchar_t pat[MAX_PATH], sub[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        path_join(pat, p, L"*");
        h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) return;
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            path_join(sub, p, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) tree_size(sub, total, files);
            else { *total += ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow; (*files)++; }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    } else {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(p, &fd);
        if (h != INVALID_HANDLE_VALUE) { *total += ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow; (*files)++; FindClose(h); }
    }
}

static int delete_tree(Job *j, const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    if (a == 0xFFFFFFFF) return 1;
    if (a & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) SetFileAttributesW(p, a & FILE_ATTRIBUTE_DIRECTORY);
    if (a & FILE_ATTRIBUTE_DIRECTORY) {
        wchar_t pat[MAX_PATH], sub[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        int ok = 1;
        path_join(pat, p, L"*");
        h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
                path_join(sub, p, fd.cFileName);
                if (!delete_tree(j, sub)) ok = 0;
                if (j && j->cancel) break;
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        if (j && j->cancel) return 0;
        if (!RemoveDirectoryW(p)) ok = 0;
        return ok;
    }
    if (j) { j->files++; wcsncpy(j->cur, base_name(p), MAX_PATH - 1); job_tick(j); }
    return DeleteFileW(p) != 0;
}

/* 파일 하나 복사 (진행 표시) */
static int copy_file(Job *j, const wchar_t *src, const wchar_t *dst)
{
    HANDLE in, out;
    static unsigned char buf[65536];
    DWORD got, w;
    FILETIME c, a, m;
    int ok = 1;
    in = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (in == INVALID_HANDLE_VALUE) { _snwprintf(j->err, 255, L"'%s'을(를) 읽을 수 없어요", base_name(src)); return 0; }
    {
        DWORD da = GetFileAttributesW(dst);
        if (da != 0xFFFFFFFF && (da & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(dst, FILE_ATTRIBUTE_NORMAL);
    }
    out = CreateFileW(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (out == INVALID_HANDLE_VALUE) { CloseHandle(in); _snwprintf(j->err, 255, L"'%s'을(를) 만들 수 없어요", base_name(dst)); return 0; }
    wcsncpy(j->cur, base_name(src), MAX_PATH - 1);
    for (;;) {
        if (!ReadFile(in, buf, sizeof(buf), &got, NULL)) { ok = 0; _snwprintf(j->err, 255, L"'%s'을(를) 읽다가 실패했어요", base_name(src)); break; }
        if (!got) break;
        if (!WriteFile(out, buf, got, &w, NULL) || w != got) { ok = 0; wcscpy(j->err, L"쓰다가 실패했어요 (저장 공간이 모자란 것 같아요)"); break; }
        j->done += got;
        if (!job_tick(j)) { ok = 0; break; }
    }
    if (GetFileTime(in, &c, &a, &m)) SetFileTime(out, &c, &a, &m);
    CloseHandle(in);
    CloseHandle(out);
    if (!ok) DeleteFileW(dst);
    else {
        DWORD sa = GetFileAttributesW(src);
        if (sa != 0xFFFFFFFF) SetFileAttributesW(dst, sa & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_ARCHIVE));
        j->files++;
    }
    return ok;
}

/* src(파일/폴더)를 dst(만들 이름)로 복사 */
static int copy_tree(Job *j, const wchar_t *src, const wchar_t *dst)
{
    DWORD a = GetFileAttributesW(src);
    if (a == 0xFFFFFFFF) return 1;
    if (a & FILE_ATTRIBUTE_DIRECTORY) {
        wchar_t pat[MAX_PATH], s2[MAX_PATH], d2[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        int ok = 1;
        if (!path_exists(dst) && !CreateDirectoryW(dst, NULL)) { _snwprintf(j->err, 255, L"'%s' 폴더를 만들 수 없어요", base_name(dst)); return 0; }
        path_join(pat, src, L"*");
        h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) return 1;
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            path_join(s2, src, fd.cFileName);
            path_join(d2, dst, fd.cFileName);
            if (path_exists(d2) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                if (g_set.conflict == 2) { u64 t = 0; int f = 0; tree_size(s2, &t, &f); j->done += t; continue; }
                if (g_set.conflict == 0) unique_name(d2);
            }
            if (!copy_tree(j, s2, d2)) { ok = 0; break; }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        return ok;
    }
    return copy_file(j, src, dst);
}

static int is_inside(const wchar_t *child, const wchar_t *parent)
{
    size_t n = wcslen(parent);
    return !_wcsnicmp(child, parent, n) && (child[n] == L'\\' || child[n] == 0);
}

/* 맨 위 대상 이름 정하기: 0 건너뜀, 1 진행 */
static int top_dest(Job *j, const wchar_t *src, wchar_t *dst)
{
    path_join(dst, j->dest, base_name(src));
    if (!_wcsicmp(src, dst)) {                    /* 같은 폴더: 복제 */
        if (j->op == OP_MOVE) return 0;
        unique_name(dst);
        return 1;
    }
    if (path_exists(dst)) {
        if (j->sameDir || g_set.conflict == 0) unique_name(dst);
        else if (g_set.conflict == 2) return 0;
        else {                                     /* 덮어쓰기: 파일은 지우고, 폴더는 합침 */
            DWORD a = GetFileAttributesW(dst);
            if (!(a & FILE_ATTRIBUTE_DIRECTORY)) { SetFileAttributesW(dst, FILE_ATTRIBUTE_NORMAL); DeleteFileW(dst); }
        }
    }
    return 1;
}

static void trash_one(Job *j, const wchar_t *p)
{
    wchar_t vol[MAX_PATH], td[MAX_PATH], id[MAX_PATH], dst[MAX_PATH];
    SYSTEMTIME st;
    volume_of(p, vol);
    trash_dir(vol, td);
    if (!path_exists(td)) { CreateDirectoryW(td, NULL); SetFileAttributesW(td, FILE_ATTRIBUTE_HIDDEN); }
    GetLocalTime(&st);
    _snwprintf(id, MAX_PATH - 1, L"%04d%02d%02d%02d%02d%02d_%u_%s", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
               (unsigned)(GetTickCount() & 0xFFFF), base_name(p));
    id[MAX_PATH - 1] = 0;
    path_join(dst, td, id);
    wcsncpy(j->cur, base_name(p), MAX_PATH - 1);
    if (MoveFileW(p, dst)) { trash_index_add(td, id, p); j->files++; }
    else if (!j->err[0]) _snwprintf(j->err, 255, L"'%s'을(를) 지울 수 없어요 (쓰는 중이거나 지울 수 없는 파일)", base_name(p));
    job_tick(j);
}

static DWORD WINAPI job_thread(LPVOID p)
{
    Job *j = (Job *)p;
    int i, ok = 1;
    j->lastPost = GetTickCount();
    switch (j->op) {
    case OP_COPY:
    case OP_MOVE: {
        int f = 0;
        for (i = 0; i < j->n; i++) {
            if (j->op == OP_MOVE && is_inside(j->dest, j->src[i])) { wcscpy(j->err, L"폴더를 자기 안으로는 옮길 수 없어요"); ok = 0; break; }
            if (j->op == OP_COPY && is_inside(j->dest, j->src[i]) && _wcsicmp(j->dest, j->src[i])) { wcscpy(j->err, L"폴더를 자기 안으로는 복사할 수 없어요"); ok = 0; break; }
        }
        if (!ok) break;
        for (i = 0; i < j->n; i++) tree_size(j->src[i], (u64 *)&j->total, &f);
        for (i = 0; i < j->n && ok && !j->cancel; i++) {
            wchar_t dst[MAX_PATH];
            if (!top_dest(j, j->src[i], dst)) continue;
            if (j->op == OP_MOVE) {
                /* 같은 장치면 이름만 바꿔 바로 옮김 */
                if (!path_exists(dst) && MoveFileW(j->src[i], dst)) {
                    u64 t = 0; int ff = 0;
                    tree_size(dst, &t, &ff);
                    j->done += t; j->files += ff;
                    wcsncpy(j->cur, base_name(dst), MAX_PATH - 1);
                    if (i == 0) wcscpy(j->result, dst);
                    job_tick(j);
                    continue;
                }
                ok = copy_tree(j, j->src[i], dst);
                if (ok && !j->cancel && !delete_tree(NULL, j->src[i])) { wcscpy(j->err, L"복사는 됐지만 원래 파일 일부를 지우지 못했어요"); }
            } else ok = copy_tree(j, j->src[i], dst);
            if (i == 0) wcscpy(j->result, dst);
        }
        break;
    }
    case OP_TRASH:
        for (i = 0; i < j->n && !j->cancel; i++) trash_one(j, j->src[i]);
        ok = !j->err[0];
        break;
    case OP_DELETE:
    case OP_PURGE:
        for (i = 0; i < j->n && !j->cancel; i++) {
            if (!delete_tree(j, j->src[i])) { ok = 0; if (!j->err[0]) _snwprintf(j->err, 255, L"'%s'을(를) 다 지우지 못했어요", base_name(j->src[i])); }
            if (j->op == OP_PURGE) {
                wchar_t td[MAX_PATH];
                parent_dir(j->src[i], td);
                trash_index_remove(td, base_name(j->src[i]));
            }
        }
        break;
    case OP_EMPTY: {
        wchar_t td[MAX_PATH];
        scan_volumes();
        trash_dir(L"\\", td);
        delete_tree(j, td);
        for (i = 0; i < g_volN && !j->cancel; i++) { trash_dir(g_vol[i], td); delete_tree(j, td); }
        break;
    }
    case OP_RESTORE:
        /* src[i] = 휴지통 안 경로, 원래 경로는 목록에서 찾음 */
        for (i = 0; i < j->n && !j->cancel; i++) {
            int k;
            for (k = 0; k < g_itN; k++) if (!_wcsicmp(g_it[k].path, j->src[i])) break;
            if (k < g_itN && g_it[k].sub2 && g_it[k].label) {
                wchar_t dst[MAX_PATH], td[MAX_PATH];
                mkdirs(g_it[k].sub2);
                path_join(dst, g_it[k].sub2, g_it[k].label);
                unique_name(dst);
                parent_dir(j->src[i], td);
                if (MoveFileW(j->src[i], dst)) { trash_index_remove(td, base_name(j->src[i])); j->files++; }
                else { u64 t = 0; int f = 0; tree_size(j->src[i], &t, &f); j->total += t;
                    if (copy_tree(j, j->src[i], dst) && !j->cancel) { delete_tree(NULL, j->src[i]); trash_index_remove(td, base_name(j->src[i])); }
                    else ok = 0;
                }
            }
        }
        break;
    case OP_ZIP:
        ok = zip_create(j->dest, (const wchar_t *const *)j->src, j->n, g_set.level == 0 ? 1 : g_set.level == 1 ? 5 : 9, arc_cb, j, j->err, 256);
        if (ok) wcscpy(j->result, j->dest);
        break;
    case OP_UNZIP: {
        wchar_t err[256] = L"";
        Archive *a = arc_open(j->arcFile, err, 256);
        if (!a) { wcscpy(j->err, err); ok = 0; break; }
        g_arcConflict = g_set.conflict;
        ok = arc_extract(a, j->sel, j->nsel, j->strip, j->dest, arc_cb, j, j->err, 256);
        arc_close(a);
        wcscpy(j->result, j->dest);
        break;
    }
    }
    if (j->cancel && !j->err[0]) wcscpy(j->err, L"그만뒀어요");
    j->ok = ok && !j->cancel && !j->err[0];
    PostMessageW(g_hwnd, WM_APP_DONE, 0, 0);
    return 0;
}

static void job_free(Job *j)
{
    int i;
    if (!j) return;
    for (i = 0; i < j->n; i++) free(j->src[i]);
    free(j->src);
    free(j->sel);
    free(j);
}

static void job_start(Job *j, const wchar_t *title)
{
    HANDLE th;
    DWORD tid;
    g_job = j;
    wcsncpy(g_progTitle, title, 63);
    g_progTitle[63] = 0;
    g_ov = OV_PROGRESS;
    redraw();
    th = CreateThread(NULL, 0, job_thread, j, 0, &tid);
    if (th) { SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(th); }
    else { g_ov = OV_NONE; g_job = NULL; job_free(j); toast(L"작업을 시작할 수 없어요"); }
}

static Job *job_new(int op)
{
    Job *j = (Job *)calloc(1, sizeof(Job));
    if (j) j->op = op;
    return j;
}

/* 선택한 것(없으면 target 하나) 경로 모으기 */
static int collect(Job *j, int target)
{
    int i, n = 0;
    j->src = (wchar_t **)calloc(g_itN + 1, sizeof(wchar_t *));
    if (!j->src) return 0;
    if (target >= 0) { j->src[n++] = wdup(g_it[target].path); }
    else for (i = 0; i < g_itN; i++) if (g_it[i].sel && g_it[i].kind == IK_FILE) j->src[n++] = wdup(g_it[i].path);
    j->n = n;
    return n;
}

static void on_job_done(void)
{
    Job *j = g_job;
    int op = j->op, ok = j->ok, files = j->files;
    wchar_t msg[300];
    g_job = NULL;
    g_ov = OV_NONE;
    msg[0] = 0;
    if (!ok) _snwprintf(msg, 299, L"%s", j->err[0] ? j->err : L"실패했어요");
    else switch (op) {
    case OP_COPY: _snwprintf(msg, 299, L"%d개 파일을 복사했어요", files); break;
    case OP_MOVE: wcscpy(msg, L"옮겼어요"); break;
    case OP_TRASH: _snwprintf(msg, 299, L"최근 삭제된 항목으로 옮겼어요 (%d개)", files); break;
    case OP_DELETE: case OP_PURGE: wcscpy(msg, L"지웠어요"); break;
    case OP_EMPTY: wcscpy(msg, L"휴지통을 비웠어요"); break;
    case OP_RESTORE: _snwprintf(msg, 299, L"%d개 항목을 되살렸어요", files); break;
    case OP_ZIP: _snwprintf(msg, 299, L"'%s'을(를) 만들었어요", base_name(j->result)); break;
    case OP_UNZIP: _snwprintf(msg, 299, L"'%s'에 풀었어요", base_name(j->result)); break;
    }
    msg[299] = 0;
    if (ok && (op == OP_ZIP || op == OP_UNZIP || op == OP_COPY) && j->result[0] && !is_in_trash(j->result)) recent_add(j->result);
    /* 압축 보기에서 '모두 풀기' 한 뒤: 압축이 있던 폴더로 돌아가 결과를 보여 줌 */
    if (ok && op == OP_UNZIP && CUR.view == V_ARCHIVE) {
        while (g_depth > 0 && CUR.view == V_ARCHIVE) g_depth--;
        ensure_arc_for_view();
    }
    g_selMode = 0;
    job_free(j);
    reload(1);
    toast(msg);
}

/* ------------------------------------------------------------------ 열기 */
static void open_file(const wchar_t *path)
{
    SHELLEXECUTEINFO se;
    memset(&se, 0, sizeof(se));
    se.cbSize = sizeof(se);
    se.fMask = SEE_MASK_NOCLOSEPROCESS;
    se.hwnd = g_hwnd;
    se.lpVerb = L"open";
    se.lpFile = path;
    se.nShow = SW_SHOWNORMAL;
    if (ShellExecuteEx(&se)) {
        if (se.hProcess) CloseHandle(se.hProcess);
        if (!is_in_trash(path)) recent_add(path);
    } else toast(L"이 파일을 열 수 있는 앱이 없어요");
}

static void open_archive(const wchar_t *path)
{
    wchar_t err[200];
    Archive *a;
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    a = arc_open(path, err, 200);
    SetCursor(NULL);
    if (!a) { toast(err); return; }
    close_archive();
    g_arc = a;
    wcscpy(g_arcPath, path);
    recent_add(path);
    push_view(V_ARCHIVE, path, L"");
}

/* 압축 안 파일 하나를 임시로 풀어 열기 */
static void open_in_archive(Item *it)
{
    wchar_t vol[MAX_PATH], tmp[MAX_PATH], err[200], out[MAX_PATH];
    int sel = it->arcIdx, strip;
    const wchar_t *inner = it->path;
    if (sel < 0) return;
    volume_of(g_arcPath, vol);
    if (!wcscmp(vol, L"\\")) wcscpy(tmp, L"\\Temp\\M480Files");
    else _snwprintf(tmp, MAX_PATH - 1, L"%s\\.M480Temp", vol), tmp[MAX_PATH - 1] = 0;
    mkdirs(tmp);
    strip = (int)(base_name(inner) - inner);
    g_arcConflict = 1;
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    if (!arc_extract(g_arc, &sel, 1, strip, tmp, NULL, NULL, err, 200)) { SetCursor(NULL); toast(err); return; }
    SetCursor(NULL);
    path_join(out, tmp, base_name(inner));
    open_file(out);
}

static void start_extract(const wchar_t *arcFile, const int *sel, int nsel, int strip, const wchar_t *destParent, int newFolder)
{
    Job *j = job_new(OP_UNZIP);
    wchar_t dest[MAX_PATH];
    if (!j) return;
    wcsncpy(j->arcFile, arcFile, MAX_PATH - 1);
    if (newFolder) {
        /* 압축 안 맨 위가 폴더 하나뿐이면 그대로, 아니면 압축 이름으로 새 폴더 */
        wchar_t nm[MAX_PATH], *dot;
        int single = 0;
        Archive *a = (g_arc && !_wcsicmp(g_arcPath, arcFile)) ? g_arc : NULL, *own = NULL;
        if (!a) { wchar_t e[100]; own = a = arc_open(arcFile, e, 100); }
        if (a && arc_count(a) > 0) {
            int i, n = arc_count(a);
            const wchar_t *first = arc_ent(a, 0)->name, *sl = wcschr(first, L'\\');
            int fl = sl ? (int)(sl - first) : (int)wcslen(first);
            single = 1;
            for (i = 0; i < n; i++) {
                const wchar_t *nmx = arc_ent(a, i)->name;
                if (_wcsnicmp(nmx, first, fl) || (nmx[fl] != 0 && nmx[fl] != L'\\')) { single = 0; break; }
            }
            if (single && n == 1 && !arc_ent(a, 0)->isdir) single = 2;      /* 파일 하나 */
            if (single) {                     /* 그 이름이 이미 있으면 섞이지 않게 새 폴더로 */
                wchar_t top[MAX_PATH], tp[MAX_PATH];
                int k = fl < MAX_PATH - 1 ? fl : MAX_PATH - 1;
                wcsncpy(top, first, k); top[k] = 0;
                path_join(tp, destParent, top);
                if (path_exists(tp)) single = 0;
            }
        }
        if (own) arc_close(own);
        if (single) wcscpy(dest, destParent);
        else {
            wcsncpy(nm, base_name(arcFile), MAX_PATH - 1);
            nm[MAX_PATH - 1] = 0;
            dot = wcsrchr(nm, L'.');
            if (dot && dot != nm) *dot = 0;
            if (wcslen(nm) > 4 && !_wcsicmp(nm + wcslen(nm) - 4, L".tar")) nm[wcslen(nm) - 4] = 0;
            path_join(dest, destParent, nm);
            unique_name(dest);
        }
    } else wcscpy(dest, destParent);
    wcscpy(j->dest, dest);
    if (sel && nsel) {
        j->sel = (int *)malloc(nsel * sizeof(int));
        if (j->sel) { memcpy(j->sel, sel, nsel * sizeof(int)); j->nsel = nsel; }
    }
    j->strip = strip;
    job_start(j, L"압축 푸는 중");
}

/* 압축 보기에서 고른 것들의 항목 번호 (폴더면 그 아래 전부) */
static int arc_sel_collect(int target, int **out)
{
    int n = 0, cap = arc_count(g_arc) + 1, i, k;
    int *s = (int *)malloc(cap * sizeof(int));
    if (!s) return 0;
    for (i = 0; i < g_itN; i++) {
        Item *it = &g_it[i];
        if (target >= 0 ? i != target : !it->sel) continue;
        if (it->arcIdx >= 0) s[n++] = it->arcIdx;
        else {
            int pl = (int)wcslen(it->path);
            for (k = 0; k < arc_count(g_arc); k++) {
                const ArcEnt *e = arc_ent(g_arc, k);
                if (!_wcsnicmp(e->name, it->path, pl) && (e->name[pl] == L'\\' || e->name[pl] == 0) && n < cap) s[n++] = k;
            }
        }
    }
    *out = s;
    return n;
}

/* ------------------------------------------------------------------ 위치 고르기 */
static void pick_begin(int op, wchar_t **src, int n)
{
    int i;
    search_end();
    g_pick.op = op;
    g_pick.src = src;
    g_pick.n = n;
    g_pick.savedDepth = g_depth;
    g_pick.savedTab = g_tab;
    for (i = 0; i <= g_depth; i++) g_pick.saved[i] = g_nav[i];
    g_pick.saved[g_depth].scroll = g_scroll;
    g_selMode = 0;
    /* 지금 폴더에서 시작 (뒤로 가면 위치 목록) */
    {
        wchar_t start[MAX_PATH];
        int d = 0;
        if (CUR.view == V_FOLDER) wcscpy(start, CUR.path);
        else if (CUR.view == V_ARCHIVE) parent_dir(g_arcPath, start);
        else start[0] = 0;
        memset(&g_nav[0], 0, sizeof(Nav));
        g_nav[0].view = V_BROWSE;
        if (start[0]) {
            /* 위치 > 폴더 > ... 순서로 쌓음 */
            wchar_t vol[MAX_PATH], acc[MAX_PATH], *s;
            scan_volumes();
            volume_of(start, vol);
            d = 1;
            memset(&g_nav[d], 0, sizeof(Nav));
            g_nav[d].view = V_FOLDER;
            wcscpy(g_nav[d].path, vol);
            wcscpy(acc, vol);
            s = start + (wcscmp(vol, L"\\") ? wcslen(vol) : 0);
            while (*s == L'\\') s++;
            while (*s && d < MAX_DEPTH - 2) {
                wchar_t seg[MAX_PATH];
                int k = 0;
                while (*s && *s != L'\\' && k < MAX_PATH - 1) seg[k++] = *s++;
                seg[k] = 0;
                while (*s == L'\\') s++;
                {
                    wchar_t nx[MAX_PATH];
                    path_join(nx, acc, seg);
                    wcscpy(acc, nx);
                }
                d++;
                memset(&g_nav[d], 0, sizeof(Nav));
                g_nav[d].view = V_FOLDER;
                wcscpy(g_nav[d].path, acc);
            }
        }
        g_depth = d;
    }
    reload(0);
}

static void pick_end(int restore)
{
    int i;
    for (i = 0; i < g_pick.n; i++) free(g_pick.src[i]);
    free(g_pick.src);
    free(g_pick.arcSel);
    g_pick.src = NULL;
    g_pick.arcSel = NULL;
    g_pick.op = PK_NONE;
    g_pick.n = 0;
    if (restore) {
        g_depth = g_pick.savedDepth;
        g_tab = g_pick.savedTab;
        for (i = 0; i <= g_depth; i++) g_nav[i] = g_pick.saved[i];
        ensure_arc_for_view();
        reload(1);
        g_scroll = CUR.scroll;
        clamp_scroll();
    }
}

static void pick_confirm(void)
{
    wchar_t dest[MAX_PATH];
    int op = g_pick.op;
    Job *j;
    if (CUR.view != V_FOLDER) return;
    wcscpy(dest, CUR.path);
    if (op == PK_EXTRACT) {
        wchar_t af[MAX_PATH];
        int *sel = g_pick.arcSel, n = g_pick.arcSelN, strip = g_pick.arcStrip;
        wcscpy(af, g_pick.arcFile);
        g_pick.arcSel = NULL;
        pick_end(1);
        start_extract(af, sel, n, strip, dest, sel == NULL);
        free(sel);
        return;
    }
    j = job_new(op == PK_MOVE ? OP_MOVE : OP_COPY);
    if (!j) return;
    j->src = g_pick.src;
    j->n = g_pick.n;
    g_pick.src = NULL;
    g_pick.n = 0;
    wcscpy(j->dest, dest);
    pick_end(1);
    job_start(j, op == PK_MOVE ? L"옮기는 중" : L"복사하는 중");
}

/* ------------------------------------------------------------------ 메뉴 */
enum { M_OPEN = 1, M_RENAME, M_DUP, M_MOVE, M_COPY, M_ZIP, M_UNZIP_HERE, M_UNZIP_TO, M_PEEK, M_FAV, M_INFO, M_DELETE,
       M_NEWFOLDER, M_SELECT, M_VIEW, M_SORT0, M_SORT1, M_SORT2, M_SORT3, M_SETTINGS, M_REFRESH, M_RESTORE, M_PURGE, M_EMPTY,
       M_UNFAV, M_CLEARREC, M_OPENFOLDER, M_HIDDEN, M_EXTRACT_ALL };

static void menu_add(const wchar_t *l, int id, int red, int check, int sep)
{
    if (g_menuN >= (int)(sizeof(g_menu) / sizeof(g_menu[0]))) return;
    g_menu[g_menuN].label = l;
    g_menu[g_menuN].id = id;
    g_menu[g_menuN].red = red;
    g_menu[g_menuN].check = check;
    g_menu[g_menuN].sepAfter = sep;
    g_menuN++;
}

static void menu_open_item(int idx)
{
    Item *it = &g_it[idx];
    g_menuN = 0;
    g_menuTarget = idx;
    wcsncpy(g_menuTitle, it->label ? it->label : it->name, MAX_PATH - 1);
    if (it->kind == IK_FAV || it->kind == IK_LOC) {
        menu_add(L"열기", M_OPEN, 0, 0, 1);
        if (it->kind == IK_FAV) menu_add(L"즐겨찾기에서 빼기", M_UNFAV, 1, 0, 0);
        else menu_add(fav_index(it->path) >= 0 ? L"즐겨찾기에서 빼기" : L"즐겨찾기에 추가", M_FAV, 0, 0, 0);
    } else if (it->kind != IK_FILE) { g_menuN = 0; return; }
    else if (CUR.view == V_TRASH) {
        menu_add(L"되살리기", M_RESTORE, 0, 0, 0);
        menu_add(L"정보 가져오기", M_INFO, 0, 0, 1);
        menu_add(L"영구 삭제", M_PURGE, 1, 0, 0);
    } else if (CUR.view == V_ARCHIVE) {
        if (!it->isdir) menu_add(L"열기", M_OPEN, 0, 0, 1);
        menu_add(L"여기에 풀기 (압축 파일 옆)", M_UNZIP_HERE, 0, 0, 0);
        menu_add(L"다른 곳에 풀기…", M_UNZIP_TO, 0, 0, 0);
    } else {
        int isarc = !it->isdir && arc_is_archive_name(it->name);
        menu_add(L"열기", M_OPEN, 0, 0, isarc ? 0 : 1);
        if (isarc) {
            menu_add(L"압축 풀기 (여기에)", M_UNZIP_HERE, 0, 0, 0);
            menu_add(L"다른 곳에 압축 풀기…", M_UNZIP_TO, 0, 0, 1);
        }
        if (CUR.view == V_RECENT) menu_add(L"들어 있는 폴더 보기", M_OPENFOLDER, 0, 0, 1);
        menu_add(L"이름 변경", M_RENAME, 0, 0, 0);
        menu_add(L"복제", M_DUP, 0, 0, 0);
        menu_add(L"이동…", M_MOVE, 0, 0, 0);
        menu_add(L"복사…", M_COPY, 0, 0, 0);
        menu_add(L"압축 (ZIP 만들기)", M_ZIP, 0, 0, 1);
        if (it->isdir) menu_add(fav_index(it->path) >= 0 ? L"즐겨찾기에서 빼기" : L"즐겨찾기에 추가", M_FAV, 0, 0, 0);
        menu_add(L"정보 가져오기", M_INFO, 0, 0, 1);
        menu_add(L"삭제", M_DELETE, 1, 0, 0);
    }
    g_ov = OV_MENU;
    g_ovFocus = 0;
    g_menuScroll = 0;
    redraw();
}

static void menu_open_main(void)
{
    g_menuN = 0;
    g_menuTarget = -1;
    g_menuTitle[0] = 0;
    if (CUR.view == V_FOLDER) {
        menu_add(L"새로운 폴더", M_NEWFOLDER, 0, 0, 0);
        menu_add(L"선택", M_SELECT, 0, 0, 1);
        menu_add(g_set.grid ? L"목록으로 보기" : L"아이콘으로 보기", M_VIEW, 0, 0, 1);
        menu_add(L"이름순", M_SORT0, 0, g_set.sort == 0, 0);
        menu_add(L"날짜순", M_SORT1, 0, g_set.sort == 1, 0);
        menu_add(L"크기순", M_SORT2, 0, g_set.sort == 2, 0);
        menu_add(L"종류순", M_SORT3, 0, g_set.sort == 3, 1);
        menu_add(g_set.hidden ? L"숨김 파일 감추기" : L"숨김 파일 보기", M_HIDDEN, 0, 0, 0);
        menu_add(fav_index(CUR.path) >= 0 ? L"이 폴더 즐겨찾기에서 빼기" : L"이 폴더 즐겨찾기에 추가", M_FAV, 0, 0, 0);
        menu_add(L"새로 고침", M_REFRESH, 0, 0, 0);
        menu_add(L"설정", M_SETTINGS, 0, 0, 0);
    } else if (CUR.view == V_ARCHIVE) {
        menu_add(L"모두 풀기 (압축 파일 옆)", M_EXTRACT_ALL, 0, 0, 0);
        menu_add(L"다른 곳에 모두 풀기…", M_UNZIP_TO, 0, 0, 0);
        menu_add(L"선택", M_SELECT, 0, 0, 1);
        menu_add(g_set.grid ? L"목록으로 보기" : L"아이콘으로 보기", M_VIEW, 0, 0, 0);
        menu_add(L"이름순", M_SORT0, 0, g_set.sort == 0, 0);
        menu_add(L"크기순", M_SORT2, 0, g_set.sort == 2, 0);
    } else if (CUR.view == V_TRASH) {
        menu_add(L"선택", M_SELECT, 0, 0, 1);
        menu_add(L"모두 비우기", M_EMPTY, 1, 0, 0);
    } else if (CUR.view == V_RECENT) {
        menu_add(L"선택", M_SELECT, 0, 0, 1);
        menu_add(L"최근 항목 지우기", M_CLEARREC, 1, 0, 1);
        menu_add(L"설정", M_SETTINGS, 0, 0, 0);
    } else {
        menu_add(L"새로 고침", M_REFRESH, 0, 0, 0);
        menu_add(L"설정", M_SETTINGS, 0, 0, 0);
    }
    g_ov = OV_MENU;
    g_ovFocus = 0;
    g_menuScroll = 0;
    redraw();
}

static void show_info(const wchar_t *path);
static void confirm_begin(int kind, const wchar_t *title, const wchar_t *msg, const wchar_t *btn)
{
    g_ov = OV_CONFIRM;
    g_confirmKind = kind;
    wcsncpy(g_confirmTitle, title, 95); g_confirmTitle[95] = 0;
    wcsncpy(g_confirmMsg, msg, 159); g_confirmMsg[159] = 0;
    wcsncpy(g_confirmBtn, btn, 15); g_confirmBtn[15] = 0;
    redraw();
}

static int g_pendingTarget = -1;
static void do_delete(int target)
{
    int n = target >= 0 ? 1 : g_selCount;
    wchar_t m[160];
    if (!n) return;
    g_pendingTarget = target;
    if (CUR.view == V_TRASH) {
        _snwprintf(m, 159, L"%d개 항목을 영구히 지울까요? 되돌릴 수 없어요.", n);
        confirm_begin(3, L"영구 삭제", m, L"삭제");
        return;
    }
    if (g_set.useTrash) {
        Job *j = job_new(OP_TRASH);
        if (!j || !collect(j, target)) { job_free(j); return; }
        job_start(j, L"지우는 중");
        return;
    }
    if (target >= 0) _snwprintf(m, 159, L"'%s'을(를) 지울까요? 되돌릴 수 없어요.", g_it[target].name);
    else _snwprintf(m, 159, L"%d개 항목을 지울까요? 되돌릴 수 없어요.", n);
    m[159] = 0;
    confirm_begin(1, L"삭제", m, L"삭제");
}

static void do_zip(int target)
{
    Job *j = job_new(OP_ZIP);
    wchar_t dir[MAX_PATH], nm[MAX_PATH];
    if (!j || !collect(j, target)) { job_free(j); return; }
    parent_dir(j->src[0], dir);
    if (j->n == 1) {
        wchar_t *dot;
        wcsncpy(nm, base_name(j->src[0]), MAX_PATH - 6);
        nm[MAX_PATH - 6] = 0;
        dot = wcsrchr(nm, L'.');
        if (dot && dot != nm && GetFileAttributesW(j->src[0]) != 0xFFFFFFFF && !(GetFileAttributesW(j->src[0]) & FILE_ATTRIBUTE_DIRECTORY)) *dot = 0;
        wcscat(nm, L".zip");
    } else wcscpy(nm, L"아카이브.zip");
    path_join(j->dest, dir, nm);
    unique_name(j->dest);
    job_start(j, L"압축하는 중");
}

static void menu_do(int k)
{
    int id = g_menu[k].id, t = g_menuTarget;
    Item *it = t >= 0 ? &g_it[t] : NULL;
    g_ov = OV_NONE;
    switch (id) {
    case M_OPEN: {
        extern void activate_row_item(int idx);
        if (t >= 0) activate_row_item(t);
        break;
    }
    case M_OPENFOLDER: if (it) { wchar_t p[MAX_PATH]; parent_dir(it->path, p); set_tab(1); push_view(V_FOLDER, p, NULL); } break;
    case M_RENAME: if (it) {
        const wchar_t *dot = it->isdir ? NULL : wcsrchr(it->name, L'.');
        g_pendingTarget = t;
        input_begin(1, L"이름 변경", L"새 이름을 입력하세요", it->name, dot && dot != it->name ? (int)(dot - it->name) : -1);
        return;
    }
    case M_DUP: if (it) {
        Job *j = job_new(OP_COPY);
        if (!j || !collect(j, t)) { job_free(j); break; }
        parent_dir(it->path, j->dest);
        j->sameDir = 1;
        job_start(j, L"복제하는 중");
        return;
    }
    case M_MOVE: case M_COPY: {
        Job tmp;
        memset(&tmp, 0, sizeof(tmp));
        if (!collect(&tmp, t)) { free(tmp.src); break; }
        pick_begin(id == M_MOVE ? PK_MOVE : PK_COPY, tmp.src, tmp.n);
        return;
    }
    case M_ZIP: do_zip(t); return;
    case M_UNZIP_HERE:
        if (CUR.view == V_ARCHIVE) {
            int *sel, n = arc_sel_collect(t, &sel), strip = CUR.inner[0] ? (int)wcslen(CUR.inner) + 1 : 0;
            wchar_t par[MAX_PATH];
            parent_dir(g_arcPath, par);
            start_extract(g_arcPath, sel, n, strip, par, 0);
            free(sel);
        } else if (it) { wchar_t par[MAX_PATH]; parent_dir(it->path, par); start_extract(it->path, NULL, 0, 0, par, 1); }
        return;
    case M_EXTRACT_ALL: { wchar_t par[MAX_PATH]; parent_dir(g_arcPath, par); start_extract(g_arcPath, NULL, 0, 0, par, 1); return; }
    case M_UNZIP_TO:
        if (CUR.view == V_ARCHIVE) {
            wchar_t af[MAX_PATH];
            int *sel = NULL, n = 0, strip = 0;
            if (t >= 0) { n = arc_sel_collect(t, &sel); strip = CUR.inner[0] ? (int)wcslen(CUR.inner) + 1 : 0; }
            wcscpy(af, g_arcPath);
            pick_begin(PK_EXTRACT, NULL, 0);
            wcscpy(g_pick.arcFile, af);
            g_pick.arcSel = sel; g_pick.arcSelN = n; g_pick.arcStrip = strip;
        } else if (it) {
            wchar_t af[MAX_PATH];
            wcscpy(af, it->path);
            pick_begin(PK_EXTRACT, NULL, 0);
            wcscpy(g_pick.arcFile, af);
        }
        return;
    case M_FAV: {
        const wchar_t *p = it ? it->path : CUR.path;
        int f = fav_index(p);
        if (f >= 0) { free(g_fav[f]); memmove(g_fav + f, g_fav + f + 1, (g_favN - f - 1) * sizeof(wchar_t *)); g_favN--; toast(L"즐겨찾기에서 뺐어요"); }
        else if (g_favN < MAX_FAV) { g_fav[g_favN++] = wdup(p); toast(L"즐겨찾기에 추가했어요 (둘러보기에 보여요)"); }
        save_settings();
        if (CUR.view == V_BROWSE) reload(1);
        break;
    }
    case M_UNFAV: if (it) { int f = fav_index(it->path); if (f >= 0) { free(g_fav[f]); memmove(g_fav + f, g_fav + f + 1, (g_favN - f - 1) * sizeof(wchar_t *)); g_favN--; save_settings(); reload(1); } } break;
    case M_INFO: if (it) show_info(it->path); return;
    case M_DELETE: do_delete(t); return;
    case M_PURGE: do_delete(t); return;
    case M_RESTORE: {
        Job *j = job_new(OP_RESTORE);
        if (!j || !collect(j, t)) { job_free(j); break; }
        job_start(j, L"되살리는 중");
        return;
    }
    case M_EMPTY: confirm_begin(2, L"모두 비우기", L"최근 삭제된 항목을 모두 영구히 지울까요? 되돌릴 수 없어요.", L"비우기"); return;
    case M_NEWFOLDER: {
        wchar_t p[MAX_PATH];
        path_join(p, CUR.path, L"무제 폴더");
        unique_name(p);
        input_begin(2, L"새로운 폴더", L"폴더 이름을 입력하세요", base_name(p), -1);
        return;
    }
    case M_SELECT: g_selMode = 1; break;
    case M_VIEW: g_set.grid = !g_set.grid; save_settings(); g_scroll = 0; break;
    case M_SORT0: case M_SORT1: case M_SORT2: case M_SORT3: g_set.sort = id - M_SORT0; save_settings(); build_vis(); break;
    case M_HIDDEN: g_set.hidden = !g_set.hidden; save_settings(); reload(1); break;
    case M_SETTINGS: push_view(V_SETTINGS, NULL, NULL); return;
    case M_REFRESH: reload(1); break;
    case M_CLEARREC: { int i; for (i = 0; i < g_recN; i++) free(g_rec[i]); g_recN = 0; save_settings(); reload(0); break; }
    }
    redraw();
}

static void input_done(int ok)
{
    wchar_t v[MAX_PATH];
    int kind = g_inputKind;
    v[0] = 0;
    if (g_edit) { GetWindowTextW(g_edit, v, MAX_PATH - 1); { HWND e = g_edit; g_edit = NULL; DestroyWindow(e); } }
    sip_show(0);
    SetFocus(g_hwnd);
    g_ov = OV_NONE;
    if (ok) {
        int i;
        /* 앞뒤 공백, 못 쓰는 글자 */
        while (v[0] == L' ') memmove(v, v + 1, wcslen(v) * sizeof(wchar_t));
        i = (int)wcslen(v);
        while (i > 0 && (v[i - 1] == L' ' || v[i - 1] == L'.')) v[--i] = 0;
        if (!v[0]) { toast(L"이름이 비어 있어요"); return; }
        if (wcspbrk(v, L"\\/:*?\"<>|")) { toast(L"이름에 \\ / : * ? \" < > | 는 쓸 수 없어요"); return; }
        if (kind == 1 && g_pendingTarget >= 0 && g_pendingTarget < g_itN) {
            wchar_t np[MAX_PATH], par[MAX_PATH];
            Item *it = &g_it[g_pendingTarget];
            parent_dir(it->path, par);
            path_join(np, par, v);
            if (!wcscmp(it->name, v)) return;
            if (path_exists(np) && _wcsicmp(it->name, v)) { toast(L"같은 이름이 이미 있어요"); return; }
            if (MoveFileW(it->path, np)) {
                int r;
                for (r = 0; r < g_recN; r++) if (!_wcsicmp(g_rec[r], it->path)) { free(g_rec[r]); g_rec[r] = wdup(np); }
                for (r = 0; r < g_favN; r++) if (!_wcsicmp(g_fav[r], it->path)) { free(g_fav[r]); g_fav[r] = wdup(np); }
                save_settings();
                reload(1);
            } else toast(L"이름을 바꿀 수 없어요 (쓰는 중인 파일일 수 있어요)");
        } else if (kind == 2) {
            wchar_t np[MAX_PATH];
            path_join(np, CUR.path, v);
            if (path_exists(np)) { toast(L"같은 이름이 이미 있어요"); return; }
            if (CreateDirectoryW(np, NULL)) {
                reload(1);
                if (g_pick.op) { push_view(V_FOLDER, np, NULL); }
                else {
                    int k;
                    for (k = 0; k < g_visN; k++) if (!_wcsicmp(g_it[g_vis[k]].path, np)) { g_focus = k; break; }
                }
            } else toast(L"폴더를 만들 수 없어요");
        }
    }
    redraw();
}

static void confirm_done(int ok)
{
    int kind = g_confirmKind;
    g_ov = OV_NONE;
    if (!ok) { redraw(); return; }
    if (kind == 1 || kind == 3) {
        Job *j = job_new(kind == 3 ? OP_PURGE : OP_DELETE);
        if (!j || !collect(j, g_pendingTarget)) { job_free(j); redraw(); return; }
        job_start(j, L"지우는 중");
    } else if (kind == 2) {
        Job *j = job_new(OP_EMPTY);
        if (j) job_start(j, L"비우는 중");
    }
}

/* ------------------------------------------------------------------ 정보 */
static wchar_t g_infoScan[MAX_PATH];
static DWORD WINAPI info_thread(LPVOID p)
{
    int gen = (int)(INT_PTR)p, files = 0, dirs = 0;
    u64 total = 0;
    wchar_t path[MAX_PATH];
    wcscpy(path, g_infoScan);
    {
        /* 폴더 수도 셈 */
        struct St { wchar_t p[MAX_PATH]; } *st = (struct St *)malloc(sizeof(struct St) * 64);
        int sp = 0;
        if (st) {
            wcscpy(st[sp++].p, path);
            while (sp > 0) {
                wchar_t cur[MAX_PATH], pat[MAX_PATH], sub[MAX_PATH];
                WIN32_FIND_DATAW fd;
                HANDLE h;
                wcscpy(cur, st[--sp].p);
                path_join(pat, cur, L"*");
                h = FindFirstFileW(pat, &fd);
                if (h == INVALID_HANDLE_VALUE) continue;
                do {
                    if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
                    path_join(sub, cur, fd.cFileName);
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                        dirs++;
                        if (sp < 64) wcscpy(st[sp++].p, sub);
                        else tree_size(sub, &total, &files);
                    } else { total += ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow; files++; }
                } while (FindNextFileW(h, &fd) && gen == g_info.gen);
                FindClose(h);
            }
            free(st);
        }
    }
    if (gen == g_info.gen) {
        g_info.size = total; g_info.files = files; g_info.dirs = dirs; g_info.busy = 0;
        PostMessageW(g_hwnd, WM_APP_INFO, 0, 0);
    }
    return 0;
}

static void show_info(const wchar_t *path)
{
    WIN32_FIND_DATAW fd;
    HANDLE h;
    memset(&g_info.size, 0, sizeof(g_info.size));
    wcsncpy(g_info.path, path, MAX_PATH - 1);
    g_info.isdir = 0; g_info.busy = 0; g_info.size = 0; g_info.files = g_info.dirs = 0; g_info.attr = 0;
    memset(&g_info.ct, 0, sizeof(FILETIME)); memset(&g_info.mt, 0, sizeof(FILETIME));
    h = FindFirstFileW(path, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        FindClose(h);
        g_info.isdir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        g_info.attr = fd.dwFileAttributes;
        g_info.ct = fd.ftCreationTime;
        g_info.mt = fd.ftLastWriteTime;
        g_info.size = ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
    } else if (!wcscmp(path, L"\\")) g_info.isdir = 1;
    /* 휴지통 항목은 원래 이름으로 */
    if (CUR.view == V_TRASH) {
        int k;
        for (k = 0; k < g_itN; k++) if (!_wcsicmp(g_it[k].path, path) && g_it[k].label && g_it[k].sub2) { path_join(g_info.path, g_it[k].sub2, g_it[k].label); break; }
    }
    g_info.gen++;
    if (g_info.isdir) {
        HANDLE th;
        DWORD tid;
        g_info.busy = 1;
        wcsncpy(g_infoScan, path, MAX_PATH - 1);
        th = CreateThread(NULL, 0, info_thread, (LPVOID)(INT_PTR)g_info.gen, 0, &tid);
        if (th) { SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(th); } else g_info.busy = 0;
    }
    g_ov = OV_INFO;
    redraw();
}

/* ------------------------------------------------------------------ 누르기 */
void activate_row_item(int idx)
{
    Item *it = &g_it[idx];
    if (item_dimmed(it)) return;
    switch (it->kind) {
    case IK_LOC: case IK_FAV:
        if (!path_exists(it->path) && wcscmp(it->path, L"\\")) { toast(L"폴더가 없어요 (카드가 빠졌나요?)"); return; }
        push_view(V_FOLDER, it->path, NULL);
        return;
    case IK_TRASH: push_view(V_TRASH, NULL, NULL); return;
    case IK_SET: push_view(V_SETTINGS, NULL, NULL); return;
    case IK_HEADER: return;
    }
    if (CUR.view == V_ARCHIVE) {
        if (it->isdir) push_view(V_ARCHIVE, g_arcPath, it->path);
        else open_in_archive(it);
        return;
    }
    if (CUR.view == V_TRASH) { menu_open_item(idx); return; }
    if (it->isdir) { push_view(V_FOLDER, it->path, NULL); return; }
    if (arc_is_archive_name(it->name) && !g_pick.op) { open_archive(it->path); return; }
    open_file(it->path);
}

static void toggle_sel(int idx)
{
    Item *it = &g_it[idx];
    if (it->kind != IK_FILE) return;
    it->sel = !it->sel;
    g_selCount += it->sel ? 1 : -1;
}

static void select_all(void)
{
    int k, all = g_selCount == g_visN && g_visN;
    for (k = 0; k < g_itN; k++) g_it[k].sel = 0;
    g_selCount = 0;
    if (!all) for (k = 0; k < g_visN; k++) if (g_it[g_vis[k]].kind == IK_FILE) { g_it[g_vis[k]].sel = 1; g_selCount++; }
}

static void sel_end(void)
{
    int k;
    for (k = 0; k < g_itN; k++) g_it[k].sel = 0;
    g_selCount = 0;
    g_selMode = 0;
}

static void tool_do(int i)
{
    if (!g_selCount) { toast(L"먼저 항목을 고르세요"); return; }
    if (CUR.view == V_ARCHIVE) {
        int *sel, n = arc_sel_collect(-1, &sel), strip = CUR.inner[0] ? (int)wcslen(CUR.inner) + 1 : 0;
        if (i == 0) {
            wchar_t par[MAX_PATH];
            parent_dir(g_arcPath, par);
            start_extract(g_arcPath, sel, n, strip, par, 0);
            free(sel);
        } else {
            wchar_t af[MAX_PATH];
            wcscpy(af, g_arcPath);
            pick_begin(PK_EXTRACT, NULL, 0);
            wcscpy(g_pick.arcFile, af);
            g_pick.arcSel = sel; g_pick.arcSelN = n; g_pick.arcStrip = strip;
        }
        return;
    }
    if (CUR.view == V_TRASH) {
        if (i == 0) { Job *j = job_new(OP_RESTORE); if (j && collect(j, -1)) job_start(j, L"되살리는 중"); else job_free(j); }
        else do_delete(-1);
        return;
    }
    switch (i) {
    case 0: case 1: {
        Job tmp;
        memset(&tmp, 0, sizeof(tmp));
        if (!collect(&tmp, -1)) { free(tmp.src); return; }
        pick_begin(i == 1 ? PK_MOVE : PK_COPY, tmp.src, tmp.n);
        return;
    }
    case 2: do_zip(-1); return;
    case 3: do_delete(-1); return;
    }
}

static void nav_right(int arg)
{
    if (g_pick.op) { pick_confirm(); return; }
    if (g_selMode) { sel_end(); redraw(); return; }
    if (CUR.view == V_ARCHIVE && arg == 0) { wchar_t par[MAX_PATH]; parent_dir(g_arcPath, par); start_extract(g_arcPath, NULL, 0, 0, par, 1); return; }
    menu_open_main();
}

static void soft_left(void)
{
    if (g_ov == OV_MENU) { g_ov = OV_NONE; redraw(); return; }
    if (g_ov == OV_INPUT) { input_done(0); return; }
    if (g_ov == OV_CONFIRM) { confirm_done(0); return; }
    if (g_ov == OV_PROGRESS) { if (g_job) g_job->cancel = 1; redraw(); return; }
    if (g_ov == OV_INFO) return;
    if (g_searchOn) search_end();
    if (g_pick.op) { pick_end(1); return; }
    if (g_selMode) { select_all(); redraw(); return; }
    if (CUR.view == V_SETTINGS || CUR.view == V_BROWSE) return;
    g_selMode = 1;
    redraw();
}

static void soft_right(void)
{
    if (g_ov == OV_MENU) { menu_do(g_ovFocus); return; }
    if (g_ov == OV_INPUT) { input_done(1); return; }
    if (g_ov == OV_CONFIRM) { confirm_done(1); return; }
    if (g_ov == OV_PROGRESS) return;
    if (g_ov == OV_INFO) { g_ov = OV_NONE; redraw(); return; }
    if (g_searchOn) search_end();
    if (g_pick.op) { pick_confirm(); return; }
    if (g_selMode) { sel_end(); redraw(); return; }
    if (CUR.view == V_SETTINGS) { go_back(); return; }
    menu_open_main();
}

static void activate(int id, int arg)
{
    switch (id) {
    case H_ROW:
        if (arg < 0 || arg >= g_visN) return;
        if (g_selMode && !g_pick.op) { toggle_sel(g_vis[arg]); redraw(); return; }
        activate_row_item(g_vis[arg]);
        return;
    case H_SETROW: settings_tap(arg); return;
    case H_BACK:
        if (g_depth == 0 && g_pick.op) { pick_end(1); return; }
        go_back();
        return;
    case H_NAVR: nav_right(arg); return;
    case H_NAVL2: select_all(); redraw(); return;
    case H_TAB: if (g_tab != arg || g_depth) set_tab(arg); return;
    case H_SOFTL: soft_left(); return;
    case H_SOFTR: soft_right(); return;
    case H_SEARCH: search_begin(); return;
    case H_SEARCHX: search_end(); return;
    case H_TOOL: tool_do(arg); return;
    case H_PICKNEW: {
        wchar_t p[MAX_PATH];
        path_join(p, CUR.path, L"무제 폴더");
        unique_name(p);
        input_begin(2, L"새로운 폴더", L"만든 폴더로 바로 들어가요", base_name(p), -1);
        return;
    }
    case H_MENUITEM: menu_do(arg); return;
    case H_OVBG:
        if (g_ov == OV_MENU || g_ov == OV_INFO) { g_ov = OV_NONE; redraw(); }
        return;
    case H_BTN:
        if (g_ov == OV_INPUT) input_done(arg == 1);
        else if (g_ov == OV_CONFIRM) confirm_done(arg == 1);
        else if (g_ov == OV_PROGRESS) { if (g_job) g_job->cancel = 1; redraw(); }
        else if (g_ov == OV_INFO) { g_ov = OV_NONE; redraw(); }
        return;
    }
}

static void long_press(int id, int arg)
{
    if (id == H_ROW && arg >= 0 && arg < g_visN && !g_pick.op) {
        Item *it = &g_it[g_vis[arg]];
        if (it->kind == IK_HEADER || it->kind == IK_TRASH || it->kind == IK_SET) return;
        MessageBeep(MB_OK);
        if (g_selMode) { toggle_sel(g_vis[arg]); redraw(); return; }
        menu_open_item(g_vis[arg]);
    }
}

static int hit_at(int x, int y)
{
    int i;
    for (i = g_hitN - 1; i >= 0; i--) {
        if (x >= g_hit[i].r.left && x < g_hit[i].r.right && y >= g_hit[i].r.top && y < g_hit[i].r.bottom) {
            /* 겹침 화면이 떠 있으면 그 위 것만 */
            return i;
        }
    }
    return -1;
}

static void on_down(int x, int y)
{
    int h;
    KillTimer(g_hwnd, 2);
    t_down = 1; t_moved = 0; t_long = 0;
    t_x0 = x; t_y0 = y; t_lastY = y; t_scroll0 = g_scroll; t_vel = 0;
    t_lastT = GetTickCount();
    h = hit_at(x, y);
    t_hit = h;
    g_pressId = -1; g_pressArg = -1;
    if (h >= 0) {
        int id = g_hit[h].id;
        if (id == H_SBUP || id == H_SBDN) {
            g_sbdrag = id == H_SBUP ? 1 : 2;
            g_sbt0 = GetTickCount();
            SetTimer(g_hwnd, 5, 40, NULL);
            redraw();
            return;
        }
        g_pressId = id; g_pressArg = g_hit[h].arg;
        if (id == H_ROW) SetTimer(g_hwnd, 3, 550, NULL);
        redraw();
    }
    SetCapture(g_hwnd);
}

static void on_move(int x, int y)
{
    int dy;
    if (!t_down) return;
    if (g_sbdrag) return;
    dy = y - t_y0;
    if (!t_moved && (dy > S(8) || dy < -S(8) || x - t_x0 > S(12) || x - t_x0 < -S(12))) {
        t_moved = 1;
        KillTimer(g_hwnd, 3);
        g_pressId = -1;
        redraw();
    }
    if (t_moved && g_ov == OV_MENU) {
        g_menuScroll += t_lastY - y;
        t_lastY = y;
        redraw();
        return;
    }
    if (t_moved && !g_ov) {
        DWORD now = GetTickCount();
        g_scroll = t_scroll0 - dy;
        clamp_scroll();
        if (now != t_lastT) t_vel = (t_lastY - y) * 30 / (int)(now - t_lastT + 1);
        t_lastY = y;
        t_lastT = now;
        redraw();
    }
}

static void on_up(int x, int y)
{
    ReleaseCapture();
    KillTimer(g_hwnd, 3);
    if (g_sbdrag) {
        int ms = (int)(GetTickCount() - g_sbt0), dir = g_sbdrag == 1 ? -1 : 1;
        KillTimer(g_hwnd, 5);
        g_sbdrag = 0;
        if (ms < 250) {           /* 톡: 1/3 화면 미끄러지듯 */
            g_slideTo = g_scroll + dir * (g_listBot - g_listTop) / 3 * 2;
            if (g_slideTo < 0) g_slideTo = 0;
            if (g_slideTo > max_scroll()) g_slideTo = max_scroll();
            SetTimer(g_hwnd, 6, 25, NULL);
        }
        t_down = 0;
        redraw();
        return;
    }
    if (!t_down) return;
    t_down = 0;
    g_pressId = -1;
    if (t_moved) {
        if (!g_ov && (t_vel > S(3) || t_vel < -S(3))) SetTimer(g_hwnd, 2, 30, NULL);
        redraw();
        return;
    }
    if (t_long) { redraw(); return; }
    if (t_hit >= 0 && t_hit < g_hitN) {
        int h2 = hit_at(x, y);
        if (h2 == t_hit || (h2 >= 0 && g_hit[h2].id == g_hit[t_hit].id && g_hit[h2].arg == g_hit[t_hit].arg)) {
            g_keyMode = 0;
            activate(g_hit[t_hit].id, g_hit[t_hit].arg);
        }
    }
    redraw();
}

/* ------------------------------------------------------------------ 키 */
static void ensure_visible(int k)
{
    int y, h, vis = g_listBot - g_listTop;
    if (CUR.view == V_SETTINGS) { y = doc_head_h() + k * GROW_H; h = GROW_H; }
    else { y = row_y(k); h = row_h(k); }
    if (k == 0) { g_scroll = 0; return; }
    if (y < g_scroll) g_scroll = y;
    if (y + h > g_scroll + vis) g_scroll = y + h - vis;
    clamp_scroll();
}

static int on_key(WPARAM k)
{
    int n;
    if (k == VK_F1) { soft_left(); return 1; }
    if (k == VK_F2) { soft_right(); return 1; }
    if (k == VK_ESCAPE || k == VK_BACK) {
        if (g_ov == OV_MENU || g_ov == OV_INFO) { g_ov = OV_NONE; redraw(); return 1; }
        if (g_ov == OV_INPUT) { input_done(0); return 1; }
        if (g_ov == OV_CONFIRM) { confirm_done(0); return 1; }
        if (g_ov == OV_PROGRESS) { if (g_job) g_job->cancel = 1; redraw(); return 1; }
        if (g_searchOn) { search_end(); return 1; }
        if (g_selMode) { sel_end(); redraw(); return 1; }
        if (g_depth > 0) { go_back(); return 1; }
        if (g_pick.op) { pick_end(1); return 1; }
        return 1;
    }
    if (k != VK_UP && k != VK_DOWN && k != VK_LEFT && k != VK_RIGHT && k != VK_RETURN) return 0;
    if (g_ov == OV_PROGRESS) return 1;
    if (g_ov == OV_CONFIRM) { if (k == VK_RETURN) confirm_done(1); return 1; }
    if (g_ov == OV_INFO) { if (k == VK_RETURN) { g_ov = OV_NONE; redraw(); } return 1; }
    if (!g_keyMode) {
        g_keyMode = 1;
        if (g_ov == OV_MENU) g_ovFocus = 0;
        else if (g_focus < 0) {
            /* 화면에 보이는 첫 항목부터 */
            int i;
            g_focus = 0;
            if (CUR.view != V_SETTINGS) for (i = 0; i < g_visN; i++) if (row_y(i) >= g_scroll) { g_focus = i; break; }
            while (g_focus < g_visN - 1 && CUR.view == V_BROWSE && g_it[g_vis[g_focus]].kind == IK_HEADER) g_focus++;
        }
        redraw();
        if (k != VK_RETURN) return 1;
    }
    if (g_ov == OV_MENU) {
        if (k == VK_UP && g_ovFocus > 0) g_ovFocus--;
        else if (k == VK_DOWN && g_ovFocus < g_menuN - 1) g_ovFocus++;
        else if (k == VK_RETURN || k == VK_RIGHT) { menu_do(g_ovFocus); return 1; }
        else if (k == VK_LEFT) g_ov = OV_NONE;
        if (g_menuRh) {
            int fy = g_ovFocus * g_menuRh;
            if (fy < g_menuScroll) g_menuScroll = fy;
            if (fy + g_menuRh > g_menuScroll + g_menuBoxH) g_menuScroll = fy + g_menuRh - g_menuBoxH;
        }
        redraw();
        return 1;
    }
    n = CUR.view == V_SETTINGS ? settings_rows() : g_visN;
    if (n == 0) { if (k == VK_LEFT) go_back(); return 1; }
    if (g_focus >= n) g_focus = n - 1;
    if (g_focus < 0) g_focus = 0;
    if (view_grid()) {
        int c = grid_cols();
        if (k == VK_LEFT) { if (g_focus > 0) g_focus--; else go_back(); }
        else if (k == VK_RIGHT && g_focus < n - 1) g_focus++;
        else if (k == VK_UP && g_focus - c >= 0) g_focus -= c;
        else if (k == VK_DOWN && g_focus + c < n) g_focus += c;
        else if (k == VK_DOWN) g_focus = n - 1;
        else if (k == VK_RETURN) { activate(H_ROW, g_focus); return 1; }
    } else {
        if (k == VK_UP) {
            if (g_focus > 0) g_focus--;
            while (g_focus > 0 && CUR.view == V_BROWSE && g_it[g_vis[g_focus]].kind == IK_HEADER) g_focus--;
        } else if (k == VK_DOWN) {
            if (g_focus < n - 1) g_focus++;
            while (g_focus < n - 1 && CUR.view == V_BROWSE && g_it[g_vis[g_focus]].kind == IK_HEADER) g_focus++;
        } else if (k == VK_LEFT) { go_back(); return 1; }
        else if (k == VK_RIGHT) {
            if (CUR.view == V_SETTINGS) { settings_tap(g_focus); return 1; }
            long_press(H_ROW, g_focus);
            return 1;
        } else if (k == VK_RETURN) {
            if (CUR.view == V_SETTINGS) settings_tap(g_focus);
            else activate(H_ROW, g_focus);
            return 1;
        }
    }
    ensure_visible(g_focus);
    redraw();
    return 1;
}

/* ------------------------------------------------------------------ 소프트키 잡기 (M480Home·M480Web과 같은 방법) */
typedef BOOL (WINAPI *PFN_Unreg1)(UINT, UINT);
static int g_softOn;
static void softkeys_grab(int on)
{
#ifdef _WIN32_WCE
    static PFN_Unreg1 unreg;
    static int looked;
    if (!looked) {
        HMODULE m = LoadLibraryW(L"coredll.dll");
        looked = 1;
        if (m) unreg = (PFN_Unreg1)GetProcAddressW(m, L"UnregisterFunc1");
    }
    if (on && !g_softOn) {
        if (unreg) { unreg(MOD_KEYUP, VK_F1); unreg(MOD_KEYUP, VK_F2); }
        if (RegisterHotKey(g_hwnd, HK_SOFT1, MOD_KEYUP, VK_F1)) g_softOn |= 1;
        if (RegisterHotKey(g_hwnd, HK_SOFT2, MOD_KEYUP, VK_F2)) g_softOn |= 2;
    } else if (!on && g_softOn) {
        if (g_softOn & 1) UnregisterHotKey(g_hwnd, HK_SOFT1);
        if (g_softOn & 2) UnregisterHotKey(g_hwnd, HK_SOFT2);
        g_softOn = 0;
    }
#else
    (void)on;
#endif
}

typedef struct { DWORD cbSize, fdwFlags; RECT rcVisibleDesktop, rcSipRect; DWORD dwImDataSize; void *pvImData; } M_SIPINFO;
typedef BOOL (WINAPI *PSipGetInfo)(M_SIPINFO *);
static void fit_window(void)
{
#if defined(_WIN32_WCE) && !defined(PREVIEW_W)
    RECT r;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);
    MoveWindow(g_hwnd, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
#endif
}

/* ------------------------------------------------------------------ 창 */
static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        return 0;
    case WM_SIZE:
        W = LOWORD(lp); H = HIWORD(lp);
        clamp_scroll();
        redraw();
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (W > 0 && H > 0) paint_all(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        static HBRUSH b;
        static COLORREF bc = 0xFFFFFFFF;
        COLORREF want = g_ov == OV_INPUT ? (g_set.dark ? RGB(28, 28, 30) : RGB(255, 255, 255)) : C.search;
        if (bc != want) { if (b) DeleteObject(b); b = CreateSolidBrush(want); bc = want; }
        SetTextColor(dc, C.text);
        SetBkColor(dc, want);
        return (LRESULT)b;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == ID_EDIT && HIWORD(wp) == EN_CHANGE && g_searchOn && g_edit) {
            GetWindowTextW(g_edit, g_query, 127);
            build_vis();
            g_focus = -1;
            g_scroll = 0;
            redraw();
        }
        return 0;
    case WM_TIMER:
        if (wp == 2) {                     /* 관성 */
            g_scroll += t_vel;
            clamp_scroll();
            t_vel = t_vel * 9 / 10;
            if (t_vel < 2 && t_vel > -2) KillTimer(hwnd, 2);
            if (g_scroll == 0 || g_scroll == max_scroll()) KillTimer(hwnd, 2);
            redraw();
        } else if (wp == 3) {
            KillTimer(hwnd, 3);
            if (t_down && !t_moved && t_hit >= 0 && t_hit < g_hitN) {
                t_long = 1;
                g_pressId = -1;
                long_press(g_hit[t_hit].id, g_hit[t_hit].arg);
            }
        } else if (wp == 4) {
            if (GetTickCount() > g_toastUntil) { KillTimer(hwnd, 4); g_toast[0] = 0; redraw(); }
        } else if (wp == 5) {
            if (g_sbdrag && GetTickCount() - g_sbt0 > 200) sb_step(g_sbdrag == 1 ? -1 : 1);
        } else if (wp == 6) {
            int d = g_slideTo - g_scroll;
            if (g_slideTo < 0 || (d < 2 && d > -2)) { if (g_slideTo >= 0) g_scroll = g_slideTo; g_slideTo = -1; KillTimer(hwnd, 6); }
            else g_scroll += d / 3 ? d / 3 : (d > 0 ? 1 : -1);
            clamp_scroll();
            redraw();
        }
        return 0;
    case WM_APP_PROG:
        if (g_ov == OV_PROGRESS) redraw();
        return 0;
    case WM_APP_DONE:
        if (g_job) on_job_done();
        return 0;
    case WM_APP_INFO:
        if (g_ov == OV_INFO) redraw();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) {
            softkeys_grab(1);
            fit_window();
            /* 다른 앱에서 돌아오면 목록 새로 (파일이 바뀌었을 수 있음) */
            if (!g_ov && !g_selMode && !g_searchOn && (CUR.view == V_FOLDER || CUR.view == V_RECENT || CUR.view == V_BROWSE)) {
                int sc = g_scroll, f = g_focus;
                reload(1);
                g_scroll = sc; g_focus = f;
                clamp_scroll();
            }
        } else softkeys_grab(0);
        break;
    case WM_HOTKEY:
        if (wp == HK_SOFT1 || wp == HK_SOFT2) {
            if (LOWORD(lp) & MOD_KEYUP) {
                if (wp == HK_SOFT1) soft_left(); else soft_right();
            }
            return 0;
        }
        break;
    case WM_SETTINGCHANGE:
        fit_window();
        break;
    case WM_LBUTTONDOWN: on_down((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
    case WM_MOUSEMOVE: on_move((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
    case WM_LBUTTONUP: on_up((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
    case WM_KEYDOWN:
        if (on_key(wp)) return 0;
        break;
    case WM_CLOSE:
        if (g_job) { g_job->cancel = 1; return 0; }
        break;
    case WM_DESTROY:
        softkeys_grab(0);
        save_settings();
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

#ifdef PREVIEW_W
#include "../test/preview/preview.h"
#endif

#ifndef _WIN32_WCE
#define WinMain wWinMain
#endif
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmd, int show)
{
    WNDCLASSW wc;
    MSG m;
    HWND prev;
    HDC sdc;
    RECT wa;
    wchar_t *slash;
    (void)hPrev;

    prev = FindWindowW(APP_CLASS, NULL);
    if (prev) { SetForegroundWindow((HWND)((ULONG_PTR)prev | 1)); return 0; }
    g_inst = hInst;

    GetModuleFileNameW(NULL, g_exeDir, MAX_PATH);
    slash = wcsrchr(g_exeDir, L'\\');
    if (slash) slash[1] = 0; else wcscpy(g_exeDir, L"\\");

    sdc = GetDC(NULL);
    g_scale = GetDeviceCaps(sdc, LOGPIXELSY) >= 150 ? 2 : 1;
    ReleaseDC(NULL, sdc);
    fTitle = make_font(S(21), 1);
    fNav = make_font(S(14), 0);
    fNavB = make_font(S(14), 1);
    fRow = make_font(S(13), 0);
    fRowB = make_font(S(13), 1);
    fSub = make_font(S(11), 0);
    fSmall = make_font(S(10), 0);
    fTab = make_font(S(10), 0);
    fBadge = make_font(S(7) + 1, 1);
    fHead = make_font(S(15), 1);
    fMenu = make_font(S(13), 0);

    if (!load_settings()) {
        if (path_exists(L"\\My Documents")) g_fav[g_favN++] = wdup(L"\\My Documents");
        scan_volumes();
        if (g_volN) {
            wchar_t p[MAX_PATH];
            path_join(p, g_vol[0], L"M480-APP");
            if (path_exists(p) && g_favN < MAX_FAV) g_fav[g_favN++] = wdup(p);
        }
        save_settings();
    }
    apply_theme();
    g_nav[0].view = V_BROWSE;

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.hbrBackground = NULL;
    wc.lpszClassName = APP_CLASS;
    RegisterClassW(&wc);

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
#ifdef PREVIEW_W
    {
        RECT r;
        r.left = 0; r.top = 0; r.right = PREVIEW_W; r.bottom = PREVIEW_H;
        AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE);
        g_hwnd = CreateWindowW(APP_CLASS, APP_TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               0, 0, r.right - r.left, r.bottom - r.top, NULL, NULL, hInst, NULL);
    }
#else
    g_hwnd = CreateWindowW(APP_CLASS, APP_TITLE, WS_VISIBLE | WS_CLIPCHILDREN,
                           wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top, NULL, NULL, hInst, NULL);
#endif
    if (!g_hwnd) return 0;

    /* 명령줄로 폴더를 주면 거기서 시작 (다른 앱에서 부를 때) */
    if (cmd && cmd[0]) {
        wchar_t p[MAX_PATH];
        int i = 0;
        while (*cmd == L' ' || *cmd == L'"') cmd++;
        while (cmd[i] && cmd[i] != L'"' && i < MAX_PATH - 1) { p[i] = cmd[i]; i++; }
        p[i] = 0;
        if (p[0]) {
            DWORD a = GetFileAttributesW(p);
            if (a != 0xFFFFFFFF && (a & FILE_ATTRIBUTE_DIRECTORY)) { g_depth = 1; g_nav[1].view = V_FOLDER; wcscpy(g_nav[1].path, p); }
            else if (a != 0xFFFFFFFF && arc_is_archive_name(p)) {
                wchar_t par[MAX_PATH];
                parent_dir(p, par);
                g_depth = 1; g_nav[1].view = V_FOLDER; wcscpy(g_nav[1].path, par);
                reload(0);
                open_archive(p);
            }
        }
    }
    reload(0);
#ifdef PREVIEW_W
    preview_setup();
#endif
    ShowWindow(g_hwnd, show);
    UpdateWindow(g_hwnd);
    softkeys_grab(1);

    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
