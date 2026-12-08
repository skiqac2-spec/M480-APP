/* 화면들: 타이틀, 메뉴, 저장/불러오기, 설정, 상태, 도구, 상점, 여관, 지도, 던전, 게임 오버, 엔딩 */
#include <stdio.h>
#include "nv.h"
#include <stdlib.h>

void nv_select_game(void);
int nv_ngames(void);
void nv_quit(void);

static int ret_mode, sel, sub, msgt;
static wchar_t msg[96];

static void flash_msg(const wchar_t *m) { w_cpy(msg, m, 96); msgt = 40; }
void ui_msg_clear(void) { msgt = 0; }

/* ---------- 공용: 목록 창 ---------- */
/* 마지막으로 그린 메뉴 상자 (터치를 그린 자리 그대로 판정하려고) */
static int lmb_x, lmb_y, lmb_w, lmb_n = -1, lmb_top;
static void menu_box(int x, int y, int w, const wchar_t **it, int n, int s, const wchar_t *title)
{
    int i, top = title ? 20 : 6, h = top + n * 20 + 6 + (ui_skin() ? 8 : 0);
    lmb_x = x; lmb_y = y; lmb_w = w; lmb_n = n; lmb_top = top;
    win(x, y, w, h);
    if (title) text(x + w / 2, y + 4, title, C_YEL, T_CENTER | T_SHADOW);
    for (i = 0; i < n; i++) {
        int ry = y + top + i * 20;
        if (i == s) { win_sel(x + 4, ry, w - 8, 18); cursor(x + 8, ry + 3, C_WHITE); }
        text(x + 22, ry + 1, it[i], C_WHITE, T_MID | T_SHADOW);
    }
}
static int menu_hit(int x, int y, int w, int n, int title, int tx, int ty)
{
    int top = title ? 20 : 6, i;
    if (lmb_n == n) { x = lmb_x; y = lmb_y; w = lmb_w; top = lmb_top; }   /* 실제로 그린 자리 */
    if (tx < x - 8 || tx >= x + w + 8) return -1;
    if (ty < y + top - 6 || ty >= y + top + n * 20 + 6) return -1;
    i = (ty - y - top) / 20;
    if (i < 0) i = 0;
    if (i >= n) i = n - 1;
    return i;
}
/* 원작 메뉴 바탕 (금속판 + 보라 십자) */
static void menu_bg(void)
{
    Img *b = ui_img(L"menu_bg"), *f = ui_img(L"menu_fx");
    if (b) { img_draw(b, 0, 0, 1, 256); if (f) img_draw(f, 0, 0, 0, 120); blend(0, 0, GW, GH, RGB565(6, 8, 20), 120); }
    else { int j; for (j = 0; j < GH; j++) fill(0, j, GW, 1, RGB565(12 + j / 10, 14 + j / 12, 40 + j / 5)); }
}
/* 아군 얼굴판 (원작 HP 판) */
static void plate(Member *m, int x, int y, int hl)
{
    wchar_t nm[40];
    Img *pl;
    int bw = 45, f;
    w_cpy(nm, L"plate_", 40); w_cat(nm, member_name(m, 0), 40);
    pl = ui_img(nm);
    if (pl) img_draw(pl, x, y, m->hp <= 0 ? 2 : 0, 256);
    else { pl = ui_img(L"plate_빈칸"); if (pl) img_draw(pl, x, y, 0, 256); else win(x, y, 99, 48); text(x + 8, y + 6, member_name(m, 0), C_WHITE, T_SHADOW); }
    f = m->mhp > 0 ? m->hp * bw / m->mhp : 0;
    if (f < 0) f = 0;
    fill(x + 51, y + 25, f, 4, m->hp * 4 < m->mhp ? RGB565(255, 90, 60) : RGB565(80, 230, 140)); fill(x + 51, y + 25, f, 1, C_WHITE);
    f = m->msp > 0 ? m->sp * bw / m->msp : 0;
    fill(x + 51, y + 41, bw, 2, RGB565(20, 20, 40)); fill(x + 51, y + 41, f, 2, RGB565(90, 160, 255));
    if (hl) box(x, y, 99, 48, RGB565(120, 230, 255));
}
static void gradient(void)
{
    int j;
    if (ui_skin()) { menu_bg(); return; }
    for (j = 0; j < GH; j++) fill(0, j, GW, 1, RGB565(12 + j / 10, 14 + j / 12, 40 + j / 5));
}

/* ---------- 진행 위치 ---------- */
int cur_node = -1, dun_step;
static int dun_battle, dun_walk, map_sel;
int in_dungeon(void) { return dun_battle; }

static int node_visible(int i)
{
    const wchar_t *c = nodes[i].cond;
    if (!c[0]) return 1;
    if (c[0] == '!') return flag_get(c + 1) == 0;
    return flag_get(c) != 0;
}
static void draw_under(int m);

/* ---------- 저장 ---------- */
typedef struct {
    u32 magic;
    int ver, used;
    wchar_t info[64];
    int where, node, step;
    State st;
    VnSave vn;
} SaveData;
#define SMAGIC 0x5356564E
static SaveData sd;
static void slot_path(int s, wchar_t *p)
{
    wchar_t n[16];
    w_fmt(n, 16, L"save%d.sav", s);
    w_cpy(p, game_dir, 260);
    w_cat(p, n, 260);
}
static int read_slot(int s, SaveData *d)
{
    wchar_t p[260];
    void *f;
    int ok;
    slot_path(s, p);
    f = plat_fopen(p);
    if (!f) return 0;
    ok = plat_fread(f, d, sizeof(*d)) == sizeof(*d) && d->magic == SMAGIC && d->ver == 1;
    plat_fclose(f);
    return ok;
}
int save_slot(int s)
{
    wchar_t p[260];
    void *f;
    Member *lead = S.nparty ? &S.mem[S.party[0]] : NULL;
    const wchar_t *place = L"";
    memset(&sd, 0, sizeof(sd));
    sd.magic = SMAGIC; sd.ver = 1; sd.used = 1;
    sd.where = ret_mode == M_MAP ? 1 : ret_mode == M_DUNGEON ? 2 : 0;
    if (s == 0) sd.where = mode == M_MAP ? 1 : mode == M_DUNGEON ? 2 : sd.where;
    if (rpg_active()) sd.where = 3;
    sd.node = cur_node; sd.step = dun_step;
    sd.st = S;
    vn_save_state(&sd.vn);
    if (sd.where && cur_node >= 0) place = nodes[cur_node].name;
    else place = sd.vn.bg;
    if (sd.where == 1) place = L"지도";
    if (sd.where == 3) place = L"월드";
    if (sd.where == 2 && cur_node >= 0) place = nodes[cur_node].name;
    if (lead) w_fmt(sd.info, 64, L"%s Lv%d  %d%s  %s", mdefs[lead->def].name, lead->lv, S.gold, G.money, place);
    else w_fmt(sd.info, 64, L"%s", place);
    slot_path(s, p);
    f = plat_fcreate(p);
    if (!f) return 0;
    plat_fwrite(f, &sd, sizeof(sd));
    if (sd.where == 3) plat_fwrite(f, rpg_state(), rpg_save_size());
    plat_fclose(f);
    return 1;
}
int slot_info(int s, wchar_t *out, int max)
{
    SaveData *d = (SaveData *)malloc(sizeof(SaveData));
    int ok;
    if (!d) return 0;
    ok = read_slot(s, d);
    if (ok) w_cpy(out, d->info, max); else w_cpy(out, L"- 비어 있음 -", max);
    free(d);
    return ok;
}
int load_slot(int s)
{
    if (!read_slot(s, &sd)) return 0;
    S = sd.st;
    if (sd.where == 3) {
        wchar_t p[260];
        void *f;
        slot_path(s, p);
        f = plat_fopen(p);
        if (f) { plat_fseek(f, sizeof(sd)); plat_fread(f, rpg_state(), rpg_save_size()); plat_fclose(f); }
        vn_reset();
        rpg_after_load(3);
        return 1;
    }
    cur_node = sd.node; dun_step = sd.step; dun_battle = 0;
    if (sd.where == 1) { vn_reset(); ui_open_map(); }
    else if (sd.where == 2 && cur_node >= 0) { vn_reset(); play_bgm_name(nodes[cur_node].bgm[0] ? nodes[cur_node].bgm : G.map_bgm); set_mode(M_DUNGEON); sel = 0; }
    else vn_load_state(&sd.vn);
    return 1;
}
void auto_save(void) { int rm = ret_mode; ret_mode = mode; save_slot(0); ret_mode = rm; }
static int any_save(void)
{
    int i;
    SaveData *d = (SaveData *)malloc(sizeof(SaveData));
    int ok = 0;
    if (!d) return 0;
    for (i = 0; i < 4 && !ok; i++) ok = read_slot(i, d);
    free(d);
    return ok;
}

/* ---------- 타이틀 ---------- */
static const wchar_t *tmenu[6];
static int tact[8], ntm;
enum { TA_NEW, TA_LOAD, TA_CFG, TA_GAMES, TA_QUIT, TA_STORY };
static int tphase;            /* 원작식 타이틀: 0 PRESS START, 1 메뉴 */
static int tlogo(void) { return G.title_text; }      /* 새 타이틀 화면 (밝은 배경 + 제목 글자 + PRESS START) */
void ui_title_enter(void)
{
#ifdef RPGDBG
    { static int once; extern char *getenv(const char *); const char *e = getenv("NVSCRIPT");
      const char *st = getenv("NVSTORY");
      if (st && !once) { once = 1; rpg_story_start(atoi(st)); return; }
      if (e && !once) { wchar_t w[64]; int i; once = 1; for (i = 0; e[i] && i < 63; i++) w[i] = (wchar_t)(unsigned char)e[i]; w[i] = 0; vn_reset(); vn_start(w, NULL); set_mode(M_VN); return; } }
#endif
    ntm = 0;
    tphase = 1;                   /* 원작처럼 바로 메뉴 */
    tmenu[ntm] = L"처음부터"; tact[ntm++] = TA_NEW;
    if (any_save()) { tmenu[ntm] = L"이어하기"; tact[ntm++] = TA_LOAD; }
    if (rpg_story_count() > 0) { tmenu[ntm] = L"스토리 모드"; tact[ntm++] = TA_STORY; }
    tmenu[ntm] = L"설정"; tact[ntm++] = TA_CFG;
    if (nv_ngames() > 1) { tmenu[ntm] = L"다른 게임"; tact[ntm++] = TA_GAMES; }
    tmenu[ntm] = L"끝내기"; tact[ntm++] = TA_QUIT;
    sel = ntm > 1 && tact[1] == TA_LOAD ? 1 : 0;
    vn_reset();
    cur_node = -1; dun_battle = 0;
    play_bgm_name(G.title_bgm[0] ? G.title_bgm : NULL);
    set_mode(M_TITLE);
}
static void new_game(void)
{
    wchar_t pl[96], *p[4];
    int n, i;
    memset(&S, 0, sizeof(S));
    S.gold = G.gold0;
    w_cpy(pl, G.party, 96);
    n = w_split(pl, ',', p, 4);
    for (i = 0; i < n; i++) {
        int d = find_mdef(p[i]);
        if (d < 0) err_add(L"game.txt 파티: party.txt 에 '%s' 없음", p[i]);
        else member_join(d);
    }
    vn_reset();
    cur_node = -1;
    vn_from_map = 0;
    if (G.rpg && rpg_available()) { rpg_new_game(); return; }
    vn_start(G.start, NULL);
}
/* ---------- 스토리 모드: 전투 없이 이야기만 ---------- */
static int sst, stop;
#define ST_ROWS 11
#define ST_Y 38
#define ST_H 22
static void story_open(void) { sst = 0; stop = 0; se_ok(); set_mode(M_STORY); }
static void story_render(void)
{
    int i, n = rpg_story_count();
    gradient();
    blend(0, 0, GW, 32, RGB565(60, 25, 110), 220);
    text(GW / 2, 7, L"스토리 모드 — 전투 없이 이야기만", C_WHITE, T_CENTER | T_SHADOW);
    for (i = 0; i < ST_ROWS && stop + i < n; i++) {
        int k = stop + i, y = ST_Y + i * ST_H;
        wchar_t t[80];
        if (k == sst) { blend(6, y - 1, GW - 12, ST_H - 2, RGB565(150, 70, 220), 200); box(6, y - 1, GW - 12, ST_H - 2, RGB565(240, 200, 255)); }
        else blend(6, y - 1, GW - 12, ST_H - 2, C_BLACK, 90);
        w_fmt(t, 80, L"%d. %s", k + 1, rpg_story_title(k));
        text(14, y + 2, t, k == sst ? C_WHITE : RGB565(220, 210, 235), T_SHADOW);
    }
    if (stop > 0) text(GW - 14, ST_Y - 4, L"\x25B2", C_YEL, T_RIGHT);
    if (stop + ST_ROWS < n) text(GW - 14, ST_Y + ST_ROWS * ST_H - 6, L"\x25BC", C_YEL, T_RIGHT);
    text(GW / 2, GH - 20, L"○ 여기부터 보기   × 돌아가기", RGB565(220, 210, 235), T_CENTER | T_SHADOW);
}
static void story_fix(void)
{
    int n = rpg_story_count();
    if (sst < 0) sst = 0;
    if (sst >= n) sst = n - 1;
    if (sst < stop) stop = sst;
    if (sst >= stop + ST_ROWS) stop = sst - ST_ROWS + 1;
}
static void story_key(int k)
{
    if (k == K_UP) { sst--; se_cur(); }
    else if (k == K_DOWN) { sst++; se_cur(); }
    else if (k == K_LEFT) { sst -= ST_ROWS; se_cur(); }
    else if (k == K_RIGHT) { sst += ST_ROWS; se_cur(); }
    else if (k == K_OK) { se_ok(); rpg_story_start(sst); return; }
    else if (k == K_BACK) { se_cancel(); ui_title_enter(); set_mode(M_TITLE); return; }
    story_fix();
}
static void story_tap(int x, int y)
{
    int r;
    (void)x;
    if (y < ST_Y - 4) { if (stop > 0) { sst = stop - 1; story_fix(); se_cur(); } return; }
    if (y >= GH - 26) { story_key(K_BACK); return; }
    r = (y - ST_Y) / ST_H;
    if (r >= ST_ROWS) { sst = stop + ST_ROWS; story_fix(); se_cur(); return; }
    if (stop + r == sst) story_key(K_OK); else { sst = stop + r; story_fix(); se_cur(); }
}
static void title_do(int i)
{
    se_ok();
    switch (tact[i]) {
    case TA_NEW: new_game(); break;
    case TA_LOAD: ui_open_saveload(0, M_TITLE); break;
    case TA_CFG: ret_mode = M_TITLE; sub = 0; set_mode(M_CONFIG); break;
    case TA_GAMES: nv_select_game(); break;
    case TA_STORY: story_open(); break;
    case TA_QUIT:
#ifdef RPGDBG
        fprintf(stderr, "TITLE-QUIT\n");
#endif
        nv_quit(); break;
    }
}
static int tmenu_x(void) { return GW / 2 - 60; }
static int tmenu_y(void) { return GH - 26 - ntm * 20 - 20; }
/* 원작 타이틀처럼: 밝은 하늘 배경 + 가운데 로고 + 아래 메뉴 막대 */
#define TM_W 150
#define TM_H 21
/* 원작 타이틀 배치: 도시 배경, 가운데 위 제목, 왼쪽 아래 메뉴 (제목은 엔진 글꼴로 직접 — 원작 로고 그림은 쓰지 않음) */
#define TM_X 22
#define TM_H2 20
static int tm_y0b(void) { return GH - 26 - ntm * TM_H2; }
static void glow_text(int x, int y, const wchar_t *t, u16 glow, u16 fg, int fl)
{
    int dx, dy;
    for (dy = -1; dy <= 1; dy++) for (dx = -1; dx <= 1; dx++) if (dx || dy) text(x + dx, y + dy, t, glow, fl);
    text(x, y, t, fg, fl);
}
static void title_render(void)
{
    Img *b = G.title_bg[0] ? img_get(L"bg", G.title_bg, FIT_COVER, GW, GH) : NULL;
    int i;
    if (b) img_draw(b, 0, 0, 0, 256); else gradient();
    if (!tlogo()) {
        if (G.title_text) {
            int st[3], ln[3], n = wrap_text(G.title, GW - 20, T_BIG, st, ln, 3);
            for (i = 0; i < n; i++) textn(GW / 2 - plat_text_w(G.title + st[i], ln[i], T_BIG) / 2, GH / 5 + i * 28, G.title + st[i], ln[i], C_WHITE, T_BIG | T_SHADOW);
        }
        menu_box(tmenu_x(), tmenu_y(), 120, tmenu, ntm, sel, NULL);
        return;
    }
    blend(0, 0, GW, GH, RGB565(200, 215, 240), 70);               /* 원작처럼 흐린 하늘빛 */
    {   /* 제목 */
        int st[3], ln[3], n = wrap_text(G.title, GW - 40, T_BIG, st, ln, 3), k, ty = 62 - n * 15;
        for (k = 0; k < n; k++) {
            wchar_t t[64]; int m = ln[k] < 63 ? ln[k] : 63;
            wmemcpy(t, G.title + st[k], m); t[m] = 0;
            glow_text(GW / 2, ty + k * 32, t, RGB565(110, 40, 150), C_WHITE, T_CENTER | T_BIG);
        }
    }
    {   /* 메뉴 뒤 은은한 그림자 (오른쪽으로 갈수록 옅게) */
        int x2, y0 = tm_y0b() - 6, h = ntm * TM_H2 + 10;
        for (x2 = 0; x2 < 170; x2 += 10) blend(x2, y0, 10, h, RGB565(20, 10, 30), 150 - x2 * 150 / 170);
    }
    for (i = 0; i < ntm; i++) {                                    /* 왼쪽 아래 메뉴 */
        int y = tm_y0b() + i * TM_H2, on = i == sel, w;
        if (on) {
            w = plat_text_w(tmenu[i], -1, 0);
            fill(TM_X + w + 8, y + 8, GW - TM_X - w - 8, 1, RGB565(255, 230, 120));       /* 오른쪽으로 뻗는 빛줄기 */
            glow_text(TM_X, y, tmenu[i], RGB565(255, 60, 110), C_WHITE, 0);
        } else glow_text(TM_X, y, tmenu[i], RGB565(90, 20, 50), RGB565(235, 170, 185), 0);
    }
    text(GW - 6, GH - 16, L"SCH-M480 이식판", RGB565(70, 70, 90), T_RIGHT);
}

/* ---------- 메뉴 ---------- */
static const wchar_t *mmenu[] = { L"상태", L"도구", L"저장", L"불러오기", L"설정", L"대사 기록", L"타이틀로", L"닫기" };
#define NMM 8
void ui_open_menu(int ret) { ret_mode = ret; sel = 0; se_ok(); set_mode(M_MENU); }
static void back_to(int m)
{
    if (m == M_VN) set_mode(M_VN);
    else if (m == M_TITLE) ui_title_enter();
    else set_mode(m);
}
static int ms;   /* 상태 화면에서 볼 사람 */
static void menu_do(int i)
{
    se_ok();
    switch (i) {
    case 0: if (S.nparty) { ms = 0; set_mode(M_STATUS); } break;
    case 1: sub = 0; sel = 0; set_mode(M_ITEMS); break;
    case 2: ui_open_saveload(1, ret_mode); break;
    case 3: ui_open_saveload(0, ret_mode); break;
    case 4: sub = 0; set_mode(M_CONFIG); break;
    case 5: if (ret_mode == M_VN) set_mode(M_LOG); break;
    case 6: snd_stop_all(); cur_bgm[0] = 0; ui_title_enter(); break;
    case 7: back_to(ret_mode); break;
    }
}

/* ---------- 저장/불러오기 ---------- */
static int sl_save, sl_ret, sl_first, sl_from_menu;
static wchar_t sl_info[4][64];
static int sl_used[4];
void ui_open_saveload(int save, int ret)
{
    int i;
    sl_save = save; sl_ret = ret;
    sl_from_menu = mode == M_MENU;
    if (!sl_from_menu) ret_mode = ret;
    sl_first = save ? 1 : 0;
    for (i = 0; i < 4; i++) sl_used[i] = slot_info(i, sl_info[i], 64);
    sel = sl_first;
    set_mode(M_SAVELOAD);
}
static void sl_do(int s)
{
    if (sl_save) {
        if (save_slot(s)) { se_ok(); flash_msg(L"저장했습니다."); sl_used[s] = slot_info(s, sl_info[s], 64); }
        else flash_msg(L"저장하지 못했습니다!");
    } else {
        if (!sl_used[s]) { se_cancel(); return; }
        se_ok();
        load_slot(s);
    }
}
static void sl_back(void)
{
    se_cancel();
    if (sl_ret == M_TITLE) ui_title_enter();
    else if (sl_from_menu) { set_mode(M_MENU); sel = sl_save ? 2 : 3; }
    else if (sl_ret == M_VN) vn_resume();
    else back_to(sl_ret);
}
static int sl_from_cmd;
static void sl_render(void)
{
    int i;
    draw_under(sl_ret == M_TITLE ? M_TITLE : ret_mode);
    blend(0, 0, GW, GH, C_BLACK, 120);
    win(8, 8, GW - 16, 26);
    text(GW / 2, 13, sl_save ? L"어디에 저장할까요?" : L"무엇을 불러올까요?", C_YEL, T_CENTER | T_MID | T_SHADOW);
    for (i = sl_first; i < 4; i++) {
        int y = 44 + (i - sl_first) * 50;
        wchar_t t[16];
        win(8, y, GW - 16, 46);
        if (i == sel) win_sel(12, y + 3, GW - 24, 40);
        if (i == 0) w_cpy(t, L"자동 저장", 16); else w_fmt(t, 16, L"기록 %d", i);
        text(18, y + 6, t, i == sel ? C_WHITE : ui_name, T_MID | T_SHADOW);
        text(18, y + 26, sl_info[i], sl_used[i] ? C_WHITE : C_GRAY, T_SHADOW);
    }
    text(GW / 2, GH - 18, L"결정: 고르기   뒤로: 닫기", C_GRAY, T_CENTER | T_SHADOW);
    (void)sl_from_cmd;
}

/* ---------- 설정 ---------- */
#define NCFG 11   /* 마지막 = 돌아가기 */
#define CFG_ROW 24
static const wchar_t *cfgn[] = { L"글자 속도", L"자동 진행 빠르기", L"음악 크기", L"효과음 크기", L"음성 크기",
                                 L"화면 터치 버튼", L"터치 버튼 크기", L"터치 버튼 진하기", L"키 설정", L"초당 그림 수 표시", L"돌아가기" };
static int keyscr, ksel;          /* 키 설정 화면 */
static int *cfgv(int i) { return i == 0 ? &cfg_speed : i == 1 ? &cfg_auto : i == 2 ? &cfg_bgm : i == 3 ? &cfg_se : i == 4 ? &cfg_voice : i == 5 ? &cfg_pad : i == 6 ? &cfg_pad_size : &cfg_pad_alpha; }
static void cfg_range(int i, int *mn, int *mx) { if (i < 2) { *mn = 1; *mx = 5; } else if (i < 5) { *mn = 0; *mx = 10; } else if (i == 5) { *mn = 0; *mx = 1; } else { *mn = 0; *mx = 2; } }
static void cfg_adj(int d)
{
    int *v, mx, mn;
    if (sub == 8) { keyscr = 1; ksel = 0; se_ok(); return; }
    if (sub == 9) { cfg_fps ^= 1; input_save(); se_cur(); return; }
    if (sub > NCFG - 2) return;
    v = cfgv(sub);
    cfg_range(sub, &mn, &mx);
    if (sub == 5) *v ^= 1;
    else { *v += d; if (*v < mn) *v = mn; if (*v > mx) *v = mx; }
    snd_setvol(cfg_bgm, cfg_se);
    snd_setvoice(cfg_voice);
    if (sub >= 5) input_save();
    se_cur();
}
static void cfg_close(void) { cfg_save(); input_save(); se_cancel(); keyscr = 0; key_capture = -1; if (ret_mode == M_TITLE) ui_title_enter(); else { set_mode(M_MENU); sel = 4; } }
static void keys_render(void)
{
    int i;
    win(8, 8, GW - 16, GH - 16);
    text(GW / 2, 14, L"키 설정", C_YEL, T_CENTER | T_MID | T_SHADOW);
    for (i = 0; i <= NKA; i++) {
        int y = 36 + i * 24;
        if (i == ksel) win_sel(12, y - 2, GW - 24, 22);
        if (i < NKA) {
            wchar_t a[24], b[24], t[52];
            text(22, y + 2, ka_name[i], C_WHITE, T_SHADOW);
            if (key_capture == i) w_cpy(t, L"지금 누를 키를 누르세요…", 52);
            else { key_name(keymap[i][0], a, 24); w_cpy(t, a, 52); if (keymap[i][1]) { key_name(keymap[i][1], b, 24); w_cat(t, L" / ", 52); w_cat(t, b, 52); } }
            text(GW - 22, y + 2, t, key_capture == i ? C_ORANGE : C_YEL, T_RIGHT | T_SHADOW);
        } else text(22, y + 2, L"처음 상태로 되돌리기", C_WHITE, T_SHADOW);
    }
    text(GW / 2, 36 + (NKA + 1) * 24 + 4, key_capture >= 0 ? L"화면을 누르면 취소" : L"항목을 누르고 쓸 키를 누르세요", C_GRAY, T_CENTER | T_SHADOW);
}
static void keys_ok(void)
{
    if (ksel == NKA) { keymap_default(); input_save(); se_ok(); return; }
    key_capture = ksel; se_ok();
}
static void cfg_render(void)
{
    int i;
    draw_under(ret_mode);
    blend(0, 0, GW, GH, C_BLACK, 120);
    if (keyscr) { keys_render(); return; }
    win(8, 6, GW - 16, NCFG * CFG_ROW + 22);
    for (i = 0; i < NCFG; i++) {
        int y = 16 + i * CFG_ROW;
        if (i == sub) win_sel(12, y, GW - 24, CFG_ROW - 3);
        text(20, y + 5, cfgn[i], C_WHITE, T_MID | T_SHADOW);
        if (i < 5) {
            int v = *cfgv(i), mx = i < 2 ? 5 : 10, k;
            wchar_t t[8];
            for (k = 0; k < mx; k++) fill(GW - 130 + k * (110 / mx), y + 8, 110 / mx - 2, 9, k < v ? C_YEL : C_DGRAY);
            w_fmt(t, 8, L"%d", v);
            text(GW - 136, y + 6, t, C_WHITE, T_RIGHT | T_SHADOW);
        } else if (i < 8) {
            static const wchar_t *sz[3] = { L"작게", L"보통", L"크게" }, *al[3] = { L"흐리게", L"보통", L"진하게" };
            const wchar_t *t = i == 5 ? (cfg_pad ? L"켬" : L"끔") : i == 6 ? sz[cfg_pad_size] : al[cfg_pad_alpha];
            text(GW - 24, y + 5, t, C_YEL, T_RIGHT | T_MID | T_SHADOW);
        } else if (i == 8) text(GW - 24, y + 5, L"▶", C_GRAY, T_RIGHT | T_MID | T_SHADOW);
        else if (i == 9) text(GW - 24, y + 5, cfg_fps ? L"켬" : L"끔", C_YEL, T_RIGHT | T_MID | T_SHADOW);
    }
    text(GW / 2, GH - 18, L"◀ ▶ 바꾸기   뒤로: 닫기", C_GRAY, T_CENTER | T_SHADOW);
}

/* ---------- 상태 ---------- */
static void status_render(void)
{
    Member *m = &S.mem[S.party[ms]];
    MemberDef *d = &mdefs[m->def];
    wchar_t t[64], sub2[NAMEMAX + 8];
    Img *im;
    int i, y;
    gradient();
    w_cpy(sub2, L"chara\\", NAMEMAX + 8);
    w_cat(sub2, d->img, NAMEMAX + 8);
    im = img_get(sub2, L"기본", FIT_CHARA, GW / 2, GH - 20);
    if (im) img_draw(im, GW - im->w + 10, GH - im->h, 0, 256);
    win(6, 6, GW * 3 / 5, GH - 12);
    text(14, 12, d->name, ui_name, T_BIG | T_SHADOW);
    w_fmt(t, 64, L"레벨 %d", m->lv); text(14, 40, t, C_WHITE, T_MID | T_SHADOW);
    w_fmt(t, 64, L"다음까지 %d", exp_need(m->lv) - m->exp); text(14, 58, t, C_GRAY, T_SHADOW);
    y = 78;
    w_fmt(t, 64, L"HP  %d / %d", m->hp, m->mhp); text(14, y, t, C_WHITE, T_SHADOW); bar(14, y + 14, GW * 3 / 5 - 24, 3, m->hp, m->mhp, C_GREEN); y += 22;
    w_fmt(t, 64, L"SP  %d / %d", m->sp, m->msp); text(14, y, t, C_WHITE, T_SHADOW); bar(14, y + 14, GW * 3 / 5 - 24, 3, m->sp, m->msp, C_BLUE); y += 24;
    w_fmt(t, 64, L"공격 %d    방어 %d", m->atk, m->def_); text(14, y, t, C_WHITE, T_SHADOW); y += 16;
    w_fmt(t, 64, L"마력 %d    속도 %d", m->mag, m->spd); text(14, y, t, C_WHITE, T_SHADOW); y += 22;
    text(14, y, L"기술", C_YEL, T_SHADOW); y += 16;
    for (i = 0; i < d->nlearn && y < GH - 30; i++) if (d->learn_lv[i] <= m->lv) {
        w_fmt(t, 64, L"%s  (SP %d)", skills[d->learn_sk[i]].name, skills[d->learn_sk[i]].sp);
        text(20, y, t, C_WHITE, T_SHADOW); y += 15;
    }
    for (i = 0; i < m->nxsk && y < GH - 30; i++) {
        w_fmt(t, 64, L"%s  (SP %d)", skills[m->xsk[i]].name, skills[m->xsk[i]].sp);
        text(20, y, t, C_WHITE, T_SHADOW); y += 15;
    }
    w_fmt(t, 64, L"◀ %d/%d ▶   %d%s", ms + 1, S.nparty, S.gold, G.money);
    text(14, GH - 24, t, C_GRAY, T_SHADOW);
}

/* ---------- 도구 (필드) ---------- */
static int it_list[MAXINV], nit, it_target = -1;
static void items_build(void) { int i; nit = 0; for (i = 0; i < S.ninv; i++) if (S.inv[i].n > 0) it_list[nit++] = S.inv[i].item; if (sel >= nit) sel = nit - 1; if (sel < 0) sel = 0; }
static void item_use(int who)
{
    Skill *s = &items[it_list[sel]];
    Member *m = &S.mem[S.party[who]];
    if (s->type == SK_HEAL && m->hp > 0) { m->hp += s->power; if (m->hp > m->mhp) m->hp = m->mhp; }
    else if (s->type == SK_SPHEAL && m->hp > 0) { m->sp += s->power; if (m->sp > m->msp) m->sp = m->msp; }
    else if (s->type == SK_REVIVE && m->hp <= 0) { m->hp = m->mhp * (s->power ? s->power : 50) / 100; if (m->hp < 1) m->hp = 1; }
    else { flash_msg(L"효과가 없습니다."); se_cancel(); return; }
    play_se_name(s->se[0] ? s->se : G.se_heal);
    inv_add(it_list[sel], -1);
    flash_msg(L"사용했습니다.");
    items_build();
    if (!nit) it_target = -1;
}
static void items_render(void)
{
    int i, top = sel > 7 ? sel - 7 : 0;
    draw_under(ret_mode);
    blend(0, 0, GW, GH, C_BLACK, 120);
    items_build();
    win(6, 6, GW - 12, 186);
    text(14, 10, L"도구", C_YEL, T_MID | T_SHADOW);
    { wchar_t t[24]; w_fmt(t, 24, L"%d%s", S.gold, G.money); text(GW - 14, 12, t, C_WHITE, T_RIGHT | T_SHADOW); }
    if (!nit) text(20, 40, L"가진 도구가 없습니다.", C_GRAY, T_SHADOW);
    for (i = top; i < nit && i < top + 8; i++) {
        int y = 30 + (i - top) * 19;
        wchar_t t[8];
        if (i == sel) { win_sel(10, y, GW - 20, 18); cursor(14, y + 3, C_WHITE); }
        text(28, y + 1, items[it_list[i]].name, C_WHITE, T_MID | T_SHADOW);
        w_fmt(t, 8, L"x%d", inv_count(it_list[i]));
        text(GW - 16, y + 3, t, C_WHITE, T_RIGHT | T_SHADOW);
    }
    if (nit && items[it_list[sel]].desc[0]) { win(6, 194, GW - 12, 24); text(14, 198, items[it_list[sel]].desc, C_WHITE, T_SHADOW); }
    /* 파티 */
    for (i = 0; i < S.nparty; i++) {
        Member *m = &S.mem[S.party[i]];
        int w = (GW - 12) / (S.nparty ? S.nparty : 1), x = 6 + i * w, y = GH - 56;
        wchar_t t[24];
        win(x, y, w - 2, 50);
        if (it_target == i) box(x + 2, y + 2, w - 6, 46, C_YEL);
        textn(x + 6, y + 4, mdefs[m->def].name, 8, m->hp > 0 ? C_WHITE : C_RED, T_SHADOW);
        w_fmt(t, 24, L"HP %d/%d", m->hp, m->mhp); text(x + 6, y + 19, t, C_WHITE, T_SHADOW);
        w_fmt(t, 24, L"SP %d/%d", m->sp, m->msp); text(x + 6, y + 33, t, C_WHITE, T_SHADOW);
    }
    if (it_target >= 0) text(GW / 2, GH - 74, L"누구에게 쓸까요?", C_YEL, T_CENTER | T_SHADOW);
}

/* ---------- 상점 ---------- */
static int shop_list[24], nshop, shop_sell;
void ui_open_shop(const wchar_t *list)
{
    wchar_t l[200], *p[24];
    int n, i;
    w_cpy(l, list, 200);
    n = w_split(l, ',', p, 24);
    nshop = 0;
    for (i = 0; i < n; i++) {
        int it = find_item(p[i]);
        if (it < 0) err_add(L"@상점: items.txt 에 '%s' 없음", p[i]);
        else shop_list[nshop++] = it;
    }
    shop_sell = 0; sel = 0;
    ret_mode = M_VN;
    set_mode(M_SHOP);
}
static int shop_cur_n(void) { return shop_sell ? nit : nshop; }
static int shop_cur(int i) { return shop_sell ? it_list[i] : shop_list[i]; }
static void shop_do(void)
{
    int it;
    if (sel >= shop_cur_n()) return;
    it = shop_cur(sel);
    if (!shop_sell) {
        if (S.gold < items[it].price) { flash_msg(L"돈이 모자랍니다."); se_cancel(); return; }
        if (inv_count(it) >= 99) { flash_msg(L"더 가질 수 없습니다."); se_cancel(); return; }
        S.gold -= items[it].price; inv_add(it, 1);
        w_fmt(msg, 96, L"%s을(를) 샀습니다.", items[it].name); josa_fix(msg); msgt = 30; se_ok();
    } else {
        S.gold += items[it].price / 2; inv_add(it, -1);
        w_fmt(msg, 96, L"%s을(를) 팔았습니다.", items[it].name); josa_fix(msg); msgt = 30; se_ok();
        items_build();
    }
}
static void shop_render(void)
{
    int i, n, top;
    vn_scene_render();
    items_build();
    if (shop_sell && sel >= nit) sel = nit ? nit - 1 : 0;
    n = shop_cur_n();
    top = sel > 6 ? sel - 6 : 0;
    win(6, 6, GW - 12, 26);
    text(GW / 4, 11, L"사기", !shop_sell ? C_YEL : C_GRAY, T_CENTER | T_MID | T_SHADOW);
    text(GW * 3 / 4, 11, L"팔기", shop_sell ? C_YEL : C_GRAY, T_CENTER | T_MID | T_SHADOW);
    fill(!shop_sell ? GW / 4 - 20 : GW * 3 / 4 - 20, 29, 40, 2, C_YEL);
    win(6, 34, GW - 12, 7 * 19 + 10);
    if (!n) text(20, 46, shop_sell ? L"팔 물건이 없습니다." : L"파는 물건이 없습니다.", C_GRAY, T_SHADOW);
    for (i = top; i < n && i < top + 7; i++) {
        int y = 40 + (i - top) * 19, it = shop_cur(i);
        wchar_t t[24];
        if (i == sel) { win_sel(10, y, GW - 20, 18); cursor(14, y + 3, C_WHITE); }
        text(28, y + 1, items[it].name, C_WHITE, T_MID | T_SHADOW);
        w_fmt(t, 24, L"%d%s", shop_sell ? items[it].price / 2 : items[it].price, G.money);
        text(GW - 60, y + 3, t, (shop_sell || S.gold >= items[it].price) ? C_WHITE : C_GRAY, T_RIGHT | T_SHADOW);
        w_fmt(t, 24, L"x%d", inv_count(it));
        text(GW - 16, y + 3, t, C_GRAY, T_RIGHT | T_SHADOW);
    }
    win(6, GH - 52, GW - 12, 46);
    {
        wchar_t t[48];
        w_fmt(t, 48, L"가진 돈 %d%s", S.gold, G.money);
        text(14, GH - 46, t, C_YEL, T_MID | T_SHADOW);
        if (n && sel < n && items[shop_cur(sel)].desc[0]) text(14, GH - 26, items[shop_cur(sel)].desc, C_WHITE, T_SHADOW);
        else text(14, GH - 26, L"◀▶ 사기/팔기   뒤로: 나가기", C_GRAY, T_SHADOW);
    }
}

/* ---------- 여관 ---------- */
static int inn_price, inn_done;
void ui_open_inn(int price) { inn_price = price; inn_done = 0; sel = 0; ret_mode = M_VN; set_mode(M_INN); }
static void inn_render(void)
{
    wchar_t t[96];
    vn_scene_render();
    win(4, GH - 96, GW - 8, 92);
    if (inn_done == 1) text(14, GH - 86, L"푹 쉬었다! 모두 기운을 되찾았다.", C_WHITE, T_MID | T_SHADOW);
    else if (inn_done == 2) text(14, GH - 86, L"돈이 모자랍니다…", C_WHITE, T_MID | T_SHADOW);
    else {
        static const wchar_t *yn[] = { L"묵는다", L"그만둔다" };
        if (inn_price) w_fmt(t, 96, L"하룻밤에 %d%s 입니다. (가진 돈 %d%s)", inn_price, G.money, S.gold, G.money);
        else w_cpy(t, L"쉬어 가시겠습니까?", 96);
        text(14, GH - 86, t, C_WHITE, T_SHADOW);
        menu_box(GW - 120, GH - 66, 110, yn, 2, sel, NULL);
    }
}
static void inn_ok(void)
{
    if (inn_done) { vn_resume(); return; }
    if (sel == 1) { se_cancel(); vn_resume(); return; }
    if (S.gold < inn_price) { inn_done = 2; se_cancel(); return; }
    S.gold -= inn_price;
    party_heal();
    play_se_name(G.se_heal);
    inn_done = 1;
}

/* ---------- 지도 ---------- */
void ui_open_map(void)
{
    int i;
    set_mode(M_MAP);
    dun_battle = 0;
    if (!nnodes) { err_add(L"data\\map.txt 에 장소가 없음"); ui_title_enter(); return; }
    if (cur_node < 0 || cur_node >= nnodes || !node_visible(cur_node)) {
        for (i = 0; i < nnodes; i++) if (node_visible(i)) { cur_node = i; break; }
    }
    map_sel = cur_node < 0 ? 0 : cur_node;
    play_bgm_name(G.map_bgm[0] ? G.map_bgm : NULL);
    auto_save();
}
static int nx(int i) { return nodes[i].x * GW / 320; }
static int ny(int i) { return nodes[i].y * GH / 320; }
static void map_base(void)
{
    Img *b = G.map_bg[0] ? img_get(L"bg", G.map_bg, FIT_COVER, GW, GH) : NULL;
    int i;
    if (b) img_draw(b, 0, 0, 0, 256); else gradient();
    for (i = 0; i < nnodes; i++) if (node_visible(i)) {
        int x = nx(i), y = ny(i), r = 6;
        u16 c = nodes[i].type == ND_TOWN ? C_GREEN : nodes[i].type == ND_DUNGEON ? C_RED : C_BLUE;
        int done = nodes[i].clear[0] && flag_get(nodes[i].clear);
        fill(x - r - 1, y - r - 1, r * 2 + 2, r * 2 + 2, C_BLACK);
        fill(x - r, y - r, r * 2, r * 2, done ? C_GRAY : c);
        box(x - r, y - r, r * 2, r * 2, C_WHITE);
        if (i == map_sel && ((tickn >> 2) & 1)) box(x - r - 3, y - r - 3, r * 2 + 6, r * 2 + 6, C_YEL);
        text(x, y + r + 2, nodes[i].name, i == map_sel ? C_YEL : C_WHITE, T_CENTER | T_SHADOW);
    }
}
static void map_render(void)
{
    static const wchar_t *tn[] = { L"", L"마을", L"이야기", L"던전" };
    map_base();
    if (map_sel >= 0 && map_sel < nnodes) {
        wchar_t t[64];
        win(4, GH - 34, GW - 8, 30);
        w_fmt(t, 64, L"%s  [%s]", nodes[map_sel].name, tn[nodes[map_sel].type]);
        text(12, GH - 28, t, C_WHITE, T_MID | T_SHADOW);
        text(GW - 12, GH - 26, L"결정: 가기  메뉴", C_GRAY, T_RIGHT | T_SHADOW);
    }
}
static void map_move(int dx, int dy)
{
    int i, best = -1, bd = 1 << 30;
    for (i = 0; i < nnodes; i++) if (i != map_sel && node_visible(i)) {
        int ddx = nx(i) - nx(map_sel), ddy = ny(i) - ny(map_sel), d;
        if (dx && ddx * dx <= 0) continue;
        if (dy && ddy * dy <= 0) continue;
        d = ddx * ddx + ddy * ddy + (dx ? ddy * ddy * 2 : ddx * ddx * 2);
        if (d < bd) { bd = d; best = i; }
    }
    if (best >= 0) { map_sel = best; se_cur(); }
}
static void map_enter(int i)
{
    Node *n = &nodes[i];
    se_ok();
    cur_node = i;
    if (n->type == ND_DUNGEON) { dungeon_enter(i); return; }
    if (!n->script[0]) { flash_msg(L"아무것도 없는 곳입니다."); return; }
    vn_reset();
    vn_from_map = 1;
    if (n->bgm[0]) play_bgm_name(n->bgm);
    if (n->bg[0]) vn_set_bg(n->bg);
    vn_start(n->script, NULL);
}

/* ---------- 던전 ---------- */
void dungeon_enter(int node)
{
    cur_node = node; dun_step = 0; dun_battle = 0; dun_walk = 0; sel = 0;
    play_bgm_name(nodes[node].bgm[0] ? nodes[node].bgm : NULL);
    flash_msg(L"");
    msgt = 0;
    set_mode(M_DUNGEON);
    auto_save();
}
static void dun_base(void)
{
    Node *n = &nodes[cur_node];
    Img *b = n->bg[0] ? img_get(L"bg", n->bg, FIT_COVER, GW, GH) : NULL;
    int bob = dun_walk ? ((dun_walk & 2) ? 2 : -2) : 0;
    if (b) img_draw(b, 0, bob, 0, 256); else gradient();
}
static const wchar_t *dmenu[] = { L"앞으로 나아간다", L"지도로 돌아간다", L"메뉴" };
static void dun_render(void)
{
    Node *n = &nodes[cur_node];
    wchar_t t[64];
    dun_base();
    win(4, 4, GW - 8, 40);
    text(12, 8, n->name, ui_name, T_MID | T_SHADOW);
    w_fmt(t, 64, L"%d / %d", dun_step, n->steps);
    text(GW - 12, 10, t, C_WHITE, T_RIGHT | T_SHADOW);
    bar(12, 30, GW - 24, 6, dun_step, n->steps, C_YEL);
    menu_box(GW / 2 - 90, GH - 3 * 20 - 16, 180, dmenu, 3, sel, NULL);
}
static void dun_forward(void)
{
    Node *n = &nodes[cur_node];
    if (dun_walk) return;
    dun_step++;
    dun_walk = 6;
    play_se_name(L"걸음");
    if (dun_step >= n->steps) {
        dun_step = n->steps;
        if (n->script[0]) {
            vn_reset(); vn_from_map = 1;
            if (n->bg[0]) vn_set_bg(n->bg);
            vn_start(n->script, NULL);
        } else {
            if (n->clear[0]) flag_set(n->clear, 1);
            flash_msg(L"가장 깊은 곳에 도착했다!");
        }
        return;
    }
    if (n->groups[0] && rnd(100) < n->rate) {
        wchar_t g[160], *p[12];
        int k;
        w_cpy(g, n->groups, 160);
        k = w_split(g, ';', p, 12);
        if (k) { dun_battle = 1; battle_start(p[rnd(k)], 0, n->bg, 0, NULL); return; }
    }
    if (rnd(100) < 6) {
        int gld = 5 + rnd(10) * (1 + cur_node);
        wchar_t m[64];
        S.gold += gld;
        w_fmt(m, 64, L"%d%s을(를) 주웠다!", gld, G.money); josa_fix(m);
        flash_msg(m);
    }
}
void dungeon_battle_done(int won)
{
    dun_battle = 0;
    if (!won) { ui_game_over(); return; }
    set_mode(M_DUNGEON);
}
void dungeon_return(int won) { dungeon_battle_done(won); }

/* ---------- 게임 오버 / 엔딩 ---------- */
static int end_type, end_t;
void ui_game_over(void) {
#ifdef RPGDBG
    fprintf(stderr, "GAMEOVER\n");
#endif
    end_type = 1; end_t = 0; sel = 0; dun_battle = 0; set_mode(M_END); }
void ui_ending(void) { end_type = 2; end_t = 0; set_mode(M_END); }
static const wchar_t *gomenu[] = { L"마지막 기록부터", L"타이틀로" };
static void end_render(void)
{
    fill(0, 0, GW, GH, C_BLACK);
    if (end_type == 1) {
        text(GW / 2, GH / 3, L"전멸했다…", C_RED, T_CENTER | T_BIG | T_SHADOW);
        if (end_t > 20) menu_box(GW / 2 - 80, GH / 2, 160, gomenu, 2, sel, NULL);
    } else {
        text(GW / 2, GH / 3, L"- 끝 -", C_WHITE, T_CENTER | T_BIG | T_SHADOW);
        text(GW / 2, GH / 3 + 36, G.title, C_GRAY, T_CENTER | T_SHADOW);
        if (end_t > 30) text(GW / 2, GH - 40, L"누르면 타이틀로", C_GRAY, T_CENTER | T_SHADOW);
    }
}
static void end_ok(void)
{
    if (end_type == 2) { if (end_t > 30) ui_title_enter(); return; }
    if (end_t <= 20) return;
    if (sel == 0) {
        int s, best = -1;
        for (s = 0; s < 4; s++) { wchar_t t[64]; if (slot_info(s, t, 64)) { best = s; if (s == 0) break; } }
        if (best >= 0 && load_slot(best)) { party_heal(); return; }
    }
    ui_title_enter();
}

/* ---------- 나눠주기 ---------- */
static void draw_under(int m)
{
    if (m == M_MAP) map_base();
    else if (m == M_DUNGEON && cur_node >= 0) dun_base();
    else if (m == M_TITLE) { Img *b = G.title_bg[0] ? img_get(L"bg", G.title_bg, FIT_COVER, GW, GH) : NULL; if (b) img_draw(b, 0, 0, 0, 256); else gradient(); }
    else if (m == M_VN) vn_scene_render();
    else gradient();
}

void ui_render(void)
{
    switch (mode) {
    case M_TITLE: title_render(); break;
    case M_MENU: if (ui_skin()) {
        int i;
        menu_bg();
        ui_tab(6, 5, L"메인 메뉴");
        { Img *ln = ui_img(L"line_a"); if (ln) img_draw(ln, 86, 12, 0, 220); }
        menu_box(6, 28, 108, mmenu, NMM, sel, NULL);
        ui_tab(122, 28, L"파티");
        for (i = 0; i < S.nparty && i < 4; i++) {
            Member *m = &S.mem[S.party[i]];
            wchar_t t[32];
            int y = 50 + i * 52;
            plate(m, 122, y, 0);
            w_fmt(t, 32, L"Lv %d", m->lv); text(GW - 6, y + 2, t, C_YEL, T_RIGHT | T_SHADOW);
            w_fmt(t, 32, L"%d", m->hp); text(GW - 6, y + 17, t, C_WHITE, T_RIGHT | T_SHADOW);
            w_fmt(t, 32, L"/%d", m->mhp); text(GW - 6, y + 31, t, C_GRAY, T_RIGHT | T_SHADOW);
        }
        {
            wchar_t t[32];
            win(6, GH - 34, GW - 12, 28);
            w_fmt(t, 32, L"%d %s", S.gold, G.money);
            text(GW - 16, GH - 27, t, C_YEL, T_RIGHT | T_SHADOW);
            text(16, GH - 27, G.title, C_WHITE, T_SHADOW);
        }
        break;
    } else {
        draw_under(ret_mode);
        blend(0, 0, GW, GH, C_BLACK, 90);
        menu_box(GW - 136, 8, 128, mmenu, NMM, sel, L"메뉴");
        if (S.nparty) {
            int i, y = 8;
            for (i = 0; i < S.nparty; i++, y += 46) {
                Member *m = &S.mem[S.party[i]];
                wchar_t t[32];
                win(8, y, GW - 152, 42);
                text(14, y + 4, mdefs[m->def].name, C_WHITE, T_SHADOW);
                w_fmt(t, 32, L"Lv%d", m->lv); text(GW - 152, y + 4, t, C_GRAY, T_RIGHT | T_SHADOW);
                w_fmt(t, 32, L"HP %d/%d", m->hp, m->mhp); text(14, y + 18, t, C_WHITE, T_SHADOW);
                bar(14, y + 32, GW - 172, 3, m->hp, m->mhp, C_GREEN);
            }
            {
                wchar_t t[32];
                win(8, y, GW - 152, 24);
                w_fmt(t, 32, L"%d%s", S.gold, G.money);
                text(14, y + 4, t, C_YEL, T_SHADOW);
            }
        }
        break;
    }
    case M_SAVELOAD: sl_render(); break;
    case M_CONFIG: cfg_render(); break;
    case M_STATUS: status_render(); break;
    case M_ITEMS: items_render(); break;
    case M_SHOP: shop_render(); break;
    case M_INN: inn_render(); break;
    case M_MAP: map_render(); break;
    case M_DUNGEON: dun_render(); break;
    case M_END: end_render(); break;
    case M_STORY: story_render(); break;
    }
    if (msgt > 0 && msg[0]) {
        int w = textw(msg, T_MID) + 24;
        win((GW - w) / 2, GH / 2 - 16, w, 30);
        text(GW / 2, GH / 2 - 10, msg, C_WHITE, T_CENTER | T_MID | T_SHADOW);
    }
}

int ui_tick(void)
{
    int r = 0;
    if (msgt > 0) { msgt--; r = 1; }
    if (dun_walk > 0) { dun_walk--; r = 1; }
    if (mode == M_END) { end_t++; if (end_t == 21 || end_t == 31) r = 1; }
    if (mode == M_MAP && (tickn & 3) == 0) r = 1;
    if (mode == M_TITLE && (tickn & 15) == 0) r = 1;
    return r;
}

void ui_key(int k)
{
    if (msgt > 0 && (k == K_OK || k == K_BACK) && mode != M_SHOP && mode != M_ITEMS && mode != M_SAVELOAD) { msgt = 0; return; }
    switch (mode) {
    case M_TITLE:
        if (tphase == 0) { tphase = 1; se_ok(); break; }
        if (k == K_UP) { sel = (sel + ntm - 1) % ntm; se_cur(); }
        else if (k == K_DOWN) { sel = (sel + 1) % ntm; se_cur(); }
        else if (k == K_OK || k == K_SOFTR) title_do(sel);
        break;
    case M_MENU:
        if (k == K_UP) { sel = (sel + NMM - 1) % NMM; se_cur(); }
        else if (k == K_DOWN) { sel = (sel + 1) % NMM; se_cur(); }
        else if (k == K_OK) menu_do(sel);
        else if (k == K_BACK || k == K_SOFTR || k == K_SOFTL || k == K_MENU) { se_cancel(); back_to(ret_mode); }
        break;
    case M_SAVELOAD:
        if (k == K_UP && sel > sl_first) { sel--; se_cur(); }
        else if (k == K_DOWN && sel < 3) { sel++; se_cur(); }
        else if (k == K_OK) sl_do(sel);
        else if (k == K_BACK || k == K_SOFTL || k == K_SOFTR || k == K_MENU) sl_back();
        break;
    case M_CONFIG:
        if (keyscr) {
            if (key_capture >= 0) { if (k == K_BACK) key_capture = -1; break; }
            if (k == K_UP && ksel > 0) { ksel--; se_cur(); }
            else if (k == K_DOWN && ksel < NKA) { ksel++; se_cur(); }
            else if (k == K_OK) keys_ok();
            else if (k == K_BACK || k == K_MENU || k == K_SOFTL || k == K_SOFTR) { keyscr = 0; se_cancel(); }
            break;
        }
        if (k == K_UP && sub > 0) { sub--; se_cur(); }
        else if (k == K_DOWN && sub < NCFG - 1) { sub++; se_cur(); }
        else if (k == K_LEFT) cfg_adj(-1);
        else if (k == K_RIGHT) cfg_adj(1);
        else if (k == K_OK) { if (sub == NCFG - 1) cfg_close(); else cfg_adj(1); }
        else if (k == K_BACK || k == K_SOFTL || k == K_SOFTR || k == K_MENU) cfg_close();
        break;
    case M_STATUS:
        if (k == K_LEFT || k == K_UP) { ms = (ms + S.nparty - 1) % S.nparty; se_cur(); }
        else if (k == K_RIGHT || k == K_DOWN) { ms = (ms + 1) % S.nparty; se_cur(); }
        else { se_cancel(); set_mode(M_MENU); sel = 0; }
        break;
    case M_ITEMS:
        items_build();
        if (it_target >= 0) {
            if (k == K_LEFT || k == K_UP) it_target = (it_target + S.nparty - 1) % S.nparty;
            else if (k == K_RIGHT || k == K_DOWN) it_target = (it_target + 1) % S.nparty;
            else if (k == K_OK) item_use(it_target);
            else it_target = -1;
            break;
        }
        if (k == K_UP && sel > 0) { sel--; se_cur(); }
        else if (k == K_DOWN && sel < nit - 1) { sel++; se_cur(); }
        else if (k == K_OK && nit) {
            Skill *s = &items[it_list[sel]];
            if (s->type == SK_HEAL || s->type == SK_SPHEAL || s->type == SK_REVIVE) { it_target = 0; se_ok(); }
            else { flash_msg(L"지금은 쓸 수 없습니다."); se_cancel(); }
        }
        else if (k == K_BACK || k == K_SOFTL || k == K_SOFTR || k == K_MENU) { se_cancel(); set_mode(M_MENU); sel = 1; }
        break;
    case M_SHOP:
        if (k == K_LEFT || k == K_RIGHT) { shop_sell = !shop_sell; sel = 0; se_cur(); }
        else if (k == K_UP && sel > 0) { sel--; se_cur(); }
        else if (k == K_DOWN && sel < shop_cur_n() - 1) { sel++; se_cur(); }
        else if (k == K_OK) shop_do();
        else if (k == K_BACK || k == K_SOFTL || k == K_SOFTR || k == K_MENU) { se_cancel(); vn_resume(); }
        break;
    case M_INN:
        if (!inn_done && (k == K_UP || k == K_DOWN)) { sel = !sel; se_cur(); }
        else if (k == K_OK) inn_ok();
        else if (k == K_BACK) { if (inn_done) vn_resume(); else { sel = 1; inn_ok(); } }
        break;
    case M_MAP:
        if (k == K_LEFT) map_move(-1, 0);
        else if (k == K_RIGHT) map_move(1, 0);
        else if (k == K_UP) map_move(0, -1);
        else if (k == K_DOWN) map_move(0, 1);
        else if (k == K_OK) map_enter(map_sel);
        else if (k == K_MENU || k == K_SOFTR || k == K_SOFTL || k == K_BACK) ui_open_menu(M_MAP);
        break;
    case M_DUNGEON:
        if (k == K_UP) { sel = (sel + 2) % 3; se_cur(); }
        else if (k == K_DOWN) { sel = (sel + 1) % 3; se_cur(); }
        else if (k == K_OK) {
            if (sel == 0) dun_forward();
            else if (sel == 1) { se_ok(); ui_open_map(); }
            else ui_open_menu(M_DUNGEON);
        }
        else if (k == K_RIGHT) dun_forward();
        else if (k == K_MENU || k == K_SOFTR || k == K_SOFTL) ui_open_menu(M_DUNGEON);
        break;
    case M_STORY: story_key(k); break;
    case M_END:
        if (end_type == 1 && (k == K_UP || k == K_DOWN)) { sel = !sel; se_cur(); }
        else if (k == K_OK || k == K_SOFTR) end_ok();
        break;
    }
}

void ui_tap(int x, int y)
{
    int i;
    if (msgt > 0 && mode != M_SHOP && mode != M_ITEMS && mode != M_SAVELOAD) { msgt = 0; return; }
    switch (mode) {
    case M_TITLE:
        if (tphase == 0) { tphase = 1; se_ok(); break; }
        if (tlogo()) {
            int y0 = tm_y0b();
            if (x < GW * 2 / 3 && y >= y0 - 4 && y < y0 + ntm * TM_H2 + 4) {
                i = (y - y0) / TM_H2; if (i < 0) i = 0; if (i >= ntm) i = ntm - 1;
                if (i == sel) title_do(i); else { sel = i; se_cur(); }
            }
            break;
        }
        i = menu_hit(tmenu_x(), tmenu_y(), 120, ntm, 0, x, y);
        if (i >= 0) { sel = i; title_do(i); }
        break;
    case M_MENU:
        i = menu_hit(GW - 136, 8, 128, NMM, 1, x, y);
        if (i >= 0) { if (i == sel || !ui_skin()) { sel = i; menu_do(i); } else { sel = i; se_cur(); } }
        else if (ui_skin() ? (x >= 122 && y >= 50 && y < 50 + 4 * 52) : 0) { sel = 0; menu_do(0); }   /* 얼굴판: 상태 */
        else if (ui_skin() ? y < 24 : x < GW - 140) { se_cancel(); back_to(ret_mode); }
        break;
    case M_SAVELOAD:
        if (y >= 44) {
            i = sl_first + (y - 44) / 50;
            if (i <= 3) { if (sel == i) sl_do(i); else { sel = i; se_cur(); } }
            else sl_back();
        } else sl_back();
        break;
    case M_CONFIG:
        if (keyscr) {
            if (key_capture >= 0) { key_capture = -1; break; }
            i = (y - 34) / 24;
            if (y >= 34 && i >= 0 && i <= NKA) { ksel = i; keys_ok(); }
            else if (y < 30 || y > GH - 40) { keyscr = 0; se_cancel(); }
            break;
        }
        i = (y - 16) / CFG_ROW;
        if (y >= 14 && i >= 0 && i < NCFG) {
            sub = i;
            if (i == NCFG - 1) cfg_close();
            else cfg_adj(x < GW / 2 + 20 ? -1 : 1);
        } else cfg_close();
        break;
    case M_STATUS:
        if (x > GW * 2 / 3) ui_key(K_RIGHT);
        else if (y > GH - 40 && x < GW / 3) ui_key(K_LEFT);
        else ui_key(K_BACK);
        break;
    case M_ITEMS:
        items_build();
        if (it_target >= 0) {
            if (y >= GH - 56) { i = (x - 6) / ((GW - 12) / (S.nparty ? S.nparty : 1)); if (i >= 0 && i < S.nparty) item_use(i); }
            else it_target = -1;
            break;
        }
        if (y >= 30 && y < 30 + 8 * 19) {
            int top = sel > 7 ? sel - 7 : 0;
            i = top + (y - 30) / 19;
            if (i < nit) { if (i == sel) ui_key(K_OK); else sel = i; }
        } else if (y > 220 || y < 26) ui_key(K_BACK);
        break;
    case M_SHOP:
        if (y < 32) { shop_sell = x >= GW / 2; sel = 0; se_cur(); }
        else if (y >= 40 && y < 40 + 7 * 19) {
            int top = sel > 6 ? sel - 6 : 0;
            i = top + (y - 40) / 19;
            if (i < shop_cur_n()) { if (i == sel) shop_do(); else { sel = i; se_cur(); } }
        } else if (y >= GH - 52) ui_key(K_BACK);
        break;
    case M_INN:
        if (inn_done) { inn_ok(); break; }
        i = menu_hit(GW - 120, GH - 66, 110, 2, 0, x, y);
        if (i >= 0) { sel = i; inn_ok(); }
        break;
    case M_MAP: {
        int best = -1, bd = 30 * 30;
        for (i = 0; i < nnodes; i++) if (node_visible(i)) {
            int dx = x - nx(i), dy = y - ny(i) - 6;
            if (dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; best = i; }
        }
        if (best >= 0) { if (best == map_sel) map_enter(best); else { map_sel = best; se_cur(); } }
        else if (y > GH - 34) ui_open_menu(M_MAP);
        break;
    }
    case M_DUNGEON:
        i = menu_hit(GW / 2 - 90, GH - 3 * 20 - 16, 180, 3, 0, x, y);
        if (i >= 0) { sel = i; ui_key(K_OK); }
        else if (y > 50 && y < GH - 80) { sel = 0; dun_forward(); }
        break;
    case M_STORY: story_tap(x, y); break;
    case M_END:
        if (end_type == 1 && end_t > 20) {
            i = menu_hit(GW / 2 - 80, GH / 2, 160, 2, 0, x, y);
            if (i >= 0) { sel = i; end_ok(); }
        } else end_ok();
        break;
    }
}
