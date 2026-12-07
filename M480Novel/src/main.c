/* 엔진 중심: 게임 폴더 찾기, 모드 전환, 입력/그리기 나눠주기 */
#include "nv.h"
#include <stdlib.h>

void rnd_seed(unsigned s);
void sel_render(void);
void sel_key(int k);
void sel_tap(int x, int y);

int mode, tickn;
int cfg_speed = 3, cfg_auto = 3, cfg_bgm = 7, cfg_se = 8, cfg_voice = 9;
wchar_t cur_bgm[NAMEMAX];
static int quit;

/* ---------- 게임 폴더 목록 ---------- */
#define MAXGAMES 12
static wchar_t gdir[MAXGAMES][260], gtitle[MAXGAMES][64];
static int ngames, gsel;

static int read_title_direct;
static void read_title(const wchar_t *dir, wchar_t *out)
{
    wchar_t p[300], *t, *s;
    w_cpy(p, dir, 300); w_cat(p, L"game.txt", 300);
    out[0] = 0;
    t = load_text(p, NULL);
    if (!t) return;
    s = t;
    while (*s) {
        wchar_t *e = s, *l;
        while (*e && *e != '\n') e++;
        if (*e) *e++ = 0;
        l = w_trim(s);
        if (w_starts(l, L"제목")) {
            wchar_t *q = wcschr(l, '=');
            if (q) w_cpy(out, w_trim(q + 1), 64);
        } else if (w_starts(l, L"바로시작")) {          /* 게임 고르기 화면 없이 이 게임으로 바로 시작 */
            wchar_t *q = wcschr(l, '=');
            if (q && (w_eq(w_trim(q + 1), L"켬") || w_eq(w_trim(q + 1), L"1"))) read_title_direct = 1;
        }
        s = e;
    }
    free(t);
}
static wchar_t scan_base[260];
static int gdirect = -1;
static void add_game(const wchar_t *name, void *u)
{
    wchar_t d[260], p[300];
    u32 a, b;
    (void)u;
    if (ngames >= MAXGAMES || name[0] == '.') return;
    w_cpy(d, scan_base, 260); w_cat(d, name, 260); w_cat(d, L"\\", 260);
    w_cpy(p, d, 300); w_cat(p, L"game.txt", 300);
    if (!plat_fstat(p, &a, &b)) return;
    w_cpy(gdir[ngames], d, 260);
    read_title_direct = 0;
    read_title(d, gtitle[ngames]);
    if (read_title_direct && gdirect < 0) gdirect = ngames;
    if (!gtitle[ngames][0]) w_cpy(gtitle[ngames], name, 64);
    ngames++;
}
static void scan(const wchar_t *base)
{
    wchar_t p[300];
    u32 a, b;
    w_cpy(scan_base, base, 260);
    /* base 자체가 게임 폴더인 경우 */
    w_cpy(p, base, 300); w_cat(p, L"game.txt", 300);
    if (plat_fstat(p, &a, &b) && ngames < MAXGAMES) {
        w_cpy(gdir[ngames], base, 260);
        read_title(base, gtitle[ngames]);
        if (!gtitle[ngames][0]) w_cpy(gtitle[ngames], L"게임", 64);
        ngames++;
    }
    w_cat(scan_base, L"games\\", 260);
    plat_listdir(scan_base, 1, add_game, NULL);
}

/* ---------- 설정 ---------- */
void cfg_save(void)
{
    wchar_t p[300];
    int d[6];
    void *f;
    w_cpy(p, game_dir, 300); w_cat(p, L"config.sav", 300);
    d[0] = 0x4E564346; d[1] = cfg_speed; d[2] = cfg_auto; d[3] = cfg_bgm; d[4] = cfg_se; d[5] = cfg_voice;
    f = plat_fcreate(p);
    if (f) { plat_fwrite(f, d, sizeof(d)); plat_fclose(f); }
    snd_setvol(cfg_bgm, cfg_se);
    snd_setvoice(cfg_voice);
}
static void cfg_load(void)
{
    wchar_t p[300];
    int d[6], n;
    void *f;
    w_cpy(p, game_dir, 300); w_cat(p, L"config.sav", 300);
    f = plat_fopen(p);
    if (f) {
        n = plat_fread(f, d, sizeof(d));
        if (n >= 5 * (int)sizeof(int) && d[0] == 0x4E564346) {
            cfg_speed = d[1]; cfg_auto = d[2]; cfg_bgm = d[3]; cfg_se = d[4];
            if (n >= 6 * (int)sizeof(int) && d[5] >= 0 && d[5] <= 10) cfg_voice = d[5];   /* 1.2부터 */
        }
        plat_fclose(f);
    }
    snd_setvol(cfg_bgm, cfg_se);
    snd_setvoice(cfg_voice);
}

static void load_game(int i)
{
    snd_stop_all();
    img_cache_clear(); ui_skin_reset();
    w_cpy(game_dir, gdir[i], 260);
    {   /* 지난 오류 기록 지우기 */
        wchar_t p[300];
        w_cpy(p, game_dir, 300); w_cat(p, L"error.txt", 300);
        plat_delete(p);
    }
    err_show = 0;
    data_load();
    cfg_load();
    ui_title_enter();
}

/* ---------- 소리 도우미 ---------- */
void play_se_name(const wchar_t *n)
{
    wchar_t p[260];
    if (!n || !*n) return;
    if (find_media(p, L"se", n, 1)) snd_se(p);
}
void play_bgm_name(const wchar_t *n)
{
    wchar_t p[260];
    if (!n || !*n || w_eq(n, L"끔")) { snd_bgm(NULL); cur_bgm[0] = 0; return; }
    if (w_eq(n, cur_bgm)) return;
    w_cpy(cur_bgm, n, NAMEMAX);
    if (find_media(p, L"bgm", n, 1)) snd_bgm(p);
    else { snd_bgm(NULL); err_add(L"음악 파일 없음: bgm\\%s.wav", n); }
}
void play_voice_name(const wchar_t *n)
{
    wchar_t p[260];
    if (!n || !*n) { snd_voice(NULL); return; }
    if (find_media(p, L"voice", n, 1)) snd_voice(p);
    else { snd_voice(NULL); err_add(L"음성 파일 없음: voice\\%s.wav", n); }
}
void se_ok(void) { play_se_name(G.se_ok); }
void se_cur(void) { play_se_name(G.se_cur); }
void se_cancel(void) { play_se_name(G.se_cancel); }

void ui_msg_clear(void);
void set_mode(int m) { if (m != mode) ui_msg_clear(); mode = m; }
void soft_labels(const wchar_t *l, const wchar_t *r) { (void)l; (void)r; }

/* ---------- 게임 고르기 화면 ---------- */
void sel_render(void)
{
    int i, y;
    for (i = 0; i < GH; i++) fill(0, i, GW, 1, RGB565(10, 12 + i / 12, 30 + i / 6));
    text(GW / 2, 16, L"M480 노벨 엔진", C_YEL, T_CENTER | T_BIG | T_SHADOW);
    text(GW / 2, 44, L"게임을 고르세요", C_WHITE, T_CENTER | T_SHADOW);
    if (!ngames) {
        win(10, 80, GW - 20, 150);
        text(20, 90, L"게임 폴더를 찾지 못했습니다.", C_WHITE, T_MID | T_SHADOW);
        text(20, 116, L"exe 옆 games 폴더, 또는", C_GRAY, T_SHADOW);
        text(20, 132, L"저장 카드\\M480Novel\\games 폴더 안에", C_GRAY, T_SHADOW);
        text(20, 148, L"game.txt 가 든 폴더를 넣어 주세요.", C_GRAY, T_SHADOW);
        text(20, 180, L"아무 키나 누르면 끝냅니다.", C_GRAY, T_SHADOW);
        return;
    }
    for (i = 0; i < ngames; i++) {
        y = 70 + i * 30;
        win(16, y, GW - 32, 26);
        if (i == gsel) { win_sel(20, y + 3, GW - 40, 20); cursor(24, y + 7, C_WHITE); }
        text(GW / 2, y + 5, gtitle[i], C_WHITE, T_CENTER | T_MID | T_SHADOW);
    }
}
void sel_key(int k)
{
    if (!ngames) { quit = 1; return; }
    if (k == K_UP) gsel = (gsel + ngames - 1) % ngames;
    else if (k == K_DOWN) gsel = (gsel + 1) % ngames;
    else if (k == K_OK || k == K_SOFTR) load_game(gsel);
    else if (k == K_BACK || k == K_SOFTL) quit = 1;
}
void sel_tap(int x, int y)
{
    int i = (y - 70) / 30;
    (void)x;
    if (!ngames) { quit = 1; return; }
    if (y >= 70 && i >= 0 && i < ngames) { gsel = i; load_game(i); }
}
void nv_select_game(void) { if (ngames > 1) { snd_stop_all(); mode = M_SELECT; } }
int nv_ngames(void) { return ngames; }
void nv_quit(void) { quit = 1; }

/* ---------- 바깥에서 부르는 것들 ---------- */
void nv_init(int w, int h, u16 *fb, unsigned seed)
{
    wchar_t ex[260], roots[6][64];
    int i, n;
    GW = w; GH = h; FB = fb;
    rnd_seed(seed);
    input_load();
    plat_exedir(ex);
    scan(ex);
    n = plat_storage_roots(roots, 6);
    for (i = 0; i < n; i++) {
        wchar_t b[260];
        w_cpy(b, roots[i], 260); w_cat(b, L"M480Novel\\", 260);
        if (!w_ieq(b, ex)) scan(b);
        w_cpy(b, roots[i], 260); w_cat(b, L"M480-APP\\M480Novel\\", 260);
        if (!w_ieq(b, ex)) scan(b);
    }
    if (ngames == 1) load_game(0);
    else if (gdirect >= 0) load_game(gdirect);      /* 원작처럼 바로 그 게임 타이틀로 (다른 게임은 타이틀 메뉴에서) */
    else mode = M_SELECT;
}
int nv_wants_quit(void) { return quit; }
void nv_suspend(void) { if (mode == M_VN || mode == M_MAP || mode == M_DUNGEON) auto_save(); }

static int err_tap(int x, int y)
{
    (void)x;
    if (err_show && y < 30) { err_show = 0; return 1; }
    return 0;
}
void nv_key(int k)
{
    /* 세모 = 메뉴, 네모 = (필드) 점프. 전투에서는 기술·도구 바로 고르기 */
    if (k == K_TRI && mode != M_BATTLE) k = K_MENU;
    if (k == K_SQR && mode != M_BATTLE && mode != M_FIELD) return;
    switch (mode) {
    case M_SELECT: sel_key(k); break;
    case M_VN: vn_key(k); break;
    case M_BATTLE: battle_key(k); break;
    case M_LOG: log_key(k); break;
    case M_WORLD: case M_FIELD: rpg_key(k); break;
    default: ui_key(k); break;
    }
}
void nv_keyup(int k) { if (mode == M_FIELD) rpg_keyup(k); }
void nv_tap(int x, int y)
{
    if (err_tap(x, y)) return;
    switch (mode) {
    case M_SELECT: sel_tap(x, y); break;
    case M_VN: vn_tap(x, y); break;
    case M_BATTLE: battle_tap(x, y); break;
    case M_LOG: log_tap(x, y); break;
    case M_WORLD: case M_FIELD: rpg_tap(x, y); break;
    default: ui_tap(x, y); break;
    }
}
int rpg_frame(void);
/* 플랫폼은 25ms 마다 부름. 필드 움직임·터치 버튼은 매번, 나머지는 50ms 마다 */
int nv_tick(void)
{
    static int ph;
    int r = 0;
    r |= input_tick();
    if (mode == M_FIELD) r |= rpg_frame();
    ph ^= 1;
    if (ph) return r;
    tickn++;
    if (err_show) { err_show--; r = 1; }
    switch (mode) {
    case M_VN: r |= vn_tick(); break;
    case M_BATTLE: r |= battle_tick(); break;
    case M_WORLD: case M_FIELD: r |= rpg_tick(); break;
    case M_SELECT: case M_LOG: break;
    default: r |= ui_tick(); break;
    }
    return r;
}
void nv_render(void)
{
    switch (mode) {
    case M_SELECT: sel_render(); break;
    case M_VN: vn_render(); break;
    case M_BATTLE: battle_render(); break;
    case M_LOG: log_render(); break;
    case M_WORLD: case M_FIELD: rpg_render(); break;
    default: ui_render(); break;
    }
    pad_render();
    fps_frame();
    if (err_show) {
        int st[3], ln[3], n, i;
        n = wrap_text(err_msg, GW - 12, 0, st, ln, 2);
        blend(0, 0, GW, 6 + n * 14, RGB565(140, 0, 0), 220);
        for (i = 0; i < n; i++) textn(6, 3 + i * 14, err_msg + st[i], ln[i], C_WHITE, 0);
    }
}
