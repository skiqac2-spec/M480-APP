/* ---------- 쿼터뷰 격자 전투 (game.txt: 전투방식 = 쿼터뷰) ----------
   battle.c 끝에서 포함. 한 사람씩 차례로: □ 이동, ○ 공격, △ 기술, × 도구, START 대기, SELECT 도망 */
#define GN 7
#define TW 40
#define TH 20
enum { P_GCMD = 20, P_GMOVE, P_GWALK, P_GTGT, P_GAFTER };
static int gpx[4], gpy[4], gex[MAXE], gey[MAXE];
static int gord[4 + MAXE], ngord, gcur, gmoved, gacted;
static int gcx, gcy;
static u8 greach[GN][GN], gblock[GN][GN];
static signed char gpar[GN][GN];
static int gwalk_who, gwalk_n, gwalk_i, gwalk_t, gwx[GN * GN], gwy[GN * GN];
static wchar_t ghint[48];
static int ghint_t;

static int g_y0(void) { return 60; }
static void g_tile_xy(int c, int r, int *x, int *y) { *x = GW / 2 + (c - r) * TW / 2; *y = g_y0() + (c + r) * TH / 2 + TH / 2; }
static int g_alive(int u) { return u < 10 ? p_alive(u) : en[u - 10].alive; }
static void g_pos(int u, int *c, int *r) { if (u < 10) { *c = gpx[u]; *r = gpy[u]; } else { *c = gex[u - 10]; *r = gey[u - 10]; } }
static int g_occ(int c, int r, int except)
{
    int i;
    if (gblock[r][c]) return 1;
    for (i = 0; i < S.nparty && i < 4; i++) if (i != except && p_alive(i) && gpx[i] == c && gpy[i] == r) return 1;
    for (i = 0; i < nen; i++) if (10 + i != except && en[i].alive && gex[i] == c && gey[i] == r) return 1;
    return 0;
}
static int iabs(int v) { return v < 0 ? -v : v; }
static int g_cheb(int a, int b) { int ac, ar, bc, br; g_pos(a, &ac, &ar); g_pos(b, &bc, &br); return iabs(ac - bc) > iabs(ar - br) ? iabs(ac - bc) : iabs(ar - br); }
static int g_man(int a, int b) { int ac, ar, bc, br; g_pos(a, &ac, &ar); g_pos(b, &bc, &br); return iabs(ac - bc) + iabs(ar - br); }
/* 그릴 자리 (발밑). 걷는 중이면 칸 사이 */
static void g_unit_xy(int u, int *x, int *y)
{
    int c, r;
    g_pos(u, &c, &r);
    g_tile_xy(c, r, x, y);
    if (phase == P_GWALK && u == gwalk_who && gwalk_i < gwalk_n) {
        int px, py, nx, ny, pc = gwalk_i ? gwx[gwalk_i - 1] : c, pr = gwalk_i ? gwy[gwalk_i - 1] : r;
        g_tile_xy(pc, pr, &px, &py);
        g_tile_xy(gwx[gwalk_i], gwy[gwalk_i], &nx, &ny);
        *x = px + (nx - px) * gwalk_t / 4; *y = py + (ny - py) * gwalk_t / 4;
    }
}
static void g_hint(const wchar_t *t) { w_cpy(ghint, t, 48); ghint_t = 30; se_cancel(); }

/* 이동할 수 있는 칸 (다른 사람이 있는 칸은 못 지나감) */
static void g_reach(int u, int mov)
{
    int qc[GN * GN], qr[GN * GN], qd[GN * GN], qh = 0, qt = 0, c, r, d;
    memset(greach, 0, sizeof greach);
    memset(gpar, -1, sizeof gpar);
    g_pos(u, &c, &r);
    greach[r][c] = 1; qc[qt] = c; qr[qt] = r; qd[qt++] = 0;
    while (qh < qt) {
        int cc = qc[qh], rr = qr[qh], dd = qd[qh++];
        if (dd >= mov) continue;
        for (d = 0; d < 4; d++) {
            int nc = cc + (d == 0) - (d == 1), nr = rr + (d == 2) - (d == 3);
            if (nc < 0 || nr < 0 || nc >= GN || nr >= GN || greach[nr][nc] || g_occ(nc, nr, u)) continue;
            greach[nr][nc] = 1; gpar[nr][nc] = (signed char)(rr * GN + cc);
            qc[qt] = nc; qr[qt] = nr; qd[qt++] = dd + 1;
        }
    }
}
static void g_walk_to(int u, int c, int r)
{
    int st[GN * GN], n = 0, uc, ur, i;
    g_pos(u, &uc, &ur);
    while ((c != uc || r != ur) && n < GN * GN) { st[n++] = r * GN + c; if (gpar[r][c] < 0) break; i = gpar[r][c]; c = i % GN; r = i / GN; }
    gwalk_n = n;
    for (i = 0; i < n; i++) { gwx[i] = st[n - 1 - i] % GN; gwy[i] = st[n - 1 - i] / GN; }
    gwalk_who = u; gwalk_i = 0; gwalk_t = 0;
#ifdef RPGDBG
    fprintf(stderr, "GWALK u%d n%d phase%d\n", u, n, phase);
#endif
    if (n) {
        Actor *a = u < 10 ? &pa[u] : &ea[u - 10];
        int x0, y0, x1, y1;
        g_tile_xy(uc, ur, &x0, &y0); g_tile_xy(gwx[n - 1], gwy[n - 1], &x1, &y1);
        if (a->has) a_play(a, spr_find(&a->ss, L"달리기") >= 0 ? L"달리기" : L"대기");
        if (x1 != x0) a->flip = u < 10 ? x1 > x0 : x1 < x0;
        phase = P_GWALK;
    }
}
static void g_face(int u, int t)
{
    int x0, y0, x1, y1;
    Actor *a = u < 10 ? &pa[u] : &ea[u - 10];
    g_unit_xy(u, &x0, &y0); g_unit_xy(t, &x1, &y1);
    if (x1 != x0) a->flip = u < 10 ? x1 > x0 : x1 < x0;
}

/* ---------- 차례 ---------- */
static int g_spd(int u) { return u < 10 ? p_spd(u) : ed(u - 10)->spd; }
static void g_round(void)
{
    int i, k, sp[4 + MAXE];
    static int last_hits = -1, idle;
    if (b_hits == last_hits) idle++; else idle = 0;
    last_hits = b_hits;
    if (idle >= 2) {                         /* 두 바퀴 동안 아무도 못 침: 막힌 칸 없애서 서로 닿게 */
        int c2, r2, any = 0;
        for (r2 = 0; r2 < GN; r2++) for (c2 = 0; c2 < GN; c2++) any |= gblock[r2][c2];
        if (any) { memset(gblock, 0, sizeof gblock); g_hint(L"길이 열렸다!"); }
        idle = 0;
    }
    ngord = 0;
    for (i = 0; i < S.nparty && i < 4; i++) if (p_alive(i)) { gord[ngord] = i; sp[ngord++] = g_spd(i) * (90 + rnd(20)); }
    for (i = 0; i < nen; i++) if (en[i].alive) { gord[ngord] = 10 + i; sp[ngord++] = g_spd(10 + i) * (90 + rnd(20)); }
    if (first_kind) {                      /* 첫 차례만: 선제공격이면 우리 편 먼저, 기습이면 적 먼저 */
        for (i = 0; i < ngord; i++) if ((gord[i] < 10) == (first_kind == 1)) sp[i] += 1 << 28;
        first_kind = 0;
    }
    for (i = 0; i < ngord; i++) for (k = i + 1; k < ngord; k++) if (sp[k] > sp[i]) { int t = sp[i]; sp[i] = sp[k]; sp[k] = t; t = gord[i]; gord[i] = gord[k]; gord[k] = t; }
    for (i = 0; i < S.nparty; i++) if (bp[i].bt > 0 && --bp[i].bt == 0) bp[i].atkb = bp[i].defb = 0;
    gcur = -1;
}
static void g_enemy(int j);
static void g_open_menu(int m);
static void g_next(void)
{
    for (;;) {
        int u;
        if (!any_enemy()) { win_battle(); phase = P_MSG; ret_phase = P_END; return; }
        if (!any_party()) { lose_battle(); phase = P_MSG; ret_phase = P_END; return; }
        if (++gcur >= ngord) g_round(), gcur = 0;
        if (gcur >= ngord) continue;
        u = gord[gcur];
        if (!g_alive(u)) continue;
        nmwin = 0;
        if (u < 10) {
            actor = u; gmoved = gacted = 0; bp[u].defend = 0;
            gcx = gpx[u]; gcy = gpy[u];
            g_open_menu(0);
            return;
        }
        g_enemy(u - 10);
        return;
    }
}
static void g_after(void)
{
    if (!any_enemy()) { win_battle(); phase = P_MSG; ret_phase = P_END; return; }
    if (!any_party()) { lose_battle(); phase = P_MSG; ret_phase = P_END; return; }
    if (ngord && gcur >= 0 && gord[gcur] < 10 && p_alive(actor) && !(gmoved && gacted)) { gcx = gpx[actor]; gcy = gpy[actor]; g_open_menu(0); return; }
    g_next();
}
/* ---------- 메뉴 (슈퍼로봇대전처럼: 차례가 오면 목록) ---------- */
enum { GI_MOVE, GI_ATTACK, GI_ITEM, GI_WAIT, GI_FLEE, GI_NORMAL, GI_SKILL, GI_BACK };
static int gmenu, gsel;                      /* 0 = 첫 목록, 1 = 공격 목록 */
static int gmi[8], ngmi;
static int g_combo(int u) { int n = 1 + pm(u)->lv / 5; return n > 5 ? 5 : n; }   /* 레벨 5마다 1번 더 */
static void g_build_menu(void)
{
    ngmi = 0;
    if (gmenu == 0) {
        gmi[ngmi++] = GI_MOVE; gmi[ngmi++] = GI_ATTACK; gmi[ngmi++] = GI_ITEM; gmi[ngmi++] = GI_WAIT;
        if (!noesc) gmi[ngmi++] = GI_FLEE;
    } else { gmi[ngmi++] = GI_NORMAL; gmi[ngmi++] = GI_SKILL; gmi[ngmi++] = GI_BACK; }
    if (gsel >= ngmi) gsel = ngmi - 1;
    if (gsel < 0) gsel = 0;
}
static int g_item_off(int it)
{
    return ((it == GI_MOVE) && gmoved) || ((it == GI_ATTACK || it == GI_ITEM || it == GI_NORMAL || it == GI_SKILL || it == GI_FLEE) && gacted);
}
static void g_open_menu(int m) { gmenu = m; gsel = 0; g_build_menu(); while (gsel < ngmi - 1 && g_item_off(gmi[gsel])) gsel++; phase = P_GCMD; }

static void g_exec_plan(void)
{
    int k;
    plan[actor].who = actor;
    force_tgt = -1; force_skill = 0;
    nmq = 0;
    if (plan[actor].kind == A_ATK) {                 /* 일반공격: 레벨에 따라 여러 번 */
        combo_n = g_combo(actor);
        for (combo_i = 0; combo_i < combo_n; combo_i++) {
            if (plan[actor].tgt < 0 || !en[plan[actor].tgt].alive) break;
            g_face(actor, 10 + plan[actor].tgt);
            { int keep = nmq; do_act(&plan[actor]); (void)keep; }
            nmwin = 0;
        }
        combo_n = combo_i = 0;
    } else do_act(&plan[actor]);
    aoe_on = 0;
    gacted = 1;
    (void)k;
    if (nmq) { phase = P_MSG; ret_phase = P_GAFTER; } else g_after();
}

/* ---------- 대상 고르기 (범위를 칸으로 보여 줌) ---------- */
static int gt_kind, gt_area, gt_range, gt_side, gt_melee;   /* side: 0 적, 1 아군, 2 쓰러진 아군 */
static Skill *gt_s;
static u8 grange[GN][GN], gaoe[GN][GN];
static int gt_ok;                            /* 고른 칸이 있음 */
static int gt_back;
static void g_calc_aoe(void)
{
    int c, r, ac = gpx[actor], ar = gpy[actor];
    memset(gaoe, 0, sizeof gaoe);
    if (!gt_ok) return;
    for (r = 0; r < GN; r++) for (c = 0; c < GN; c++) {
        int dc = iabs(c - gcx), dr = iabs(r - gcy), in = 0;
        switch (gt_area) {
        case 0: in = !dc && !dr; break;
        case 1: in = dc + dr <= 1; break;
        case 2: in = dc + dr <= 2; break;
        case 3: {                                  /* 직선: 나에서 고른 칸 방향으로 3칸 */
            int sx = gcx > ac ? 1 : gcx < ac ? -1 : 0, sy = gcy > ar ? 1 : gcy < ar ? -1 : 0, k;
            for (k = 1; k <= 3; k++) if (c == ac + sx * k && r == ar + sy * k) in = 1;
            break;
        }
        }
        if (in && !gblock[r][c]) gaoe[r][c] = 1;
    }
}
/* 범위 안에 맞는 사람 (비트) */
static void g_hits(int *em, int *pmk)
{
    int i;
    *em = *pmk = 0;
    for (i = 0; i < nen; i++) if (en[i].alive && gaoe[gey[i]][gex[i]]) *em |= 1 << i;
    for (i = 0; i < S.nparty && i < 4; i++) if (gaoe[gpy[i]][gpx[i]] && (gt_side == 2 ? !p_alive(i) : p_alive(i))) *pmk |= 1 << i;
}
static int g_tile_in_range(int c, int r)
{
    int ac = gpx[actor], ar = gpy[actor], dc = iabs(c - ac), dr = iabs(r - ar);
    if (c < 0 || r < 0 || c >= GN || r >= GN || gblock[r][c]) return 0;
    if (gt_area == 3) return dc + dr == 1 || (dc == 1 && dr == 1);   /* 직선은 방향만 */
    if (gt_melee) return (dc > dr ? dc : dr) <= gt_range;
    return dc + dr <= gt_range;
}
/* kind: A_ATK / A_SKILL / A_ITEM (plan[actor] 에 종류·번호) */
static void g_target_start(int kind, int back)
{
    Skill *s = kind == A_SKILL ? &skills[plan[actor].sk] : kind == A_ITEM ? &items[plan[actor].sk] : NULL;
    int tg = kind == A_ATK ? TG_ENEMY : s->target, c, r, any = 0;
    gt_kind = kind; gt_s = s; gt_back = back;
    if (tg == TG_SELF) { plan[actor].tgt = actor; g_exec_plan(); return; }
    gt_side = tg == TG_ENEMY || tg == TG_ENEMIES ? 0 : tg == TG_DEAD ? 2 : 1;
    if (kind == A_ATK) { gt_area = 0; gt_range = 1; gt_melee = 1; }
    else {
        gt_area = s->area >= 0 ? s->area : (tg == TG_ENEMIES ? (s->magic ? 2 : 1) : tg == TG_ALLIES ? 2 : 0);
        if (s->range > 0) { gt_range = s->range; gt_melee = 0; }
        else if (kind == A_ITEM) { gt_range = gt_side == 0 ? 3 : 1; gt_melee = gt_side != 0; }
        else if (gt_side == 0 && !s->magic) { gt_range = 1; gt_melee = 1; }
        else { gt_range = 3; gt_melee = 0; }
    }
    memset(grange, 0, sizeof grange);
    for (r = 0; r < GN; r++) for (c = 0; c < GN; c++) if (g_tile_in_range(c, r)) { grange[r][c] = 1; any = 1; }
    /* 처음 고를 칸: 범위 안 가장 가까운 대상 */
    gt_ok = 0;
    {
        int i, bd = 99;
        for (i = 0; i < nen && gt_side == 0; i++) if (en[i].alive && grange[gey[i]][gex[i]]) { int d = g_man(actor, 10 + i); if (d < bd) { bd = d; gcx = gex[i]; gcy = gey[i]; gt_ok = 1; } }
        for (i = 0; i < S.nparty && i < 4 && gt_side; i++) if (grange[gpy[i]][gpx[i]] && (gt_side == 2 ? !p_alive(i) : p_alive(i))) { int d = g_man(actor, i); if (d < bd) { bd = d; gcx = gpx[i]; gcy = gpy[i]; gt_ok = 1; } }
    }
    if (!gt_ok && gt_area == 0) { g_hint(gt_side == 0 ? L"닿는 곳에 적이 없습니다 (먼저 이동)" : L"닿는 곳에 대상이 없습니다"); g_open_menu(gmenu); return; }
    if (!any) { g_hint(L"쓸 수 있는 칸이 없습니다"); g_open_menu(gmenu); return; }
    if (!gt_ok) { gcx = gpx[actor]; gcy = gpy[actor]; }
    g_calc_aoe();
    phase = P_GTGT;
}
static void g_target_ok(void)
{
    int em, pmk, i;
    if (!gt_ok || !grange[gcy][gcx]) { se_cancel(); return; }
    g_calc_aoe(); g_hits(&em, &pmk);
    if (gt_side == 0 ? !em : !pmk) { g_hint(L"범위 안에 대상이 없습니다"); return; }
    se_ok();
    plan[actor].tgt = -1;
    if (gt_side == 0) { for (i = 0; i < nen; i++) if (em >> i & 1) { plan[actor].tgt = i; break; } }
    else for (i = 0; i < 4; i++) if (pmk >> i & 1) { plan[actor].tgt = i; break; }
    if (gt_area > 0 || (gt_s && (gt_s->target == TG_ENEMIES || gt_s->target == TG_ALLIES))) { aoe_on = 1; aoe_en = em; aoe_pt = pmk; }
    if (gt_side == 0 && plan[actor].tgt >= 0) g_face(actor, 10 + plan[actor].tgt);
    g_exec_plan();
}
/* 칸 고르기: 같은 칸을 다시 고르면 결정 */
static void g_target_tile(int c, int r)
{
    if (c < 0 || r < 0 || c >= GN || r >= GN || !grange[r][c]) { phase = gt_back; if (gt_back == P_GCMD) g_open_menu(gmenu); se_cancel(); return; }
    if (gt_ok && c == gcx && r == gcy) { g_target_ok(); return; }
    gcx = c; gcy = r; gt_ok = 1; g_calc_aoe(); se_cur();
}

/* ---------- 메뉴 실행 ---------- */
static void g_menu_do(int it)
{
    if (g_item_off(it)) { g_hint(it == GI_MOVE ? L"이번 차례에는 이미 움직였습니다" : L"이번 차례에는 이미 행동했습니다"); return; }
    switch (it) {
    case GI_MOVE:
        g_reach(actor, 3);
        gcx = gpx[actor]; gcy = gpy[actor];
        se_ok(); phase = P_GMOVE; return;
    case GI_ATTACK: se_ok(); g_open_menu(1); return;
    case GI_BACK: se_cancel(); g_open_menu(0); gsel = 1; return;
    case GI_NORMAL:
        plan[actor].kind = A_ATK; plan[actor].sk = 0; se_ok(); g_target_start(A_ATK, P_GCMD); return;
    case GI_SKILL:
        nlst = skill_list(pm(actor), lst);
        if (!nlst) { g_hint(L"쓸 수 있는 기술이 없습니다"); return; }
        lsel = ltop = 0; se_ok(); phase = P_SKILL; return;
    case GI_ITEM: {
        int i;
        nlst = 0;
        for (i = 0; i < S.ninv; i++) if (S.inv[i].n > 0) lst[nlst++] = S.inv[i].item;
        if (!nlst) { g_hint(L"도구가 없습니다"); return; }
        lsel = ltop = 0; se_ok(); phase = P_ITEM; return;
    }
    case GI_WAIT:
        se_ok();
        if (!gacted) bp[actor].defend = 1;
        g_next(); return;
    case GI_FLEE: {
        int i, ps = 0, es = 0, ok;
        for (i = 0; i < S.nparty; i++) if (p_alive(i)) ps += p_spd(i);
        for (i = 0; i < nen; i++) if (en[i].alive) es += ed(i)->spd;
        ok = rnd(100) < 50 + (ps - es) * 3 + flee_try * 15;
        flee_try++; nmwin = 0;
        if (ok) { bvoice_any(34); sayf(0, 0, NULL, L"무사히 도망쳤다!"); endstate = 3; phase = P_MSG; ret_phase = P_END; return; }
        sayf(0, 0, NULL, L"그러나 돌아서 도망칠 수 없었다!");
        gacted = gmoved = 1;
        phase = P_MSG; ret_phase = P_GAFTER; return;
    }
    }
}

/* ---------- 적 차례 ---------- */
static int g_nearest_party(int u)
{
    int i, b = -1, bd = 99;
    for (i = 0; i < S.nparty && i < 4; i++) if (p_alive(i)) { int d = g_man(u, i); if (d < bd) { bd = d; b = i; } }
    return b;
}
static void g_enemy_act(int j)
{
    int u = 10 + j, t = g_nearest_party(u);
    Enemy *e = ed(j);
    Act a;
    if (t < 0) { g_after(); return; }
    memset(&a, 0, sizeof a);
    a.who = u; a.kind = A_ATK;
    force_tgt = t;
    if (g_cheb(u, t) <= 1) force_skill = 0;
    else if (e->nskill && g_man(u, t) <= 3 && rnd(100) < e->ai_rate) force_skill = 1;
    else { force_tgt = -1; g_after(); return; }       /* 닿지 않음: 다가오기만 */
    g_face(u, t);
    do_act(&a);
    force_tgt = -1; force_skill = 0;
    if (nmq) { phase = P_MSG; ret_phase = P_GAFTER; } else g_after();
}
static void g_enemy(int j)
{
    int u = 10 + j, t = g_nearest_party(u), c, r, bc = -1, br = -1, bd = 999;
    if (t < 0) { g_after(); return; }
    if (g_cheb(u, t) <= 1) { g_enemy_act(j); return; }
    g_reach(u, boss ? 2 : 3);
    for (r = 0; r < GN; r++) for (c = 0; c < GN; c++) if (greach[r][c]) {
        int tc = gpx[t], tr = gpy[t], ch = iabs(c - tc) > iabs(r - tr) ? iabs(c - tc) : iabs(r - tr), d = ch * 10 + iabs(c - tc) + iabs(r - tr);
        if (d < bd) { bd = d; bc = c; br = r; }
    }
    if (bc < 0 || (bc == gex[j] && br == gey[j])) { g_enemy_act(j); return; }
    g_walk_to(u, bc, br);
    if (phase != P_GWALK) g_enemy_act(j);
}

/* ---------- 시작 ---------- */
static void g_start(void)
{
    static const signed char PP[4][2] = { { 1, 5 }, { 0, 4 }, { 2, 6 }, { 0, 6 } };
    static const signed char EP[MAXE][2] = { { 5, 1 }, { 4, 0 }, { 6, 2 }, { 6, 0 }, { 4, 2 } };
    int i;
    extern int rpg_bg_floor(int sy, int x, int y);
    int c, r, nb = 0;
    /* 던전 바닥이 아닌 칸(벽·낭떠러지)은 막음. 너무 좁으면 막지 않음 */
    for (r = 0; r < GN; r++) for (c = 0; c < GN; c++) {
        int x, y; g_tile_xy(c, r, &x, &y);
        gblock[r][c] = !rpg_bg_floor(g_y0() + GN * TH / 2 + TH / 2, x, y);
        nb += gblock[r][c];
    }
    if (nb > GN * GN / 2) memset(gblock, 0, sizeof gblock);
    for (i = 0; i < 4; i++) { gpx[i] = PP[i][0]; gpy[i] = PP[i][1]; pa[i].flip = 1; }
    for (i = 0; i < nen; i++) { gex[i] = EP[i][0]; gey[i] = EP[i][1]; ea[i].flip = 1; }
    {   /* 바닥이 끊겨서 서로 못 가면(끝나지 않는 전투) 막힌 칸을 없앰 */
        u8 sn[GN][GN]; int qx[GN * GN], qy[GN * GN], qh = 0, qt = 0, ok = 1;
        for (i = 0; i < 4; i++) gblock[gpy[i]][gpx[i]] = 0;
        for (i = 0; i < nen; i++) gblock[gey[i]][gex[i]] = 0;
        memset(sn, 0, sizeof sn); sn[gpy[0]][gpx[0]] = 1; qx[qt] = gpx[0]; qy[qt++] = gpy[0];
        while (qh < qt) {
            int cx = qx[qh], cy = qy[qh++], d;
            for (d = 0; d < 4; d++) {
                int nx = cx + (d == 0) - (d == 1), ny = cy + (d == 2) - (d == 3);
                if (nx < 0 || ny < 0 || nx >= GN || ny >= GN || sn[ny][nx] || gblock[ny][nx]) continue;
                sn[ny][nx] = 1; qx[qt] = nx; qy[qt++] = ny;
            }
        }
        for (i = 0; i < 4 && i < S.nparty; i++) if (!sn[gpy[i]][gpx[i]]) ok = 0;
        for (i = 0; i < nen; i++) if (!sn[gey[i]][gex[i]]) ok = 0;
        if (!ok) memset(gblock, 0, sizeof gblock);
    }
    if (nen == 1) { gex[0] = 4; gey[0] = 1; }
    /* 막힌 칸에 선 사람은 가까운 빈 칸으로 */
    for (i = 0; i < 4 + nen; i++) {
        int u = i < 4 ? i : 10 + i - 4, uc, ur, d, best = 99, bc = -1, br = -1;
        if (u < 10 && u >= S.nparty) continue;
        g_pos(u, &uc, &ur);
        if (!g_occ(uc, ur, u)) continue;
        for (r = 0; r < GN; r++) for (c = 0; c < GN; c++) if (!g_occ(c, r, u)) { d = iabs(c - uc) + iabs(r - ur); if (d < best) { best = d; bc = c; br = r; } }
        if (bc >= 0) { if (u < 10) { gpx[u] = bc; gpy[u] = br; } else { gex[u - 10] = bc; gey[u - 10] = br; } }
    }
    ngord = 0; gcur = 0; ghint_t = 0; force_tgt = -1; force_skill = 0;
}

/* ---------- 매 틱 ---------- */
static void g_tick(void)
{
    int i;
    for (i = 0; i < S.nparty && i < 4; i++) {
        Actor *a = &pa[i];
        int done = 0;
        a->t++;
        if (pm(i)->hp <= 0) { if (a->has && !a_is(a, L"쓰러짐")) a_play(a, L"쓰러짐"); continue; }
        if (a_is(a, L"쓰러짐")) a_play(a, L"대기");
        if (a->has) spr_frame_at(&a->ss, a->ai, a->t, &done);
        if (done && !a_is(a, L"승리") && !(phase == P_GWALK && gwalk_who == i)) a_play(a, L"대기");
        if (endstate == 1 && a->has && !a_is(a, L"승리")) a_play(a, L"승리");
    }
    for (i = 0; i < nen; i++) {
        Actor *a = &ea[i];
        int done = 0;
        a->t++;
        if (en[i].gone) continue;
        if (a->has) spr_frame_at(&a->ss, a->ai, a->t, &done);
        if (done && !(phase == P_GWALK && gwalk_who == 10 + i)) a_play(a, L"대기");
    }
    for (i = 0; i < 8; i++) if (pops[i].t && ++pops[i].t > 22) pops[i].t = 0;
    if (ghint_t) ghint_t--;
    if (phase == P_GWALK) {
        if (++gwalk_t >= 4) {
            int u = gwalk_who;
            gwalk_t = 0;
            if (u < 10) { gpx[u] = gwx[gwalk_i]; gpy[u] = gwy[gwalk_i]; } else { gex[u - 10] = gwx[gwalk_i]; gey[u - 10] = gwy[gwalk_i]; }
            if (++gwalk_i >= gwalk_n) {
                Actor *a = u < 10 ? &pa[u] : &ea[u - 10];
                if (a->has) a_play(a, L"대기");
                if (u < 10) { gmoved = 1; g_after(); }
                else g_enemy_act(u - 10);
            }
        }
    }
}

/* ---------- 메시지에 맞춘 움직임 ---------- */
int g_msg_ev(Msg *m)
{
    int x, y, i;
    Actor *a;
    switch (m->ev) {
    case EV_PACT: {
        int kind = m->val / 1000;
        const wchar_t *mv = kind == 1 ? L"기술" : kind == 2 ? L"도구" : L"공격";
        a = &pa[m->arg];
        if (a->has && spr_find(&a->ss, mv) < 0) mv = kind == 2 ? L"대기" : L"공격";
        a_play(a, mv);
        mtimer = a->has ? a_len(a, mv) * 55 / 100 : 8;
        if (mtimer < 8) mtimer = 8;
        return 1;
    }
    case EV_EACT:
        a = &ea[m->arg];
        a_play(a, L"공격");
        mtimer = a->has ? a_len(a, L"공격") * 55 / 100 : 8;
        if (mtimer < 8) mtimer = 8;
        return 1;
    case EV_BLINK:
        en[m->arg].blink = 6;
        if (!m->val) { mtimer = 10; return 1; }
        a_play(&ea[m->arg], L"피격");
        g_unit_xy(10 + m->arg, &x, &y);
        pop_add(x, y - 46, m->val, C_WHITE);
        mtimer = 14 - cfg_speed;
        return 1;
    case EV_SHAKE:
        shake = 4;
        if (!m->val) { mtimer = 10; return 1; }
        bp[m->arg].flash = 6;
        a_play(&pa[m->arg], L"피격");
        g_unit_xy(m->arg, &x, &y);
        pop_add(x, y - 46, m->val, C_ORANGE);
        mtimer = 14 - cfg_speed;
        return 1;
    case EV_DIE:
        a = &ea[m->arg];
        en[m->arg].gone = 1;
        if (a->has && spr_find(&a->ss, L"쓰러짐") >= 0) { a_play(a, L"쓰러짐"); en[m->arg].fade = a_len(a, L"쓰러짐") + 8; }
        else en[m->arg].fade = 8;
        mtimer = 16 - cfg_speed;
        return 1;
    case EV_PKO:
        pa[m->arg].ko = 1; a_play(&pa[m->arg], L"쓰러짐");
        return 0;
    case EV_FLASH_P:
        bp[m->arg].flash = 6;
        if (m->val >= 100000) { g_unit_xy(m->arg, &x, &y); pop_add(x, y - 56, m->val, m->val >= 200000 ? C_BLUE : C_GREEN); }
        if (bp[m->arg].tf != pa[m->arg].tf) { int f = pa[m->arg].flip; side_load_party(m->arg); pa[m->arg].flip = f; }
        return 1;
    case EV_WIN:
        for (i = 0; i < S.nparty && i < 4; i++) if (pm(i)->hp > 0) a_play(&pa[i], L"승리");
        return 0;
    }
    return 0;
}

/* ---------- 그리기 ---------- */
static void g_diamond(int cx, int cy, u16 c, int al)
{
    int k;
    for (k = 0; k < TH / 2; k++) {
        int w = (k + 1) * TW / TH;
        blend(cx - w, cy - TH / 2 + k, w * 2, 1, c, al);
        blend(cx - w, cy + TH / 2 - 1 - k, w * 2, 1, c, al);
    }
}
static void g_outline(int cx, int cy, u16 c)
{
    int k;
    for (k = 0; k < TH / 2; k++) {
        int w = (k + 1) * TW / TH;
        fill(cx - w, cy - TH / 2 + k, 2, 1, c); fill(cx + w - 2, cy - TH / 2 + k, 2, 1, c);
        fill(cx - w, cy + TH / 2 - 1 - k, 2, 1, c); fill(cx + w - 2, cy + TH / 2 - 1 - k, 2, 1, c);
    }
}
static int g_unit_pct(void)                     /* 전투 캐릭터 크기 % (시험용: NVSC) */
{
#ifdef RPGDBG
    { extern char *getenv(const char *); const char *e = getenv("NVSC"); if (e) return atoi(e); }
#endif
    return 100;
}
static void g_render(void)
{
    int i, k, c, r, sx = shake ? ((shake & 1) ? 3 : -3) : 0;
    int ord[4 + MAXE], no = 0;
    extern int rpg_field_bg(int sy);
    Img *b = NULL;
    if (rpg_field_bg(g_y0() + GN * TH / 2 + TH / 2)) blend(0, 0, GW, GH, C_BLACK, 70);   /* 던전 그대로 (쿼터뷰) */
    else if ((b = bgname[0] ? img_get(L"bg", bgname, FIT_COVER, GW, GH) : NULL) != NULL) img_draw(b, sx, 0, 1, 256);
    else for (i = 0; i < GH; i++) fill(0, i, GW, 1, RGB565(10 + i / 8, 20 + i / 10, 30 + i / 12));
    /* 바닥 칸 */
    for (r = 0; r < GN; r++) for (c = 0; c < GN; c++) {
        int x, y;
        g_tile_xy(c, r, &x, &y);
        x += sx;
        if (gblock[r][c]) continue;
        g_diamond(x, y, ((c + r) & 1) ? RGB565(20, 26, 44) : RGB565(40, 48, 74), 90);
        if (phase == P_GMOVE && greach[r][c]) g_diamond(x, y, RGB565(60, 140, 255), 120);
        g_outline(x, y, RGB565(110, 120, 160));
    }
    if (phase == P_GTGT) for (r = 0; r < GN; r++) for (c = 0; c < GN; c++) {
        int x, y;
        g_tile_xy(c, r, &x, &y);
        if (grange[r][c]) g_diamond(x + sx, y, gt_side == 0 ? RGB565(200, 60, 60) : RGB565(60, 190, 110), 90);    /* 닿는 칸 */
        if (gaoe[r][c]) g_diamond(x + sx, y, RGB565(255, 190, 60), 150 + ((tickn & 4) ? 40 : 0));                 /* 맞는 범위 */
        if (gt_ok && c == gcx && r == gcy) g_outline(x + sx, y, (tickn & 2) ? C_WHITE : C_YEL);
    }
    if (phase == P_GCMD || phase == P_GMOVE || phase == P_GTGT || phase == P_SKILL || phase == P_ITEM) {   /* 지금 차례인 사람 발밑 */
        int x, y; g_tile_xy(gpx[actor], gpy[actor], &x, &y); g_diamond(x + sx, y, RGB565(255, 220, 90), 90 + ((tickn & 4) ? 40 : 0));
    }
    if (phase == P_GMOVE) { int x, y; g_tile_xy(gcx, gcy, &x, &y); g_outline(x + sx, y, (tickn & 2) ? C_WHITE : C_YEL); }
    /* 사람: 뒤(위)부터 */
    for (i = 0; i < S.nparty && i < 4; i++) ord[no++] = i;
    for (i = 0; i < nen; i++) ord[no++] = 10 + i;
    for (i = 0; i < no; i++) for (k = i + 1; k < no; k++) {
        int xi, yi, xk, yk;
        g_unit_xy(ord[i], &xi, &yi); g_unit_xy(ord[k], &xk, &yk);
        if (yk < yi) { int t = ord[i]; ord[i] = ord[k]; ord[k] = t; }
    }
    for (k = 0; k < no; k++) {
        int u = ord[k], x, y;
        g_unit_xy(u, &x, &y);
        x += sx;
        if (u >= 10) {
            int j = u - 10, al = 256, hh = boss ? 104 : 70, sc;
            Actor *a = &ea[j];
            BEnemy *e = &en[j];
            u16 fl = (e->blink & 1) ? C_WHITE : 0;
            if (e->gone) { if (!e->fade) continue; if (e->fade < 8) al = e->fade * 32; fl = e->fade < 8 ? C_RED : 0; }
            for (i = -6; i <= 6; i++) blend(x - (36 - i * i) / 2, y + 2 + i / 3, 36 - i * i, 1, C_BLACK, 70);
            if (a->has) {
                int h = a->ss.height ? a->ss.height : 80;
                sc = h > hh ? hh * 256 / h : 256;
                sc = sc * g_unit_pct() / 100;
                spr_draw_s(&a->ss, a->ai, spr_frame_at(&a->ss, a->ai, a->t, NULL), x, y + 4, sc, al, a->flip, fl, 0);
                e->h = h * sc / 256;
            } else if (a->im) {
                sc = a->im->h > hh ? hh * 256 / a->im->h : 256;
                img_draw_sub_s(a->im, 0, 0, a->im->w, a->im->h, x - a->im->w * sc / 512, y + 4 - a->im->h * sc / 256, sc, al, 0, fl, 0);
                e->h = a->im->h * sc / 256;
            }
            if (e->alive) {                      /* 작은 HP 막대 */
                int f = e->mhp > 0 ? e->hp * 26 / e->mhp : 0;
                fill(x - 14, y + 7, 28, 4, C_BLACK); fill(x - 13, y + 8, f, 2, RGB565(240, 80, 110));
            }
            if (phase == P_GTGT && gaoe[gey[j]][gex[j]] && gt_side == 0) {
                int q, ty = y - e->h - 12 - ((tickn >> 1) & 3);
                for (q = 0; q < 7; q++) fill(x - 7 + q, ty + q, 15 - q * 2, 1, C_YEL);
            }
        } else {
            Actor *a = &pa[u];
            u16 fl = (bp[u].flash & 1) ? C_WHITE : 0;
            for (i = -5; i <= 5; i++) blend(x - (30 - i * i) / 2, y + 2 + i / 3, 30 - i * i, 1, C_BLACK, 70);
            if (a->has) spr_draw_s(&a->ss, a->ai, spr_frame_at(&a->ss, a->ai, a->t, NULL), x, y + 4, 150 * g_unit_pct() / 100, 256, a->flip, fl, 0);
            else if (a->im) img_draw_sub(a->im, 0, 0, a->im->w, a->im->h, x - 20, y - 40, 256, 0, fl, pm(u)->hp <= 0 ? 2 : 0);
            if ((phase == P_GTGT && gt_side && gaoe[gpy[u]][gpx[u]]) || ((phase == P_GCMD || phase == P_GMOVE) && actor == u)) {
                int q, ty = y - 76 - ((tickn >> 1) & 3);
                for (q = 0; q < 6; q++) fill(x - 6 + q, ty + q, 13 - q * 2, 1, phase == P_GTGT ? C_YEL : C_WHITE);
            }
        }
    }
    /* 숫자 */
    for (i = 0; i < 8; i++) if (pops[i].t) {
        wchar_t t[16];
        int v = pops[i].val, py = pops[i].y - (pops[i].t < 8 ? pops[i].t * 2 : 16);
        if (v == -1) w_cpy(t, L"MISS", 16);
        else w_fmt(t, 16, L"%d", v >= 200000 ? v - 200000 : v >= 100000 ? v - 100000 : v);
        if (ui_skin() && v != -1 && v < 100000) sk_num(pops[i].x, py - 8, v, pops[i].col == C_ORANGE, 1, 256);
        else draw_num(pops[i].x, py, t, pops[i].col);
    }
    if (flashall) blend(0, 0, GW, GH, flash_col ? flash_col : C_WHITE, flashall * 40);
    /* 위: 메시지 / 안내 */
    if ((phase == P_MSG || phase == P_END) && nmwin) {
        int nl = endstate ? nmwin : 1, st = nmwin - nl;
        win(4, 3, GW - 8, 8 + nl * 18);
        for (i = 0; i < nl; i++) text(GW / 2, 7 + i * 18, mwin[st + i], C_WHITE, T_MID | T_SHADOW | T_CENTER);
    } else if (ghint_t) { win(4, 3, GW - 8, 24); text(GW / 2, 7, ghint, C_YEL, T_MID | T_SHADOW | T_CENTER); }
    else if (phase == P_GMOVE) ui_tab(4, 4, L"갈 칸을 누르세요");
    else if (phase == P_GTGT) {
        wchar_t t[64]; int em, pmk, n = 0, i2;
        g_hits(&em, &pmk);
        for (i2 = 0; i2 < 8; i2++) n += ((gt_side == 0 ? em : pmk) >> i2) & 1;
        w_fmt(t, 64, L"%s · 대상 %d  (같은 칸을 한 번 더 = 결정)", gt_kind == A_ATK ? L"일반공격" : gt_s->name, n);
        ui_tab(4, 4, t);
    }
    else if (phase == P_GCMD) {
        wchar_t t[64];
        w_fmt(t, 64, L"%s 차례%s", p_name(actor), gmoved && !gacted ? L" · 이동함" : gacted ? L" · 행동함" : L"");
        ui_tab(4, 4, t);
    }
    /* 오른쪽: 행동 목록 (차례인 사람) */
    if (phase == P_GCMD) {
        static const wchar_t *nm[8] = { L"이동", L"공격", L"도구", L"대기", L"도망", L"일반공격", L"스킬", L"돌아가기" };
        int x = GW - 112, y = 28, k2;
        g_build_menu();
        win(x, y, 108, 26 + ngmi * 21);
        text(x + 54, y + 4, gmenu ? L"공격" : p_name(actor), C_YEL, T_CENTER | T_SHADOW);
        for (k2 = 0; k2 < ngmi; k2++) {
            int ry = y + 22 + k2 * 21, off = g_item_off(gmi[k2]);
            wchar_t t[32];
            if (k2 == gsel) win_sel(x + 4, ry, 100, 20);
            if (gmi[k2] == GI_NORMAL) w_fmt(t, 32, L"일반공격 x%d", g_combo(actor)); else w_cpy(t, nm[gmi[k2]], 32);
            text(x + 14, ry + 3, t, off ? C_GRAY : C_WHITE, T_SHADOW);
        }
    }
    /* 결정 / 취소 단추 (칸 고를 때) */
    if (phase == P_GTGT || phase == P_GMOVE) {
        int y = sk_plate_y() - 28;
        if (phase == P_GTGT) { win(GW - 140, y, 66, 24); text(GW - 107, y + 5, L"결정", gt_ok ? C_YEL : C_GRAY, T_CENTER | T_SHADOW); }
        win(GW - 70, y, 66, 24); text(GW - 37, y + 5, L"취소", C_WHITE, T_CENTER | T_SHADOW);
    }
    if (phase == P_SKILL || phase == P_ITEM) draw_list();
    sk_party();
}

/* ---------- 키 ---------- */
static void g_cursor_move(int k)
{
    int c = gcx + (k == K_RIGHT) - (k == K_LEFT), r = gcy + (k == K_DOWN) - (k == K_UP);
    if (c < 0 || r < 0 || c >= GN || r >= GN) return;
    gcx = c; gcy = r; se_cur();
}
static void g_target_move(int k)
{
    int c = gcx + (k == K_RIGHT) - (k == K_LEFT), r = gcy + (k == K_DOWN) - (k == K_UP);
    if (c < 0 || r < 0 || c >= GN || r >= GN) return;
    gcx = c; gcy = r; gt_ok = grange[r][c]; g_calc_aoe(); se_cur();
}
static int g_key(int k)
{
    if (k == K_SOFTR) k = K_OK;
    if (k == K_SOFTL) k = K_BACK;
    switch (phase) {
    case P_GCMD:
        g_build_menu();
        if (k == K_UP) { gsel = (gsel + ngmi - 1) % ngmi; se_cur(); }
        else if (k == K_DOWN) { gsel = (gsel + 1) % ngmi; se_cur(); }
        else if (k == K_OK) g_menu_do(gmi[gsel]);
        else if (k == K_BACK) { if (gmenu) { se_cancel(); g_open_menu(0); gsel = 1; } }
        else if (k == K_SQR) g_menu_do(GI_MOVE);
        else if (k == K_TRI) g_menu_do(GI_SKILL);
        else if (k == K_MENU) g_menu_do(GI_WAIT);
        return 1;
    case P_GMOVE:
        if (k >= K_UP && k <= K_RIGHT) g_cursor_move(k);
        else if (k == K_OK || k == K_SQR) {
            if (!greach[gcy][gcx] || (gcx == gpx[actor] && gcy == gpy[actor])) { se_cancel(); return 1; }
            se_ok(); g_walk_to(actor, gcx, gcy);
        } else if (k == K_BACK) { se_cancel(); g_open_menu(0); }
        return 1;
    case P_GTGT:
        if (k >= K_UP && k <= K_RIGHT) g_target_move(k);
        else if (k == K_OK) g_target_ok();
        else if (k == K_BACK) { se_cancel(); if (gt_back == P_GCMD) g_open_menu(gmenu); else phase = gt_back; }
        return 1;
    case P_SKILL: case P_ITEM:
        if (k == K_BACK) { se_cancel(); g_open_menu(phase == P_SKILL ? 1 : 0); return 1; }
        if (k == K_OK) {
            int id = lst[lsel];
            Skill *s = phase == P_SKILL ? &skills[id] : &items[id];
            if (phase == P_SKILL && pm(actor)->sp < s->sp) { se_cancel(); return 1; }
            se_ok();
            plan[actor].kind = phase == P_SKILL ? A_SKILL : A_ITEM; plan[actor].sk = id;
            g_target_start(plan[actor].kind, phase);
            return 1;
        }
        return 0;
    case P_GWALK: case P_GAFTER:
        return 1;
    }
    return 0;
}

/* ---------- 터치 ---------- */
static int fdiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
static void g_scr2tile(int x, int y, int *c, int *r)
{
    int dx = x - GW / 2, dy = y - g_y0();
    *c = fdiv(dx * TH + dy * TW, TW * TH);
    *r = fdiv(dy * TW - dx * TH, TW * TH);
}
/* 화면에서 누른 사람 (몸 그림 범위) */
static int g_hit_unit(int x, int y)
{
    int i, best = -1, bd = 1 << 30;
    for (i = 0; i < S.nparty && i < 4; i++) {
        int ux, uy, d; g_unit_xy(i, &ux, &uy);
        if (x >= ux - 18 && x < ux + 18 && y >= uy - 62 && y < uy + 8) { d = (x - ux) * (x - ux) + (y - uy + 28) * (y - uy + 28); if (d < bd) { bd = d; best = i; } }
    }
    for (i = 0; i < nen; i++) if (en[i].alive) {
        int ux, uy, d, h = en[i].h > 20 ? en[i].h : 40; g_unit_xy(10 + i, &ux, &uy);
        if (x >= ux - 24 && x < ux + 24 && y >= uy - h && y < uy + 8) { d = (x - ux) * (x - ux) + (y - uy + h / 2) * (y - uy + h / 2); if (d < bd) { bd = d; best = 10 + i; } }
    }
    return best;
}
static int g_tap(int x, int y)
{
    int c, r, u;
#ifdef RPGDBG
    fprintf(stderr, "gtap %d %d ph=%d\n", x, y, phase);
#endif
    if (phase == P_MSG) { mtimer = 0; return 1; }
    if (phase == P_SKILL || phase == P_ITEM) {
        int ly = GH - 50 - 106, ry = ly + 22;
        if (y < ly) { se_cancel(); g_open_menu(phase == P_SKILL ? 1 : 0); return 1; }
        if (y >= ry && y < ry + 4 * 18) {
            int rr = ltop + (y - ry) / 18;
            if (rr < nlst) { if (rr == lsel) g_key(K_OK); else { lsel = rr; se_cur(); } }
        } else if (y >= ry + 4 * 18) { if (ltop + 4 < nlst) { ltop++; if (lsel < ltop) lsel = ltop; } }
        else if (ltop > 0) { ltop--; if (lsel >= ltop + 4) lsel = ltop + 3; }
        return 1;
    }
    if (phase == P_GWALK || phase == P_GAFTER || phase == P_END) return 1;
    /* 결정 / 취소 단추 */
    if (phase == P_GTGT || phase == P_GMOVE) {
        int by = sk_plate_y() - 28;
        if (y >= by - 4 && y < by + 28) {
            if (x >= GW - 74) { se_cancel(); if (phase == P_GMOVE || gt_back == P_GCMD) g_open_menu(phase == P_GMOVE ? 0 : gmenu); else phase = gt_back; return 1; }
            if (phase == P_GTGT && x >= GW - 144) { g_target_ok(); return 1; }
        }
    }
    if (y >= sk_plate_y() - 2) return 1;          /* 얼굴판 */
    /* 오른쪽 행동 목록 */
    if (phase == P_GCMD) {
        int mx = GW - 112, my = 28;
        g_build_menu();
        if (x >= mx - 4 && y >= my + 18 && y < my + 22 + ngmi * 21 + 2) {
            int k = (y - my - 22) / 21;
            if (k < 0) k = 0; if (k >= ngmi) k = ngmi - 1;
            gsel = k; g_menu_do(gmi[k]);
            return 1;
        }
    }
    u = g_hit_unit(x, y);
    g_scr2tile(x, y, &c, &r);
    if (phase == P_GTGT) {
        if (u >= 0) { int uc, ur; g_pos(u, &uc, &ur); if (grange[ur][uc]) { c = uc; r = ur; } }
        g_target_tile(c, r);
        return 1;
    }
    if (phase == P_GMOVE) {
        if (c >= 0 && r >= 0 && c < GN && r < GN && greach[r][c] && !(c == gpx[actor] && r == gpy[actor])) { gcx = c; gcy = r; se_ok(); g_walk_to(actor, c, r); }
        else { se_cancel(); g_open_menu(0); }
        return 1;
    }
    if (phase == P_GCMD) {
        /* 바로가기: 붙어 있는 적을 누르면 일반공격, 갈 수 있는 빈 칸을 누르면 이동 */
        if (u >= 10 && !gacted && g_cheb(actor, u) <= 1) { plan[actor].kind = A_ATK; plan[actor].tgt = u - 10; se_ok(); g_exec_plan(); return 1; }
        if (u < 0 && c >= 0 && r >= 0 && c < GN && r < GN && !gmoved) {
            g_reach(actor, 3);
            if (greach[r][c] && !(c == gpx[actor] && r == gpy[actor])) { se_ok(); g_walk_to(actor, c, r); }
            return 1;
        }
    }
    return 1;
}

/* 시험용 자동 조작 (하네스) */
int battle_autokey(void)
{
    int i;
    if (bload) return -1;
    if (!grid) return K_OK;
    if (phase == P_GCMD) {
        if (!gacted) for (i = 0; i < nen; i++) if (en[i].alive && g_cheb(actor, 10 + i) <= 1) { plan[actor].kind = A_ATK; plan[actor].tgt = i; g_exec_plan(); return -1; }
        if (!gmoved) {
            int t = -1, bd = 99, c, r, bc = -1, br = -1, bb = 999;
            for (i = 0; i < nen; i++) if (en[i].alive) { int d = g_man(actor, 10 + i); if (d < bd) { bd = d; t = i; } }
            g_reach(actor, 3);
            for (r = 0; r < GN; r++) for (c = 0; c < GN; c++) if (greach[r][c] && t >= 0) { int d = iabs(c - gex[t]) + iabs(r - gey[t]); if (d < bb && d > 0) { bb = d; bc = c; br = r; } }
            if (bc >= 0 && !(bc == gpx[actor] && br == gpy[actor])) {
                static int tries, lastu = -1, lastc;
                if (lastu == actor && lastc == gcur) tries++; else { tries = 0; lastu = actor; lastc = gcur; }
                if (tries < 3) { g_walk_to(actor, bc, br); if (phase == P_GWALK) return -1; }
                gmoved = 1;                       /* 못 걸음: 이동은 건너뜀 */
            }
        }
        g_menu_do(GI_WAIT); return -1;
    }
    if (phase == P_GTGT) return K_OK;
    if (phase == P_GMOVE) return K_BACK;
    if (phase == P_GWALK || phase == 24) return -1;
    return K_OK;
}

int battle_list_open(void) { return phase == P_SKILL || phase == P_ITEM; }

int battle_hits(void) { return b_hits; }
#ifdef RPGDBG
void battle_dbg(void)
{
    int i;
    fprintf(stderr, "BDBG phase %d ret %d actor %d gcur %d ngord %d moved %d acted %d nmq %d grid %d walk who%d n%d i%d t%d side%d endstate%d\n", phase, ret_phase, actor, gcur, ngord, gmoved, gacted, nmq, grid, gwalk_who, gwalk_n, gwalk_i, gwalk_t, side, endstate);
    for (i = 0; i < nen; i++) fprintf(stderr, "  en%d alive %d hp %d at %d,%d\n", i, en[i].alive, en[i].hp, gex[i], gey[i]);
    for (i = 0; i < S.nparty && i < 4; i++) fprintf(stderr, "  p%d alive %d at %d,%d\n", i, p_alive(i), gpx[i], gpy[i]);
}
#endif
