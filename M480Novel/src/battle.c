#include <stdio.h>
/* 드래곤퀘스트풍 1인칭 커맨드 전투 */
#include "nv.h"
#include <stdlib.h>

void member_levelup(Member *m);
void dungeon_battle_done(int won);
extern wchar_t *vn_lose_label;

/* ---------- 경험치 (대화 쪽에서도 사용) ---------- */
int party_gain_exp(int exp, wchar_t msgs[][96], int max)
{
    int i, n = 0;
    for (i = 0; i < S.nparty; i++) {
        Member *m = &S.mem[S.party[i]];
        MemberDef *d = &mdefs[m->def];
        if (m->hp <= 0) continue;
        m->exp += exp;
        while (m->exp >= exp_need(m->lv) && m->lv < 99) {
            int oh = m->mhp, os = m->msp, j;
            m->exp -= exp_need(m->lv);
            member_levelup(m);
            m->hp += m->mhp - oh; m->sp += m->msp - os;
            if (n < max) w_fmt(msgs[n++], 96, L"%s의 레벨이 %d(으)로 올랐다!", d->name, m->lv);
            for (j = 0; j < d->nlearn; j++) if (d->learn_lv[j] == m->lv && n < max)
                w_fmt(msgs[n++], 96, L"%s은(는) %s을(를) 익혔다!", d->name, skills[d->learn_sk[j]].name);
        }
    }
    return n;
}
static int knows(Member *m, int sk)
{
    MemberDef *d = &mdefs[m->def];
    int j;
    for (j = 0; j < d->nlearn; j++) if (d->learn_sk[j] == sk && d->learn_lv[j] <= m->lv) return 1;
    return 0;
}
static int skill_list(Member *m, int *out)
{
    MemberDef *d = &mdefs[m->def];
    int j, n = 0;
    for (j = 0; j < d->nlearn; j++) if (d->learn_lv[j] <= m->lv) out[n++] = d->learn_sk[j];
    for (j = 0; j < m->nxsk; j++) out[n++] = m->xsk[j];
    return n;
}

/* ---------- 전투 상태 ---------- */
#define MAXE 5
typedef struct {
    int def, hp, mhp, alive, blink, fade, atkb, defb, gone;
    wchar_t name[NAMEMAX + 4];
    Img *im;
    int x, y, w, h;
} BEnemy;
typedef struct { int tf, atkb, defb, bt, defend, flash; } BParty;
static BEnemy en[MAXE];
static int nen;
static BParty bp[4];
static int boss, noesc, flee_try;
static wchar_t bgname[NAMEMAX], prev_bgm[NAMEMAX];

/* ---------- 옆에서 보는 전투 (game.txt: 전투방식 = 옆) ---------- */
typedef struct { SprSet ss; int has, ai, t, dx, busy, fx, fy, tf, st, mx, flip, ko; const wchar_t *mv; Img *im; } Actor;
enum { ST_IDLE, ST_GO, ST_ACT, ST_BACK };
#define RUNSPD 16
static Actor pa[4], ea[MAXE];
static void battle_render_fp(void);
typedef struct { int x, y, val, t; u16 col; } Pop;
static Pop pops[8];
static int side, grid;
static int g_key(int k); static int g_tap(int x, int y); static void g_tick(void); static void g_render(void); static void g_start(void); static void g_after(void); static void g_next(void);
static void a_play(Actor *a, const wchar_t *nm)
{
    int i;
    if (!a->has) return;
    i = spr_find(&a->ss, nm);
    if (i < 0) i = spr_find(&a->ss, L"대기");
    if (i < 0) i = 0;
    a->ai = i; a->t = 0;
}
static int a_is(Actor *a, const wchar_t *nm) { return a->has && a->ai >= 0 && a->ai < a->ss.nan && w_eq(a->ss.an[a->ai].name, nm); }
static int a_len(Actor *a, const wchar_t *nm) { int i = spr_find(&a->ss, nm); return i < 0 ? 0 : spr_ticks(&a->ss, i); }
static void pop_add(int x, int y, int val, u16 col)
{
    int i, k = 0;
    for (i = 0; i < 8; i++) if (!pops[i].t) { k = i; break; } else if (pops[i].t > pops[k].t) k = i;
    pops[k].x = x; pops[k].y = y; pops[k].val = val; pops[k].t = 1; pops[k].col = col;
}

enum { P_MSG = 1, P_CMD, P_SKILL, P_ITEM, P_TE, P_TA, P_EXEC, P_END };
static int phase, actor, csel, lsel, ltop, tsel, ret_phase;
static int lst[MAXSKILL], nlst;

enum { A_ATK = 1, A_SKILL, A_ITEM, A_DEF, A_FLEE };
typedef struct { int who, kind, sk, tgt, spd; } Act;    /* who: 0..3 파티, 10+ 적 */
static Act acts[12], plan[4];
static int nacts, cur_act;

/* 메시지 + 효과 */
enum { EV_NONE, EV_BLINK, EV_SHAKE, EV_DIE, EV_FLASH_P, EV_FLASH_ALL, EV_SE, EV_PACT, EV_EACT, EV_PKO, EV_WIN };
typedef struct { wchar_t t[96]; int ev, arg, val; const wchar_t *se; u16 col; wchar_t vo[12]; } Msg;
static int pending_val;
static Msg mq[24];
static int nmq, mshow, mtimer;
static wchar_t mwin[4][96];
static int nmwin;
static int shake, flashall, endstate;
static u16 flash_col;
static int result_win;

/* ---------- 전투 음성 (원작 voice\\B000xxxxx) ----------
   voice\\전투음성.txt : "B0001 19 01234" = 넵튠 19번(작은 피해) 변형 0~4
   번호: 0~14 공격·기술, 17 교대, 18 변신, 19 작은 피해, 20 큰 피해, 21 쓰러짐, 22 부활,
         23 도구, 24 회복, 29 싸움 시작, 30 강적, 31~33 승리, 34 도망, 35 레벨 업, 37 보물 */
static Member *pm(int i) { return &S.mem[S.party[i]]; }
static char bv_var[2][10][48][11];
static int bv_loaded;
static wchar_t pend_vo[12];
static void bv_load(void)
{
    wchar_t p[260], *txt, *q;
    bv_loaded = 1;
    memset(bv_var, 0, sizeof bv_var);
    path_of(p, L"voice", L"전투음성", L".txt");
    txt = load_text(p, NULL);
    if (!txt) return;
    for (q = txt; *q;) {
        wchar_t *l = q, *f[4];
        int n;
        while (*q && *q != '\n') q++;
        if (*q) *q++ = 0;
        l = w_trim(l);
        if (l[0] != 'B') continue;
        n = w_split(l, ' ', f, 4);
        if (n >= 3 && wcslen(f[0]) == 5) {
            int k = f[0][1] == '1' ? 1 : 0, c = f[0][4] - '0', cat = w_atoi(f[1]), j;
            if (c < 0 || c > 9 || cat < 0 || cat >= 48) continue;
            for (j = 0; f[2][j] && j < 10; j++) bv_var[k][c][cat][j] = (char)f[2][j];
        }
    }
    free(txt);
}
/* 파티 i 의 음성 하나를 다음 메시지에 붙임 */
static void bvoice(int i, int cat)
{
    MemberDef *d;
    int k = 0, c, n;
    const char *v;
    if (!bv_loaded) bv_load();
    if (i < 0 || i >= S.nparty || cat < 0 || cat >= 48) return;
    d = &mdefs[pm(i)->def];
    c = d->bvo;
    if (bp[i].tf && d->bvo_tf > 0 && bv_var[1][d->bvo_tf][cat][0]) { k = 1; c = d->bvo_tf; }
    if (c <= 0 || c > 9 || !bv_var[k][c][cat][0]) return;
    v = bv_var[k][c][cat]; n = (int)strlen(v);
    w_cpy(pend_vo, k ? L"B100" : L"B000", 12);
    pend_vo[4] = (wchar_t)('0' + c); pend_vo[5] = (wchar_t)('0' + cat / 10); pend_vo[6] = (wchar_t)('0' + cat % 10);
    pend_vo[7] = (wchar_t)v[rnd(n)]; pend_vo[8] = 0;
}
static void bvoice_any(int cat) { int c[4], n = 0, i; for (i = 0; i < S.nparty && i < 4; i++) if (pm(i)->hp > 0) c[n++] = i; if (n) bvoice(c[rnd(n)], cat); }

static void say_(const wchar_t *t, int ev, int arg, const wchar_t *se)
{
    if (nmq >= 24) return;
    w_cpy(mq[nmq].vo, pend_vo, 12); pend_vo[0] = 0;
    w_cpy(mq[nmq].t, t, 96);
    josa_fix(mq[nmq].t);
    mq[nmq].ev = ev; mq[nmq].arg = arg; mq[nmq].se = se; mq[nmq].col = 0;
    mq[nmq].val = pending_val; pending_val = 0;
    nmq++;
}
static void sayf(int ev, int arg, const wchar_t *se, const wchar_t *fmt, ...);
#include <stdarg.h>
static void sayf(int ev, int arg, const wchar_t *se, const wchar_t *fmt, ...)
{
    /* 간단한 포맷: %s %d 만 */
    wchar_t o[96];
    va_list ap;
    int i = 0;
    va_start(ap, fmt);
    while (*fmt && i < 95) {
        if (*fmt == '%' && fmt[1] == 's') { const wchar_t *s = va_arg(ap, const wchar_t *); while (*s && i < 95) o[i++] = *s++; fmt += 2; }
        else if (*fmt == '%' && fmt[1] == 'd') { wchar_t t[16]; int k; w_fmt(t, 16, L"%d", va_arg(ap, int)); for (k = 0; t[k] && i < 95; k++) o[i++] = t[k]; fmt += 2; }
        else o[i++] = *fmt++;
    }
    o[i] = 0;
    va_end(ap);
    say_(o, ev, arg, se);
}
static const wchar_t *se_path(const wchar_t *n)
{
    static wchar_t p[8][260];
    static int k;
    if (!n || !*n) return NULL;
    k = (k + 1) & 7;
    if (!find_media(p[k], L"se", n, 1)) return NULL;
    return p[k];
}

static int p_alive(int i) { return i < S.nparty && pm(i)->hp > 0; }
static int any_party(void) { int i; for (i = 0; i < S.nparty; i++) if (p_alive(i)) return 1; return 0; }
static int any_enemy(void) { int i; for (i = 0; i < nen; i++) if (en[i].alive) return 1; return 0; }
static int p_atk(int i) { int v = pm(i)->atk; if (bp[i].tf) v = v * mdefs[pm(i)->def].tf_rate / 100; return v * (100 + bp[i].atkb) / 100; }
static int p_def(int i) { int v = pm(i)->def_; if (bp[i].tf) v = v * mdefs[pm(i)->def].tf_rate / 100; return v * (100 + bp[i].defb) / 100; }
static int p_mag(int i) { int v = pm(i)->mag; if (bp[i].tf) v = v * mdefs[pm(i)->def].tf_rate / 100; return v; }
static int p_spd(int i) { int v = pm(i)->spd; if (bp[i].tf) v = v * mdefs[pm(i)->def].tf_rate / 100; return v; }
static const wchar_t *p_name(int i) { return member_name(pm(i), bp[i].tf); }
static Enemy *ed(int j) { return &enemies[en[j].def]; }
static int e_def(int j) { return ed(j)->def * (100 + en[j].defb) / 100; }
static int e_atk(int j) { return ed(j)->atk * (100 + en[j].atkb) / 100; }
static int var(int v) { return v * (88 + rnd(25)) / 100; }

/* ---------- 배치 ---------- */
static int enemy_area_top(void) { return 60; }
static int enemy_area_bot(void) { return GH - 108; }
static void layout(void)
{
    int i, alive = 0, tw = 0, x;
    int ah = enemy_area_bot() - enemy_area_top();
    for (i = 0; i < nen; i++) {
        int bw = (GW - 8) / (nen < 1 ? 1 : nen) - 4;
        if (nen == 1) bw = GW * 3 / 4;
        en[i].im = img_get(L"enemy", ed(i)->img, FIT_BOX, bw, ah);
        en[i].w = en[i].im ? en[i].im->w : 56;
        en[i].h = en[i].im ? en[i].im->h : 56;
        tw += en[i].w + 6;
        alive++;
    }
    x = (GW - tw + 6) / 2;
    for (i = 0; i < nen; i++) {
        en[i].x = x;
        en[i].y = enemy_area_bot() - en[i].h;
        x += en[i].w + 6;
    }
}

/* 옆 전투 배치: 적은 왼쪽, 아군은 오른쪽 (발 위치 기준) */
static const short EPOS[5][5][2] = {
    { { 88, 196 } },
    { { 62, 170 }, { 110, 208 } },
    { { 50, 156 }, { 112, 184 }, { 56, 212 } },
    { { 46, 150 }, { 112, 166 }, { 50, 206 }, { 118, 214 } },
    { { 40, 146 }, { 104, 156 }, { 150, 186 }, { 44, 204 }, { 106, 214 } } };
static const short PPOS[4][4][2] = {
    { { 266, 196 } },
    { { 256, 170 }, { 280, 208 } },
    { { 252, 156 }, { 278, 184 }, { 254, 212 } },
    { { 250, 134 }, { 280, 160 }, { 252, 186 }, { 282, 212 } } };
static void side_load_party(int i)
{
    Member *m = pm(i);
    Actor *a = &pa[i];
    a->tf = bp[i].tf;
    a->has = spr_load(&a->ss, member_img(m, bp[i].tf));
    if (!a->has && bp[i].tf) a->has = spr_load(&a->ss, member_img(m, 0));
    a->im = NULL;
    if (!a->has) {
        wchar_t sub[NAMEMAX + 8];
        w_cpy(sub, L"chara\\", NAMEMAX + 8);
        w_cat(sub, member_img(m, bp[i].tf), NAMEMAX + 8);
        a->im = img_get(sub, L"얼굴", FIT_FACE, 40, 40);
    }
    a_play(a, m->hp > 0 ? L"대기" : L"쓰러짐");
    a->ko = m->hp <= 0;
    if (m->hp <= 0) a->t = 999;
}
static void layout_side(void)
{
    int i, n = nen > 5 ? 5 : nen, np = S.nparty > 4 ? 4 : S.nparty;
    memset(pa, 0, sizeof(pa)); memset(ea, 0, sizeof(ea)); memset(pops, 0, sizeof(pops));
    for (i = 0; i < np; i++) {
        pa[i].fx = PPOS[np - 1][i][0]; pa[i].fy = PPOS[np - 1][i][1];
        side_load_party(i);
        pa[i].t = rnd(8);
    }
    for (i = 0; i < nen; i++) {
        Actor *a = &ea[i];
        int h;
        a->fx = EPOS[n - 1][i % 5][0]; a->fy = EPOS[n - 1][i % 5][1];
        a->has = spr_load(&a->ss, ed(i)->img);
        if (a->has) { a_play(a, L"대기"); a->t = rnd(10); h = a->ss.height ? a->ss.height : 60; en[i].w = 56; }
        else {
            a->im = img_get(L"enemy", ed(i)->img, FIT_BOX, nen == 1 ? 140 : 96, nen == 1 ? 150 : 110);
            h = a->im ? a->im->h : 56; en[i].w = a->im ? a->im->w : 56;
        }
        en[i].h = h; en[i].x = a->fx - en[i].w / 2; en[i].y = a->fy - h;
    }
}

int battle_force_tf;
int battle_first;
static int b_hits;              /* 누가 누구를 친 횟수 (막힌 전투 알아채기) */                 /* 필드에서: 1 선제공격(우리가 먼저 침) 2 기습(적이 먼저 침) */
static int first_kind;
/* 전투 돌입: 먼저 '로딩' 화면을 한 번 보여 준 뒤 다음 틱에 실제로 준비 (그림 불러오느라 멈춘 것처럼 보이지 않게) */
static int bload;                                    /* >0: 로딩 화면 중 */
static wchar_t bl_list[200], bl_bg[NAMEMAX], bl_bgm[NAMEMAX];
static int bl_boss, bl_noesc;
static void battle_start_real(const wchar_t *list, int isboss, const wchar_t *bg, int noescape, const wchar_t *bgm);
void battle_start(const wchar_t *list, int isboss, const wchar_t *bg, int noescape, const wchar_t *bgm)
{
    w_cpy(bl_list, list ? list : L"", 200);
    w_cpy(bl_bg, bg ? bg : L"", NAMEMAX);
    w_cpy(bl_bgm, bgm ? bgm : L"", NAMEMAX);
    bl_boss = isboss; bl_noesc = noescape;
    bload = 3;
    se_ok();
    set_mode(M_BATTLE);
}
static void battle_start_real(const wchar_t *list, int isboss, const wchar_t *bg, int noescape, const wchar_t *bgm)
{
    wchar_t l[200], *p[MAXE];
    int n, i, j;
    memset(en, 0, sizeof(en));
    memset(bp, 0, sizeof(bp));
    if (battle_force_tf) { bp[0].tf = 1; battle_force_tf = 0; }
    nen = 0;
    w_cpy(l, list, 200);
    for (i = 0; l[i]; i++) if (l[i] == '+') l[i] = ',';
    n = w_split(l, ',', p, MAXE);
    for (i = 0; i < n; i++) {
        int d = find_enemy(p[i]);
        if (d < 0) { err_add(L"enemies.txt 에 '%s' 없음", p[i]); continue; }
        en[nen].def = d;
        en[nen].hp = en[nen].mhp = enemies[d].hp;
        en[nen].alive = 1;
        nen++;
    }
    if (!nen) { /* 싸울 적이 없음 */
        set_mode(M_VN);
        if (in_dungeon()) dungeon_battle_done(1); else vn_battle_result(1);
        return;
    }
    /* 같은 이름이 여럿이면 A B C */
    for (i = 0; i < nen; i++) {
        int cnt = 0, k = 0;
        for (j = 0; j < nen; j++) if (en[j].def == en[i].def) { if (j < i) k++; cnt++; }
        if (cnt > 1) w_fmt(en[i].name, NAMEMAX + 4, L"%s %c", ed(i)->name, 'A' + k);
        else w_cpy(en[i].name, ed(i)->name, NAMEMAX + 4);
    }
    boss = isboss; noesc = noescape; flee_try = 0;
    w_cpy(bgname, bg && *bg ? bg : G.battle_bg, NAMEMAX);
    w_cpy(prev_bgm, cur_bgm, NAMEMAX);
    play_bgm_name(bgm && *bgm ? bgm : isboss && G.bgm_boss[0] ? G.bgm_boss : G.bgm_battle);
    side = G.battle_side;
    if (side) layout_side(); else layout();
    grid = G.battle_grid;
    if (grid) { side = 0; g_start(); }
    nmq = mshow = 0; nmwin = 0;
    shake = flashall = 0; endstate = 0;
    pend_vo[0] = 0;
    bvoice_any(isboss ? 30 : 29);
    if (nen == 1) sayf(0, 0, NULL, L"%s이(가) 나타났다!", en[0].name);
    else sayf(0, 0, NULL, L"%s 무리가 나타났다!", ed(0)->name);
    first_kind = battle_first; battle_first = 0;
    if (first_kind == 1) {                /* 필드에서 먼저 때림: 적 모두 조금 다치고 우리가 먼저 움직임 */
        int k2;
        for (k2 = 0; k2 < nen; k2++) { int d = en[k2].mhp / 10 + 1; if (d >= en[k2].hp) d = en[k2].hp - 1; if (d > 0) en[k2].hp -= d; }
        sayf(0, 0, NULL, L"선제공격! 적이 비틀거린다!");
    } else if (first_kind == 2) sayf(0, 0, NULL, L"기습을 당했다!");
    phase = P_MSG; ret_phase = grid ? 24 /* P_GAFTER */ : P_CMD;
    actor = 0;
    set_mode(M_BATTLE);
}

/* ---------- 행동 실행 ---------- */
static int rand_alive_enemy(void) { int c[MAXE], n = 0, i; for (i = 0; i < nen; i++) if (en[i].alive) c[n++] = i; return n ? c[rnd(n)] : -1; }
static int rand_alive_party(void) { int c[4], n = 0, i; for (i = 0; i < S.nparty; i++) if (p_alive(i)) c[n++] = i; return n ? c[rnd(n)] : -1; }

static void hit_enemy(int j, int dmg, const wchar_t *se)
{
    if (!en[j].alive) return;
    if (dmg < 0) dmg = 0;
#ifdef RPGDBG
    fprintf(stderr, "  E%d <- %d\n", j, dmg);
    b_hits++;
#endif
    en[j].hp -= dmg;
    pending_val = dmg > 0 ? dmg : -1;
    if (dmg > 0) sayf(EV_BLINK, j, se, L"%s에게 %d의 피해!", en[j].name, dmg);
    else sayf(EV_BLINK, j, NULL, L"%s에게 피해를 주지 못했다!", en[j].name);
    if (en[j].hp <= 0) { en[j].hp = 0; en[j].alive = 0; sayf(EV_DIE, j, NULL, L"%s을(를) 쓰러뜨렸다!", en[j].name); }
}
static void hit_party(int i, int dmg, const wchar_t *se)
{
    Member *m = pm(i);
    if (m->hp <= 0) return;
#ifdef RPGDBG
    { extern char *getenv(const char *); if (getenv("NVGOD")) dmg = 0; fprintf(stderr, "  P%d <- %d\n", i, dmg); }
    b_hits++;
#endif
    if (bp[i].defend) dmg /= 2;
    if (dmg < 0) dmg = 0;
    m->hp -= dmg;
    pending_val = dmg > 0 ? dmg : -1;
    if (dmg > 0 && m->hp > 0) bvoice(i, dmg * 4 > m->mhp ? 20 : 19);
    if (dmg > 0 && m->hp <= 0) bvoice(i, 21);
    if (dmg > 0) sayf(EV_SHAKE, i, se, L"%s은(는) %d의 피해를 입었다!", p_name(i), dmg);
    else sayf(EV_SHAKE, i, NULL, L"%s은(는) 피해를 입지 않았다!", p_name(i));
    if (m->hp <= 0) { m->hp = 0; bp[i].tf = 0; sayf(EV_PKO, i, NULL, L"%s은(는) 쓰러졌다…", p_name(i)); }
}
static void heal_party(int i, int amt, int sp)
{
    Member *m = pm(i);
    if (m->hp <= 0) return;
    if (sp) { int o = m->sp; m->sp += amt; if (m->sp > m->msp) m->sp = m->msp; pending_val = 200000 + m->sp - o; sayf(EV_FLASH_P, i, NULL, L"%s의 SP가 %d 회복되었다!", p_name(i), m->sp - o); }
    else { int o = m->hp; m->hp += amt; if (m->hp > m->mhp) m->hp = m->mhp; pending_val = 100000 + m->hp - o; sayf(EV_FLASH_P, i, NULL, L"%s의 HP가 %d 회복되었다!", p_name(i), m->hp - o); }
}

/* 격자 전투 범위 기술: 켜져 있으면 표시된 사람만 맞음 (비트: 적 aoe_en, 아군 aoe_pt) */
static int aoe_on, aoe_en, aoe_pt;
#define AOE_E(i) (aoe_on && !((aoe_en >> (i)) & 1))
#define AOE_P(i) (aoe_on && !((aoe_pt >> (i)) & 1))
static void use_effect(int who, Skill *s, int tgt, int isitem)
{
    int i, pw = s->power;
    int mag = who < 10 ? p_mag(who) : ed(who - 10)->mag;
    int atk = who < 10 ? p_atk(who) : e_atk(who - 10);
    const wchar_t *se = se_path(s->se[0] ? s->se : (s->type == SK_HEAL || s->type == SK_REVIVE || s->type == SK_SPHEAL) ? G.se_heal : s->magic ? G.se_magic : G.se_hit);
    int enemy_side = who >= 10;
    switch (s->type) {
    case SK_ATTACK: {
        if (!enemy_side) {
            int lo = s->target == TG_ENEMIES || aoe_on ? 0 : tgt, hi = s->target == TG_ENEMIES || aoe_on ? nen - 1 : tgt;
            if (!aoe_on && s->target != TG_ENEMIES && !en[tgt].alive) { tgt = rand_alive_enemy(); if (tgt < 0) return; lo = hi = tgt; }
            if (s->magic || isitem) flash_col = s->color, flashall = 3;
            for (i = lo; i <= hi; i++) if (en[i].alive && !AOE_E(i)) {
                int d = s->magic || isitem ? var(pw + mag * pw / 40) - e_def(i) / 8 : var(atk * pw / 100) / 2 - e_def(i) / 4;
                if (G.orig) d = s->magic ? var(mag * 4 * pw / 100) - e_def(i) / 2 : var(atk * 4 * pw / 100) - e_def(i);
                if (d < 1) d = rnd(2) + (s->magic ? 1 : 0);
                hit_enemy(i, d, se);
            }
        } else {
            int lo = s->target == TG_ENEMIES ? 0 : tgt, hi = s->target == TG_ENEMIES ? S.nparty - 1 : tgt;
            if (s->magic) flash_col = s->color, flashall = 3;
            for (i = lo; i <= hi; i++) if (p_alive(i)) {
                int d = s->magic ? var(pw + mag * pw / 40) - p_def(i) / 8 : var(atk * pw / 100) / 2 - p_def(i) / 4;
                if (G.orig) d = s->magic ? var(mag * 2 * pw / 100) - p_def(i) / 2 : var(atk * 2 * pw / 100) - p_def(i);
                if (d < 1) d = rnd(2);
                hit_party(i, d, se_path(G.se_dmg));
            }
        }
        break;
    }
    case SK_HEAL: case SK_SPHEAL:
        if (!enemy_side) {
            int lo = s->target == TG_ALLIES || aoe_on ? 0 : tgt, hi = s->target == TG_ALLIES || aoe_on ? S.nparty - 1 : tgt;
            if (s->target == TG_SELF) lo = hi = who;
            if (se) snd_se(se);
            for (i = lo; i <= hi; i++) if (!AOE_P(i)) heal_party(i, s->type == SK_SPHEAL ? pw : pw + (isitem ? 0 : mag / 2), s->type == SK_SPHEAL);
        } else {
            int j = who - 10, o = en[j].hp;
            en[j].hp += pw + mag / 2;
            if (en[j].hp > en[j].mhp) en[j].hp = en[j].mhp;
            sayf(0, 0, se, L"%s의 HP가 %d 회복되었다!", en[j].name, en[j].hp - o);
        }
        break;
    case SK_REVIVE:
        if (!enemy_side && tgt >= 0 && tgt < S.nparty) {
            Member *m = pm(tgt);
            if (m->hp > 0) { sayf(0, 0, NULL, L"그러나 아무 일도 일어나지 않았다."); break; }
            m->hp = m->mhp * (pw ? pw : 50) / 100;
            if (m->hp < 1) m->hp = 1;
            bvoice(tgt, 22);
            sayf(EV_FLASH_P, tgt, se, L"%s이(가) 다시 일어났다!", p_name(tgt));
        }
        break;
    case SK_BUFF:
        if (!enemy_side) {
            int lo = s->target == TG_ALLIES || aoe_on ? 0 : tgt, hi = s->target == TG_ALLIES || aoe_on ? S.nparty - 1 : tgt;
            if (s->target == TG_SELF) lo = hi = who;
            for (i = lo; i <= hi; i++) if (p_alive(i) && !AOE_P(i)) { bp[i].atkb = pw; bp[i].defb = pw; bp[i].bt = 4; sayf(EV_FLASH_P, i, se, L"%s의 공격력과 방어력이 올랐다!", p_name(i)); }
        } else {
            int j = who - 10;
            en[j].atkb = pw;
            sayf(0, 0, se, L"%s의 공격력이 올랐다!", en[j].name);
        }
        break;
    case SK_DEBUF:
        if (!enemy_side) {
            int lo = s->target == TG_ENEMIES || aoe_on ? 0 : tgt, hi = s->target == TG_ENEMIES || aoe_on ? nen - 1 : tgt;
            for (i = lo; i <= hi; i++) if (en[i].alive && !AOE_E(i)) { en[i].defb = -pw; sayf(EV_BLINK, i, se, L"%s의 방어력이 내려갔다!", en[i].name); }
        } else {
            for (i = 0; i < S.nparty; i++) if (p_alive(i)) bp[i].defb = -pw;
            sayf(EV_SHAKE, 0, se, L"모두의 방어력이 내려갔다!");
        }
        break;
    case SK_TRANSFORM:
        if (!enemy_side) {
            if (bp[who].tf) { sayf(0, 0, NULL, L"이미 변신해 있다!"); break; }
            flash_col = s->color ? s->color : C_WHITE;
            {
                const wchar_t *old = p_name(who);
                wchar_t on[NAMEMAX];
                w_cpy(on, old, NAMEMAX);
                bp[who].tf = 1;
                sayf(EV_FLASH_ALL, who, se, L"%s은(는) 빛에 휩싸였다…!", on);
                sayf(EV_FLASH_P, who, NULL, L"%s(으)로 변신했다!", p_name(who));
            }
        }
        break;
    }
}

static int force_tgt = -1;           /* 격자 전투: 적이 노릴 아군 */
static int combo_n, combo_i;         /* 격자 전투 연속 공격: 전체 횟수 / 지금 몇 번째 */
static int force_skill;              /* 1 기술만, -1 기술 안 씀, 0 원래대로 */
static void do_act(Act *a)
{
    nmwin = 0;
    if (a->who < 10) {
        int i = a->who;
        Member *m = pm(i);
        if (m->hp <= 0) return;
        if (!any_enemy()) return;
        switch (a->kind) {
        case A_ATK: {
            int t = a->tgt;
            if (t < 0 || !en[t].alive) t = rand_alive_enemy();
            if (t < 0) return;
            pending_val = 10 + t;
            if (combo_i == 0) { static const int ac[5] = { 0, 1, 3, 4, 7 }; bvoice(i, ac[rnd(5)]); }
            if (combo_n <= 1) sayf(EV_PACT, i, NULL, L"%s의 공격!", p_name(i));
            else if (combo_i == 0) sayf(EV_PACT, i, NULL, L"%s의 %d연속 공격!", p_name(i), combo_n);
            else sayf(EV_PACT, i, NULL, L"%d타째!", combo_i + 1);
            if (rnd(24) == 0) {
                int d = G.orig ? var(p_atk(i) * 6) : var(p_atk(i));
                sayf(EV_FLASH_ALL, 0, NULL, L"회심의 일격!");
                hit_enemy(t, d, se_path(G.se_hit));
            } else if (rnd(32) == 0) {
                sayf(0, 0, NULL, L"%s은(는) 재빨리 피했다!", en[t].name);
            } else {
                int d = G.orig ? var(p_atk(i) * 4) - e_def(t) : var(p_atk(i)) / 2 - e_def(t) / 4;
                if (combo_n > 1) d = d * 70 / 100;          /* 연속 공격은 한 번이 조금 약함 */
                if (d < 1) d = rnd(2);
                hit_enemy(t, d, se_path(G.se_hit));
            }
            break;
        }
        case A_SKILL: {
            Skill *s = &skills[a->sk];
            if (m->sp < s->sp) { sayf(0, 0, NULL, L"%s은(는) %s을(를) 쓰려 했지만 SP가 모자라다!", p_name(i), s->name); break; }
            m->sp -= s->sp;
            pending_val = s->type == SK_ATTACK ? (s->target == TG_ENEMIES ? 1009 : 1010 + (a->tgt < 0 ? 0 : a->tgt)) : 1000;
            bvoice(i, s->type == SK_ATTACK ? 10 + rnd(5) : s->type == SK_TRANSFORM ? 18 : (s->type == SK_HEAL || s->type == SK_SPHEAL || s->type == SK_REVIVE) ? 24 : 2 + rnd(3) * 2);
            sayf(EV_PACT, i, NULL, L"%s은(는) %s을(를) 사용했다!", p_name(i), s->name);
            use_effect(i, s, a->tgt, 0);
            break;
        }
        case A_ITEM: {
            Skill *s = &items[a->sk];
            if (inv_count(a->sk) <= 0) { sayf(0, 0, NULL, L"%s이(가) 이제 없다!", s->name); break; }
            inv_add(a->sk, -1);
            pending_val = 2000;
            bvoice(i, 23);
            sayf(EV_PACT, i, NULL, L"%s은(는) %s을(를) 사용했다!", p_name(i), s->name);
            use_effect(i, s, a->tgt, 1);
            break;
        }
        case A_DEF:
            sayf(0, 0, NULL, L"%s은(는) 몸을 지키고 있다.", p_name(i));
            break;
        }
    } else {
        int j = a->who - 10, t;
        Enemy *e;
        if (!en[j].alive || !any_party()) return;
        e = ed(j);
        if (e->nskill && force_skill >= 0 && (force_skill > 0 || rnd(100) < e->ai_rate)) {
            Skill *s = &skills[e->skills[rnd(e->nskill)]];
            t = force_tgt >= 0 && p_alive(force_tgt) ? force_tgt : rand_alive_party();
            pending_val = 10 + (t < 0 ? 0 : t);
            sayf(EV_EACT, j, NULL, L"%s은(는) %s을(를) 사용했다!", en[j].name, s->name);
            use_effect(a->who, s, t, 0);
        } else {
            t = force_tgt >= 0 && p_alive(force_tgt) ? force_tgt : rand_alive_party();
            if (t < 0) return;
            pending_val = 10 + t;
            sayf(EV_EACT, j, NULL, L"%s의 공격!", en[j].name);
            if (rnd(32) == 0) {
                sayf(EV_SHAKE, 0, NULL, L"통한의 일격!");
                hit_party(t, G.orig ? var(e_atk(j) * 3) : var(e_atk(j)), se_path(G.se_dmg));
            } else if (rnd(28) == 0) sayf(0, 0, NULL, L"%s은(는) 재빨리 피했다!", p_name(t));
            else {
                int d = G.orig ? var(e_atk(j) * 2) - p_def(t) : var(e_atk(j)) / 2 - p_def(t) / 4;
                if (d < 1) d = rnd(2);
                hit_party(t, d, se_path(G.se_dmg));
            }
        }
    }
}

static int cmp_spd(const void *a, const void *b) { return ((const Act *)b)->spd - ((const Act *)a)->spd; }

static void begin_turn(void)
{
    int i;
    nacts = 0;
    for (i = 0; i < S.nparty; i++) if (p_alive(i)) {
        acts[nacts] = plan[i];
        acts[nacts].who = i;
        acts[nacts].spd = plan[i].kind == A_DEF ? 9999 : p_spd(i) * (80 + rnd(40)) / 100;
        bp[i].defend = plan[i].kind == A_DEF;
        nacts++;
    }
    for (i = 0; i < nen; i++) if (en[i].alive) {
        acts[nacts].who = 10 + i;
        acts[nacts].kind = A_ATK;
        acts[nacts].spd = ed(i)->spd * (80 + rnd(40)) / 100;
        nacts++;
    }
    qsort(acts, nacts, sizeof(Act), cmp_spd);
    cur_act = 0;
    phase = P_EXEC;
}
static void win_battle(void)
{
    int i, exp = 0, gold = 0, n;
    wchar_t m[8][96];
    for (i = 0; i < nen; i++) { exp += ed(i)->exp; gold += ed(i)->gold; }
    play_bgm_name(G.bgm_win[0] ? G.bgm_win : NULL);
    nmwin = 0;
    {
        int low = 0, full = 1;
        for (i = 0; i < S.nparty; i++) { Member *mm = pm(i); if (mm->hp <= 0 || mm->hp * 10 < mm->mhp * 3) low = 1; if (mm->hp * 10 < mm->mhp * 8) full = 0; }
        bvoice_any(low ? 33 : full ? 31 : 32);
    }
    sayf(EV_WIN, 0, NULL, L"적을 모두 물리쳤다!");
    if (exp) sayf(0, 0, NULL, L"경험치 %d을(를) 얻었다.", exp);
    if (gold) { S.gold += gold; sayf(0, 0, NULL, L"%d%s을(를) 손에 넣었다.", gold, G.money); }
    for (i = 0; i < nen; i++) {
        Enemy *e = ed(i);
        if (e->drop >= 0 && rnd(100) < e->droprate) { inv_add(e->drop, 1); sayf(0, 0, NULL, L"%s을(를) 손에 넣었다!", items[e->drop].name); }
    }
    {
        int lv0[4], k;
        for (k = 0; k < S.nparty && k < 4; k++) lv0[k] = pm(k)->lv;
        n = party_gain_exp(exp, m, 8);
        for (k = 0; k < S.nparty && k < 4; k++) if (pm(k)->lv > lv0[k]) { bvoice(k, 35); break; }
    }
    for (i = 0; i < n; i++) sayf(0, 0, se_path(G.se_heal), L"%s", m[i]);
    endstate = 1;
}
static void lose_battle(void)
{
    nmwin = 0;
    play_bgm_name(G.bgm_lose[0] ? G.bgm_lose : NULL);
    sayf(0, 0, NULL, L"모두 쓰러지고 말았다…");
    endstate = 2;
}
static void next_act(void)
{
    while (1) {
        if (!any_enemy()) { win_battle(); phase = P_MSG; ret_phase = P_END; return; }
        if (!any_party()) { lose_battle(); phase = P_MSG; ret_phase = P_END; return; }
        if (cur_act >= nacts) {
            int i;
            for (i = 0; i < S.nparty; i++) { bp[i].defend = 0; if (bp[i].bt > 0 && --bp[i].bt == 0) { bp[i].atkb = bp[i].defb = 0; } }
            actor = 0;
            while (actor < S.nparty && !p_alive(actor)) actor++;
            phase = P_CMD; csel = 0;
            return;
        }
        if (acts[cur_act].kind == A_FLEE) {
            int i, ps = 0, es = 0, ok;
            cur_act++;
            for (i = 0; i < S.nparty; i++) if (p_alive(i)) ps += p_spd(i);
            for (i = 0; i < nen; i++) if (en[i].alive) es += ed(i)->spd;
            ok = rnd(100) < 50 + (ps - es) * 3 + flee_try * 15;
            flee_try++;
            nmwin = 0;
            if (ok) { bvoice_any(34); sayf(0, 0, NULL, L"무사히 도망쳤다!"); endstate = 3; phase = P_MSG; ret_phase = P_END; return; }
            sayf(0, 0, NULL, L"그러나 돌아서 도망칠 수 없었다!");
            phase = P_MSG; ret_phase = P_EXEC;
            return;
        }
        do_act(&acts[cur_act++]);
        if (nmq) { phase = P_MSG; ret_phase = P_EXEC; return; }
    }
}
static void finish(void)
{
    int won = endstate == 1 || endstate == 3;
    int i;
    for (i = 0; i < S.nparty; i++) bp[i].tf = 0;
    play_bgm_name(prev_bgm[0] ? prev_bgm : NULL);
    if (rpg_active()) rpg_battle_done(won || endstate == 3);
    else if (in_dungeon()) dungeon_battle_done(won || endstate == 3);
    else vn_battle_result(won);
}

/* ---------- 메시지 진행 ---------- */
static void show_next_msg(void)
{
    Msg *m;
    if (mshow >= nmq) {
        nmq = mshow = 0;
        if (ret_phase == P_END) { phase = P_END; finish(); return; }
        if (ret_phase == P_EXEC) { phase = P_EXEC; next_act(); return; }
        if (grid && ret_phase == 24) { phase = 24; g_after(); return; }
        phase = ret_phase;
        return;
    }
    m = &mq[mshow++];
    if (nmwin >= 4) { memmove(mwin, mwin + 1, sizeof(mwin[0]) * 3); nmwin = 3; }
    w_cpy(mwin[nmwin++], m->t, 96);
    if (m->se) snd_se(m->se);
#ifdef RPGDBG
    if (m->vo[0]) fprintf(stderr, "VOICE %ls\n", m->vo);
#endif
    if (m->vo[0] && cfg_voice) { wchar_t p[260]; if (find_media(p, L"voice", m->vo, 1)) snd_voice(p); }
    if (grid) { int g_msg_ev(Msg *m); if (g_msg_ev(m)) return; }
    if (side) {
        int i;
        Actor *a;
        switch (m->ev) {
        case EV_PACT: {
            int kind = m->val / 1000, tg = m->val % 1000 - 10, go = 0;
            a = &pa[m->arg];
            for (i = 0; i < 4; i++) pa[i].busy = 0;
            a->busy = 1; a->t = 0;
            if (!a->has) break;
            a->mv = kind == 1 ? L"기술" : kind == 2 ? L"도구" : L"공격";
            if (spr_find(&a->ss, a->mv) < 0) a->mv = kind == 2 ? L"대기" : L"공격";
            if (kind != 2 && (m->val % 1000) >= 9) {
                int tx = tg >= 0 && tg < nen ? ea[tg].fx + 50 : 160;
                a->mx = tx - a->fx;
                if (a->mx > -30) a->mx = 0;
            } else a->mx = 0;
            if (a->mx) { a->st = ST_GO; a_play(a, L"달리기"); go = -a->mx / RUNSPD + 1; }
            else { a->st = ST_ACT; a_play(a, a->mv); }
            mtimer = go + a_len(a, a->mv) * 55 / 100;
            if (mtimer < 8) mtimer = 8;
            return;
        }
        case EV_EACT: {
            int tg = m->val - 10;
            a = &ea[m->arg];
            a->busy = 1; a->t = 0;
            a->mx = (tg >= 0 && tg < 4 ? pa[tg].fx : 260) - 46 - a->fx;
            if (a->mx < 20) a->mx = 0;
            a->mv = L"공격";
            if (a->mx) { a->st = ST_GO; if (a->has) a_play(a, L"대기"); }
            else { a->st = ST_ACT; if (a->has) a_play(a, a->mv); }
            mtimer = (a->mx / RUNSPD + 1) + (a->has ? a_len(a, L"공격") * 55 / 100 : 6);
            if (mtimer < 8) mtimer = 8;
            return;
        }
        case EV_BLINK:
            a = &ea[m->arg];
            en[m->arg].blink = 6;
            if (!m->val) { mtimer = 10; return; }
            if (!en[m->arg].gone && a->st == ST_IDLE) a_play(a, L"피격");
            pop_add(a->fx + a->dx, a->fy - (en[m->arg].h > 20 ? en[m->arg].h * 3 / 4 : 30), m->val, C_WHITE);
            mtimer = 14 - cfg_speed;
            return;
        case EV_SHAKE:
            a = &pa[m->arg];
            shake = 4;
            if (!m->val) { mtimer = 10; return; }    /* '통한의 일격!' 같은 알림 */
            bp[m->arg].flash = 6;
            if (a->st == ST_IDLE) a_play(a, L"피격");
            pop_add(a->fx + a->dx, a->fy - (a->has && a->ss.height ? a->ss.height * 3 / 4 : 40), m->val, C_ORANGE);
            mtimer = 14 - cfg_speed;
            return;
        case EV_DIE:
            a = &ea[m->arg];
            en[m->arg].gone = 1; a->st = ST_IDLE; a->dx = 0; a->flip = 0;
            if (a->has && spr_find(&a->ss, L"쓰러짐") >= 0) { a_play(a, L"쓰러짐"); en[m->arg].fade = a_len(a, L"쓰러짐") + 8; }
            else en[m->arg].fade = 8;
            mtimer = 16 - cfg_speed;
            return;
        case EV_PKO:
            pa[m->arg].ko = 1;
            a_play(&pa[m->arg], L"쓰러짐");
            break;
        case EV_FLASH_P:
            bp[m->arg].flash = 6;
            if (m->val >= 100000) {
                a = &pa[m->arg];
                pop_add(a->fx, a->fy - (a->has && a->ss.height ? a->ss.height : 60), m->val, m->val >= 200000 ? C_BLUE : C_GREEN);
            }
            if (bp[m->arg].tf != pa[m->arg].tf) side_load_party(m->arg);
            return;
        case EV_WIN:
            for (i = 0; i < S.nparty && i < 4; i++) if (pm(i)->hp > 0) { pa[i].busy = 0; a_play(&pa[i], L"승리"); }
            break;
        }
    }
    switch (m->ev) {
    case EV_BLINK: en[m->arg].blink = 6; break;
    case EV_DIE: en[m->arg].fade = 8; break;
    case EV_SHAKE: shake = 6; bp[m->arg].flash = 6; break;
    case EV_FLASH_P: bp[m->arg].flash = 6; break;
    case EV_FLASH_ALL: flashall = 4; break;
    }
    mtimer = 20 - cfg_speed * 2;
}

/* ---------- 명령 입력 ---------- */
static const wchar_t *cmds[5] = { L"공격", L"기술", L"도구", L"방어", L"도망" };
static int ncmd(void) { return 5; }
static void prev_actor(void)
{
    int a = actor - 1;
    while (a >= 0 && !p_alive(a)) a--;
    if (a >= 0) { actor = a; csel = 0; phase = P_CMD; se_cancel(); }
}
static void next_actor(void)
{
    actor++;
    while (actor < S.nparty && !p_alive(actor)) actor++;
    phase = P_CMD; csel = 0;
    if (actor >= S.nparty) begin_turn(), next_act();
}
static int first_alive_e(void) { int i; for (i = 0; i < nen; i++) if (en[i].alive) return i; return 0; }
static int skill_target(int tg) { return tg; }
static void pick_target(int tg)
{
    if (tg == TG_ENEMY) { phase = P_TE; tsel = first_alive_e(); }
    else if (tg == TG_ALLY || tg == TG_DEAD) { phase = P_TA; tsel = actor; if (tg == TG_DEAD) { int i; for (i = 0; i < S.nparty; i++) if (!p_alive(i)) { tsel = i; break; } } }
    else { plan[actor].tgt = tg == TG_SELF ? actor : 0; next_actor(); }
}
static void cmd_ok(void)
{
    plan[actor].kind = 0;
    plan[actor].tgt = -1;
    se_ok();
    switch (csel) {
    case 0: plan[actor].kind = A_ATK; phase = P_TE; tsel = first_alive_e(); break;
    case 1:
        nlst = skill_list(pm(actor), lst);
        if (!nlst) { se_cancel(); return; }
        lsel = ltop = 0; phase = P_SKILL; break;
    case 2: {
        int i;
        nlst = 0;
        for (i = 0; i < S.ninv; i++) if (S.inv[i].n > 0) lst[nlst++] = S.inv[i].item;
        if (!nlst) { se_cancel(); return; }
        lsel = ltop = 0; phase = P_ITEM; break;
    }
    case 3: plan[actor].kind = A_DEF; next_actor(); break;
    case 4:
        if (noesc) { nmwin = 0; sayf(0, 0, NULL, L"이 싸움에서는 도망칠 수 없다!"); phase = P_MSG; ret_phase = P_CMD; return; }
        {
            int i;
            for (i = 0; i < S.nparty; i++) plan[i].kind = A_DEF;
            nacts = 1; acts[0].kind = A_FLEE; acts[0].who = 0; cur_act = 0;
            for (i = 0; i < nen; i++) if (en[i].alive) { acts[nacts].who = 10 + i; acts[nacts].kind = A_ATK; acts[nacts].spd = 0; nacts++; }
            for (i = 0; i < S.nparty; i++) bp[i].defend = 0;
            phase = P_EXEC; next_act();
        }
        break;
    }
}
static void list_ok(void)
{
    int id = lst[lsel];
    if (phase == P_SKILL) {
        Skill *s = &skills[id];
        if (pm(actor)->sp < s->sp) { se_cancel(); return; }
        se_ok();
        plan[actor].kind = A_SKILL; plan[actor].sk = id;
        pick_target(skill_target(s->target));
    } else {
        Skill *s = &items[id];
        se_ok();
        plan[actor].kind = A_ITEM; plan[actor].sk = id;
        pick_target(s->target == TG_ENEMIES || s->target == TG_ALLIES ? s->target : s->target);
    }
}
static void move_e(int d)
{
    int i, t = tsel;
    for (i = 0; i < nen; i++) { t = (t + d + nen) % nen; if (en[t].alive) { tsel = t; se_cur(); return; } }
}
void battle_key(int k)
{
    if (bload) return;
    if (grid && g_key(k)) return;
    if (k == K_SOFTR) k = K_OK;
    if (k == K_SOFTL) k = K_BACK;
    switch (phase) {
    case P_MSG:
        if (k == K_OK || k == K_BACK) mtimer = 0;
        break;
    case P_CMD:
        if (k == K_UP) { csel = (csel + ncmd() - 1) % ncmd(); se_cur(); }
        else if (k == K_DOWN) { csel = (csel + 1) % ncmd(); se_cur(); }
        else if (k == K_OK) cmd_ok();
        else if (k == K_TRI) { csel = 1; cmd_ok(); }     /* △ 기술 */
        else if (k == K_SQR) { csel = 2; cmd_ok(); }     /* □ 도구 */
        else if (k == K_BACK) prev_actor();
        break;
    case P_SKILL: case P_ITEM:
        if (k == K_UP && lsel > 0) { lsel--; se_cur(); }
        else if (k == K_DOWN && lsel < nlst - 1) { lsel++; se_cur(); }
        else if (k == K_OK) list_ok();
        else if (k == K_BACK) { phase = P_CMD; se_cancel(); }
        if (lsel < ltop) ltop = lsel;
        if (lsel >= ltop + 4) ltop = lsel - 3;
        break;
    case P_TE:
        if (k == K_LEFT || k == K_UP) move_e(-1);
        else if (k == K_RIGHT || k == K_DOWN) move_e(1);
        else if (k == K_OK) { se_ok(); plan[actor].tgt = tsel; next_actor(); }
        else if (k == K_BACK) { phase = plan[actor].kind == A_SKILL ? P_SKILL : plan[actor].kind == A_ITEM ? P_ITEM : P_CMD; se_cancel(); }
        break;
    case P_TA:
        if (k == K_LEFT || k == K_UP) { tsel = (tsel + S.nparty - 1) % S.nparty; se_cur(); }
        else if (k == K_RIGHT || k == K_DOWN) { tsel = (tsel + 1) % S.nparty; se_cur(); }
        else if (k == K_OK) { se_ok(); plan[actor].tgt = tsel; next_actor(); }
        else if (k == K_BACK) { phase = plan[actor].kind == A_SKILL ? P_SKILL : P_ITEM; se_cancel(); }
        break;
    }
}
static int stat_w(void) { int n = S.nparty < 1 ? 1 : S.nparty; return (GW - 8) / n; }
#define CMDX 4
#define CMDW 96
static int bot_y(void) { return GH - 102; }
#ifndef PLATE_W
#define PLATE_W 99
#define PLATE_H 48
#endif
/* 원작풍 화면(스킨)일 때의 터치: 명령줄·얼굴판·적·목록을 바로 누름 */
static int sk_tap(int x, int y)
{
    int i, py = GH - PLATE_H - 1, n = S.nparty < 4 ? S.nparty : 4;
    int step = n <= 3 ? 106 : (GW - 4 - PLATE_W) / 3;
    if (phase == P_CMD || phase == P_TE || phase == P_TA) {
        int cy = py - 26;
        if (y >= cy - 3 && y < cy + 22) {                         /* 명령줄 */
            i = (x - 3) / 63;
            if (i < 0) i = 0; if (i > 4) i = 4;
            if (phase != P_CMD) battle_key(K_BACK);
            if (phase == P_CMD) { csel = i; cmd_ok(); }
            return 1;
        }
    }
    if (y >= py - 4) {                                          /* 얼굴판 */
        i = (x - 2) / step; if (i >= n) i = n - 1; if (i < 0) i = 0;
        if (phase == P_TA) { tsel = i; battle_key(K_OK); }
        else if (phase == P_CMD && i < actor) prev_actor();
        return 1;
    }
    if (phase == P_SKILL || phase == P_ITEM) {
        int ly = GH - 50 - 106, ry = ly + 22;
        if (y < ly) { battle_key(K_BACK); return 1; }
        if (y >= ry && y < ry + 4 * 18) {
            int r = ltop + (y - ry) / 18;
            if (r < nlst) { if (r == lsel) list_ok(); else { lsel = r; se_cur(); } }
        } else if (y >= ry + 4 * 18) { if (ltop + 4 < nlst) { ltop++; if (lsel < ltop) lsel = ltop; } }
        else if (ltop > 0) { ltop--; if (lsel >= ltop + 4) lsel = ltop + 3; }
        return 1;
    }
    /* 싸움터: 적이나 아군 몸을 누름 */
    if (phase == P_CMD || phase == P_TE) {
        int best = -1, bd = 60 * 60;
        for (i = 0; i < nen; i++) {
            Actor *a = &ea[i]; int cx2, cy2, d;
            if (!en[i].alive) continue;
            cx2 = a->fx + a->dx; cy2 = a->fy - en[i].h / 2;
            d = (x - cx2) * (x - cx2) + (y - cy2) * (y - cy2);
            if (d < bd) { bd = d; best = i; }
        }
        if (best >= 0) {
            if (phase == P_CMD) { plan[actor].kind = A_ATK; }
            if (phase == P_TE && tsel != best) { tsel = best; se_cur(); return 1; }
            tsel = best; plan[actor].tgt = best; se_ok(); next_actor();
            return 1;
        }
    }
    if (phase == P_TA) {
        for (i = 0; i < n; i++) {
            int h = pa[i].has && pa[i].ss.height ? pa[i].ss.height : 44;
            if (x >= pa[i].fx - 30 && x < pa[i].fx + 30 && y >= pa[i].fy - h && y < pa[i].fy + 6) { tsel = i; battle_key(K_OK); return 1; }
        }
    }
    return 0;
}
void battle_tap(int x, int y)
{
    if (bload) return;
    int i;
    if (grid) { g_tap(x, y); return; }
    if (phase == P_MSG) { mtimer = 0; return; }
    if (side && ui_skin() && sk_tap(x, y)) return;
    if (side && ui_skin()) return;
    if (side && phase == P_TA) {
        if (y >= bot_y() && x >= CMDX + CMDW) {
            i = (y - bot_y() - 3) / 22;
            if (i >= 0 && i < S.nparty) { tsel = i; battle_key(K_OK); }
            return;
        }
        for (i = 0; i < S.nparty && i < 4; i++) {
            int h = pa[i].has && pa[i].ss.height ? pa[i].ss.height : 44;
            if (x >= pa[i].fx - 26 && x < pa[i].fx + 26 && y >= pa[i].fy - h && y < pa[i].fy + 4) { tsel = i; battle_key(K_OK); return; }
        }
    }
    if (y < 56 && (phase == P_TA)) {
        i = (x - 4) / stat_w();
        if (i >= 0 && i < S.nparty) { tsel = i; battle_key(K_OK); }
        return;
    }
    if (y >= enemy_area_top() && y < bot_y() && (phase == P_TE || phase == P_CMD)) {
        for (i = 0; i < nen; i++) if (en[i].alive && x >= en[i].x && x < en[i].x + en[i].w && y >= en[i].y - 10) {
            if (phase == P_CMD) { plan[actor].kind = A_ATK; se_ok(); }
            tsel = i; plan[actor].tgt = i; se_ok(); next_actor();
            return;
        }
        if (phase == P_TE) battle_key(K_BACK);
        return;
    }
    if (phase == P_CMD) {
        int ry = bot_y() + 20;
        if (x < CMDX + CMDW && y >= ry && y < ry + 5 * 15) { csel = (y - ry) / 15; cmd_ok(); }
        else if (x >= CMDX + CMDW && y >= bot_y()) prev_actor();
        return;
    }
    if (phase == P_SKILL || phase == P_ITEM) {
        int ry = bot_y() + 22;
        if (y >= ry && y < ry + 4 * 18) {
            int r = ltop + (y - ry) / 18;
            if (r < nlst) { if (r == lsel) list_ok(); else { lsel = r; se_cur(); } }
        } else if (y < bot_y() + 20 && y >= bot_y()) battle_key(K_BACK);
        else if (y >= ry + 4 * 18) { if (ltop + 4 < nlst) { ltop++; if (lsel < ltop) lsel = ltop; } }
        return;
    }
    if (phase == P_TA && y >= bot_y()) battle_key(K_BACK);
    if (phase == P_TE && y >= bot_y()) battle_key(K_BACK);
}

static void move_actor(Actor *a, int dir)
{
    /* dir: -1 아군(왼쪽으로 달림), +1 적 */
    int done;
    a->t++;
    switch (a->st) {
    case ST_GO:
        if (a->dx != a->mx) {
            int d = a->mx - a->dx;
            a->dx += d > RUNSPD ? RUNSPD : d < -RUNSPD ? -RUNSPD : d;
        }
        if (a->dx == a->mx) { a->st = ST_ACT; if (a->has) a_play(a, a->mv); a->t = 0; }
        break;
    case ST_ACT:
        if (a->has) spr_frame_at(&a->ss, a->ai, a->t, &done);
        else done = a->t > 8;
        if (done) {
            if (a->dx) { a->st = ST_BACK; if (a->has && dir < 0) a_play(a, L"달리기"); else if (a->has) a_play(a, L"대기"); a->flip = 1; }
            else { a->st = ST_IDLE; a->busy = 0; if (a->has) a_play(a, L"대기"); }
        }
        break;
    case ST_BACK:
        if (a->dx) {
            int d = -a->dx;
            a->dx += d > RUNSPD ? RUNSPD : d < -RUNSPD ? -RUNSPD : d;
        }
        if (!a->dx) { a->st = ST_IDLE; a->busy = 0; a->flip = 0; if (a->has) a_play(a, L"대기"); }
        break;
    default:
        if (a->has) {
            spr_frame_at(&a->ss, a->ai, a->t, &done);
            if (done && !a_is(a, L"승리") && !a_is(a, L"쓰러짐")) a_play(a, L"대기");
        }
    }
}
static void side_tick(void)
{
    int i;
    for (i = 0; i < S.nparty && i < 4; i++) {
        Actor *a = &pa[i];
        if (pm(i)->hp <= 0 && a->ko) {
            a->t++; a->st = ST_IDLE; a->dx = 0; a->flip = 0; a->busy = 0;
            if (a->has && !a_is(a, L"쓰러짐")) a_play(a, L"쓰러짐");
            continue;
        }
        if (pm(i)->hp > 0) a->ko = 0;
        if (!a->ko && a_is(a, L"쓰러짐")) a_play(a, L"대기");
        if (endstate == 1 && a->st == ST_IDLE && a->has && !a_is(a, L"승리")) a_play(a, L"승리");
        move_actor(a, -1);
    }
    for (i = 0; i < nen; i++) {
        Actor *a = &ea[i];
        if (en[i].gone) { a->t++; continue; }
        move_actor(a, 1);
    }
    for (i = 0; i < 8; i++) if (pops[i].t && ++pops[i].t > 22) pops[i].t = 0;
}

int battle_tick(void)
{
    if (bload) {
        if (--bload == 0) battle_start_real(bl_list, bl_boss, bl_bg[0] ? bl_bg : NULL, bl_noesc, bl_bgm[0] ? bl_bgm : NULL);
        return 1;
    }
    int i, r = 0;
    if (side) { side_tick(); r = 1; }
    if (grid) { g_tick(); r = 1; }
    for (i = 0; i < nen; i++) {
        if (en[i].blink) { en[i].blink--; r = 1; }
        if (en[i].fade) { en[i].fade--; r = 1; }
    }
    for (i = 0; i < 4; i++) if (bp[i].flash) { bp[i].flash--; r = 1; }
    if (shake) { shake--; r = 1; }
    if (flashall) { flashall--; r = 1; }
    if (phase == P_MSG) {
        if (mshow == 0 && nmq) { show_next_msg(); return 1; }
        if (side && mtimer <= 1 && mshow < nmq && (mq[mshow].ev == EV_PACT || mq[mshow].ev == EV_EACT)) {
            int q, mv = 0;
            for (q = 0; q < 4; q++) if (pa[q].st != ST_IDLE) mv = 1;
            for (q = 0; q < nen; q++) if (!en[q].gone && ea[q].st != ST_IDLE) mv = 1;
            if (mv) { mtimer = 1; return 1; }
        }
        if (--mtimer <= 0) show_next_msg();
        r = 1;
    }
    if ((phase == P_TE || phase == P_TA || phase == P_CMD) && (tickn & 3) == 0) r = 1;
    return r;
}

/* ---------- 그리기 ---------- */
static void draw_status(void)
{
    int i, w = stat_w();
    for (i = 0; i < S.nparty; i++) {
        Member *m = pm(i);
        int x = 4 + i * w, y = 3 + (shake && bp[i].flash ? ((shake & 1) ? 2 : -1) : 0);
        u16 nc = m->hp <= 0 ? C_RED : m->hp * 4 < m->mhp ? C_ORANGE : C_WHITE;
        Img *face;
        wchar_t t[32], sub[NAMEMAX + 8];
        int tx = x + 6;
        win(x, y, w - 2, 52);
        if (bp[i].flash & 1) blend(x + 2, y + 2, w - 6, 48, bp[i].tf ? C_YEL : C_WHITE, 90);
        if ((phase == P_TA && tsel == i && ((tickn >> 2) & 1)) || ((phase == P_CMD || phase == P_SKILL || phase == P_ITEM) && actor == i))
            box(x + 2, y + 2, w - 6, 48, phase == P_TA ? C_YEL : ui_hi);
        w_cpy(sub, L"chara\\", NAMEMAX + 8);
        w_cat(sub, member_img(m, bp[i].tf), NAMEMAX + 8);
        face = w >= 70 ? img_get(sub, L"얼굴", FIT_FACE, 22, 22) : NULL;
        if (face) { img_draw(face, x + 5, y + 5, m->hp <= 0 ? 2 : 0, 256); tx = x + 30; }
        textn(tx, y + 6, p_name(i), 8, nc, T_SHADOW);
        w_fmt(t, 32, L"HP %d", m->hp);
        text(x + 6, y + 21, t, nc, T_SHADOW);
        bar(x + 6, y + 34, w - 14, 3, m->hp, m->mhp, m->hp * 4 < m->mhp ? C_ORANGE : C_GREEN);
        w_fmt(t, 32, L"SP %d", m->sp);
        text(x + 6, y + 37, t, C_WHITE, T_SHADOW);
        if (w >= 100) { w_fmt(t, 32, L"Lv%d", m->lv); text(x + w - 8, y + 21, t, C_GRAY, T_RIGHT | T_SHADOW); }
        if (bp[i].tf && w >= 70) text(x + w - 8, y + 37, L"★", C_YEL, T_RIGHT | T_SHADOW);
    }
}
static void draw_list(void)
{
    int i, y = ui_skin() ? GH - 50 - 106 : bot_y();
    win(4, y, GW - 8, ui_skin() ? 102 : GH - y - 4);
    text(12, y + 4, phase == P_SKILL ? L"기술" : L"도구", C_YEL, T_SHADOW);
    {
        wchar_t t[48];
        Member *m = pm(actor);
        w_fmt(t, 48, L"%s  SP %d/%d", p_name(actor), m->sp, m->msp);
        text(GW - 12, y + 4, t, C_GRAY, T_RIGHT | T_SHADOW);
    }
    for (i = ltop; i < nlst && i < ltop + 4; i++) {
        int ry = y + 22 + (i - ltop) * 18;
        Skill *s = phase == P_SKILL ? &skills[lst[i]] : &items[lst[i]];
        wchar_t t[24];
        int ok = phase == P_ITEM || pm(actor)->sp >= s->sp;
        if (i == lsel) { win_sel(10, ry - 1, GW - 20, 17); cursor(12, ry + 2, C_WHITE); }
        text(24, ry, s->name, ok ? C_WHITE : C_GRAY, T_MID | T_SHADOW);
        if (phase == P_SKILL) w_fmt(t, 24, L"SP %d", s->sp); else w_fmt(t, 24, L"x%d", inv_count(lst[i]));
        text(GW - 14, ry + 2, t, ok ? C_WHITE : C_GRAY, T_RIGHT | T_SHADOW);
    }
    if (nlst > 4) text(GW - 14, y + GH - y - 20, ltop + 4 < nlst ? L"▼" : L" ", C_GRAY, T_RIGHT);
    if (lsel < nlst) {
        Skill *s = phase == P_SKILL ? &skills[lst[lsel]] : &items[lst[lsel]];
        if (s->desc[0]) text(GW / 2, y - 16, s->desc, C_WHITE, T_CENTER | T_SHADOW);
    }
}
static void draw_num(int x, int y, const wchar_t *t, u16 c)
{
    int k;
    static const signed char o[8][2] = { {-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,1},{-1,1},{1,-1} };
    for (k = 0; k < 8; k++) text(x + o[k][0], y + o[k][1], t, C_BLACK, T_BIG | T_CENTER);
    text(x, y, t, c, T_BIG | T_CENTER);
}
static void side_status(int x, int y, int w, int h)
{
    int i;
    win(x, y, w, h);
    for (i = 0; i < S.nparty && i < 4; i++) {
        Member *m = pm(i);
        int ry = y + 5 + i * 22;
        u16 nc = m->hp <= 0 ? C_RED : m->hp * 4 < m->mhp ? C_ORANGE : C_WHITE;
        wchar_t t[32];
        int sel = ((phase == P_CMD || phase == P_SKILL || phase == P_ITEM || phase == P_TE) && actor == i) || (phase == P_TA && tsel == i);
        if (sel) win_sel(x + 3, ry - 2, w - 6, 21);
        if (bp[i].flash & 1) blend(x + 3, ry - 2, w - 6, 21, C_WHITE, 90);
        {
            const wchar_t *nm = member_name(m, pa[i].tf);
            textn(x + 8, ry, nm, 6, nc, T_SHADOW);
            if (pa[i].tf) text(x + 8 + textw(nm, 0) + 2, ry, L"★", C_YEL, T_SHADOW);
        }
        w_fmt(t, 32, L"%d/%d", m->hp, m->mhp);
        text(x + w - 8, ry, t, nc, T_RIGHT | T_SHADOW);
        bar(x + 8, ry + 14, (w - 16) * 2 / 3, 3, m->hp, m->mhp, m->hp * 4 < m->mhp ? C_ORANGE : C_GREEN);
        bar(x + 10 + (w - 16) * 2 / 3, ry + 14, (w - 16) / 3 - 2, 3, m->sp, m->msp ? m->msp : 1, C_BLUE);
    }
}

/* ---------- 원작풍 전투 UI (games\_공통\ui 그림이 있을 때) ---------- */
#ifndef PLATE_W
#define PLATE_W 99
#define PLATE_H 48
#endif
static int sk_plate_y(void) { return GH - PLATE_H - 1; }
/* 원작 숫자 글꼴 (num0 흰색, num1 분홍) */
static void sk_num(int x, int y, int v, int sheet, int center, int alpha)
{
    Img *n = ui_img(sheet ? L"num1" : L"num0");
    wchar_t t[12];
    int i, len, cw = 13, w;
    if (!n) return;
    w_fmt(t, 12, L"%d", v);
    len = (int)wcslen(t); w = len * cw + 4;
    if (center) x -= w / 2;
    for (i = 0; i < len; i++) {
        int d = t[i] - '0';
        if (d < 0 || d > 9) continue;
        img_draw_sub(n, d * 18, 0, 18, 19, x + i * cw - 2, y, alpha, 0, 0, 0);
    }
}
static void sk_party(void)
{
    int i, n = S.nparty < 4 ? S.nparty : 4, y0 = sk_plate_y();
    int step = n <= 3 ? 106 : (GW - 4 - PLATE_W) / 3, act = -1;
    if (phase == P_CMD || phase == P_SKILL || phase == P_ITEM || phase == P_TE) act = actor;
    if (phase == P_TA) act = tsel;
    for (i = 0; i <= n; i++) {
        int p = i < n ? i : act, x, y;
        Member *m;
        wchar_t nm[32], t[24];
        Img *pl;
        if (p < 0 || p >= n || (i < n && p == act)) continue;    /* 고른 사람은 맨 위에 */
        m = pm(p);
        x = 2 + p * step; y = y0 - (p == act ? 4 : 0);
        w_cpy(nm, L"plate_", 32); w_cat(nm, member_name(m, pa[p].tf), 32);
        pl = ui_img(nm);
        if (!pl) pl = ui_img(L"plate_빈칸");
        if (pl) img_draw(pl, x, y, m->hp <= 0 ? 2 : 0, 256); else win(x, y, PLATE_W, PLATE_H);
        if (!ui_img(nm)) text(x + 6, y + 4, member_name(m, pa[p].tf), C_WHITE, T_SHADOW);
        /* HP 막대 (판의 빈 홈) */
        {
            int bw = 45, f = m->mhp > 0 ? m->hp * bw / m->mhp : 0;
            u16 c = m->hp * 4 < m->mhp ? RGB565(255, 90, 60) : m->hp * 2 < m->mhp ? RGB565(255, 200, 60) : RGB565(80, 230, 140);
            if (f < 0) f = 0;
            fill(x + 51, y + 25, f, 4, c);
            fill(x + 51, y + 25, f, 1, C_WHITE);
            /* SP */
            f = m->msp > 0 ? m->sp * bw / m->msp : 0;
            fill(x + 51, y + 41, bw, 2, RGB565(20, 20, 40));
            fill(x + 51, y + 41, f, 2, RGB565(90, 160, 255));
        }
        sk_num(x + 96 - 13 * (m->hp >= 1000 ? 4 : m->hp >= 100 ? 3 : m->hp >= 10 ? 2 : 1), y + 29, m->hp, m->hp * 4 < m->mhp, 0, 256);
        if (pa[p].tf) text(x + 4, y + 2, L"★", C_YEL, T_SHADOW);
        if (bp[p].flash & 1) blend(x, y, PLATE_W, PLATE_H, C_WHITE, 90);
        if (p == act) { box(x, y, PLATE_W, PLATE_H, ((tickn >> 2) & 1) ? RGB565(120, 230, 255) : RGB565(60, 130, 220)); }
        (void)t;
    }
}
/* 명령: 원작 버튼(○△□×) 알약 + 글자, 한 줄 */
static void sk_cmd(void)
{
    static const int btn[5] = { 0, 1, 3, 2, -1 };       /* 공격○ 기술△ 도구□ 방어× 도망 */
    int i, y = sk_plate_y() - 26, cw = 63;
    win(1, y - 3, GW - 2, 25);
    for (i = 0; i < 5; i++) {
        int x = 3 + i * cw, dis = (i == 4 && noesc);
        Img *b = btn[i] >= 0 ? ui_img(btn[i] == 0 ? L"btn0" : btn[i] == 1 ? L"btn1" : btn[i] == 2 ? L"btn2" : L"btn3") : NULL;
        if (i == csel && phase == P_CMD) win_sel(x, y, cw - 2, 19);
        if (b) img_draw_sub(b, btn[i] == 3 ? b->w - 19 : 0, 0, 19, b->h, x + 1, y + (19 - b->h) / 2, dis ? 120 : 256, 0, 0, 0);
        text(x + 22, y + 2, cmds[i], dis ? C_GRAY : (i == csel && phase == P_CMD) ? C_WHITE : RGB565(190, 205, 235), T_SHADOW);
    }
}
/* 적 HP 막대 (고르는 중인 적) */
static void sk_ehp(int j)
{
    Img *e = ui_img(L"ehp");
    int x = 4, y = 26, f;
    if (j < 0 || j >= nen || !en[j].alive) return;
    if (e) img_draw(e, x, y, 0, 256); else win(x, y, 244, 26);
    textn(x + 36, y - 1, en[j].name, 12, C_WHITE, T_SHADOW);
    f = en[j].mhp > 0 ? en[j].hp * 185 / en[j].mhp : 0;
    if (f < 0) f = 0;
    fill(x + 43, y + 14, f, 3, RGB565(240, 80, 110));
    fill(x + 43, y + 14, f, 1, RGB565(255, 200, 220));
}
static void sk_ui(void)
{
    int y = sk_plate_y();
    if ((phase == P_MSG || phase == P_EXEC || phase == P_END) && nmwin) {
        int i, nl = endstate ? nmwin : 1, st = nmwin - nl;
        win(4, 3, GW - 8, 8 + nl * 18);
        for (i = 0; i < nl; i++) text(GW / 2, 7 + i * 18, mwin[st + i], C_WHITE, T_MID | T_SHADOW | T_CENTER);
    }
    if (phase == P_TE) sk_ehp(tsel);
    if (phase == P_TA) ui_tab(4, 26, L"누구에게?");
    if (phase == P_CMD) ui_tab(4, y - 46, p_name(actor));
    if (phase == P_CMD || phase == P_TE || phase == P_TA) sk_cmd();
    if (phase == P_SKILL || phase == P_ITEM) draw_list();
    sk_party();
}
static void battle_render_side(void)
{
    int i, k, y = bot_y(), sx = shake ? ((shake & 1) ? 3 : -3) : 0;
    int ord[4 + MAXE], no = 0;
    Img *b = bgname[0] ? img_get(L"bg", bgname, FIT_COVER, GW, GH) : NULL;
    if (b) img_draw(b, sx, 0, 0, 256);
    else for (i = 0; i < GH; i++) fill(0, i, GW, 1, RGB565(10 + i / 8, 30 + i / 10, 20 + i / 12));
    /* 그리는 순서: 발 위치가 위쪽인 것부터 */
    for (i = 0; i < nen; i++) ord[no++] = 10 + i;
    for (i = 0; i < S.nparty && i < 4; i++) ord[no++] = i;
    for (i = 0; i < no; i++) for (k = i + 1; k < no; k++) {
        int yi = ord[i] >= 10 ? ea[ord[i] - 10].fy : pa[ord[i]].fy, yk = ord[k] >= 10 ? ea[ord[k] - 10].fy : pa[ord[k]].fy;
        if (yk < yi) { int t = ord[i]; ord[i] = ord[k]; ord[k] = t; }
    }
    for (k = 0; k < no; k++) {
        if (ord[k] >= 10) {
            int j = ord[k] - 10, al = 256;
            Actor *a = &ea[j];
            BEnemy *e = &en[j];
            u16 fl = (e->blink & 1) ? C_WHITE : 0;
            if (e->gone) { if (!e->fade) continue; if (e->fade < 8) al = e->fade * 32; fl = e->fade < 8 ? C_RED : 0; }
            if (a->has) spr_draw(&a->ss, a->ai, spr_frame_at(&a->ss, a->ai, a->t, NULL), a->fx + a->dx + sx, a->fy, al, a->flip, fl, 0);
            else if (a->im) {
                img_draw_sub(a->im, 0, 0, a->im->w, a->im->h, a->fx + a->dx + sx - a->im->w / 2, a->fy - a->im->h, al, 0, fl, 0);
            } else { fill(a->fx - 20 + a->dx, a->fy - 40, 40, 40, C_DGRAY); }
            if (phase == P_TE && tsel == j && e->alive) {
                int cx = a->fx + a->dx, ty = a->fy - e->h - 12, q;
                Img *tg = ui_skin() ? ui_img(L"target") : NULL;
                if (tg) img_draw(tg, cx - tg->w / 2, a->fy - e->h / 2 - tg->h / 2, 0, ((tickn >> 1) & 3) == 0 ? 160 : 256);
                else if ((tickn >> 2) & 1) for (q = 0; q < 7; q++) fill(cx - 7 + q, ty + q, 15 - q * 2, 1, C_YEL);
            }
        } else {
            int p = ord[k];
            Actor *a = &pa[p];
            u16 fl = (bp[p].flash & 1) ? C_WHITE : 0;
            if (a->has) spr_draw(&a->ss, a->ai, spr_frame_at(&a->ss, a->ai, a->t, NULL), a->fx + a->dx, a->fy, 256, a->flip, fl, 0);
            else if (a->im) img_draw_sub(a->im, 0, 0, a->im->w, a->im->h, a->fx + a->dx - 20, a->fy - 40, 256, 0, fl, pm(p)->hp <= 0 ? 2 : 0);
            if ((phase == P_TA && tsel == p && ((tickn >> 2) & 1)) || ((phase == P_CMD || phase == P_SKILL || phase == P_ITEM || phase == P_TE) && actor == p)) {
                int h = a->has && a->ss.height ? a->ss.height : 44, cx = a->fx + a->dx, ty = a->fy - h - 10, q;
                for (q = 0; q < 6; q++) fill(cx - 6 + q, ty + q, 13 - q * 2, 1, phase == P_TA ? C_YEL : C_WHITE);
            }
        }
    }
    /* 숫자 */
    for (i = 0; i < 8; i++) if (pops[i].t) {
        wchar_t t[16];
        int v = pops[i].val, py = pops[i].y - (pops[i].t < 8 ? pops[i].t * 2 : 16) + (pops[i].t < 4 ? 0 : 0);
        if (v == -1) w_cpy(t, L"MISS", 16);
        else if (v >= 200000) w_fmt(t, 16, L"%d", v - 200000);
        else if (v >= 100000) w_fmt(t, 16, L"%d", v - 100000);
        else w_fmt(t, 16, L"%d", v);
        if (ui_skin() && v != -1 && (pops[i].col == C_WHITE || pops[i].col == C_ORANGE) && v < 100000)
            sk_num(pops[i].x, py - 8, v, pops[i].col == C_ORANGE, 1, 256);
        else if (ui_skin() && v == -1 && ui_img(L"w_miss")) { Img *mi = ui_img(L"w_miss"); img_draw(mi, pops[i].x - mi->w / 2, py - 6, 0, 256); }
        else draw_num(pops[i].x, py, t, pops[i].col);
    }
    if (flashall) blend(0, 0, GW, GH, flash_col ? flash_col : C_WHITE, flashall * 40);
    if (ui_skin()) { sk_ui(); return; }
    /* 위 메시지 */
    if ((phase == P_MSG || phase == P_EXEC || phase == P_END) && nmwin) {
        int nl = endstate ? nmwin : 1, st = nmwin - nl;
        win(4, 3, GW - 8, 8 + nl * 18);
        for (i = 0; i < nl; i++) text(GW / 2, 7 + i * 18, mwin[st + i], C_WHITE, T_MID | T_SHADOW | T_CENTER);
    }
    if (phase == P_SKILL || phase == P_ITEM) { draw_list(); return; }
    /* 아래: 왼쪽 명령/적 이름, 오른쪽 아군 상태 */
    if (phase == P_CMD || phase == P_TE || phase == P_TA) {
        int ry = y + 20;
        win(CMDX, y, CMDW, GH - y - 4);
        text(CMDX + CMDW / 2, y + 4, p_name(actor), ui_name, T_CENTER | T_SHADOW);
        for (i = 0; i < 5; i++) {
            int dis = (i == 4 && noesc);
            if (i == csel && phase == P_CMD) cursor(CMDX + 8, ry + i * 15 + 1, C_WHITE);
            text(CMDX + 22, ry + i * 15, cmds[i], dis ? C_GRAY : (phase == P_CMD ? C_WHITE : C_GRAY), T_SHADOW);
        }
        if (phase == P_TE) text(CMDX + CMDW + 6, y - 18, en[tsel].name, C_YEL, T_SHADOW | T_MID);
        if (phase == P_TA) text(GW - 8, y - 18, L"누구에게?", C_YEL, T_SHADOW | T_RIGHT | T_MID);
    } else {
        int row = 0, j, q, seen[MAXE] = { 0 };
        win(CMDX, y, CMDW, GH - y - 4);
        for (j = 0; j < nen && row < 5; j++) {
            int cnt = 0;
            wchar_t t[48];
            if (seen[j] || !en[j].alive) continue;
            for (q = j; q < nen; q++) if (en[q].def == en[j].def && en[q].alive) { cnt++; seen[q] = 1; }
            textn(CMDX + 8, y + 7 + row * 17, ed(j)->name, 6, C_WHITE, T_SHADOW);
            w_fmt(t, 48, L"%d", cnt);
            text(CMDX + CMDW - 8, y + 7 + row * 17, t, C_GRAY, T_RIGHT | T_SHADOW);
            row++;
        }
    }
    side_status(CMDX + CMDW + 2, y, GW - CMDW - 10, GH - y - 4);
}
static void bload_render(void)
{
    Img *nl = ui_img(L"nowloading");
    int k = 3 - bload, y, i;
    if (k == 1) blend(0, 0, GW, GH, C_WHITE, 200);                   /* 번쩍 */
    else blend(0, 0, GW, GH, RGB565(20, 6, 40), 170);
    for (y = 0; y < 6; y++) blend(0, GH / 2 - 30 + y * 10 - k * 6, GW, 4, RGB565(200, 120, 255), 90);   /* 가로 줄무늬 */
    text(GW / 2, GH / 2 - 14, L"ENCOUNT!", C_WHITE, T_CENTER | T_BIG | T_SHADOW);
    if (nl) img_draw(nl, GW - nl->w - 6, GH - nl->h - 6, 0, 256);
    for (i = 0; i < 3; i++) fill(GW / 2 - 14 + i * 12, GH / 2 + 20, 6, 6, i <= k ? C_WHITE : RGB565(120, 90, 160));
}
void battle_render(void)
{
    if (bload) { bload_render(); return; }
    if (grid) { g_render(); return; }
    if (side) { battle_render_side(); return; }
    battle_render_fp();
}
static void battle_render_fp(void)
{
    int i, y = bot_y();
    Img *b = bgname[0] ? img_get(L"bg", bgname, FIT_COVER, GW, GH) : NULL;
    if (b) img_draw(b, shake ? ((shake & 1) ? 3 : -3) : 0, 0, 1, 256);
    else {
        int j;
        for (j = 0; j < GH; j++) fill(0, j, GW, 1, RGB565(10 + j / 8, 10 + j / 10, 30 + j / 6));
    }
    /* 적 */
    for (i = 0; i < nen; i++) {
        BEnemy *e = &en[i];
        int ex = e->x + (shake ? ((shake & 1) ? 3 : -3) : 0);
        if (!e->alive && !e->fade) continue;
        if (e->im) {
            if (e->blink && (e->blink & 1)) {}
            else if (!e->alive) img_draw(e->im, ex, e->y, 0, e->fade * 32);
            else img_draw(e->im, ex, e->y, 0, 256);
            if (!e->alive && e->fade) img_draw_flash(e->im, ex, e->y, C_RED);
        } else if (!(e->blink & 1)) {
            fill(ex, e->y, e->w, e->h, C_DGRAY); box(ex, e->y, e->w, e->h, C_WHITE);
            text(ex + e->w / 2, e->y + e->h / 2 - 6, ed(i)->img, C_WHITE, T_CENTER);
        }
        if (phase == P_TE && tsel == i && ((tickn >> 2) & 1)) {
            int cx = ex + e->w / 2, j;
            for (j = 0; j < 7; j++) fill(cx - 7 + j, e->y - 12 + j, 15 - j * 2, 1, C_YEL);
        }
    }
    if (flashall) blend(0, 0, GW, GH, flash_col ? flash_col : C_WHITE, flashall * 40);
    draw_status();
    /* 아래 창 */
    if (phase == P_MSG || phase == P_EXEC || phase == P_END) {
        win(4, y, GW - 8, GH - y - 4);
        for (i = 0; i < nmwin; i++) text(14, y + 8 + i * 22, mwin[i], C_WHITE, T_MID | T_SHADOW);
    } else if (phase == P_CMD || phase == P_TE || phase == P_TA) {
        int ry = y + 20;
        win(CMDX, y, CMDW, GH - y - 4);
        text(CMDX + CMDW / 2, y + 4, p_name(actor), ui_name, T_CENTER | T_SHADOW);
        for (i = 0; i < 5; i++) {
            int dis = (i == 4 && noesc);
            if (i == csel && phase == P_CMD) cursor(CMDX + 8, ry + i * 15 + 1, C_WHITE);
            text(CMDX + 22, ry + i * 15, cmds[i], dis ? C_GRAY : C_WHITE, T_SHADOW);
        }
        win(CMDX + CMDW + 2, y, GW - CMDW - 10, GH - y - 4);
        if (phase == P_TA) {
            text(CMDX + CMDW + 12, y + 8, L"누구에게?", C_YEL, T_SHADOW);
            text(CMDX + CMDW + 12, y + 28, p_name(tsel), C_WHITE, T_MID | T_SHADOW);
        } else {
            /* 적 이름과 수 (드래곤퀘스트식) */
            int row = 0, j, k;
            int seen[MAXE] = { 0 };
            if (phase == P_TE) text(CMDX + CMDW + 12, y + 6, L"어느 적을?", C_YEL, T_SHADOW), row = 1;
            for (j = 0; j < nen && row < 5; j++) {
                int cnt = 0;
                wchar_t t[48];
                if (seen[j] || !en[j].alive) continue;
                if (phase == P_TE) {
                    w_cpy(t, en[j].name, 48);
                    if (j == tsel) cursor(CMDX + CMDW + 8, y + 8 + row * 16, C_WHITE);
                    text(CMDX + CMDW + 20, y + 6 + row * 16, t, C_WHITE, T_SHADOW);
                    row++;
                    continue;
                }
                for (k = j; k < nen; k++) if (en[k].def == en[j].def && en[k].alive) { cnt++; seen[k] = 1; }
                w_fmt(t, 48, L"%s", ed(j)->name);
                text(CMDX + CMDW + 12, y + 8 + row * 16, t, C_WHITE, T_SHADOW);
                w_fmt(t, 48, L"%d마리", cnt);
                text(GW - 14, y + 8 + row * 16, t, C_WHITE, T_RIGHT | T_SHADOW);
                row++;
            }
        }
        if (phase == P_CMD && actor > 0) text(GW - 14, GH - 20, L"◀ 이전 사람", C_GRAY, T_RIGHT);
    } else if (phase == P_SKILL || phase == P_ITEM) draw_list();
    (void)knows;
}

#include "bgrid.inc"
