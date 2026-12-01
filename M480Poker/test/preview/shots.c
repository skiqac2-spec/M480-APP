/* 리눅스 화면 미리보기: 여러 장면을 PNG 로 저장
 * 빌드: make shots  (libcairo2-dev, Noto Sans CJK 글꼴 필요) */
#define PREVIEW_LINUX 1
#include "../../src/poker.c"

static cairo_surface_t *surf;
static struct DCs dcs;

static void shot(const char *name)
{
    char path[256];
    render();
    cairo_surface_flush(surf);
    sprintf(path, "shots/%s.png", name);
    cairo_surface_write_to_png(surf, path);
}
static void wait_ms(int ms) { usleep(ms * 1000); }
static void sim_until_idle(void)
{
    int guard = 0;
    for (;;) {
        wait_ms(30);
        tick();
        if (++guard > 600) break;
        if (g_phase == PH_END) { if (!anims_busy()) break; continue; }
        if (g_phase == PH_ACT && !is_cpu(g_cur) && !anims_busy()) break;
    }
}

int main(int argc, char **argv)
{
    int seed = argc > 1 ? atoi(argv[1]) : 7;
    surf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, GW, GH);
    dcs.cr = cairo_create(surf);
    cairo_set_antialias(dcs.cr, CAIRO_ANTIALIAS_NONE);
    memdc = &dcs;
    fTiny = shim_font(11, 0); fSmall = shim_font(12, 0); fMid = shim_font(15, 1);
    fBig = shim_font(18, 1); fHuge = shim_font(26, 1); fRank = shim_font(17, 1);
    dcs.font = fSmall; dcs.br = (HBRUSH)GetStockObject(BLACK_BRUSH); dcs.pen = (HPEN)GetStockObject(NULL_PEN);
    settings_default();
    S.win = 3; S.lose = 2; S.draw = 1;
    srand(seed);

    shot("1_title");
    g_screen = SC_SETTINGS; shot("2_settings");
    g_screen = SC_RULES; shot("3_rules");
    S.players = 4; S.human[2] = 1;
    g_screen = SC_SETUP; shot("4_setup");
    S.human[2] = 0;
    {
        int np, v;
        for (v = 0; v < 2; v++)
        for (np = 2; np <= 4; np++) {
            char nm[32];
            int k;
            S.view = v; S.players = np; S.deck = (np == 4) ? 2 : 0;
            start_game();
            sim_until_idle();
            sprintf(nm, "5_v%d_%dp_turn1", v, np); shot(nm);
            for (k = 0; k < 3; k++) { do_action(k == 0 ? ACT_SWAP : (k == 1 ? ACT_REVEAL : ACT_SWAP)); sim_until_idle(); }
            sprintf(nm, "6_v%d_%dp_turn4", v, np); shot(nm);
            do_action(ACT_REVEAL); sim_until_idle();
            sprintf(nm, "7_v%d_%dp_end", v, np); shot(nm);
        }
    }
    g_menu = 1; shot("8_menu"); g_menu = 0;
    /* 특수 족보 화면 */
    {
        static const Card H[4][4] = {
            { { 0, 1 }, { 10, 1 }, { 11, 1 }, { 12, 1 } },        /* 같은 무늬 스트레이트 */
            { { 10, 0 }, { JOKER, 1 }, { 11, 3 }, { 12, 0 } },    /* 조커 스트레이트 */
            { { JOKER, 0 }, { 0, 2 }, { JOKER, 1 }, { 12, 3 } },  /* 조커즈 */
            { { 0, 1 }, { 10, 2 }, { 11, 1 }, { 12, 2 } },       /* 같은 색 스트레이트 */
        };
        int p, i;
        S.view = 1; S.players = 4; S.deck = 2; start_game(); sim_until_idle();
        for (p = 0; p < 4; p++) for (i = 0; i < 4; i++) { P[p].c[i] = H[p][i]; P[p].open[i] = 1; P[p].anim[i] = 0; P[p].fresh[i] = 0; }
        g_turn = 4; showdown(); g_phase = PH_END;
        for (p = 0; p < 4; p++) for (i = 0; i < 4; i++) P[p].anim[i] = 0;
        shot("9_special_table");
        S.view = 0; shot("9_special_rows");
    }

    /* 족보 계산 점검 */
    {
        static const struct { Card c[4]; } T[] = {
            { { { 0, 0 }, { 0, 1 }, { 0, 2 }, { 0, 3 } } },
            { { { 12, 0 }, { 12, 1 }, { 12, 2 }, { 1, 3 } } },
            { { { 12, 0 }, { 12, 1 }, { 0, 2 }, { 0, 3 } } },
            { { { 4, 0 }, { 4, 1 }, { 0, 2 }, { 9, 3 } } },
            { { { 1, 0 }, { 4, 1 }, { 0, 2 }, { 9, 3 } } },
            { { { 0, 0 }, { 10, 1 }, { 11, 2 }, { 12, 3 } } },
            { { { 0, 1 }, { 10, 2 }, { 11, 1 }, { 12, 2 } } },
            { { { 0, 3 }, { 10, 3 }, { 11, 3 }, { 12, 3 } } },
            { { { JOKER, 0 }, { 10, 3 }, { 11, 3 }, { 12, 3 } } },
            { { { JOKER, 0 }, { JOKER, 1 }, { 0, 3 }, { 12, 3 } } },
            { { { JOKER, 0 }, { JOKER, 1 }, { 11, 3 }, { 12, 3 } } },
            { { { JOKER, 0 }, { JOKER, 1 }, { 12, 2 }, { 12, 3 } } },
        };
        int t, o[6]; wchar_t tp[16], ct[16]; unsigned char hi[4];
        for (t = 0; t < (int)(sizeof(T) / sizeof(T[0])); t++) {
            char u1[64], u2[64];
            eval_hand2(T[t].c, o, tp, ct, hi);
            shim_utf8(tp, (int)wcslen(tp), u1); shim_utf8(ct, (int)wcslen(ct), u2);
            printf("  %-14s %-22s [%d %d %d %d %d %d]\n", u1, u2, o[0], o[1], o[2], o[3], o[4], o[5]);
        }
    }
    return 0;
}
