/* 데이터 파일 읽기 (game.txt, data\*.txt) + 진행 상태 도구 */
#include "nv.h"
#include <stdlib.h>

GameDef G;
Skill skills[MAXSKILL], items[MAXITEM];
int nskills, nitems;
Enemy enemies[MAXENEMY];
int nenemies;
MemberDef mdefs[MAXMEMBER];
int nmdefs;
Node nodes[MAXNODE];
int nnodes;
State S;

typedef void (*IniCb)(const wchar_t *sec, const wchar_t *key, wchar_t *val, int line, const wchar_t *file);

static int ini_load(const wchar_t *sub, const wchar_t *name, IniCb cb)
{
    wchar_t path[260], *txt, *p, sec[NAMEMAX] = L"";
    int line = 0;
    path_of(path, sub, name, NULL);
    txt = load_text(path, NULL);
    if (!txt) return 0;
    p = txt;
    while (*p) {
        wchar_t *e = p, *l, *eq;
        while (*e && *e != '\n') e++;
        if (*e) *e++ = 0;
        line++;
        l = w_trim(p);
        p = e;
        if (!*l || *l == '#' || (l[0] == '/' && l[1] == '/') || *l == ';') continue;
        if (*l == '[') {
            wchar_t *r = wcschr(l, ']');
            if (r) *r = 0;
            w_cpy(sec, w_trim(l + 1), NAMEMAX);
            cb(sec, L"", L"", line, name);
            continue;
        }
        eq = wcschr(l, '=');
        if (!eq) eq = wcschr(l, ':');
        if (!eq) { err_add(L"%s %d번째 줄: '키 = 값' 형식이 아님", name, line); continue; }
        *eq = 0;
        cb(sec, w_trim(l), w_trim(eq + 1), line, name);
    }
    free(txt);
    return 1;
}

static int K(const wchar_t *k, const wchar_t *a, const wchar_t *b) { return w_ieq(k, a) || (b && w_ieq(k, b)); }
static u16 parse_color(wchar_t *v)
{
    wchar_t *p[3];
    if (w_split(v, ',', p, 3) == 3) return RGB565(w_atoi(p[0]) & 255, w_atoi(p[1]) & 255, w_atoi(p[2]) & 255);
    return 0;
}

/* ---------- game.txt ---------- */
static int ui_alpha_pct = 80;
static void cb_game(const wchar_t *sec, const wchar_t *k, wchar_t *v, int line, const wchar_t *f)
{
    (void)sec; (void)line; (void)f;
    if (!*k) return;
    if (K(k, L"제목", L"title")) w_cpy(G.title, v, 64);
    else if (K(k, L"시작", L"start")) w_cpy(G.start, v, NAMEMAX);
    else if (K(k, L"타이틀배경", NULL)) w_cpy(G.title_bg, v, NAMEMAX);
    else if (K(k, L"타이틀음악", NULL)) w_cpy(G.title_bgm, v, NAMEMAX);
    else if (K(k, L"전투음악", NULL)) w_cpy(G.bgm_battle, v, NAMEMAX);
    else if (K(k, L"보스음악", NULL)) w_cpy(G.bgm_boss, v, NAMEMAX);
    else if (K(k, L"승리음악", NULL)) w_cpy(G.bgm_win, v, NAMEMAX);
    else if (K(k, L"패배음악", NULL)) w_cpy(G.bgm_lose, v, NAMEMAX);
    else if (K(k, L"전투배경", NULL)) w_cpy(G.battle_bg, v, NAMEMAX);
    else if (K(k, L"진행방식", NULL)) G.rpg = w_eq(v, L"원작");
    else if (K(k, L"전투계산", NULL)) G.orig = w_eq(v, L"원작");
    else if (K(k, L"입움직임", NULL)) G.mouth = w_eq(v, L"1") || w_eq(v, L"켬") || w_eq(v, L"예");
    else if (K(k, L"살아있는얼굴", L"눈깜빡임")) G.no_live = w_eq(v, L"0") || w_eq(v, L"아니오") || w_eq(v, L"끔");
    else if (K(k, L"말안하는인물어둡게", L"비화자어둡게")) G.no_dim = w_eq(v, L"0") || w_eq(v, L"아니오") || w_eq(v, L"끔");
    else if (K(k, L"전투방식", L"전투화면")) {
        G.battle_grid = w_eq(v, L"쿼터뷰") || w_eq(v, L"격자") || w_ieq(v, L"grid");
        G.battle_side = G.battle_grid || w_eq(v, L"옆") || w_eq(v, L"사이드") || w_ieq(v, L"side");
    }
    else if (K(k, L"지도배경", NULL)) w_cpy(G.map_bg, v, NAMEMAX);
    else if (K(k, L"지도음악", NULL)) w_cpy(G.map_bgm, v, NAMEMAX);
    else if (K(k, L"파티", NULL)) w_cpy(G.party, v, 96);
    else if (K(k, L"골드", L"돈")) G.gold0 = w_atoi(v);
    else if (K(k, L"돈단위", NULL)) w_cpy(G.money, v, 16);
    else if (K(k, L"캐릭터높이", NULL)) G.chara_h = w_atoi(v);
    else if (K(k, L"창색", NULL)) ui_win = parse_color(v);
    else if (K(k, L"창투명도", NULL)) ui_alpha_pct = w_atoi(v);
    else if (K(k, L"테두리색", NULL)) ui_frame = parse_color(v);
    else if (K(k, L"글자색", NULL)) ui_text = parse_color(v);
    else if (K(k, L"이름색", NULL)) ui_name = parse_color(v);
    else if (K(k, L"강조색", NULL)) ui_hi = parse_color(v);
    else if (K(k, L"타이틀글자", NULL)) G.title_text = !w_eq(v, L"끔");
    else if (K(k, L"바로시작", NULL)) { }                  /* main.c 가 읽음 */
    else if (K(k, L"결정음", NULL)) w_cpy(G.se_ok, v, NAMEMAX);
    else if (K(k, L"커서음", NULL)) w_cpy(G.se_cur, v, NAMEMAX);
    else if (K(k, L"취소음", NULL)) w_cpy(G.se_cancel, v, NAMEMAX);
    else if (K(k, L"공격음", NULL)) w_cpy(G.se_hit, v, NAMEMAX);
    else if (K(k, L"피격음", NULL)) w_cpy(G.se_dmg, v, NAMEMAX);
    else if (K(k, L"회복음", NULL)) w_cpy(G.se_heal, v, NAMEMAX);
    else if (K(k, L"마법음", NULL)) w_cpy(G.se_magic, v, NAMEMAX);
    else err_add(L"game.txt: 모르는 항목 '%s'", k);
}

/* ---------- skills / items ---------- */
static Skill *cur_sk;
static void sk_common(Skill *s, const wchar_t *k, wchar_t *v, const wchar_t *f, int line)
{
    if (K(k, L"이름", L"name")) w_cpy(s->name, v, NAMEMAX);
    else if (K(k, L"설명", NULL)) w_cpy(s->desc, v, 64);
    else if (K(k, L"종류", NULL)) {
        s->type = w_eq(v, L"공격") ? SK_ATTACK : w_eq(v, L"회복") ? SK_HEAL : w_eq(v, L"강화") ? SK_BUFF :
                  w_eq(v, L"약화") ? SK_DEBUF : w_eq(v, L"변신") ? SK_TRANSFORM : w_eq(v, L"부활") ? SK_REVIVE :
                  (w_eq(v, L"SP회복") || w_eq(v, L"sp회복")) ? SK_SPHEAL : 0;
        if (!s->type) { err_add(L"%s %d번째 줄: 종류는 공격/회복/강화/약화/변신/부활/SP회복", f, line); s->type = SK_ATTACK; }
        if (s->type == SK_HEAL || s->type == SK_SPHEAL || s->type == SK_BUFF) { if (!s->target) s->target = TG_ALLY; }
        if (s->type == SK_REVIVE) s->target = TG_DEAD;
        if (s->type == SK_TRANSFORM) s->target = TG_SELF;
    }
    else if (K(k, L"속성", NULL)) s->magic = w_eq(v, L"마법");
    else if (K(k, L"대상", NULL)) {
        s->target = w_eq(v, L"적하나") ? TG_ENEMY : w_eq(v, L"적전체") ? TG_ENEMIES : w_eq(v, L"아군하나") ? TG_ALLY :
                    w_eq(v, L"아군전체") ? TG_ALLIES : w_eq(v, L"자신") ? TG_SELF : w_eq(v, L"쓰러진아군") ? TG_DEAD : 0;
        if (!s->target) { err_add(L"%s %d번째 줄: 대상은 적하나/적전체/아군하나/아군전체/자신/쓰러진아군", f, line); s->target = TG_ENEMY; }
    }
    else if (K(k, L"범위", NULL)) s->area = w_eq(v, L"한칸") || w_eq(v, L"한명") ? 0 : w_eq(v, L"십자") ? 1 : w_eq(v, L"원") ? 2 : w_eq(v, L"직선") ? 3 : -1;
    else if (K(k, L"사거리", NULL)) s->range = w_atoi(v);
    else if (K(k, L"위력", NULL)) s->power = w_atoi(v);
    else if (K(k, L"SP", L"소모")) s->sp = w_atoi(v);
    else if (K(k, L"가격", NULL)) s->price = w_atoi(v);
    else if (K(k, L"효과음", NULL)) w_cpy(s->se, v, NAMEMAX);
    else if (K(k, L"색", NULL)) s->color = parse_color(v);
    else err_add(L"%s %d번째 줄: 모르는 항목 '%s'", f, line, k);
}
static void sk_new(Skill *s, const wchar_t *id)
{
    memset(s, 0, sizeof(*s));
    w_cpy(s->id, id, NAMEMAX); w_cpy(s->name, id, NAMEMAX);
    s->type = SK_ATTACK; s->color = RGB565(255, 255, 255); s->area = -1;
}
static void cb_skill(const wchar_t *sec, const wchar_t *k, wchar_t *v, int line, const wchar_t *f)
{
    if (!*k) { cur_sk = nskills < MAXSKILL ? &skills[nskills++] : NULL; if (cur_sk) sk_new(cur_sk, sec); return; }
    if (cur_sk) sk_common(cur_sk, k, v, f, line);
}
static void cb_item(const wchar_t *sec, const wchar_t *k, wchar_t *v, int line, const wchar_t *f)
{
    if (!*k) { cur_sk = nitems < MAXITEM ? &items[nitems++] : NULL; if (cur_sk) { sk_new(cur_sk, sec); cur_sk->type = SK_HEAL; cur_sk->target = TG_ALLY; } return; }
    if (cur_sk) sk_common(cur_sk, k, v, f, line);
}

/* 기술 이름(쉼표 목록)은 모든 파일을 읽은 뒤 연결 */
static wchar_t en_sk[MAXENEMY][96], en_drop[MAXENEMY][NAMEMAX], md_sk[MAXMEMBER][160];

static void cb_enemy(const wchar_t *sec, const wchar_t *k, wchar_t *v, int line, const wchar_t *f)
{
    Enemy *e;
    if (!*k) {
        if (nenemies >= MAXENEMY) return;
        e = &enemies[nenemies++];
        memset(e, 0, sizeof(*e));
        w_cpy(e->id, sec, NAMEMAX); w_cpy(e->name, sec, NAMEMAX); w_cpy(e->img, sec, NAMEMAX);
        e->hp = 10; e->atk = 5; e->def = 2; e->spd = 5; e->ai_rate = 30;
        en_sk[nenemies - 1][0] = 0; en_drop[nenemies - 1][0] = 0;
        return;
    }
    if (!nenemies) return;
    e = &enemies[nenemies - 1];
    if (K(k, L"이름", NULL)) w_cpy(e->name, v, NAMEMAX);
    else if (K(k, L"그림", L"이미지")) w_cpy(e->img, v, NAMEMAX);
    else if (K(k, L"HP", L"체력")) e->hp = w_atoi(v);
    else if (K(k, L"SP", NULL)) e->sp = w_atoi(v);
    else if (K(k, L"공격", NULL)) e->atk = w_atoi(v);
    else if (K(k, L"방어", NULL)) e->def = w_atoi(v);
    else if (K(k, L"마력", NULL)) e->mag = w_atoi(v);
    else if (K(k, L"속도", NULL)) e->spd = w_atoi(v);
    else if (K(k, L"경험치", NULL)) e->exp = w_atoi(v);
    else if (K(k, L"골드", L"돈")) e->gold = w_atoi(v);
    else if (K(k, L"기술", NULL)) w_cpy(en_sk[nenemies - 1], v, 96);
    else if (K(k, L"기술확률", NULL)) e->ai_rate = w_atoi(v);
    else if (K(k, L"드롭", L"떨어뜨림")) w_cpy(en_drop[nenemies - 1], v, NAMEMAX);
    else if (K(k, L"드롭확률", NULL)) e->droprate = w_atoi(v);
    else err_add(L"%s %d번째 줄: 모르는 항목 '%s'", f, line, k);
}

static void parse_growth(MemberDef *m, wchar_t *v)
{
    wchar_t *p[8];
    int n = w_split(v, ',', p, 8), i;
    for (i = 0; i < n; i++) {
        wchar_t *sp = wcschr(p[i], ' ');
        int val;
        if (!sp) continue;
        *sp = 0;
        val = w_atoi(sp + 1);
        if (K(p[i], L"HP", L"체력")) m->ghp = val;
        else if (K(p[i], L"SP", NULL)) m->gsp = val;
        else if (K(p[i], L"공격", NULL)) m->gatk = val;
        else if (K(p[i], L"방어", NULL)) m->gdef = val;
        else if (K(p[i], L"마력", NULL)) m->gmag = val;
        else if (K(p[i], L"속도", NULL)) m->gspd = val;
    }
}
static void cb_party(const wchar_t *sec, const wchar_t *k, wchar_t *v, int line, const wchar_t *f)
{
    MemberDef *m;
    if (!*k) {
        if (nmdefs >= MAXMEMBER) return;
        m = &mdefs[nmdefs++];
        memset(m, 0, sizeof(*m));
        w_cpy(m->id, sec, NAMEMAX); w_cpy(m->name, sec, NAMEMAX); w_cpy(m->img, sec, NAMEMAX);
        m->lv0 = 1; m->hp0 = 30; m->sp0 = 10; m->atk0 = 10; m->def0 = 6; m->mag0 = 8; m->spd0 = 8;
        m->ghp = 5; m->gsp = 2; m->gatk = 2; m->gdef = 2; m->gmag = 2; m->gspd = 1; m->tf_rate = 150;
        md_sk[nmdefs - 1][0] = 0;
        return;
    }
    if (!nmdefs) return;
    m = &mdefs[nmdefs - 1];
    if (K(k, L"이름", NULL)) w_cpy(m->name, v, NAMEMAX);
    else if (K(k, L"그림", L"이미지")) w_cpy(m->img, v, NAMEMAX);
    else if (K(k, L"레벨", NULL)) m->lv0 = w_atoi(v);
    else if (K(k, L"HP", L"체력")) m->hp0 = w_atoi(v);
    else if (K(k, L"SP", NULL)) m->sp0 = w_atoi(v);
    else if (K(k, L"공격", NULL)) m->atk0 = w_atoi(v);
    else if (K(k, L"방어", NULL)) m->def0 = w_atoi(v);
    else if (K(k, L"마력", NULL)) m->mag0 = w_atoi(v);
    else if (K(k, L"속도", NULL)) m->spd0 = w_atoi(v);
    else if (K(k, L"성장", NULL)) parse_growth(m, v);
    else if (K(k, L"기술", NULL)) w_cpy(md_sk[nmdefs - 1], v, 160);
    else if (K(k, L"변신이름", NULL)) w_cpy(m->tf_name, v, NAMEMAX);
    else if (K(k, L"변신그림", NULL)) w_cpy(m->tf_img, v, NAMEMAX);
    else if (K(k, L"합류이벤트", NULL)) m->join_ev = w_atoi(v);
    else if (K(k, L"변신배율", NULL)) m->tf_rate = w_atoi(v);
    else if (K(k, L"전투음성", NULL)) m->bvo = w_atoi(v);
    else if (K(k, L"변신음성", NULL)) m->bvo_tf = w_atoi(v);
    else err_add(L"%s %d번째 줄: 모르는 항목 '%s'", f, line, k);
}

static void cb_map(const wchar_t *sec, const wchar_t *k, wchar_t *v, int line, const wchar_t *f)
{
    Node *n;
    if (!*k) {
        if (nnodes >= MAXNODE) return;
        n = &nodes[nnodes++];
        memset(n, 0, sizeof(*n));
        w_cpy(n->id, sec, NAMEMAX); w_cpy(n->name, sec, NAMEMAX);
        n->type = ND_EVENT; n->x = 160; n->y = 160; n->steps = 10; n->rate = 30;
        return;
    }
    if (!nnodes) return;
    n = &nodes[nnodes - 1];
    if (K(k, L"이름", NULL)) w_cpy(n->name, v, NAMEMAX);
    else if (K(k, L"위치", NULL)) { wchar_t *p[2]; if (w_split(v, ',', p, 2) == 2) { n->x = w_atoi(p[0]); n->y = w_atoi(p[1]); } }
    else if (K(k, L"종류", NULL)) n->type = w_eq(v, L"마을") ? ND_TOWN : w_eq(v, L"던전") ? ND_DUNGEON : ND_EVENT;
    else if (K(k, L"스크립트", L"이야기")) w_cpy(n->script, v, NAMEMAX);
    else if (K(k, L"배경", NULL)) w_cpy(n->bg, v, NAMEMAX);
    else if (K(k, L"음악", NULL)) w_cpy(n->bgm, v, NAMEMAX);
    else if (K(k, L"조건", NULL)) w_cpy(n->cond, v, NAMEMAX);
    else if (K(k, L"클리어", L"완료")) w_cpy(n->clear, v, NAMEMAX);
    else if (K(k, L"적", NULL)) w_cpy(n->groups, v, 160);
    else if (K(k, L"걸음", NULL)) n->steps = w_atoi(v);
    else if (K(k, L"조우율", NULL)) n->rate = w_atoi(v);
    else err_add(L"%s %d번째 줄: 모르는 항목 '%s'", f, line, k);
}

int find_skill(const wchar_t *id) { int i; for (i = 0; i < nskills; i++) if (w_eq(skills[i].id, id) || w_eq(skills[i].name, id)) return i; return -1; }
int find_item(const wchar_t *id) { int i; for (i = 0; i < nitems; i++) if (w_eq(items[i].id, id) || w_eq(items[i].name, id)) return i; return -1; }
int find_enemy(const wchar_t *id) { int i; for (i = 0; i < nenemies; i++) if (w_eq(enemies[i].id, id) || w_eq(enemies[i].name, id)) return i; return -1; }
int find_mdef(const wchar_t *id) { int i; for (i = 0; i < nmdefs; i++) if (w_eq(mdefs[i].id, id) || w_eq(mdefs[i].name, id)) return i; return -1; }

int data_load(void)
{
    int i;
    memset(&G, 0, sizeof(G));
    nskills = nitems = nenemies = nmdefs = nnodes = 0;
    G.chara_h = 92; G.gold0 = 0; G.title_text = 1;
    w_cpy(G.title, L"이름 없는 게임", 64);
    w_cpy(G.start, L"start", NAMEMAX);
    w_cpy(G.money, L"G", 16);
    ui_win = RGB565(16, 20, 48); ui_frame = 0xFFFF; ui_text = 0xFFFF; ui_name = RGB565(255, 220, 120); ui_hi = RGB565(90, 120, 255);
    ui_alpha_pct = 80;
    if (!ini_load(NULL, L"game.txt", cb_game)) { err_add(L"game.txt 를 찾을 수 없음"); return 0; }
    ui_win_alpha = ui_alpha_pct * 256 / 100;
    ini_load(L"data", L"skills.txt", cb_skill);
    ini_load(L"data", L"items.txt", cb_item);
    ini_load(L"data", L"enemies.txt", cb_enemy);
    ini_load(L"data", L"party.txt", cb_party);
    ini_load(L"data", L"map.txt", cb_map);
    for (i = 0; i < nenemies; i++) {
        wchar_t *p[6];
        int n = w_split(en_sk[i], ',', p, 6), j;
        enemies[i].nskill = 0;
        for (j = 0; j < n; j++) {
            int s = find_skill(p[j]);
            if (s < 0) err_add(L"enemies.txt [%s]: 기술 '%s' 없음 (skills.txt)", enemies[i].id, p[j]);
            else enemies[i].skills[enemies[i].nskill++] = s;
        }
        enemies[i].drop = en_drop[i][0] ? find_item(en_drop[i]) : -1;
        if (en_drop[i][0] && enemies[i].drop < 0) err_add(L"enemies.txt [%s]: 드롭 아이템 '%s' 없음", enemies[i].id, en_drop[i]);
    }
    for (i = 0; i < nmdefs; i++) {
        wchar_t *p[12];
        int n = w_split(md_sk[i], ',', p, 12), j;
        mdefs[i].nlearn = 0;
        for (j = 0; j < n; j++) {
            wchar_t *sp = wcschr(p[j], ' ');
            int lv = 1, s;
            if (sp) { *sp = 0; lv = w_atoi(sp + 1); }
            s = find_skill(w_trim(p[j]));
            if (s < 0) { err_add(L"party.txt [%s]: 기술 '%s' 없음 (skills.txt)", mdefs[i].id, p[j]); continue; }
            mdefs[i].learn_sk[mdefs[i].nlearn] = s;
            mdefs[i].learn_lv[mdefs[i].nlearn++] = lv;
        }
    }
    return 1;
}

/* ---------- 진행 상태 ---------- */
int flag_get(const wchar_t *n)
{
    int i;
    if (w_eq(n, L"골드") || w_eq(n, L"돈")) return S.gold;
    if (w_eq(n, L"파티수")) return S.nparty;
    for (i = 0; i < S.nflags; i++) if (w_eq(S.flags[i].name, n)) return S.flags[i].val;
    i = find_item(n);
    if (i >= 0) return inv_count(i);
    return 0;
}
void flag_set(const wchar_t *n, int v)
{
    int i;
    if (w_eq(n, L"골드") || w_eq(n, L"돈")) { S.gold = v < 0 ? 0 : v; return; }
    for (i = 0; i < S.nflags; i++) if (w_eq(S.flags[i].name, n)) { S.flags[i].val = v; return; }
    if (S.nflags < MAXFLAG) { w_cpy(S.flags[S.nflags].name, n, NAMEMAX); S.flags[S.nflags++].val = v; }
}
int inv_count(int it) { int i; for (i = 0; i < S.ninv; i++) if (S.inv[i].item == it) return S.inv[i].n; return 0; }
void inv_add(int it, int n)
{
    int i;
    if (it < 0) return;
    for (i = 0; i < S.ninv; i++) if (S.inv[i].item == it) {
        S.inv[i].n += n;
        if (S.inv[i].n > 99) S.inv[i].n = 99;
        if (S.inv[i].n <= 0) { memmove(&S.inv[i], &S.inv[i + 1], (S.ninv - i - 1) * sizeof(Inv)); S.ninv--; }
        return;
    }
    if (n > 0 && S.ninv < MAXINV) { S.inv[S.ninv].item = it; S.inv[S.ninv++].n = n > 99 ? 99 : n; }
}
int exp_need(int lv) { return lv * lv * 8 + lv * 12; }
static void stats_for(Member *m)
{
    MemberDef *d = &mdefs[m->def];
    int l = m->lv - d->lv0;
    if (l < 0) l = 0;
    m->mhp = d->hp0 + d->ghp * l;
    m->msp = d->sp0 + d->gsp * l;
    m->atk = d->atk0 + d->gatk * l;
    m->def_ = d->def0 + d->gdef * l;
    m->mag = d->mag0 + d->gmag * l;
    m->spd = d->spd0 + d->gspd * l;
}
void member_init(int mi, int def, int lv)
{
    Member *m = &S.mem[mi];
    memset(m, 0, sizeof(*m));
    m->def = def;
    m->lv = lv > 0 ? lv : mdefs[def].lv0;
    stats_for(m);
    m->hp = m->mhp; m->sp = m->msp;
}
void member_levelup(Member *m) { m->lv++; stats_for(m); }
void member_join(int def)
{
    int i;
    if (def < 0) return;
    for (i = 0; i < S.nparty; i++) if (S.party[i] == def) return;
    if (!S.mem[def].lv) member_init(def, def, 0);
    if (S.nparty < 4) S.party[S.nparty++] = def;
    S.mem[def].in_party = 1;
}
void member_leave(int def)
{
    int i;
    for (i = 0; i < S.nparty; i++) if (S.party[i] == def) {
        memmove(&S.party[i], &S.party[i + 1], (S.nparty - i - 1) * sizeof(int));
        S.nparty--;
        S.mem[def].in_party = 0;
        return;
    }
}
void party_heal(void)
{
    int i;
    for (i = 0; i < S.nparty; i++) { Member *m = &S.mem[S.party[i]]; m->hp = m->mhp; m->sp = m->msp; }
}
const wchar_t *member_name(Member *m, int tf) { MemberDef *d = &mdefs[m->def]; return (tf && d->tf_name[0]) ? d->tf_name : d->name; }
const wchar_t *member_img(Member *m, int tf) { MemberDef *d = &mdefs[m->def]; return (tf && d->tf_img[0]) ? d->tf_img : d->img; }
