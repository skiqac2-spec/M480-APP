/* ---------- 쿼터뷰 격자 전투 (game.txt: 전투방식 = 쿼터뷰) ----------
   battle.c 끝에서 포함. 한 사람씩 차례로: □ 이동, ○ 공격, △ 기술, × 도구, START 대기, SELECT 도망 */
#define GN 7
#define TW 40
#define TH 20
enum { P_GCMD = 20, P_GMOVE, P_GWALK, P_GTGT, P_GAFTER };
static int gpx[4], gpy[4], gex[MAXE], gey[MAXE];
static int gord[4 + MAXE], ngord, gcur, gmoved, gacted, gbar;
static int gcx, gcy;
static u8 greach[GN][GN], gblock[GN][GN];
static signed char gpar[GN][GN];
static int gtg[12], ngtg, gtsel, gtg_back;
static int gwalk_who, gwalk_n, gwalk_i, gwalk_t, gwx[GN * GN], gwy[GN * GN];
static wchar_t ghint[48];
static int ghint_t;
static const wchar_t *gbar_n[6] = { L"이동", L"공격", L"기술", L"도구", L"대기", L"도망" };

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
    ngord = 0;
    for (i = 0; i < S.nparty && i < 4; i++) if (p_alive(i)) { gord[ngord] = i; sp[ngord++] = g_spd(i) * (90 + rnd(20)); }
    for (i = 0; i < nen; i++) if (en[i].alive) { gord[ngord] = 10 + i; sp[ngord++] = g_spd(10 + i) * (90 + rnd(20)); }
    for (i = 0; i < ngord; i++) for (k = i + 1; k < ngord; k++) if (sp[k] > sp[i]) { int t = sp[i]; sp[i] = sp[k]; sp[k] = t; t = gord[i]; gord[i] = gord[k]; gord[k] = t; }
    for (i = 0; i < S.nparty; i++) if (bp[i].bt > 0 && --bp[i].bt == 0) bp[i].atkb = bp[i].defb = 0;
    gcur = -1;
}
static void g_enemy(int j);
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
            actor = u; gmoved = gacted = 0; gbar = 1; bp[u].defend = 0;
            gcx = gpx[u]; gcy = gpy[u];
            phase = P_GCMD;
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
    if (ngord && gcur >= 0 && gord[gcur] < 10 && p_alive(actor) && !(gmoved && gacted)) { phase = P_GCMD; gbar = gmoved ? 4 : 0; gcx = gpx[actor]; gcy = gpy[actor]; return; }
    g_next();
}
static void g_exec(void)
{
    plan[actor].who = actor;
    if (plan[actor].tgt >= 0 && plan[actor].kind == A_ATK) g_face(actor, 10 + plan[actor].tgt);
    force_tgt = -1; force_skill = 0;
    do_act(&plan[actor]);
    gacted = 1;
    if (nmq) { phase = P_MSG; ret_phase = P_GAFTER; } else g_after();
}

/* ---------- 대상 고르기 ---------- */
static int g_range_ok(int kind, Skill *s, int t)
{
    if (kind == A_ATK) return g_cheb(actor, t) <= 1;
    if (t >= 10) return s->magic || kind == A_ITEM ? g_man(actor, t) <= 3 : g_cheb(actor, t) <= 1;
    return kind == A_ITEM ? g_cheb(actor, t) <= 1 : g_man(actor, t) <= 3;
}
static void g_targets(int kind, Skill *s)
{
    int i, tg = kind == A_ATK ? TG_ENEMY : s->target;
    ngtg = 0;
    if (tg == TG_ENEMY) { for (i = 0; i < nen; i++) if (en[i].alive && g_range_ok(kind, s, 10 + i)) gtg[ngtg++] = 10 + i; }
    else if (tg == TG_ALLY) { for (i = 0; i < S.nparty && i < 4; i++) if (p_alive(i) && g_range_ok(kind, s, i)) gtg[ngtg++] = i; }
    else if (tg == TG_DEAD) { for (i = 0; i < S.nparty && i < 4; i++) if (!p_alive(i) && g_range_ok(kind, s, i)) gtg[ngtg++] = i; }
}
/* kind: A_ATK / A_SKILL / A_ITEM (plan[actor] 에 이미 종류·번호가 들어 있음) */
static void g_pick(int kind, int back)
{
    Skill *s = kind == A_SKILL ? &skills[plan[actor].sk] : kind == A_ITEM ? &items[plan[actor].sk] : NULL;
    int tg = kind == A_ATK ? TG_ENEMY : s->target;
    gtg_back = back;
    if (tg == TG_ENEMIES || tg == TG_ALLIES || tg == TG_SELF) { plan[actor].tgt = tg == TG_SELF ? actor : 0; g_exec(); return; }
    g_targets(kind, s);
    if (!ngtg) { g_hint(tg == TG_ENEMY ? L"닿는 곳에 적이 없습니다 (먼저 이동)" : L"닿는 곳에 대상이 없습니다"); phase = P_GCMD; return; }
    gtsel = 0;
    {   /* 가장 가까운 것부터 */
        int i, b = 0, bd = 99;
        for (i = 0; i < ngtg; i++) { int d = g_man(actor, gtg[i]); if (d < bd) { bd = d; b = i; } }
        gtsel = b;
    }
    phase = P_GTGT;
}
static void g_tgt_ok(void)
{
    int t = gtg[gtsel];
    se_ok();
    plan[actor].tgt = t >= 10 ? t - 10 : t;
    g_exec();
}

/* ---------- 명령 ---------- */
static void g_cmd(int c)
{
    gbar = c;
    switch (c) {
    case 0:
        if (gmoved) { g_hint(L"이번 차례에는 이미 움직였습니다"); return; }
        g_reach(actor, 3);
        gcx = gpx[actor]; gcy = gpy[actor];
        se_ok(); phase = P_GMOVE; return;
    case 1:
        if (gacted) { g_hint(L"이번 차례에는 이미 행동했습니다"); return; }
        plan[actor].kind = A_ATK; plan[actor].sk = 0; se_ok(); g_pick(A_ATK, P_GCMD); return;
    case 2:
        if (gacted) { g_hint(L"이번 차례에는 이미 행동했습니다"); return; }
        nlst = skill_list(pm(actor), lst);
        if (!nlst) { g_hint(L"쓸 수 있는 기술이 없습니다"); return; }
        lsel = ltop = 0; se_ok(); phase = P_SKILL; return;
    case 3: {
        int i;
        if (gacted) { g_hint(L"이번 차례에는 이미 행동했습니다"); return; }
        nlst = 0;
        for (i = 0; i < S.ninv; i++) if (S.inv[i].n > 0) lst[nlst++] = S.inv[i].item;
        if (!nlst) { g_hint(L"도구가 없습니다"); return; }
        lsel = ltop = 0; se_ok(); phase = P_ITEM; return;
    }
    case 4:                                         /* 대기: 행동 안 했으면 방어 */
        se_ok();
        if (!gacted) bp[actor].defend = 1;
        g_next(); return;
    case 5: {
        int i, ps = 0, es = 0, ok;
        if (noesc) { g_hint(L"이 싸움에서는 도망칠 수 없습니다"); return; }
        if (gacted) { g_hint(L"이번 차례에는 이미 행동했습니다"); return; }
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
static int g_is_tgt(int u) { int i; for (i = 0; i < ngtg; i++) if (gtg[i] == u) return 1; return 0; }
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
    if (phase == P_GTGT) for (i = 0; i < ngtg; i++) { int x, y; g_pos(gtg[i], &c, &r); g_tile_xy(c, r, &x, &y); g_diamond(x + sx, y, gtg[i] >= 10 ? RGB565(255, 70, 70) : RGB565(70, 230, 120), 130); }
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
            if (phase == P_GTGT && gtg[gtsel] == u) {
                int q, ty = y - e->h - 12 - ((tickn >> 1) & 3);
                for (q = 0; q < 7; q++) fill(x - 7 + q, ty + q, 15 - q * 2, 1, C_YEL);
            }
        } else {
            Actor *a = &pa[u];
            u16 fl = (bp[u].flash & 1) ? C_WHITE : 0;
            for (i = -5; i <= 5; i++) blend(x - (30 - i * i) / 2, y + 2 + i / 3, 30 - i * i, 1, C_BLACK, 70);
            if (a->has) spr_draw_s(&a->ss, a->ai, spr_frame_at(&a->ss, a->ai, a->t, NULL), x, y + 4, 150, 256, a->flip, fl, 0);
            else if (a->im) img_draw_sub(a->im, 0, 0, a->im->w, a->im->h, x - 20, y - 40, 256, 0, fl, pm(u)->hp <= 0 ? 2 : 0);
            if ((phase == P_GTGT && gtg[gtsel] == u) || ((phase == P_GCMD || phase == P_GMOVE) && actor == u)) {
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
    else if (phase == P_GMOVE) ui_tab(4, 4, L"어디로? (○ 결정  × 취소)");
    else if (phase == P_GTGT) { int t = gtg[gtsel]; ui_tab(4, 4, t >= 10 ? en[t - 10].name : p_name(t)); }
    else if (phase == P_GCMD) {
        wchar_t t[64];
        w_fmt(t, 64, L"%s 차례%s", p_name(actor), gmoved && !gacted ? L" · 이동함" : gacted ? L" · 행동함" : L"");
        ui_tab(4, 4, t);
    }
    /* 아래: 명령줄 + 얼굴판 */
    if (phase == P_GCMD || phase == P_GMOVE || phase == P_GTGT) {
        static const int bimg[6] = { 3, 0, 1, 2, -1, -1 };    /* □ ○ △ × */
        int y = sk_plate_y() - 26, cw = (GW - 4) / 6;
        win(1, y - 3, GW - 2, 25);
        for (i = 0; i < 6; i++) {
            int x = 3 + i * cw, dis = (i == 0 && gmoved) || (i >= 1 && i <= 3 && gacted) || (i == 5 && (noesc || gacted));
            Img *bi = bimg[i] >= 0 ? ui_img(bimg[i] == 0 ? L"btn0" : bimg[i] == 1 ? L"btn1" : bimg[i] == 2 ? L"btn2" : L"btn3") : NULL;
            if (i == gbar && phase == P_GCMD) win_sel(x, y, cw - 2, 19);
            if (bi) img_draw_sub(bi, bimg[i] == 3 ? bi->w - 19 : 0, 0, 19, bi->h, x + 1, y + (19 - bi->h) / 2, dis ? 110 : 256, 0, 0, 0);
            text(bi ? x + 21 : x + cw / 2, y + 2, gbar_n[i], dis ? C_GRAY : RGB565(200, 210, 235), bi ? T_SHADOW : (T_SHADOW | T_CENTER));
        }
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
static int g_key(int k)
{
    if (k == K_SOFTR) k = K_OK;
    if (k == K_SOFTL) k = K_BACK;
    switch (phase) {
    case P_GCMD:
        if (k == K_SQR) g_cmd(0);
        else if (k == K_OK) g_cmd(gbar);
        else if (k == K_TRI) g_cmd(2);
        else if (k == K_BACK) g_cmd(3);
        else if (k == K_MENU) g_cmd(4);
        else if (k == K_LOG) g_cmd(5);
        else if (k == K_LEFT || k == K_UP) { gbar = (gbar + 5) % 6; se_cur(); }
        else if (k == K_RIGHT || k == K_DOWN) { gbar = (gbar + 1) % 6; se_cur(); }
        return 1;
    case P_GMOVE:
        if (k >= K_UP && k <= K_RIGHT) g_cursor_move(k);
        else if (k == K_OK || k == K_SQR) {
            if (!greach[gcy][gcx] || (gcx == gpx[actor] && gcy == gpy[actor])) { se_cancel(); return 1; }
            se_ok(); g_walk_to(actor, gcx, gcy);
        } else if (k == K_BACK) { phase = P_GCMD; se_cancel(); }
        return 1;
    case P_GTGT:
        if (k == K_LEFT || k == K_UP) { gtsel = (gtsel + ngtg - 1) % ngtg; se_cur(); }
        else if (k == K_RIGHT || k == K_DOWN) { gtsel = (gtsel + 1) % ngtg; se_cur(); }
        else if (k == K_OK) g_tgt_ok();
        else if (k == K_BACK) { phase = gtg_back; se_cancel(); }
        return 1;
    case P_SKILL: case P_ITEM:
        if (k == K_BACK) { phase = P_GCMD; se_cancel(); return 1; }
        if (k == K_OK) {
            int id = lst[lsel];
            Skill *s = phase == P_SKILL ? &skills[id] : &items[id];
            if (phase == P_SKILL && pm(actor)->sp < s->sp) { se_cancel(); return 1; }
            se_ok();
            plan[actor].kind = phase == P_SKILL ? A_SKILL : A_ITEM; plan[actor].sk = id;
            g_pick(plan[actor].kind, phase);
            return 1;
        }
        return 0;                                   /* 위아래는 원래 목록 처리 */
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
    if (phase == P_MSG) { mtimer = 0; return 1; }
    if (phase == P_SKILL || phase == P_ITEM) {
        int ly = GH - 50 - 106, ry = ly + 22;
        if (y < ly) { phase = P_GCMD; se_cancel(); return 1; }
        if (y >= ry && y < ry + 4 * 18) {
            int rr = ltop + (y - ry) / 18;
            if (rr < nlst) { if (rr == lsel) g_key(K_OK); else { lsel = rr; se_cur(); } }
        } else if (y >= ry + 4 * 18) { if (ltop + 4 < nlst) { ltop++; if (lsel < ltop) lsel = ltop; } }
        else if (ltop > 0) { ltop--; if (lsel >= ltop + 4) lsel = ltop + 3; }
        return 1;
    }
    if (phase == P_GWALK || phase == P_GAFTER || phase == P_END) return 1;
    {   /* 명령줄 */
        int by = sk_plate_y() - 26;
        if ((phase == P_GCMD || phase == P_GMOVE || phase == P_GTGT) && y >= by - 4 && y < by + 22) {
            int i = (x - 3) / ((GW - 4) / 6);
            if (i < 0) i = 0; if (i > 5) i = 5;
            phase = P_GCMD; g_cmd(i);
            return 1;
        }
        if (y >= sk_plate_y() - 2) return 1;      /* 얼굴판 */
    }
    u = g_hit_unit(x, y);
    g_scr2tile(x, y, &c, &r);
    if (phase == P_GTGT) {
        int i;
        for (i = 0; i < ngtg; i++) if (gtg[i] == u) { if (gtsel == i) g_tgt_ok(); else { gtsel = i; se_cur(); } return 1; }
        phase = gtg_back; se_cancel();
        return 1;
    }
    if (phase == P_GMOVE) {
        if (c >= 0 && r >= 0 && c < GN && r < GN && greach[r][c] && !(c == gpx[actor] && r == gpy[actor])) { gcx = c; gcy = r; se_ok(); g_walk_to(actor, c, r); }
        else { phase = P_GCMD; se_cancel(); }
        return 1;
    }
    if (phase == P_GCMD) {
        /* 적을 누르면 바로 공격 (닿으면), 빈 칸을 누르면 바로 이동 */
        if (u >= 10) {
            if (gacted) { g_hint(L"이번 차례에는 이미 행동했습니다"); return 1; }
            if (g_cheb(actor, u) <= 1) { plan[actor].kind = A_ATK; plan[actor].tgt = u - 10; se_ok(); g_exec(); }
            else g_hint(L"너무 멉니다 (□ 이동으로 다가가세요)");
            return 1;
        }
        if (u < 0 && c >= 0 && r >= 0 && c < GN && r < GN && !gmoved) {
            g_reach(actor, 3);
            if (greach[r][c] && !(c == gpx[actor] && r == gpy[actor])) { se_ok(); g_walk_to(actor, c, r); }
            else g_hint(L"그곳까지는 갈 수 없습니다");
            return 1;
        }
    }
    return 1;
}

/* 시험용 자동 조작 (하네스) */
int battle_autokey(void)
{
    int i;
    if (!grid) return K_OK;
    if (phase == P_GCMD) {
        if (!gacted) for (i = 0; i < nen; i++) if (en[i].alive && g_cheb(actor, 10 + i) <= 1) { gbar = 1; return K_OK; }
        if (!gmoved) {
            int t = -1, bd = 99, c, r, bc = -1, br = -1, bb = 999;
            for (i = 0; i < nen; i++) if (en[i].alive) { int d = g_man(actor, 10 + i); if (d < bd) { bd = d; t = i; } }
            g_reach(actor, 3);
            for (r = 0; r < GN; r++) for (c = 0; c < GN; c++) if (greach[r][c] && t >= 0) { int d = iabs(c - gex[t]) + iabs(r - gey[t]); if (d < bb && d > 0) { bb = d; bc = c; br = r; } }
            if (bc >= 0 && !(bc == gpx[actor] && br == gpy[actor])) { g_walk_to(actor, bc, br); return -1; }
        }
        return K_MENU;
    }
    if (phase == P_GTGT) return K_OK;
    if (phase == P_GMOVE) return K_BACK;
    if (phase == P_GWALK || phase == 24) return -1;
    return K_OK;
}
