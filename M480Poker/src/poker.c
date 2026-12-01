/* 블라인드 포커 - SCH-M480 (Windows Mobile 6.1, 320x320) + PC 테스트판
 *
 * 규칙 요약
 *  - 두 사람에게 4장씩 엎어서 나눠 준다 (아무도 모름)
 *  - 시작하면 두 사람 모두 제일 왼쪽 카드를 공개
 *  - 1~4턴: 턴 번호 = 손볼 카드 자리. 두 사람이 번갈아 그 자리 카드를
 *      엎어진 카드 -> [공개] 또는 [교환](덱에서 새 카드, 엎은 채로)
 *      공개된 카드 -> [유지] 또는 [교환](새 카드도 공개)
 *  - 4턴 뒤 전부 뒤집어 족보 비교: 포 카드 > 쓰리 카드 > 투 페어 > 원 페어 > 노 페어
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifdef PREVIEW_LINUX
#include "shim.h"          /* 리눅스 화면 미리보기 (test/preview) */
#else
#include <windows.h>
#ifdef _WIN32_WCE
#include <aygshell.h>
#endif
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define GW 320
#define GH 320
#define VERSION L"0.2"

/* ------------------------------------------------------------------ 색 */
#define C_FELT     RGB(20, 92, 56)
#define C_FELT_D   RGB(12, 64, 38)
#define C_FELT_L   RGB(34, 116, 74)
#define C_HEAD     RGB(8, 40, 24)
#define C_WHITE    RGB(255, 255, 255)
#define C_CREAM    RGB(252, 250, 242)
#define C_BLACK    RGB(20, 20, 24)
#define C_RED      RGB(214, 36, 44)
#define C_GOLD     RGB(255, 204, 40)
#define C_GRAY     RGB(150, 160, 155)
#define C_DIM      RGB(90, 120, 100)
#define C_BACK1    RGB(150, 24, 40)
#define C_BACK2    RGB(196, 60, 70)
#define C_BTN      RGB(240, 236, 220)
#define C_BTN_T    RGB(30, 40, 34)
#define C_BTN2     RGB(255, 196, 40)
#define C_BLUE     RGB(80, 170, 255)

/* ------------------------------------------------------------------ 상태 */
typedef struct { signed char r, s; } Card;   /* r: 0=A 1=2 .. 9=10 10=J 11=Q 12=K 13=조커, s: 0♠ 1♥ 2◆ 3♣ (조커: 0 흑 1 적) */
#define JOKER 13
enum { CAT_NONE, CAT_PAIR, CAT_TWOPAIR, CAT_TRIPS, CAT_STRAIGHT, CAT_JSTRAIGHT, CAT_JOKERS, CAT_QUADS, NCAT };

typedef struct {
    Card c[4];
    unsigned char open[4];
    unsigned char fresh[4];   /* 교환해서 받은 카드 표시 */
    unsigned char hi[4];      /* 족보에 쓰인 카드 */
    DWORD anim_t0[4];
    unsigned char anim[4];    /* 0 없음 1 뒤집기 2 새로 받기 */
    unsigned char anim_from_open[4];
} Player;

enum { AN_NONE, AN_FLIP, AN_DEAL };
#define FLIP_MS 280
#define DEAL_MS 260

#define MAXP 4
enum { SC_TITLE, SC_SETUP, SC_GAME, SC_SETTINGS, SC_RULES };
enum { PH_START, PH_ACT, PH_SHOW, PH_END };

typedef struct {
    int ace_high;       /* 1: A 최고, 0: K 최고 */
    int deck;           /* 0:52 1:40 2:26 3:20 4:사용자 */
    int new_open;       /* 엎어진 카드 교환 시 새 카드 공개 */
    int disc_open;      /* 버린 카드 앞면 공개 */
    int first;          /* 0: 판마다 다음 사람 1: 항상 1번 자리 */
    char custom_ranks[16];
    int custom_suits;
    int custom_jokers;  /* 사용자 덱 조커 수 0~2 */
    int view;           /* 0 줄 보기 1 테이블 보기 */
    int players;        /* 2~4 */
    int human[MAXP];    /* 자리별 1=사람 0=CPU (0번 자리는 늘 사람) */
    int win, lose, draw;   /* 혼자 사람일 때 전적 */
} Settings;

static Settings S;
static void order_default(void);
static void order_parse(const char *v);
static void order_string(char *out);

static int g_screen = SC_TITLE;
static int g_np = 2;         /* 이번 게임 인원 */
static int g_hum[MAXP];
static wchar_t g_name[MAXP][8];
static Player P[MAXP];       /* 0번 자리가 맨 아래 */
static Card g_deck[64];
static int g_ndeck, g_decksize;
static Card g_disc[64];
static int g_ndisc;
static int g_rank_n[14];     /* 덱에 든 숫자별 장 수 (13=조커) */
static int g_suits;
static int g_turn;           /* 0..3 */
static int g_cur;            /* 지금 하는 사람 */
static int g_first;          /* 이번 판 선 */
static int g_acts;           /* 이번 턴 행동한 사람 수 */
static int g_phase;
static int g_dealing;
static DWORD g_wait;         /* 이 시각까지 기다림 */
static int g_win[MAXP];      /* 이번 판 1등(공동 포함) */
static int g_nwin;
static wchar_t g_hand_top[MAXP][16], g_hand_cat[MAXP][16];
static int g_hand_id[MAXP];
static int g_wins[MAXP];     /* 이번 게임 자리별 승수 */
static wchar_t g_msg[96];
static wchar_t g_msg2[96];
static int g_menu;           /* 게임 중 메뉴 열림 */
static int g_set_sel;
static int g_quit;
static int g_round_no;

/* 버튼 (그릴 때마다 다시 등록) */
typedef struct { int x, y, w, h, id; } Btn;
static Btn g_btn[32];
static int g_nbtn, g_focus = -1;

/* ------------------------------------------------------------------ 플랫폼 */
static HWND hwnd;
static HDC memdc;
static HBITMAP dib, olddib;
static void *bits;
static HFONT fTiny, fSmall, fMid, fBig, fHuge, fRank;
static int scrW, scrH, dstX, dstY, dstW, dstH;
static const wchar_t *CLS = L"M480PokerWnd";
static wchar_t g_ini[MAX_PATH];

static DWORD now(void) { return GetTickCount(); }

/* ------------------------------------------------------------------ 그리기 도구 */
static void fill(int x, int y, int w, int h, COLORREF c)
{
    RECT r; HBRUSH b = CreateSolidBrush(c);
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    FillRect(memdc, &r, b);
    DeleteObject(b);
}
static void rrect(int x, int y, int w, int h, int rad, COLORREF fc, COLORREF bc, int bw)
{
    HBRUSH b = CreateSolidBrush(fc);
    HPEN p = bw > 0 ? CreatePen(PS_SOLID, bw, bc) : (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ ob = SelectObject(memdc, b), op = SelectObject(memdc, p);
    RoundRect(memdc, x, y, x + w + (bw > 0 ? 0 : 1), y + h + (bw > 0 ? 0 : 1), rad, rad);
    SelectObject(memdc, ob); SelectObject(memdc, op);
    DeleteObject(b);
    if (bw > 0) DeleteObject(p);
}
static void frame(int x, int y, int w, int h, int rad, COLORREF c, int bw)
{
    HPEN p = CreatePen(PS_SOLID, bw, c);
    HGDIOBJ ob = SelectObject(memdc, GetStockObject(NULL_BRUSH)), op = SelectObject(memdc, p);
    RoundRect(memdc, x, y, x + w, y + h, rad, rad);
    SelectObject(memdc, ob); SelectObject(memdc, op);
    DeleteObject(p);
}
static void ellipse(int x, int y, int w, int h, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c);
    HGDIOBJ ob = SelectObject(memdc, b), op = SelectObject(memdc, GetStockObject(NULL_PEN));
    Ellipse(memdc, x, y, x + w + 1, y + h + 1);
    SelectObject(memdc, ob); SelectObject(memdc, op);
    DeleteObject(b);
}
static void poly(POINT *pt, int n, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c);
    HGDIOBJ ob = SelectObject(memdc, b), op = SelectObject(memdc, GetStockObject(NULL_PEN));
    Polygon(memdc, pt, n);
    SelectObject(memdc, ob); SelectObject(memdc, op);
    DeleteObject(b);
}
static void line(int x1, int y1, int x2, int y2, COLORREF c)
{
    HPEN p = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ op = SelectObject(memdc, p);
    MoveToEx(memdc, x1, y1, NULL);
    LineTo(memdc, x2, y2);
    SelectObject(memdc, op);
    DeleteObject(p);
}

enum { AL_L = 0, AL_C = 1, AL_R = 2 };
static int text_w(const wchar_t *s, HFONT f)
{
    SIZE sz; HGDIOBJ o = SelectObject(memdc, f);
    GetTextExtentPoint32W(memdc, s, (int)wcslen(s), &sz);
    SelectObject(memdc, o);
    return sz.cx;
}
static void text(int x, int y, const wchar_t *s, COLORREF c, HFONT f, int al)
{
    int n = (int)wcslen(s);
    HGDIOBJ o;
    if (!n) return;
    o = SelectObject(memdc, f);
    if (al != AL_L) {
        SIZE sz; GetTextExtentPoint32W(memdc, s, n, &sz);
        x -= al == AL_C ? sz.cx / 2 : sz.cx;
    }
    SetBkMode(memdc, TRANSPARENT);
    SetTextColor(memdc, c);
    ExtTextOutW(memdc, x, y, 0, NULL, s, n, NULL);
    SelectObject(memdc, o);
}
static void text_sh(int x, int y, const wchar_t *s, COLORREF c, HFONT f, int al)
{
    text(x + 1, y + 1, s, RGB(0, 0, 0), f, al);
    text(x, y, s, c, f, al);
}

/* 무늬 (글꼴에 없어도 보이게 직접 그림). cx,cy 중심, sz 크기 */
static void draw_suit(int s, int cx, int cy, int sz)
{
    COLORREF c = (s == 1 || s == 2) ? C_RED : C_BLACK;
    int h = sz / 2, q = sz / 4;
    POINT pt[4];
    if (sz < 4) sz = 4;
    switch (s) {
    case 1: /* 하트 */
        ellipse(cx - h, cy - h + q / 2, h, h, c);
        ellipse(cx, cy - h + q / 2, h, h, c);
        pt[0].x = cx - h; pt[0].y = cy - q + q / 2 + 1;
        pt[1].x = cx + h; pt[1].y = cy - q + q / 2 + 1;
        pt[2].x = cx; pt[2].y = cy + h + 1;
        poly(pt, 3, c);
        break;
    case 2: /* 다이아 */
        pt[0].x = cx; pt[0].y = cy - h - 1;
        pt[1].x = cx + h * 3 / 4 + 1; pt[1].y = cy;
        pt[2].x = cx; pt[2].y = cy + h + 1;
        pt[3].x = cx - h * 3 / 4 - 1; pt[3].y = cy;
        poly(pt, 4, c);
        break;
    case 0: /* 스페이드 */
        ellipse(cx - h, cy - q / 2, h, h, c);
        ellipse(cx, cy - q / 2, h, h, c);
        pt[0].x = cx - h; pt[0].y = cy + q / 2 - 1;
        pt[1].x = cx + h; pt[1].y = cy + q / 2 - 1;
        pt[2].x = cx; pt[2].y = cy - h - 1;
        poly(pt, 3, c);
        pt[0].x = cx; pt[0].y = cy;
        pt[1].x = cx + q; pt[1].y = cy + h + 1;
        pt[2].x = cx - q; pt[2].y = cy + h + 1;
        poly(pt, 3, c);
        break;
    default: /* 클로버 */
        ellipse(cx - q - q / 2, cy - h, q * 3 / 2 * 2 / 2 + q / 2 + 1, q * 3 / 2 * 2 / 2 + q / 2 + 1, c);
        ellipse(cx - h, cy - q / 2, q * 2, q * 2, c);
        ellipse(cx, cy - q / 2, q * 2, q * 2, c);
        pt[0].x = cx; pt[0].y = cy;
        pt[1].x = cx + q; pt[1].y = cy + h + 1;
        pt[2].x = cx - q; pt[2].y = cy + h + 1;
        poly(pt, 3, c);
        break;
    }
}

static const wchar_t *RANK_STR[14] = { L"A", L"2", L"3", L"4", L"5", L"6", L"7", L"8", L"9", L"10", L"J", L"Q", L"K", L"JO" };
static const wchar_t *SUIT_NAME[4] = { L"스페이드", L"하트", L"다이아", L"클로버" };

static void draw_back(int x, int y, int w, int h)
{
    int i;
    rrect(x, y, w, h, 8, C_CREAM, RGB(60, 60, 60), 1);
    rrect(x + 3, y + 3, w - 6, h - 6, 6, C_BACK1, C_BACK1, 0);
    /* 마름모 무늬 */
    for (i = -h; i < w; i += 8) {
        int x1 = x + 5 + i, y1 = y + 5, x2 = x + 5 + i + (h - 10), y2 = y + h - 5;
        int ax1 = x1, ay1 = y1, ax2 = x2, ay2 = y2;
        /* 잘라내기 */
        if (ax1 < x + 5) { ay1 += (x + 5 - ax1); ax1 = x + 5; }
        if (ax2 > x + w - 5) { ay2 -= (ax2 - (x + w - 5)); ax2 = x + w - 5; }
        if (ay1 < ay2) line(ax1, ay1, ax2, ay2, C_BACK2);
        x1 = x + w - 5 - i; x2 = x1 - (h - 10);
        ax1 = x1; ay1 = y1; ax2 = x2; ay2 = y2;
        if (ax1 > x + w - 5) { ay1 += (ax1 - (x + w - 5)); ax1 = x + w - 5; }
        if (ax2 < x + 5) { ay2 -= (x + 5 - ax2); ax2 = x + 5; }
        if (ay1 < ay2) line(ax1, ay1, ax2, ay2, C_BACK2);
    }
    frame(x + 3, y + 3, w - 6, h - 6, 6, C_BACK2, 1);
    ellipse(x + w / 2 - 7, y + h / 2 - 7, 14, 14, C_CREAM);
    ellipse(x + w / 2 - 4, y + h / 2 - 4, 8, 8, C_BACK1);
}

static void draw_star(int cx, int cy, int r, COLORREF c)
{
    static const int ux[10] = { 0, 22, 95, 36, 59, 0, -59, -36, -95, -22 };
    static const int uy[10] = { -100, -31, -31, 12, 81, 38, 81, 12, -31, -31 };
    POINT pt[10];
    int i;
    for (i = 0; i < 10; i++) { pt[i].x = cx + ux[i] * r / 100; pt[i].y = cy + uy[i] * r / 100; }
    poly(pt, 10, c);
}
static COLORREF card_col(Card c)
{
    if (c.r == JOKER) return (c.s & 1) ? C_RED : C_BLACK;
    return ((c.s & 3) == 1 || (c.s & 3) == 2) ? C_RED : C_BLACK;
}
static void draw_face(int x, int y, int w, int h, Card c)
{
    COLORREF col = card_col(c);
    c.s &= 3;
    rrect(x, y, w, h, 8, C_CREAM, RGB(60, 60, 60), 1);
    if (c.r == JOKER) {
        text(x + 3, y + 1, L"JO", col, w >= 40 ? fRank : fSmall, AL_L);
        draw_star(x + w / 2 + 2, y + h / 2 + 6, w / 3, col);
        if (w >= 40) text(x + w / 2 + 2, y + h - 14, L"JOKER", col, fTiny, AL_C);
        return;
    }
    if (w >= 40) {
        text(x + 4, y + 2, RANK_STR[c.r], col, fRank, AL_L);
        draw_suit(c.s, x + 4 + 6, y + 26, 10);
        draw_suit(c.s, x + w / 2 + 4, y + h / 2 + 10, 22);
    } else if (w >= 30) {
        text(x + 3, y + 1, RANK_STR[c.r], col, w >= 34 ? fRank : fSmall, AL_L);
        draw_suit(c.s, x + w / 2 + 3, y + h - (w >= 34 ? 15 : 12), w >= 34 ? 16 : 13);
    } else {
        text(x + w / 2, y + 1, RANK_STR[c.r], col, fSmall, AL_C);
        draw_suit(c.s, x + w / 2, y + h - 10, 10);
    }
}
/* 옆자리용 가로 카드 (글자는 똑바로) */
static void draw_face_side(int x, int y, int w, int h, Card c)
{
    COLORREF col = card_col(c);
    rrect(x, y, w, h, 7, C_CREAM, RGB(60, 60, 60), 1);
    if (c.r == JOKER) {
        text(x + 3, y + (h - 12) / 2, L"JO", col, fSmall, AL_L);
        draw_star(x + w - 11, y + h / 2, 8, col);
        return;
    }
    text(x + 3, y + (h - 17) / 2, RANK_STR[c.r], col, fRank, AL_L);
    draw_suit(c.s & 3, x + w - 11, y + h / 2, 13);
}

/* 뒤집기 애니메이션 포함 카드 그리기 */
static void draw_card_anim(int x, int y, int w, int h, Card c, int open, int kind, DWORD t0, int from_open, int side)
{
    DWORD t = now();
    if (kind == AN_FLIP) {
        long dt = (long)(t - t0);
        if (dt < 0) { draw_back(x, y, w, h); return; }
        if (dt < FLIP_MS) {
            int half = FLIP_MS / 2, ww;
            if (dt < half) ww = w * (half - dt) / half; else ww = w * (dt - half) / half;
            if (ww < 2) ww = 2;
            if (dt < half) {
                if (from_open) rrect(x + (w - ww) / 2, y, ww, h, 6, C_CREAM, RGB(60, 60, 60), 1);
                else rrect(x + (w - ww) / 2, y, ww, h, 6, C_BACK1, C_CREAM, 2);
            } else {
                if (open) rrect(x + (w - ww) / 2, y, ww, h, 6, C_CREAM, RGB(60, 60, 60), 1);
                else rrect(x + (w - ww) / 2, y, ww, h, 6, C_BACK1, C_CREAM, 2);
            }
            return;
        }
    } else if (kind == AN_DEAL) {
        long dt = (long)(t - t0);
        if (dt < 0) return;
        if (dt < DEAL_MS) {
            int off = (int)((DEAL_MS - dt) * 40 / DEAL_MS);
            y -= off;
            x += off / 2;
        }
    }
    if (!open) draw_back(x, y, w, h);
    else if (side) draw_face_side(x, y, w, h, c);
    else draw_face(x, y, w, h, c);
}

static int anims_busy(void)
{
    int p, i;
    DWORD t = now();
    for (p = 0; p < g_np; p++)
        for (i = 0; i < 4; i++)
            if (P[p].anim[i]) {
                long dt = (long)(t - P[p].anim_t0[i]);
                long dur = P[p].anim[i] == AN_FLIP ? FLIP_MS : DEAL_MS;
                if (dt < dur) return 1;
                P[p].anim[i] = AN_NONE;
            }
    return 0;
}

/* 버튼 */
static void add_btn(int x, int y, int w, int h, int id)
{
    if (g_nbtn < 32) { g_btn[g_nbtn].x = x; g_btn[g_nbtn].y = y; g_btn[g_nbtn].w = w; g_btn[g_nbtn].h = h; g_btn[g_nbtn].id = id; g_nbtn++; }
}
static void button(int x, int y, int w, int h, const wchar_t *s, int id, int primary, int enabled)
{
    int focused = (g_focus >= 0 && g_focus == g_nbtn);
    COLORREF bg = !enabled ? RGB(90, 110, 98) : primary ? C_BTN2 : C_BTN;
    rrect(x, y + 2, w, h, 10, RGB(0, 40, 20), RGB(0, 40, 20), 0);
    rrect(x, y, w, h, 10, bg, focused ? C_BLUE : RGB(0, 0, 0), focused ? 3 : 1);
    text(x + w / 2, y + (h - 15) / 2, s, enabled ? C_BTN_T : RGB(60, 80, 70), fMid, AL_C);
    if (enabled) add_btn(x, y, w, h, id);
}

/* ------------------------------------------------------------------ 설정 저장 */
static void ini_path(void)
{
    wchar_t *s;
    GetModuleFileNameW(NULL, g_ini, MAX_PATH);
    s = wcsrchr(g_ini, L'\\');
    if (s) s[1] = 0; else g_ini[0] = 0;
    wcscat(g_ini, L"blindpoker.ini");
}
static void settings_default(void)
{
    memset(&S, 0, sizeof(S));
    S.ace_high = 1; S.deck = 0; S.new_open = 0; S.disc_open = 1; S.first = 0;
    S.players = 2;
    S.custom_jokers = 0;
    S.view = 0;
    order_default();
    strcpy(S.custom_ranks, "A23456789TJQK");
    S.custom_suits = 4;
}
static void settings_load(void)
{
    HANDLE f;
    char buf[2048], *p, *e;
    DWORD r = 0;
    settings_default();
    f = CreateFileW(g_ini, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    ReadFile(f, buf, sizeof(buf) - 1, &r, NULL);
    CloseHandle(f);
    buf[r] = 0;
    for (p = buf; *p; p = e) {
        char *v;
        e = p; while (*e && *e != '\n') e++;
        if (*e) *e++ = 0;
        if (e > p + 1 && e[-2] == '\r') e[-2] = 0;
        if (*p == '#' || *p == ';') continue;
        v = strchr(p, '=');
        if (!v) continue;
        *v++ = 0;
        while (*v == ' ') v++;
#define KEYI(k, var) if (!strcmp(p, k)) var = atoi(v);
        KEYI("ACE_HIGH", S.ace_high)
        KEYI("DECK", S.deck)
        KEYI("NEW_CARD_OPEN", S.new_open)
        KEYI("DISCARD_OPEN", S.disc_open)
        KEYI("FIRST", S.first)
        KEYI("PLAYERS", S.players)
        KEYI("JOKERS", S.custom_jokers)
        KEYI("VIEW", S.view)
        if (!strcmp(p, "ORDER")) order_parse(v);
        KEYI("SUITS", S.custom_suits)
        KEYI("WIN", S.win)
        KEYI("LOSE", S.lose)
        KEYI("DRAW", S.draw)
        if (!strcmp(p, "SEATS")) { int k; for (k = 1; k < MAXP && v[k]; k++) S.human[k] = (v[k] == 'H' || v[k] == 'h'); }
        if (!strcmp(p, "RANKS")) { strncpy(S.custom_ranks, v, 15); S.custom_ranks[15] = 0; }
    }
    if (S.deck < 0 || S.deck > 4) S.deck = 0;
    if (S.players < 2 || S.players > MAXP) S.players = 2;
    if (S.custom_jokers < 0 || S.custom_jokers > 2) S.custom_jokers = 0;
    S.view = S.view ? 1 : 0;
    if (S.custom_suits < 1 || S.custom_suits > 4) S.custom_suits = 4;
}
static void settings_save(void)
{
    char buf[2200], ord[96];
    HANDLE f;
    DWORD w;
    order_string(ord);
    sprintf(buf,
        "# 블라인드 포커 설정 (게임 안 '규칙 설정'에서 바꾸면 자동 저장)\r\n"
        "# ACE_HIGH: 1=A가 최고, 0=K가 최고(A는 제일 낮음)\r\n"
        "ACE_HIGH=%d\r\n"
        "# DECK: 0=52장(A~K x4) 1=40장(A~10 x4) 2=22장(A,J,Q,K x4 + 조커2) 3=20장(A~10 x2) 4=아래 RANKS/SUITS/JOKERS 사용\r\n"
        "DECK=%d\r\n"
        "# RANKS: 덱에 넣을 숫자 (A 2~9 T=10 J Q K), SUITS: 무늬 수 1~4, JOKERS: 조커 0~2\r\n"
        "RANKS=%s\r\nSUITS=%d\r\nJOKERS=%d\r\n"
        "# ORDER: 족보 순위 (센 것부터, 8개 모두 적어야 함)\r\n"
        "#  QUADS=포카드 JOKERS=조커즈 JSTRAIGHT=조커스트레이트 STRAIGHT=스트레이트\r\n"
        "#  TRIPS=쓰리카드 TWOPAIR=투페어 PAIR=원페어 NONE=노페어\r\n"
        "ORDER=%s\r\n"
        "# VIEW: 0=줄 보기 1=테이블 보기(4방향)\r\n"
        "VIEW=%d\r\n"
        "# NEW_CARD_OPEN: 엎어진 카드를 교환했을 때 새 카드를 1=공개 0=엎은 채로\r\n"
        "NEW_CARD_OPEN=%d\r\n"
        "# DISCARD_OPEN: 버린 카드 앞면을 1=보여 줌(카운팅 가능) 0=엎어서 버림\r\n"
        "DISCARD_OPEN=%d\r\n"
        "# FIRST: 0=판마다 다음 사람이 선 1=항상 1번 자리가 선\r\n"
        "FIRST=%d\r\n"
        "# PLAYERS: 인원 2~4, SEATS: 자리별 H=사람 C=CPU (첫 글자는 1번 자리=늘 사람)\r\n"
        "PLAYERS=%d\r\nSEATS=H%c%c%c\r\n"
        "# 전적 (사람이 1명일 때)\r\nWIN=%d\r\nLOSE=%d\r\nDRAW=%d\r\n",
        S.ace_high, S.deck, S.custom_ranks, S.custom_suits, S.custom_jokers, ord, S.view, S.new_open, S.disc_open, S.first, S.players,
        S.human[1] ? 'H' : 'C', S.human[2] ? 'H' : 'C', S.human[3] ? 'H' : 'C',
        S.win, S.lose, S.draw);
    f = CreateFileW(g_ini, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    WriteFile(f, buf, (DWORD)strlen(buf), &w, NULL);
    CloseHandle(f);
}

/* ------------------------------------------------------------------ 규칙 */
static int strength(int r)   /* 높을수록 셈. 조커(13)는 낱장일 때 제일 낮음 */
{
    if (r == JOKER) return 0;
    if (S.ace_high) return r == 0 ? 14 : r + 1;
    return r + 1;   /* A=1 제일 낮음, K=13 최고 */
}

static void build_deck(void)
{
    int r, s, n = 0, jokers = 0;
    memset(g_rank_n, 0, sizeof(g_rank_n));
    g_suits = 4;
    switch (S.deck) {
    case 1: for (r = 0; r <= 9; r++) g_rank_n[r] = 4; break;
    case 2: g_rank_n[0] = g_rank_n[10] = g_rank_n[11] = g_rank_n[12] = 4; jokers = 2; break;
    case 3: for (r = 0; r <= 9; r++) g_rank_n[r] = 2; g_suits = 2; break;
    case 4: {
        const char *p;
        int in[13] = { 0 };
        for (p = S.custom_ranks; *p; p++) {
            char ch = *p;
            if (ch == 'A' || ch == 'a' || ch == '1') in[0] = 1;
            else if (ch >= '2' && ch <= '9') in[ch - '1'] = 1;
            else if (ch == 'T' || ch == 't' || ch == '0') in[9] = 1;
            else if (ch == 'J' || ch == 'j') in[10] = 1;
            else if (ch == 'Q' || ch == 'q') in[11] = 1;
            else if (ch == 'K' || ch == 'k') in[12] = 1;
        }
        g_suits = S.custom_suits;
        jokers = S.custom_jokers;
        for (r = 0; r < 13; r++) { g_rank_n[r] = in[r] ? g_suits : 0; n += g_rank_n[r]; }
        if (n + jokers < 4 * MAXP) { for (r = 0; r < 13; r++) g_rank_n[r] = 4; g_suits = 4; jokers = 0; }
        n = 0;
        break;
    }
    default: for (r = 0; r < 13; r++) g_rank_n[r] = 4; break;
    }
    g_rank_n[JOKER] = jokers;
    for (r = 0; r < 13; r++)
        for (s = 0; s < g_rank_n[r]; s++) { g_deck[n].r = (signed char)r; g_deck[n].s = (signed char)s; n++; }
    for (s = 0; s < jokers; s++) { g_deck[n].r = JOKER; g_deck[n].s = (signed char)(s & 1); n++; }   /* s 0 흑조커 1 적조커 */
    g_ndeck = g_decksize = n;
    for (r = n - 1; r > 0; r--) {
        int j = rand() % (r + 1);
        Card t = g_deck[r]; g_deck[r] = g_deck[j]; g_deck[j] = t;
    }
}

static Card draw_card(void) { return g_deck[--g_ndeck]; }

/* 족보 순위 (센 것부터). ini 의 ORDER 로 바꿀 수 있음 */
static const char *CAT_KEY[NCAT] = { "NONE", "PAIR", "TWOPAIR", "TRIPS", "STRAIGHT", "JSTRAIGHT", "JOKERS", "QUADS" };
static const wchar_t *CAT_NAME[NCAT] = { L"노 페어", L"원 페어", L"투 페어", L"쓰리 카드", L"스트레이트", L"스트레이트", L"조커즈", L"포 카드" };
static int g_cat_power[NCAT];
static void order_default(void)
{
    /* 포 카드 > 조커즈 > 조커 스트레이트 > 스트레이트 > 쓰리 카드 > 투 페어 > 원 페어 > 노 페어 */
    static const int def[NCAT] = { CAT_QUADS, CAT_JOKERS, CAT_JSTRAIGHT, CAT_STRAIGHT, CAT_TRIPS, CAT_TWOPAIR, CAT_PAIR, CAT_NONE };
    int i;
    for (i = 0; i < NCAT; i++) g_cat_power[def[i]] = NCAT - i;
}
static void order_parse(const char *v)
{
    int pw[NCAT], i, n = 0, seen = 0;
    char tok[16];
    for (i = 0; i < NCAT; i++) pw[i] = -1;
    while (*v && n < NCAT) {
        int k = 0;
        while (*v == ' ' || *v == ',' || *v == '>') v++;
        while (*v && *v != ',' && *v != '>' && *v != ' ' && k < 15) tok[k++] = *v++;
        tok[k] = 0;
        if (!k) break;
        for (i = 0; i < NCAT; i++) if (!strcmp(tok, CAT_KEY[i]) && pw[i] < 0) { pw[i] = NCAT - n; n++; seen++; break; }
    }
    if (seen != NCAT) return;   /* 하나라도 빠지면 기본 순서 유지 */
    for (i = 0; i < NCAT; i++) g_cat_power[i] = pw[i];
}
static void order_string(char *out)
{
    int p, i;
    out[0] = 0;
    for (p = NCAT; p >= 1; p--)
        for (i = 0; i < NCAT; i++)
            if (g_cat_power[i] == p) { if (out[0]) strcat(out, ","); strcat(out, CAT_KEY[i]); }
}

/* 족보: out[0]=순위 힘, out[1..]=비교용. top/cat = 화면 표시 두 줄, cid = 종류 */
static const wchar_t *rank_label(int r) { return r == JOKER ? L"조커" : RANK_STR[r]; }
static int eval_hand2(const Card *c, int *out, wchar_t *top, wchar_t *cat_name, unsigned char *hi)
{
    int cnt[14] = { 0 }, i, k = 1, cat = CAT_NONE, npair = 0, trip = -1, quad = -1;
    int pairs[2] = { -1, -1 };
    for (i = 0; i < 4; i++) cnt[c[i].r]++;
    for (i = 0; i < 6; i++) out[i] = 0;
    for (i = 0; i < 4; i++) hi[i] = 0;
    top[0] = 0;

    /* 특수 족보 (카드 구성으로만 판단) */
    if (cnt[JOKER] == 2 && cnt[0] == 1 && cnt[12] == 1) {
        cat = CAT_JOKERS;
        for (i = 0; i < 4; i++) hi[i] = 1;
    } else if (cnt[10] == 1 && cnt[11] == 1 && cnt[12] == 1 && (cnt[0] == 1 || cnt[JOKER] == 1)) {
        int same_suit = 1, same_col = 1;
        cat = cnt[0] == 1 ? CAT_STRAIGHT : CAT_JSTRAIGHT;
        for (i = 0; i < 4; i++) hi[i] = 1;
        if (cat == CAT_STRAIGHT) {
            for (i = 1; i < 4; i++) {
                if ((c[i].s & 3) != (c[0].s & 3)) same_suit = 0;
                if (((c[i].s & 3) == 1 || (c[i].s & 3) == 2) != ((c[0].s & 3) == 1 || (c[0].s & 3) == 2)) same_col = 0;
            }
            /* 보너스: 같은 무늬 > 같은 색 > 보통 */
            out[k++] = same_suit ? 2 : same_col ? 1 : 0;
            wcscpy(top, same_suit ? L"같은 무늬" : same_col ? L"같은 색" : L"A·J·Q·K");
        } else wcscpy(top, L"조커");
    } else {
        for (i = 0; i < 14; i++) {
            if (cnt[i] == 4) quad = i;
            else if (cnt[i] == 3) trip = i;
            else if (cnt[i] == 2) { if (npair < 2) pairs[npair] = i; npair++; }
        }
        if (npair == 2 && strength(pairs[1]) > strength(pairs[0])) { int t = pairs[0]; pairs[0] = pairs[1]; pairs[1] = t; }
        if (quad >= 0) { cat = CAT_QUADS; out[k++] = strength(quad); wcscpy(top, rank_label(quad)); }
        else if (trip >= 0) { cat = CAT_TRIPS; out[k++] = strength(trip); wcscpy(top, rank_label(trip)); }
        else if (npair == 2) {
            cat = CAT_TWOPAIR; out[k++] = strength(pairs[0]); out[k++] = strength(pairs[1]);
            wsprintfW(top, L"%s·%s", rank_label(pairs[0]), rank_label(pairs[1]));
        } else if (npair == 1) { cat = CAT_PAIR; out[k++] = strength(pairs[0]); wcscpy(top, rank_label(pairs[0])); }
        for (i = 0; i < 4; i++) if (cnt[c[i].r] >= 2) hi[i] = 1;
        {
            int ks[4], nk = 0, a, b;
            for (i = 0; i < 4; i++) if (cnt[c[i].r] == 1) ks[nk++] = strength(c[i].r);
            for (a = 0; a < nk; a++) for (b = a + 1; b < nk; b++) if (ks[b] > ks[a]) { int t = ks[a]; ks[a] = ks[b]; ks[b] = t; }
            for (a = 0; a < nk && k < 6; a++) out[k++] = ks[a];
        }
        if (cat == CAT_NONE) {
            int t = 0;
            for (i = 1; i < 4; i++) if (strength(c[i].r) > strength(c[t].r)) t = i;
            wsprintfW(top, L"%s 탑", rank_label(c[t].r));
            hi[t] = 1;
        }
    }
    out[0] = g_cat_power[cat];
    wcscpy(cat_name, CAT_NAME[cat]);
    return cat;
}

/* 메시지용 카드 이름 */
static void card_name(Card c, wchar_t *out)
{
    if (c.r == JOKER) wcscpy(out, (c.s & 1) ? L"적조커" : L"흑조커");
    else wsprintfW(out, L"%s %s", SUIT_NAME[c.s & 3], RANK_STR[c.r]);
}

/* ------------------------------------------------------------------ 진행 */
static const wchar_t *pname(int p) { return g_name[p]; }
static int is_cpu(int p) { return !g_hum[p]; }

static void make_names(void)
{
    int i, nh = 0, h = 0, c = 0, ncpu = 0;
    for (i = 0; i < g_np; i++) { if (g_hum[i]) nh++; else ncpu++; }
    for (i = 0; i < g_np; i++) {
        if (g_hum[i]) {
            h++;
            if (nh == 1) wcscpy(g_name[i], L"나");
            else wsprintfW(g_name[i], L"%dP", h);
        } else {
            c++;
            if (ncpu == 1) wcscpy(g_name[i], L"CPU");
            else wsprintfW(g_name[i], L"CPU%d", c);
        }
    }
}

static void set_msg(const wchar_t *a, const wchar_t *b)
{
    wcsncpy(g_msg, a ? a : L"", 95); g_msg[95] = 0;
    wcsncpy(g_msg2, b ? b : L"", 95); g_msg2[95] = 0;
}

static void turn_msg(void)
{
    wchar_t a[96];
    wsprintfW(a, L"%d턴 · %s 차례", g_turn + 1, pname(g_cur));
    set_msg(a, is_cpu(g_cur) ? L"생각하는 중..." : g_msg2);
}

static void new_round(void)
{
    int p, i;
    DWORD t = now();
    build_deck();
    g_ndisc = 0;
    memset(P, 0, sizeof(P));
    for (i = 0; i < 4; i++)
        for (p = 0; p < g_np; p++) {
            P[p].c[i] = draw_card();
            P[p].anim[i] = AN_DEAL;
            P[p].anim_t0[i] = t + (i * g_np + p) * 60;
        }
    /* 제일 왼쪽 카드 공개 */
    for (p = 0; p < g_np; p++) {
        P[p].open[0] = 1;
        P[p].anim[0] = AN_FLIP;
        P[p].anim_t0[0] = t + 4 * g_np * 60 + 200 + p * 120;
    }
    g_turn = 0; g_acts = 0; g_nwin = 0;
    memset(g_win, 0, sizeof(g_win));
    g_first = S.first ? 0 : (g_round_no % g_np);
    g_cur = g_first;
    g_phase = PH_START;
    g_wait = t + 4 * g_np * 60 + 400 + g_np * 120 + FLIP_MS;
    g_dealing = 1;
    g_menu = 0;
    g_focus = -1;
    g_round_no++;
    set_msg(L"카드를 나눠 주는 중...", L"");
}

static void start_game(void)
{
    int i;
    g_np = S.players;
    for (i = 0; i < MAXP; i++) g_hum[i] = (i == 0) ? 1 : S.human[i];
    make_names();
    memset(g_wins, 0, sizeof(g_wins));
    g_round_no = 0;
    g_screen = SC_GAME;
    new_round();
}

static void showdown(void)
{
    int p, i, k = 0, sc[MAXP][6], best = 0, nh = 0;
    DWORD t = now();
    for (i = 0; i < 4; i++)
        for (p = 0; p < g_np; p++)
            if (!P[p].open[i]) {
                P[p].open[i] = 1;
                P[p].anim[i] = AN_FLIP;
                P[p].anim_from_open[i] = 0;
                P[p].anim_t0[i] = t + 250 + k * 180;
                k++;
            }
    for (p = 0; p < g_np; p++) g_hand_id[p] = eval_hand2(P[p].c, sc[p], g_hand_top[p], g_hand_cat[p], P[p].hi);
    for (p = 1; p < g_np; p++) {
        for (i = 0; i < 6; i++) if (sc[p][i] != sc[best][i]) break;
        if (i < 6 && sc[p][i] > sc[best][i]) best = p;
    }
    g_nwin = 0;
    for (p = 0; p < g_np; p++) {
        for (i = 0; i < 6; i++) if (sc[p][i] != sc[best][i]) break;
        g_win[p] = (i == 6);
        if (g_win[p]) { g_nwin++; g_wins[p]++; }
    }
    for (p = 0; p < g_np; p++) nh += g_hum[p];
    if (nh == 1) {
        if (!g_win[0]) S.lose++; else if (g_nwin > 1) S.draw++; else S.win++;
        settings_save();
    }
    g_phase = PH_SHOW;
    g_wait = t + 250 + k * 180 + FLIP_MS + 300;
    set_msg(L"승부! 카드를 모두 엽니다", L"");
}

static void advance(void)
{
    g_acts++;
    if (g_acts >= g_np) {
        g_acts = 0;
        g_turn++;
        g_cur = g_first;
        if (g_turn >= 4) { showdown(); return; }
    } else g_cur = (g_cur + 1) % g_np;
    g_phase = PH_ACT;
    turn_msg();
}

enum { ACT_REVEAL, ACT_KEEP, ACT_SWAP };
static void do_action(int act)
{
    Player *pl = &P[g_cur];
    int i = g_turn;
    DWORD t = now();
    wchar_t a[96], cn[24];
    a[0] = 0;
    if (act == ACT_SWAP && g_ndeck <= 0) return;
    if (act == ACT_REVEAL) {
        pl->open[i] = 1;
        pl->anim[i] = AN_FLIP; pl->anim_from_open[i] = 0; pl->anim_t0[i] = t;
        card_name(pl->c[i], cn);
        wsprintfW(a, L"%s: %d번 카드 공개 → %s", pname(g_cur), i + 1, cn);
        g_wait = t + FLIP_MS + 350;
    } else if (act == ACT_KEEP) {
        wsprintfW(a, L"%s: %d번 카드 %s 유지", pname(g_cur), i + 1, RANK_STR[pl->c[i].r]);
        g_wait = t + 450;
    } else {
        int was_open = pl->open[i], vis = S.disc_open || was_open;
        g_disc[g_ndisc] = pl->c[i];
        g_disc[g_ndisc].s |= vis ? 0 : 8;   /* 8: 엎어 버림 */
        g_ndisc++;
        pl->c[i] = draw_card();
        pl->open[i] = (unsigned char)(was_open ? 1 : S.new_open);
        pl->fresh[i] = 1;
        pl->anim[i] = AN_DEAL; pl->anim_t0[i] = t;
        if (vis) { card_name(g_disc[g_ndisc - 1], cn); wsprintfW(a, L"%s: %d번 카드 교환 (버림 %s)", pname(g_cur), i + 1, cn); }
        else wsprintfW(a, L"%s: %d번 카드 교환", pname(g_cur), i + 1);
        g_wait = t + DEAL_MS + 350;
    }
    set_msg(a, a);
    g_phase = PH_START;   /* 애니메이션 끝나면 advance */
    g_focus = -1;
}

/* CPU 가 셈하는 데 씀 (화면에는 안 보임): 아직 안 보인 같은 숫자 수 */
static int unseen_of_rank(int r)
{
    int n = g_rank_n[r], p, i;
    for (p = 0; p < g_np; p++) for (i = 0; i < 4; i++) if (P[p].open[i] && P[p].c[i].r == r) n--;
    for (i = 0; i < g_ndisc; i++) if (!(g_disc[i].s & 8) && g_disc[i].r == r) n--;
    return n < 0 ? 0 : n;
}

static int cpu_choose(void)
{
    Player *me = &P[g_cur];
    int i = g_turn, r = me->c[i].r;
    if (g_ndeck <= 0) return me->open[i] ? ACT_KEEP : ACT_REVEAL;
    if (me->open[i]) {
        int maxs = S.ace_high ? 14 : 13;
        int score = strength(r) * 100 / maxs;
        if (r == JOKER) score = 55;   /* 조커는 특수 족보 재료 */
        score += unseen_of_rank(r) * 12;
        score += (rand() % 21) - 10;
        return score >= 62 ? ACT_KEEP : ACT_SWAP;
    }
    return (rand() % 100) < 30 ? ACT_SWAP : ACT_REVEAL;
}

/* ------------------------------------------------------------------ 화면: 게임 */
/* 자리 -> 줄: 맨 아래가 0번(나), 그 위로 1번이 맨 위, 2번, 3번 순 */
#define AREA_Y 20
#define AREA_H 236
#define NAME_W 56
static int row_of(int p) { return p == 0 ? g_np - 1 : p - 1; }
static int row_h(void) { return AREA_H / g_np; }
static int card_h(void) { int h = row_h() - 8; return h > 62 ? 62 : h; }
static int card_w(void) { int w = card_h() * 46 / 66; return w > 43 ? 43 : w; }
static int card_x(int i) { return NAME_W + i * (card_w() + 5); }
static int card_y(int p) { return AREA_Y + row_of(p) * row_h() + (row_h() - card_h()) / 2; }

static void draw_player_row(int p)
{
    int i, cw = card_w(), ch = card_h(), y = card_y(p);
    int ry = AREA_Y + row_of(p) * row_h(), rh = row_h();
    Player *pl = &P[p];
    int end = (g_phase == PH_END);
    int curp = (g_phase == PH_ACT && g_cur == p);
    wchar_t s[24];
    COLORREF nc = curp ? C_GOLD : C_WHITE;

    if (curp) rrect(1, ry + 1, 246, rh - 2, 10, C_FELT_L, C_FELT_L, 0);
    if (end && g_win[p]) rrect(1, ry + 1, 246, rh - 2, 10, RGB(120, 96, 20), C_GOLD, 2);
    /* 이름 칸 */
    {
        int ty = ry + rh / 2 - (end ? 22 : 13);
        text(6, ty, pname(p), nc, fMid, AL_L);
        if (end) {
            text(5, ty + 18, g_hand_top[p], C_GOLD, fTiny, AL_L);
            text(5, ty + 31, g_hand_cat[p], C_GOLD, fTiny, AL_L);
        } else {
            wsprintfW(s, L"%d승", g_wins[p]);
            text(6, ty + 18, s, C_GRAY, fTiny, AL_L);
        }
        if (p == g_first && !end) {   /* 선 표시 */
            rrect(NAME_W - 18, ry + 3, 14, 13, 6, C_BLUE, C_BLUE, 0);
            text(NAME_W - 11, ry + 3, L"선", C_WHITE, fTiny, AL_C);
        }
    }
    for (i = 0; i < 4; i++) {
        int x = card_x(i), yy = y;
        int cur = curp && g_turn == i;
        if (cur) rrect(x - 3, yy - 3, cw + 6, ch + 6, 12, C_GOLD, C_GOLD, 0);
        draw_card_anim(x, yy, cw, ch, pl->c[i], pl->open[i], pl->anim[i], pl->anim_t0[i], pl->anim_from_open[i], 0);
        if (end && pl->hi[i] && g_win[p]) frame(x - 1, yy - 1, cw + 2, ch + 2, 10, C_GOLD, 2);
        if (pl->fresh[i] && !(pl->anim[i] == AN_DEAL && (long)(now() - pl->anim_t0[i]) < DEAL_MS)) {
            rrect(x + cw - 16, yy + ch - 12, 18, 13, 6, C_BLUE, C_WHITE, 1);
            text(x + cw - 7, yy + ch - 12, L"새", C_WHITE, fTiny, AL_C);
        }
    }
}

/* ------------------------------------------------------------------ 화면: 테이블 보기 (작혼처럼 4방향) */
/* 자리 -> 위치: 0 아래(나) 1 오른쪽 2 위 3 왼쪽. 차례는 반시계 방향(아래→오른쪽→위→왼쪽) */
static int seat_pos(int p)
{
    if (g_np == 2) return p == 0 ? 0 : 2;
    return p;
}
/* 카드 자리. side=1 이면 옆자리 가로 카드 */
static void card_rect(int p, int i, int *x, int *y, int *w, int *h, int *side)
{
    *side = 0;
    if (!S.view) { *x = card_x(i); *y = card_y(p); *w = card_w(); *h = card_h(); return; }
    switch (seat_pos(p)) {
    case 0: *w = 44; *h = 62; *x = 62 + i * 50; *y = 222; break;
    case 2: *w = 32; *h = 45; *x = 90 + (3 - i) * 36; *y = 22; break;            /* 마주 보는 사람: 1번이 내 쪽에서 오른쪽 */
    case 1: *w = 44; *h = 31; *x = 272; *y = 70 + (3 - i) * 35; *side = 1; break; /* 오른쪽 사람: 1번이 아래 */
    default: *w = 44; *h = 31; *x = 4; *y = 70 + i * 35; *side = 1; break;        /* 왼쪽 사람: 1번이 위 */
    }
}

static void draw_seat_cards(int p)
{
    int i, x, y, w, h, side;
    Player *pl = &P[p];
    int end = (g_phase == PH_END), curp = (g_phase == PH_ACT && g_cur == p);
    for (i = 0; i < 4; i++) {
        card_rect(p, i, &x, &y, &w, &h, &side);
        if (curp && g_turn == i) rrect(x - 3, y - 3, w + 6, h + 6, 10, C_GOLD, C_GOLD, 0);
        draw_card_anim(x, y, w, h, pl->c[i], pl->open[i], pl->anim[i], pl->anim_t0[i], pl->anim_from_open[i], side);
        if (end && pl->hi[i] && g_win[p]) frame(x - 1, y - 1, w + 2, h + 2, 9, C_GOLD, 2);
        if (pl->fresh[i] && !(pl->anim[i] == AN_DEAL && (long)(now() - pl->anim_t0[i]) < DEAL_MS)) {
            rrect(x + w - 15, y + h - 11, 17, 12, 6, C_BLUE, C_WHITE, 1);
            text(x + w - 7, y + h - 12, L"새", C_WHITE, fTiny, AL_C);
        }
    }
}

/* 이름표: (x,y) 기준, al 정렬 */
static void seat_name(int p, int x, int y, int al)
{
    wchar_t s[24];
    int curp = (g_phase == PH_ACT && g_cur == p), end = (g_phase == PH_END);
    COLORREF nc = (end && g_win[p]) ? C_GOLD : curp ? C_GOLD : C_WHITE;
    int w = text_w(pname(p), fMid);
    int bx = al == AL_L ? x : al == AL_R ? x - w : x - w / 2;
    if (curp) rrect(bx - 4, y - 1, w + 8, 19, 8, C_FELT_L, C_GOLD, 1);
    text(x, y, pname(p), nc, fMid, al);
    wsprintfW(s, L"%d승", g_wins[p]);
    text(x, y + 18, s, C_GRAY, fTiny, al);
    if (p == g_first && !end) {
        int sx = al == AL_R ? bx - 18 : bx + w + 6;
        rrect(sx, y + 2, 14, 13, 6, C_BLUE, C_BLUE, 0);
        text(sx + 7, y + 2, L"선", C_WHITE, fTiny, AL_C);
    }
}

static void result_text(wchar_t *s)
{
    int p;
    if (g_nwin == 1) {
        for (p = 0; p < g_np; p++) if (g_win[p]) break;
        wchar_t hn[40];
        wsprintfW(hn, g_hand_top[p][0] ? L"%s %s" : L"%s%s", g_hand_top[p], g_hand_cat[p]);
        if (p == 0 && g_name[0][0] == L'나') wsprintfW(s, L"승리! %s", hn);
        else wsprintfW(s, L"%s 승리 · %s", pname(p), hn);
    } else {
        wcscpy(s, L"무승부:");
        for (p = 0; p < g_np; p++) if (g_win[p]) { wcscat(s, L" "); wcscat(s, pname(p)); }
    }
}

static void render_table_body(void)
{
    wchar_t s[96];
    int p, end = (g_phase == PH_END);
    /* 가운데 판 */
    rrect(54, 70, 212, 146, 16, C_FELT_D, C_FELT_L, 1);
    for (p = 0; p < g_np; p++) {
        int pos = seat_pos(p);
        draw_seat_cards(p);
        switch (pos) {
        case 0: seat_name(p, 6, 228, AL_L); break;
        case 2: seat_name(p, 234, 24, AL_L); break;
        case 1: seat_name(p, 314, 214, AL_R); break;
        default: seat_name(p, 6, 24, AL_L); break;
        }
    }
    if (!end) {
        int k, nshow = g_ndeck > 4 ? 4 : g_ndeck;
        for (k = 0; k < nshow; k++) draw_back(100 + 3 - k, 82 + 3 - k, 40, 56);
        if (!g_ndeck) frame(100, 82, 40, 56, 8, C_DIM, 1);
        wsprintfW(s, L"덱 %d", g_ndeck);
        text(120, 142, s, C_WHITE, fSmall, AL_C);
        if (g_ndisc) {
            Card c = g_disc[g_ndisc - 1];
            if (c.s & 8) draw_back(180, 82, 40, 56); else draw_face(180, 82, 40, 56, c);
        } else frame(180, 82, 40, 56, 8, C_DIM, 1);
        wsprintfW(s, L"버림 %d", g_ndisc);
        text(200, 142, s, C_WHITE, fSmall, AL_C);
        wsprintfW(s, L"%d턴 / 4", g_turn + 1);
        text(160, 160, s, C_GOLD, fMid, AL_C);
        text(160, 180, g_msg, C_WHITE, fTiny, AL_C);
        if (g_phase == PH_ACT && !is_cpu(g_cur)) {
            wsprintfW(s, L"%s · %d번 카드: %s", pname(g_cur), g_turn + 1, P[g_cur].open[g_turn] ? L"유지 또는 교환" : L"공개 또는 교환");
            text(160, 196, s, C_GOLD, fTiny, AL_C);
        }
    } else {
        /* 결과: 자리마다 족보, 가운데 승자 */
        for (p = 0; p < g_np; p++) {
            COLORREF c = g_win[p] ? C_GOLD : C_WHITE;
            switch (seat_pos(p)) {
            case 0: wsprintfW(s, g_hand_top[p][0] ? L"%s %s" : L"%s%s", g_hand_top[p], g_hand_cat[p]); text(160, 200, s, c, fSmall, AL_C); break;
            case 2: wsprintfW(s, g_hand_top[p][0] ? L"%s %s" : L"%s%s", g_hand_top[p], g_hand_cat[p]); text(160, 74, s, c, fSmall, AL_C); break;
            case 1: text(262, 112, g_hand_top[p], c, fSmall, AL_R); text(262, 127, g_hand_cat[p], c, fSmall, AL_R); break;
            default: text(58, 112, g_hand_top[p], c, fSmall, AL_L); text(58, 127, g_hand_cat[p], c, fSmall, AL_L); break;
            }
        }
        result_text(s);
        rrect(70, 148, 180, 40, 12, RGB(120, 96, 20), C_GOLD, 2);
        text(160, 151, g_nwin == 1 ? L"승리" : L"무승부", C_WHITE, fTiny, AL_C);
        {
            for (p = 0; p < g_np; p++) if (g_win[p]) break;
            if (g_nwin == 1) text(160, 164, pname(p), C_WHITE, fMid, AL_C);
            else { wcscpy(s, L""); for (p = 0; p < g_np; p++) if (g_win[p]) { if (s[0]) wcscat(s, L" · "); wcscat(s, pname(p)); } text(160, 165, s, C_WHITE, fSmall, AL_C); }
        }
    }
}

static void render_game(void)
{
    wchar_t s[96];
    int i, p;
    fill(0, 0, GW, GH, C_FELT);
    fill(0, 0, GW, 18, C_HEAD);
    text(6, 2, L"블라인드 포커", C_GOLD, fSmall, AL_L);
    if (g_phase == PH_END) wsprintfW(s, L"%d판 · 끝", g_round_no);
    else wsprintfW(s, L"%d판 · %d턴/4", g_round_no, g_turn + 1);
    text(GW - 32, 2, s, C_WHITE, fSmall, AL_R);
    rrect(GW - 26, 1, 24, 16, 6, C_FELT_L, C_FELT_L, 0);
    for (i = 0; i < 3; i++) fill(GW - 20, 5 + i * 4, 12, 2, C_WHITE);
    add_btn(GW - 30, 0, 30, 20, 100);

    if (S.view) { render_table_body(); goto buttons; }
    /* 줄 구분선 */
    for (i = 1; i < g_np; i++) fill(4, AREA_Y + i * row_h(), 240, 1, C_FELT_D);
    for (p = 0; p < g_np; p++) draw_player_row(p);

    /* 오른쪽: 덱 / 버림 */
    fill(250, 20, 70, 236, C_FELT_D);
    {
        int dx = 264, dy = 28, k, nshow = g_ndeck > 4 ? 4 : g_ndeck;
        for (k = 0; k < nshow; k++) draw_back(dx + 3 - k, dy + 3 - k, 40, 56);
        if (!g_ndeck) frame(dx, dy, 40, 56, 8, C_DIM, 1);
        wsprintfW(s, L"덱 %d", g_ndeck);
        text(dx + 20, dy + 62, s, C_WHITE, fSmall, AL_C);
    }
    {
        int dx = 264, dy = 120;
        if (g_ndisc) {
            Card c = g_disc[g_ndisc - 1];
            if (c.s & 8) draw_back(dx, dy, 40, 56);
            else draw_face(dx, dy, 40, 56, c);
        } else frame(dx, dy, 40, 56, 8, C_DIM, 1);
        wsprintfW(s, L"버림 %d", g_ndisc);
        text(dx + 20, dy + 62, s, C_WHITE, fSmall, AL_C);
    }

    /* 메시지 */
    fill(0, 257, GW, 30, C_HEAD);
    if (g_phase == PH_END) {
        result_text(s);
        text(GW / 2, 263, s, C_GOLD, fMid, AL_C);
    } else {
        text(GW / 2, 259, g_msg, C_WHITE, fSmall, AL_C);
        if (g_phase == PH_ACT && !is_cpu(g_cur)) {
            const wchar_t *q = P[g_cur].open[g_turn] ? L"유지 또는 교환" : L"공개 또는 교환";
            wsprintfW(s, L"%d번 카드: %s", g_turn + 1, q);
            text(GW / 2, 273, s, C_GOLD, fTiny, AL_C);
        } else if (g_msg2[0] && wcscmp(g_msg2, g_msg)) text(GW / 2, 273, g_msg2, C_GRAY, fTiny, AL_C);
    }

    /* 단추 */
buttons:
    if (g_phase == PH_ACT && !is_cpu(g_cur) && !g_menu) {
        int open = P[g_cur].open[g_turn];
        button(8, 290, 146, 27, open ? L"유지" : L"공개", open ? 2 : 1, 1, 1);
        button(166, 290, 146, 27, L"교환", 3, 0, g_ndeck > 0);
    } else if (g_phase == PH_END && !g_menu) {
        button(8, 290, 146, 27, L"다음 판", 10, 1, 1);
        button(166, 290, 146, 27, L"처음 화면", 11, 0, 1);
    }

    if (g_menu) {
        rrect(40, 50, 240, 214, 14, RGB(16, 52, 34), C_GOLD, 2);
        text(GW / 2, 58, L"메뉴", C_GOLD, fMid, AL_C);
        button(70, 82, 180, 30, L"계속하기", 20, 1, 1);
        button(70, 118, 180, 30, S.view ? L"줄 보기로 바꾸기" : L"테이블 보기로 바꾸기", 23, 0, 1);
        button(70, 154, 180, 30, L"이 판 새로 하기", 21, 0, 1);
        button(70, 190, 180, 30, L"처음 화면으로", 22, 0, 1);
        if (g_name[0][0] == L'나') { wsprintfW(s, L"전적 %d승 %d패 %d무", S.win, S.lose, S.draw); text(GW / 2, 232, s, C_GRAY, fTiny, AL_C); }
    }
}

/* ------------------------------------------------------------------ 화면: 처음 */
static void render_title(void)
{
    wchar_t s[64];
    Card c1 = { 0, 0 }, c2 = { 12, 1 };
    fill(0, 0, GW, GH, C_FELT);
    fill(0, 0, GW, 6, C_HEAD);
    draw_back(56, 22, 50, 70);
    draw_face(104, 16, 50, 70, c1);
    draw_face(152, 16, 50, 70, c2);
    draw_back(200, 22, 50, 70);
    text_sh(GW / 2, 96, L"블라인드 포커", C_GOLD, fHuge, AL_C);
    text(GW / 2, 128, L"BLIND POKER  v" VERSION, C_GRAY, fTiny, AL_C);
    button(60, 150, 200, 30, L"게임 시작", 1, 1, 1);
    button(60, 186, 200, 28, L"규칙 설정", 3, 0, 1);
    button(60, 220, 200, 28, L"규칙 보기", 4, 0, 1);
    button(60, 260, 98, 28, L"끝내기", 5, 0, 1);
    wsprintfW(s, L"%d승 %d패 %d무", S.win, S.lose, S.draw);
    text(212, 266, s, C_WHITE, fSmall, AL_C);
}

/* ------------------------------------------------------------------ 화면: 인원 고르기 */
static void render_setup(void)
{
    int i;
    wchar_t s[32];
    fill(0, 0, GW, GH, C_FELT);
    fill(0, 0, GW, 26, C_HEAD);
    text(GW / 2, 5, L"게임 시작", C_GOLD, fMid, AL_C);
    text(14, 38, L"인원", C_WHITE, fMid, AL_L);
    for (i = 2; i <= 4; i++) {
        int x = 90 + (i - 2) * 76, on = S.players == i;
        wsprintfW(s, L"%d명", i);
        rrect(x, 32, 68, 30, 10, on ? C_BTN2 : C_FELT_D, on ? C_GOLD : C_DIM, 1);
        text(x + 34, 38, s, on ? C_BTN_T : C_WHITE, fMid, AL_C);
        add_btn(x, 32, 68, 30, 40 + i);
    }
    for (i = 0; i < S.players; i++) {
        int y = 76 + i * 44, hum = i == 0 ? 1 : S.human[i];
        rrect(6, y, GW - 12, 38, 10, C_FELT_D, C_FELT_D, 0);
        wsprintfW(s, L"%d번 자리", i + 1);
        text(16, y + 11, s, C_WHITE, fMid, AL_L);
        if (i == 0) {
            text(GW - 20, y + 11, L"사람 (이 기기)", C_GOLD, fMid, AL_R);
        } else {
            rrect(130, y + 5, 86, 28, 9, hum ? C_BTN2 : C_FELT, hum ? C_GOLD : C_DIM, 1);
            text(173, y + 10, L"사람", hum ? C_BTN_T : C_GRAY, fMid, AL_C);
            rrect(222, y + 5, 86, 28, 9, !hum ? C_BTN2 : C_FELT, !hum ? C_GOLD : C_DIM, 1);
            text(265, y + 10, L"CPU", !hum ? C_BTN_T : C_GRAY, fMid, AL_C);
            add_btn(130, y + 5, 86, 28, 50 + i * 2);
            add_btn(222, y + 5, 86, 28, 51 + i * 2);
        }
    }
    text(GW / 2, 254, L"사람끼리는 기기 하나를 돌려 가며 합니다", C_GRAY, fTiny, AL_C);
    button(8, 278, 120, 34, L"돌아가기", 30, 0, 1);
    button(136, 278, 176, 34, L"시작!", 31, 1, 1);
}

/* ------------------------------------------------------------------ 화면: 설정 */
#define NSET 6
static const wchar_t *set_label(int i)
{
    static const wchar_t *L[NSET] = { L"화면 보기", L"최고 카드", L"덱", L"엎은 카드 교환 시", L"버린 카드", L"선(먼저 하기)" };
    return L[i];
}
static void set_value(int i, wchar_t *out)
{
    switch (i) {
    case 0: wcscpy(out, S.view ? L"테이블 (4방향)" : L"줄 보기"); break;
    case 1: wcscpy(out, S.ace_high ? L"A가 최고" : L"K가 최고"); break;
    case 2: {
        static const wchar_t *D[5] = { L"52장 A~K ×4", L"40장 A~10 ×4", L"22장 AJQK+조커", L"20장 A~10 ×2", L"ini 사용자" };
        wcscpy(out, D[S.deck]); break;
    }
    case 3: wcscpy(out, S.new_open ? L"새 카드 공개" : L"새 카드 엎음"); break;
    case 4: wcscpy(out, S.disc_open ? L"앞면 공개" : L"엎어서 버림"); break;
    default: wcscpy(out, S.first ? L"항상 1번 자리" : L"판마다 다음 사람"); break;
    }
}
static void set_change(int i, int d)
{
    switch (i) {
    case 0: S.view ^= 1; break;
    case 1: S.ace_high ^= 1; break;
    case 2: S.deck = (S.deck + 5 + d) % 5; break;
    case 3: S.new_open ^= 1; break;
    case 4: S.disc_open ^= 1; break;
    default: S.first ^= 1; break;
    }
    settings_save();
}
static void render_settings(void)
{
    int i;
    wchar_t v[48];
    fill(0, 0, GW, GH, C_FELT);
    fill(0, 0, GW, 26, C_HEAD);
    text(GW / 2, 5, L"규칙 설정", C_GOLD, fMid, AL_C);
    for (i = 0; i < NSET; i++) {
        int y = 32 + i * 37;
        int sel = (i == g_set_sel);
        rrect(6, y, GW - 12, 33, 10, sel ? C_FELT_L : C_FELT_D, sel ? C_GOLD : C_FELT_D, sel ? 2 : 1);
        text(14, y + 9, set_label(i), C_WHITE, fSmall, AL_L);
        set_value(i, v);
        text(GW - 34, y + 8, v, C_GOLD, fMid, AL_R);
        text(GW - 16, y + 8, L"▶", C_GRAY, fSmall, AL_C);
        add_btn(6, y, GW - 12, 33, 200 + i);
    }
    text(GW / 2, 256, L"줄을 누르면 바뀝니다 · 자동 저장 (blindpoker.ini)", C_GRAY, fTiny, AL_C);
    if ((S.deck == 3 || S.deck == 2) && S.players == 4) text(GW / 2, 269, S.deck == 3 ? L"20장 + 4명이면 교환은 4번까지만 됩니다" : L"22장 + 4명이면 교환은 6번까지만 됩니다", C_GOLD, fTiny, AL_C);
    button(90, 284, 140, 30, L"돌아가기", 30, 1, 1);
}

/* ------------------------------------------------------------------ 화면: 규칙 */
static void render_rules(void)
{
    static const wchar_t *R[] = {
        L"1. 2~4명에게 카드를 4장씩 엎어서 나눠 줍니다.",
        L"   (자기 카드도 남의 카드도 모릅니다)",
        L"2. 시작하면 모두 제일 왼쪽 카드를 공개합니다.",
        L"3. 1~4턴 동안 왼쪽부터 한 장씩, 차례로 정합니다.",
        L"   · 엎어진 카드 → [공개] 또는 [교환]",
        L"   · 공개된 카드 → [유지] 또는 [교환]",
        L"   교환: 덱에서 새 카드로 바꿉니다.",
        L"4. 4턴이 끝나면 모두 뒤집어 족보로 겨룹니다.",
        L"족보: 포 카드 > 조커즈 > 조커 스트레이트",
        L"  > 스트레이트 > 쓰리 카드 > 투 페어 > 원 페어",
        L"특수(22장 덱): 조커즈=조커·조커·A·K",
        L"  조커 스트레이트=J·Q·K·조커, 스트레이트=A·J·Q·K",
        L"  (스트레이트끼리: 같은 무늬 > 같은 색 > 보통)",
        L"카운팅은 직접! 공개된 카드와 버림 더미를 보세요.",
    };
    int i, n = sizeof(R) / sizeof(R[0]);
    fill(0, 0, GW, GH, C_FELT);
    fill(0, 0, GW, 26, C_HEAD);
    text(GW / 2, 5, L"규칙", C_GOLD, fMid, AL_C);
    for (i = 0; i < n; i++) text(8, 30 + i * 16, R[i], C_WHITE, fSmall, AL_L);
    button(90, 282, 140, 30, L"돌아가기", 30, 1, 1);
}

static void render(void)
{
    g_nbtn = 0;
    switch (g_screen) {
    case SC_TITLE: render_title(); break;
    case SC_SETUP: render_setup(); break;
    case SC_SETTINGS: render_settings(); break;
    case SC_RULES: render_rules(); break;
    default: render_game(); break;
    }
}

/* ------------------------------------------------------------------ 입력 */
static void click(int id)
{
    if (g_screen == SC_TITLE) {
        if (id == 1) g_screen = SC_SETUP;
        else if (id == 3) { g_screen = SC_SETTINGS; g_set_sel = 0; }
        else if (id == 4) g_screen = SC_RULES;
        else if (id == 5) g_quit = 1;
        g_focus = -1;
        return;
    }
    if (g_screen == SC_SETUP) {
        if (id >= 42 && id <= 44) { S.players = id - 40; settings_save(); }
        else if (id >= 50 && id < 50 + MAXP * 2) { S.human[(id - 50) / 2] = ((id - 50) % 2) == 0; settings_save(); }
        else if (id == 30) { g_screen = SC_TITLE; g_focus = -1; }
        else if (id == 31) start_game();
        return;
    }
    if (g_screen == SC_SETTINGS || g_screen == SC_RULES) {
        if (id == 30) { g_screen = SC_TITLE; g_focus = -1; }
        else if (id >= 200 && id < 200 + NSET) { g_set_sel = id - 200; set_change(g_set_sel, 1); }
        return;
    }
    /* 게임 */
    if (g_menu) {
        if (id == 20) g_menu = 0;
        else if (id == 21) { g_round_no--; new_round(); }
        else if (id == 22) { g_menu = 0; g_screen = SC_TITLE; }
        else if (id == 23) { S.view ^= 1; settings_save(); g_menu = 0; }
        g_focus = -1;
        return;
    }
    if (id == 100) { g_menu = 1; g_focus = -1; return; }
    if (g_phase == PH_ACT && !is_cpu(g_cur)) {
        if (id == 1) do_action(ACT_REVEAL);
        else if (id == 2) do_action(ACT_KEEP);
        else if (id == 3) do_action(ACT_SWAP);
    } else if (g_phase == PH_END) {
        if (id == 10) new_round();
        else if (id == 11) { g_screen = SC_TITLE; g_focus = -1; }
    }
}

static void tap(int x, int y)
{
    int i;
    for (i = g_nbtn - 1; i >= 0; i--) {
        Btn *b = &g_btn[i];
        if (x >= b->x - 2 && y >= b->y - 2 && x < b->x + b->w + 2 && y < b->y + b->h + 2) { click(b->id); return; }
    }
    /* 게임 중 노란 테두리 카드를 누르면 공개/유지 */
    if (g_screen == SC_GAME && !g_menu && g_phase == PH_ACT && !is_cpu(g_cur)) {
        int cx, cy, cw, ch, sd;
        card_rect(g_cur, g_turn, &cx, &cy, &cw, &ch, &sd);
        if (x >= cx && x < cx + cw && y >= cy && y < cy + ch)
            do_action(P[g_cur].open[g_turn] ? ACT_KEEP : ACT_REVEAL);
    }
}

enum { K_UP = 1, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_BACK, K_SOFTL, K_SOFTR };
static void key(int k)
{
    int n = g_nbtn;
    if (g_screen == SC_SETTINGS) {
        if (k == K_UP) { g_set_sel = (g_set_sel + NSET - 1) % NSET; return; }
        if (k == K_DOWN) { g_set_sel = (g_set_sel + 1) % NSET; return; }
        if (k == K_LEFT) { set_change(g_set_sel, -1); return; }
        if (k == K_RIGHT || k == K_OK) { set_change(g_set_sel, 1); return; }
        if (k == K_BACK || k == K_SOFTR || k == K_SOFTL) { g_screen = SC_TITLE; g_focus = -1; return; }
        return;
    }
    if (g_screen == SC_RULES) { g_screen = SC_TITLE; g_focus = -1; return; }
    if (g_screen == SC_SETUP) {
        if (k == K_BACK || k == K_SOFTR) { g_screen = SC_TITLE; g_focus = -1; return; }
        if (k == K_SOFTL) { start_game(); return; }
    }
    if (g_screen == SC_GAME && !g_menu) {
        if (k == K_BACK) { g_menu = 1; g_focus = -1; return; }
        if (g_phase == PH_ACT && !is_cpu(g_cur)) {
            int open = P[g_cur].open[g_turn];
            if (k == K_SOFTL) { do_action(open ? ACT_KEEP : ACT_REVEAL); return; }
            if (k == K_SOFTR) { do_action(ACT_SWAP); return; }
        } else if (g_phase == PH_END) {
            if (k == K_SOFTL) { new_round(); return; }
            if (k == K_SOFTR) { g_screen = SC_TITLE; g_focus = -1; return; }
        }
    } else if (g_screen == SC_GAME && g_menu && k == K_BACK) { g_menu = 0; g_focus = -1; return; }
    if (g_screen == SC_TITLE && k == K_BACK) { g_quit = 1; return; }
    if (g_screen == SC_TITLE && k == K_SOFTL) { g_screen = SC_SETUP; return; }
    /* 방향키로 단추 고르기 */
    {
        int first = 0, cnt;
        if (g_screen == SC_GAME && n > 0 && g_btn[0].id == 100) first = 1;   /* ≡ 단추 제외 */
        cnt = n - first;
        if (cnt <= 0) return;
        if (k == K_UP || k == K_LEFT) { g_focus = (g_focus < first) ? n - 1 : (g_focus - first + cnt - 1) % cnt + first; return; }
        if (k == K_DOWN || k == K_RIGHT) { g_focus = (g_focus < first) ? first : (g_focus - first + 1) % cnt + first; return; }
        if (k == K_OK) {
            if (g_focus >= first && g_focus < n) click(g_btn[g_focus].id);
            else if (g_screen == SC_GAME && g_phase == PH_ACT && !is_cpu(g_cur)) do_action(P[g_cur].open[g_turn] ? ACT_KEEP : ACT_REVEAL);
            else if (g_screen == SC_GAME && g_phase == PH_END) new_round();
            else g_focus = first;
        }
    }
}

/* 40ms 마다. 다시 그려야 하면 1 */
static int tick(void)
{
    DWORD t = now();
    int busy = anims_busy();
    if (g_screen != SC_GAME) return 0;
    if (g_menu) return busy;
    if (busy || (long)(t - g_wait) < 0) return 1;
    switch (g_phase) {
    case PH_START:
        if (g_dealing) { g_dealing = 0; g_phase = PH_ACT; g_msg2[0] = 0; turn_msg(); }
        else advance();
        if (g_phase == PH_ACT && is_cpu(g_cur)) g_wait = t + 650;
        return 1;
    case PH_ACT:
        if (is_cpu(g_cur)) { do_action(cpu_choose()); return 1; }
        return 0;
    case PH_SHOW:
        g_phase = PH_END;
        set_msg(L"", L"");
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ 창 */
#ifndef PREVIEW_LINUX
#ifdef _WIN32_WCE
#define GDIFLUSH()
#else
#define GDIFLUSH() GdiFlush()
#endif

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
    /* 정수 배로 (흐림 방지) */
    if (dstW >= GW * 2 && dstH >= GH * 2) { dstW = GW * 2; dstH = GH * 2; }
    else if (dstW >= GW && dstH >= GH) { dstW = GW; dstH = GH; }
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
    dib = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
    memdc = CreateCompatibleDC(dc);
    olddib = (HBITMAP)SelectObject(memdc, dib);
    ReleaseDC(hwnd, dc);
}
static void redraw(void)
{
    render();
    GDIFLUSH();
    InvalidateRect(hwnd, NULL, FALSE);
}
static void fullscreen(void)
{
#ifdef _WIN32_WCE
    SHFullScreen(hwnd, SHFS_HIDETASKBAR | SHFS_HIDESIPBUTTON | SHFS_HIDESTARTICON);
    MoveWindow(hwnd, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), TRUE);
#endif
}

#ifdef _WIN32_WCE
typedef BOOL (WINAPI *PFN_ALLKEYS)(BOOL);
static PFN_ALLKEYS pAllKeys;
static int hotkeys_on, allkeys_on;
#endif
static void keys_setup(void)
{
#ifdef _WIN32_WCE
    HMODULE m = LoadLibraryW(L"coredll.dll");
    if (m) pAllKeys = (PFN_ALLKEYS)GetProcAddressW(m, L"AllKeys");
#endif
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
static int mapkey(WPARAM vk)
{
    switch (vk) {
    case VK_UP: return K_UP;
    case VK_DOWN: return K_DOWN;
    case VK_LEFT: return K_LEFT;
    case VK_RIGHT: return K_RIGHT;
    case VK_RETURN: case VK_SPACE: return K_OK;
    case VK_BACK: case VK_ESCAPE: return K_BACK;
    case VK_F1: case 'Q': return K_SOFTL;
    case VK_F2: case 'W': return K_SOFTR;
    }
    return 0;
}
static void after_input(HWND h)
{
    redraw();
    if (g_quit) DestroyWindow(h);
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) { fullscreen(); softkeys(h, 1); } else softkeys(h, 0);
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
    case WM_LBUTTONDOWN: {
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        if (dstW > 0 && dstH > 0 && x >= dstX && y >= dstY && x < dstX + dstW && y < dstY + dstH) {
            g_focus = -1;
            tap((x - dstX) * GW / dstW, (y - dstY) * GH / dstH);
            after_input(h);
        }
        return 0;
    }
    case WM_HOTKEY:
        if (wp == 0xB001 || wp == 0xB002) { key(wp == 0xB001 ? K_SOFTL : K_SOFTR); after_input(h); return 0; }
        break;
    case WM_KEYUP:
        return 0;
    case WM_KEYDOWN: {
        int k;
#ifdef _WIN32_WCE
        if (wp == VK_F4) { softkeys(h, 0); DestroyWindow(h); return 0; }
        if (wp == VK_F3) return 0;
#endif
        k = mapkey(wp);
        if (k) { key(k); after_input(h); }
        return 0;
    }
    case WM_TIMER:
        if (tick()) redraw();
        return 0;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        softkeys(h, 0);
        KillTimer(h, 1);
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
    (void)hp; (void)cmd;

    hwnd = FindWindowW(CLS, NULL);
    if (hwnd) { SetForegroundWindow(hwnd); return 0; }
    srand(GetTickCount());
    ini_path();
    settings_load();

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hi;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = CLS;
#ifndef _WIN32_WCE
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
#endif
    RegisterClassW(&wc);

#ifdef _WIN32_WCE
    hwnd = CreateWindowW(CLS, L"블라인드 포커", WS_VISIBLE, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, hi, NULL);
#else
    {
        RECT r;
        r.left = 0; r.top = 0; r.right = GW * 2; r.bottom = GH * 2;
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        hwnd = CreateWindowW(CLS, L"블라인드 포커 (PC 테스트판)", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, hi, NULL);
    }
#endif
    if (!hwnd) return 1;
    keys_setup();
    fTiny = mkfont(11, 0);
    fSmall = mkfont(12, 0);
    fMid = mkfont(15, 1);
    fBig = mkfont(18, 1);
    fHuge = mkfont(26, 1);
    fRank = mkfont(17, 1);
    create_dib();
    if (!bits) return 1;
    calc_dst();
    fullscreen();
    redraw();
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    SetTimer(hwnd, 1, 40, NULL);
    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    SelectObject(memdc, olddib);
    DeleteObject(dib);
    DeleteDC(memdc);
    DeleteObject(fTiny); DeleteObject(fSmall); DeleteObject(fMid); DeleteObject(fBig); DeleteObject(fHuge); DeleteObject(fRank);
    return 0;
}
#endif /* PREVIEW_LINUX */
