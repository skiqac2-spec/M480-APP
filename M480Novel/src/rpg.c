/* RPG 모드: 원작(넵튠 PS3) 진행 규칙표로 움직이는 월드(대륙 메뉴)·정보수집·이벤트·던전 필드
   데이터: games\게임\rpg\  rules.txt events.txt info.txt dungeons.txt battles.txt puts.txt map\dNNN.* */
#include "nv.h"
#include <stdlib.h>
#include <string.h>

/* ---------- 데이터 ---------- */
typedef struct { short ctx, ct; int a, b; short c1t; int c1v; short c1f; short c2t; int c2v; short c2f; short act; int v1, v2; int bat; } Rule;   /* bat: 전투 뒤 규칙 묶음의 전투 번호 */
static Rule *rules;
static int nrules;
#define MAXEV 1000
static wchar_t *evtitle[MAXEV];            /* 이벤트 번호 -> 제목 (스크립트 있는 것만) */
static wchar_t *infotxt[MAXEV];
static signed char infocont[MAXEV];
#define MAXDUN 160
typedef struct { wchar_t name[24]; int set, layout, rnd, boss, open0, sym; } Dun;
static Dun dun[MAXDUN];
#define MAXBAT 1200
typedef struct { short bg, type, nf; short f[8][8]; } Bat;
static Bat *bat;
#define MAXPUT 800
typedef struct { short dun, kind; wchar_t items[48]; } Put;
static Put *put;
static int rpg_loaded;
#define MAXSTORY 400
static short story_ev[MAXSTORY], story_nx[MAXSTORY]; static wchar_t *story_tt[MAXSTORY]; static int nstory, story_on, story_i;   /* 스토리 모드 */
static u8 put_gated[MAXPUT];

/* ---------- 진행 상태 (저장됨) ---------- */
typedef struct {
    u32 magic;
    u8 flag[1250];             /* 0..9999 */
    u8 dopen[MAXDUN], dcont[MAXDUN], dclear[MAXDUN];
    short info[400]; int ninfo;
    short subev[200]; int nsub;
    u8 puton[MAXPUT], putgot[MAXPUT];
    u8 app[8];
    int cont, gold_dummy;
    short goods[1200];         /* gid 별 개수 (11000 미만 -> 압축 색인) */
    u8 share[5];               /* 대륙별 쉐어 % (1..4) — 원작: 던전 클리어·정보 수집으로 오르내림 */
} RpgState;
static RpgState R;
#define RMAGIC 0x31475052   /* RPG1 */
int rpg_on;                  /* RPG 모드로 진행 중 */

static int fget(int i) { return i >= 0 && i < 10000 ? (R.flag[i >> 3] >> (i & 7)) & 1 : 0; }
static void fset(int i, int v) { if (i < 0 || i >= 10000) return; if (v) R.flag[i >> 3] |= 1 << (i & 7); else R.flag[i >> 3] &= ~(1 << (i & 7)); }

static const wchar_t *cont_name(int c)
{
    static const wchar_t *n[] = { L"", L"플라네튠", L"린박스", L"라스테이션", L"르위" };
    return c >= 1 && c <= 4 ? n[c] : L"";
}
static const wchar_t *cont_bg(int c)
{
    static const wchar_t *n[] = { L"BG0001", L"BG0011", L"BG0014", L"BG0012", L"BG0013" };
    return c >= 1 && c <= 4 ? n[c] : n[0];
}

/* ---------- 읽기 ---------- */
static wchar_t *next_line(wchar_t **pp)
{
    wchar_t *p = *pp, *e;
    if (!*p) return NULL;
    e = p;
    while (*e && *e != '\n') e++;
    if (*e) *e++ = 0;
    *pp = e;
    return w_trim(p);
}
static wchar_t *load_rpg(const wchar_t *name)
{
    wchar_t p[260];
    path_of(p, L"rpg", name, NULL);
    return load_text(p, NULL);
}
static wchar_t *wdup(const wchar_t *s)
{
    int n = (int)wcslen(s) + 1;
    wchar_t *d = (wchar_t *)malloc(n * sizeof(wchar_t));
    if (d) memcpy(d, s, n * sizeof(wchar_t));
    return d;
}
static int rpg_load(void)
{
    wchar_t *txt, *p, *l, *f[16];
    int n;
    if (rpg_loaded) return 1;
    rules = (Rule *)calloc(1200, sizeof(Rule));
    bat = (Bat *)calloc(MAXBAT, sizeof(Bat));
    put = (Put *)calloc(MAXPUT, sizeof(Put));
    if (!rules || !bat || !put) { err_add(L"RPG: 메모리 부족"); return 0; }
    if ((txt = load_rpg(L"rules.txt"))) {
        p = txt;
        while ((l = next_line(&p)) && nrules < 1200) {
            int v[14], k = 0;
            wchar_t *q = l;
            if (*l == '#' || !*l) continue;
            while (k < 14 && *q) { v[k++] = w_atoi(q); while (*q && *q != ' ') q++; while (*q == ' ') q++; }
            if (k < 13) continue;
            rules[nrules].ctx = (short)v[0]; rules[nrules].ct = (short)v[1]; rules[nrules].a = v[2]; rules[nrules].b = v[3];
            rules[nrules].c1t = (short)v[4]; rules[nrules].c1v = v[5]; rules[nrules].c1f = (short)v[6];
            rules[nrules].c2t = (short)v[7]; rules[nrules].c2v = v[8]; rules[nrules].c2f = (short)v[9];
            rules[nrules].act = (short)v[10]; rules[nrules].v1 = v[11]; rules[nrules].v2 = v[12];
            {   /* 전투 뒤(3001/3011/3012) 규칙 중 전투 번호가 없는 줄은 바로 위 전투 규칙에 묶음 (원작 표 순서) */
                static int lastbat;
                Rule *r0 = &rules[nrules];
                r0->bat = 0;
                if (r0->ctx == 3001 || r0->ctx == 3011 || r0->ctx == 3012) {
                    if (r0->ct == 300) lastbat = r0->a;
                    else if (r0->ct == 13) r0->bat = lastbat;
                } else lastbat = 0;
            }
            nrules++;
        }
        free(txt);
    } else { err_add(L"rpg\\rules.txt 없음"); return 0; }
    if ((txt = load_rpg(L"events.txt"))) {
        p = txt;
        while ((l = next_line(&p))) { n = w_split(l, '|', f, 2); if (n == 2) { int e = w_atoi(f[0]); if (e > 0 && e < MAXEV) evtitle[e] = wdup(f[1]); } }
        free(txt);
    }
    if ((txt = load_rpg(L"story.txt"))) {           /* 스토리 모드: 이야기 순서 */
        p = txt; nstory = 0;
        while ((l = next_line(&p))) { n = w_split(l, '|', f, 3); if (n >= 2 && nstory < MAXSTORY) { int e = w_atoi(f[0]); if (e > 0 && e < MAXEV) { story_ev[nstory] = (short)e; story_nx[nstory] = (short)(n >= 3 ? w_atoi(f[2]) : 0); story_tt[nstory++] = wdup(f[1]); } } }
        free(txt);
    }
    if ((txt = load_rpg(L"info.txt"))) {
        p = txt;
        while ((l = next_line(&p))) { n = w_split(l, '|', f, 3); if (n == 3) { int e = w_atoi(f[0]); if (e > 0 && e < MAXEV) { infotxt[e] = wdup(f[2]); infocont[e] = (signed char)w_atoi(f[1]); } } }
        free(txt);
    }
    if ((txt = load_rpg(L"dungeons.txt"))) {
        p = txt;
        while ((l = next_line(&p))) {
            n = w_split(l, '|', f, 9);
            if (n >= 7) {
                int d = w_atoi(f[0]);
                if (d <= 0 || d >= MAXDUN) continue;
                w_cpy(dun[d].name, f[1], 24); dun[d].set = w_atoi(f[2]); dun[d].layout = w_atoi(f[3]);
                dun[d].rnd = w_atoi(f[4]); dun[d].boss = w_atoi(f[5]); dun[d].open0 = w_atoi(f[6]); dun[d].sym = n >= 9 ? w_atoi(f[8]) : 0;
            }
        }
        free(txt);
    }
    if ((txt = load_rpg(L"battles.txt"))) {
        p = txt;
        while ((l = next_line(&p))) {
            n = w_split(l, '|', f, 4);
            if (n >= 3) {
                int b = w_atoi(f[0]), k = 0;
                wchar_t *fm[8];
                if (b <= 0 || b >= MAXBAT) continue;
                bat[b].bg = (short)w_atoi(f[1]); bat[b].type = (short)w_atoi(f[2]);
                if (n == 4 && *f[3]) {
                    int nf = w_split(f[3], ';', fm, 8);
                    for (k = 0; k < nf; k++) {
                        wchar_t *e[8];
                        int ne = w_split(fm[k], '+', e, 8), j;
                        for (j = 0; j < ne; j++) bat[b].f[k][j] = (short)w_atoi(e[j]);
                    }
                    bat[b].nf = (short)nf;
                }
            }
        }
        free(txt);
    }
    if ((txt = load_rpg(L"puts.txt"))) {
        p = txt;
        while ((l = next_line(&p))) {
            n = w_split(l, '|', f, 6);
            if (n >= 5) {
                int i = w_atoi(f[0]);
                if (i <= 0 || i >= MAXPUT) continue;
                put[i].dun = (short)w_atoi(f[1]); put[i].kind = (short)w_atoi(f[2]);
                if (n == 6) w_cpy(put[i].items, f[5], 48);
            }
        }
        free(txt);
    }
    rpg_loaded = 1;
    return 1;
}
int rpg_available(void) { wchar_t p[260]; u32 s, m; path_of(p, L"rpg", L"rules.txt", NULL); return plat_fstat(p, &s, &m); }

/* ---------- 규칙 실행기 ---------- */
static int cur_dun, cur_node_id, last_battle, last_win, last_event, last_put;
static int hdr_ok, hdr_ctx;
typedef struct { short ctx[4]; short nctx; short idx; } Scan;
static Scan stk[8];
static int nstk;
static int in_ending;           /* 엔딩 이벤트 진행 중 */
static int waiting;          /* 1: 이벤트/전투 끝나기를 기다림 */
static int pend_move = -1;
static int pend_dun;   /* 이동 액션 (대륙 번호) */
static int idle_post;
static int arrived;          /* 대륙에 막 도착함 (1001 규칙) */
static wchar_t wtoast[48]; static int wtoast_t;
static int fiso, iso_w, iso_h, ia, ib, ic, idd, ie, iff;   /* 쿼터뷰 지도 변환 */
static int iey_x, iey_y;                 /* 높이 1 이 쿼터뷰 그림에서 움직이는 양 (x4096) */
/* 높이 지도 (반 해상도, 0=못 감, 128=기준 바닥) 와 점프 */
static u8 *fhg; static int fhg_w, fhg_h;
static int az, ajv, air, camz;           /* camz: 화면이 따라가는 높이(점프 중엔 천천히) */                 /* 주인공 높이(단위x16), 위아래 속도, 공중 */
#define STEPH 8          /* 걸어서 오를 수 있는 높이 (원작처럼 계단·턱은 그냥 걸어 오름) */
#define JUMPH 13                         /* 점프로 올라서는 높이 */
#define GRAV 5
#define JUMPV 46
static int sym_put;          /* 싸우는 중인 심볼/보스 지점 */
static int force_form = -1;  /* 심볼 전투: 정해 둔 적 무리 */
#define MAXSYM 6
typedef struct { int x, y, hx, hy, dir, t, st, wait, look, spr, fk; } Sym;   /* st: 0 돌아다님 1 쫓아옴 2 맞아서 멈춤 3 없음 */
static Sym sym[MAXSYM];
static int nsym, sym_fight = -1, atk_t, atk_hit, sym_grace;
static int wp_sym = -1;                       /* 누른 적 (가까이 가면 공격) */
static void face_to(int dx, int dy);
static int iabs_(int v) { return v < 0 ? -v : v; }

/* ---------- 쉐어 ---------- */
static void share_init(void) { int c; if (!R.share[1] && !R.share[2] && !R.share[3] && !R.share[4]) for (c = 1; c <= 4; c++) R.share[c] = 25; }
static void share_add(int c, int d, int others)
{
    int k;
    share_init();
    if (c < 1 || c > 4) return;
    { int v = R.share[c] + d; R.share[c] = (u8)(v > 100 ? 100 : v < 0 ? 0 : v); }
    if (others) for (k = 1; k <= 4; k++) if (k != c) { int v = R.share[k] - others; R.share[k] = (u8)(v < 5 ? (R.share[k] < 5 ? R.share[k] : 5) : v); }
}
static int share_of(int c) { share_init(); return c >= 1 && c <= 4 ? R.share[c] : 0; }
/* 13번 조건: 대륙 상태 (1 = 쉐어 30% 이상 지킴, -1 = 못 지킴). 1(플라네튠)과 8 은 이야기 진행용으로 늘 지킴 */
static int cont_state(int c) { if (c == 1 || c == 8 || c < 1 || c > 4) return 1; return share_of(c) >= 30 ? 1 : -1; }
static int cond(int t, int v)
{
    switch (t) {
    case 2: return fget(v);
    case 9: return R.cont == v;
    case 202: return cur_node_id == v;
    case 204: return cur_dun > 0 && R.dclear[cur_dun] > v;
    case 201: return last_put == v;
    default: return 0;           /* 8(회차 데이터) 13 등: 처음 진행으로 간주 */
    }
}
static int in_scan(Scan *s, int ctx) { int i; for (i = 0; i < s->nctx; i++) if (s->ctx[i] == ctx) return 1; return 0; }
static int match1(Rule *r, Scan *s);
static int match(Rule *r, Scan *s)
{
    int ok;
    if (!in_scan(s, r->ctx)) return 0;
    /* 동작 없는 규칙 = 바로 뒤 규칙들의 조건 머리 */
    if (r->ct == 0 && r->a == 0 && r->ctx == hdr_ctx && hdr_ctx) { if (!hdr_ok) return 0; }
    ok = match1(r, s);
    if (ok && r->bat && r->bat != last_battle) ok = 0;
    /* 던전 안 이벤트는 한 번만 (원작은 진행 번호로 막힘) */
    if (ok && (r->act == 4 || r->act == 7) && (r->ctx == 2011 || r->ctx == 2012 || r->ctx == 2032 || r->ctx == 2099 || r->ctx == 3011 || r->ctx == 3012 || r->ctx == 3001 || r->ctx == 201 || r->ctx == 202) && fget(3000 + r->v1)) ok = 0;
    /* 정보수집의 '진행 플래그' 머리는 무시 (원작 표에 뒤 장 플래그가 섞여 있어 막힘) */
    if (r->act == 0 && r->ctx == 1011 && r->ct == 2) { hdr_ctx = 0; return 0; }
    if (r->act == 0) { hdr_ok = ok; hdr_ctx = r->ctx; return 0; }
    if (!(r->ct == 0 && r->a == 0)) hdr_ctx = 0;
    return ok;
}
static int match1(Rule *r, Scan *s)
{
    switch (r->ct) {
    case 2: if (fget(r->a) != (r->b ? 1 : 0)) return 0; break;
    case 9: if (r->a != R.cont) return 0; break;
    case 11: if (r->a != cur_dun) return 0; break;
    case 300: if (r->a != last_battle) return 0; break;
    case 6: if (share_of(r->b) < r->a) return 0; break;            /* 대륙 b 쉐어 a% 이상 */
    case 13: if (cont_state(r->a) != (r->b > 0 ? 1 : -1)) return 0; break;
    case 0: break;
    default: return 0;
    }
    if (r->c1t == 201) { if (cond(201, r->c1v) != (r->c1f ? 0 : 1)) return 0; }
    else if (r->c1t == 9) { if (!cond(9, r->c1v)) return 0; }
    else if (r->c1t == 6) { if (share_of(r->c1f) < r->c1v) return 0; }
    else if (r->c1t == 13) { if (cont_state(r->c1v) != (r->c1f > 0 ? 1 : -1)) return 0; }      /* '지금 대륙이 N' (세 번째 값은 안 씀) */
    else if (r->c1t && cond(r->c1t, r->c1v) != (r->c1f ? 1 : 0)) return 0;
    if (r->c2t == 202 || r->c2t == 201) { if (!cond(r->c2t, r->c2v)) return 0; }
    else if (r->c2t == 6) { if (share_of(r->c2f) < r->c2v) return 0; }
    else if (r->c2t == 13) { if (cont_state(r->c2v) != (r->c2f > 0 ? 1 : -1)) return 0; }
    else if (r->c2t && cond(r->c2t, r->c2v) != (r->c2f > 0 ? 1 : 0)) return 0;
    return 1;
}
static void push_scan(int a, int b, int c, int d)
{
    Scan *s;
    if (nstk >= 8) return;
    s = &stk[nstk++];
    s->ctx[0] = (short)a; s->ctx[1] = (short)b; s->ctx[2] = (short)c; s->ctx[3] = (short)d;
    s->nctx = (short)(d ? 4 : c ? 3 : b ? 2 : 1);
    s->idx = 0;
    hdr_ctx = 0;
}
static void info_add(int pid) { int i; for (i = 0; i < R.ninfo; i++) if (R.info[i] == pid) return; if (R.ninfo < 400) R.info[R.ninfo++] = (short)pid; }
static void sub_add(int e) { int i; for (i = 0; i < R.nsub; i++) if (R.subev[i] == e) return; if (R.nsub < 200) R.subev[R.nsub++] = (short)e; }
static void play_event(int e);
static void start_battle(int b, int boss);
static void world_enter(void);
static void field_leave(void);
static void field_enter(int d);

/* 액션 하나. 기다려야 하면 1 */
#ifdef RPGDBG
#include <stdio.h>
#endif
static int exec(Rule *r)
{
#ifdef RPGDBG
    if (r->ctx != 1011) fprintf(stderr, "RULE ctx%d ct%d a%d b%d -> act%d %d %d (cont%d dun%d node%d bat%d)\n", r->ctx, r->ct, r->a, r->b, r->act, r->v1, r->v2, R.cont, cur_dun, cur_node_id, last_battle);
#endif
    switch (r->act) {
    case 2: info_add(r->v1); return 0;
    case 3: if (r->v1 > 0 && r->v1 < MAXDUN) { R.dopen[r->v1] = 1; if (!R.dcont[r->v1]) R.dcont[r->v1] = (u8)(R.cont ? R.cont : 1); } return 0;
    case 4: case 7:
        if (r->v1 > 0 && r->v1 < MAXEV) { play_event(r->v1); return waiting; }
        return 0;
    case 5: sub_add(r->v1); return 0;
    case 6: return 0;                                 /* 시스템 변수 (연출용) */
    case 8: fset(4500 + r->v1, 1); return 0;          /* 던전 진행 플래그 */
    case 9: pend_move = r->v1;
#ifdef RPGDBG
        { extern void rpg_auto_mark_done(int); rpg_auto_mark_done(cur_dun); }
#endif
        return 0;
    case 10: pend_dun = r->v1; return 0;              /* 던전으로 바로 이동 */
    case 11: start_battle(r->v1, 1); return 1;
    case 12: fset(r->v1, r->v2); return 0;
    case 13: if (in_ending) return 0; in_ending = 1; nstk = 0; push_scan(201, 202, 0, 0); return 0;   /* 엔딩 이벤트들(201)을 차례로 본 뒤 끝 */
    }
    return 0;
}
/* 쌓인 검사를 계속. 이벤트/전투가 시작되면 멈춤 */
static void run_rules(void)
{
    while (nstk && !waiting) {
        Scan *s = &stk[nstk - 1];
        int found = 0;
        while (s->idx < nrules) {
            Rule *r = &rules[s->idx++];
            if (match(r, s)) {
                found = 1;
                if (exec(r)) return;            /* 기다림: 돌아오면 이어서 */
                if (waiting) return;
                break;
            }
        }
        if (!found && s->idx >= nrules) nstk--;
    }
    if (waiting) return;
    if (in_ending) { in_ending = 0; rpg_on = 0; ui_ending(); return; }   /* 엔딩 이벤트를 다 봄: 스태프롤 */
    /* 쌓인 검사가 다 끝나면 '이벤트 뒤' 규칙(3012)을 한 번 더 본다 (이벤트 연쇄) */
    if (!idle_post) {
        idle_post = 1;
        push_scan(3012, 0, 0, 0);
        run_rules();
        return;
    }
    idle_post = 0;
    last_battle = 0;
    /* 할 일 끝: 이동 처리 후 제자리로 */
    if (pend_dun > 0 && pend_dun < MAXDUN) { int d = pend_dun; pend_dun = 0; pend_move = -1; R.dopen[d] = 1; if (!R.dcont[d]) R.dcont[d] = (u8)(R.cont ? R.cont : 1); field_enter(d); return; }
    pend_dun = 0;
    if (pend_move >= 0) {
        int c = pend_move;
        pend_move = -1;
        if (c >= 1 && c <= 4) { R.cont = c; R.app[c] = 9; }
        arrived = 1;
        if (cur_dun) field_leave(); else world_enter();
        return;
    }
    if (cur_dun) set_mode(M_FIELD); else world_enter();
}
/* 이벤트·전투가 끝난 뒤 공통으로 보는 규칙 (전투 직후 -> 이벤트 연쇄) */
static void after_action(int was_battle)
{
    if (was_battle) push_scan(3001, 3011, 3012, 0);
    idle_post = 0;
    run_rules();
}

/* ---------- 이벤트 / 전투 ---------- */
static void play_event(int e)
{
    wchar_t f[16];
    fset(3000 + e, 1);
    last_event = e;
#ifdef RPGDBG
    fprintf(stderr, "EVENT %d\n", e);
#endif
#ifdef RPGDBG
    { extern void rpg_auto_reset(void); rpg_auto_reset(); }
#endif
    if (e >= MAXEV || !evtitle[e]) return;          /* 스크립트 없는 진행 번호: 표시만 */
    f[0] = 'e'; f[1] = (wchar_t)('0' + e / 1000 % 10); f[2] = (wchar_t)('0' + e / 100 % 10);
    f[3] = (wchar_t)('0' + e / 10 % 10); f[4] = (wchar_t)('0' + e % 10); f[5] = 0;
    waiting = 1;
    vn_reset();
    if (!vn_start(f, NULL)) waiting = 0;
}
void rpg_event_done(void)
{
    int i, j;
    if (!rpg_on) return;
    waiting = 0;
    if (story_on) {                                   /* 스토리 모드: 다음 이야기로 (전투·필드 없이) */
        vn_reset();
        if (story_nx[story_i]) {                      /* 갈래 엔딩: 정해진 다음 이야기로 건너뜀 */
            int k, to = -1;
            for (k = 0; k < nstory; k++) if (story_ev[k] == story_nx[story_i]) { to = k; break; }
            story_i = to >= 0 ? to : nstory;
        } else story_i++;
        if (story_i < nstory) { play_event(story_ev[story_i]); return; }
        story_on = 0; rpg_on = 0;
        ui_ending();
        return;
    }
    for (i = 0; i < nmdefs; i++) if (mdefs[i].join_ev && mdefs[i].join_ev == last_event) {
        int have = 0;
        for (j = 0; j < S.nparty; j++) if (S.mem[S.party[j]].def == i) have = 1;
        if (!have && S.nparty < 4) member_join(i);
    }
    vn_reset();
    after_action(0);
}
static const wchar_t *battle_bg(int set)
{
    switch (set / 100) {
    case 1: return L"BG0107";
    case 2: return L"BG0110";
    case 3: return L"BG0089";
    case 4: return L"BG0186";
    case 5: return L"BG0103";
    case 6: return L"BG0016";
    case 8: return L"BG0024";
    default: return L"BG0186";
    }
}
static void start_battle(int b, int boss)
{
    wchar_t list[200];
    int k, j;
    Bat *B;
    if (b <= 0 || b >= MAXBAT || !bat[b].nf) { last_battle = b; last_win = 1; return; }
    B = &bat[b];
    k = force_form >= 0 && force_form < B->nf ? force_form : rnd(B->nf);
    force_form = -1;
    list[0] = 0;
    for (j = 0; j < 4 && B->f[k][j]; j++) {            /* 화면 폭: 적은 4마리까지 */
        wchar_t t[12];
        w_fmt(t, 12, j ? L"+E%d" : L"E%d", B->f[k][j]);
        w_cat(list, t, 200);
    }
    last_battle = b;
    waiting = 1;
    { extern int battle_force_tf; if (B->f[k][0] >= 56 && B->f[k][0] <= 58) battle_force_tf = 1; }
    {   /* 이벤트에서 바로 이어지는 전투(필드 밖)는 방금 이벤트의 배경에서 싸움 */
        extern const wchar_t *vn_last_bg(void);
        const wchar_t *bgn = mode != M_FIELD && vn_last_bg()[0] ? vn_last_bg() : battle_bg(B->bg);
        battle_start(list, boss, bgn, boss, boss ? G.bgm_boss : NULL);
    }
}
void rpg_battle_done(int won)
{
    if (!rpg_on) return;
#ifdef RPGDBG
    { int i; fprintf(stderr, "BATTLE %d %s lv", last_battle, won ? "WIN" : "LOSE"); for (i = 0; i < S.nparty; i++) fprintf(stderr, " %d(%d/%d)", S.mem[S.party[i]].lv, S.mem[S.party[i]].hp, S.mem[S.party[i]].mhp); fprintf(stderr, "\n"); }
#endif
    waiting = 0;
    last_win = won;
    if (!won && cur_dun) {           /* 던전에서 전멸: 대륙으로 돌아가 회복 (진행은 유지) */
        sym_put = 0; nstk = 0; idle_post = 0; last_battle = 0;
        field_leave();
        w_cpy(wtoast, L"전멸했다… 일단 마을로 돌아왔다", 48); wtoast_t = 60;
        return;
    }
    if (!won) { int i; for (i = 0; i < S.nparty; i++) { Member *m = &S.mem[S.party[i]]; m->hp = m->mhp; } }   /* 이야기 전투: 져도 진행 */
    if (sym_fight >= 0 && sym_fight < nsym) {
        if (won) sym[sym_fight].st = 3;                 /* 이긴 적은 사라짐 (던전을 다시 들어오면 다시 나옴) */
        else { sym[sym_fight].st = 0; sym[sym_fight].x = sym[sym_fight].hx; sym[sym_fight].y = sym[sym_fight].hy; sym[sym_fight].wait = 80; }
    }
    sym_fight = -1; sym_grace = 50;
    if (won && sym_put) { R.putgot[sym_put] = 1; }
    sym_put = 0;
    if (cur_dun && last_battle && (last_battle == dun[cur_dun].boss || last_battle == dun[cur_dun].sym)) {
        { int c0 = R.dcont[cur_dun] ? R.dcont[cur_dun] : R.cont; share_add(c0, R.dclear[cur_dun] ? 3 : 6, 1); }
        if (R.dclear[cur_dun] < 250) R.dclear[cur_dun]++;
        push_scan(2099, 0, 0, 0);
    }
    after_action(1);
}

/* ---------- 월드 (대륙 메뉴) ---------- */
enum { WM_TOP, WM_EVENT, WM_INFO, WM_INFOVIEW, WM_DUN, WM_MOVE };
static int wm, wsel, wtop, wlist[256], nwlist, wview;
static const wchar_t *wtop_items[] = { L"이벤트", L"정보수집", L"던전", L"대륙 이동", L"파티", L"저장", L"불러오기", L"타이틀로" };
#define NWTOP 8
static int event_list(int *out, int max)
{
    /* 지금 대륙의 이벤트 목록: 이벤트목록(1021) 규칙 중 지금 조건이 맞는 '이벤트' + 받은 서브 이벤트 */
    Scan s;
    int i, n = 0, j;
    s.ctx[0] = 1021; s.nctx = 1;
    for (i = 0; i < nrules && n < max; i++) {
        Rule *r = &rules[i];
        if ((r->act == 7 || r->act == 4) && match(r, &s) && !fget(3000 + r->v1)) {
            for (j = 0; j < n; j++) if (out[j] == r->v1) break;
            if (j == n) out[n++] = r->v1;
        }
    }
    for (i = 0; i < R.nsub && n < max; i++) if (!fget(3000 + R.subev[i]) && evtitle[R.subev[i]]) out[n++] = R.subev[i];
    return n;
}
static int info_list(int *out, int max)
{
    int i, n = 0;
    for (i = R.ninfo - 1; i >= 0 && n < max; i--) {
        int p = R.info[i];
        if (p < MAXEV && infotxt[p] && (infocont[p] == 0 || infocont[p] == R.cont || 1)) out[n++] = p;
    }
    return n;
}
static int dun_list(int *out, int max)
{
    int i, n = 0;
    for (i = 1; i < MAXDUN && n < max; i++) if ((R.dopen[i] || dun[i].open0 == 1 && i == 1) && dun[i].name[0] && (R.dcont[i] == R.cont || !R.dcont[i])) out[n++] = i;
    return n;
}
static void world_enter(void)
{
    cur_dun = 0;
    if (!R.cont) R.cont = 1;
    set_mode(M_WORLD);
    wm = WM_TOP; wsel = 0;
    play_bgm_name(L"BGM004");
    /* 도착/메뉴 열 때 자동 규칙 */
    if (!waiting && !nstk) {
        static int depth;
        if (depth) return;
        depth = 1;
        if (arrived) push_scan(1001, 1002, 1031, 0); else push_scan(1002, 1031, 0, 0);
        arrived = 0;
        run_rules();
        depth = 0;
    }
}
static void open_info(void)
{
    /* 정보수집: 규칙(1011) 실행 -> 정보 추가/던전 개방/이벤트 */
    push_scan(1011, 0, 0, 0);
    wm = WM_INFO; wsel = 0; wtop = 0;
    run_rules();
    if (mode == M_WORLD) { nwlist = info_list(wlist, 256); wm = WM_INFO; }
}
/* 대륙 개방: 원작 이야기 순서 (플라네튠 -> 라스테이션 -> 린박스 -> 르위) */
static int cont_open(int c) { return c == 1 || (c == 3 && fget(3035)) || (c == 2 && fget(3145)) || (c == 4 && fget(3238)) || R.app[c] == 9; }
static void move_list(void)
{
    int c;
    nwlist = 0;
    for (c = 1; c <= 4; c++) if (c != R.cont && cont_open(c)) wlist[nwlist++] = c;
}
void rpg_key(int k);
static void field_enter(int d);
static void wkey(int k)
{
    int n = wm == WM_TOP ? NWTOP : nwlist;
    if (k == K_SOFTR) k = K_OK;
    if (k == K_SOFTL) k = K_BACK;
    if (wm == WM_INFOVIEW) { if (k == K_OK || k == K_BACK) { wm = WM_INFO; se_cancel(); } return; }
    if (k == K_UP && n) { wsel = (wsel + n - 1) % n; se_cur(); }
    else if (k == K_DOWN && n) { wsel = (wsel + 1) % n; se_cur(); }
    else if (k == K_BACK) { if (wm != WM_TOP) { wm = WM_TOP; wsel = 0; se_cancel(); } }
    else if (k == K_OK) {
        if (wm == WM_TOP) {
            se_ok();
            switch (wsel) {
            case 0: nwlist = event_list(wlist, 256); wm = WM_EVENT; wsel = 0; break;
            case 1: open_info(); break;
            case 2: nwlist = dun_list(wlist, 256); wm = WM_DUN; wsel = 0; break;
            case 3: move_list(); wm = WM_MOVE; wsel = 0; break;
            case 4: ui_open_menu(M_WORLD); break;
            case 5: ui_open_saveload(1, M_WORLD); break;
            case 6: ui_open_saveload(0, M_WORLD); break;
            case 7: rpg_on = 0; ui_title_enter(); break;
            }
        } else if (wm == WM_EVENT && nwlist) {
            int e = wlist[wsel];
            se_ok();
            wm = WM_TOP;
            play_event(e);
            if (!waiting) after_action(0);
        } else if (wm == WM_INFO && nwlist) {
            int p = wlist[wsel];
            se_ok();
            if (!fget(3000 + p)) share_add(infocont[p] > 0 ? infocont[p] : R.cont, 1, 0);
            fset(3000 + p, 1);
            wview = p; wm = WM_INFOVIEW;
        } else if (wm == WM_DUN && nwlist) {
            se_ok();
            field_enter(wlist[wsel]);
        } else if (wm == WM_MOVE && nwlist) {
            se_ok();
            R.cont = wlist[wsel];
            arrived = 1;
            world_enter();
        }
    }
    if (wm != WM_TOP) { if (wsel < wtop) wtop = wsel; if (wsel >= wtop + 9) wtop = wsel - 8; }
}
static void wrender(void)
{
    int i, y;
    Img *b = img_get(L"bg", cont_bg(R.cont), FIT_COVER, GW, GH);
    wchar_t t[64];
    if (b) img_draw(b, 0, 0, 1, 256); else fill(0, 0, GW, GH, RGB565(20, 10, 40));
    {
        wchar_t cn[8]; Img *bn;
        w_cpy(cn, L"cont0", 8); cn[4] = (wchar_t)('0' + (R.cont >= 1 && R.cont <= 4 ? R.cont : 1));
        bn = ui_skin() ? ui_img(cn) : NULL;
        if (bn) {                                   /* 원작 대륙 이름판 */
            img_draw(bn, (GW - bn->w) / 2, 2, 0, 256);
            blend((GW - bn->w) / 2 + 4, 24, 150, 14, C_BLACK, 0);
            text((GW - bn->w) / 2 + 12, 6, cont_name(R.cont), C_WHITE, T_BIG | T_SHADOW);
            if (S.nparty) { w_fmt(t, 64, L"%d%s", S.gold, G.money); text(GW - 16, 22, t, C_YEL, T_RIGHT | T_SHADOW); }
        } else {
            win(4, 4, GW - 8, 26);
            text(GW / 2, 8, cont_name(R.cont), ui_name, T_CENTER | T_MID | T_SHADOW);
            if (S.nparty) { w_fmt(t, 64, L"%d%s", S.gold, G.money); text(GW - 12, 10, t, C_YEL, T_RIGHT | T_SHADOW); }
        }
    }
    if (wm == WM_TOP) {               /* 대륙별 쉐어 (오른쪽, 얼굴판 아래) */
        int c, y0 = 166;
        blend(218, y0 - 2, 96, 4 * 15 + 18, C_BLACK, 140);
        text(266, y0, L"쉐어", C_YEL, T_CENTER | T_SHADOW);
        for (c = 1; c <= 4; c++) {
            wchar_t t2[16];
            int y = y0 + 16 + (c - 1) * 15, sh = share_of(c);
            text(222, y, cont_name(c), c == R.cont ? C_YEL : C_WHITE, T_SHADOW);
            w_fmt(t2, 16, L"%d%%", sh);
            text(310, y, t2, sh >= 40 ? C_GREEN : sh >= 30 ? C_WHITE : C_RED, T_RIGHT | T_SHADOW);
        }
    }
    if (wm == WM_TOP) {
        int ne = 0, ni = 0, k;
        int tmp[64];
        ne = event_list(tmp, 64);
        for (k = 0; k < R.ninfo; k++) if (!fget(3000 + R.info[k])) ni++;
        if (ui_skin()) ui_tab(8, 44, L"월드 메뉴");
        win(8, ui_skin() ? 64 : 40, 132, NWTOP * 20 + 16);
        if (ui_skin()) for (i = 0; i < S.nparty && i < 4; i++) {     /* 오른쪽: 파티 얼굴판 */
            Member *m = &S.mem[S.party[i]]; wchar_t nm[40]; Img *pl;
            w_cpy(nm, L"plate_", 40); w_cat(nm, member_name(m, 0), 40);
            pl = ui_img(nm);
            if (pl) { img_draw(pl, GW - 104, 64 + i * 52, 0, 256); w_fmt(t, 64, L"Lv%d", m->lv); text(GW - 8, 64 + i * 52 + 30, t, C_YEL, T_RIGHT | T_SHADOW); }
        }
        for (i = 0; i < NWTOP; i++) {
            y = (ui_skin() ? 72 : 48) + i * 20;
            if (i == wsel) { win_sel(12, y - 2, 124, 19); cursor(14, y + 2, C_WHITE); }
            text(28, y, wtop_items[i], C_WHITE, T_MID | T_SHADOW);
            if (i == 0 && ne) { w_fmt(t, 64, L"%d", ne); text(132, y + 2, t, C_YEL, T_RIGHT | T_SHADOW); }
            if (i == 1 && ni) text(132, y + 2, L"NEW", C_ORANGE, T_RIGHT | T_SHADOW);
        }
        return;
    }
    if (wm == WM_INFOVIEW) {
        int st[12], ln[12], n, j;
        wchar_t body[400];
        const wchar_t *s = infotxt[wview] ? infotxt[wview] : L"";
        int o = 0;
        for (j = 0; s[j] && o < 398; j++) {
            if (s[j] == '#' && s[j + 1] == 'n') { body[o++] = ' '; j++; continue; }
            body[o++] = s[j];
        }
        body[o] = 0;
        win(8, 40, GW - 16, GH - 52);
        text(GW / 2, 48, L"정보수집", C_YEL, T_CENTER | T_SHADOW);
        n = wrap_text(body, GW - 40, T_MID, st, ln, 12);
        for (j = 0; j < n; j++) textn(20, 70 + j * 18, body + st[j], ln[j], C_WHITE, T_MID | T_SHADOW);
        return;
    }
    {
        const wchar_t *hd = wm == WM_EVENT ? L"이벤트" : wm == WM_INFO ? L"정보수집" : wm == WM_DUN ? L"던전" : L"대륙 이동";
        win(8, 40, GW - 16, GH - 52);
        text(20, 46, hd, C_YEL, T_SHADOW);
        if (!nwlist) text(GW / 2, 120, wm == WM_EVENT ? L"이벤트가 없습니다" : L"없음", C_GRAY, T_CENTER | T_MID);
        for (i = wtop; i < nwlist && i < wtop + 9; i++) {
            const wchar_t *nm = L"";
            u16 c = C_WHITE;
            y = 66 + (i - wtop) * 22;
            if (wm == WM_EVENT) nm = evtitle[wlist[i]] ? evtitle[wlist[i]] : L"?";
            else if (wm == WM_INFO) {
                static wchar_t tt[40];
                const wchar_t *s = infotxt[wlist[i]] ? infotxt[wlist[i]] : L"";
                int j, o = 0;
                for (j = 0; s[j] && o < 15; j++) { if (s[j] == '#' && s[j + 1] == 'n') { j++; continue; } tt[o++] = s[j]; }
                tt[o] = 0; if (s[j]) w_cat(tt, L"…", 40);
                nm = tt;
                if (!fget(3000 + wlist[i])) c = C_YEL;
            } else if (wm == WM_DUN) nm = dun[wlist[i]].name;
            else nm = cont_name(wlist[i]);
            if (i == wsel) { win_sel(14, y - 2, GW - 28, 20); cursor(16, y + 2, C_WHITE); }
            text(30, y, nm, c, T_MID | T_SHADOW);
        }
        if (wm == WM_DUN && nwlist) {
            int d = wlist[wsel];
            if (R.dclear[d]) text(GW - 20, 46, L"클리어", C_GREEN, T_RIGHT | T_SHADOW);
        }
    }
    if (wtoast_t) { wtoast_t--; win(10, GH - 40, GW - 20, 30); text(GW / 2, GH - 33, wtoast, C_WHITE, T_CENTER | T_MID | T_SHADOW); }
}

/* ---------- 던전 필드 ---------- */
typedef struct { int id, x, y; } FNode;
static FNode fnode[120];
static int nfnode, fw, fh;
typedef struct { int id, kind, x, y; } FPut;
static FPut fput[40];
static int nfput;
static int px_, py_, pdir, pstep, enc_left, fmsg_t, ftick;
static wchar_t fmsg[64];
static int field_menu, fmsel;
/* 방향 1~8 (지도 기준): 1 위(-y) 2 아래(+y) 3 왼(-x) 4 오른(+x) / 5~8 대각선.
   쿼터뷰에서 1=화면 오른쪽 위, 2=왼쪽 아래, 3=왼쪽 위, 4=오른쪽 아래, 5=화면 위, 6=아래, 7=오른쪽, 8=왼쪽 */
static const signed char DVX[9] = { 0, 0, 0, -3, 3, -2, 2, 2, -2 }, DVY[9] = { 0, -3, 3, 0, 0, -2, 2, -2, 2 };
static const signed char PX6[9] = { 0, 0, 0, -6, 6, -6, 6, 6, -6 }, PY6[9] = { 0, -6, 6, 0, 0, -6, 6, -6, 6 };
static int kmask;                     /* 누르고 있는 키: 위1 아래2 왼4 오른8 (화면 기준) */
static int held_dir;                  /* 걷는 그림을 보여 줄지 (걷는 중이면 방향) */
static int kdir, kstep;               /* 누르고 있는 방향 / 한 번 눌러 걸을 남은 칸 */
static int nwpath, iwpath, wsub;      /* 터치 이동 길 */
static int enc_acc;

static u8 *fmask;
static int fmask_w, fmask_h;
static wchar_t fmapname[16];

static void dpad(wchar_t *o, int d, const wchar_t *suf)
{
    o[0] = 'd'; o[1] = (wchar_t)('0' + d / 100 % 10); o[2] = (wchar_t)('0' + d / 10 % 10); o[3] = (wchar_t)('0' + d % 10); o[4] = 0;
    w_cat(o, suf, 24);
}
static void load_field(int d)
{
    wchar_t nm[24], *txt, *p, *l;
    Img *m;
    nfnode = nfput = 0; fiso = 0; iey_x = iey_y = 0;
    w_cpy(nm, L"map\\", 24); dpad(nm + 4, d, L".txt");
    txt = load_rpg(nm);
    if (txt) {
        p = txt;
        l = next_line(&p);
        if (l) { fw = w_atoi(l); while (*l && *l != ' ') l++; fh = w_atoi(l); }
        while ((l = next_line(&p))) {
            wchar_t *f[10];
            int n = w_split(l, ' ', f, 10);
            if (l[0] == 'N' && n >= 4 && nfnode < 120) { fnode[nfnode].id = w_atoi(f[1]); fnode[nfnode].x = w_atoi(f[2]); fnode[nfnode].y = w_atoi(f[3]); nfnode++; }
            if (l[0] == 'Y' && n >= 3) { iey_x = w_atoi(f[1]); iey_y = w_atoi(f[2]); }
            if (l[0] == 'I' && n >= 9) { fiso = 1; iso_w = w_atoi(f[1]); iso_h = w_atoi(f[2]); ia = w_atoi(f[3]); ib = w_atoi(f[4]); ic = w_atoi(f[5]); idd = w_atoi(f[6]); ie = w_atoi(f[7]); iff = w_atoi(f[8]); }
            if (l[0] == 'P' && n >= 5 && nfput < 40) { fput[nfput].id = w_atoi(f[1]); fput[nfput].kind = w_atoi(f[2]); fput[nfput].x = w_atoi(f[3]); fput[nfput].y = w_atoi(f[4]); nfput++; }
        }
        free(txt);
    }
    dpad(fmapname, d, L"");
    free(fhg); fhg = NULL;
    {
        wchar_t hp[260], hn[24];
        void *f;
        w_cpy(hn, L"map\\", 24); dpad(hn + 4, d, L".hgt");
        path_of(hp, L"rpg", hn, NULL);
        f = plat_fopen(hp);
        if (f) {
            unsigned short wh[2];
            if (plat_fread(f, wh, 4) == 4 && wh[0] && wh[1] && wh[0] < 2000 && wh[1] < 2000) {
                fhg = (u8 *)malloc(wh[0] * wh[1]);
                if (fhg && plat_fread(f, fhg, wh[0] * wh[1]) == wh[0] * wh[1]) { fhg_w = wh[0]; fhg_h = wh[1]; }
                else { free(fhg); fhg = NULL; }
            }
            plat_fclose(f);
        }
    }
    free(fmask); fmask = NULL;
    dpad(nm, d, L"_mask");
    m = img_get(L"rpg\\map", nm, FIT_NONE, 0, 0);
    if (m) {
        int i;
        fmask_w = m->w; fmask_h = m->h;
        fmask = (u8 *)malloc(m->w * m->h);
        if (fmask) for (i = 0; i < m->w * m->h; i++) fmask[i] = m->px[i] > 0x4000;
    }
}
/* 그 자리 바닥 높이 (없으면 -999) */
static int hat(int x, int y)
{
    int v;
    if (!fhg) return 0;
    x >>= 1; y >>= 1;
    if (x < 0 || y < 0 || x >= fhg_w || y >= fhg_h) return -999;
    v = fhg[y * fhg_w + x];
    return v ? v - 128 : -999;
}
static int flat_ok(int x, int y)
{
    if (!fmask) return 1;
    if (x < 0 || y < 0 || x >= fmask_w || y >= fmask_h) return 0;
    return fmask[y * fmask_w + x];
}
/* 지금 높이(az)에서 그 자리로 갈 수 있나: 걸어서는 STEPH 까지, 공중이면 지금 높이 조금 위까지 */
static int walkable(int x, int y)
{
    int g;
    if (!flat_ok(x, y)) return 0;
    if (!fhg) return 1;
    g = hat(x, y);
    if (g == -999) return 0;
    return g * 16 <= az + (air ? 3 * 16 : STEPH * 16);
}
static void start_jump(void) { if (!air && fhg) { air = 1; ajv = JUMPV; } }
static void air_tick(void)
{
    int g;
    if (!fhg) return;
    g = hat(px_, py_);
    { int t = air ? (g == -999 ? camz : g * 16) : az; camz += (t - camz) / 4; if (abs(t - camz) < 4) camz = t; }
    g = hat(px_, py_);
    if (g == -999) g = az / 16;
    if (!air) { if (g * 16 < az - STEPH * 16) { air = 1; ajv = 0; } else az = g * 16; return; }
    az += ajv; ajv -= GRAV;
    if (ajv < 0 && az <= g * 16) { az = g * 16; air = 0; ajv = 0; }
}
static void fsay(const wchar_t *s) { w_cpy(fmsg, s, 64); fmsg_t = 50; }

/* ---------- 심볼 인카운트: 필드를 돌아다니는 적 ----------
   적에게 닿으면 전투. ○(확인)로 먼저 때리면 선제공격, 뒤에서 닿으면 기습. */
static SprSet sym_ss[MAXSYM]; static wchar_t sym_ssn[MAXSYM][NAMEMAX]; static int sym_ssok[MAXSYM];
extern int battle_first;
static void start_battle(int b, int boss);
static int sym_sprite(int b, int fk)
{
    int k, e, slot;
    wchar_t id[12];
    if (b <= 0 || b >= MAXBAT || !bat[b].nf) return -1;
    w_fmt(id, 12, L"E%d", bat[b].f[fk][0]);
    e = find_enemy(id);
    if (e < 0) return -1;
    for (k = 0; k < MAXSYM; k++) if (sym_ssn[k][0] && w_eq(sym_ssn[k], enemies[e].img)) return sym_ssok[k] ? k : -1;
    slot = 0;
    for (k = 0; k < MAXSYM; k++) if (!sym_ssn[k][0]) { slot = k; break; }
    w_cpy(sym_ssn[slot], enemies[e].img, NAMEMAX);
    sym_ssok[slot] = spr_load(&sym_ss[slot], enemies[e].img);
    return sym_ssok[slot] ? slot : -1;
}
static void sym_spawn(void)
{
    int n, tries, b = dun[cur_dun].rnd;
    nsym = 0; sym_fight = -1; atk_t = 0; sym_grace = 50;
    if (b <= 0 || b >= MAXBAT || !bat[b].nf || !fmask) return;
    n = fmask_w * fmask_h / 30000;
    if (n < 3) n = 3;
    if (n > MAXSYM) n = MAXSYM;
    for (tries = 0; tries < 400 && nsym < n; tries++) {
        int x = rnd(fmask_w), y = rnd(fmask_h), k, ok = 1;
        if (!walkable(x, y)) continue;
        if ((x - px_) * (x - px_) + (y - py_) * (y - py_) < 110 * 110) continue;
        for (k = 0; k < nsym; k++) if ((x - sym[k].x) * (x - sym[k].x) + (y - sym[k].y) * (y - sym[k].y) < 70 * 70) ok = 0;
        if (!ok) continue;
        memset(&sym[nsym], 0, sizeof(Sym));
        sym[nsym].x = sym[nsym].hx = x; sym[nsym].y = sym[nsym].hy = y;
        sym[nsym].dir = 1 + rnd(8); sym[nsym].wait = rnd(40);
        sym[nsym].fk = rnd(bat[b].nf); sym[nsym].spr = sym_sprite(b, sym[nsym].fk);
        nsym++;
    }
#ifdef RPGDBG
    if (getenv("NVSYMNEAR") && nsym) { int k; for (k = 1; k < 200; k++) if (walkable(px_, py_ - k)) { sym[0].x = sym[0].hx = px_; sym[0].y = sym[0].hy = py_ - k; if (k > 70) break; } }
    { int k; fprintf(stderr, "SYM %d (mask %dx%d) b%d:", nsym, fmask_w, fmask_h, b); for (k = 0; k < nsym; k++) fprintf(stderr, " %d,%d", sym[k].x, sym[k].y); fprintf(stderr, "\n"); }
#endif
}
static int sym_d2(int i) { int dx = sym[i].x - px_, dy = sym[i].y - py_; return dx * dx + dy * dy; }
/* 적이 주인공 뒤쪽에 있나 (pdir 반대편) */
static int sym_behind(int i)
{
    int dx = sym[i].x - px_, dy = sym[i].y - py_, fx = DVX[pdir >= 1 && pdir <= 8 ? pdir : 2], fy = DVY[pdir >= 1 && pdir <= 8 ? pdir : 2];
    return dx * fx + dy * fy < 0;
}
static void sym_battle(int i, int first)
{
    sym_fight = i;
    nwpath = iwpath = wsub = 0; kdir = kstep = kmask = 0; held_dir = 0;
    battle_first = first;
    force_form = sym[i].fk;
    if (first == 1) fsay(L"선제공격!"); else if (first == 2) fsay(L"기습을 당했다!");
    start_battle(dun[cur_dun].rnd, 0);
}
/* ○ 로 휘두르기 */
static void field_attack(void)
{
    if (atk_t) return;
    atk_t = 9; atk_hit = 0;
    nwpath = iwpath = wsub = 0; kstep = 0;
    se_cur();
}
/* 매 25ms */
static void sym_frame(void)
{
    int i;
    if (sym_grace > 0) sym_grace--;
    if (atk_t) {
        atk_t--;
        if (!atk_hit && atk_t <= 6) {                 /* 휘두른 칼끝: 앞쪽 가까운 적 */
            int fx = DVX[pdir >= 1 && pdir <= 8 ? pdir : 2] * 6, fy = DVY[pdir >= 1 && pdir <= 8 ? pdir : 2] * 6;
            for (i = 0; i < nsym; i++) {
                int dx = sym[i].x - (px_ + fx), dy = sym[i].y - (py_ + fy);
                if (sym[i].st == 3 || sym[i].st == 2) continue;
                if (dx * dx + dy * dy < 30 * 30) { atk_hit = 1; sym[i].st = 2; sym[i].t = 0; sym[i].wait = 10; se_ok(); break; }
            }
        }
    }
    if (wp_sym >= 0 && wp_sym < nsym && sym[wp_sym].st != 3 && iwpath < nwpath && sym_d2(wp_sym) < 36 * 36) {
        nwpath = iwpath = 0; held_dir = 0; face_to(sym[wp_sym].x - px_, sym[wp_sym].y - py_); field_attack(); wp_sym = -1;
    }
    for (i = 0; i < nsym; i++) {
        Sym *m = &sym[i];
        int d2, sp = 1, dir = 0;
        if (m->st == 3) continue;
        m->t++;
        if (m->st == 2) {                             /* 맞고 휘청: 잠깐 뒤 전투 (선제) */
            if (--m->wait <= 0 && mode == M_FIELD && !nstk && !waiting) { m->st = 0; sym_battle(i, 1); return; }
            continue;
        }
        if (m->look > 0) m->look--;
        d2 = sym_d2(i);
        if (m->wait > 0) { m->wait--; }
        if (d2 < 90 * 90 && !air) {                  /* 가까우면 쫓아옴 */
            int dx = px_ - m->x, dy = py_ - m->y, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            if (m->st != 1) { m->st = 1; m->look = 24; m->wait = 12; }   /* 알아챔: 잠깐 멈추고 ! */
            if (m->wait <= 0) {
                if (ax > ay * 2) dir = dx < 0 ? 3 : 4;
                else if (ay > ax * 2) dir = dy < 0 ? 1 : 2;
                else dir = dy < 0 ? (dx < 0 ? 5 : 7) : (dx < 0 ? 8 : 6);
                sp = 2;
            }
        } else {
            if (m->st == 1) { m->st = 0; m->wait = 30; }
            if (m->wait <= 0) {
                int hx = m->hx - m->x, hy = m->hy - m->y;
                if (hx * hx + hy * hy > 80 * 80) {     /* 집에서 너무 멀면 돌아감 */
                    int ax = hx < 0 ? -hx : hx, ay = hy < 0 ? -hy : hy;
                    m->dir = ax > ay ? (hx < 0 ? 3 : 4) : (hy < 0 ? 1 : 2);
                }
                dir = m->dir;
                if ((m->t % 60) == 0) { if (rnd(3) == 0) m->wait = 20 + rnd(30); else m->dir = 1 + rnd(8); }
            }
        }
        if (dir && (m->t & 1) == 0) {
            int k, nx, ny;
            for (k = 0; k < sp; k++) {
                nx = m->x + DVX[dir] / (dir >= 5 ? 2 : 3) * 2 / 1; ny = m->y + DVY[dir] / (dir >= 5 ? 2 : 3) * 2 / 1;
                if (walkable(nx, ny)) { m->x = nx; m->y = ny; m->dir = dir; }
                else { m->dir = 1 + rnd(8); m->wait = 6; break; }
            }
        }
        if (mode == M_FIELD && !nstk && !waiting && !air && !sym_grace && sym_d2(i) < 13 * 13) {   /* 닿음 */
            sym_battle(i, sym_behind(i) ? 2 : 0);
            return;
        }
    }
}
static void field_enter(int d)
{
#ifdef RPGDBG
    static int warped; int wx = -1, wy = -1;
    if (!warped && getenv("NVFIELD")) { int wd = 0; if (sscanf(getenv("NVFIELD"), "%d,%d,%d", &wd, &wx, &wy) >= 1 && wd == d) warped = 1; else wx = -1; }
#endif
    if (d <= 0 || d >= MAXDUN) return;
    cur_dun = d; cur_node_id = 0;
    load_field(d);
    if (nfnode) { px_ = fnode[0].x; py_ = fnode[0].y; cur_node_id = fnode[0].id; }
    else { px_ = fw / 2; py_ = fh / 2; }
#ifdef RPGDBG
    if (wx >= 0) { px_ = wx; py_ = wy; }
#endif
    air = 0; ajv = 0; az = 0; kdir = kstep = kmask = 0; nwpath = iwpath = wsub = 0;
    if (fhg) { int g = hat(px_, py_); az = (g == -999 ? 0 : g) * 16; }
    camz = az;
    pdir = 2; pstep = 0; enc_left = 120 + rnd(120);
    sym_spawn();
    field_menu = 0;
    set_mode(M_FIELD);
    play_bgm_name(L"BGM006");
    fsay(dun[d].name);
    push_scan(2011, 0, 0, 0);
    run_rules();
}
static void field_leave(void)
{
    int i;
    for (i = 0; i < S.nparty; i++) { Member *m = &S.mem[S.party[i]]; m->hp = m->mhp; m->sp = m->msp; }   /* 마을로 돌아오면 회복 */
    cur_dun = 0;
    free(fmask); fmask = NULL;
    world_enter();
}
static int is_goal(int kind) { return kind == 8 || ((kind == 9 || kind == 10) && !(kind == 9 ? dun[cur_dun].sym : dun[cur_dun].boss)); }
static int goal_dun(void) { return cur_dun > 0 && !R.dclear[cur_dun] && !dun[cur_dun].boss && !dun[cur_dun].sym; }
static void give_put(int id)
{
    wchar_t buf[48], *it[3], msg[64];
    int n, i;
#ifdef RPGDBG
    fprintf(stderr, "PUT %d at %d,%d\n", id, px_, py_);
#endif
    R.putgot[id] = 1;
    last_put = id;
    if (is_goal(put[id].kind)) {     /* 목적지: 던전 클리어 */
        fsay(L"목적지에 도착했다! (던전 클리어)");
        se_ok();
        { int c0 = R.dcont[cur_dun] ? R.dcont[cur_dun] : R.cont; share_add(c0, R.dclear[cur_dun] ? 3 : 6, 1); }
        if (R.dclear[cur_dun] < 250) R.dclear[cur_dun]++;
        push_scan(2032, 2099, 0, 0);
        run_rules();
        return;
    }
    w_cpy(buf, put[id].items, 48);
    n = w_split(buf, ';', it, 3);
    msg[0] = 0;
    for (i = 0; i < n; i++) {
        wchar_t *f[3];
        if (w_split(it[i], ':', f, 3) == 3) {
            int g = w_atoi(f[0]), c = w_atoi(f[2]);
            if (g >= 0 && g < 1200) R.goods[g] += (short)c;
            else if (g >= 8000 && g < 8000 + 200) R.goods[1000 + (g - 8000) % 200] += (short)c;
            if (!msg[0]) w_fmt(msg, 64, L"%s x%d 을(를) 손에 넣었다!", f[1], c);
            if (g == 9001) { int k = find_item(L"네프비탄"); if (k >= 0) inv_add(k, c / 5 > 0 ? c / 5 : 1); }
        }
    }
    if (!msg[0]) w_cpy(msg, L"아무것도 없었다", 64);
    josa_fix(msg);
    fsay(msg);
    se_ok();
    push_scan(2032, 0, 0, 0);
    run_rules();
}
static void field_check(void)
{
    int i;
    for (i = 0; i < nfput; i++) {
        int id = fput[i].id, dx = fput[i].x - px_, dy = fput[i].y - py_, b;
        if ((fput[i].kind != 9 && fput[i].kind != 10) || id <= 0 || id >= MAXPUT || R.putgot[id]) continue;
        b = fput[i].kind == 9 ? dun[cur_dun].sym : dun[cur_dun].boss;
        if (b <= 0 || dx * dx + dy * dy >= 16 * 16) continue;
        sym_put = id; last_put = id;
        fsay(fput[i].kind == 10 ? L"강한 기척이 느껴진다…!" : L"몬스터가 길을 막고 있다!");
        start_battle(b, 1);
        return;
    }
    for (i = 0; i < nfnode; i++) {
        int dx = fnode[i].x - px_, dy = fnode[i].y - py_;
        if (dx * dx + dy * dy < 16 * 16 && fnode[i].id != cur_node_id) {
            cur_node_id = fnode[i].id;
#ifdef RPGDBG
            fprintf(stderr, "NODE %d dun%d\n", cur_node_id, cur_dun);
#endif
            push_scan(2012, 0, 0, 0);
            run_rules();
            return;
        }
    }
}
/* 보스가 없는 던전만 목적지(8번 지점)로 클리어 */
static int near_put(void)
{
    int i;
    for (i = 0; i < nfput; i++) {
        int id = fput[i].id, dx = fput[i].x - px_, dy = fput[i].y - py_;
        if (id <= 0 || id >= MAXPUT || R.putgot[id] || (fput[i].kind != 1 && fput[i].kind != 2 && !is_goal(fput[i].kind)) || (is_goal(fput[i].kind) && !goal_dun())) continue;
        if (dx * dx + dy * dy < 14 * 14) return id;
    }
    return 0;
}
static int at_exit(void)
{
    int dx, dy;
    if (!nfnode) return 1;
    dx = fnode[0].x - px_; dy = fnode[0].y - py_;
    return dx * dx + dy * dy < 20 * 20;
}
/* 누른 키(화면 방향) -> 지도 방향. 쿼터뷰에서는 화면에서 보이는 방향 그대로 걸음 */
static int mask_dir(int m)
{
    int u = m & 1, d = (m >> 1) & 1, l = (m >> 2) & 1, r = (m >> 3) & 1;
    if (u && d) u = d = 0;
    if (l && r) l = r = 0;
    if (!fiso) return u ? (l ? 5 : r ? 7 : 1) : d ? (l ? 8 : r ? 6 : 2) : l ? 3 : r ? 4 : 0;
    if (u) return l ? 3 : r ? 1 : 5;
    if (d) return l ? 2 : r ? 4 : 6;
    return l ? 8 : r ? 7 : 0;
}
void rpg_keyup(int k)
{
    int b = k == K_UP ? 1 : k == K_DOWN ? 2 : k == K_LEFT ? 4 : k == K_RIGHT ? 8 : 0;
    kmask &= ~b;
    kdir = mask_dir(kmask);
}
static void field_step(int dx, int dy)
{
    int nx = px_ + dx, ny = py_ + dy, moved = 0;
    if (walkable(nx, ny)) { px_ = nx; py_ = ny; moved = 1; }
    else if (dx && walkable(px_ + dx, py_)) { px_ += dx; moved = 1; }
    else if (dy && walkable(px_, py_ + dy)) { py_ += dy; moved = 1; }
    else {                           /* 좁은 통로 입구: 옆으로 조금 비켜서 들어가기 */
        int o, sgn;
        for (o = 1; o <= 7 && !moved; o++) for (sgn = -1; sgn <= 1 && !moved; sgn += 2) {
            int ox = dy ? o * sgn : 0, oy = dx ? o * sgn : 0;
            if (walkable(px_ + ox, py_ + oy) && walkable(px_ + ox + dx, py_ + oy + dy)) { px_ += ox + dx; py_ += oy + dy; moved = 1; }
        }
    }
    if (!moved) return;
    if (fhg && !air) { int g = hat(px_, py_); if (g != -999) { if (g * 16 < az - STEPH * 16) { air = 1; ajv = 0; } else az = g * 16; } }
    pstep++;
    field_check();                   /* 지점 이벤트를 먼저 (조우 전투에 가려 놓치지 않게) */
    if (mode != M_FIELD || nstk) return;
#ifdef RPGDBG
    if (getenv("NVNOENC")) return;
#endif
    if (dun[cur_dun].rnd > 0 && !nsym) {
        enc_acc += (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
        while (enc_acc >= 6) { enc_acc -= 6; enc_left -= 3; }
        if (enc_left <= 0) { enc_left = 140 + rnd(160); start_battle(dun[cur_dun].rnd, 0); return; }
    }
}
static const wchar_t *fmenu_items[] = { L"계속 탐색", L"파티", L"던전에서 나가기" };
static void fkey(int k)
{
    if (k != K_OK) nwpath = iwpath = wsub = 0;
    if (k == K_SOFTR) k = K_OK;
    if (k == K_SOFTL || k == K_MENU) { if (!field_menu) { field_menu = 1; fmsel = 0; se_ok(); return; } k = K_BACK; }
    if (field_menu) {
        if (k == K_UP) { fmsel = (fmsel + 2) % 3; se_cur(); }
        else if (k == K_DOWN) { fmsel = (fmsel + 1) % 3; se_cur(); }
        else if (k == K_BACK) { field_menu = 0; se_cancel(); }
        else if (k == K_OK) {
            se_ok();
            field_menu = 0;
            if (fmsel == 1) ui_open_menu(M_FIELD);
            else if (fmsel == 2) field_leave();
        }
        return;
    }
    switch (k) {
    case K_UP: case K_DOWN: case K_LEFT: case K_RIGHT: {
        int b = k == K_UP ? 1 : k == K_DOWN ? 2 : k == K_LEFT ? 4 : 8, d;
        if (key_held_src) { kmask |= b; kdir = mask_dir(kmask); if (kdir) pdir = kdir; }   /* 누르고 있는 동안 계속 걸음 */
        else { d = mask_dir(b); kdir = 0; kstep = 4; held_dir = d; pdir = d; }           /* 한 번 누름: 두 칸 */
        break;
    }
    case K_SQR: start_jump(); break;            /* □ 점프 */
    case K_OK: {
        int id = near_put(), j, bj = -1, bd = 46 * 46;
        for (j = 0; j < nsym; j++) if (sym[j].st != 3 && sym_d2(j) < bd) { bd = sym_d2(j); bj = j; }
        if (bj >= 0) { face_to(sym[bj].x - px_, sym[bj].y - py_); field_attack(); break; }   /* 적이 가까우면 공격이 먼저 */
        if (id) give_put(id);
        else if (at_exit()) { field_menu = 1; fmsel = 0; }
        else if (nsym) field_attack();      /* 아무것도 없으면 공격 */
        else start_jump();
        break;
    }
    }
}
/* 쿼터뷰 지도: 지도(마스크) 좌표 -> 쿼터뷰 그림 좌표 */
/* 쿼터뷰 던전은 1.5배로 확대해서 보여줌 (검은 빈 곳이 덜 보이게) */
#define ZN 3
#define ZD 2
static int lcx, lcy;                         /* 마지막 그린 화면 위치 (터치 좌표 계산용) */
static int FX(int x, int y);
static int FY(int x, int y);
static int ZX(int x, int y) { return fiso ? FX(x, y) * ZN / ZD : x; }
static int ZY(int x, int y) { return fiso ? FY(x, y) * ZN / ZD : y; }
/* 높이 h(단위x16)만큼 화면에서 올라가는 양 */
static int HX(int h16) { return (int)((long long)iey_x * h16 / 16 * ZN / ZD / 4096); }
static int HY(int h16) { return (int)((long long)iey_y * h16 / 16 * ZN / ZD / 4096); }
static int ghat(int x, int y) { int g = hat(x, y); return g == -999 ? 0 : g * 16; }
static int FX(int x, int y) { return fiso ? (int)(((long long)ia * x + (long long)ib * y) / 4096 + ic / 16) : x; }
static int FY(int x, int y) { return fiso ? (int)(((long long)idd * x + (long long)ie * y) / 4096 + iff / 16) : y; }
static int bg_cx, bg_cy;
/* 격자 전투: 화면 (x,y) 자리가 던전에서 설 수 있는 바닥인가 (지도가 없으면 1) */
int rpg_bg_floor(int sy, int x, int y)
{
    double a, b, c, d, det, fx, fy;
    int mx, my, h;
    if (!rpg_on || !fiso || !fmapname[0]) return 1;
    bg_cx = ZX(px_, py_) + HX(az) - GW / 2; bg_cy = ZY(px_, py_) + HY(az) - sy;
    a = ia / 4096.0; b = ib / 4096.0; c = idd / 4096.0; d = ie / 4096.0; det = a * d - b * c;
    if (det == 0) return 1;
    for (h = 30; h >= -30; h--) {
        fx = (double)(x + bg_cx - HX(h * 16)) * ZD / ZN - ic / 16.0; fy = (double)(y + bg_cy - HY(h * 16)) * ZD / ZN - iff / 16.0;
        mx = (int)((d * fx - b * fy) / det); my = (int)((-c * fx + a * fy) / det);
        if (!fhg) return flat_ok(mx, my);
        { int g = hat(mx, my); if (g != -999 && g >= h - 1 && g <= h + 1 && flat_ok(mx, my)) return 1; }
    }
    return 0;
}
/* 격자 전투 바탕: 지금 던전의 쿼터뷰 지도를 주인공이 (GW/2, sy) 에 오게 그림. 그렸으면 1 */
int rpg_field_bg(int sy)
{
    wchar_t isonm[24];
    Img *m;
    int cx, cy;
    if (!rpg_on || !fiso || !fmapname[0]) return 0;
    w_cpy(isonm, fmapname, 20); w_cat(isonm, L"_iso", 24);
    m = img_get(L"rpg\\map", isonm, FIT_NONE, 0, 0);
    if (!m) return 0;
    cx = ZX(px_, py_) + HX(az) - GW / 2; cy = ZY(px_, py_) + HY(az) - sy;
    bg_cx = cx; bg_cy = cy;
    fill(0, 0, GW, GH, RGB565(6, 6, 12));
    img_draw_zoom(m, cx, cy, ZN, ZD);
    return 1;
}

static void face_to(int dx, int dy)
{
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (ax > ay * 2) pdir = dx < 0 ? 3 : 4;
    else if (ay > ax * 2) pdir = dy < 0 ? 1 : 2;
    else pdir = dy < 0 ? (dx < 0 ? 5 : 7) : (dx < 0 ? 8 : 6);
}
/* pass 0: 주인공보다 뒤(화면 위쪽), 1: 앞 */
static void sym_draw(int cx, int cy, int pass, int hy)
{
    int i;
    for (i = 0; i < nsym; i++) {
        Sym *m = &sym[i];
        int g = ghat(m->x, m->y), x = ZX(m->x, m->y) + HX(g) - cx, y = ZY(m->x, m->y) + HY(g) - cy, k;
        if (m->st == 3) continue;
        if ((y > hy) != pass) continue;
        if (x < -60 || x > GW + 60 || y < -20 || y > GH + 80) continue;
        if (m->wait > 60 && (ftick & 2)) continue;                 /* 도망친 뒤: 깜빡임 (잠깐 안 붙음) */
        for (k = -2; k <= 2; k++) { int rr = 11 * (k == 0 ? 6 : k == 1 || k == -1 ? 5 : 3) / 6; blend(x - rr, y + 3 + k, rr * 2 + 1, 1, C_BLACK, 110); }
        if (m->spr >= 0) {
            SprSet *ss = &sym_ss[m->spr];
            int ai = spr_find(ss, m->st == 2 ? L"피격" : L"대기"), fr;
            if (ai < 0) ai = 0;
            fr = spr_frame_at(ss, ai, m->t, NULL);
            spr_draw_s(ss, ai, fr, x + (m->st == 2 ? ((ftick & 2) ? 2 : -2) : 0), y + 4, 120, 256,
                       ZX(m->x + DVX[m->dir], m->y + DVY[m->dir]) > ZX(m->x, m->y), m->st == 2 && (ftick & 2) ? C_WHITE : 0, 0);
        } else {
            fill(x - 8, y - 18, 17, 18, RGB565(150, 40, 60)); box(x - 8, y - 18, 17, 18, C_WHITE);
        }
        if (m->look > 0 && m->st == 1) {                          /* 알아챔 ! */
            int ty = y - 52 - (m->look > 18 ? (m->look - 18) * 2 : 0);
            fill(x - 5, ty - 2, 11, 19, C_RED); box(x - 5, ty - 2, 11, 19, C_WHITE);
            fill(x - 1, ty + 1, 3, 9, C_WHITE); fill(x - 1, ty + 12, 3, 3, C_WHITE);
        }
    }
}
/* 휘두르는 칼 자국 */
static void slash_draw(int x, int y)
{
    int pd = pdir >= 1 && pdir <= 8 ? pdir : 2, k, ph = 9 - atk_t;
    int fx = ZX(px_ + DVX[pd] * 8, py_ + DVY[pd] * 8) - ZX(px_, py_), fy = ZY(px_ + DVX[pd] * 8, py_ + DVY[pd] * 8) - ZY(px_, py_);
    int ox = x + fx, oy = y - 16 + fy;
    if (ph < 1 || ph > 7) return;
    for (k = 0; k < 7; k++) {
        int a = (ph - 1) * 2 + k - 3, sx, sy;
        if (a < 0 || a > 12) continue;
        sx = ox + (fx >= 0 ? 1 : -1) * (12 - a) * 2 - (fx >= 0 ? 12 : -12);
        sy = oy - 14 + a * 3;
        blend(sx - 3, sy - 1, 7, 3, k == 3 ? C_WHITE : RGB565(150, 220, 255), 200 - iabs_(k - 3) * 40);
    }
}
static void frender(void)
{
    wchar_t isonm[24];
    Img *m;
    int cx = ZX(px_, py_) + HX(camz) - GW / 2, cy = ZY(px_, py_) + HY(camz) - (GH - 30) / 2, i;
    if (fiso) { w_cpy(isonm, fmapname, 20); w_cat(isonm, L"_iso", 24); m = img_get(L"rpg\\map", isonm, FIT_NONE, 0, 0); }
    else m = img_get(L"rpg\\map", fmapname, FIT_NONE, 0, 0);
    wchar_t t[64];
    fill(0, 0, GW, GH, RGB565(6, 6, 12));
    if (m) {
        int mw = fiso ? m->w * ZN / ZD : m->w, mh = fiso ? m->h * ZN / ZD : m->h;
        if (cx > mw - GW) cx = mw - GW;
        if (cy > mh - GH) cy = mh - GH;
        if (cx < 0) cx = mw < GW ? (mw - GW) / 2 : 0;
        if (cy < 0) cy = mh < GH ? (mh - GH) / 2 : 0;
        if (fiso) img_draw_zoom(m, cx, cy, ZN, ZD);
        else img_draw_sub(m, cx > 0 ? cx : 0, cy > 0 ? cy : 0, GW, GH, cx < 0 ? -cx : 0, cy < 0 ? -cy : 0, 256, 0, 0, 0);
    }
    /* 보물·채집 */
    for (i = 0; i < nfput; i++) {
        int id = fput[i].id, x = ZX(fput[i].x, fput[i].y) + HX(ghat(fput[i].x, fput[i].y)) - cx, y = ZY(fput[i].x, fput[i].y) + HY(ghat(fput[i].x, fput[i].y)) - cy;
        if (id <= 0 || id >= MAXPUT || R.putgot[id] || (fput[i].kind != 1 && fput[i].kind != 2)) continue;
        if (fput[i].kind == 1) { fill(x - 6, y - 5, 13, 10, RGB565(170, 110, 40)); box(x - 6, y - 5, 13, 10, C_YEL); fill(x - 1, y - 2, 3, 3, C_YEL); }
        else if ((ftick >> 2) & 1) { fill(x - 1, y - 5, 3, 11, C_WHITE); fill(x - 5, y - 1, 11, 3, C_WHITE); }
        else fill(x - 2, y - 2, 5, 5, RGB565(180, 255, 255));
    }
    /* 목적지 (던전 클리어 지점) */
    for (i = 0; i < nfput; i++) {
        int id = fput[i].id, x = ZX(fput[i].x, fput[i].y) + HX(ghat(fput[i].x, fput[i].y)) - cx, y = ZY(fput[i].x, fput[i].y) + HY(ghat(fput[i].x, fput[i].y)) - cy, r = 6 + ((ftick >> 2) & 3);
        if (!is_goal(fput[i].kind) || id <= 0 || id >= MAXPUT || R.putgot[id] || !goal_dun()) continue;
        blend(x - r, y - r, r * 2 + 1, r * 2 + 1, RGB565(80, 160, 255), 120);
        fill(x - 1, y - 6, 3, 13, RGB565(200, 230, 255)); fill(x - 6, y - 1, 13, 3, RGB565(200, 230, 255));
    }
    /* 심볼 적 / 보스 */
    for (i = 0; i < nfput; i++) {
        int id = fput[i].id, x = ZX(fput[i].x, fput[i].y) + HX(ghat(fput[i].x, fput[i].y)) - cx, y = ZY(fput[i].x, fput[i].y) + HY(ghat(fput[i].x, fput[i].y)) - cy, r, b;
        if ((fput[i].kind != 9 && fput[i].kind != 10) || id <= 0 || id >= MAXPUT || R.putgot[id]) continue;
        b = fput[i].kind == 9 ? dun[cur_dun].sym : dun[cur_dun].boss;
        if (b <= 0) continue;
        r = 7 + ((ftick >> 2) & 3);
        blend(x - r, y - r, r * 2 + 1, r * 2 + 1, RGB565(255, 40, 40), 110);
        fill(x - 4, y - 4, 9, 9, RGB565(200, 20, 40)); box(x - 4, y - 4, 9, 9, C_WHITE);
        fill(x, y - 2, 1, 3, C_WHITE); fill(x, y + 2, 1, 1, C_WHITE);
    }
    /* 출구 */
    if (nfnode) { int x = ZX(fnode[0].x, fnode[0].y) + HX(ghat(fnode[0].x, fnode[0].y)) - cx, y = ZY(fnode[0].x, fnode[0].y) + HY(ghat(fnode[0].x, fnode[0].y)) - cy; box(x - 10, y - 10, 21, 21, ((ftick >> 3) & 1) ? C_GREEN : RGB565(40, 140, 60)); }
    {   int hy0 = ZY(px_, py_) + HY(az) - cy; sym_draw(cx, cy, 0, hy0); }
    /* 주인공 */
    {
        SprSet *ss = NULL;
        static SprSet fs;
        static int fs_loaded;
        int x = ZX(px_, py_) + HX(az) - cx, y = ZY(px_, py_) + HY(az) - cy;
        if (fhg) {                       /* 발밑 그림자 (점프하면 떨어져 보임) */
            int g = ghat(px_, py_), sx = ZX(px_, py_) + HX(g) - cx, sy = ZY(px_, py_) + HY(g) - cy + 3, r = air ? 8 - (az - g) / 64 : 10, k;
            if (r < 4) r = 4;
            for (k = -2; k <= 2; k++) { int rr = r * (k == 0 ? 6 : k == 1 || k == -1 ? 5 : 3) / 6; blend(sx - rr, sy + k, rr * 2 + 1, 1, C_BLACK, 120); }
        }
        if (!fs_loaded) { fs_loaded = spr_load(&fs, L"필드") ? 1 : -1; }
        if (fs_loaded > 0) ss = &fs;
        if (ss) {
            /* 쿼터뷰: 1 오른쪽 위(위) 2 왼쪽 아래(아래) 3 왼쪽 위(왼쪽) 4 오른쪽 아래(오른쪽) 5 화면 위(북) 6 아래(남) 7 오른쪽(동) 8 왼쪽(서) */
            static const wchar_t *an[] = { L"아래", L"위", L"아래", L"왼쪽", L"오른쪽", L"북", L"남", L"동", L"서" };
            static const wchar_t *an2[] = { L"아래", L"위", L"아래", L"왼쪽", L"오른쪽", L"위", L"아래", L"오른쪽", L"왼쪽" };
            static const wchar_t *aj[] = { L"점프아래", L"점프위", L"점프아래", L"점프왼쪽", L"점프오른쪽", L"점프북", L"점프남", L"점프동", L"점프서" };
            int pd = pdir >= 0 && pdir <= 8 ? pdir : 2;
            int ai = air ? spr_find(ss, aj[pd]) : -1, jmp = ai >= 0;
            if (ai < 0) ai = spr_find(ss, an[pd]);
            if (ai < 0) ai = spr_find(ss, an2[pd]);
            if (ai < 0) ai = 0;
            { int n = ss->an[ai].n, fr = 0;          /* 0번 = 서 있기, 걸을 때는 1번부터 돎 */
              if (jmp) { int ph = (JUMPV - ajv) * n / (2 * JUMPV + 1); fr = ph < 0 ? 0 : ph >= n ? n - 1 : ph; }   /* 오르다 내려오는 동안 순서대로 */
              else if (air && n >= 5) fr = ajv > 0 ? 3 : 7 < n ? 7 : n - 1;   /* 공중: 다리를 벌린 걸음 그림 */
              else if (atk_t) fr = n >= 3 ? 2 : 0;
              else if (held_dir) fr = n >= 3 ? 1 + (pstep / 4) % (n - 1) : (pstep / 4) % n;
              spr_draw(ss, ai, fr, x, y + 4, fiso ? 256 * ZN / ZD : 256, 0, 0, 0); }
        } else {
            fill(x - 5, y - 12, 11, 14, RGB565(200, 140, 255)); fill(x - 4, y - 18, 9, 7, RGB565(255, 220, 200));
            box(x - 5, y - 12, 11, 14, C_WHITE);
        }
    }
    {   int hx0 = ZX(px_, py_) + HX(az) - cx, hy0 = ZY(px_, py_) + HY(az) - cy;
        sym_draw(cx, cy, 1, hy0);
        if (atk_t) slash_draw(hx0, hy0);
    }
    lcx = cx; lcy = cy;
    /* 위: 던전 이름 */
    blend(0, 0, GW, 20, C_BLACK, 150);
    text(6, 3, dun[cur_dun].name, C_WHITE, T_SHADOW);
    if (near_put()) text(GW - 6, 3, L"확인: 조사", C_YEL, T_RIGHT | T_SHADOW);
    else if (at_exit()) text(GW - 6, 3, L"확인: 나가기", C_GREEN, T_RIGHT | T_SHADOW);
    else if (nsym) text(GW - 6, 3, L"○ 공격  □ 점프", RGB565(200, 210, 230), T_RIGHT | T_SHADOW);
    if (fmsg_t) { win(10, GH - 40, GW - 20, 30); text(GW / 2, GH - 33, fmsg, C_WHITE, T_CENTER | T_MID | T_SHADOW); }
    if (field_menu) {
        win(GW - 150, 40, 140, 3 * 22 + 12);
        for (i = 0; i < 3; i++) {
            int y = 48 + i * 22;
            if (i == fmsel) { win_sel(GW - 146, y - 2, 132, 20); cursor(GW - 144, y + 2, C_WHITE); }
            text(GW - 128, y, fmenu_items[i], C_WHITE, T_MID | T_SHADOW);
        }
    }
    (void)t;
}

/* ---------- 바깥에서 부르는 것 ---------- */
void rpg_new_game(void)
{
    if (!rpg_load()) return;
    memset(&R, 0, sizeof(R));
    R.magic = RMAGIC; R.cont = 1;
    rpg_on = 1; cur_dun = 0; nstk = 0; waiting = 0; pend_move = -1;
    push_scan(101, 0, 0, 0);
    run_rules();
}
void rpg_key(int k) { if (mode == M_WORLD) wkey(k); else if (mode == M_FIELD) fkey(k); }
/* ---------- 터치로 이동: 누른 곳까지 길 찾아 걸어감 ---------- */
static signed char wpath[600];
static int wp_tx, wp_ty, wp_act;
static u8 wjump[600];
static void path_to(int tx, int ty)
{
    enum { N = 160 };
    static int pr[N * N], q[N * N]; static u8 seen[N * N], jf[N * N]; static signed char hh[N * N];
    int qh = 0, qt = 0, ox = px_ - 6 * (N / 2), oy = py_ - 6 * (N / 2), s0 = (N / 2) * N + N / 2, best = s0, bd, i, n;
    memset(seen, 0, sizeof seen);
    bd = (px_ - tx) * (px_ - tx) + (py_ - ty) * (py_ - ty);
    seen[s0] = 1; pr[s0] = -1; q[qt++] = s0; hh[s0] = (signed char)(fhg ? ghat(px_, py_) / 16 : 0); jf[s0] = 0;
    while (qh < qt) {
        int c = q[qh++], cx = c % N, cy = c / N, d;
        int wx = ox + cx * 6, wy = oy + cy * 6, dd = (wx - tx) * (wx - tx) + (wy - ty) * (wy - ty);
        if (dd < bd) { bd = dd; best = c; }
        if (dd < 20) break;
        for (d = 1; d <= 8; d++) {
            int nx = cx + PX6[d] / 6, ny = cy + PY6[d] / 6, k, g, j = 0;
            if (nx < 0 || ny < 0 || nx >= N || ny >= N) continue;
            k = ny * N + nx;
            if (seen[k] || !flat_ok(ox + nx * 6, oy + ny * 6)) continue;
            if (d >= 5 && (!flat_ok(ox + nx * 6, oy + cy * 6) || !flat_ok(ox + cx * 6, oy + ny * 6))) continue;   /* 모서리 자르지 않기 */
            if (fhg) {
                g = hat(ox + nx * 6, oy + ny * 6);
                if (g == -999) continue;
                if (g > hh[c] + JUMPH) continue;        /* 점프로도 못 오름 */
                if (g > hh[c] + STEPH) j = 1;           /* 점프해야 오름 */
                hh[k] = (signed char)g;
            }
            seen[k] = 1; pr[k] = c; jf[k] = (u8)j; q[qt++] = k;
        }
    }
    n = 0;
    for (i = best; i != s0 && pr[i] >= 0 && n < 600; i = pr[i]) {
        int p2 = pr[i], ddx = i % N - p2 % N, ddy = i / N - p2 / N, d;
        for (d = 1; d <= 8; d++) if (PX6[d] / 6 == ddx && PY6[d] / 6 == ddy) break;
        wpath[n] = (signed char)d;
        wjump[n] = jf[i];
        n++;
    }
    for (i = 0; i < n / 2; i++) { signed char t = wpath[i]; u8 u = wjump[i]; wpath[i] = wpath[n - 1 - i]; wjump[i] = wjump[n - 1 - i]; wpath[n - 1 - i] = t; wjump[n - 1 - i] = u; }
    nwpath = n; iwpath = 0; wsub = 0;
}
static void path_tick(void)
{
    int d;
    if (iwpath >= nwpath) return;
#ifdef RPGDBG
    { static int c; if (getenv("NVPDBG") && cur_dun == atoi(getenv("NVPDBG")) && c++ < 400) fprintf(stderr, "PT %d/%d d%d j%d sub%d pos %d,%d az %d air %d menu %d fmsg %d g %d\n", iwpath, nwpath, wpath[iwpath], wjump[iwpath], wsub, px_, py_, az, air, field_menu, fmsg_t, hat(px_ + PX6[wpath[iwpath]], py_ + PY6[wpath[iwpath]])); }
#endif
    if (field_menu || fmsg_t > 20) return;
    d = wpath[iwpath];
    if (wjump[iwpath] && fhg && !wsub) {        /* 턱: 점프해서 충분히 오른 뒤 한 걸음 */
        int nx = px_ + PX6[d], ny = py_ + PY6[d], g = hat(nx, ny);
        if (!air) { start_jump(); held_dir = d; pdir = d; return; }
        if (g != -999 && az < g * 16 - 2 * 16) return;
    }
    held_dir = d; pdir = d;
    {
        int ox = px_, oy = py_;
        field_step(PX6[d] / 2, PY6[d] / 2);   /* 한 칸(6)을 두 번에 나눠 부드럽게 */
        if (px_ == ox && py_ == oy && mode == M_FIELD && !wsub && walkable(px_ + PX6[d], py_ + PY6[d])) {
            /* 대각선 반 걸음이 벽 모서리에 걸림: 길찾기가 확인한 다음 칸으로 바로 */
            field_step(PX6[d], PY6[d]);
            if (px_ != ox || py_ != oy) wsub = 1;
        }
        if (px_ == ox && py_ == oy && mode == M_FIELD) { nwpath = iwpath = wsub = 0; held_dir = 0; return; }   /* 막힘 */
    }
    if (mode != M_FIELD) { nwpath = iwpath = wsub = 0; held_dir = 0; return; }
    if (++wsub < 2) return;
    wsub = 0;
    iwpath++;
    if (iwpath >= nwpath) {
        held_dir = 0;
        if (wp_act && (near_put() || at_exit())) fkey(K_OK);
    }
}
/* 화면 좌표 -> 지도(마스크) 좌표 */
static void scr2map0(int x, int y, int *mx, int *my)
{
    if (!fiso) { *mx = x + lcx; *my = y + lcy; return; }
    {
        double sx = (double)(x + lcx) * ZD / ZN - ic / 16.0, sy = (double)(y + lcy) * ZD / ZN - iff / 16.0;
        double a = ia / 4096.0, b = ib / 4096.0, c = idd / 4096.0, d = ie / 4096.0, det = a * d - b * c;
        if (det == 0) { *mx = px_; *my = py_; return; }
        *mx = (int)((d * sx - b * sy) / det); *my = (int)((-c * sx + a * sy) / det);
    }
}
/* 화면 좌표 -> 지도 좌표. 높은 곳이 앞에 보이므로 높은 높이부터 맞춰 봄 */
static void scr2map(int x, int y, int *mx, int *my)
{
    int h;
    if (fiso && fhg && (iey_x || iey_y)) {
        for (h = 60; h >= -60; h--) {
            int ax, ay, g;
            scr2map0(x - HX(h * 16), y - HY(h * 16), &ax, &ay);
            g = hat(ax, ay);
            if (g != -999 && g >= h - 1 && g <= h + 1) { *mx = ax; *my = ay; return; }
        }
    }
    scr2map0(x, y, mx, my);
}
void rpg_tap(int x, int y)
{
    if (mode == M_WORLD) {
        if (wm == WM_TOP) {                    /* 그린 자리와 같게: 첫 줄 y = (스킨 72 : 48) - 2 */
            int top = (ui_skin() ? 72 : 48) - 2;
            if (x < 150 && y >= top - 4 && y < top + NWTOP * 20 + 4) { int i = (y - top) / 20; if (i < 0) i = 0; if (i >= NWTOP) i = NWTOP - 1; if (i == wsel) wkey(K_OK); else { wsel = i; se_cur(); } }
        }
        else if (wm == WM_INFOVIEW) wkey(K_OK);
        else if (y >= 64 && y < 64 + 9 * 22) { int i = wtop + (y - 64) / 22; if (i < nwlist) { if (i == wsel) wkey(K_OK); else { wsel = i; se_cur(); } } }
        else if (y < 40) wkey(K_BACK);
    } else if (mode == M_FIELD) {
        int mx, my, pxs = ZX(px_, py_) + HX(az) - lcx, pys = ZY(px_, py_) + HY(az) - lcy, i;
        if (field_menu) { if (y >= 46 && y < 46 + 66 && x > GW - 150) { fmsel = (y - 46) / 22; fkey(K_OK); } else fkey(K_BACK); return; }
        if (fmsg_t) { fmsg_t = 0; return; }
        if (y < 22) { fkey(K_MENU); return; }                 /* 위 띠: 메뉴 */
        /* 주인공을 누르면 조사/나가기 */
        if ((x - pxs) * (x - pxs) + (y - pys + 16) * (y - pys + 16) < 22 * 22) { nwpath = 0; fkey(K_OK); return; }
        /* 적을 누르면: 가까우면 그쪽으로 공격, 멀면 다가가서 공격 */
        wp_sym = -1;
        for (i = 0; i < nsym; i++) {
            int g = ghat(sym[i].x, sym[i].y), sx = ZX(sym[i].x, sym[i].y) + HX(g) - lcx, sy = ZY(sym[i].x, sym[i].y) + HY(g) - lcy - 14;
            if (sym[i].st == 3 || (x - sx) * (x - sx) + (y - sy) * (y - sy) >= 26 * 26) continue;
            if (sym_d2(i) < 40 * 40) { nwpath = 0; face_to(sym[i].x - px_, sym[i].y - py_); field_attack(); return; }
            wp_sym = i; path_to(sym[i].x, sym[i].y); return;
        }
        scr2map(x, y, &mx, &my);
        /* 상자·출구·보스를 누르면 그 자리로 가서 바로 조사 */
        wp_act = 0;
        for (i = 0; i < nfput; i++) {
            int sx = ZX(fput[i].x, fput[i].y) + HX(ghat(fput[i].x, fput[i].y)) - lcx, sy = ZY(fput[i].x, fput[i].y) + HY(ghat(fput[i].x, fput[i].y)) - lcy;
            if ((x - sx) * (x - sx) + (y - sy) * (y - sy) < 20 * 20 && !R.putgot[fput[i].id]) { mx = fput[i].x; my = fput[i].y; wp_act = 1; }
        }
        if (nfnode) { int sx = ZX(fnode[0].x, fnode[0].y) + HX(ghat(fnode[0].x, fnode[0].y)) - lcx, sy = ZY(fnode[0].x, fnode[0].y) + HY(ghat(fnode[0].x, fnode[0].y)) - lcy;
            if ((x - sx) * (x - sx) + (y - sy) * (y - sy) < 22 * 22) { mx = fnode[0].x; my = fnode[0].y; wp_act = 1; } }
        wp_tx = mx; wp_ty = my;
        path_to(mx, my);
        if (!nwpath && wp_act && (near_put() || at_exit())) fkey(K_OK);
    }
}
/* 매 25ms (필드만): 걷기·점프·화면 따라가기. 바뀌었으면 1 */
int rpg_frame(void)
{
    int ox = px_, oy = py_, oz = az, oc = camz, oh = held_dir;
    if (mode != M_FIELD) return 0;
    air_tick();
    if (!field_menu && fmsg_t <= 20) {
        if (kdir) { nwpath = 0; held_dir = kdir; pdir = kdir; field_step(DVX[kdir], DVY[kdir]); }
        else if (kstep > 0) { kstep--; field_step(DVX[pdir], DVY[pdir]); if (!kstep) held_dir = 0; }
        else if (iwpath < nwpath) path_tick();
        else held_dir = 0;
    }
    if (mode == M_FIELD && !field_menu) sym_frame();
    if (mode != M_FIELD) return 1;
    if (nsym || atk_t) return 1;
    return px_ != ox || py_ != oy || az != oz || camz != oc || held_dir != oh || air;
}
int rpg_tick(void)
{
    ftick++;
    if (mode == M_FIELD) {
        int r = fmsg_t > 0;
        if (fmsg_t) fmsg_t--;
        return r || (ftick & 3) == 0;
    }
    return (ftick & 3) == 0;
}
void rpg_render(void) { if (mode == M_WORLD) wrender(); else frender(); }
int rpg_active(void) { return rpg_on; }
int rpg_story(void) { return story_on; }
int rpg_story_count(void) { if (!rpg_load()) return 0; return nstory; }
const wchar_t *rpg_story_title(int i) { return i >= 0 && i < nstory ? story_tt[i] : L""; }
int rpg_story_event(int i) { return i >= 0 && i < nstory ? story_ev[i] : 0; }
void rpg_story_start(int i)
{
    if (!rpg_load() || i < 0 || i >= nstory) return;
    memset(&R, 0, sizeof(R));
    R.magic = RMAGIC; R.cont = 1;
    rpg_on = 1; cur_dun = 0; nstk = 0; waiting = 0; pend_move = -1;
    story_on = 1; story_i = i;
    play_event(story_ev[i]);
}
void rpg_story_stop(void) { story_on = 0; rpg_on = 0; }
/* 저장: 기존 저장 파일 뒤에 붙임 */
int rpg_save_size(void) { return sizeof(R); }
void *rpg_state(void) { return &R; }
void rpg_after_load(int where)
{
    rpg_load();
    rpg_on = 1; nstk = 0; waiting = 0; pend_move = -1; cur_dun = 0;
    (void)where;
    world_enter();
}

#ifdef RPGDBG
/* ---------- 시험용 자동 진행 (하네스 전용) ---------- */
static u8 avis[120], a_done[MAXDUN];
void rpg_auto_reset(void) { memset(a_done, 0, sizeof a_done); }
void rpg_auto_mark_done(int d) { if (d > 0 && d < MAXDUN) a_done[d] = 1; }   /* 이야기가 던전 밖으로 내보냄: 시험 자동 진행용 */
static int a_lock = -1, a_lockput, a_tx, a_ty, a_lockn;
static int a_dun = -1, a_info_gen = -1, a_gen, a_mode;
static int a_bfs(int tx, int ty)
{
    enum { N = 200 };
    static int px[N * N]; static u8 seen[N * N]; static int q[N * N];
    int qh = 0, qt = 0, ox = px_ - 6 * (N / 2), oy = py_ - 6 * (N / 2), s0 = (N / 2) * N + N / 2, best = -1, bd = 1 << 30, i;
    memset(seen, 0, sizeof seen);
    seen[s0] = 1; px[s0] = -1; q[qt++] = s0;
    while (qh < qt) {
        int c = q[qh++], cx = c % N, cy = c / N, wx = ox + cx * 6, wy = oy + cy * 6, d;
        int dd = (wx - tx) * (wx - tx) + (wy - ty) * (wy - ty);
        if (dd < bd) { bd = dd; best = c; }
        if (dd < 36) break;
        for (d = 0; d < 4; d++) {
            int nx = cx + (d == 3) - (d == 2), ny = cy + (d == 1) - (d == 0), n;
            if (nx < 0 || ny < 0 || nx >= N || ny >= N) continue;
            n = ny * N + nx;
            if (seen[n] || !walkable(ox + nx * 6, oy + ny * 6)) continue;
            seen[n] = 1; px[n] = c; q[qt++] = n;
        }
    }
    if (best < 0 || best == s0) return 0;
    for (i = best; px[i] != s0 && px[i] >= 0; i = px[i]);
    { int dx = i % N - N / 2, dy = i / N - N / 2; return dy < 0 ? K_UP : dy > 0 ? K_DOWN : dx < 0 ? K_LEFT : K_RIGHT; }
}
/* 자동 진행: 터치 이동과 같은 길찾기(점프 포함)로 걷게 함. -1 = 걷는 중, 0 = 도착/못 감 */
static int a_go(int tx, int ty)
{
    int dx = px_ - tx, dy = py_ - ty;
    if (iwpath < nwpath) return -1;
    if (dx * dx + dy * dy < 36) return 0;
    path_to(tx, ty);
    wp_act = 0;
    if (!nwpath) return 0;
    { int ex = px_, ey = py_, i; for (i = 0; i < nwpath; i++) { int d = wpath[i]; ex += PX6[d]; ey += PY6[d]; }
      if ((ex - tx) * (ex - tx) + (ey - ty) * (ey - ty) > (dx * dx + dy * dy) - 36) { nwpath = 0; return 0; } }   /* 더 가까워지지 않음 */
    return -1;
}
int rpg_autokey(void)
{
    if (!rpg_on) return K_OK;
    if (mode == M_FIELD) {
        int i, best = -1, bd = 1 << 30, tx = 0, ty = 0, want_exit = 0, k;
        if (a_dun != cur_dun) { memset(avis, 0, sizeof avis); a_dun = cur_dun; a_lock = -1; }
        for (i = 0; i < nfnode; i++) { int dx = fnode[i].x - px_, dy = fnode[i].y - py_; if (dx * dx + dy * dy < 16 * 16) avis[i] = 1; }
        if (field_menu) { if (fmsel != 2) return K_DOWN; return K_OK; }
        if (iwpath < nwpath) return -1;
        if (near_put()) return K_OK;
        /* 정한 목표는 닿거나 포기할 때까지 유지 (가까운 상자가 바뀌며 왔다갔다 하는 것 방지) */
        if (a_lock >= 0 && a_lockn++ < 1500) {
            int still = 0;
            if (a_lockput) { for (i = 0; i < nfput; i++) if (fput[i].id == a_lockput && !R.putgot[a_lockput]) still = 1; }
            else if (!avis[a_lock]) still = 1;
            if (still) { k = a_go(a_tx, a_ty); if (k) return k; }
        } else if (a_lock >= 0) {           /* 너무 오래 걸림: 포기 */
            fprintf(stderr, "AUTO-TIMEOUT dun%d lock %d put %d\n", cur_dun, a_lock, a_lockput);
            if (a_lockput) R.putgot[a_lockput] = 1; else avis[a_lock] = 1;
        }
        a_lock = -1;
        for (i = 0; i < nfput; i++) {           /* 상자 */
            int id = fput[i].id, d;
            if (id <= 0 || id >= MAXPUT || R.putgot[id] || (fput[i].kind != 1 && fput[i].kind != 2)) continue;
            d = abs(fput[i].x - px_) + abs(fput[i].y - py_);
            if (d < bd) { bd = d; best = i; tx = fput[i].x; ty = fput[i].y; }
        }
        if (best < 0) for (i = 0; i < nfput; i++) {  /* 심볼/보스 */
            int id = fput[i].id;
            if ((fput[i].kind != 9 && fput[i].kind != 10) || id <= 0 || R.putgot[id]) continue;
            if ((fput[i].kind == 9 ? dun[cur_dun].sym : dun[cur_dun].boss) <= 0) continue;
            best = i; tx = fput[i].x; ty = fput[i].y; break;
        }
        if (best < 0) for (i = 1; i < nfnode; i++) if (!avis[i]) {   /* 안 가본 지점 */
            int d = abs(fnode[i].x - px_) + abs(fnode[i].y - py_);
            if (d < bd) { bd = d; best = i; tx = fnode[i].x; ty = fnode[i].y; }
        }
        if (best < 0) { int hp = 0, mh = 0; for (i = 0; i < S.nparty; i++) { hp += S.mem[S.party[i]].hp; mh += S.mem[S.party[i]].mhp; } if (hp * 10 < mh * 8) best = -2; }
        if (best == -1) for (i = 0; i < nfput; i++) {  /* 목적지 */
            int id = fput[i].id;
            if (!is_goal(fput[i].kind) || id <= 0 || id >= MAXPUT || R.putgot[id] || !goal_dun()) continue;
            best = i; tx = fput[i].x; ty = fput[i].y; break;
        }
        if (best < 0 && cur_dun == 3) { static int once; if (!once++) { fprintf(stderr, "AUTO-EXIT avis:"); for (i = 0; i < nfnode; i++) fprintf(stderr, " %d", avis[i]); fprintf(stderr, " puts:"); for (i = 0; i < nfput; i++) fprintf(stderr, " %d/%d/%d", fput[i].id, fput[i].kind, R.putgot[fput[i].id]); fprintf(stderr, "\n"); } }
        if (best < 0) { want_exit = 1; a_gen++; if (best == -1) a_done[cur_dun] = 1; tx = fnode[0].x; ty = fnode[0].y; if (at_exit()) return K_OK; }
        if (best >= 0 && !want_exit) {
            int j; a_lock = best; a_lockput = 0; a_tx = tx; a_ty = ty; a_lockn = 0;
            for (j = 0; j < nfput; j++) if (fput[j].x == tx && fput[j].y == ty) a_lockput = fput[j].id;
            if (a_lockput) a_lock = 0;
        }
        k = a_go(tx, ty);
        { static int cnt; if (++cnt % (cur_dun == 3 ? 10 : 500) == 1) fprintf(stderr, "AUTO-FIELD dun%d pos %d,%d target %d,%d best %d exit%d k%d\n", cur_dun, px_, py_, tx, ty, best, want_exit, k); }
        if (!k) { fprintf(stderr, "AUTO-GIVEUP dun%d target %d,%d pos %d,%d\n", cur_dun, tx, ty, px_, py_); if (want_exit) return K_OK; for (i = 0; i < nfnode; i++) if (fnode[i].x == tx && fnode[i].y == ty) avis[i] = 1; for (i = 0; i < nfput; i++) if (fput[i].x == tx && fput[i].y == ty && fput[i].id > 0 && fput[i].id < MAXPUT) R.putgot[fput[i].id] = 1; return 0; }
        return k;
    }
    if (mode == M_WORLD) {
        int tmp[256], target, i, n;
        if (wm == WM_TOP) {
            { static int cnt; if (++cnt % 300 == 1) { int j, ne = event_list(tmp, 64); fprintf(stderr, "AUTO-TOP cont%d ev%d:", R.cont, ne); for (j = 0; j < ne; j++) fprintf(stderr, " %d", tmp[j]); for (j = 3237; j <= 3244; j++) fprintf(stderr, " f%d=%d", j, fget(j)); for (j = 0; j < R.ninfo; j++) if (R.info[j] == 240) fprintf(stderr, " has240@%d", j); fprintf(stderr, " d27 open%d cont%d clear%d done%d\n", R.dopen[27], R.dcont[27], R.dclear[27], a_done[27]); } }
            n = info_list(tmp, 256);
            target = -1;
            if (event_list(tmp + 128, 64)) target = 0;
            else { for (i = 0; i < n && i < 128; i++) if (!fget(3000 + tmp[i])) target = 1; }
            if (target < 0 && a_info_gen != a_gen) target = 1;
            if (target < 0) {                /* 열린 던전이 먼저, 그다음 안 가 본 대륙 */
                n = dun_list(tmp, 64);
                for (i = 0; i < n; i++) if (!R.dclear[tmp[i]] && !a_done[tmp[i]]) target = 2;
            }
            if (target < 0) { int c; for (c = 1; c <= 4; c++) if (c != R.cont && cont_open(c) && R.app[c] != 9) target = 3; }
            if (target < 0) target = 3;
            if (wsel != target) return wsel < target ? K_DOWN : K_UP;
            fprintf(stderr, "AUTO-WORLD cont%d pick %d\n", R.cont, target);
            if (target == 1) a_info_gen = a_gen;
            return K_OK;
        }
        if (wm == WM_EVENT) { a_gen++; return nwlist ? K_OK : K_BACK; }
        if (wm == WM_INFOVIEW) return K_BACK;
        if (wm == WM_INFO) {
            { static int cnt; if (++cnt % 50 == 1) { int j; fprintf(stderr, "AUTO-INFO n%d:", nwlist); for (j = 0; j < nwlist && j < 12; j++) fprintf(stderr, " %d%s", wlist[j], fget(3000 + wlist[j]) ? "v" : ""); fprintf(stderr, "\n"); } }
            for (i = 0; i < nwlist; i++) if (!fget(3000 + wlist[i])) break;
            if (i == nwlist) return K_BACK;
            if (wsel != i) return wsel < i ? K_DOWN : K_UP;
            a_gen++;
            return K_OK;
        }
        if (wm == WM_DUN) {
            for (i = 0; i < nwlist; i++) if (!R.dclear[wlist[i]] && !a_done[wlist[i]]) break;
            if (i == nwlist) return K_BACK;
            if (wsel != i) return wsel < i ? K_DOWN : K_UP;
            a_gen++;
            fprintf(stderr, "AUTO-DUN %d\n", wlist[i]);
            return K_OK;
        }
        if (wm == WM_MOVE) {
            a_gen++; if (!nwlist) return K_BACK;
            for (i = 0; i < nwlist; i++) if (R.app[wlist[i]] != 9) break;
            if (i == nwlist) {               /* 다 가봤으면 이야기 순서대로 다음 대륙 */
                static const int ord[5] = { 0, 3, 4, 2, 1 };   /* 1->3->2->4->1 */
                int want = ord[R.cont], k2, tries;
                for (tries = 0; tries < 4; tries++) { for (k2 = 0; k2 < nwlist; k2++) if (wlist[k2] == want) break; if (k2 < nwlist) break; want = ord[want]; }
                i = k2 < nwlist ? k2 : 0;
            }
            if (wsel != i) return wsel < i ? K_DOWN : K_UP;
            return K_OK;
        }
    }
    return K_OK;
}
#endif
#ifdef RPGDBG
void rpg_dbgpos(void) { fprintf(stderr, "POS %d,%d az %d air %d lc %d,%d\n", px_, py_, az, air, lcx, lcy); }
#endif
