/*
 * M480Home - SCH-M480(WM6.1)용 손가락으로 쓰기 쉬운 홈 화면
 *
 *  - 홈: 큰 시계·날짜·배터리·인터넷 상태 + 큰 앱 아이콘 칸 (좌우로 밀어 페이지 넘김)
 *  - 전체 앱: 시작 메뉴의 모든 프로그램을 큰 글씨 목록으로 (꾹 누르면 홈에 추가/빼기)
 *  - 실행 중: 켜져 있는 앱 목록, 눌러서 전환, ✕로 닫기, 모두 닫기, 남은 메모리
 *  - 설정: 소리 크기, 화면 끄기, 오늘 화면 대신 쓰기, 자동 시작, 아이콘 크기, 시계 형식
 *  - 배경화면: 기본 색 배경 9가지 또는 내 사진(JPG/PNG/BMP), 어둡게 조절
 *  - 아이콘 자리: 꾹 누른 채 끌어서 아무 칸에나 (빈칸 허용, 화면 끝에 대면 페이지 넘김)
 *  - 홈 맨 위 Wi-Fi·블루투스 단추: 누르면 켜기/끄기·설정 열기 메뉴, 꾹 누르면 설정 바로 열기
 *  - 아이콘 블럭·Wi-Fi/블루투스 단추 반투명 (설정에서 정도 조절)
 *  - 앱마다 블럭 색·아이콘(내장 그림 18가지) 바꾸기, 아이콘 없는 앱은 내장 그림 자동
 *  - 폴더: 홈에 폴더를 만들어 앱을 넣어 정리 (앱을 폴더 위에 끌어 놓기, 이름·색 바꾸기)
 *  - 위젯: 음악(M480 뮤직 조작), 배터리, 시계, 메모리, 저장 공간, 데이터(앱별 사용량) (홈 한 줄을 차지, 끌어서 옮기기)
 *  - 오늘(Today) 화면이 앞으로 나오면 자동으로 M480Home을 대신 보여 줌 (설정에서 끌 수 있음)
 *
 * 키: 방향키 이동, 가운데(확인) 실행, 왼쪽 소프트키(통화 단추 위) 전체 앱, 오른쪽 소프트키 설정, 뒤로 = 홈
 *     (아래 단추 줄은 없앰 — 실행 중은 메모리 위젯이나 설정 맨 위에서)
 */
#include <windows.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_ASSERT(x) ((void)0)
#include "stb_image.h"

#define APP_CLASS L"M480HomeWnd"
#define APP_TITLE L"M480 홈"
#define APP_VER   L"2.2"

#ifndef VK_OFF
#define VK_OFF 0xDF
#endif
#ifndef KEYEVENTF_SILENT
#define KEYEVENTF_SILENT 0x0004
#endif

/* ------------------------------------------------------------------ */
/* 색 (M480Music과 같은 어두운 테마)                                    */
/* ------------------------------------------------------------------ */
#define C_BG      RGB(12, 12, 14)
#define C_CARD    RGB(30, 30, 34)
#define C_PRESS   RGB(58, 58, 66)
#define C_TEXT    RGB(246, 246, 248)
#define C_SUB     RGB(150, 150, 158)
#define C_DIM     RGB(90, 90, 98)
#define C_SEP     RGB(40, 40, 44)
#define C_ACCENT  RGB(255, 112, 84)
#define C_OK      RGB(90, 210, 120)
#define C_WARN    RGB(255, 196, 60)
#define C_BAD     RGB(240, 70, 70)
#define C_FOCUS   RGB(255, 150, 120)

static const COLORREF PAL[] = {
    RGB(220, 70, 96), RGB(240, 128, 50), RGB(70, 140, 240), RGB(60, 170, 110),
    RGB(150, 90, 230), RGB(220, 170, 40), RGB(40, 170, 200), RGB(220, 90, 160),
    RGB(110, 130, 150), RGB(200, 100, 70)
};

/* ------------------------------------------------------------------ */
/* 전역                                                                */
/* ------------------------------------------------------------------ */
static HWND g_hwnd;
static HINSTANCE g_inst;
static wchar_t g_exeDir[MAX_PATH], g_exePath[MAX_PATH];
static int g_scale = 1;
#define S(x) ((x) * g_scale)
static int W, H;

static HFONT fClock, fHead, fBold, fNorm, fSmall, fLetter, fLetterB;

typedef struct {
    wchar_t path[MAX_PATH];   /* 실행할 파일 (.exe 또는 .lnk) */
    wchar_t key[MAX_PATH];    /* 중복 확인용 (실제 대상 경로, 소문자) */
    wchar_t name[64];
    HICON icon;
    int iconTried;
    int pos;                  /* 홈 칸 번호 (페이지*칸수 + 칸) */
    int color;                /* 0 자동, k: BLOCK[k-1] */
    int glyph;                /* 0 자동, -1 원래 아이콘, k: 내장 그림 k */
    int fid;                  /* >0: 이 칸은 폴더 (폴더 번호) */
    int infolder;             /* >0: 이 앱은 그 번호 폴더 안에 있음 (pos는 폴더 안 순서) */
    int wid;                  /* >0: 이 칸은 위젯 (W_MUSIC..), pos는 위젯 왼쪽 칸 */
    int wspan;                /* 위젯 가로 칸 수 (0: 줄 전체, 1: 작게, 2: 보통) */
    HICON sicon;              /* 작은 아이콘 (폴더 미리보기용) */
    int siconTried;
} App;

#define MAX_FAV 120
#define MAX_ALL 200
static App g_fav[MAX_FAV];
static int g_favN;
static App g_all[MAX_ALL];
static int g_allN;

typedef struct { HWND h; wchar_t title[64]; } RunWin;
#define MAX_RUN 40
static RunWin g_run[MAX_RUN];
static int g_runN;

/* 설정 */
static struct {
    int replaceToday;   /* 오늘 화면 대신 쓰기 */
    int grid;           /* 0: 3x3, 1: 4x3, 2: 3x2 크게, 3: 4x4 (기본) */
    int clock24;
    int wallType;       /* 0 없음, 1..: 기본 배경, WALL_PHOTO: 사진 */
    int wallDim;        /* 0 그대로, 1 조금, 2 많이 어둡게 */
    wchar_t wallPath[MAX_PATH];
    int addPos;         /* '앱 추가' 칸 자리 (-1: 첫 빈칸) */
    int opacity;        /* 0 불투명 .. 4 거의 투명 */
} g_set = { 1, 3, 1, 1, 1, L"", -1, 2 };
static int g_grid44;        /* 설정 파일이 4×4 바뀐 뒤(2.1) 것인지 */
#define LIFT_ADD 999        /* g_lift 값: '앱 추가' 칸을 들어 올림 */
#define WALL_PHOTO 100

/* 화면 */
enum { SCR_HOME, SCR_ALL, SCR_RUN, SCR_SET, SCR_WALL, SCR_EDIT, SCR_DATA, SCR_N };
static int g_editIdx = -1;   /* 색·아이콘 바꾸는 앱 (-1: 모든 앱 색) */
static int g_folderOpen = -1;  /* 열려 있는 폴더 (g_fav 번호) */
static int g_namePick = -1;    /* 이름 고르는 폴더 (g_fav 번호) */
static int g_addFolder;        /* 전체 앱 '넣기' 대상 폴더 번호 (0: 홈) */
static int g_fscroll;          /* 폴더 안 목록 세로 위치 */
static int g_fmax, g_fpage;    /* 폴더 안 목록: 최대 스크롤, 한 번에 넘길 양 */
static int g_sbdrag;           /* 스크롤 단추 누르는 중: 1 ▲, 2 ▼ */
static int g_modalHit0;        /* 맨 위 창(폴더·이름 고르기)의 첫 눌림 영역 번호 (-1: 없음) */
static HWND g_editWnd;         /* 폴더 이름 직접 입력 칸 */
static int g_scr = SCR_HOME;
static int g_page;
static int g_scroll[SCR_N], g_contentH[SCR_N];
static int g_addMode;       /* 전체 앱 화면을 '홈에 추가' 용도로 열었음 */
static int g_focus = -1;    /* 방향키 선택 (홈: 칸 번호, 목록: 줄 번호) */
static int g_keyMode;

/* 터치 */
static int t_down, t_moved, t_long, t_x0, t_y0, t_lx, t_ly, t_scroll0, t_vel;
static DWORD t_lt;
static int t_hit = -1;      /* 눌린 영역 번호 */
static int g_swipeX;        /* 홈 페이지 밀기 중 가로 이동량 */
static int g_lift = -1;     /* 꾹 눌러 들어 올린 아이콘 (g_fav 번호) */
static int g_dragging, g_dx, g_dy, g_hover = -1, g_liftX, g_liftY;
static int g_addFrom;       /* 새로 넣는 앱이 들어갈 첫 칸 */
static int g_gTop, g_gW, g_gH, g_gCols, g_gRows;
static void grid_dims(int *cols, int *rows);
static void go(int scr);

/* 눌림 영역 */
enum {
    H_NONE, H_TILE, H_WBTN, H_DMODE, H_SBUP, H_SBDN, H_EMPTY, H_ADDTILE, H_FBG, H_FAPP, H_FADD, H_FNAME, H_FDEL, H_FCLOSE, H_NPRESET, H_NINPUT, H_NOK, H_NCANCEL, H_NBG, H_ECOLOR, H_EGLYPH, H_EALL, H_EAUTOALL, H_QWIFI, H_QBT, H_WDIM, H_WPRESET, H_WPIC, H_NAV_ALL, H_NAV_RUN, H_NAV_SET, H_BACK, H_ROW, H_CLOSE, H_CLOSEALL,
    H_VOLDN, H_VOLUP, H_OFF, H_OPT, H_MENU, H_MENU_BG, H_DOT, H_DONE
};
typedef struct { RECT r; int id, arg; } Hit;
#define MAX_HIT 96
static Hit g_hit[MAX_HIT];
static int g_hitN;

/* 꾹 누르면 나오는 메뉴 */
enum { M_FAV_REMOVE = 1, M_FAV_EDIT, M_ADD_WIDGET, M_WIDGET_PICK, M_WIDGET_SIZE, M_FOLDER_NEW, M_FOLDER_PUT, M_FOLDER_OUT, M_FOLDER_OPEN, M_FOLDER_NAME,
       M_FOLDER_DEL, M_FOLDER_DELOK, M_ADD_APPS, M_ADD_FOLDER, M_ALL_ADD, M_ALL_REMOVE, M_RUN_CLOSE, M_WIFI_TOGGLE, M_WIFI_SET, M_BT_TOGGLE, M_BT_SET, M_CANCEL };
static struct {
    int on, target;
    wchar_t title[64];
    const wchar_t *hint;
    int n, act[8], arg[8];
    const wchar_t *label[8];
} g_menu;

/* 알림 한 줄 */
static wchar_t g_toast[80];
static DWORD g_toastUntil;
static DWORD g_lastLaunch;

/* 상태 */
static int g_batt = -1, g_charging, g_net;
static DWORD g_battLife = 0xFFFFFFFF;   /* 남은 시간 (초), 모르면 0xFFFFFFFF */
static int g_vol = -1;          /* 0..10 */
static int g_lastMin = -1;

/* ------------------------------------------------------------------ */
/* 동적으로 불러오는 함수 (기기마다 없을 수도 있음)                      */
/* ------------------------------------------------------------------ */
typedef struct {
    BYTE ACLineStatus, BatteryFlag, BatteryLifePercent, Reserved1;
    DWORD BatteryLifeTime, BatteryFullLifeTime;
    BYTE Reserved2, BackupBatteryFlag, BackupBatteryLifePercent, Reserved3;
    DWORD BackupBatteryLifeTime, BackupBatteryFullLifeTime;
} MyPowerEx;
typedef BOOL (WINAPI *PFN_PowerEx)(MyPowerEx *, BOOL);
typedef BOOL (WINAPI *PFN_ShellEx)(SHELLEXECUTEINFOW *);
typedef DWORD_PTR (WINAPI *PFN_FileInfo)(LPCWSTR, DWORD, SHFILEINFOW *, UINT, UINT);
typedef BOOL (WINAPI *PFN_Special)(HWND, LPWSTR, int, BOOL);
static PFN_PowerEx pPowerEx;
static PFN_ShellEx pShellEx;
static PFN_FileInfo pFileInfo;
static PFN_Special pSpecial;
typedef BOOL (WINAPI *PFN_FullScreen)(HWND, DWORD);
static PFN_FullScreen pFullScreen;
static HWND g_sipHidden;    /* 우리가 숨긴 키보드 단추 창 */

/* 1.4: 전원 알림 — 화면이 꺼져 있거나 막 깨어난 순간에는 일을 쉼
 *  (깨어나는 순간 배터리·무선 상태를 한꺼번에 읽으면 전력이 몰려
 *   낡은 배터리에서 전원이 나갈 수 있음) */
typedef HANDLE (WINAPI *PFN_CreateMQ)(LPCWSTR, void *);
typedef BOOL   (WINAPI *PFN_ReadMQ)(HANDLE, LPVOID, DWORD, LPDWORD, DWORD, DWORD *);
typedef HANDLE (WINAPI *PFN_ReqPN)(HANDLE, DWORD);
typedef DWORD  (WINAPI *PFN_SetPS)(LPCWSTR, DWORD, DWORD);
static PFN_CreateMQ pCreateMQ;
static PFN_ReadMQ pReadMQ;
static PFN_ReqPN pReqPN;
static PFN_SetPS pSetPS;
#define WM_POWEREV   (WM_APP + 21)
#define WAKE_QUIET_MS 3000
static int g_quiet;          /* 1 = 화면 꺼짐 / 막 깨어남: 상태 읽기 쉼 */
static int g_wakePending;    /* 다시 시작 타이머(9)가 걸려 있음 */

static void load_funcs(void)
{
    HMODULE h = LoadLibraryW(L"coredll.dll");
    if (!h) return;
    pPowerEx = (PFN_PowerEx)GetProcAddressW(h, L"GetSystemPowerStatusEx");
    pShellEx = (PFN_ShellEx)GetProcAddressW(h, L"ShellExecuteEx");
    pFileInfo = (PFN_FileInfo)GetProcAddressW(h, L"SHGetFileInfo");
    pSpecial = (PFN_Special)GetProcAddressW(h, L"SHGetSpecialFolderPath");
    pCreateMQ = (PFN_CreateMQ)GetProcAddressW(h, L"CreateMsgQueue");
    pReadMQ = (PFN_ReadMQ)GetProcAddressW(h, L"ReadMsgQueue");
    pReqPN = (PFN_ReqPN)GetProcAddressW(h, L"RequestPowerNotifications");
    pSetPS = (PFN_SetPS)GetProcAddressW(h, L"SetSystemPowerState");
    h = LoadLibraryW(L"aygshell.dll");
    if (h) pFullScreen = (PFN_FullScreen)GetProcAddressW(h, L"SHFullScreen");
}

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
static void lower(wchar_t *s) { for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s += 32; }
static int ends_with(const wchar_t *s, const wchar_t *e)
{
    size_t a = wcslen(s), b = wcslen(e);
    return a >= b && _wcsicmp(s + a - b, e) == 0;
}
static const wchar_t *base_name(const wchar_t *p)
{
    const wchar_t *s = wcsrchr(p, L'\\');
    return s ? s + 1 : p;
}
static unsigned hash_str(const wchar_t *s)
{
    unsigned h = 5381;
    for (; *s; s++) h = h * 33 + *s;
    return h;
}
static void toast(const wchar_t *s)
{
    wcsncpy(g_toast, s, 79); g_toast[79] = 0;
    g_toastUntil = GetTickCount() + 1800;
    SetTimer(g_hwnd, 4, 300, NULL);
}
static void redraw(void) { InvalidateRect(g_hwnd, NULL, FALSE); }

/* ------------------------------------------------------------------ */
/* 바로 가기(.lnk) 읽기: CE의 lnk는  25#"\경로\앱.exe" 인자  형태의 글자 파일 */
/* ------------------------------------------------------------------ */
static int lnk_target(const wchar_t *lnk, wchar_t *out)
{
    HANDLE f = CreateFileW(lnk, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    char buf[600];
    DWORD n = 0;
    char *p, *e;
    wchar_t w[MAX_PATH * 2];
    out[0] = 0;
    if (f == INVALID_HANDLE_VALUE) return 0;
    ReadFile(f, buf, sizeof(buf) - 1, &n, NULL);
    CloseHandle(f);
    buf[n] = 0;
    p = strchr(buf, '#');
    if (!p) return 0;
    p++;
    if (*p == '"') {
        p++;
        e = strchr(p, '"');
        if (!e) return 0;
        *e = 0;
    } else {
        for (e = p; *e && *e != '\r' && *e != '\n'; e++) ;
        *e = 0;
    }
    if (!MultiByteToWideChar(CP_ACP, 0, p, -1, w, MAX_PATH * 2)) return 0;
    /* 따옴표 없는 경로에 인자가 붙어 있으면 앞부분만 */
    if (!file_exists(w)) {
        wchar_t *sp = wcschr(w, L' ');
        while (sp) {
            *sp = 0;
            if (file_exists(w)) break;
            *sp = L' ';
            sp = wcschr(sp + 1, L' ');
        }
    }
    wcsncpy(out, w, MAX_PATH - 1);
    out[MAX_PATH - 1] = 0;
    return out[0] != 0;
}

/* 알려진 앱은 한글 이름으로 */
static const struct { const wchar_t *exe, *name; } KNOWN[] = {
    { L"m480web.exe", L"웹 브라우저" },
    { L"m480tube.exe", L"유튜브" },
    { L"m480music.exe", L"음악" },
    { L"m480comic.exe", L"만화" },
    { L"emulator.exe", L"게임 에뮬" },
    { L"m480wipi.exe", L"피처폰 게임" },
    { L"abyss_wm61.exe", L"심연의 미궁" },
    { L"m480call.exe", L"통화" },
    { L"d2m480.exe", L"디아블로2" },
    { L"fexplore.exe", L"파일 탐색기" },
    { L"ctlpnl.exe", L"설정" },
    { L"calc.exe", L"계산기" },
    { L"calendar.exe", L"일정" },
    { L"tmail.exe", L"메시지" },
    { L"pimg.exe", L"사진" },
    { L"wmplayer.exe", L"미디어 재생" },
    { L"notes.exe", L"메모" },
    { L"taskmgr.exe", L"작업 관리자" },
    { NULL, NULL }
};
static const wchar_t *known_name(const wchar_t *path)
{
    const wchar_t *b = base_name(path);
    int i;
    for (i = 0; KNOWN[i].exe; i++) if (_wcsicmp(b, KNOWN[i].exe) == 0) return KNOWN[i].name;
    return NULL;
}

static void app_set(App *a, const wchar_t *path, const wchar_t *target, const wchar_t *name)
{
    const wchar_t *kn = known_name(target && target[0] ? target : path);
    memset(a, 0, sizeof(*a));
    wcsncpy(a->path, path, MAX_PATH - 1);
    wcsncpy(a->key, target && target[0] ? target : path, MAX_PATH - 1);
    lower(a->key);
    if (kn) wcsncpy(a->name, kn, 63);
    else if (name) wcsncpy(a->name, name, 63);
    else {
        const wchar_t *b = base_name(path);
        wchar_t *dot;
        wcsncpy(a->name, b, 63);
        dot = wcsrchr(a->name, L'.');
        if (dot) *dot = 0;
    }
}

static void app_free_icon(App *a)
{
    if (a->icon) DestroyIcon(a->icon);
    if (a->sicon) DestroyIcon(a->sicon);
    a->icon = NULL;
    a->iconTried = 0;
    a->sicon = NULL;
    a->siconTried = 0;
}

static HICON app_icon(App *a)
{
    if (a->fid || a->wid) return NULL;
    if (!a->iconTried) {
        a->iconTried = 1;
        if (pFileInfo) {
            SHFILEINFOW fi;
            memset(&fi, 0, sizeof(fi));
            if (pFileInfo(a->path, 0, &fi, sizeof(fi), SHGFI_ICON | SHGFI_LARGEICON) && fi.hIcon)
                a->icon = fi.hIcon;
        }
    }
    return a->icon;
}

static HICON app_small_icon(App *a)
{
    if (a->fid || a->wid) return NULL;
    if (!a->siconTried) {
        a->siconTried = 1;
        if (pFileInfo) {
            SHFILEINFOW fi;
            memset(&fi, 0, sizeof(fi));
            if (pFileInfo(a->path, 0, &fi, sizeof(fi), SHGFI_ICON | SHGFI_SMALLICON) && fi.hIcon)
                a->sicon = fi.hIcon;
        }
    }
    return a->sicon;
}

static int is_self(const wchar_t *key)
{
    return wcsstr(key, L"m480home") != NULL;
}

/* ------------------------------------------------------------------ */
/* 전체 앱: 시작 메뉴 훑기                                              */
/* ------------------------------------------------------------------ */
static int all_find(const wchar_t *key)
{
    int i;
    for (i = 0; i < g_allN; i++) if (wcscmp(g_all[i].key, key) == 0) return i;
    return -1;
}

static void scan_dir(const wchar_t *dir, int depth)
{
    wchar_t pat[MAX_PATH], full[MAX_PATH], tgt[MAX_PATH], name[64];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == L'.') continue;
        _snwprintf(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < 1) scan_dir(full, depth + 1);
            continue;
        }
        if (!ends_with(fd.cFileName, L".lnk") || g_allN >= MAX_ALL) continue;
        wcsncpy(name, fd.cFileName, 63); name[63] = 0;
        if (wcslen(name) > 4) name[wcslen(name) - 4] = 0;
        lnk_target(full, tgt);
        {
            App a;
            app_set(&a, full, tgt, name);
            if (is_self(a.key) || all_find(a.key) >= 0) continue;
            g_all[g_allN++] = a;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static int cmp_app(const void *x, const void *y)
{
    return wcscmp(((const App *)x)->name, ((const App *)y)->name);
}

static void special_dir(int csidl, wchar_t *out, const wchar_t *const *fallbacks)
{
    int i;
    out[0] = 0;
    if (pSpecial && pSpecial(NULL, out, csidl, FALSE) && dir_exists(out)) return;
    for (i = 0; fallbacks[i]; i++) if (dir_exists(fallbacks[i])) { wcscpy(out, fallbacks[i]); return; }
    wcscpy(out, fallbacks[0]);
}

static const wchar_t *const FB_PROGRAMS[] = { L"\\Windows\\Start Menu\\Programs", L"\\Windows\\시작 메뉴\\프로그램", NULL };
static const wchar_t *const FB_START[] = { L"\\Windows\\Start Menu", L"\\Windows\\시작 메뉴", NULL };
static const wchar_t *const FB_STARTUP[] = { L"\\Windows\\StartUp", L"\\Windows\\시작프로그램", L"\\Windows\\시작 프로그램", NULL };

static void scan_all(void)
{
    wchar_t d[MAX_PATH], pat[MAX_PATH], full[MAX_PATH], tgt[MAX_PATH], name[64];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int i;
    for (i = 0; i < g_allN; i++) app_free_icon(&g_all[i]);
    g_allN = 0;
    special_dir(2 /* CSIDL_PROGRAMS */, d, FB_PROGRAMS);
    scan_dir(d, 0);
    /* 시작 메뉴 맨 위 칸 (하위 폴더는 프로그램 폴더라 이미 봤음) */
    special_dir(0x0b /* CSIDL_STARTMENU */, d, FB_START);
    _snwprintf(pat, MAX_PATH, L"%s\\*.lnk", d);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            App a;
            if (g_allN >= MAX_ALL) break;
            _snwprintf(full, MAX_PATH, L"%s\\%s", d, fd.cFileName);
            wcsncpy(name, fd.cFileName, 63); name[63] = 0;
            if (wcslen(name) > 4) name[wcslen(name) - 4] = 0;
            lnk_target(full, tgt);
            app_set(&a, full, tgt, name);
            if (is_self(a.key) || all_find(a.key) >= 0) continue;
            g_all[g_allN++] = a;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
#ifdef PREVIEW_W
    if (g_allN == 0) {
        static const wchar_t *demo[] = { L"계산기", L"게임 에뮬", L"만화", L"메시지", L"사진", L"설정",
            L"심연의 미궁", L"웹 브라우저", L"유튜브", L"음악", L"인터넷 익스플로러", L"일정", L"파일 탐색기",
            L"피처폰 게임", L"통화", NULL };
        for (i = 0; demo[i]; i++) {
            wchar_t p[64];
            _snwprintf(p, 64, L"\\demo\\%d.lnk", i);
            app_set(&g_all[g_allN], p, NULL, demo[i]);
            g_allN++;
        }
    }
#endif
    qsort(g_all, g_allN, sizeof(App), cmp_app);
}

/* ------------------------------------------------------------------ */
/* 홈(즐겨찾기)                                                         */
/* ------------------------------------------------------------------ */
static int fav_find(const wchar_t *key)
{
    int i;
    for (i = 0; i < g_favN; i++) if (wcscmp(g_fav[i].key, key) == 0) return i;
    return -1;
}
static int fav_at(int pos)
{
    int i;
    int c, r;
    grid_dims(&c, &r);
    for (i = 0; i < g_favN; i++) {
        if (g_fav[i].infolder) continue;
        if (g_fav[i].wid) {
            int sp = g_fav[i].wspan <= 0 || g_fav[i].wspan > c ? c : g_fav[i].wspan;
            if (pos >= g_fav[i].pos && pos < g_fav[i].pos + sp) return i;
        } else if (g_fav[i].pos == pos) return i;
    }
    return -1;
}
/* 위젯 가로 칸 수 (지금 칸 배치 기준) */
static int wspan_of(const App *a)
{
    int c, r;
    grid_dims(&c, &r);
    return a->wspan <= 0 || a->wspan > c ? c : a->wspan;
}
/* pos부터 sp칸이 같은 줄에서 모두 비었나 (self는 비어 있다고 봄) */
static int run_free(int pos, int sp, int self)
{
    int c, r, k, q;
    grid_dims(&c, &r);
    if (pos < 0 || pos % c + sp > c) return 0;
    for (k = 0; k < sp; k++) {
        q = fav_at(pos + k);
        if (q >= 0 && q != self) return 0;
        if (pos + k == g_set.addPos && g_set.addPos >= 0) return 0;
    }
    return 1;
}
static int find_run(int sp, int from, int self)
{
    int p = from < 0 ? 0 : from;
    while (!run_free(p, sp, self)) p++;
    return p;
}
static int first_free(int from)
{
    int p = from < 0 ? 0 : from;
    while (fav_at(p) >= 0) p++;
    return p;
}
static int add_pos(void)
{
    if (g_set.addPos >= 0 && fav_at(g_set.addPos) < 0) return g_set.addPos;
    return first_free(0);
}
static int per_page(void)
{
    int c, r;
    grid_dims(&c, &r);
    return c * r;
}
static int fav_add(const App *a)
{
    if (g_favN >= MAX_FAV || fav_find(a->key) >= 0) return 0;
    g_fav[g_favN] = *a;
    g_fav[g_favN].icon = NULL;
    g_fav[g_favN].iconTried = 0;
    g_fav[g_favN].sicon = NULL;
    g_fav[g_favN].siconTried = 0;
    g_fav[g_favN].infolder = 0;
    {
        /* '앱 추가' 칸 자리는 비켜서 넣음 (그 칸이 계속 그 자리에 있도록) */
        int p = g_addFrom < 0 ? 0 : g_addFrom;
        while (fav_at(p) >= 0 || p == g_set.addPos) p++;
        g_fav[g_favN].pos = p;
    }
    g_favN++;
    return 1;
}
static void fav_remove(int i)
{
    if (i < 0 || i >= g_favN) return;
    if (g_fav[i].fid) {                    /* 폴더를 지우면 안의 앱은 홈 빈칸으로 */
        int k, fid = g_fav[i].fid;
        for (k = 0; k < g_favN; k++)
            if (g_fav[k].infolder == fid) { g_fav[k].infolder = 0; g_fav[k].pos = -1; }
        for (k = 0; k < g_favN; k++)
            if (g_fav[k].pos == -1 && !g_fav[k].infolder && !g_fav[k].fid) {
                int p = 0;
                while (fav_at(p) >= 0 || p == g_set.addPos || (p == g_fav[i].pos)) p++;
                g_fav[k].pos = p;
            }
    }
    if (g_lift == i) g_lift = -1;
    if (g_folderOpen == i) g_folderOpen = -1;
    else if (g_folderOpen > i) g_folderOpen--;
    app_free_icon(&g_fav[i]);
    memmove(&g_fav[i], &g_fav[i + 1], sizeof(App) * (g_favN - i - 1));
    g_favN--;
}

/* 아이콘 크기(칸 수)를 바꿀 때: 같은 페이지·줄·칸 자리는 그대로, 새 칸 밖으로 나간 것만 빈칸으로 */
static void regrid(int oldGrid, int newGrid)
{
    static const int gc[4] = { 3, 4, 3, 4 }, gr[4] = { 3, 3, 2, 4 };
    int oc = gc[oldGrid % 4], orr = gr[oldGrid % 4], nc = gc[newGrid % 4], nr = gr[newGrid % 4];
    int i, lost[MAX_FAV], nl = 0;
    for (i = 0; i < g_favN; i++) {
        int pg = g_fav[i].pos / (oc * orr), cell = g_fav[i].pos % (oc * orr), r = cell / oc, c = cell % oc;
        if (g_fav[i].infolder) continue;
        if (g_fav[i].wid) {
            int sp = g_fav[i].wspan <= 0 || g_fav[i].wspan > nc ? nc : g_fav[i].wspan;
            if (r < nr) g_fav[i].pos = pg * nc * nr + r * nc + (c + sp > nc ? nc - sp : c);
            else { g_fav[i].pos = -1000 - i; lost[nl++] = i; }
            continue;
        }
        if (r < nr && c < nc) g_fav[i].pos = pg * nc * nr + r * nc + c;
        else { g_fav[i].pos = -1000 - i; lost[nl++] = i; }
    }
    /* 새 칸에서 위젯 줄과 겹친 앱은 빈칸으로 */
    for (i = 0; i < g_favN; i++)
        if (!g_fav[i].infolder && !g_fav[i].wid && g_fav[i].pos >= 0) {
            int o = fav_at(g_fav[i].pos);
            if (o >= 0 && o != i && g_fav[o].wid) { g_fav[i].pos = -1000 - i; lost[nl++] = i; }
        }
    for (i = 0; i < nl; i++) {
        if (g_fav[lost[i]].wid) {      /* 위젯은 들어갈 빈자리로 */
            g_fav[lost[i]].pos = -5000;
            g_fav[lost[i]].pos = find_run(wspan_of(&g_fav[lost[i]]), 0, lost[i]);
        } else g_fav[lost[i]].pos = first_free(0);
    }
    if (g_set.addPos >= 0) {
        int pg = g_set.addPos / (oc * orr), cell = g_set.addPos % (oc * orr), r = cell / oc, c = cell % oc;
        g_set.addPos = (r < nr && c < nc) ? pg * nc * nr + r * nc + c : -1;
    }
}


/* ---- 폴더 ---- */
static int folder_find(int fid)
{
    int i;
    for (i = 0; i < g_favN; i++) if (g_fav[i].fid == fid) return i;
    return -1;
}
static int folder_count(int fid)
{
    int i, n = 0;
    for (i = 0; i < g_favN; i++) if (g_fav[i].infolder == fid) n++;
    return n;
}
static int folder_next(int fid)
{
    int i, mx = -1;
    for (i = 0; i < g_favN; i++) if (g_fav[i].infolder == fid && g_fav[i].pos > mx) mx = g_fav[i].pos;
    return mx + 1;
}
/* 폴더 안 앱 번호들을 순서대로 */
static int folder_list(int fid, int *out, int max)
{
    int i, j, n = 0;
    for (i = 0; i < g_favN && n < max; i++) if (g_fav[i].infolder == fid) out[n++] = i;
    for (i = 1; i < n; i++)
        for (j = i; j > 0 && g_fav[out[j - 1]].pos > g_fav[out[j]].pos; j--) { int t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
    return n;
}
static void folder_put(int app, int fid)
{
    if (app < 0 || app >= g_favN || g_fav[app].fid || g_fav[app].wid) return;
    g_fav[app].pos = folder_next(fid);
    g_fav[app].infolder = fid;
}
static void folder_take_out(int app)
{
    int p = 0;
    if (app < 0 || app >= g_favN || !g_fav[app].infolder) return;
    g_fav[app].infolder = 0;
    g_fav[app].pos = -5000;
    while (fav_at(p) >= 0 || p == g_set.addPos) p++;
    g_fav[app].pos = p;
}
/* 새 폴더를 pos 칸에 만들고 g_fav 번호를 돌려줌 */
static int folder_new(int pos)
{
    int i, fid = 1;
    App *f;
    if (g_favN >= MAX_FAV) return -1;
    for (i = 0; i < g_favN; i++) if (g_fav[i].fid >= fid) fid = g_fav[i].fid + 1;
    f = &g_fav[g_favN];
    memset(f, 0, sizeof(*f));
    f->fid = fid;
    _snwprintf(f->key, MAX_PATH, L"folder:%d", fid);
    wcscpy(f->name, L"새 폴더");
    f->pos = pos;
    g_favN++;
    return g_favN - 1;
}

/* 기본 홈: M480 앱을 찾아서 + 파일 탐색기·설정 */
static const struct { const wchar_t *dir, *exe; } M480APPS[] = {
    { L"M480Web", L"M480Web.exe" },
    { L"M480Tube", L"M480Tube.exe" },
    { L"M480Music", L"M480Music.exe" },
    { L"M480Comic", L"M480Comic.exe" },
    { L"M480Emu", L"Emulator.exe" },
    { L"M480Wipi", L"M480Wipi.exe" },
    { L"AbyssLabyrinth", L"Abyss_WM61.exe" },
    { L"M480Call", L"M480Call.exe" },
    { L"D2M480", L"D2M480.exe" },
    { NULL, NULL }
};

static int find_m480(int k, wchar_t *out)
{
    static const wchar_t *roots[] = { L"", L"\\Storage Card", L"\\SD Card", L"\\Storage Card2", L"\\SDMMC", L"\\My Documents", NULL };
    static const wchar_t *mids[] = { L"\\Program Files\\", L"\\M480-APP\\", L"\\", NULL };
    int r, m, i;
    /* 1) 시작 메뉴에 있는 바로 가기 (CAB으로 설치한 앱) */
    for (i = 0; i < g_allN; i++)
        if (_wcsicmp(base_name(g_all[i].key), M480APPS[k].exe) == 0) { wcscpy(out, g_all[i].path); return 1; }
    /* 2) 폴더째 복사했거나 내 파일함으로 받은 exe */
    for (m = 0; mids[m]; m++)
        for (r = 0; roots[r]; r++) {
            _snwprintf(out, MAX_PATH, L"%s%s%s\\%s", roots[r], mids[m], M480APPS[k].dir, M480APPS[k].exe);
            if (file_exists(out)) return 1;
        }
    return 0;
}

static void fav_defaults(void)
{
    wchar_t p[MAX_PATH];
    int k, i;
    static const wchar_t *sys[] = { L"\\Windows\\fexplore.exe", L"\\Windows\\ctlpnl.exe", NULL };
    for (i = 0; i < g_favN; i++) app_free_icon(&g_fav[i]);
    g_favN = 0;
    g_addFrom = 0;
    for (k = 0; M480APPS[k].dir; k++) {
        if (find_m480(k, p)) {
            App a;
            wchar_t tgt[MAX_PATH];
            if (ends_with(p, L".lnk")) lnk_target(p, tgt); else wcscpy(tgt, p);
            app_set(&a, p, tgt, NULL);
            fav_add(&a);
        }
    }
    for (i = 0; sys[i]; i++) {
        if (file_exists(sys[i])) {
            App a;
            app_set(&a, sys[i], sys[i], NULL);
            fav_add(&a);
        }
    }
#ifdef PREVIEW_W
    if (g_favN == 0) {
        static const int pick[] = { 7, 8, 9, 2, 1, 13, 6, 14, 12, 5, -1 };
        for (i = 0; pick[i] >= 0; i++) fav_add(&g_all[pick[i] < g_allN ? pick[i] : 0]);
    }
#endif
}

/* ------------------------------------------------------------------ */
/* 설정 파일 (exe 옆 M480Home.ini, UTF-8)                               */
/* ------------------------------------------------------------------ */
static void ini_path(wchar_t *p) { wcscpy(p, g_exeDir); wcscat(p, L"M480Home.ini"); }

static void save_settings(void)
{
    wchar_t p[MAX_PATH], line[MAX_PATH * 3 + 120];
    char u8[MAX_PATH * 9 + 360];
    HANDLE f;
    DWORD wr;
    int i, n;
    ini_path(p);
    f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    for (i = -1; i < g_favN; i++) {
        if (i < 0)
            _snwprintf(line, sizeof(line) / sizeof(wchar_t),
                       L"grid44=1\r\ntoday=%d\r\ngrid=%d\r\nclock24=%d\r\nwall=%d\r\nwalldim=%d\r\nwallpath=%s\r\naddpos=%d\r\nopacity=%d\r\nfavinit=2\r\n",
                       g_set.replaceToday, g_set.grid, g_set.clock24, g_set.wallType, g_set.wallDim, g_set.wallPath, g_set.addPos, g_set.opacity);
        else
            _snwprintf(line, sizeof(line) / sizeof(wchar_t), L"fav=%d\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\r\n", g_fav[i].pos, g_fav[i].path, g_fav[i].key, g_fav[i].name,
                       g_fav[i].color, g_fav[i].glyph, g_fav[i].fid, g_fav[i].infolder, g_fav[i].wid, g_fav[i].wspan);
        n = WideCharToMultiByte(CP_UTF8, 0, line, -1, u8, sizeof(u8), NULL, NULL);
        if (n > 1) WriteFile(f, u8, n - 1, &wr, NULL);
    }
    CloseHandle(f);
}

static int load_settings(void)
{
    wchar_t p[MAX_PATH];
    HANDLE f;
    DWORD sz, rd = 0;
    char *buf;
    wchar_t *w, *line, *nl;
    int n, inited = 0;
    ini_path(p);
    f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    sz = GetFileSize(f, NULL);
    if (sz == 0xFFFFFFFF || sz > 200000) { CloseHandle(f); return 0; }
    buf = (char *)malloc(sz + 1);
    ReadFile(f, buf, sz, &rd, NULL);
    CloseHandle(f);
    buf[rd] = 0;
    n = MultiByteToWideChar(CP_UTF8, 0, buf, -1, NULL, 0);
    w = (wchar_t *)malloc((n + 1) * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, buf, -1, w, n);
    free(buf);
    for (line = w; line && *line; line = nl) {
        nl = wcschr(line, L'\n');
        if (nl) *nl++ = 0;
        if (wcslen(line) && line[wcslen(line) - 1] == L'\r') line[wcslen(line) - 1] = 0;
        if (!wcsncmp(line, L"today=", 6)) g_set.replaceToday = (int)wcstol(line + 6, NULL, 10);
        else if (!wcsncmp(line, L"grid=", 5)) g_set.grid = (int)wcstol(line + 5, NULL, 10) % 4;
        else if (!wcsncmp(line, L"grid44=", 7)) g_grid44 = 1;
        else if (!wcsncmp(line, L"clock24=", 8)) g_set.clock24 = (int)wcstol(line + 8, NULL, 10);
        else if (!wcsncmp(line, L"opacity=", 8)) g_set.opacity = (int)wcstol(line + 8, NULL, 10) % 5;
        else if (!wcsncmp(line, L"addpos=", 7)) g_set.addPos = (int)wcstol(line + 7, NULL, 10);
        else if (!wcsncmp(line, L"wall=", 5)) g_set.wallType = (int)wcstol(line + 5, NULL, 10);
        else if (!wcsncmp(line, L"walldim=", 8)) g_set.wallDim = (int)wcstol(line + 8, NULL, 10) % 3;
        else if (!wcsncmp(line, L"wallpath=", 9)) { wcsncpy(g_set.wallPath, line + 9, MAX_PATH - 1); g_set.wallPath[MAX_PATH - 1] = 0; }
        else if (!wcsncmp(line, L"favinit=", 8)) inited = 1;
        else if (!wcsncmp(line, L"fav=", 4) && g_favN < MAX_FAV) {
            /* 1.1: fav=칸<TAB>경로<TAB>키<TAB>이름   1.0: fav=경로<TAB>키<TAB>이름 */
            wchar_t *f[10], *q = line + 4;
            int nf = 0;
            App *ap;
            while (nf < 10) {
                f[nf++] = q;
                q = wcschr(q, L'\t');
                if (!q) break;
                *q++ = 0;
            }
            if (nf < 3) continue;
            ap = &g_fav[g_favN];
            memset(ap, 0, sizeof(*ap));
            if (nf >= 6) {
                ap->color = (int)wcstol(f[4], NULL, 10);
                ap->glyph = (int)wcstol(f[5], NULL, 10);
            }
            if (nf >= 8) {
                ap->fid = (int)wcstol(f[6], NULL, 10);
                ap->infolder = (int)wcstol(f[7], NULL, 10);
            }
            if (nf >= 9) ap->wid = (int)wcstol(f[8], NULL, 10);
            if (nf >= 10) ap->wspan = (int)wcstol(f[9], NULL, 10);
            if (nf >= 4) {
                ap->pos = (int)wcstol(f[0], NULL, 10);
                f[0] = f[1]; f[1] = f[2]; f[2] = f[3];
            } else ap->pos = g_favN;
            wcsncpy(ap->path, f[0], MAX_PATH - 1);
            wcsncpy(ap->key, f[1], MAX_PATH - 1);
            wcsncpy(ap->name, f[2], 63);
            if (!ap->infolder && !ap->wid && fav_at(ap->pos) >= 0) ap->pos = first_free(0);
            g_favN++;
        }
    }
    free(w);
    return inited;
}

/* ------------------------------------------------------------------ */
/* 자동 시작 (시작프로그램 폴더의 바로 가기)                             */
/* ------------------------------------------------------------------ */
static void startup_lnk(wchar_t *p)
{
    wchar_t d[MAX_PATH];
    special_dir(7 /* CSIDL_STARTUP */, d, FB_STARTUP);
    _snwprintf(p, MAX_PATH, L"%s\\M480Home.lnk", d);
}
static int autostart_on(void)
{
    wchar_t p[MAX_PATH];
    startup_lnk(p);
    return file_exists(p);
}
static void autostart_set(int on)
{
    wchar_t p[MAX_PATH];
    startup_lnk(p);
    if (on) {
        char a[MAX_PATH * 2], s[MAX_PATH * 2 + 16];
        HANDLE f;
        DWORD wr;
        int n;
        WideCharToMultiByte(CP_ACP, 0, g_exePath, -1, a, sizeof(a), NULL, NULL);
        n = (int)strlen(a) + 2;
        _snprintf(s, sizeof(s), "%d#\"%s\"", n, a);
        f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) { WriteFile(f, s, (DWORD)strlen(s), &wr, NULL); CloseHandle(f); }
    } else {
        DeleteFileW(p);
    }
}

/* ------------------------------------------------------------------ */
/* 실행 / 전환                                                          */
/* ------------------------------------------------------------------ */
static void launch(App *a)
{
    DWORD now = GetTickCount();
    BOOL ok = FALSE;
    wchar_t msg[96];
    if (now - g_lastLaunch < 1500) return;     /* 두 번 눌러 두 번 켜지는 것 방지 */
    g_lastLaunch = now;
    if (pShellEx) {
        SHELLEXECUTEINFOW se;
        memset(&se, 0, sizeof(se));
        se.cbSize = sizeof(se);
        se.hwnd = g_hwnd;
        se.lpFile = a->path;
        se.lpVerb = L"open";
        se.nShow = SW_SHOWNORMAL;
        ok = pShellEx(&se);
    }
    if (!ok && ends_with(a->path, L".exe")) {
        PROCESS_INFORMATION pi;
        if (CreateProcessW(a->path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi)) {
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            ok = TRUE;
        }
    }
    if (ok) _snwprintf(msg, 96, L"%s 여는 중…", a->name);
    else _snwprintf(msg, 96, L"%s 을(를) 열 수 없어요 (파일이 옮겨졌을 수 있음)", a->name);
    msg[95] = 0;
    toast(msg);
    redraw();
}

static int run_skip_class(const wchar_t *c)
{
    static const wchar_t *skip[] = { L"HHTaskBar", L"DesktopExplorerWindow", L"menu_worker", L"MS_SIPBUTTON",
        L"SipWndClass", L"Tray", L"static", L"Shell_TrayWnd", L"tooltips_class32", L"Explore_WClass_HiddenProxy",
        APP_CLASS, NULL };
    int i;
    for (i = 0; skip[i]; i++) if (_wcsicmp(c, skip[i]) == 0) return 1;
    return 0;
}

static BOOL CALLBACK enum_proc(HWND h, LPARAM lp)
{
    wchar_t cls[64], title[64];
    (void)lp;
    if (g_runN >= MAX_RUN || h == g_hwnd) return TRUE;
    if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
    if (!GetWindowTextW(h, title, 64) || !title[0]) return TRUE;
    cls[0] = 0;
    GetClassNameW(h, cls, 64);
    if (run_skip_class(cls)) return TRUE;
    g_run[g_runN].h = h;
    wcscpy(g_run[g_runN].title, title);
    g_runN++;
    return TRUE;
}

static void scan_running(void)
{
    g_runN = 0;
    EnumWindows(enum_proc, 0);
#ifdef PREVIEW_W
    if (g_runN == 0) {
        static const wchar_t *demo[] = { L"M480 뮤직", L"M480Web", L"메시지", NULL };
        int i;
        for (i = 0; demo[i]; i++) { g_run[i].h = NULL; wcscpy(g_run[i].title, demo[i]); }
        g_runN = i;
    }
#endif
}

static void run_switch(int i)
{
    if (i < 0 || i >= g_runN || !IsWindow(g_run[i].h)) return;
    SetForegroundWindow((HWND)((ULONG_PTR)g_run[i].h | 1));
}

static void run_close(int i)
{
    if (i < 0 || i >= g_runN) return;
    if (g_run[i].h) PostMessageW(g_run[i].h, WM_CLOSE, 0, 0);
    memmove(&g_run[i], &g_run[i + 1], sizeof(RunWin) * (g_runN - i - 1));
    g_runN--;
    redraw();
    SetTimer(g_hwnd, 5, 900, NULL);   /* 잠시 뒤 다시 확인 (안 닫힌 앱 다시 보임) */
}

/* ------------------------------------------------------------------ */
/* 배터리 / 인터넷 / 소리                                               */
/* ------------------------------------------------------------------ */
static void read_status(void)
{
    HKEY k;
    g_batt = -1; g_charging = 0;
    if (pPowerEx) {
        MyPowerEx ps;
        memset(&ps, 0, sizeof(ps));
        if (pPowerEx(&ps, FALSE)) {
            if (ps.BatteryLifePercent <= 100) g_batt = ps.BatteryLifePercent;
            g_charging = ps.ACLineStatus == 1;
            g_battLife = ps.BatteryLifeTime;
        }
    }
#ifdef PREVIEW_W
    g_batt = 76;
    g_battLife = 3 * 3600 + 20 * 60;
#endif
    g_net = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"System\\State\\Connections\\Network", 0, 0, &k) == ERROR_SUCCESS) {
        DWORD v = 0, t, sz = sizeof(v);
        if (RegQueryValueExW(k, L"Count", NULL, &t, (BYTE *)&v, &sz) == ERROR_SUCCESS) g_net = v > 0;
        RegCloseKey(k);
    }
#ifdef PREVIEW_W
    g_net = 1;
#endif
}

static void read_volume(void)
{
    DWORD v = 0;
    if (waveOutGetVolume((HWAVEOUT)0, &v) == MMSYSERR_NOERROR) g_vol = ((v & 0xFFFF) * 10 + 0x7FFF) / 0xFFFF;
    else g_vol = 5;
}

static void set_volume(int lv)
{
    DWORD v, one;
    HKEY k;
    if (lv < 0) lv = 0;
    if (lv > 10) lv = 10;
    g_vol = lv;
    one = (DWORD)lv * 0xFFFF / 10;
    v = one | (one << 16);
    waveOutSetVolume((HWAVEOUT)0, v);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"ControlPanel\\Volume", 0, 0, &k) == ERROR_SUCCESS) {
        RegSetValueExW(k, L"Volume", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
        RegCloseKey(k);
    }
    /* 확인음 */
    MessageBeep(MB_OK);
    redraw();
}

/* ------------------------------------------------------------------ */
/* Wi-Fi / 블루투스                                                     */
/*  - 무선 전원: ossvcs.dll (서수 276 GetWirelessDevices, 273 ChangeRadioState, 280 FreeDeviceList) */
/*  - 블루투스: bthutil.dll BthGetMode / BthSetMode (없으면 위 무선 목록으로)  */
/* ------------------------------------------------------------------ */
typedef struct MyRDD {
    LPWSTR pszDeviceName, pszDisplayName;
    DWORD dwState, dwDesired;
    int DeviceType;                 /* 1 Wi-Fi(전원 관리), 2 전화, 3 블루투스 */
    struct MyRDD *pNext;
} MyRDD;
typedef HRESULT (*PFN_GetWD)(MyRDD **, DWORD);
typedef HRESULT (*PFN_ChgRS)(MyRDD *, DWORD, int);
typedef HRESULT (*PFN_FreeDL)(MyRDD *);
typedef int (*PFN_BthGet)(DWORD *);
typedef int (*PFN_BthSet)(DWORD);
static PFN_GetWD pGetWD;
static PFN_ChgRS pChgRS;
static PFN_FreeDL pFreeDL;
static PFN_BthGet pBthGet;
static PFN_BthSet pBthSet;
static int g_wifi = -1, g_bt = -1;  /* -1 없음, 0 꺼짐, 1 켜짐 */

static void radio_init(void)
{
    HMODULE h = LoadLibraryW(L"ossvcs.dll");
    if (h) {
        pGetWD = (PFN_GetWD)GetProcAddressW(h, (LPCWSTR)276);
        pChgRS = (PFN_ChgRS)GetProcAddressW(h, (LPCWSTR)273);
        pFreeDL = (PFN_FreeDL)GetProcAddressW(h, (LPCWSTR)280);
    }
    h = LoadLibraryW(L"bthutil.dll");
    if (h) {
        pBthGet = (PFN_BthGet)GetProcAddressW(h, L"BthGetMode");
        pBthSet = (PFN_BthSet)GetProcAddressW(h, L"BthSetMode");
    }
}

static void radio_read(void)
{
    MyRDD *list = NULL, *d;
    g_wifi = -1; g_bt = -1;
    if (pGetWD && pGetWD(&list, 0) == S_OK) {
        for (d = list; d; d = d->pNext) {
            if (d->DeviceType == 1 && g_wifi != 1) g_wifi = d->dwState ? 1 : 0;
            if (d->DeviceType == 3 && g_bt != 1) g_bt = d->dwState ? 1 : 0;
        }
        if (list && pFreeDL) pFreeDL(list);
    }
    if (pBthGet) {
        DWORD m = 0;
        if (pBthGet(&m) == 0) g_bt = m ? 1 : 0;
    }
#ifdef PREVIEW_W
    g_wifi = 1; g_bt = 0;
#endif
}

static int radio_set_rdd(int type, int on)
{
    MyRDD *list = NULL, *d;
    int ok = 0;
    if (!pGetWD || !pChgRS || pGetWD(&list, 0) != S_OK) return 0;
    for (d = list; d; d = d->pNext)
        if (d->DeviceType == type) {
            HRESULT r = pChgRS(d, on ? 1 : 0, 2 /* 상태 저장 */);
            if (r == S_OK || r == S_FALSE) ok = 1;
        }
    if (list && pFreeDL) pFreeDL(list);
    return ok;
}

static void wifi_set(int on)
{
    toast(on ? L"Wi-Fi 켜는 중…" : L"Wi-Fi 끄는 중…");
    InvalidateRect(g_hwnd, NULL, FALSE);
    UpdateWindow(g_hwnd);
    if (!radio_set_rdd(1, on)) toast(L"Wi-Fi를 바꾸지 못했어요. 'Wi-Fi 설정 열기'로 해 주세요");
    else toast(on ? L"Wi-Fi를 켰어요 (연결까지 몇 초 걸려요)" : L"Wi-Fi를 껐어요");
    radio_read();
    SetTimer(g_hwnd, 7, 3000, NULL);    /* 잠시 뒤 연결 상태 다시 읽기 */
    redraw();
}

static void bt_set(int on)
{
    int ok = 0;
    toast(on ? L"블루투스 켜는 중…" : L"블루투스 끄는 중…");
    InvalidateRect(g_hwnd, NULL, FALSE);
    UpdateWindow(g_hwnd);
    if (pBthSet && pBthSet(on ? 1 /* 연결 가능 */ : 0) == 0) ok = 1;
    if (!ok) ok = radio_set_rdd(3, on);
    if (!ok) toast(L"블루투스를 바꾸지 못했어요. '블루투스 설정 열기'로 해 주세요");
    else toast(on ? L"블루투스를 켰어요" : L"블루투스를 껐어요");
    radio_read();
    redraw();
}

/* 설정 화면 열기 */
static int run_cmd(const wchar_t *exe, const wchar_t *args)
{
    PROCESS_INFORMATION pi;
    if (!file_exists(exe)) return 0;
    if (CreateProcessW(exe, (LPWSTR)args, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        return 1;
    }
    return 0;
}

static void open_wifi_settings(void)
{
    /* 무선 네트워크 목록이 있는 '네트워크 카드' 설정 */
    if (run_cmd(L"\\Windows\\ctlpnl.exe", L"cplmain.cpl,17")) toast(L"Wi-Fi 설정을 여는 중…");
    else toast(L"Wi-Fi 설정을 열 수 없어요");
}

static void open_bt_settings(void)
{
    static const wchar_t *oem[] = { L"\\Windows\\BtExplorer.exe", L"\\Windows\\bthsettings.exe", NULL };
    int i;
    for (i = 0; oem[i]; i++) if (run_cmd(oem[i], NULL)) { toast(L"블루투스 설정을 여는 중…"); return; }
    if (run_cmd(L"\\Windows\\ctlpnl.exe", L"cplmain.cpl,23")) toast(L"블루투스 설정을 여는 중…");
    else toast(L"블루투스 설정을 열 수 없어요");
}

static void menu_open(const wchar_t *title, int target);
static void menu_item(int act, const wchar_t *label);

static void quick_menu(int which)
{
    static wchar_t title[40];
    if (which == 0) {
        _snwprintf(title, 40, L"Wi-Fi · %s", g_wifi < 0 ? L"찾을 수 없음" : !g_wifi ? L"꺼짐" : g_net ? L"연결됨" : L"켜짐 (연결 안 됨)");
        menu_open(title, 0);
        g_menu.hint = L"꾹 누르면 설정이 바로 열려요";
        if (g_wifi >= 0) menu_item(M_WIFI_TOGGLE, g_wifi ? L"Wi-Fi 끄기" : L"Wi-Fi 켜기");
        menu_item(M_WIFI_SET, L"Wi-Fi 설정 열기");
    } else {
        _snwprintf(title, 40, L"블루투스 · %s", g_bt < 0 ? L"찾을 수 없음" : g_bt ? L"켜짐" : L"꺼짐");
        menu_open(title, 0);
        g_menu.hint = L"꾹 누르면 설정이 바로 열려요";
        if (g_bt >= 0 || pBthSet) menu_item(M_BT_TOGGLE, g_bt == 1 ? L"블루투스 끄기" : L"블루투스 켜기");
        menu_item(M_BT_SET, L"블루투스 설정 열기");
    }
    menu_item(M_CANCEL, L"닫기");
    wcsncpy(g_menu.title, title, 63);
    g_focus = -1;
    redraw();
}

static void screen_off(void)
{
    /* 1.4: 전원 키를 흉내 내면 기기에 따라 '길게 누름(전원 끄기)'으로 잘못 받을 수 있어
     *      정식 잠자기 요청을 먼저 씀 */
    if (pSetPS && pSetPS(NULL, 0x00200000 /* POWER_STATE_SUSPEND */, 0x00001000 /* POWER_FORCE */) == ERROR_SUCCESS)
        return;
    keybd_event(VK_OFF, 0, KEYEVENTF_SILENT, 0);
    keybd_event(VK_OFF, 0, KEYEVENTF_SILENT | KEYEVENTF_KEYUP, 0);
}

static DWORD WINAPI power_thread(LPVOID arg)
{
    HANDLE q = (HANDLE)arg;
    BYTE buf[256];
    for (;;) {
        DWORD rd = 0, fl = 0;
        if (WaitForSingleObject(q, INFINITE) != WAIT_OBJECT_0) break;
        if (pReadMQ(q, buf, sizeof(buf), &rd, 0, &fl) && rd >= 8)
            PostMessageW(g_hwnd, WM_POWEREV, ((DWORD *)buf)[0], ((DWORD *)buf)[1]);
    }
    return 0;
}

static void power_init(void)
{
    DWORD o[5];
    HANDLE q, t;
    if (!pCreateMQ || !pReadMQ || !pReqPN) return;
    o[0] = sizeof(o); o[1] = 0; o[2] = 0; o[3] = 256; o[4] = TRUE;
    q = pCreateMQ(NULL, o);
    if (!q || !pReqPN(q, 0xFFFFFFFF)) return;
    t = CreateThread(NULL, 0, power_thread, q, 0, NULL);
    if (t) CloseHandle(t);
}

/* 화면 꺼짐 → 시계 타이머까지 멈춤 / 켜짐 → 3초 쉰 뒤 다시 시작 */
static void on_power(DWORD msg, DWORD fl)
{
    if (msg == 0x1 /* PBT_TRANSITION */) {
        if (fl & (0x00200000 | 0x00400000 | 0x00020000)) {   /* 잠듦 / 화면 꺼짐 / 끄기 */
            g_quiet = 1;
            KillTimer(g_hwnd, 1);
            KillTimer(g_hwnd, 5);
            KillTimer(g_hwnd, 7);
            return;
        }
        if (!(fl & (0x00010000 | 0x02000000))) return;      /* 켜짐 / 화면 켜짐 */
    } else if (msg != 0x2 /* PBT_RESUME */) {
        return;
    }
    g_quiet = 1;
    KillTimer(g_hwnd, 1);
    g_wakePending = 1;
    SetTimer(g_hwnd, 9, WAKE_QUIET_MS, NULL);
}

/* 켜짐 알림을 놓쳐도 누르거나 앞으로 나오면 다시 시작 */
static void quiet_nudge(void)
{
    if (g_quiet && !g_wakePending) {
        g_wakePending = 1;
        SetTimer(g_hwnd, 9, WAKE_QUIET_MS, NULL);
    }
}

/* ------------------------------------------------------------------ */
/* 그리기 도우미                                                         */
/* ------------------------------------------------------------------ */
#define DIBROW(bits, w, h, y) ((bits) + (size_t)((h) - 1 - (y)) * (w))
static HDC g_dc;
static HBITMAP g_wall;
static int g_shadow;

static void hit_add(int x, int y, int w, int h, int id, int arg)
{
    if (g_hitN >= MAX_HIT) return;
    g_hit[g_hitN].r.left = x; g_hit[g_hitN].r.top = y;
    g_hit[g_hitN].r.right = x + w; g_hit[g_hitN].r.bottom = y + h;
    g_hit[g_hitN].id = id; g_hit[g_hitN].arg = arg;
    g_hitN++;
}
static int pressed(int id, int arg)
{
    return t_down && !t_moved && t_hit >= 0 && g_hit[t_hit].id == id && g_hit[t_hit].arg == arg;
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
static void frame(int x, int y, int w, int h, int rad, int th, COLORREF c)
{
    HPEN p = CreatePen(PS_SOLID, th, c), op;
    HBRUSH ob = (HBRUSH)SelectObject(g_dc, GetStockObject(NULL_BRUSH));
    op = (HPEN)SelectObject(g_dc, p);
    RoundRect(g_dc, x, y, x + w, y + h, rad * 2, rad * 2);
    SelectObject(g_dc, op);
    SelectObject(g_dc, ob);
    DeleteObject(p);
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
static void poly(const POINT *p, int n, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c), ob;
    HPEN op = (HPEN)SelectObject(g_dc, GetStockObject(NULL_PEN));
    ob = (HBRUSH)SelectObject(g_dc, b);
    Polygon(g_dc, p, n);
    SelectObject(g_dc, ob);
    SelectObject(g_dc, op);
    DeleteObject(b);
}

/* 글자: 넘치면 … 로 줄임. align 0 왼쪽 1 가운데 2 오른쪽 */
static int text(HFONT f, COLORREF c, int x, int y, int w, int h, const wchar_t *s, int align)
{
    wchar_t buf[160];
    SIZE sz;
    int n = (int)wcslen(s);
    RECT r;
    UINT fl = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX;
    SelectObject(g_dc, f);
    SetTextColor(g_dc, c);
    if (n > 150) n = 150;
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
    if (g_shadow) {
        RECT r2 = r;
        OffsetRect(&r2, 1, 1);
        SetTextColor(g_dc, RGB(0, 0, 0));
        DrawTextW(g_dc, buf, -1, &r2, fl);
        SetTextColor(g_dc, c);
    }
    DrawTextW(g_dc, buf, -1, &r, fl);
    return sz.cx;
}

/* 앱 그림: 아이콘이 있으면 색 사각형 위에, 없으면 첫 글자 */
/* 간단한 그림 글자들 */
static void glyph_grid(int cx, int cy, COLORREF c)
{
    int s = S(5), g = S(2);
    fill(cx - s - g / 2 - 0, cy - s - g / 2, s, s, c); fill(cx + g / 2, cy - s - g / 2, s, s, c);
    fill(cx - s - g / 2, cy + g / 2, s, s, c);      fill(cx + g / 2, cy + g / 2, s, s, c);
}
static void glyph_windows(int cx, int cy, COLORREF c, COLORREF bg)
{
    fill(cx - S(7), cy - S(6), S(10), S(8), c);
    fill(cx - S(3), cy - S(2), S(10), S(8), bg);
    fill(cx - S(2), cy - S(1), S(8), S(6), c);
}
static void glyph_sliders(int cx, int cy, COLORREF c)
{
    int i;
    for (i = -1; i <= 1; i++) {
        fill(cx - S(7), cy + i * S(5) - S(1) / 2, S(14), S(1) > 0 ? S(1) + 1 : 2, c);
        circle(cx + (i == 0 ? S(3) : -S(3)), cy + i * S(5), S(2), c);
    }
}
static void glyph_back(int cx, int cy, COLORREF c)
{
    POINT p[3];
    p[0].x = cx + S(3); p[0].y = cy - S(6);
    p[1].x = cx - S(4); p[1].y = cy;
    p[2].x = cx + S(3); p[2].y = cy + S(6);
    poly(p, 3, c);
}
static void glyph_x(int cx, int cy, COLORREF c)
{
    HPEN p = CreatePen(PS_SOLID, S(2), c), op = (HPEN)SelectObject(g_dc, p);
    MoveToEx(g_dc, cx - S(4), cy - S(4), NULL); LineTo(g_dc, cx + S(5), cy + S(5));
    MoveToEx(g_dc, cx + S(4), cy - S(4), NULL); LineTo(g_dc, cx - S(5), cy + S(5));
    SelectObject(g_dc, op);
    DeleteObject(p);
}
static void glyph_plus(int cx, int cy, int s, COLORREF c)
{
    fill(cx - s, cy - S(1), s * 2 + 1, S(2) + 1, c);
    fill(cx - S(1), cy - s, S(2) + 1, s * 2 + 1, c);
}
static void glyph_check(int cx, int cy, COLORREF c)
{
    HPEN p = CreatePen(PS_SOLID, S(2) + 1, c), op = (HPEN)SelectObject(g_dc, p);
    MoveToEx(g_dc, cx - S(6), cy, NULL); LineTo(g_dc, cx - S(2), cy + S(4)); LineTo(g_dc, cx + S(6), cy - S(5));
    SelectObject(g_dc, op);
    DeleteObject(p);
}
static void glyph_chev(int cx, int cy, COLORREF c)
{
    HPEN p = CreatePen(PS_SOLID, S(2), c), op = (HPEN)SelectObject(g_dc, p);
    MoveToEx(g_dc, cx - S(3), cy - S(5), NULL); LineTo(g_dc, cx + S(2), cy); LineTo(g_dc, cx - S(3), cy + S(5));
    SelectObject(g_dc, op);
    DeleteObject(p);
}
static void glyph_speaker(int cx, int cy, COLORREF c)
{
    POINT p[4];
    fill(cx - S(6), cy - S(3), S(4), S(6), c);
    p[0].x = cx - S(3); p[0].y = cy - S(3);
    p[1].x = cx + S(3); p[1].y = cy - S(7);
    p[2].x = cx + S(3); p[2].y = cy + S(7);
    p[3].x = cx - S(3); p[3].y = cy + S(3);
    poly(p, 4, c);
}

/* ------------------------------------------------------------------ */
/* 화면 그리기                                                           */
/* ------------------------------------------------------------------ */
/* 블럭 색 */
static const struct { const wchar_t *name; COLORREF c; } BLOCK[] = {
    { L"빨강", RGB(220, 60, 70) }, { L"주황", RGB(240, 128, 50) }, { L"노랑", RGB(232, 190, 40) },
    { L"연두", RGB(130, 190, 60) }, { L"초록", RGB(50, 160, 100) }, { L"청록", RGB(30, 160, 170) },
    { L"하늘", RGB(70, 160, 230) }, { L"파랑", RGB(50, 100, 220) }, { L"남색", RGB(50, 50, 140) },
    { L"보라", RGB(140, 80, 210) }, { L"분홍", RGB(225, 95, 160) }, { L"갈색", RGB(140, 90, 60) },
    { L"회색", RGB(110, 114, 124) }, { L"검정", RGB(20, 20, 24) }, { L"흰색", RGB(240, 240, 244) },
};
#define N_BLOCK ((int)(sizeof(BLOCK) / sizeof(BLOCK[0])))
static const int OPA[5] = { 255, 205, 155, 110, 70 };
static const wchar_t *OPA_NAME[5] = { L"불투명", L"조금 투명", L"반투명", L"많이 투명", L"거의 투명" };

/* 내장 아이콘 그림 */
enum { G_NONE, G_GLOBE, G_VIDEO, G_MUSIC, G_BOOK, G_PAD, G_FPHONE, G_CALL, G_SWORD, G_FOLDER, G_GEAR,
       G_CALC, G_CAL, G_MAIL, G_PHOTO, G_BATT, G_STAR, G_HOUSE, G_MEMO, G_N };
static const wchar_t *GLYPH_NAME[G_N] = { L"", L"지구", L"동영상", L"음악", L"책", L"게임", L"피처폰", L"전화",
    L"칼", L"폴더", L"톱니", L"계산기", L"달력", L"편지", L"사진", L"배터리", L"별", L"집", L"메모" };
static const struct { const wchar_t *exe; int g; } KNOWN_GLYPH[] = {
    { L"m480web.exe", G_GLOBE }, { L"m480tube.exe", G_VIDEO }, { L"m480music.exe", G_MUSIC },
    { L"m480comic.exe", G_BOOK }, { L"emulator.exe", G_PAD }, { L"m480wipi.exe", G_FPHONE },
    { L"m480call.exe", G_CALL }, { L"abyss_wm61.exe", G_SWORD }, { L"d2m480.exe", G_SWORD },
    { L"fexplore.exe", G_FOLDER }, { L"ctlpnl.exe", G_GEAR }, { L"calc.exe", G_CALC },
    { L"calendar.exe", G_CAL }, { L"tmail.exe", G_MAIL }, { L"pimg.exe", G_PHOTO },
    { L"m480batt.exe", G_BATT }, { L"notes.exe", G_MEMO }, { L"wmplayer.exe", G_MUSIC },
    { L"iexplore.exe", G_GLOBE }, { NULL, 0 }
};
/* 자기 아이콘이 없는 앱 (기본 흰 문서 그림이 나옴) */
static const wchar_t *NOICON[] = { L"emulator.exe", L"abyss_wm61.exe", L"d2m480.exe", L"ctlpnl.exe", NULL };
static const short GEAR_PTS[][2] = { {90,46}, {96,15}, {144,15}, {150,46}, {151,46}, {177,28}, {212,63}, {194,89}, {194,90}, {225,96}, {225,144}, {194,150}, {194,151}, {212,177}, {177,212}, {151,194}, {150,194}, {144,225}, {96,225}, {90,194}, {89,194}, {63,212}, {28,177}, {46,151}, {46,150}, {15,144}, {15,96}, {46,90}, {46,89}, {28,63}, {63,28}, {89,46} };
static const short STAR_PTS[][2] = { {120,23}, {147,98}, {227,100}, {164,149}, {186,226}, {120,181}, {54,226}, {76,149}, {13,100}, {93,98} };

static DWORD *g_bits;      /* 그리는 중인 화면 DIB (반투명용) */
static int g_bufW, g_bufH; /* 그 DIB 크기 (목록을 좁게 그릴 때도 그대로) */

/* 둥근 사각형을 반투명하게 칠함 (DIB에 직접) */
static void ablend(int x, int y, int w, int h, int rad, COLORREF c, int a)
{
    int yy, xx, x0, x1, y0, y1;
    unsigned cr = GetRValue(c), cg = GetGValue(c), cb = GetBValue(c), ia;
    if (a >= 255 || !g_bits) { rrect(x, y, w, h, rad, c); return; }
    if (a <= 0) return;
    ia = 256 - a;
    y0 = y < 0 ? 0 : y; y1 = y + h > g_bufH ? g_bufH : y + h;
    x0 = x < 0 ? 0 : x; x1 = x + w > g_bufW ? g_bufW : x + w;
    for (yy = y0; yy < y1; yy++) {
        DWORD *row = DIBROW(g_bits, g_bufW, g_bufH, yy);
        int dy = yy < y + rad ? y + rad - yy : (yy >= y + h - rad ? yy - (y + h - rad - 1) : 0);
        for (xx = x0; xx < x1; xx++) {
            int dx = xx < x + rad ? x + rad - xx : (xx >= x + w - rad ? xx - (x + w - rad - 1) : 0);
            DWORD v;
            if (dx && dy && dx * dx + dy * dy > rad * rad) continue;
            v = row[xx];
            row[xx] = (((((v >> 16) & 255) * ia + cr * a) >> 8) << 16) |
                      (((((v >> 8) & 255) * ia + cg * a) >> 8) << 8) |
                      ((((v & 255) * ia + cb * a) >> 8));
        }
    }
}

static int known_glyph(const wchar_t *key)
{
    const wchar_t *b = base_name(key);
    int i;
    for (i = 0; KNOWN_GLYPH[i].exe; i++) if (_wcsicmp(b, KNOWN_GLYPH[i].exe) == 0) return KNOWN_GLYPH[i].g;
    return 0;
}
static int no_icon(const wchar_t *key)
{
    const wchar_t *b = base_name(key);
    int i;
    for (i = 0; NOICON[i]; i++) if (_wcsicmp(b, NOICON[i]) == 0) return 1;
    return 0;
}
/* 그릴 내장 그림 번호 (0이면 원래 아이콘 또는 첫 글자) */
static int app_glyph(App *a)
{
    int g;
    if (a->glyph > 0 && a->glyph < G_N) return a->glyph;
    if (a->glyph < 0) return 0;
    g = known_glyph(a->key);
    if (!g) return 0;
    if (no_icon(a->key) || !app_icon(a)) return g;
    return 0;
}
static COLORREF block_color(App *a)
{
    if (a->color > 0 && a->color <= N_BLOCK) return BLOCK[a->color - 1].c;
    return PAL[hash_str(a->name) % (sizeof(PAL) / sizeof(PAL[0]))];
}
static int is_light(COLORREF c) { return GetRValue(c) * 3 + GetGValue(c) * 6 + GetBValue(c) > 1700; }

/* 그림 도우미 (240 칸 좌표) */
static int gx0, gy0, gsz;
#define GX(v) (gx0 + gsz * (v) / 240)
#define GY(v) (gy0 + gsz * (v) / 240)
static void g_fill(int x0, int y0, int x1, int y1, COLORREF c) { fill(GX(x0), GY(y0), GX(x1) - GX(x0), GY(y1) - GY(y0), c); }
static void g_frame(int x0, int y0, int x1, int y1, int r, int th, COLORREF c) { frame(GX(x0), GY(y0), GX(x1) - GX(x0), GY(y1) - GY(y0), gsz * r / 240, th, c); }
static void g_poly(const short (*pt)[2], int n, COLORREF c)
{
    POINT p[40];
    int i;
    for (i = 0; i < n && i < 40; i++) { p[i].x = GX(pt[i][0]); p[i].y = GY(pt[i][1]); }
    poly(p, n, c);
}
static void g_line(const short (*pt)[2], int n, int th, COLORREF c)
{
    POINT p[40];
    int i;
    HPEN pen = CreatePen(PS_SOLID, th, c), op = (HPEN)SelectObject(g_dc, pen);
    for (i = 0; i < n && i < 40; i++) { p[i].x = GX(pt[i][0]); p[i].y = GY(pt[i][1]); }
    Polyline(g_dc, p, n);
    SelectObject(g_dc, op);
    DeleteObject(pen);
}
static void g_ring(int cx, int cy, int rx, int ry, int th, COLORREF c)
{
    HPEN pen = CreatePen(PS_SOLID, th, c), op = (HPEN)SelectObject(g_dc, pen);
    HBRUSH ob = (HBRUSH)SelectObject(g_dc, GetStockObject(NULL_BRUSH));
    Ellipse(g_dc, GX(cx - rx), GY(cy - ry), GX(cx + rx), GY(cy + ry));
    SelectObject(g_dc, ob);
    SelectObject(g_dc, op);
    DeleteObject(pen);
}
static void g_dot(int cx, int cy, int r, COLORREF c) { circle(GX(cx), GY(cy), gsz * r / 240 > 0 ? gsz * r / 240 : 1, c); }

static void draw_glyph(int g, int x, int y, int sz, COLORREF c)
{
    int th;
    gsz = sz * 68 / 100;
    gx0 = x + (sz - gsz) / 2;
    gy0 = y + (sz - gsz) / 2;
    th = gsz / 14;
    if (th < 1) th = 1;
    switch (g) {
    case G_GLOBE: {
        static const short l1[][2] = { {30,120},{210,120} }, l2[][2] = { {48,72},{192,72} }, l3[][2] = { {48,168},{192,168} };
        g_ring(120, 120, 90, 90, th, c); g_ring(120, 120, 40, 90, th, c);
        g_line(l1, 2, th, c); g_line(l2, 2, th, c); g_line(l3, 2, th, c);
        break;
    }
    case G_VIDEO: {
        static const short t[][2] = { {98,82},{165,120},{98,158} };
        g_frame(18, 45, 222, 195, 30, th + 1, c); g_poly(t, 3, c);
        break;
    }
    case G_MUSIC: {
        static const short f[][2] = { {102,35},{190,62},{190,105},{120,82} };
        g_dot(78, 178, 34, c); g_fill(102, 35, 120, 180, c); g_poly(f, 4, c);
        break;
    }
    case G_BOOK: {
        static const short a[][2] = { {22,52},{112,68},{112,202},{22,186} }, b[][2] = { {128,68},{218,52},{218,186},{128,202} };
        g_poly(a, 4, c); g_poly(b, 4, c);
        break;
    }
    case G_PAD:
        g_frame(12, 62, 228, 190, 60, th + 1, c);
        g_fill(50, 116, 110, 136, c); g_fill(70, 96, 90, 156, c);
        g_dot(160, 110, 16, c); g_dot(188, 142, 16, c);
        break;
    case G_FPHONE: {
        int i, j;
        g_frame(62, 10, 178, 230, 24, th + 1, c);
        g_frame(84, 32, 156, 100, 6, th, c);
        for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) g_dot(96 + i * 24, 130 + j * 30, 9, c);
        break;
    }
    case G_CALL: {
        static const short h[][2] = { {48,22},{96,22},{112,74},{86,100},{140,154},{166,128},{218,144},{218,194},
                                      {188,220},{150,220},{22,92},{22,52} };
        g_poly(h, 12, c);
        break;
    }
    case G_SWORD: {
        static const short b[][2] = { {178,18},{222,18},{222,62},{96,170},{70,144} };
        static const short gd[][2] = { {42,140},{64,118},{122,176},{100,198} };
        static const short hd[][2] = { {66,174},{34,206} };
        g_poly(b, 5, c); g_poly(gd, 4, c); g_line(hd, 2, th + 2, c); g_dot(28, 212, 16, c);
        break;
    }
    case G_FOLDER: {
        static const short f[][2] = { {18,52},{92,52},{114,78},{222,78},{222,196},{18,196} };
        g_poly(f, 6, c);
        break;
    }
    case G_GEAR: {
        static const short z[][2] = { {0,0} };
        (void)z;
        g_line(GEAR_PTS, 32, th + 1, c);
        {
            short e[2][2];
            e[0][0] = GEAR_PTS[31][0]; e[0][1] = GEAR_PTS[31][1];
            e[1][0] = GEAR_PTS[0][0]; e[1][1] = GEAR_PTS[0][1];
            g_line((const short (*)[2])e, 2, th + 1, c);
        }
        g_ring(120, 120, 34, 34, th + 1, c);
        break;
    }
    case G_CALC: {
        int i, j;
        g_frame(52, 12, 188, 228, 20, th + 1, c);
        g_fill(74, 34, 166, 82, c);
        for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) g_fill(74 + i * 33, 102 + j * 38, 100 + i * 33, 128 + j * 38, c);
        break;
    }
    case G_CAL: {
        int i, j;
        g_frame(22, 38, 218, 212, 18, th + 1, c);
        g_fill(22, 38, 218, 84, c);
        g_fill(62, 16, 80, 58, c); g_fill(160, 16, 178, 58, c);
        for (i = 0; i < 4; i++) for (j = 0; j < 2; j++) g_fill(48 + i * 40, 108 + j * 46, 72 + i * 40, 130 + j * 46, c);
        break;
    }
    case G_MAIL: {
        static const short v[][2] = { {20,56},{120,134},{220,56} };
        g_frame(18, 48, 222, 192, 14, th + 1, c); g_line(v, 3, th + 1, c);
        break;
    }
    case G_PHOTO: {
        static const short m[][2] = { {38,182},{98,100},{148,166},{170,140},{204,182} };
        g_frame(18, 38, 222, 202, 14, th + 1, c); g_poly(m, 5, c); g_dot(166, 84, 20, c);
        break;
    }
    case G_BATT:
        g_frame(16, 66, 198, 174, 16, th + 1, c); g_fill(198, 98, 224, 142, c); g_fill(40, 90, 140, 150, c);
        break;
    case G_STAR:
        g_poly(STAR_PTS, 10, c);
        break;
    case G_HOUSE: {
        static const short h[][2] = { {16,122},{120,28},{224,122},{188,122},{188,212},{52,212},{52,122} };
        g_poly(h, 7, c);
        break;
    }
    case G_MEMO:
        g_frame(44, 16, 196, 224, 14, th + 1, c);
        g_fill(74, 64, 166, 78, c); g_fill(74, 106, 166, 120, c); g_fill(74, 148, 140, 162, c);
        break;
    }
}

/* 앱 그림: 블럭(반투명) + 내장 그림 / 원래 아이콘 / 첫 글자 */
static void draw_mini(App *a, int x, int y, int s)
{
    COLORREF c = block_color(a), fg = is_light(c) ? RGB(28, 28, 32) : C_TEXT;
    int g = app_glyph(a);
    HICON ic = g ? NULL : app_small_icon(a);
    rrect(x, y, s, s, s / 4, c);
    if (g) draw_glyph(g, x, y, s, fg);
    else if (ic && s >= 14) DrawIconEx(g_dc, x + (s - 16) / 2, y + (s - 16) / 2, ic, 16, 16, 0, NULL, DI_NORMAL);
    else {
        wchar_t l[2];
        int sh = g_shadow;
        l[0] = a->name[0]; l[1] = 0;
        g_shadow = 0;
        text(fSmall, fg, x, y, s, s, l, 1);
        g_shadow = sh;
    }
}

/* 폴더 칸: 블럭 + 안에 든 앱 4개 작게 */
static void draw_folder_tile(App *f, int x, int y, int sz, int alpha)
{
    int list[4], n = folder_list(f->fid, list, 4), pad = sz >= S(50) ? S(4) : S(3), ms = (sz - pad * 3) / 2, i;
    COLORREF c = f->color > 0 && f->color <= N_BLOCK ? BLOCK[f->color - 1].c : RGB(72, 74, 86);
    ablend(x, y, sz, sz, sz / 4, c, alpha);
    frame(x, y, sz, sz, sz / 4, 1, RGB(170, 170, 180));
    for (i = 0; i < n; i++)
        draw_mini(&g_fav[list[i]], x + pad + (i % 2) * (ms + pad), y + pad + (i / 2) * (ms + pad), ms);
    if (n == 0) {
        static const short fp[][2] = { {18,52},{92,52},{114,78},{222,78},{222,196},{18,196} };
        int sh = 0;
        (void)sh;
        gsz = sz * 50 / 100; gx0 = x + (sz - gsz) / 2; gy0 = y + (sz - gsz) / 2;
        g_poly(fp, 6, RGB(200, 200, 208));
    }
}

static void draw_app_badge_a(App *a, int x, int y, int sz, int alpha)
{
    COLORREF c = block_color(a), fg = is_light(c) ? RGB(28, 28, 32) : C_TEXT;
    int g;
    HICON ic;
    if (a->fid) { draw_folder_tile(a, x, y, sz, alpha); return; }
    if (a->wid) {
        static const int wg[7] = { 0, G_MUSIC, G_BATT, G_CAL, G_GEAR, G_FOLDER, G_GLOBE };
        COLORREF wc = a->color > 0 && a->color <= N_BLOCK ? BLOCK[a->color - 1].c : RGB(40, 40, 48);
        ablend(x, y, sz, sz, sz / 4, wc, alpha);
        draw_glyph(wg[a->wid % 7], x, y, sz, is_light(wc) ? RGB(28, 28, 32) : C_TEXT);
        return;
    }
    g = app_glyph(a);
    ic = g ? NULL : app_icon(a);
    ablend(x, y, sz, sz, sz / 4, c, alpha);
    if (g) draw_glyph(g, x, y, sz, fg);
    else if (ic) {
        int is = sz >= S(40) ? S(32) : sz - S(6);
        if (is > S(32)) is = S(32);
        DrawIconEx(g_dc, x + (sz - is) / 2, y + (sz - is) / 2, ic, is, is, 0, NULL, DI_NORMAL);
    } else {
        wchar_t l[2];
        int sh = g_shadow;
        l[0] = a->name[0]; l[1] = 0;
        g_shadow = 0;
        text(sz >= S(44) ? fLetterB : fLetter, fg, x, y, sz, sz, l, 1);
        g_shadow = sh;
    }
}
static void draw_app_badge(App *a, int x, int y, int sz) { draw_app_badge_a(a, x, y, sz, 255); }

#define NAV_H  0          /* 아래 단추 줄 없음 (소프트키로 대신) */
#define HEAD_H S(30)

static void grid_dims(int *cols, int *rows)
{
    static const int gc[4] = { 3, 4, 3, 4 }, gr[4] = { 3, 3, 2, 4 };   /* 3: 4×4 (아래 단추 줄이 없어져서 기본) */
    *cols = gc[g_set.grid % 4];
    *rows = gr[g_set.grid % 4];
}
static int home_pages(void)
{
    int per = per_page(), mx = add_pos(), i, n;
    for (i = 0; i < g_favN; i++) if (!g_fav[i].infolder && g_fav[i].pos > mx) mx = g_fav[i].pos;
    n = mx / per + 1;
    if (g_dragging && g_page >= n - 1) n = g_page + 2;   /* 끌고 있을 때는 빈 페이지 하나 더 */
    return n;
}

static void glyph_wifi(int cx, int cy, COLORREF c)
{
    int i;
    for (i = 0; i < 4; i++) fill(cx - S(9) + i * S(5), cy + S(5) - i * S(3) - S(2), S(3), S(2) + i * S(3) + 1, c);
}
static void glyph_bt(int cx, int cy, COLORREF c)
{
    POINT p[6];
    HPEN pen = CreatePen(PS_SOLID, S(2), c), op = (HPEN)SelectObject(g_dc, pen);
    p[0].x = cx - S(4); p[0].y = cy - S(4);
    p[1].x = cx + S(4); p[1].y = cy + S(3);
    p[2].x = cx;        p[2].y = cy + S(7);
    p[3].x = cx;        p[3].y = cy - S(7);
    p[4].x = cx + S(4); p[4].y = cy - S(3);
    p[5].x = cx - S(4); p[5].y = cy + S(4);
    Polyline(g_dc, p, 6);
    SelectObject(g_dc, op);
    DeleteObject(pen);
}

/* 작은 Wi-Fi·블루투스 단추 (그림만) */
static void quick_button(int x, int y, int w, int h, int id, int which)
{
    int st = which == 0 ? g_wifi : g_bt;
    COLORREF bg = st == 1 ? RGB(40, 116, 225) : RGB(60, 62, 70);
    COLORREF fg = st == 1 ? C_TEXT : RGB(170, 170, 178);
    int al = OPA[g_set.opacity % 5];
    if (pressed(id, 0)) { bg = C_PRESS; al = al < 200 ? al + 55 : 255; }
    ablend(x, y, w, h, S(7), bg, al);
    if (which == 0) glyph_wifi(x + w / 2, y + h / 2 - S(1), fg);
    else glyph_bt(x + w / 2, y + h / 2, fg);
    if (which == 0 && st == 1 && g_net) circle(x + w - S(5), y + S(5), S(2), C_OK);
    if (st < 0) fill(x + S(5), y + h / 2, w - S(10), 1, fg);   /* 없음: 가로줄 */
    hit_add(x, y - S(3), w, h + S(6), id, 0);   /* 손가락으로 누르기 쉽게 위아래 조금 넓게 */
}

/* 머리 한 줄 (왼쪽부터): 11/30/mon  ●●●●○  [Wi-Fi] [BT]   (시계는 위 작업 표시줄에 있음) */
static void paint_header(void)
{
    SYSTEMTIME st;
    wchar_t d1[24];
    static const wchar_t *wd[7] = { L"sun", L"mon", L"tue", L"wed", L"thu", L"fri", L"sat" };
    int x = S(10), cy = HEAD_H / 2, tw, i, lv, on;
    COLORREF bc;
    GetLocalTime(&st);
    g_shadow = g_wall != NULL;
    _snwprintf(d1, 24, L"%d/%d/%s", st.wMonth, st.wDay, wd[st.wDayOfWeek % 7]);
    tw = text(fHead, C_TEXT, x, 0, S(110), HEAD_H, d1, 0);
    g_shadow = 0;
    x += tw + S(12);
    /* 배터리: 점 5개 (하나 = 20%) */
    lv = g_batt < 0 ? 0 : g_batt;
    on = g_batt < 0 ? 0 : (lv + 10) / 20;
    if (g_batt > 0 && on == 0) on = 1;
    bc = g_charging ? C_OK : lv <= 20 ? C_BAD : lv <= 40 ? C_WARN : C_TEXT;
    for (i = 0; i < 5; i++) {
        int dx = x + i * S(9) + S(3);
        if (g_wall) circle(dx + 1, cy + 1, S(3), RGB(0, 0, 0));
        if (i < on) circle(dx, cy, S(3), bc);
        else {
            circle(dx, cy, S(3), RGB(110, 110, 118));
            circle(dx, cy, S(3) - 1 > 0 ? S(3) - 1 : 1, g_wall ? RGB(40, 40, 46) : C_BG);
        }
    }
    x += 5 * S(9) + S(10);
    /* Wi-Fi · 블루투스 */
    quick_button(x, S(3), S(30), HEAD_H - S(6), H_QWIFI, 0);
    quick_button(x + S(34), S(3), S(30), HEAD_H - S(6), H_QBT, 1);
}

static void paint_nav(void)
{
    int y = H - NAV_H, bw = W / 3, i;
    static const wchar_t *lab[3] = { L"전체 앱", L"실행 중", L"설정" };
    fill(0, y, W, NAV_H, C_BG);
    fill(0, y, W, 1, C_SEP);
    for (i = 0; i < 3; i++) {
        int x = i * bw, w = (i == 2) ? W - x : bw;
        int id = H_NAV_ALL + i;
        int cx = x + S(22), cy = y + NAV_H / 2;
        int sel = (g_scr == SCR_ALL && i == 0) || (g_scr == SCR_RUN && i == 1) || ((g_scr == SCR_SET || g_scr == SCR_WALL || (g_scr == SCR_EDIT && g_editIdx < 0)) && i == 2);
        COLORREF fg = sel ? C_ACCENT : C_TEXT;
        if (pressed(id, 0)) rrect(x + S(3), y + S(4), w - S(6), NAV_H - S(8), S(8), C_PRESS);
        else if (sel) rrect(x + S(3), y + S(4), w - S(6), NAV_H - S(8), S(8), C_CARD);
        if (i == 0) glyph_grid(cx, cy, fg);
        else if (i == 1) glyph_windows(cx, cy, fg, pressed(id, 0) ? C_PRESS : sel ? C_CARD : C_BG);
        else glyph_sliders(cx, cy, fg);
        text(fBold, fg, x + S(34), y, w - S(38), NAV_H, lab[i], 0);
        if (i == 1 && g_runN > 0) {
            wchar_t n[8];
            _snwprintf(n, 8, L"%d", g_runN);
            circle(x + w - S(16), y + S(14), S(8), C_ACCENT);
            text(fSmall, C_TEXT, x + w - S(24), y + S(6), S(16), S(16), n, 1);
        }
        hit_add(x, y, w, NAV_H, id, 0);
    }
}


static void tile_label(int x, int y, int w, const wchar_t *name, COLORREF c)
{
    text(g_set.grid == 1 || g_set.grid == 3 ? fSmall : fBold, c, x, y, w, S(16), name, 1);
}

/* ------------------------------------------------------------------ */
/* 위젯                                                                 */
/* ------------------------------------------------------------------ */
enum { W_NONE, W_MUSIC, W_BATT, W_CLOCK, W_MEM, W_STORE, W_DATA, W_N };
static const wchar_t *WIDGET_NAME[W_N] = { L"", L"음악", L"배터리", L"시계", L"메모리", L"저장 공간", L"데이터" };

/* ---- 데이터 사용량 ----
 * 앱별: M480 앱들(웹·유튜브·만화)이 HKCU\Software\M480Data\Apps\<이름> 에 받은 양을 적음
 * 전체: 네트워크 카드의 받은 바이트(GetIfTable)를 M480 홈이 10초마다 재서 Software\M480Data\Total 에 더함 */
typedef struct { wchar_t name[48]; DWORD today, month; } DataApp;   /* KB */
static DataApp g_dapp[16];
static int g_dappN;
static DWORD g_dTotToday, g_dTotMonth;
static int g_dMode;            /* 상세 화면: 0 오늘, 1 이번 달 */

static void dc_day_month(DWORD *day, DWORD *mon)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    *day = st.wYear * 10000 + st.wMonth * 100 + st.wDay;
    *mon = st.wYear * 100 + st.wMonth;
}
static void dc_read_key(HKEY k, DWORD *today, DWORD *month)
{
    DWORD v, t, sz, day, mon, oday = 0, omon = 0;
    dc_day_month(&day, &mon);
    *today = *month = 0;
    sz = sizeof(v); if (RegQueryValueExW(k, L"Day", NULL, &t, (BYTE *)&v, &sz) == ERROR_SUCCESS) oday = v;
    sz = sizeof(v); if (RegQueryValueExW(k, L"Month", NULL, &t, (BYTE *)&v, &sz) == ERROR_SUCCESS) omon = v;
    sz = sizeof(v); if (oday == day && RegQueryValueExW(k, L"TodayKB", NULL, &t, (BYTE *)&v, &sz) == ERROR_SUCCESS) *today = v;
    sz = sizeof(v); if (omon == mon && RegQueryValueExW(k, L"MonthKB", NULL, &t, (BYTE *)&v, &sz) == ERROR_SUCCESS) *month = v;
}
static const wchar_t *data_app_name(const wchar_t *exe)
{
    static const struct { const wchar_t *e, *n; } M[] = {
        { L"M480Web", L"웹 브라우저" }, { L"M480Tube", L"유튜브" }, { L"M480Comic", L"만화" },
        { L"M480Wipi", L"피처폰 게임" }, { L"M480Music", L"음악" }, { NULL, NULL } };
    int i;
    for (i = 0; M[i].e; i++) if (!_wcsicmp(exe, M[i].e)) return M[i].n;
    return exe;
}
static void read_data(void)
{
    HKEY k, a;
    DWORD i = 0;
    g_dappN = 0;
    g_dTotToday = g_dTotMonth = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\M480Data\\Apps", 0, 0, &k) == ERROR_SUCCESS) {
        wchar_t nm[64];
        DWORD nl;
        for (;; i++) {
            nl = 64;
            if (RegEnumKeyExW(k, i, nm, &nl, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            if (g_dappN >= 15) break;
            if (RegOpenKeyExW(k, nm, 0, 0, &a) == ERROR_SUCCESS) {
                DataApp *d = &g_dapp[g_dappN];
                dc_read_key(a, &d->today, &d->month);
                RegCloseKey(a);
                wcsncpy(d->name, data_app_name(nm), 47); d->name[47] = 0;
                g_dappN++;
            }
        }
        RegCloseKey(k);
    }
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\M480Data\\Total", 0, 0, &k) == ERROR_SUCCESS) {
        dc_read_key(k, &g_dTotToday, &g_dTotMonth);
        RegCloseKey(k);
    }
#ifdef PREVIEW_W
    if (!g_dappN) {
        wcscpy(g_dapp[0].name, L"유튜브"); g_dapp[0].today = 9300; g_dapp[0].month = 251000;
        wcscpy(g_dapp[1].name, L"웹 브라우저"); g_dapp[1].today = 2100; g_dapp[1].month = 61000;
        wcscpy(g_dapp[2].name, L"만화"); g_dapp[2].today = 800; g_dapp[2].month = 30500;
        g_dappN = 3; g_dTotToday = 13400; g_dTotMonth = 362000;
    }
#endif
}
/* 전체(네트워크 카드) 받은 양 재기 */
typedef struct {
    WCHAR wszName[256];
    DWORD dwIndex, dwType, dwMtu, dwSpeed, dwPhysAddrLen;
    BYTE bPhysAddr[8];
    DWORD dwAdminStatus, dwOperStatus, dwLastChange, dwInOctets, dwInUcastPkts, dwInNUcastPkts, dwInDiscards,
          dwInErrors, dwInUnknownProtos, dwOutOctets, dwOutUcastPkts, dwOutNUcastPkts, dwOutDiscards, dwOutErrors,
          dwOutQLen, dwDescrLen;
    BYTE bDescr[256];
} MyIfRow;
typedef DWORD (WINAPI *PFN_GetIfTable)(void *, ULONG *, BOOL);
static void sample_net_total(void)
{
    static PFN_GetIfTable pGet;
    static int tried;
    static DWORD last = 0xFFFFFFFF, remBytes;
    static BYTE buf[16384];
    ULONG sz = sizeof(buf);
    DWORD n, i, sum = 0, d;
    if (!tried) {
        HMODULE h = LoadLibraryW(L"iphlpapi.dll");
        tried = 1;
        if (h) pGet = (PFN_GetIfTable)GetProcAddressW(h, L"GetIfTable");
    }
    if (!pGet || pGet(buf, &sz, FALSE) != NO_ERROR) return;
    n = *(DWORD *)buf;
    for (i = 0; i < n && (i + 1) * sizeof(MyIfRow) + 4 <= sizeof(buf); i++) {
        MyIfRow *r = (MyIfRow *)(buf + 4 + i * sizeof(MyIfRow));
        if (r->dwType == 24) continue;          /* 루프백 */
        sum += r->dwInOctets;
    }
    if (last == 0xFFFFFFFF) { last = sum; return; }
    d = sum >= last ? sum - last : sum;         /* 카드가 꺼졌다 켜지면 0부터 다시 셈 */
    last = sum;
    if (d > 200u * 1024 * 1024) return;         /* 이상한 값 무시 */
    remBytes += d;
    if (remBytes >= 16 * 1024) {
        HKEY k;
        DWORD disp, kb = remBytes / 1024, day, mon, today, month, v;
        remBytes %= 1024;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\M480Data\\Total", 0, NULL, 0, 0, NULL, &k, &disp) == ERROR_SUCCESS) {
            dc_read_key(k, &today, &month);
            dc_day_month(&day, &mon);
            v = day; RegSetValueExW(k, L"Day", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
            v = mon; RegSetValueExW(k, L"Month", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
            v = today + kb; RegSetValueExW(k, L"TodayKB", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
            v = month + kb; RegSetValueExW(k, L"MonthKB", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
            RegCloseKey(k);
        }
    }
}
static void fmt_kb(wchar_t *o, int n, DWORD kb)
{
    if (kb < 1024) _snwprintf(o, n, L"%luKB", (unsigned long)kb);
    else if (kb < 1024 * 1024) _snwprintf(o, n, L"%lu.%luMB", (unsigned long)(kb / 1024), (unsigned long)(kb % 1024 * 10 / 1024));
    else _snwprintf(o, n, L"%lu.%02luGB", (unsigned long)(kb >> 20), (unsigned long)((kb & 0xFFFFF) * 100 >> 20));
}
/* 오늘/이번 달 합계와 앱 순위 (기타 = 전체 - 앱 합) */
static DWORD data_sum(int month, int *order, int *n, DWORD *other)
{
    int i, j;
    DWORD apps = 0, tot;
    for (i = 0; i < g_dappN; i++) { order[i] = i; apps += month ? g_dapp[i].month : g_dapp[i].today; }
    for (i = 1; i < g_dappN; i++)
        for (j = i; j > 0; j--) {
            DWORD a = month ? g_dapp[order[j]].month : g_dapp[order[j]].today, b = month ? g_dapp[order[j - 1]].month : g_dapp[order[j - 1]].today;
            if (a > b) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; } else break;
        }
    *n = g_dappN;
    tot = month ? g_dTotMonth : g_dTotToday;
    *other = tot > apps ? tot - apps : 0;
    return tot > apps ? tot : apps;
}

/* 음악: M480 뮤직이 HKCU\Software\M480Music\Now 에 적어 둔 것을 읽음 */
static struct {
    int running, state;
    int haveKey;            /* M480 뮤직 2.6 이상이 알려 주고 있음 */
    wchar_t title[96], artist[64];
    DWORD pos, dur, stamp;
} g_mus;
#define WM_MUSIC_REMOTE (WM_APP + 30)

static void read_music(void)
{
    HKEY k;
    HWND h = FindWindowW(L"M480MusicWnd", NULL);
    g_mus.running = h != NULL;
    g_mus.state = 0;
    g_mus.haveKey = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\M480Music\\Now", 0, 0, &k) == ERROR_SUCCESS) {
        g_mus.haveKey = 1;
        DWORD v, t, sz;
        sz = sizeof(v); if (RegQueryValueExW(k, L"State", NULL, &t, (BYTE *)&v, &sz) == ERROR_SUCCESS) g_mus.state = (int)v;
        sz = sizeof(v); if (RegQueryValueExW(k, L"Pos", NULL, &t, (BYTE *)&v, &sz) == ERROR_SUCCESS) g_mus.pos = v;
        sz = sizeof(v); if (RegQueryValueExW(k, L"Dur", NULL, &t, (BYTE *)&v, &sz) == ERROR_SUCCESS) g_mus.dur = v;
        sz = sizeof(v); if (RegQueryValueExW(k, L"Stamp", NULL, &t, (BYTE *)&v, &sz) == ERROR_SUCCESS) g_mus.stamp = v;
        sz = sizeof(g_mus.title); g_mus.title[0] = 0;
        RegQueryValueExW(k, L"Title", NULL, &t, (BYTE *)g_mus.title, &sz);
        sz = sizeof(g_mus.artist); g_mus.artist[0] = 0;
        RegQueryValueExW(k, L"Artist", NULL, &t, (BYTE *)g_mus.artist, &sz);
        g_mus.title[95] = 0; g_mus.artist[63] = 0;
        RegCloseKey(k);
    }
    if (!g_mus.running) g_mus.state = 0;
#ifdef PREVIEW_W
    g_mus.running = 1; g_mus.state = 1; g_mus.haveKey = 1; wcscpy(g_mus.title, L"夜に駆ける"); wcscpy(g_mus.artist, L"YOASOBI");
    g_mus.pos = 95000; g_mus.dur = 261000; g_mus.stamp = GetTickCount();
#endif
}

/* 배터리 자세히 (전압·온도·전류) */
typedef struct {
    BYTE ACLineStatus, BatteryFlag, BatteryLifePercent, Reserved1;
    DWORD BatteryLifeTime, BatteryFullLifeTime;
    BYTE Reserved2, BackupBatteryFlag, BackupBatteryLifePercent, Reserved3;
    DWORD BackupBatteryLifeTime, BackupBatteryFullLifeTime;
    DWORD BatteryVoltage;          /* mV */
    DWORD BatteryCurrent;          /* mA (+충전 -방전) */
    DWORD BatteryAverageCurrent, BatteryAverageInterval, BatterymAHourConsumed;
    DWORD BatteryTemperature;      /* 0.1도 */
    DWORD BackupBatteryVoltage;
    BYTE BatteryChemistry;
} MyPowerEx2;
typedef DWORD (WINAPI *PFN_PowerEx2)(MyPowerEx2 *, DWORD, BOOL);
static int g_bVolt = -1, g_bTemp = -10000, g_bCur = 0, g_bCurOk;

static void read_power2(void)
{
    static PFN_PowerEx2 pEx2;
    static int tried;
    MyPowerEx2 ps;
    if (!tried) {
        HMODULE h = LoadLibraryW(L"coredll.dll");
        tried = 1;
        if (h) pEx2 = (PFN_PowerEx2)GetProcAddressW(h, L"GetSystemPowerStatusEx2");
    }
    g_bVolt = -1; g_bTemp = -10000; g_bCurOk = 0;
    if (!pEx2) {
#ifdef PREVIEW_W
        g_bVolt = 4020; g_bTemp = 315; g_bCur = -120; g_bCurOk = 1;
#endif
        return;
    }
    memset(&ps, 0, sizeof(ps));
    if (pEx2(&ps, sizeof(ps), TRUE)) {
        if (ps.BatteryVoltage > 2000 && ps.BatteryVoltage < 6000) g_bVolt = (int)ps.BatteryVoltage;
        if ((int)ps.BatteryTemperature > -400 && (int)ps.BatteryTemperature < 900 && ps.BatteryTemperature) g_bTemp = (int)ps.BatteryTemperature;
        if ((int)ps.BatteryCurrent != 0 && (int)ps.BatteryCurrent > -5000 && (int)ps.BatteryCurrent < 5000) { g_bCur = (int)ps.BatteryCurrent; g_bCurOk = 1; }
    }
}

/* 저장 공간 */
static ULARGE_INTEGER g_cardFree, g_cardTotal, g_intFree, g_intTotal;
static wchar_t g_cardRoot[32];
static void read_storage(void)
{
    static const wchar_t *cards[] = { L"\\Storage Card", L"\\SD Card", L"\\Storage Card2", L"\\SDMMC", NULL };
    ULARGE_INTEGER fa;
    int i;
    g_cardRoot[0] = 0;
    g_cardFree.QuadPart = g_cardTotal.QuadPart = 0;
    for (i = 0; cards[i]; i++)
        if (dir_exists(cards[i])) {
            wchar_t p[40];
            _snwprintf(p, 40, L"%s\\", cards[i]);
            if (GetDiskFreeSpaceExW(p, &fa, &g_cardTotal, &g_cardFree)) { wcscpy(g_cardRoot, cards[i]); break; }
        }
    g_intFree.QuadPart = g_intTotal.QuadPart = 0;
    GetDiskFreeSpaceExW(L"\\", &fa, &g_intTotal, &g_intFree);
#ifdef PREVIEW_W
    wcscpy(g_cardRoot, L"\\Storage Card");
    g_cardTotal.QuadPart = 3900ULL << 20; g_cardFree.QuadPart = 1250ULL << 20;
    g_intTotal.QuadPart = 180ULL << 20; g_intFree.QuadPart = 96ULL << 20;
#endif
}
static void fmt_size(wchar_t *o, int n, ULARGE_INTEGER v)
{
    unsigned long long b = v.QuadPart;
    if (b >= (1ULL << 30)) _snwprintf(o, n, L"%lu.%luGB", (unsigned long)(b >> 30), (unsigned long)((b * 10 >> 30) % 10));
    else _snwprintf(o, n, L"%luMB", (unsigned long)(b >> 20));
}

static int has_widget(int type)
{
    int i;
    for (i = 0; i < g_favN; i++) if (g_fav[i].wid == type) return 1;
    return 0;
}
static int any_widget(void) { return has_widget(W_MUSIC) || has_widget(W_BATT) || has_widget(W_CLOCK) || has_widget(W_MEM) || has_widget(W_STORE) || has_widget(W_DATA); }

/* 빈 줄 찾아서 위젯 놓기 */
static int widget_add(int type)
{
    int k;
    App *a;
    if (type <= 0 || type >= W_N || g_favN >= MAX_FAV) return -1;
    for (k = 0; k < g_favN; k++) if (g_fav[k].wid == type) return -2;
    a = &g_fav[g_favN];
    memset(a, 0, sizeof(*a));
    a->wid = type;
    a->wspan = 2;                               /* 처음엔 '보통' (2칸) */
    _snwprintf(a->key, MAX_PATH, L"widget:%d", type);
    wcscpy(a->name, WIDGET_NAME[type]);
    a->pos = -5000;
    g_favN++;
    a->pos = find_run(wspan_of(a), 0, g_favN - 1);
    return g_favN - 1;
}

/* 위젯 크기 바꾸기: 1 작게, 2 보통, 0 크게(줄 전체). 자리가 모자라면 들어갈 곳으로 옮김 */
static void widget_resize(int idx, int span)
{
    App *a = &g_fav[idx];
    int c, r, old = a->wspan, sp, start;
    grid_dims(&c, &r);
    a->wspan = span;
    sp = wspan_of(a);
    start = a->pos - a->pos % c + (a->pos % c + sp > c ? c - sp : a->pos % c);   /* 같은 줄 안에서 맞춤 */
    if (run_free(start, sp, idx)) a->pos = start;
    else {
        int k, row = a->pos - a->pos % c;
        /* 같은 줄 다른 자리 */
        for (k = 0; k + sp <= c; k++) if (run_free(row + k, sp, idx)) break;
        if (k + sp <= c) a->pos = row + k;
        else { a->pos = -5000; a->pos = find_run(sp, 0, idx); }
    }
    (void)old;
}

/* 작은 그림: 재생·일시정지·이전·다음 */
static void glyph_play(int cx, int cy, int s, COLORREF c)
{
    POINT p[3];
    p[0].x = cx - s / 2 + 1; p[0].y = cy - s;
    p[1].x = cx + s;         p[1].y = cy;
    p[2].x = cx - s / 2 + 1; p[2].y = cy + s;
    poly(p, 3, c);
}
static void glyph_pause(int cx, int cy, int s, COLORREF c)
{
    fill(cx - s + s / 4, cy - s, s * 2 / 3, s * 2, c);
    fill(cx + s / 3, cy - s, s * 2 / 3, s * 2, c);
}
static void glyph_skip(int cx, int cy, int s, int dir, COLORREF c)
{
    POINT p[3];
    int d = dir > 0 ? 1 : -1;
    p[0].x = cx - d * s; p[0].y = cy - s;
    p[1].x = cx + d * s / 2; p[1].y = cy;
    p[2].x = cx - d * s; p[2].y = cy + s;
    poly(p, 3, c);
    fill(dir > 0 ? cx + s / 2 : cx - s / 2 - S(2), cy - s, S(2), s * 2 + 1, c);
}

static void bar(int x, int y, int w, int h, int pct, COLORREF c)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    ablend(x, y, w, h, h / 2, RGB(0, 0, 0), 110);
    if (pct > 0) rrect(x, y, w * pct / 100 < h ? h : w * pct / 100, h, h / 2, c);
}

static void widget_button(int cx, int cy, int r, int idx, int b, COLORREF bg, int al)
{
    if (pressed(H_WBTN, idx * 8 + b)) { bg = C_PRESS; al = 230; }
    if (al >= 255) circle(cx, cy, r, bg);
    else ablend(cx - r, cy - r, r * 2 + 1, r * 2 + 1, r, bg, al);
    hit_add(cx - r - S(4), cy - r - S(4), r * 2 + S(8), r * 2 + S(8), H_WBTN, idx * 8 + b);
}

static void draw_widget(App *a, int idx, int x, int y, int w, int h, int live)
{
    int al = OPA[g_set.opacity % 5], sh = g_shadow;
    int mode = w < S(118) ? 0 : w < S(250) ? 1 : 2;   /* 0 작게(1칸), 1 보통, 2 크게 */
    COLORREF bg = a->color > 0 && a->color <= N_BLOCK ? BLOCK[a->color - 1].c : RGB(26, 26, 32);
    COLORREF fg = is_light(bg) && al > 150 ? RGB(28, 28, 32) : C_TEXT, sub = is_light(bg) && al > 150 ? RGB(70, 70, 78) : RGB(205, 205, 212);
    ablend(x, y, w, h, S(12), bg, al);
    if (live) hit_add(x, y, w, h, H_TILE, idx);   /* 몸통 (버튼은 아래에서 위에 덮음) */
    g_shadow = g_wall != NULL && al < 160;
    switch (a->wid) {
    case W_MUSIC: {
        int sq = h - S(14), r = S(14), cyb = y + h / 2, nx, px, vx, tx, tw;
        const wchar_t *hint = !g_mus.running ? L"▶ 누르면 재생" : !g_mus.haveKey ? L"▶ 누르면 다시 켜기" : L"멈춤";
        if (mode == 0) {                       /* 작게: 큰 재생 단추 + 곡 이름 */
            int pr = (h - S(22)) / 2 > S(18) ? S(18) : (h - S(22)) / 2, pcx = x + w / 2, pcy = y + S(4) + pr + S(2);
            if (live) widget_button(pcx, pcy, pr, idx, 1, C_ACCENT, 255);
            else circle(pcx, pcy, pr, C_ACCENT);
            if (g_mus.state == 1) glyph_pause(pcx, pcy, pr / 2, C_TEXT); else glyph_play(pcx, pcy, pr / 2, C_TEXT);
            text(fSmall, fg, x + S(3), y + h - S(18), w - S(6), S(16),
                 g_mus.running && g_mus.title[0] ? g_mus.title : (g_mus.running && !g_mus.haveKey ? L"다시 켜기" : L"음악"), 1);
            break;
        }
        if (mode == 1) sq = 0;                 /* 보통: 앨범 그림 빼고 이전 단추도 뺌 */
        if (sq > S(50)) sq = S(50);
        if (r > (h - S(18)) / 2) r = (h - S(18)) / 2;
        if (sq) {
            rrect(x + S(7), y + (h - sq) / 2, sq, sq, sq / 4, RGB(220, 60, 90));
            draw_glyph(G_MUSIC, x + S(7), y + (h - sq) / 2, sq, C_TEXT);
        }
        nx = x + w - S(8) - r; px = nx - r * 2 - S(8); vx = mode == 1 ? px : px - r * 2 - S(8);
        tx = x + S(7) + (sq ? sq + S(8) : S(3)); tw = (mode == 1 ? px : vx) - r - S(6) - tx;
        if (g_mus.running && g_mus.title[0]) {
            text(fBold, fg, tx, y + S(6), tw, S(18), g_mus.title, 0);
            text(fSmall, sub, tx, y + S(25), tw, S(16), g_mus.artist[0] ? g_mus.artist : L"M480 뮤직", 0);
            if (g_mus.dur > 0) {
                DWORD pos = g_mus.pos;
                if (g_mus.state == 1) pos += GetTickCount() - g_mus.stamp;
                if (pos > g_mus.dur) pos = g_mus.dur;
                bar(tx, y + h - S(12), tw, S(4), (int)((unsigned long long)pos * 100 / g_mus.dur), C_ACCENT);
            }
        } else {
            text(fBold, fg, tx, y + S(6), tw, S(18), L"M480 뮤직", 0);
            text(fSmall, g_mus.running && !g_mus.haveKey ? C_WARN : sub, tx, y + S(25), tw, S(16), hint, 0);
        }
        if (live) {
            if (mode == 2) widget_button(vx, cyb, r, idx, 3, RGB(70, 72, 82), al);
            widget_button(px, cyb, r + S(2), idx, 1, C_ACCENT, 255);
            widget_button(nx, cyb, r, idx, 2, RGB(70, 72, 82), al);
        }
        if (mode == 2) glyph_skip(vx, cyb, r / 2, -1, C_TEXT);
        if (g_mus.state == 1) glyph_pause(px, cyb, r / 2, C_TEXT); else glyph_play(px, cyb, r / 2, C_TEXT);
        glyph_skip(nx, cyb, r / 2, 1, C_TEXT);
        break;
    }
    case W_BATT: {
        wchar_t t[16], l1[48], l2[64];
        int lv = g_batt < 0 ? 0 : g_batt, rx = x + S(100), rw = x + w - S(10) - rx;
        COLORREF bc = g_charging ? C_OK : lv <= 15 ? C_BAD : lv <= 30 ? C_WARN : C_OK;
        if (g_batt >= 0) _snwprintf(t, 16, L"%d%%", g_batt); else wcscpy(t, L"--");
        if (mode < 2) {                        /* 작게·보통: 백분율 + 막대 + 상태 한 줄 */
            text(mode == 0 ? fHead : fClock, fg, x + S(6), y + S(2), w - S(12), h - S(24), t, mode == 0 ? 1 : 0);
            bar(x + S(8), y + h - S(20), w - S(16), S(6), lv, bc);
            if (mode == 1) {
                if (g_charging) wcscpy(l1, g_batt >= 100 ? L"완전 충전" : L"충전 중");
                else if (g_battLife != 0xFFFFFFFF && g_battLife > 0 && g_battLife < 100 * 3600)
                    _snwprintf(l1, 48, L"%lu시간 %lu분", (unsigned long)(g_battLife / 3600), (unsigned long)(g_battLife / 60 % 60));
                else if (g_bVolt > 0) _snwprintf(l1, 48, L"%d.%02dV", g_bVolt / 1000, g_bVolt % 1000 / 10);
                else l1[0] = 0;
                text(fSmall, g_charging ? C_OK : sub, x + S(90), y + S(6), w - S(96), S(16), l1, 2);
                if (g_bTemp > -10000) {
                    _snwprintf(l2, 64, L"%d.%d°C", g_bTemp / 10, (g_bTemp < 0 ? -g_bTemp : g_bTemp) % 10);
                    text(fSmall, sub, x + S(90), y + S(22), w - S(96), S(16), l2, 2);
                }
            } else if (g_charging) circle(x + w - S(9), y + S(9), S(3), C_OK);
            break;
        }
        text(fClock, fg, x + S(10), y, S(90), h, t, 0);
        bar(rx, y + S(9), rw, S(10), lv, bc);
        if (g_batt < 0) wcscpy(l1, L"배터리 정보 없음");
        else if (g_charging && g_batt >= 100) wcscpy(l1, L"완전 충전");
        else if (g_charging) wcscpy(l1, L"충전 중");
        else if (g_battLife != 0xFFFFFFFF && g_battLife > 0 && g_battLife < 100 * 3600)
            _snwprintf(l1, 48, L"약 %lu시간 %lu분 남음", (unsigned long)(g_battLife / 3600), (unsigned long)(g_battLife / 60 % 60));
        else wcscpy(l1, lv <= 15 ? L"곧 충전하세요" : L"사용 중");
        text(fBold, g_charging ? C_OK : fg, rx, y + S(22), rw, S(18), l1, 0);
        l2[0] = 0;
        if (g_bVolt > 0) _snwprintf(l2, 64, L"%d.%02dV", g_bVolt / 1000, g_bVolt % 1000 / 10);
        if (g_bTemp > -10000) { wchar_t q[24]; _snwprintf(q, 24, L"%s%d.%d°C", l2[0] ? L" · " : L"", g_bTemp / 10, (g_bTemp < 0 ? -g_bTemp : g_bTemp) % 10); wcscat(l2, q); }
        if (g_bCurOk) { wchar_t q[24]; _snwprintf(q, 24, L"%s%dmA", l2[0] ? L" · " : L"", g_bCur); wcscat(l2, q); }
        text(fSmall, sub, rx, y + S(40), rw, S(16), l2[0] ? l2 : L"전압·온도 정보 없음", 0);
        break;
    }
    case W_CLOCK: {
        SYSTEMTIME st;
        wchar_t t[16], d[32];
        static const wchar_t *wd[7] = { L"일요일", L"월요일", L"화요일", L"수요일", L"목요일", L"금요일", L"토요일" };
        int cw;
        GetLocalTime(&st);
        if (g_set.clock24) _snwprintf(t, 16, L"%02d:%02d", st.wHour, st.wMinute);
        else _snwprintf(t, 16, L"%d:%02d", st.wHour % 12 ? st.wHour % 12 : 12, st.wMinute);
        if (mode < 2) {
            text(mode == 0 ? fHead : fClock, fg, x + S(4), y + S(2), w - S(8), h - S(22), t, 1);
            _snwprintf(d, 32, mode == 0 ? L"%d/%d %s" : L"%d월 %d일 %s", st.wMonth, st.wDay,
                       mode == 0 ? (const wchar_t *)(L"일\0월\0화\0수\0목\0금\0토" + (st.wDayOfWeek % 7) * 2) : wd[st.wDayOfWeek % 7]);
            text(fSmall, sub, x + S(4), y + h - S(20), w - S(8), S(16), d, 1);
            break;
        }
        cw = text(fClock, fg, x + S(12), y, S(120), h, t, 0);
        _snwprintf(d, 32, L"%d년 %d월 %d일", st.wYear, st.wMonth, st.wDay);
        text(fBold, fg, x + S(24) + cw, y + h / 2 - S(19), w - cw - S(32), S(18), d, 0);
        _snwprintf(d, 32, L"%s%s", wd[st.wDayOfWeek % 7], g_set.clock24 ? L"" : (st.wHour < 12 ? L" · 오전" : L" · 오후"));
        text(fSmall, sub, x + S(24) + cw, y + h / 2 + S(1), w - cw - S(32), S(18), d, 0);
        break;
    }
    case W_MEM: {
        MEMORYSTATUS ms;
        wchar_t l1[64];
        int used, bw = S(58), tw = w - S(20) - bw - S(8);
        memset(&ms, 0, sizeof(ms));
        ms.dwLength = sizeof(ms);
        GlobalMemoryStatus(&ms);
        used = ms.dwTotalPhys ? (int)((ms.dwTotalPhys - ms.dwAvailPhys) / (ms.dwTotalPhys / 100 + 1)) : 0;
        if (mode < 2) {
            if (mode == 0) {
                _snwprintf(l1, 64, L"%luMB", (unsigned long)(ms.dwAvailPhys >> 20));
                text(fHead, fg, x + S(4), y + S(4), w - S(8), S(24), l1, 1);
                text(fSmall, sub, x + S(4), y + S(26), w - S(8), S(14), L"남은 메모리", 1);
                bar(x + S(8), y + h - S(14), w - S(16), S(6), used, used > 85 ? C_BAD : used > 70 ? C_WARN : C_OK);
            } else {
                int bw2 = S(50);
                _snwprintf(l1, 64, L"남은 %luMB", (unsigned long)(ms.dwAvailPhys >> 20));
                text(fBold, fg, x + S(8), y + S(6), w - bw2 - S(20), S(18), l1, 0);
                _snwprintf(l1, 64, L"켜진 앱 %d개", g_runN);
                text(fSmall, sub, x + S(8), y + S(25), w - bw2 - S(20), S(16), l1, 0);
                bar(x + S(8), y + h - S(14), w - bw2 - S(24), S(6), used, used > 85 ? C_BAD : used > 70 ? C_WARN : C_OK);
                if (live) {
                    int bx = x + w - S(8) - bw2, by = y + (h - S(32)) / 2;
                    rrect(bx, by, bw2, S(32), S(8), pressed(H_WBTN, idx * 8 + 1) ? C_PRESS : C_ACCENT);
                    text(fBold, C_TEXT, bx, by, bw2, S(32), L"정리", 1);
                    hit_add(bx - S(4), y, bw2 + S(8), h, H_WBTN, idx * 8 + 1);
                }
            }
            break;
        }
        text(fBold, fg, x + S(10), y + S(5), tw, S(18), L"메모리", 0);
        bar(x + S(10), y + S(26), tw, S(9), used, used > 85 ? C_BAD : used > 70 ? C_WARN : C_OK);
        _snwprintf(l1, 64, L"남은 %luMB / %luMB · 켜진 앱 %d개", (unsigned long)(ms.dwAvailPhys >> 20),
                   (unsigned long)(ms.dwTotalPhys >> 20), g_runN);
        text(fSmall, sub, x + S(10), y + S(38), tw, S(16), l1, 0);
        if (live) {
            int bx = x + w - S(10) - bw, by = y + (h - S(34)) / 2;
            if (pressed(H_WBTN, idx * 8 + 1)) rrect(bx, by, bw, S(34), S(8), C_PRESS);
            else rrect(bx, by, bw, S(34), S(8), C_ACCENT);
            text(fBold, C_TEXT, bx, by, bw, S(34), L"정리", 1);
            hit_add(bx - S(4), y, bw + S(8), h, H_WBTN, idx * 8 + 1);
        }
        break;
    }
    case W_STORE: {
        wchar_t a1[16], a2[16], l[64];
        int tw = w - S(20), lh = (h - S(10)) / 2, k;
        if (mode == 0) {
            ULARGE_INTEGER fr = g_cardRoot[0] ? g_cardFree : g_intFree, to = g_cardRoot[0] ? g_cardTotal : g_intTotal;
            int pct = to.QuadPart ? (int)(100 - fr.QuadPart * 100 / to.QuadPart) : 0;
            fmt_size(a1, 16, fr);
            text(fBold, fg, x + S(4), y + S(6), w - S(8), S(20), a1, 1);
            text(fSmall, sub, x + S(4), y + S(26), w - S(8), S(14), g_cardRoot[0] ? L"카드 남음" : L"내장 남음", 1);
            bar(x + S(8), y + h - S(14), w - S(16), S(6), pct, pct > 90 ? C_BAD : pct > 75 ? C_WARN : RGB(70, 160, 230));
            break;
        }
        for (k = 0; k < 2; k++) {
            ULARGE_INTEGER fr = k ? g_intFree : g_cardFree, to = k ? g_intTotal : g_cardTotal;
            int yy = y + S(5) + k * lh, pct = to.QuadPart ? (int)(100 - fr.QuadPart * 100 / to.QuadPart) : 0;
            if (!k && !g_cardRoot[0]) { text(fSmall, sub, x + S(10), yy, tw, S(16), L"메모리카드 없음", 0); continue; }
            fmt_size(a1, 16, fr); fmt_size(a2, 16, to);
            if (mode == 1) _snwprintf(l, 64, L"%s %s 남음", k ? L"내장" : L"카드", a1);
            else _snwprintf(l, 64, L"%s  %s 남음 / %s", k ? L"내장" : L"메모리카드", a1, a2);
            text(fSmall, fg, x + S(10), yy, tw, S(16), l, 0);
            bar(x + S(10), yy + S(17), tw, S(7), pct, pct > 90 ? C_BAD : pct > 75 ? C_WARN : RGB(70, 160, 230));
        }
        break;
    }
    case W_DATA: {
        int order[16], n, k, ys;
        DWORD other, tot = data_sum(0, order, &n, &other), totM;
        wchar_t a1[24], l[64];
        int o2[16], n2;
        DWORD oth2;
        totM = data_sum(1, o2, &n2, &oth2);
        fmt_kb(a1, 24, tot);
        if (mode == 0) {
            text(fHead, fg, x + S(4), y + S(6), w - S(8), S(24), a1, 1);
            text(fSmall, sub, x + S(4), y + S(30), w - S(8), S(14), L"오늘 데이터", 1);
            if (n > 0) { text(fSmall, sub, x + S(4), y + h - S(18), w - S(8), S(14), g_dapp[order[0]].name, 1); }
            break;
        }
        _snwprintf(l, 64, L"오늘 %s", a1);
        text(mode == 1 ? fBold : fHead, fg, x + S(10), y + S(4), mode == 1 ? w - S(20) : S(140), S(22), l, 0);
        fmt_kb(a1, 24, totM);
        _snwprintf(l, 64, L"이번 달 %s", a1);
        text(fSmall, sub, x + S(10), y + S(26), mode == 1 ? w - S(20) : S(140), S(16), l, 0);
        if (mode == 1) {
            if (n > 0) {
                fmt_kb(a1, 24, g_dapp[order[0]].today);
                _snwprintf(l, 64, L"%s %s", g_dapp[order[0]].name, a1);
                text(fSmall, sub, x + S(10), y + S(42), w - S(20), S(16), l, 0);
            } else text(fSmall, sub, x + S(10), y + S(42), w - S(20), S(16), L"누르면 앱별로 보기", 0);
            break;
        }
        /* 크게: 오른쪽에 앱 3개 */
        ys = y + S(5);
        for (k = 0; k < 3; k++) {
            DWORD v;
            const wchar_t *nm;
            if (k < n) { nm = g_dapp[order[k]].name; v = g_dapp[order[k]].today; }
            else if (k == n && other > 0) { nm = L"기타"; v = other; }
            else break;
            fmt_kb(a1, 24, v);
            text(fSmall, fg, x + S(150), ys + k * S(18), w - S(160) - S(56), S(16), nm, 0);
            text(fSmall, sub, x + w - S(66), ys + k * S(18), S(56), S(16), a1, 2);
        }
        if (n == 0 && other == 0) text(fSmall, sub, x + S(150), ys, w - S(160), S(16), L"아직 기록 없음", 0);
        break;
    }
    }
    g_shadow = sh;
}

static void widget_tap(int idx)
{
    App *a = &g_fav[idx];
    wchar_t p[MAX_PATH];
    int i;
    switch (a->wid) {
    case W_MUSIC: {
        HWND h = FindWindowW(L"M480MusicWnd", NULL);
        if (h) { SetForegroundWindow((HWND)((ULONG_PTR)h | 1)); break; }
        for (i = 0; M480APPS[i].dir; i++) if (!wcscmp(M480APPS[i].dir, L"M480Music")) break;
        if (M480APPS[i].dir && find_m480(i, p)) { App t; app_set(&t, p, NULL, L"음악"); launch(&t); }
        else toast(L"M480 뮤직이 설치되어 있지 않아요");
        break;
    }
    case W_BATT:
        for (i = 0; i < g_allN; i++)
            if (!_wcsicmp(base_name(g_all[i].key), L"m480batt.exe")) { launch(&g_all[i]); return; }
        if (!run_cmd(L"\\Windows\\ctlpnl.exe", L"cplmain.cpl,3")) toast(L"전원 설정을 열 수 없어요");
        break;
    case W_CLOCK:
        if (!run_cmd(L"\\Windows\\calendar.exe", NULL)) toast(L"일정 앱이 없어요");
        break;
    case W_MEM: go(SCR_RUN); break;
    case W_DATA: go(SCR_DATA); break;
    case W_STORE:
        if (!run_cmd(L"\\Windows\\fexplore.exe", g_cardRoot[0] ? g_cardRoot : NULL)) toast(L"파일 탐색기를 열 수 없어요");
        break;
    }
}

static void widget_button_do(int idx, int b)
{
    App *a;
    if (idx < 0 || idx >= g_favN) return;
    a = &g_fav[idx];
    if (a->wid == W_MUSIC) {
        HWND h = FindWindowW(L"M480MusicWnd", NULL);
        if (h && !g_mus.haveKey) {
            /* 예전 M480 뮤직(2.5 이하)이 켜져 있음: 끄고 새로 켜서 재생 (다시 켜도 그대로면 업데이트 안내) */
            static DWORD restartAt;
            if (restartAt && GetTickCount() - restartAt < 120000) {
                toast(L"M480 뮤직 2.6을 설치해 주세요 (내 파일함 > M480Music)");
                redraw();
                return;
            }
            restartAt = GetTickCount();
            PostMessageW(h, WM_CLOSE, 0, 0);
            toast(L"M480 뮤직을 다시 켜는 중…");
            SetTimer(g_hwnd, 11, 1800, NULL);
            redraw();
            return;
        }
        if (h) {
            PostMessageW(h, WM_MUSIC_REMOTE, b, 0);
            if (b == 1) g_mus.state = g_mus.state == 1 ? 2 : 1;   /* 바로 바뀐 것처럼 보이게 */
            SetTimer(g_hwnd, 9, 600, NULL);
        } else if (b == 1) {
            /* 꺼져 있으면 켜면서 재생, 잠시 뒤 홈으로 돌아옴 */
            wchar_t p[MAX_PATH], tgt[MAX_PATH];
            int i;
            for (i = 0; M480APPS[i].dir; i++) if (!wcscmp(M480APPS[i].dir, L"M480Music")) break;
            if (M480APPS[i].dir && find_m480(i, p)) {
                if (ends_with(p, L".lnk")) lnk_target(p, tgt); else wcscpy(tgt, p);
                if (run_cmd(tgt, L"/play")) { toast(L"음악을 켜는 중…"); SetTimer(g_hwnd, 10, 1800, NULL); }
                else toast(L"M480 뮤직을 열 수 없어요");
            } else toast(L"M480 뮤직이 설치되어 있지 않아요");
        } else toast(L"먼저 ▶를 눌러 음악을 켜 주세요");
        redraw();
    } else if (a->wid == W_MEM && b == 1) {
        int i, n;
        scan_running();
        n = g_runN;
        for (i = 0; i < g_runN; i++) if (g_run[i].h) PostMessageW(g_run[i].h, WM_CLOSE, 0, 0);
        g_runN = 0;
        {
            wchar_t m[48];
            _snwprintf(m, 48, n ? L"앱 %d개를 닫았어요" : L"닫을 앱이 없어요", n);
            toast(m);
        }
        SetTimer(g_hwnd, 5, 1200, NULL);
        redraw();
    }
}

static void paint_home(void)
{
    int cols, rows, per, top = HEAD_H + S(2), bottom = H - NAV_H - S(12);
    int gw, gh, pg, i, pages, badge, freeSlot;
    grid_dims(&cols, &rows);
    per = cols * rows;
    pages = home_pages();
    if (g_page >= pages) g_page = pages - 1;
    if (g_page < 0) g_page = 0;
    gw = (W - S(8)) / cols;
    gh = (bottom - top) / rows;
    g_gTop = top; g_gW = gw; g_gH = gh; g_gCols = cols; g_gRows = rows;
    badge = gh - S(22);
    if (badge > gw - S(24)) badge = gw - S(24);
    if (badge > S(58)) badge = S(58);
    if (badge < S(24)) badge = S(24);
    freeSlot = add_pos();
    g_shadow = g_wall != NULL;
    for (pg = g_page - 1; pg <= g_page + 1; pg++) {
        int ox;
        if (pg < 0 || pg >= pages) continue;
        ox = (pg - g_page) * W + g_swipeX;
        if (ox <= -W || ox >= W) continue;
        for (i = 0; i < per; i++) {
            int pos = pg * per + i, idx = fav_at(pos);
            int x = ox + S(4) + (i % cols) * gw, y = top + (i / cols) * gh;
            int bx = x + (gw - badge) / 2, by = y + (gh - badge - S(16)) / 2;
            int liftW = g_dragging && g_lift >= 0 && g_lift < g_favN && g_fav[g_lift].wid;
            int lsp = liftW ? wspan_of(&g_fav[g_lift]) : 1;
            int hstart = g_hover >= 0 ? g_hover - (g_hover % cols + lsp > cols ? g_hover % cols + lsp - cols : 0) : -1;
            if (liftW && pos == hstart && pg == g_page)  /* 위젯을 놓을 자리 표시 */
                frame(x + S(1), y + S(1), gw * lsp - S(2), gh - S(2), S(12), S(2), C_ACCENT);
            if (idx >= 0 && g_fav[idx].wid) {          /* 위젯: 왼쪽 칸에서 가로 칸 수만큼 그림 */
                int sp = wspan_of(&g_fav[idx]);
                if (pos == g_fav[idx].pos && !(g_dragging && idx == g_lift)) {
                    if (idx == g_lift && !g_dragging) ablend(x, y, gw * sp, gh, S(12), C_PRESS, 170);
                    draw_widget(&g_fav[idx], idx, x + S(2), y + S(2), gw * sp - S(4), gh - S(4), pg == g_page && !g_dragging);
                }
                continue;
            }
            if (liftW) {
            } else if (g_dragging && pos == g_hover)
                frame(x + S(3), y + S(3), gw - S(6), gh - S(6), S(10), S(2), C_ACCENT);
            if (g_keyMode && g_focus == pos && g_scr == SCR_HOME && !g_menu.on && g_lift < 0)
                frame(x + S(2), y + S(2), gw - S(4), gh - S(4), S(10), S(2), C_FOCUS);
            if (idx >= 0 && !(g_dragging && idx == g_lift)) {
                if (pressed(H_TILE, idx) || (idx == g_lift && !g_dragging))
                    ablend(x + S(2), y + S(2), gw - S(4), gh - S(4), S(10), C_PRESS, 170);
                draw_app_badge_a(&g_fav[idx], bx, by, badge, OPA[g_set.opacity % 5]);
                tile_label(x + S(2), by + badge + S(1), gw - S(4), g_fav[idx].name, C_TEXT);
                if (pg == g_page) hit_add(x, y, gw, gh, H_TILE, idx);
            } else if (idx < 0) {
                int isAdd = pos == freeSlot && !(g_dragging && g_lift == LIFT_ADD);
                if (pressed(H_ADDTILE, pos) || (isAdd && g_lift == LIFT_ADD))
                    ablend(x + S(2), y + S(2), gw - S(4), gh - S(4), S(10), C_PRESS, 170);
                if (isAdd) {
                    ablend(bx, by, badge, badge, badge / 4, RGB(60, 62, 70), OPA[g_set.opacity % 5] / 2);
                    frame(bx, by, badge, badge, badge / 4, S(2), g_wall ? C_SUB : C_DIM);
                    glyph_plus(bx + badge / 2, by + badge / 2, badge / 5, g_wall ? C_TEXT : C_SUB);
                    tile_label(x + S(2), by + badge + S(1), gw - S(4), L"앱 추가", g_wall ? C_TEXT : C_SUB);
                }
                /* 빈칸은 눌러도 아무 일 없음 ('앱 추가' 칸만 앱 목록을 엶) */
                if (pg == g_page && isAdd) hit_add(x, y, gw, gh, H_ADDTILE, pos);
            }
        }
    }
    /* 페이지 점 */
    if (pages > 1) {
        int dy = H - NAV_H - S(6), dx = W / 2 - (pages - 1) * S(8);
        for (i = 0; i < pages; i++) {
            circle(dx + i * S(16), dy, i == g_page ? S(4) : S(3), i == g_page ? C_TEXT : C_DIM);
            if (!g_dragging) hit_add(dx + i * S(16) - S(8), dy - S(8), S(16), S(16), H_DOT, i);
        }
    }
    /* 끌고 있는 아이콘은 손가락 위에 */
    if (g_dragging && g_lift == LIFT_ADD) {
        int b2 = badge + S(8), bx = g_dx - b2 / 2, by = g_dy - b2 / 2 - S(14);
        rrect(bx, by, b2, b2, b2 / 4, RGB(40, 40, 46));
        frame(bx, by, b2, b2, b2 / 4, S(2), C_SUB);
        glyph_plus(bx + b2 / 2, by + b2 / 2, b2 / 5, C_TEXT);
        tile_label(bx - S(20), by + b2 + S(1), b2 + S(40), L"앱 추가", C_TEXT);
        if (g_dx < S(18) || g_dx > W - S(18)) fill(g_dx < S(18) ? 0 : W - S(4), top, S(4), bottom - top, C_ACCENT);
    }
    if (g_dragging && g_lift >= 0 && g_lift < g_favN && g_fav[g_lift].wid) {
        int ww = gw * wspan_of(&g_fav[g_lift]) - S(8), wh = gh - S(8), wx = g_dx - ww / 2;
        if (wx < S(2)) wx = S(2);
        if (wx + ww > W - S(2)) wx = W - S(2) - ww;
        draw_widget(&g_fav[g_lift], g_lift, wx, g_dy - wh / 2 - S(10), ww, wh, 0);
        frame(wx, g_dy - wh / 2 - S(10), ww, wh, S(12), S(2), C_TEXT);
        if (g_dx < S(18) || g_dx > W - S(18)) fill(g_dx < S(18) ? 0 : W - S(4), top, S(4), bottom - top, C_ACCENT);
    } else if (g_dragging && g_lift >= 0 && g_lift < g_favN) {
        int b2 = badge + S(8), bx = g_dx - b2 / 2, by = g_dy - b2 / 2 - S(14);
        draw_app_badge_a(&g_fav[g_lift], bx, by, b2, OPA[g_set.opacity % 5]);
        tile_label(bx - S(20), by + b2 + S(1), b2 + S(40), g_fav[g_lift].name, C_TEXT);
        if (g_dx < S(18) || g_dx > W - S(18)) {
            /* 화면 끝: 페이지 넘김 표시 */
            fill(g_dx < S(18) ? 0 : W - S(4), top, S(4), bottom - top, C_ACCENT);
        }
    }
    g_shadow = 0;
}

/* 목록 화면 윗부분: 뒤로 + 제목 */
static void paint_title(const wchar_t *title, const wchar_t *right)
{
    fill(0, 0, W, S(44), C_BG);
    if (pressed(H_BACK, 0)) rrect(S(4), S(4), S(40), S(36), S(8), C_PRESS);
    glyph_back(S(23), S(22), C_TEXT);
    hit_add(0, 0, S(50), S(44), H_BACK, 0);
    text(fHead, C_TEXT, S(50), 0, W - S(60), S(44), title, 0);
    if (right && right[0]) {
        int w = S(84);
        if (pressed(H_DONE, 0)) rrect(W - w - S(6), S(6), w, S(32), S(8), C_PRESS);
        else rrect(W - w - S(6), S(6), w, S(32), S(8), C_ACCENT);
        text(fBold, C_TEXT, W - w - S(6), S(6), w, S(32), right, 1);
        hit_add(W - w - S(10), 0, w + S(10), S(44), H_DONE, 0);
    }
    fill(0, S(44) - 1, W, 1, C_SEP);
}

#define LIST_TOP S(44)
#define ROW_H    S(46)

static void clamp_scroll(int scr)
{
    int vis = H - NAV_H - LIST_TOP, mx = g_contentH[scr] - vis;
    if (mx < 0) mx = 0;
    if (g_scroll[scr] > mx) g_scroll[scr] = mx;
    if (g_scroll[scr] < 0) g_scroll[scr] = 0;
}

static void list_clip(int on)
{
    if (on) {
        HRGN r = CreateRectRgn(0, LIST_TOP, W, H - NAV_H);
        SelectClipRgn(g_dc, r);
        DeleteObject(r);
    } else SelectClipRgn(g_dc, NULL);
}

static int row_visible(int y, int h) { return y + h > LIST_TOP && y < H - NAV_H; }

static void hit_row(int x, int y, int w, int h, int id, int arg)
{
    /* 목록 칸 안에 보이는 부분만 */
    int t = y < LIST_TOP ? LIST_TOP : y, b = y + h > H - NAV_H ? H - NAV_H : y + h;
    if (b > t) hit_add(x, t, w, b - t, id, arg);
}

static void paint_all_apps(void)
{
    int i, y0 = LIST_TOP - g_scroll[SCR_ALL];
    wchar_t t[48];
    if (g_addMode && g_addFolder) {
        int fi = folder_find(g_addFolder);
        _snwprintf(t, 48, L"'%s'에 넣을 앱", fi >= 0 ? g_fav[fi].name : L"폴더");
    } else if (g_addMode) wcscpy(t, L"홈에 넣을 앱 고르기");
    else _snwprintf(t, 48, L"전체 앱 (%d)", g_allN);
    g_contentH[SCR_ALL] = g_allN * ROW_H + S(8);
    list_clip(1);
    for (i = 0; i < g_allN; i++) {
        int y = y0 + i * ROW_H, fi = fav_find(g_all[i].key), inFav = fi >= 0;
        if (g_addMode && g_addFolder) inFav = fi >= 0 && g_fav[fi].infolder == g_addFolder;
        if (!row_visible(y, ROW_H)) continue;
        if (pressed(H_ROW, i)) fill(0, y, W, ROW_H, C_PRESS);
        if (g_keyMode && g_focus == i && !g_menu.on) frame(S(2), y + S(1), W - S(4), ROW_H - S(2), S(6), S(2), C_FOCUS);
        draw_app_badge(&g_all[i], S(10), y + (ROW_H - S(36)) / 2, S(36));
        text(fBold, C_TEXT, S(56), y, W - S(56) - S(70), ROW_H, g_all[i].name, 0);
        if (g_addMode) {
            int bx = W - S(44), by = y + (ROW_H - S(28)) / 2;
            if (inFav) { circle(bx + S(14), by + S(14), S(13), C_ACCENT); glyph_check(bx + S(14), by + S(14), C_TEXT); }
            else { frame(bx, by, S(28), S(28), S(14), S(2), C_DIM); glyph_plus(bx + S(14), by + S(14), S(6), C_SUB); }
        } else if (inFav) {
            rrect(W - S(52), y + (ROW_H - S(20)) / 2, S(40), S(20), S(10), C_CARD);
            text(fSmall, C_SUB, W - S(52), y + (ROW_H - S(20)) / 2, S(40), S(20), L"홈", 1);
        }
        fill(S(56), y + ROW_H - 1, W - S(56), 1, C_SEP);
        hit_row(0, y, W, ROW_H, H_ROW, i);
    }
    if (g_allN == 0) text(fNorm, C_SUB, 0, LIST_TOP + S(40), W, S(30), L"시작 메뉴에 프로그램이 없어요", 1);
    list_clip(0);
    paint_title(t, g_addMode ? L"다 했음" : NULL);
    if (!g_addMode)
        text(fSmall, C_DIM, S(150), 0, W - S(160), S(44), L"꾹 누르면 홈에 추가", 2);
}

static void paint_running(void)
{
    int i, y0 = LIST_TOP - g_scroll[SCR_RUN], y;
    MEMORYSTATUS ms;
    wchar_t mem[64];
    memset(&ms, 0, sizeof(ms));
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatus(&ms);
    _snwprintf(mem, 64, L"남은 메모리 %luMB / %luMB", (unsigned long)(ms.dwAvailPhys >> 20), (unsigned long)(ms.dwTotalPhys >> 20));
    list_clip(1);
    y = y0 + S(6);
    text(fNorm, C_SUB, S(14), y, W - S(28), S(24), mem, 0);
    {
        int used = ms.dwTotalPhys ? (int)((ms.dwTotalPhys - ms.dwAvailPhys) / (ms.dwTotalPhys / 100 + 1)) : 0;
        if (used > 100) used = 100;
        rrect(S(14), y + S(26), W - S(28), S(6), S(3), C_CARD);
        rrect(S(14), y + S(26), (W - S(28)) * used / 100, S(6), S(3), used > 85 ? C_BAD : used > 70 ? C_WARN : C_OK);
    }
    y += S(42);
    for (i = 0; i < g_runN; i++, y += ROW_H) {
        if (!row_visible(y, ROW_H)) continue;
        if (pressed(H_ROW, i)) fill(0, y, W, ROW_H, C_PRESS);
        if (g_keyMode && g_focus == i && !g_menu.on) frame(S(2), y + S(1), W - S(4), ROW_H - S(2), S(6), S(2), C_FOCUS);
        {
            App tmp;
            memset(&tmp, 0, sizeof(tmp));
            wcscpy(tmp.name, g_run[i].title);
            tmp.iconTried = 1;
            draw_app_badge(&tmp, S(10), y + (ROW_H - S(34)) / 2, S(34));
        }
        text(fBold, C_TEXT, S(54), y, W - S(54) - S(54), ROW_H, g_run[i].title, 0);
        if (pressed(H_CLOSE, i)) circle(W - S(28), y + ROW_H / 2, S(16), C_PRESS);
        else circle(W - S(28), y + ROW_H / 2, S(16), C_CARD);
        glyph_x(W - S(28), y + ROW_H / 2, C_TEXT);
        fill(S(54), y + ROW_H - 1, W - S(54), 1, C_SEP);
        hit_row(0, y, W - S(52), ROW_H, H_ROW, i);
        hit_row(W - S(52), y, S(52), ROW_H, H_CLOSE, i);
    }
    if (g_runN == 0) { text(fNorm, C_SUB, 0, y + S(10), W, S(30), L"켜져 있는 앱이 없어요", 1); y += S(50); }
    else {
        y += S(10);
        if (row_visible(y, S(42))) {
            rrect(S(14), y, W - S(28), S(42), S(10), pressed(H_CLOSEALL, 0) ? C_PRESS : C_ACCENT);
            text(fBold, C_TEXT, S(14), y, W - S(28), S(42), L"모두 닫기", 1);
            hit_row(S(14), y, W - S(28), S(42), H_CLOSEALL, 0);
        }
        y += S(52);
    }
    g_contentH[SCR_RUN] = y - y0;
    list_clip(0);
    paint_title(L"실행 중인 앱", NULL);
}

/* ------------------------------------------------------------------ */
/* 배경화면                                                             */
/* ------------------------------------------------------------------ */
static const struct { const wchar_t *name; COLORREF a, b; } PRESET[] = {
    { L"없음", RGB(12, 12, 14), RGB(12, 12, 14) },
    { L"밤하늘", RGB(22, 34, 84), RGB(8, 8, 24) },
    { L"노을", RGB(236, 112, 72), RGB(52, 24, 70) },
    { L"숲", RGB(40, 110, 70), RGB(6, 24, 18) },
    { L"바다", RGB(30, 130, 190), RGB(6, 24, 60) },
    { L"보라", RGB(140, 70, 200), RGB(26, 10, 56) },
    { L"분홍", RGB(230, 110, 150), RGB(70, 24, 60) },
    { L"모래", RGB(200, 160, 110), RGB(60, 44, 30) },
    { L"회색", RGB(80, 84, 94), RGB(16, 16, 20) },
};
#define N_PRESET ((int)(sizeof(PRESET) / sizeof(PRESET[0])))
static int g_wallW, g_wallH;

/* 사진 목록 */
#define MAX_PIC 300
static wchar_t (*g_pic)[MAX_PATH];
static int g_picN;

static DWORD *new_dib(int w, int h, HBITMAP *out)
{
    BITMAPINFO bi;
    void *bits = NULL;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = h;          /* 아래에서 위로 쌓이는 보통 DIB */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    *out = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    return *out ? (DWORD *)bits : NULL;
}

/* 사진을 화면 크기로 (가운데 맞춰 꽉 채움, 상자 평균으로 줄임) */
static int load_photo(DWORD *bits, int w, int h, const wchar_t *path, int *err)
{
    HANDLE f;
    DWORD sz, rd = 0;
    unsigned char *buf, *px;
    int iw, ih, comp, sx0, sy0, sw, sh, x, y;
    *err = 1;
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    sz = GetFileSize(f, NULL);
    if (sz == 0xFFFFFFFF || sz < 16 || sz > 12 * 1024 * 1024) { CloseHandle(f); return 0; }
    buf = (unsigned char *)malloc(sz);
    if (!buf) { CloseHandle(f); *err = 3; return 0; }
    ReadFile(f, buf, sz, &rd, NULL);
    CloseHandle(f);
    if (!stbi_info_from_memory(buf, (int)rd, &iw, &ih, &comp)) { free(buf); return 0; }
    if ((double)iw * ih > 4200000.0) { free(buf); *err = 2; return 0; }   /* 420만 화소까지 */
    px = stbi_load_from_memory(buf, (int)rd, &iw, &ih, &comp, 3);
    free(buf);
    if (!px) { *err = 3; return 0; }
    if ((double)iw * h > (double)ih * w) { sh = ih; sw = (int)((double)ih * w / h); }
    else { sw = iw; sh = (int)((double)iw * h / w); }
    if (sw < 1) sw = 1;
    if (sh < 1) sh = 1;
    sx0 = (iw - sw) / 2; sy0 = (ih - sh) / 2;
    for (y = 0; y < h; y++) {
        DWORD *row = DIBROW(bits, w, h, y);
        int y0 = sy0 + (int)((double)y * sh / h), y1 = sy0 + (int)((double)(y + 1) * sh / h), ys;
        if (y1 <= y0) y1 = y0 + 1;
        if (y1 > ih) y1 = ih;
        ys = (y1 - y0) / 4 + 1;
        for (x = 0; x < w; x++) {
            int x0 = sx0 + (int)((double)x * sw / w), x1 = sx0 + (int)((double)(x + 1) * sw / w), xs, xx, yy;
            unsigned r = 0, g = 0, b = 0, n = 0;
            if (x1 <= x0) x1 = x0 + 1;
            if (x1 > iw) x1 = iw;
            xs = (x1 - x0) / 4 + 1;
            for (yy = y0; yy < y1; yy += ys)
                for (xx = x0; xx < x1; xx += xs) {
                    const unsigned char *p = px + ((size_t)yy * iw + xx) * 3;
                    r += p[0]; g += p[1]; b += p[2]; n++;
                }
            if (!n) n = 1;
            row[x] = ((r / n) << 16) | ((g / n) << 8) | (b / n);
        }
    }
    stbi_image_free(px);
    *err = 0;
    return 1;
}

static void build_wall(void)
{
    DWORD *bits;
    int x, y, f;
    static const int dimF[3] = { 256, 176, 112 };
    if (g_wall) { DeleteObject(g_wall); g_wall = NULL; }
    g_wallW = W; g_wallH = H;
    if (W <= 0 || H <= 0 || g_set.wallType == 0) return;
    if (g_set.wallType != WALL_PHOTO && (g_set.wallType < 0 || g_set.wallType >= N_PRESET)) return;
    bits = new_dib(W, H, &g_wall);
    if (!bits) { g_wall = NULL; return; }
    if (g_set.wallType == WALL_PHOTO) {
        int err;
        if (!load_photo(bits, W, H, g_set.wallPath, &err)) {
            DeleteObject(g_wall); g_wall = NULL;
            toast(err == 2 ? L"사진이 너무 커요 (420만 화소 이하로 줄여 주세요)" :
                  err == 3 ? L"메모리가 모자라 사진을 못 열었어요" : L"사진을 열 수 없어요");
            return;
        }
    } else {
        COLORREF a = PRESET[g_set.wallType].a, b = PRESET[g_set.wallType].b;
        for (y = 0; y < H; y++) {
            DWORD *row = DIBROW(bits, W, H, y);
            for (x = 0; x < W; x++) {
                /* 위→아래 + 살짝 대각선 그라데이션 */
                int t = (y * 220 / H) + (x * 36 / W);
                int r = GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t / 256;
                int g = GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t / 256;
                int bl = GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t / 256;
                row[x] = (r << 16) | (g << 8) | bl;
            }
        }
    }
    f = dimF[g_set.wallDim % 3];
    if (f != 256) {
        for (y = 0; y < W * H; y++) {
            DWORD v = bits[y];
            bits[y] = ((((v >> 16) & 255) * f >> 8) << 16) | ((((v >> 8) & 255) * f >> 8) << 8) | (((v & 255) * f) >> 8);
        }
    }
}

static int is_pic(const wchar_t *n)
{
    return ends_with(n, L".jpg") || ends_with(n, L".jpeg") || ends_with(n, L".png") || ends_with(n, L".bmp");
}

static void scan_pics_dir(const wchar_t *dir, int depth)
{
    wchar_t pat[MAX_PATH], full[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    _snwprintf(pat, MAX_PATH, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (g_picN >= MAX_PIC) break;
        if (fd.cFileName[0] == L'.') continue;
        _snwprintf(full, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            /* 프로그램·에뮬 폴더는 건너뜀 (게임 그림이 많음) */
            if (depth < 3 && _wcsicmp(fd.cFileName, L"Program Files") && _wcsnicmp(fd.cFileName, L"M480", 4) &&
                _wcsicmp(fd.cFileName, L"AbyssLabyrinth") && _wcsicmp(fd.cFileName, L"Windows"))
                scan_pics_dir(full, depth + 1);
        } else if (is_pic(fd.cFileName) && fd.nFileSizeLow > 1024) {
            wcscpy(g_pic[g_picN++], full);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static int cmp_pic(const void *a, const void *b)
{
    return _wcsicmp(base_name((const wchar_t *)a), base_name((const wchar_t *)b));
}

static void scan_pics(void)
{
    static const wchar_t *roots[] = { L"\\My Documents", L"\\Storage Card", L"\\SD Card", L"\\Storage Card2", L"\\SDMMC", NULL };
    int i;
    if (!g_pic) g_pic = (wchar_t (*)[MAX_PATH])malloc(sizeof(*g_pic) * MAX_PIC);
    g_picN = 0;
    if (!g_pic) return;
    for (i = 0; roots[i]; i++) if (dir_exists(roots[i])) scan_pics_dir(roots[i], 0);
#ifdef PREVIEW_W
    if (g_picN == 0) {
        wcscpy(g_pic[0], L"\\My Documents\\My Pictures\\바다.jpg");
        wcscpy(g_pic[1], L"\\Storage Card\\DCIM\\100SSCAM\\SAM_0012.JPG");
        g_picN = 2;
    }
#endif
    qsort(g_pic, g_picN, sizeof(*g_pic), cmp_pic);
}

static void set_wall(int type, const wchar_t *path)
{
    int oldT = g_set.wallType;
    wchar_t oldP[MAX_PATH];
    wcscpy(oldP, g_set.wallPath);
    g_set.wallType = type;
    if (path) wcsncpy(g_set.wallPath, path, MAX_PATH - 1);
    if (type == WALL_PHOTO) {
        toast(L"사진을 불러오는 중…");
        InvalidateRect(g_hwnd, NULL, FALSE);
        UpdateWindow(g_hwnd);
    }
    build_wall();
    if (type == WALL_PHOTO && !g_wall) {          /* 실패: 원래대로 */
        g_set.wallType = oldT;
        wcscpy(g_set.wallPath, oldP);
        {
            wchar_t keep[80];
            wcscpy(keep, g_toast);
            build_wall();
            toast(keep);
        }
    } else if (type == WALL_PHOTO) toast(L"배경화면을 바꿨어요");
    save_settings();
    redraw();
}

static void paint_wallpick(void)
{
    int i, y0 = LIST_TOP - g_scroll[SCR_WALL], y = y0, sw, sh = S(52);
    static const wchar_t *dimName[3] = { L"그대로", L"조금 어둡게", L"많이 어둡게" };
    wchar_t t[48];
    list_clip(1);
    /* 어둡게 */
    if (row_visible(y, ROW_H)) {
        if (pressed(H_WDIM, 0)) fill(0, y, W, ROW_H, C_PRESS);
        text(fBold, C_TEXT, S(14), y, W, ROW_H, L"글자 잘 보이게", 0);
        text(fNorm, C_SUB, W - S(150), y, S(120), ROW_H, dimName[g_set.wallDim % 3], 2);
        glyph_chev(W - S(18), y + ROW_H / 2, C_DIM);
        hit_row(0, y, W, ROW_H, H_WDIM, 0);
    }
    y += ROW_H;
    text(fSmall, C_ACCENT, S(14), y + S(4), W, S(18), L"기본 배경", 0);
    y += S(24);
    sw = (W - S(28) - S(16)) / 3;
    for (i = 0; i < N_PRESET; i++) {
        int x = S(14) + (i % 3) * (sw + S(8)), yy = y + (i / 3) * (sh + S(8));
        int sel = g_set.wallType == i;
        if (!row_visible(yy, sh)) continue;
        {
            /* 견본: 위·아래 색 두 칸 */
            int k;
            for (k = 0; k < 6; k++) {
                COLORREF a = PRESET[i].a, b = PRESET[i].b;
                COLORREF c = RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * k / 5,
                                 GetGValue(a) + (GetGValue(b) - GetGValue(a)) * k / 5,
                                 GetBValue(a) + (GetBValue(b) - GetBValue(a)) * k / 5);
                fill(x, yy + k * sh / 6, sw, sh / 6 + 1, c);
            }
            if (i == 0) frame(x, yy, sw, sh, S(2), 1, C_DIM);
        }
        g_shadow = 1;
        text(fBold, C_TEXT, x, yy, sw, sh, PRESET[i].name, 1);
        g_shadow = 0;
        if (sel) frame(x - S(2), yy - S(2), sw + S(4), sh + S(4), S(4), S(3), C_ACCENT);
        else if (pressed(H_WPRESET, i)) frame(x - S(2), yy - S(2), sw + S(4), sh + S(4), S(4), S(3), C_TEXT);
        hit_row(x, yy, sw, sh, H_WPRESET, i);
    }
    y += ((N_PRESET + 2) / 3) * (sh + S(8));
    _snwprintf(t, 48, L"내 사진 (%d장)", g_picN);
    text(fSmall, C_ACCENT, S(14), y + S(4), W, S(18), t, 0);
    y += S(24);
    if (g_picN == 0) {
        text(fNorm, C_SUB, S(14), y, W - S(28), S(22), L"JPG·PNG 사진을 My Documents나", 0);
        text(fNorm, C_SUB, S(14), y + S(20), W - S(28), S(22), L"메모리카드에 넣으면 여기 나와요", 0);
        y += S(50);
    }
    for (i = 0; i < g_picN; i++, y += ROW_H) {
        int sel = g_set.wallType == WALL_PHOTO && _wcsicmp(g_set.wallPath, g_pic[i]) == 0;
        wchar_t folder[MAX_PATH], *sl;
        if (!row_visible(y, ROW_H)) continue;
        if (pressed(H_WPIC, i)) fill(0, y, W, ROW_H, C_PRESS);
        wcscpy(folder, g_pic[i]);
        sl = wcsrchr(folder, L'\\');
        if (sl) *sl = 0;
        text(fBold, C_TEXT, S(14), y + S(4), W - S(60), S(20), base_name(g_pic[i]), 0);
        text(fSmall, C_SUB, S(14), y + S(24), W - S(60), S(18), folder[0] ? folder : L"\\", 0);
        if (sel) { circle(W - S(28), y + ROW_H / 2, S(12), C_ACCENT); glyph_check(W - S(28), y + ROW_H / 2, C_TEXT); }
        fill(S(14), y + ROW_H - 1, W - S(28), 1, C_SEP);
        hit_row(0, y, W, ROW_H, H_WPIC, i);
    }
    y += S(16);
    g_contentH[SCR_WALL] = y - y0;
    list_clip(0);
    paint_title(L"배경화면", NULL);
}

/* 설정 항목 */
enum { O_RUN, O_VOL, O_OFF, O_WALL, O_GRID, O_ALPHA, O_BLOCK, O_TODAY, O_AUTO, O_RESET, O_RESCAN, O_QUIT, O_N };

static void paint_settings(void)
{
    int i, y = LIST_TOP - g_scroll[SCR_SET] + S(6);
    int y0 = LIST_TOP - g_scroll[SCR_SET];
    static const wchar_t *gridName[4] = { L"보통 (3×3)", L"작게 (4×3)", L"크게 (3×2)", L"4×4" };
    list_clip(1);
    for (i = 0; i < O_N; i++) {
        int h = (i == O_VOL) ? S(60) : ROW_H;
        if (i == O_WALL || i == O_RESET) {   /* 묶음 제목 */
            text(fSmall, C_ACCENT, S(14), y + S(4), W, S(18), i == O_WALL ? L"홈 화면" : L"관리", 0);
            y += S(24);
        }
        if (!row_visible(y, h)) { y += h; continue; }
        if (g_keyMode && g_focus == i && !g_menu.on) frame(S(2), y + S(1), W - S(4), h - S(2), S(6), S(2), C_FOCUS);
        if (i == O_VOL) {
            int bx = S(64), bw = W - S(64) - S(64), k;
            text(fBold, C_TEXT, S(14), y + S(2), W, S(20), L"소리 크기", 0);
            if (pressed(H_VOLDN, 0)) circle(S(34), y + S(38), S(17), C_PRESS); else circle(S(34), y + S(38), S(17), C_CARD);
            fill(S(34) - S(6), y + S(37), S(13), S(2) + 1, C_TEXT);
            if (pressed(H_VOLUP, 0)) circle(W - S(34), y + S(38), S(17), C_PRESS); else circle(W - S(34), y + S(38), S(17), C_CARD);
            glyph_plus(W - S(34), y + S(38), S(6), C_TEXT);
            for (k = 0; k < 10; k++) {
                int sw = bw / 10;
                rrect(bx + k * sw + S(1), y + S(31), sw - S(3), S(14), S(3), k < g_vol ? C_ACCENT : C_CARD);
            }
            hit_row(0, y + S(18), S(64), S(42), H_VOLDN, 0);
            hit_row(W - S(64), y + S(18), S(64), S(42), H_VOLUP, 0);
        } else {
            const wchar_t *lab = L"", *val = NULL;
            int sw = -1;
            switch (i) {
            case O_RUN: {
                static wchar_t rl[40];
                _snwprintf(rl, 40, L"실행 중인 앱 (%d개)", g_runN);
                lab = rl; val = L"보기";
                break;
            }
            case O_OFF:   lab = L"화면 끄기 (잠자기)"; break;
            case O_TODAY: lab = L"오늘 화면 대신 M480 홈"; sw = g_set.replaceToday; break;
            case O_AUTO:  lab = L"켤 때 자동으로 시작"; sw = autostart_on(); break;
            case O_GRID:  lab = L"아이콘 크기"; val = gridName[g_set.grid % 4]; break;
            case O_WALL:  lab = L"배경화면"; val = g_set.wallType == WALL_PHOTO ? base_name(g_set.wallPath) :
                                 (g_set.wallType >= 0 && g_set.wallType < N_PRESET) ? PRESET[g_set.wallType].name : L"없음"; break;
            case O_ALPHA: lab = L"아이콘·단추 투명도"; val = OPA_NAME[g_set.opacity % 5]; break;
            case O_BLOCK: lab = L"모든 앱 블럭 색"; val = L"고르기"; break;
            case O_RESET: lab = L"홈 앱 처음 상태로"; break;
            case O_RESCAN:lab = L"앱 목록 다시 읽기"; break;
            case O_QUIT:  lab = L"M480 홈 끝내기"; break;
            }
            if (pressed(H_OPT, i)) fill(0, y, W, h, C_PRESS);
            if (i == O_OFF) circle(S(26), y + h / 2, S(5), C_SUB);
            text(fBold, i == O_QUIT ? C_BAD : C_TEXT, i == O_OFF ? S(40) : S(14), y, W - S(140), h, lab, 0);
            if (sw >= 0) {
                int tx = W - S(62), ty = y + (h - S(26)) / 2;
                rrect(tx, ty, S(48), S(26), S(13), sw ? C_ACCENT : C_DIM);
                circle(sw ? tx + S(35) : tx + S(13), ty + S(13), S(10), C_TEXT);
            } else if (val) {
                text(fNorm, C_SUB, W - S(140), y, S(110), h, val, 2);
                glyph_chev(W - S(18), y + h / 2, C_DIM);
            }
            fill(S(14), y + h - 1, W - S(28), 1, C_SEP);
            hit_row(0, y, W, h, H_OPT, i);
        }
        y += h;
    }
    text(fSmall, C_DIM, 0, y + S(6), W, S(20), L"M480 홈 " APP_VER, 1);
    y += S(32);
    g_contentH[SCR_SET] = y - y0;
    list_clip(0);
    paint_title(L"설정", NULL);
}

/* 블럭 색·아이콘 바꾸기 화면 (g_editIdx < 0 이면 모든 앱 색) */
static void paint_edit(void)
{
    App *a = (g_editIdx >= 0 && g_editIdx < g_favN) ? &g_fav[g_editIdx] : NULL;
    int y0 = LIST_TOP - g_scroll[SCR_EDIT], y = y0, i, cols = 5, cw, ch, gap = S(6);
    cw = (W - S(28) - gap * (cols - 1)) / cols;
    list_clip(1);
    /* 미리보기 */
    if (a) {
        int bs = S(56), px = (W - bs) / 2, py = y + S(10);
        if (row_visible(py, bs)) {
            if (g_wall) {
                HDC wdc = CreateCompatibleDC(g_dc);
                HBITMAP ow = (HBITMAP)SelectObject(wdc, g_wall);
                BitBlt(g_dc, px - S(30), py - S(6), bs + S(60), bs + S(12), wdc, px - S(30), py - S(6), SRCCOPY);
                SelectObject(wdc, ow);
                DeleteDC(wdc);
            }
            draw_app_badge_a(a, px, py, bs, OPA[g_set.opacity % 5]);
        }
        y += S(76);
    }
    /* 블럭 색 */
    text(fSmall, C_ACCENT, S(14), y + S(4), W, S(18), a ? L"블럭 색" : L"모든 앱 블럭 색 (누르면 바로 적용)", 0);
    y += S(24);
    ch = S(34);
    for (i = 0; i <= N_BLOCK; i++) {
        int x = S(14) + (i % cols) * (cw + gap), yy = y + (i / cols) * (ch + gap);
        int sel = a ? a->color == i : 0;
        if (!row_visible(yy, ch)) continue;
        if (i == 0) {
            int k;
            for (k = 0; k < 4; k++) fill(x + k * cw / 4, yy, cw / 4 + 1, ch, PAL[k * 2]);
            g_shadow = 1;
            text(fBold, C_TEXT, x, yy, cw, ch, L"자동", 1);
            g_shadow = 0;
        } else {
            rrect(x, yy, cw, ch, S(6), BLOCK[i - 1].c);
            text(fSmall, is_light(BLOCK[i - 1].c) ? RGB(30, 30, 34) : C_TEXT, x, yy, cw, ch, BLOCK[i - 1].name, 1);
        }
        if (sel) frame(x - S(2), yy - S(2), cw + S(4), ch + S(4), S(7), S(3), C_ACCENT);
        else if (pressed(H_ECOLOR, i)) frame(x - S(2), yy - S(2), cw + S(4), ch + S(4), S(7), S(3), C_TEXT);
        hit_row(x, yy, cw, ch, H_ECOLOR, i);
    }
    y += ((N_BLOCK + cols) / cols) * (ch + gap) + S(4);
    if (a && !a->fid && !a->wid) {
        /* 이 색을 모든 앱에 */
        if (row_visible(y, S(36))) {
            rrect(S(14), y, W - S(28), S(36), S(8), pressed(H_EALL, 0) ? C_PRESS : C_CARD);
            text(fBold, C_TEXT, S(14), y, W - S(28), S(36), L"이 색을 모든 앱에 적용", 1);
            hit_row(S(14), y, W - S(28), S(36), H_EALL, 0);
        }
        y += S(46);
        /* 아이콘 */
        text(fSmall, C_ACCENT, S(14), y + S(4), W, S(18), L"아이콘", 0);
        y += S(24);
        ch = S(52);
        for (i = 0; i < G_N + 1; i++) {
            /* 0: 자동, 1: 원래 아이콘, 2..: 내장 그림 1.. */
            int x = S(14) + (i % cols) * (cw + gap), yy = y + (i / cols) * (ch + gap);
            int val = i == 0 ? 0 : i == 1 ? -1 : i - 1, sel = a->glyph == val;
            if (!row_visible(yy, ch)) continue;
            rrect(x, yy, cw, ch, S(8), C_CARD);
            if (i == 0) text(fBold, C_TEXT, x, yy, cw, ch, L"자동", 1);
            else if (i == 1) {
                HICON ic = app_icon(a);
                if (ic) DrawIconEx(g_dc, x + (cw - S(32)) / 2, yy + S(4), ic, S(32), S(32), 0, NULL, DI_NORMAL);
                text(fSmall, C_SUB, x, yy + ch - S(16), cw, S(14), ic ? L"원래" : L"원래(없음)", 1);
            } else {
                int gs = S(36);
                draw_glyph(val, x + (cw - gs) / 2, yy, gs, C_TEXT);
                text(fSmall, C_SUB, x, yy + ch - S(16), cw, S(14), GLYPH_NAME[val], 1);
            }
            if (sel) frame(x - S(2), yy - S(2), cw + S(4), ch + S(4), S(9), S(3), C_ACCENT);
            else if (pressed(H_EGLYPH, i)) frame(x - S(2), yy - S(2), cw + S(4), ch + S(4), S(9), S(3), C_TEXT);
            hit_row(x, yy, cw, ch, H_EGLYPH, i);
        }
        y += ((G_N + 1 + cols - 1) / cols) * (ch + gap);
    }
    y += S(12);
    g_contentH[SCR_EDIT] = y - y0;
    list_clip(0);
    paint_title(a ? a->name : L"모든 앱 블럭 색", NULL);
}

/* ---- 스크롤 단추 (▲▼): 오른쪽 아래, 반투명. right = 단추 오른쪽 끝, top~bottom 안에 ---- */
#define SB_BS S(38)
static void sb_arrow(int cx, int cy, int up, COLORREF c)
{
    POINT p[3];
    int s = SB_BS / 5;
    p[0].x = cx - s - S(2); p[0].y = up ? cy + s / 2 + S(1) : cy - s / 2 - S(1);
    p[1].x = cx + s + S(2); p[1].y = p[0].y;
    p[2].x = cx;            p[2].y = up ? cy - s : cy + s;
    poly(p, 3, c);
}
static void sb_buttons(int right, int top, int bottom, int canUp, int canDn)
{
    int x = right - SB_BS, yd = bottom - SB_BS, yu = yd - SB_BS - S(8), r = SB_BS / 2;
    if (yu < top) return;                       /* 자리가 모자라면 안 그림 */
    ablend(x, yu, SB_BS, SB_BS, r, g_sbdrag == 1 ? C_PRESS : RGB(20, 20, 24), g_sbdrag == 1 ? 230 : 150);
    frame(x, yu, SB_BS, SB_BS, r, 1, RGB(120, 120, 130));
    sb_arrow(x + r, yu + r, 1, canUp ? C_TEXT : RGB(90, 90, 98));
    ablend(x, yd, SB_BS, SB_BS, r, g_sbdrag == 2 ? C_PRESS : RGB(20, 20, 24), g_sbdrag == 2 ? 230 : 150);
    frame(x, yd, SB_BS, SB_BS, r, 1, RGB(120, 120, 130));
    sb_arrow(x + r, yd + r, 0, canDn ? C_TEXT : RGB(90, 90, 98));
    hit_add(x - S(6), yu - S(4), SB_BS + S(12), SB_BS + S(6), H_SBUP, 0);
    hit_add(x - S(6), yd - S(2), SB_BS + S(12), SB_BS + S(6), H_SBDN, 0);
}
/* 목록 화면에서: 내용이 화면보다 길 때만 */
static void sb_list_buttons(void)
{
    int vis = H - NAV_H - LIST_TOP, mx = g_contentH[g_scr] - vis;
    if (g_scr == SCR_HOME || mx <= 0) return;
    sb_buttons(W - S(8), LIST_TOP + S(4), H - NAV_H - S(8), g_scroll[g_scr] > 0, g_scroll[g_scr] < mx);
}
/* 한 번 누를 때 한 화면만큼 (조금 겹치게) */
static void sb_step(int dir)
{
    if (g_scr == SCR_HOME && g_folderOpen >= 0) {
        g_fscroll += dir * (g_fpage > 0 ? g_fpage : S(64));
        if (g_fscroll > g_fmax) g_fscroll = g_fmax;
        if (g_fscroll < 0) g_fscroll = 0;
    } else {
        int vis = H - NAV_H - LIST_TOP, step = vis - ROW_H;
        if (step < ROW_H) step = ROW_H;
        g_scroll[g_scr] += dir * step;
        clamp_scroll(g_scr);
    }
    redraw();
}

/* ---- 열린 폴더 ---- */
#define FCOLS 3
static void paint_folder(void)
{
    App *f;
    int list[MAX_FAV], n, i, x0 = S(10), y0 = S(26), w = W - S(20), h, gy, gh, cw, ch = S(64), rows, vis, bw, by;
    if (g_folderOpen < 0 || g_folderOpen >= g_favN || !g_fav[g_folderOpen].fid) { g_folderOpen = -1; return; }
    f = &g_fav[g_folderOpen];
    n = folder_list(f->fid, list, MAX_FAV);
    h = H - NAV_H - S(6) - y0;
    g_modalHit0 = g_hitN;
    /* 뒤 어둡게 (누르면 닫힘) */
    ablend(0, 0, W, H, 0, RGB(0, 0, 0), 120);
    hit_add(0, 0, W, H, H_FBG, 0);
    ablend(x0, y0, w, h, S(14), RGB(34, 34, 40), 235);
    /* 제목 (누르면 이름 바꾸기) */
    if (pressed(H_FNAME, 0)) rrect(x0 + S(6), y0 + S(4), w - S(56), S(34), S(8), C_PRESS);
    text(fHead, C_TEXT, x0 + S(14), y0 + S(4), w - S(70), S(34), f->name, 0);
    hit_add(x0, y0, w - S(48), S(42), H_FNAME, 0);
    if (pressed(H_FCLOSE, 0)) circle(x0 + w - S(24), y0 + S(21), S(15), C_PRESS);
    glyph_x(x0 + w - S(24), y0 + S(21), C_TEXT);
    hit_add(x0 + w - S(48), y0, S(48), S(42), H_FCLOSE, 0);
    /* 앱 칸 */
    gy = y0 + S(44);
    bw = S(36);
    gh = h - S(44) - bw - S(14);
    rows = (n + FCOLS - 1) / FCOLS;
    vis = rows * ch - gh;
    if (vis < 0) vis = 0;
    cw = (w - S(12) - (vis > 0 ? S(44) : 0)) / FCOLS;   /* 스크롤 단추 자리 비움 */
    if (g_fscroll > vis) g_fscroll = vis;
    if (g_fscroll < 0) g_fscroll = 0;
    {
        HRGN rg = CreateRectRgn(x0, gy, x0 + w, gy + gh);
        SelectClipRgn(g_dc, rg);
        DeleteObject(rg);
    }
    for (i = 0; i < n; i++) {
        int cx = x0 + S(6) + (i % FCOLS) * cw, cy = gy + (i / FCOLS) * ch - g_fscroll, b = S(40);
        App *a = &g_fav[list[i]];
        if (cy + ch <= gy || cy >= gy + gh) continue;
        if (pressed(H_FAPP, list[i])) rrect(cx + S(2), cy, cw - S(4), ch - S(2), S(8), C_PRESS);
        draw_app_badge_a(a, cx + (cw - b) / 2, cy + S(4), b, 255);
        text(fSmall, C_TEXT, cx + S(2), cy + S(4) + b + S(1), cw - S(4), S(16), a->name, 1);
        {
            int t = cy < gy ? gy : cy, bt = cy + ch > gy + gh ? gy + gh : cy + ch;
            if (bt > t) hit_add(cx, t, cw, bt - t, H_FAPP, list[i]);
        }
    }
    if (n == 0) {
        text(fNorm, C_SUB, x0, gy + S(20), w, S(22), L"비어 있는 폴더예요", 1);
        text(fSmall, C_SUB, x0, gy + S(44), w, S(20), L"'앱 넣기'를 누르거나 홈에서 앱을 끌어 놓기", 1);
    }
    SelectClipRgn(g_dc, NULL);
    g_fmax = vis; g_fpage = gh - ch / 2 > ch ? (gh / ch) * ch : ch;
    if (vis > 0) {   /* 스크롤 표시 + ▲▼ 단추 */
        int th = gh * gh / (rows * ch), ty = gy + (gh - th) * g_fscroll / vis;
        rrect(x0 + w - S(5), ty, S(3), th, S(1), C_DIM);
        sb_buttons(x0 + w - S(8), gy + S(2), gy + gh - S(2), g_fscroll > 0, g_fscroll < vis);
    }
    /* 아래 단추 */
    by = y0 + h - bw - S(8);
    {
        static const wchar_t *lab[3] = { L"앱 넣기", L"이름 바꾸기", L"폴더 지우기" };
        int id[3] = { H_FADD, H_FNAME, H_FDEL }, k, bx, bwid = (w - S(12) - S(12)) / 3;
        for (k = 0; k < 3; k++) {
            bx = x0 + S(6) + k * (bwid + S(6));
            rrect(bx, by, bwid, bw, S(8), pressed(id[k], 1) ? C_PRESS : k == 0 ? C_ACCENT : RGB(54, 54, 62));
            text(fBold, k == 2 ? RGB(255, 150, 140) : C_TEXT, bx, by, bwid, bw, lab[k], 1);
            hit_add(bx, by, bwid, bw, id[k], 1);
        }
    }
}

/* ---- 폴더 이름 고르기 ---- */
static const wchar_t *FOLDER_NAMES[] = { L"게임", L"인터넷", L"음악·영상", L"만화·사진", L"도구", L"설정", L"통신", L"기타" };
#define N_FNAMES 8
static void paint_namepick(void)
{
    int x0 = S(16), w = W - S(32), y0, h, i, cw = (w - S(30)) / 2, ch = S(34);
    if (g_namePick < 0 || g_namePick >= g_favN) { g_namePick = -1; return; }
    g_modalHit0 = g_hitN;
    ablend(0, 0, W, H, 0, RGB(0, 0, 0), 130);
    hit_add(0, 0, W, H, H_NBG, 0);
    if (g_editWnd) {
        /* 직접 입력: 위쪽에 입력 칸 (아래는 키보드) */
        y0 = S(8); h = S(118);
        rrect(x0, y0, w, h, S(12), RGB(40, 40, 46));
        text(fHead, C_TEXT, x0 + S(12), y0 + S(2), w - S(24), S(30), L"폴더 이름 입력", 0);
        /* 입력 칸 자리 (S(36)~S(70)) 는 EDIT 창이 그림 */
        {
            int bwid = (w - S(36)) / 2, by = y0 + S(76);
            rrect(x0 + S(12), by, bwid, S(34), S(8), pressed(H_NOK, 0) ? C_PRESS : C_ACCENT);
            text(fBold, C_TEXT, x0 + S(12), by, bwid, S(34), L"확인", 1);
            hit_add(x0 + S(12), by, bwid, S(34), H_NOK, 0);
            rrect(x0 + S(24) + bwid, by, bwid, S(34), S(8), pressed(H_NCANCEL, 0) ? C_PRESS : RGB(60, 60, 68));
            text(fBold, C_TEXT, x0 + S(24) + bwid, by, bwid, S(34), L"취소", 1);
            hit_add(x0 + S(24) + bwid, by, bwid, S(34), H_NCANCEL, 0);
        }
        return;
    }
    h = S(40) + ((N_FNAMES + 1) / 2) * (ch + S(6)) + ch + S(16);
    y0 = (H - h) / 2;
    if (y0 < S(4)) y0 = S(4);
    rrect(x0, y0, w, h, S(12), RGB(40, 40, 46));
    text(fHead, C_TEXT, x0 + S(14), y0, w - S(28), S(40), L"폴더 이름 고르기", 0);
    for (i = 0; i < N_FNAMES; i++) {
        int x = x0 + S(10) + (i % 2) * (cw + S(10)), y = y0 + S(40) + (i / 2) * (ch + S(6));
        int sel = wcscmp(g_fav[g_namePick].name, FOLDER_NAMES[i]) == 0;
        rrect(x, y, cw, ch, S(8), pressed(H_NPRESET, i) ? C_PRESS : sel ? C_ACCENT : RGB(56, 56, 64));
        text(fBold, C_TEXT, x, y, cw, ch, FOLDER_NAMES[i], 1);
        hit_add(x, y, cw, ch, H_NPRESET, i);
    }
    {
        int y = y0 + S(40) + ((N_FNAMES + 1) / 2) * (ch + S(6));
        rrect(x0 + S(10), y, w - S(20), ch, S(8), pressed(H_NINPUT, 0) ? C_PRESS : RGB(56, 56, 64));
        text(fBold, C_TEXT, x0 + S(10), y, w - S(20), ch, L"직접 입력 (키보드)", 1);
        hit_add(x0 + S(10), y, w - S(20), ch, H_NINPUT, 0);
    }
}

/* ---- 데이터 사용량 화면 ---- */
static void paint_datause(void)
{
    int y0 = LIST_TOP - g_scroll[SCR_DATA], y = y0 + S(6), i, order[16], n, bw = (W - S(28) - S(8)) / 2;
    DWORD other, tot, mx = 1;
    wchar_t a1[24], l[64];
    list_clip(1);
    /* 오늘 / 이번 달 */
    for (i = 0; i < 2; i++) {
        int x = S(14) + i * (bw + S(8));
        rrect(x, y, bw, S(32), S(16), pressed(H_DMODE, i) ? C_PRESS : g_dMode == i ? C_ACCENT : C_CARD);
        text(fBold, C_TEXT, x, y, bw, S(32), i ? L"이번 달" : L"오늘", 1);
        hit_row(x, y, bw, S(32), H_DMODE, i);
    }
    y += S(42);
    tot = data_sum(g_dMode, order, &n, &other);
    fmt_kb(a1, 24, tot);
    _snwprintf(l, 64, L"%s 받은 데이터", g_dMode ? L"이번 달" : L"오늘");
    text(fNorm, C_SUB, S(14), y, W - S(28), S(18), l, 0);
    text(fClock, C_TEXT, S(14), y + S(16), W - S(28), S(40), a1, 0);
    y += S(62);
    for (i = 0; i < n; i++) { DWORD v = g_dMode ? g_dapp[order[i]].month : g_dapp[order[i]].today; if (v > mx) mx = v; }
    if (other > mx) mx = other;
    for (i = 0; i <= n; i++) {
        DWORD v;
        const wchar_t *nm;
        if (i < n) { nm = g_dapp[order[i]].name; v = g_dMode ? g_dapp[order[i]].month : g_dapp[order[i]].today; }
        else { if (!other) break; nm = L"기타 (다른 앱·통신)"; v = other; }
        if (row_visible(y, S(44))) {
            fmt_kb(a1, 24, v);
            text(fBold, C_TEXT, S(14), y + S(2), W - S(110), S(20), nm, 0);
            text(fBold, C_TEXT, W - S(100), y + S(2), S(86), S(20), a1, 2);
            bar(S(14), y + S(26), W - S(28), S(8), (int)((unsigned long long)v * 100 / mx), i < n ? C_ACCENT : C_DIM);
        }
        y += S(44);
    }
    if (n == 0 && !other) { text(fNorm, C_SUB, S(14), y, W - S(28), S(20), L"아직 기록이 없어요", 0); y += S(30); }
    y += S(6);
    text(fSmall, C_DIM, S(14), y, W - S(28), S(16), L"앱별: M480 웹·유튜브·만화가 직접 센 양", 0);
    text(fSmall, C_DIM, S(14), y + S(16), W - S(28), S(16), L"전체: M480 홈이 켜져 있는 동안 Wi-Fi로 받은 양", 0);
    text(fSmall, C_DIM, S(14), y + S(32), W - S(28), S(16), L"기타 = 전체 - 앱별 합 (다른 앱, 통신 부가분)", 0);
    y += S(56);
    g_contentH[SCR_DATA] = y - y0;
    list_clip(0);
    paint_title(L"데이터 사용량", NULL);
}

static void paint_menu(void)
{
    int i, w = W - S(40), rh = S(42), hh = g_menu.hint ? S(18) : 0, h, x = S(20), y;
    if (g_menu.n > 0 && S(44) + hh + g_menu.n * rh + S(16) > H) rh = (H - S(44) - hh - S(16)) / g_menu.n;   /* 많으면 줄 높이 줄임 */
    h = S(44) + hh + g_menu.n * rh + S(8);
    y = (H - h) / 2;
    /* 뒤를 어둡게 */
    if (g_bits) ablend(0, 0, W, H, 0, RGB(0, 0, 0), 130);
    else for (i = 0; i < H; i += 2) fill(0, i, W, 1, RGB(0, 0, 0));
    hit_add(0, 0, W, H, H_MENU_BG, 0);
    rrect(x, y, w, h, S(12), RGB(40, 40, 46));
    text(fHead, C_TEXT, x + S(14), y, w - S(28), S(40), g_menu.title, 0);
    if (g_menu.hint) text(fSmall, C_SUB, x + S(14), y + S(34), w - S(28), S(18), g_menu.hint, 0);
    for (i = 0; i < g_menu.n; i++) {
        int ry = y + S(44) + hh + i * rh;
        int isCancel = g_menu.act[i] == M_CANCEL;
        if (pressed(H_MENU, i)) rrect(x + S(6), ry, w - S(12), rh - S(4), S(8), C_PRESS);
        else if (g_keyMode && g_focus == i) frame(x + S(6), ry, w - S(12), rh - S(4), S(8), S(2), C_FOCUS);
        text(fBold, isCancel ? C_SUB : (g_menu.act[i] == M_FAV_REMOVE || g_menu.act[i] == M_ALL_REMOVE || g_menu.act[i] == M_RUN_CLOSE) ? C_ACCENT : C_TEXT,
             x + S(20), ry, w - S(40), rh - S(4), g_menu.label[i], 0);
        hit_add(x, ry, w, rh, H_MENU, i);
    }
}

static void paint_toast(void)
{
    int w, h = S(34), y;
    if (!g_toast[0] || GetTickCount() > g_toastUntil) return;
    w = W - S(24);
    y = H - NAV_H - h - S(20);
    rrect(S(12), y, w, h, S(17), RGB(60, 60, 68));
    text(fNorm, C_TEXT, S(24), y, w - S(24), h, g_toast, 1);
}

static void paint_all(HDC hdc)
{
    HDC mdc = CreateCompatibleDC(hdc);
    HBITMAP bm = NULL, ob;
    int fullW = W, strip = 0;
    g_bits = new_dib(W, H, &bm);
    if (!bm) { bm = CreateCompatibleBitmap(hdc, W, H); g_bits = NULL; }
    g_bufW = W; g_bufH = H;
    ob = (HBITMAP)SelectObject(mdc, bm);
    g_dc = mdc;
    g_hitN = 0;
    SetBkMode(mdc, TRANSPARENT);
    fill(0, 0, W, H, C_BG);
    if (g_scr == SCR_HOME && g_wall) {
        HDC wdc = CreateCompatibleDC(hdc);
        HBITMAP ow = (HBITMAP)SelectObject(wdc, g_wall);
        BitBlt(mdc, 0, 0, W, H, wdc, 0, 0, SRCCOPY);
        SelectObject(wdc, ow);
        DeleteDC(wdc);
    }
    /* 목록이 화면보다 길면 오른쪽에 스크롤 단추 자리를 비워 두고 좁게 그림 */
    if (g_scr != SCR_HOME && g_contentH[g_scr] > H - NAV_H - LIST_TOP) strip = S(48);
    W = fullW - strip;
    switch (g_scr) {
    case SCR_HOME: paint_header(); paint_home(); break;
    case SCR_ALL:  paint_all_apps(); break;
    case SCR_RUN:  paint_running(); break;
    case SCR_SET:  paint_settings(); break;
    case SCR_WALL: paint_wallpick(); break;
    case SCR_EDIT: paint_edit(); break;
    case SCR_DATA: paint_datause(); break;
    }
    W = fullW;
    if (strip) fill(W - strip, S(44) - 1, strip, 1, C_SEP);
    if ((g_scr != SCR_HOME && g_contentH[g_scr] > H - NAV_H - LIST_TOP) != (strip > 0)) redraw();   /* 길이가 바뀌었으면 한 번 더 */
    g_modalHit0 = -1;
    if (!g_menu.on && g_namePick < 0) sb_list_buttons();
    if (g_scr == SCR_HOME && g_folderOpen >= 0) paint_folder();
    if (g_namePick >= 0) paint_namepick();
    paint_toast();
    if (g_menu.on) paint_menu();
    BitBlt(hdc, 0, 0, W, H, mdc, 0, 0, SRCCOPY);
    SelectObject(mdc, ob);
    DeleteObject(bm);
    DeleteDC(mdc);
    g_bits = NULL;
}

/* ------------------------------------------------------------------ */
/* 동작                                                                 */
/* ------------------------------------------------------------------ */
/* ---- 폴더 이름 직접 입력 (EDIT 칸 + 화면 키보드) ---- */
typedef BOOL (WINAPI *PFN_SipShow)(DWORD);
static void sip_panel(int on)
{
    static PFN_SipShow pSip;
    static int tried;
    if (!tried) {
        HMODULE h = LoadLibraryW(L"coredll.dll");
        tried = 1;
        if (h) pSip = (PFN_SipShow)GetProcAddressW(h, L"SipShowIM");
    }
    if (pSip) pSip(on ? 1 : 0);
}
static void name_input_end(int ok)
{
    if (!g_editWnd) return;
    if (ok && g_namePick >= 0 && g_namePick < g_favN) {
        wchar_t t[64], *a = t, *e;
        GetWindowTextW(g_editWnd, t, 64);
        t[63] = 0;
        while (*a == L' ') a++;
        e = a + wcslen(a);
        while (e > a && e[-1] == L' ') *--e = 0;
        if (*a) { wcsncpy(g_fav[g_namePick].name, a, 31); g_fav[g_namePick].name[31] = 0; save_settings(); }
    }
    DestroyWindow(g_editWnd);
    g_editWnd = NULL;
    sip_panel(0);
    SetFocus(g_hwnd);
    if (ok) g_namePick = -1;
    redraw();
}
static void name_input_start(void)
{
    if (g_editWnd || g_namePick < 0) return;
    g_editWnd = CreateWindowW(L"EDIT", g_fav[g_namePick].name, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                              S(28), S(46), W - S(56), S(30), g_hwnd, (HMENU)101, g_inst, NULL);
    if (!g_editWnd) return;
    SendMessageW(g_editWnd, WM_SETFONT, (WPARAM)fHead, TRUE);
    SendMessageW(g_editWnd, EM_SETSEL, 0, -1);
    SetFocus(g_editWnd);
    sip_panel(1);
    redraw();
}

static void go(int scr)
{
    name_input_end(0);
    g_folderOpen = -1;
    g_namePick = -1;
    if (scr == SCR_ALL && g_scr != SCR_ALL) scan_all();
    if (scr == SCR_RUN) scan_running();
    if (scr == SCR_SET) read_volume();
    if (scr == SCR_WALL) scan_pics();
    if (scr == SCR_DATA) read_data();
    if (scr != g_scr) { g_scroll[scr] = 0; g_focus = -1; }
    if (scr != SCR_ALL) g_addMode = 0;
    g_scr = scr;
    g_menu.on = 0;
    g_swipeX = 0;
    g_lift = -1; g_dragging = 0;
    redraw();
}

static void menu_open(const wchar_t *title, int target)
{
    memset(&g_menu, 0, sizeof(g_menu));
    g_menu.on = 1;
    g_menu.target = target;
    wcsncpy(g_menu.title, title, 63);
    g_focus = 0;
}
static void menu_item(int act, const wchar_t *label)
{
    if (g_menu.n >= 8) return;
    g_menu.arg[g_menu.n] = 0;
    g_menu.act[g_menu.n] = act;
    g_menu.label[g_menu.n] = label;
    g_menu.n++;
}

static void long_press(int id, int arg)
{
    if (id == H_QWIFI || id == H_QBT) {
        if (id == H_QWIFI) open_wifi_settings(); else open_bt_settings();
        t_down = 0;
        ReleaseCapture();
        redraw();
        return;
    }
    if (id == H_ADDTILE) {
        g_lift = LIFT_ADD;
        g_dragging = 0;
        g_liftX = g_dx = t_lx; g_liftY = g_dy = t_ly;
        g_hover = -1;
        MessageBeep(MB_OK);
        redraw();
        return;
    }
    if (id == H_TILE && arg < g_favN) {
        /* 들어 올림: 이대로 끌면 옮기기, 그냥 떼면 메뉴 */
        g_lift = arg;
        g_dragging = 0;
        g_liftX = g_dx = t_lx; g_liftY = g_dy = t_ly;
        g_hover = -1;
        MessageBeep(MB_OK);
        redraw();
        return;
    } else if (id == H_FAPP && arg < g_favN) {
        menu_open(g_fav[arg].name, arg);
        menu_item(M_FOLDER_OUT, L"폴더에서 꺼내기 (홈으로)");
        menu_item(M_FAV_EDIT, L"블럭 색·아이콘 바꾸기");
        menu_item(M_FAV_REMOVE, L"홈에서 빼기");
        menu_item(M_CANCEL, L"닫기");
    } else if (id == H_ROW && g_scr == SCR_ALL && arg < g_allN) {
        menu_open(g_all[arg].name, arg);
        if (fav_find(g_all[arg].key) >= 0) menu_item(M_ALL_REMOVE, L"홈에서 빼기");
        else menu_item(M_ALL_ADD, L"홈에 추가");
        menu_item(M_CANCEL, L"취소");
    } else if (id == H_ROW && g_scr == SCR_RUN && arg < g_runN) {
        menu_open(g_run[arg].title, arg);
        menu_item(M_RUN_CLOSE, L"닫기");
        menu_item(M_CANCEL, L"취소");
    } else return;
    t_down = 0;
    redraw();
}

static void menu_do(int i)
{
    int t = g_menu.target, act;
    wchar_t m[96];
    if (i < 0 || i >= g_menu.n) return;
    act = g_menu.act[i];
    g_menu.on = 0;
    g_focus = -1;
    switch (act) {
    case M_FAV_EDIT: g_editIdx = t; go(SCR_EDIT); return;
    case M_FOLDER_NEW: {
        int fi;
        if (t < 0 || t >= g_favN || g_fav[t].fid) break;
        fi = folder_new(g_fav[t].pos);
        if (fi < 0) { toast(L"더 만들 수 없어요"); break; }
        folder_put(t, g_fav[fi].fid);
        save_settings();
        g_folderOpen = fi; g_fscroll = 0;
        g_namePick = fi;
        break;
    }
    case M_FOLDER_PUT: {
        int fi = folder_find(g_menu.arg[i]);
        if (fi < 0 || t < 0 || t >= g_favN) break;
        folder_put(t, g_menu.arg[i]);
        save_settings();
        _snwprintf(m, 96, L"'%s' 폴더에 넣었어요", g_fav[fi].name);
        toast(m);
        break;
    }
    case M_FOLDER_OUT: {
        int keep = g_folderOpen;
        folder_take_out(t);
        save_settings();
        g_folderOpen = keep;
        toast(L"홈 빈칸으로 꺼냈어요");
        break;
    }
    case M_FOLDER_OPEN: g_folderOpen = t; g_fscroll = 0; break;
    case M_FOLDER_NAME: g_namePick = t; break;
    case M_FOLDER_DEL:
        if (t < 0 || t >= g_favN) break;
        {
            static wchar_t q[80];
            _snwprintf(q, 80, L"'%s' 폴더를 지울까요?", g_fav[t].name);
            menu_open(q, t);
            g_menu.hint = L"안에 든 앱은 지워지지 않고 홈 빈칸으로 나와요";
            menu_item(M_FOLDER_DELOK, L"폴더 지우기");
            menu_item(M_CANCEL, L"취소");
            redraw();
            return;
        }
    case M_FOLDER_DELOK:
        if (t < 0 || t >= g_favN || !g_fav[t].fid) break;
        _snwprintf(m, 96, L"'%s' 폴더를 지웠어요", g_fav[t].name);
        fav_remove(t);
        g_folderOpen = -1;
        save_settings();
        toast(m);
        break;
    case M_ADD_WIDGET: {
        static wchar_t lab[W_N][40];
        int k;
        menu_open(L"위젯 넣기", 0);
        g_menu.hint = L"넣은 뒤 꾹 눌렀다 떼면 크기(작게·보통·크게)를 바꿀 수 있어요";
        for (k = 1; k < W_N; k++) {
            _snwprintf(lab[k], 40, has_widget(k) ? L"%s (이미 있음)" : L"%s", WIDGET_NAME[k]);
            menu_item(M_WIDGET_PICK, lab[k]);
            g_menu.arg[g_menu.n - 1] = k;
        }
        menu_item(M_CANCEL, L"닫기");
        redraw();
        return;
    }
    case M_WIDGET_SIZE:
        if (t >= 0 && t < g_favN && g_fav[t].wid) {
            widget_resize(t, g_menu.arg[i]);
            g_page = g_fav[t].pos / per_page();
            save_settings();
        }
        break;
    case M_WIDGET_PICK: {
        int w = widget_add(g_menu.arg[i]);
        if (w == -2) toast(L"이미 홈에 있어요");
        else if (w < 0) toast(L"더 넣을 수 없어요");
        else {
            g_page = g_fav[w].pos / per_page();
            read_music(); read_power2(); read_storage();
            save_settings();
            _snwprintf(m, 96, L"%s 위젯을 넣었어요", g_fav[w].name);
            toast(m);
        }
        break;
    }
    case M_ADD_APPS:
        g_addFrom = t; g_addFolder = 0;
        scan_all(); g_scroll[SCR_ALL] = 0; g_scr = SCR_ALL; g_addMode = 1; g_focus = -1;
        break;
    case M_ADD_FOLDER: {
        int fi = folder_new(t), p;
        if (fi < 0) { toast(L"더 만들 수 없어요"); break; }
        p = t + 1;
        while (fav_at(p) >= 0) p++;
        g_set.addPos = p;                  /* '앱 추가' 칸은 다음 빈칸으로 */
        save_settings();
        g_folderOpen = fi; g_fscroll = 0;
        g_namePick = fi;
        break;
    }
    case M_FAV_REMOVE:
        if (t < 0 || t >= g_favN) break;
        _snwprintf(m, 96, L"%s 을(를) 홈에서 뺐어요", g_fav[t].name);
        fav_remove(t); save_settings(); toast(m);
        break;
    case M_ALL_ADD:
        g_addFrom = 0;
        fav_add(&g_all[t]); save_settings();
        _snwprintf(m, 96, L"%s 을(를) 홈에 넣었어요", g_all[t].name); toast(m);
        break;
    case M_ALL_REMOVE:
        fav_remove(fav_find(g_all[t].key)); save_settings();
        _snwprintf(m, 96, L"%s 을(를) 홈에서 뺐어요", g_all[t].name); toast(m);
        break;
    case M_RUN_CLOSE: run_close(t); break;
    case M_WIFI_TOGGLE: wifi_set(g_wifi != 1); break;
    case M_WIFI_SET: open_wifi_settings(); break;
    case M_BT_TOGGLE: bt_set(g_bt != 1); break;
    case M_BT_SET: open_bt_settings(); break;
    }
    redraw();
}

static void option_do(int i)
{
    switch (i) {
    case O_RUN: go(SCR_RUN); return;
    case O_OFF: screen_off(); break;
    case O_TODAY: g_set.replaceToday = !g_set.replaceToday; save_settings(); break;
    case O_AUTO: autostart_set(!autostart_on()); break;
    case O_GRID: {
        int og = g_set.grid;
        g_set.grid = (g_set.grid + 1) % 4;
        regrid(og, g_set.grid);
        g_page = 0;
        save_settings();
        break;
    }
    case O_WALL: go(SCR_WALL); return;
    case O_ALPHA: g_set.opacity = (g_set.opacity + 1) % 5; save_settings(); break;
    case O_BLOCK: g_editIdx = -1; go(SCR_EDIT); return;
    case O_RESET:
        scan_all(); fav_defaults(); g_set.addPos = -1; save_settings(); g_page = 0;
        toast(L"홈을 처음 상태로 되돌렸어요");
        break;
    case O_RESCAN: {
        int k;
        wchar_t m[64];
        scan_all();
        for (k = 0; k < g_favN; k++) app_free_icon(&g_fav[k]);
        _snwprintf(m, 64, L"앱 %d개를 찾았어요", g_allN);
        toast(m);
        break;
    }
    case O_QUIT: DestroyWindow(g_hwnd); return;
    }
    redraw();
}

static void activate(int id, int arg)
{
    switch (id) {
    case H_TILE:
        if (arg < g_favN) {
            if (g_fav[arg].fid) { g_folderOpen = arg; g_fscroll = 0; redraw(); }
            else if (g_fav[arg].wid) widget_tap(arg);
            else launch(&g_fav[arg]);
        }
        break;
    case H_WBTN: widget_button_do(arg / 8, arg % 8); break;
    case H_DMODE: g_dMode = arg; redraw(); break;
    case H_ADDTILE:
        menu_open(L"앱 추가", arg);
        menu_item(M_ADD_APPS, L"앱 넣기");
        menu_item(M_ADD_WIDGET, L"위젯 넣기 (음악·배터리 등)");
        menu_item(M_ADD_FOLDER, L"새 폴더 만들기");
        menu_item(M_CANCEL, L"닫기");
        redraw();
        break;
    case H_EMPTY: break;
    case H_FBG: case H_FCLOSE: g_folderOpen = -1; redraw(); break;
    case H_FAPP:
        if (arg < g_favN) { App *a = &g_fav[arg]; g_folderOpen = -1; launch(a); }
        break;
    case H_FADD:
        if (g_folderOpen >= 0) {
            g_addFolder = g_fav[g_folderOpen].fid;
            g_folderOpen = -1;
            scan_all(); g_scroll[SCR_ALL] = 0; g_scr = SCR_ALL; g_addMode = 1; g_focus = -1;
            redraw();
        }
        break;
    case H_FNAME: if (g_folderOpen >= 0) { g_namePick = g_folderOpen; redraw(); } break;
    case H_FDEL:
        if (g_folderOpen >= 0) {
            g_menu.on = 1; g_menu.n = 1; g_menu.act[0] = M_FOLDER_DEL; g_menu.target = g_folderOpen;
            menu_do(0);
        }
        break;
    case H_NPRESET:
        if (g_namePick >= 0 && arg < N_FNAMES) {
            wcscpy(g_fav[g_namePick].name, FOLDER_NAMES[arg]);
            save_settings();
            g_namePick = -1;
            redraw();
        }
        break;
    case H_NINPUT: name_input_start(); break;
    case H_NOK: name_input_end(1); break;
    case H_NCANCEL: name_input_end(0); g_namePick = -1; redraw(); break;
    case H_NBG: if (!g_editWnd) { g_namePick = -1; redraw(); } break;
    case H_NAV_ALL: go(g_scr == SCR_ALL ? SCR_HOME : SCR_ALL); break;
    case H_NAV_RUN: go(g_scr == SCR_RUN ? SCR_HOME : SCR_RUN); break;
    case H_NAV_SET: go(g_scr == SCR_SET ? SCR_HOME : SCR_SET); break;
    case H_BACK: case H_DONE: {
        int back = g_scr == SCR_ALL && g_addMode ? g_addFolder : 0;
        go(g_scr == SCR_WALL || (g_scr == SCR_EDIT && g_editIdx < 0) ? SCR_SET : SCR_HOME);
        g_addFolder = 0;
        if (back) { g_folderOpen = folder_find(back); g_fscroll = 0; redraw(); }   /* 넣던 폴더 다시 열기 */
        break;
    }
    case H_ECOLOR:
        if (g_editIdx >= 0 && g_editIdx < g_favN) g_fav[g_editIdx].color = arg;
        else {
            int k;
            for (k = 0; k < g_favN; k++) g_fav[k].color = arg;
            toast(arg ? L"모든 앱 블럭 색을 바꿨어요" : L"모든 앱 블럭 색을 자동으로 했어요");
        }
        save_settings();
        redraw();
        break;
    case H_EALL:
        if (g_editIdx >= 0 && g_editIdx < g_favN) {
            int k, c = g_fav[g_editIdx].color;
            for (k = 0; k < g_favN; k++) g_fav[k].color = c;
            save_settings();
            toast(L"모든 앱에 같은 색을 적용했어요");
            redraw();
        }
        break;
    case H_EGLYPH:
        if (g_editIdx >= 0 && g_editIdx < g_favN) {
            g_fav[g_editIdx].glyph = arg == 0 ? 0 : arg == 1 ? -1 : arg - 1;
            save_settings();
            redraw();
        }
        break;
    case H_ROW:
        if (g_scr == SCR_ALL && arg < g_allN) {
            if (g_addMode) {
                int f = fav_find(g_all[arg].key);
                if (g_addFolder) {
                    if (f >= 0 && g_fav[f].infolder == g_addFolder) fav_remove(f);
                    else if (f >= 0 && !g_fav[f].fid) folder_put(f, g_addFolder);
                    else if (fav_add(&g_all[arg])) folder_put(g_favN - 1, g_addFolder);
                } else {
                    if (f >= 0) fav_remove(f); else fav_add(&g_all[arg]);
                }
                save_settings();
                redraw();
            } else launch(&g_all[arg]);
        } else if (g_scr == SCR_RUN) run_switch(arg);
        break;
    case H_CLOSE: run_close(arg); break;
    case H_CLOSEALL: {
        int i;
        for (i = 0; i < g_runN; i++) if (g_run[i].h) PostMessageW(g_run[i].h, WM_CLOSE, 0, 0);
        g_runN = 0;
        toast(L"모든 앱을 닫았어요");
        SetTimer(g_hwnd, 5, 1200, NULL);
        redraw();
        break;
    }
    case H_VOLDN: set_volume(g_vol - 1); break;
    case H_VOLUP: set_volume(g_vol + 1); break;
    case H_OPT: option_do(arg); break;
    case H_MENU: menu_do(arg); break;
    case H_MENU_BG: g_menu.on = 0; redraw(); break;
    case H_DOT: g_page = arg; redraw(); break;
    case H_QWIFI: radio_read(); quick_menu(0); break;
    case H_QBT: radio_read(); quick_menu(1); break;
    case H_WDIM: g_set.wallDim = (g_set.wallDim + 1) % 3; build_wall(); save_settings(); redraw(); break;
    case H_WPRESET: set_wall(arg, NULL); break;
    case H_WPIC: if (arg < g_picN) set_wall(WALL_PHOTO, g_pic[arg]); break;
    }
}

/* ------------------------------------------------------------------ */
/* 터치                                                                 */
/* ------------------------------------------------------------------ */
static int hit_test(int x, int y)
{
    int i;
    /* 나중에 그린 것이 위 (메뉴가 맨 위) */
    for (i = g_hitN - 1; i >= 0; i--) {
        RECT *r = &g_hit[i].r;
        if (x >= r->left && x < r->right && y >= r->top && y < r->bottom) {
            if (g_menu.on && g_hit[i].id != H_MENU && g_hit[i].id != H_MENU_BG) continue;
            if (!g_menu.on && g_modalHit0 >= 0 && i < g_modalHit0) continue;   /* 폴더·이름 창 아래는 막음 */
            return i;
        }
    }
    return -1;
}

static int scrollable(void) { return g_scr == SCR_ALL || g_scr == SCR_RUN || g_scr == SCR_SET || g_scr == SCR_WALL || g_scr == SCR_EDIT || g_scr == SCR_DATA; }

static void on_down(int x, int y)
{
    KillTimer(g_hwnd, 2);
    t_down = 1; t_moved = 0; t_long = 0;
    t_x0 = t_lx = x; t_y0 = t_ly = y;
    t_lt = GetTickCount();
    t_vel = 0;
    t_scroll0 = (g_scr == SCR_HOME && g_folderOpen >= 0) ? g_fscroll : g_scroll[g_scr];
    t_hit = hit_test(x, y);
    g_keyMode = 0;
    SetCapture(g_hwnd);
    if (t_hit >= 0 && (g_hit[t_hit].id == H_SBUP || g_hit[t_hit].id == H_SBDN)) {
        g_sbdrag = g_hit[t_hit].id == H_SBUP ? 1 : 2;
        sb_step(g_sbdrag == 1 ? -1 : 1);
        SetTimer(g_hwnd, 12, 450, NULL);         /* 누르고 있으면 계속 */
        return;
    }
    if (t_hit >= 0) {
        int id = g_hit[t_hit].id;
        if (id == H_TILE || id == H_ROW || id == H_QWIFI || id == H_QBT || id == H_ADDTILE || id == H_FAPP) SetTimer(g_hwnd, 3, 550, NULL);
    }
    redraw();
}

static int pos_from_xy(int x, int y)
{
    int c, r;
    if (g_gW <= 0 || g_gH <= 0) return -1;
    if (y < g_gTop || y >= g_gTop + g_gH * g_gRows || y >= H - NAV_H) return -1;
    c = (x - S(4)) / g_gW;
    if (c < 0) c = 0;
    if (c >= g_gCols) c = g_gCols - 1;
    r = (y - g_gTop) / g_gH;
    return g_page * g_gCols * g_gRows + r * g_gCols + c;
}

static void fav_drop(void)
{
    int to = pos_from_xy(g_dx, g_dy), o, from;
    if (g_lift == LIFT_ADD) {
        if (to < 0) return;
        from = add_pos();
        o = fav_at(to);
        if (o >= 0 && g_fav[o].wid) { toast(L"위젯 줄에는 놓을 수 없어요"); return; }
        if (o >= 0) g_fav[o].pos = from;   /* 그 자리 앱은 '앱 추가'가 있던 자리로 */
        g_set.addPos = to;
        save_settings();
        return;
    }
    if (to < 0 || g_lift < 0 || g_lift >= g_favN) return;
    from = g_fav[g_lift].pos;
    if (g_fav[g_lift].wid) {                 /* 위젯: 놓은 자리로, 그 자리에 있던 것들은 빈칸으로 */
        int c = g_gCols, sp = wspan_of(&g_fav[g_lift]), start, k, moved[16], nm = 0;
        start = to - (to % c + sp > c ? to % c + sp - c : 0);
        if (start == from) return;
        for (k = 0; k < sp; k++) {
            int q = fav_at(start + k), j, dup = 0;
            if (q < 0 || q == g_lift) continue;
            for (j = 0; j < nm; j++) if (moved[j] == q) dup = 1;
            if (!dup && nm < 16) moved[nm++] = q;
        }
        for (k = 0; k < nm; k++) g_fav[moved[k]].pos = -6000 - k;     /* 잠깐 뺌 */
        if (g_set.addPos >= start && g_set.addPos < start + sp) g_set.addPos = -1;
        g_fav[g_lift].pos = start;
        for (k = 0; k < nm; k++) {                                     /* 위젯이 있던 곳부터 빈자리 찾기 */
            int q = moved[k];
            if (g_fav[q].wid) g_fav[q].pos = find_run(wspan_of(&g_fav[q]), from - from % c, q);
            else {
                int p = from;
                while (fav_at(p) >= 0 || p == g_set.addPos) p++;
                g_fav[q].pos = p;
            }
        }
        save_settings();
        return;
    }
    if (to == from) return;
    o = fav_at(to);
    if (o >= 0 && g_fav[o].wid) { toast(L"위젯 줄에는 놓을 수 없어요"); return; }
    if (o >= 0 && g_fav[o].fid && !g_fav[g_lift].fid) {   /* 앱을 폴더 위에 놓으면 폴더에 넣기 */
        wchar_t m[96];
        folder_put(g_lift, g_fav[o].fid);
        _snwprintf(m, 96, L"'%s' 폴더에 넣었어요", g_fav[o].name);
        toast(m);
        save_settings();
        return;
    }
    if (o >= 0) g_fav[o].pos = from;      /* 다른 아이콘이 있으면 자리 바꾸기 */
    g_fav[g_lift].pos = to;
    save_settings();
}

static void on_move(int x, int y)
{
    int dx, dy;
    DWORD now;
    if (!t_down) return;
    if (g_sbdrag) return;
    if (g_lift >= 0) {                     /* 들어 올린 아이콘 끌기 */
        int mx = x - g_liftX, my = y - g_liftY;
        if (!g_dragging && (mx > S(8) || mx < -S(8) || my > S(8) || my < -S(8))) g_dragging = 1;
        if (g_dragging) {
            g_dx = x; g_dy = y;
            g_hover = pos_from_xy(x, y);
            if (x < S(18) || x > W - S(18)) SetTimer(g_hwnd, 6, 650, NULL);
            else KillTimer(g_hwnd, 6);
            redraw();
        }
        return;
    }
    dx = x - t_x0; dy = y - t_y0;
    if (!t_moved && (dx > S(10) || dx < -S(10) || dy > S(10) || dy < -S(10)) && !g_menu.on) {
        t_moved = 1;
        KillTimer(g_hwnd, 3);
    }
    if (!t_moved) return;
    now = GetTickCount();
    if (g_namePick >= 0) return;
    if (g_scr == SCR_HOME && g_folderOpen >= 0) {      /* 폴더 안 목록 위아래로 */
        g_fscroll = t_scroll0 - dy;
        t_lx = x; t_ly = y; t_lt = now;
        redraw();
        return;
    }
    if (g_scr == SCR_HOME && t_y0 < H - NAV_H) {
        g_swipeX = dx;
        if (g_page == 0 && g_swipeX > 0) g_swipeX /= 3;
        if (g_page == home_pages() - 1 && g_swipeX < 0) g_swipeX /= 3;
    } else if (scrollable() && t_y0 >= LIST_TOP && t_y0 < H - NAV_H) {
        g_scroll[g_scr] = t_scroll0 - dy;
        clamp_scroll(g_scr);
        if (now != t_lt) t_vel = (t_ly - y) * 1000 / (int)(now - t_lt + 1) / 4 + t_vel / 2;
    }
    t_lx = x; t_ly = y; t_lt = now;
    redraw();
}

static void on_up(int x, int y)
{
    int h = t_hit;
    (void)x; (void)y;
    if (!t_down) return;
    if (g_sbdrag) {
        g_sbdrag = 0;
        KillTimer(g_hwnd, 12);
        ReleaseCapture();
        t_down = 0; t_hit = -1;
        redraw();
        return;
    }
    KillTimer(g_hwnd, 3);
    KillTimer(g_hwnd, 6);
    ReleaseCapture();
    t_down = 0;
    if (g_lift >= 0) {
        int li = g_lift;
        if (li == LIFT_ADD && !g_dragging) {
            g_lift = -1;
            t_hit = -1;
            activate(H_ADDTILE, add_pos());
            return;
        }
        if (g_dragging) {
            fav_drop();
            g_lift = -1; g_dragging = 0; g_hover = -1;
        } else {
            g_lift = -1;
            menu_open(g_fav[li].name, li);
            g_menu.hint = L"꾹 누른 채 끌면 원하는 칸으로 옮겨져요";
            if (g_fav[li].wid) {
                {
                    int sp = g_fav[li].wspan;
                    menu_item(M_WIDGET_SIZE, sp == 1 ? L"크기: 작게 (지금)" : L"크기: 작게 (1칸)");
                    g_menu.arg[g_menu.n - 1] = 1;
                    menu_item(M_WIDGET_SIZE, sp == 2 ? L"크기: 보통 (지금)" : L"크기: 보통 (2칸)");
                    g_menu.arg[g_menu.n - 1] = 2;
                    menu_item(M_WIDGET_SIZE, sp <= 0 ? L"크기: 크게 (지금)" : L"크기: 크게 (한 줄)");
                    g_menu.arg[g_menu.n - 1] = 0;
                }
                menu_item(M_FAV_EDIT, L"위젯 색 바꾸기");
                menu_item(M_FAV_REMOVE, L"위젯 빼기");
            } else if (g_fav[li].fid) {
                menu_item(M_FOLDER_OPEN, L"열기");
                menu_item(M_FOLDER_NAME, L"이름 바꾸기");
                menu_item(M_FAV_EDIT, L"폴더 색 바꾸기");
                menu_item(M_FOLDER_DEL, L"폴더 지우기");
            } else {
                static wchar_t put[3][48];
                int k, np = 0;
                menu_item(M_FOLDER_NEW, L"새 폴더 만들어 넣기");
                for (k = 0; k < g_favN && np < 2; k++)
                    if (g_fav[k].fid) {
                        _snwprintf(put[np], 48, L"'%s' 폴더에 넣기", g_fav[k].name);
                        put[np][47] = 0;
                        menu_item(M_FOLDER_PUT, put[np]);
                        g_menu.arg[g_menu.n - 1] = g_fav[k].fid;
                        np++;
                    }
                menu_item(M_FAV_EDIT, L"블럭 색·아이콘 바꾸기");
                menu_item(M_FAV_REMOVE, L"홈에서 빼기");
            }
            menu_item(M_CANCEL, L"닫기");
        }
        t_hit = -1;
        redraw();
        return;
    }
    if (t_moved) {
        if (g_scr == SCR_HOME) {
            int pages = home_pages();
            if (g_swipeX < -W / 6 && g_page < pages - 1) g_page++;
            else if (g_swipeX > W / 6 && g_page > 0) g_page--;
            g_swipeX = 0;
        } else if (scrollable() && (t_vel > 3 || t_vel < -3)) {
            SetTimer(g_hwnd, 2, 30, NULL);
        }
    } else if (!t_long && h >= 0 && h < g_hitN) {
        int id = g_hit[h].id, arg = g_hit[h].arg;
        t_hit = -1;
        activate(id, arg);
    }
    t_hit = -1;
    redraw();
}

static void on_inertia(void)
{
    g_scroll[g_scr] += t_vel;
    clamp_scroll(g_scr);
    t_vel = t_vel * 9 / 10;
    if (t_vel < 2 && t_vel > -2) KillTimer(g_hwnd, 2);
    redraw();
}

/* ------------------------------------------------------------------ */
/* 키                                                                   */
/* ------------------------------------------------------------------ */
static void list_ensure(int row, int rowTop, int rowH)
{
    int vis = H - NAV_H - LIST_TOP, y = rowTop + row * rowH;
    if (y < g_scroll[g_scr]) g_scroll[g_scr] = y;
    if (y + rowH > g_scroll[g_scr] + vis) g_scroll[g_scr] = y + rowH - vis;
    clamp_scroll(g_scr);
}

static int on_key(WPARAM k)
{
    int cols, rows, n;
    if (k == VK_F1 || k == VK_F2 || k == VK_F3 || k == VK_F4) return 1;   /* 소프트키·통화·종료는 손 뗄 때 (WM_KEYUP) */
    if (k == VK_F6 || k == 0xAF) { set_volume(g_vol + 1); { wchar_t m[24]; _snwprintf(m, 24, L"소리 %d", g_vol); toast(m); } return 1; }
    if (k == VK_F7 || k == 0xAE) { set_volume(g_vol - 1); { wchar_t m[24]; _snwprintf(m, 24, L"소리 %d", g_vol); toast(m); } return 1; }
    if (k == VK_ESCAPE || k == VK_BACK) {
        if (g_menu.on) { g_menu.on = 0; redraw(); return 1; }
        if (g_editWnd) { name_input_end(0); g_namePick = -1; return 1; }
        if (g_namePick >= 0) { g_namePick = -1; redraw(); return 1; }
        if (g_folderOpen >= 0) { g_folderOpen = -1; redraw(); return 1; }
        if (g_scr == SCR_WALL || (g_scr == SCR_EDIT && g_editIdx < 0)) { go(SCR_SET); return 1; }
        if (g_scr != SCR_HOME) { go(SCR_HOME); return 1; }
        return 1;
    }
    if (k != VK_UP && k != VK_DOWN && k != VK_LEFT && k != VK_RIGHT && k != VK_RETURN) return 0;
    if (!g_keyMode) {          /* 첫 키는 선택 표시만 */
        g_keyMode = 1;
        if (g_focus < 0) {
            if (g_menu.on) g_focus = 0;
            else if (g_scr == SCR_HOME) { grid_dims(&cols, &rows); g_focus = g_page * cols * rows; }
            else g_focus = 0;
        }
        redraw();
        if (k != VK_RETURN) return 1;
    }
    if (g_menu.on) {
        if (k == VK_UP && g_focus > 0) g_focus--;
        else if (k == VK_DOWN && g_focus < g_menu.n - 1) g_focus++;
        else if (k == VK_RETURN) menu_do(g_focus);
        redraw();
        return 1;
    }
    switch (g_scr) {
    case SCR_HOME:
        grid_dims(&cols, &rows);
        n = home_pages() * cols * rows;      /* 모든 칸 (빈칸 포함) */
        if (g_focus < 0) g_focus = 0;
        if (k == VK_LEFT && g_focus > 0) g_focus--;
        else if (k == VK_RIGHT && g_focus < n - 1) g_focus++;
        else if (k == VK_UP && g_focus - cols >= 0) g_focus -= cols;
        else if (k == VK_DOWN && g_focus + cols < n) g_focus += cols;
        else if (k == VK_RETURN) {
            int f = fav_at(g_focus);
            if (f >= 0) activate(H_TILE, f);
            else if (g_focus == add_pos()) activate(H_ADDTILE, g_focus);
            return 1;
        }
        g_page = g_focus / (cols * rows);
        break;
    case SCR_ALL:
    case SCR_RUN:
        n = g_scr == SCR_ALL ? g_allN : g_runN;
        if (n == 0) break;
        if (k == VK_UP && g_focus > 0) g_focus--;
        else if (k == VK_DOWN && g_focus < n - 1) g_focus++;
        else if (k == VK_LEFT && g_scr == SCR_RUN) { run_close(g_focus); if (g_focus >= g_runN) g_focus = g_runN - 1; }
        else if (k == VK_RETURN) { activate(H_ROW, g_focus); return 1; }
        if (g_focus >= 0) list_ensure(g_focus, g_scr == SCR_RUN ? S(48) : 0, ROW_H);
        break;
    case SCR_SET:
        if (k == VK_UP && g_focus > 0) g_focus--;
        else if (k == VK_DOWN && g_focus < O_N - 1) g_focus++;
        else if (g_focus == O_VOL && (k == VK_LEFT || k == VK_RIGHT)) set_volume(g_vol + (k == VK_RIGHT ? 1 : -1));
        else if (k == VK_RETURN && g_focus != O_VOL) option_do(g_focus);
        if (g_focus >= 0) list_ensure(g_focus, g_focus * ROW_H + (g_focus >= O_WALL ? S(24) : 0) + (g_focus >= O_RESET ? S(24) : 0), ROW_H + S(14));
        break;
    }
    redraw();
    return 1;
}

/* ------------------------------------------------------------------ */
/* 오늘 화면이 앞에 나오면 M480 홈을 대신 보여 줌                         */
/* ------------------------------------------------------------------ */
static void watch_today(void)
{
    HWND fg;
    wchar_t cls[48];
    if (!g_set.replaceToday) return;
    fg = GetForegroundWindow();
    if (!fg || fg == g_hwnd) return;
    cls[0] = 0;
    GetClassNameW(fg, cls, 48);
    if (wcscmp(cls, L"DesktopExplorerWindow") == 0) {
        g_scr = SCR_HOME;
        g_menu.on = 0;
        g_addMode = 0;
        g_folderOpen = -1;
        SetForegroundWindow(g_hwnd);
        redraw();
    }
}

/* ------------------------------------------------------------------ */
/* 창                                                                   */
/* ------------------------------------------------------------------ */
/* 소프트키 두 개를 M480 홈이 앞에 있을 때만 가져옴 (M480Web과 같은 방법)
   왼쪽(통화 단추 위) = 전체 앱, 오른쪽 = 설정 */
#define HK_SOFT1 0xB001
#define HK_SOFT2 0xB002
#ifndef MOD_KEYUP
#define MOD_KEYUP 0x1000
#endif
typedef BOOL (WINAPI *PFN_Unreg1)(UINT, UINT);
static int g_softOn;
typedef BOOL (WINAPI *PFN_AllKeys)(BOOL);
static DWORD g_softT;       /* 마지막 소프트키 동작 (한 번 누름이 두 번 들어오는 것 막기) */
static void softkeys_grab(int on)
{
#ifndef PREVIEW_W
    /* M480에서 되는 방법 (심연의 미궁·M480Web과 같음): AllKeys(TRUE) 동안 소프트키가 그냥 VK_F1/VK_F2로 옴.
       핫키는 AllKeys가 없는 ROM을 위한 예비. 앞에 나올 때마다 다시 걸어 둠 */
    static PFN_Unreg1 unreg;
    static PFN_AllKeys allkeys;
    static int looked, akOn;
    if (!looked) {
        HMODULE m = LoadLibraryW(L"coredll.dll");
        looked = 1;
        if (m) {
            unreg = (PFN_Unreg1)GetProcAddressW(m, L"UnregisterFunc1");
            allkeys = (PFN_AllKeys)GetProcAddressW(m, L"AllKeys");
        }
    }
    if (allkeys && (on || akOn)) { allkeys(on ? TRUE : FALSE); akOn = on; }
    if (on) {
        if (g_softOn) { UnregisterHotKey(g_hwnd, HK_SOFT1); UnregisterHotKey(g_hwnd, HK_SOFT2); }
        g_softOn = 0;
        if (unreg) { unreg(MOD_KEYUP, VK_F1); unreg(MOD_KEYUP, VK_F2); }
        if (RegisterHotKey(g_hwnd, HK_SOFT1, MOD_KEYUP, VK_F1)) g_softOn |= 1;
        if (RegisterHotKey(g_hwnd, HK_SOFT2, MOD_KEYUP, VK_F2)) g_softOn |= 2;
    } else if (g_softOn) {
        if (g_softOn & 1) UnregisterHotKey(g_hwnd, HK_SOFT1);
        if (g_softOn & 2) UnregisterHotKey(g_hwnd, HK_SOFT2);
        g_softOn = 0;
    }
#else
    (void)on;
#endif
}

/* 소프트키 동작 (손을 뗄 때): 1 왼쪽 = 전체 앱, 2 오른쪽 = 설정 */
static void soft_action(int which)
{
    DWORD now = GetTickCount();
    if (now - g_softT < 300) return;
    g_softT = now;
    if (g_editWnd) return;
    if (g_menu.on) g_menu.on = 0;
    if (which == 1) go(g_scr == SCR_ALL ? SCR_HOME : SCR_ALL);
    else go(g_scr == SCR_SET ? SCR_HOME : SCR_SET);
}

/* 화면 아래 가운데 키보드(가) 단추가 '실행 중' 단추를 가리지 않게: M480 홈이 앞에 있을 때만 숨김 */
static void sip_button(int hide)
{
    HWND sb;
#ifndef PREVIEW_W
    if (pFullScreen) pFullScreen(g_hwnd, hide ? 0x0008 /* SHFS_HIDESIPBUTTON */ : 0x0004 /* SHFS_SHOWSIPBUTTON */);
#endif
    if (hide) {
        sb = FindWindowW(L"MS_SIPBUTTON", NULL);
        if (sb && IsWindowVisible(sb)) { ShowWindow(sb, SW_HIDE); g_sipHidden = sb; }
    } else if (g_sipHidden) {
        if (IsWindow(g_sipHidden)) ShowWindow(g_sipHidden, SW_SHOW);
        g_sipHidden = NULL;
    }
}

static void fit_window(void)
{
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
#ifndef PREVIEW_W
    MoveWindow(g_hwnd, wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top, TRUE);
#endif
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        SetTimer(hwnd, 1, 1000, NULL);
        return 0;
    case WM_SIZE:
        W = LOWORD(lp); H = HIWORD(lp);
        if (W != g_wallW || H != g_wallH) build_wall();
        clamp_scroll(g_scr);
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
    case WM_TIMER:
        if (wp == 1) {
            static int tick;
            SYSTEMTIME st;
            watch_today();
            GetLocalTime(&st);
            if (g_quiet) return 0;
            if (++tick % 10 == 0) {          /* 10초마다 배터리·인터넷·실행 중 (무선은 30초마다) */
                int b = g_batt, c = g_charging, n = g_net, r = g_runN;
                int wf = g_wifi, bt = g_bt;
                read_status();
                sample_net_total();
                if (has_widget(W_DATA) || g_scr == SCR_DATA) read_data();
                if (g_scr == SCR_DATA && GetForegroundWindow() == g_hwnd) redraw();
                if (GetForegroundWindow() == g_hwnd) {
                    if (tick % 30 == 0) radio_read();
                    if (g_scr != SCR_RUN) scan_running();
                }
                if (b != g_batt || c != g_charging || n != g_net || r != g_runN || wf != g_wifi || bt != g_bt) redraw();
                if (g_scr == SCR_HOME && GetForegroundWindow() == g_hwnd) {
                    if (has_widget(W_BATT)) { read_power2(); redraw(); }
                    else if (has_widget(W_MEM) || has_widget(W_DATA)) redraw();
                    if (has_widget(W_STORE) && tick % 30 == 0) { read_storage(); redraw(); }
                }
            }
            /* 음악 위젯: 2초마다 곡·상태 확인 (바뀔 때만 다시 그림, 재생 중 진행 막대는 10초마다) */
            if (tick % 2 == 0 && g_scr == SCR_HOME && GetForegroundWindow() == g_hwnd && has_widget(W_MUSIC)) {
                int os = g_mus.state, orn = g_mus.running;
                wchar_t ot[96];
                wcscpy(ot, g_mus.title);
                read_music();
                if (os != g_mus.state || orn != g_mus.running || wcscmp(ot, g_mus.title) || (g_mus.state == 1 && tick % 10 == 0)) redraw();
            }
            if (st.wMinute != g_lastMin) { g_lastMin = st.wMinute; if (g_scr == SCR_HOME) redraw(); }
        } else if (wp == 2) on_inertia();
        else if (wp == 3) {
            KillTimer(hwnd, 3);
            if (t_down && !t_moved && t_hit >= 0 && t_hit < g_hitN) {
                t_long = 1;
                long_press(g_hit[t_hit].id, g_hit[t_hit].arg);
            }
        } else if (wp == 4) {
            if (GetTickCount() > g_toastUntil) { KillTimer(hwnd, 4); g_toast[0] = 0; redraw(); }
        } else if (wp == 6) {
            if (g_dragging && g_dx < S(18) && g_page > 0) { g_page--; g_hover = pos_from_xy(g_dx, g_dy); redraw(); }
            else if (g_dragging && g_dx > W - S(18) && g_page < home_pages() - 1) { g_page++; g_hover = pos_from_xy(g_dx, g_dy); redraw(); }
            else KillTimer(hwnd, 6);
        } else if (wp == 12) {             /* 스크롤 단추를 누르고 있는 동안 */
            if (g_sbdrag && t_down) { sb_step(g_sbdrag == 1 ? -1 : 1); SetTimer(hwnd, 12, 160, NULL); }
            else KillTimer(hwnd, 12);
        } else if (wp == 13) {
            KillTimer(hwnd, 13);
            if (GetForegroundWindow() == hwnd) softkeys_grab(1);
        } else if (wp == 9) {
            /* 깨어나고 3초 지남: 이제 천천히 다시 읽기 */
            KillTimer(hwnd, 9);
            g_quiet = 0;
            g_wakePending = 0;
            SetTimer(hwnd, 1, 1000, NULL);
            read_status();
            redraw();
            SetTimer(hwnd, 7, 1500, NULL);
            SetTimer(hwnd, 5, 2500, NULL);
        } else if (wp == 8) {
            KillTimer(hwnd, 8);
            if (GetForegroundWindow() == hwnd) sip_button(1);
        } else if (wp == 9) {
            KillTimer(hwnd, 9);
            read_music();
            redraw();
        } else if (wp == 11) {            /* 예전 뮤직을 끈 뒤 새로 켜서 재생 */
            int k;
            KillTimer(hwnd, 11);
            if (FindWindowW(L"M480MusicWnd", NULL)) { toast(L"M480 뮤직이 안 꺼져요. 뮤직에서 직접 끄고 다시 켜 주세요"); redraw(); }
            else for (k = 0; k < g_favN; k++) if (g_fav[k].wid == W_MUSIC) { widget_button_do(k, 1); break; }
        } else if (wp == 10) {             /* 위젯에서 음악을 켠 뒤 홈으로 돌아오기 */
            KillTimer(hwnd, 10);
            SetForegroundWindow(hwnd);
            read_music();
            redraw();
        } else if (wp == 7) {
            KillTimer(hwnd, 7);
            if (g_quiet) return 0;
            read_status();
            radio_read();
            redraw();
        } else if (wp == 5) {
            KillTimer(hwnd, 5);
            if (g_quiet) return 0;
            scan_running();
            redraw();
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) {
            quiet_nudge();
            sip_button(1);
            softkeys_grab(1);
            SetTimer(hwnd, 13, 400, NULL);      /* 셸이 되돌려 놓는 경우가 있어 한 번 더 */
            SetTimer(hwnd, 8, 300, NULL);   /* 셸이 늦게 다시 띄우는 경우 한 번 더 */
            fit_window();
            read_status();
            redraw();
            if (!g_quiet) {
                SetTimer(hwnd, 7, 800, NULL);    /* 무선 상태 */
                SetTimer(hwnd, 5, 1200, NULL);   /* 실행 중 목록 */
            }
        } else {
            KillTimer(hwnd, 8);
            sip_button(0);
            softkeys_grab(0);
        }
        break;
    case WM_HOTKEY:
        if (wp == HK_SOFT1 || wp == HK_SOFT2) {
            if (LOWORD(lp) & MOD_KEYUP) {
                soft_action(wp == HK_SOFT1 ? 1 : 2);
            }
            return 0;
        }
        break;
    case WM_POWEREV:
        on_power((DWORD)wp, (DWORD)lp);
        return 0;
    case WM_SETTINGCHANGE:
        fit_window();
        break;
    case WM_LBUTTONDOWN: quiet_nudge(); on_down((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
    case WM_MOUSEMOVE:   on_move((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
    case WM_LBUTTONUP:   on_up((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
    case WM_KEYDOWN:
        quiet_nudge();
        if (on_key(wp)) return 0;
        break;
    case WM_KEYUP:
        if (wp == VK_F1) { soft_action(1); return 0; }
        if (wp == VK_F2) { soft_action(2); return 0; }
        if (wp == VK_F4) {                 /* 종료 단추: 홈 첫 화면으로 */
            if (g_editWnd) name_input_end(0);
            g_menu.on = 0; g_namePick = -1;
            go(SCR_HOME);
            g_page = 0;
            redraw();
            return 0;
        }
        if (wp == VK_F3) return 0;         /* 통화 단추: 무시 */
        break;
    case WM_CLOSE:
        /* 런처는 닫지 않고 뒤로 보냄 (끝내기는 설정에서) */
        if (g_set.replaceToday) { go(SCR_HOME); return 0; }
        break;
    case WM_DESTROY:
        sip_button(0);
        softkeys_grab(0);
        KillTimer(hwnd, 1);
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
    if (prev) { SetForegroundWindow((HWND)((ULONG_PTR)prev | 1)); return 0; }
    g_inst = hInst;

    GetModuleFileNameW(NULL, g_exePath, MAX_PATH);
    wcscpy(g_exeDir, g_exePath);
    slash = wcsrchr(g_exeDir, L'\\');
    if (slash) slash[1] = 0; else wcscpy(g_exeDir, L"\\");

    sdc = GetDC(NULL);
    g_scale = GetDeviceCaps(sdc, LOGPIXELSY) >= 150 ? 2 : 1;
    ReleaseDC(NULL, sdc);
    fClock = make_font(S(34), 1);
    fHead = make_font(S(17), 1);
    fBold = make_font(S(14), 1);
    fNorm = make_font(S(13), 0);
    fSmall = make_font(S(12), 0);
    fLetter = make_font(S(18), 1);
    fLetterB = make_font(S(26), 1);

    load_funcs();
    radio_init();
    scan_all();
    if (!load_settings()) {
        fav_defaults();
        save_settings();
        if (!autostart_on()) autostart_set(1);
    } else if (!g_grid44) {
        /* 2.1: 아래 단추 줄이 없어졌으니 한 번만 4×4로 바꿈 (같은 페이지·줄·칸 자리 유지) */
        int old = g_set.grid;
        g_set.grid = 3;
        if (old != 3) regrid(old, 3);
        save_settings();
    }
    read_status();
    read_volume();
    read_music();
    read_power2();
    read_storage();
    read_data();
    sample_net_total();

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
#ifdef PREVIEW_SCR
    if (PREVIEW_SCR == 9) { g_menu.on = 0; long_press(H_TILE, 1); }
    else go(PREVIEW_SCR);
#endif
#else
    g_hwnd = CreateWindowW(APP_CLASS, APP_TITLE, WS_VISIBLE | WS_CLIPCHILDREN,
                           wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top, NULL, NULL, hInst, NULL);
#endif
    if (!g_hwnd) return 0;
    ShowWindow(g_hwnd, show);
    UpdateWindow(g_hwnd);
    sip_button(1);
    softkeys_grab(1);
    scan_running();
    power_init();

    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
