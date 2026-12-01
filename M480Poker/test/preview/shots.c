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
        int np;
        for (np = 2; np <= 4; np++) {
            char nm[32];
            int k;
            S.players = np;
            start_game();
            sim_until_idle();
            sprintf(nm, "5_%dp_turn1", np); shot(nm);
            for (k = 0; k < 3; k++) { do_action(k == 0 ? ACT_SWAP : (k == 1 ? ACT_REVEAL : ACT_SWAP)); sim_until_idle(); }
            sprintf(nm, "6_%dp_turn4", np); shot(nm);
            do_action(ACT_REVEAL); sim_until_idle();
            sprintf(nm, "7_%dp_end", np); shot(nm);
        }
    }
    g_menu = 1; shot("8_menu"); g_menu = 0;

    /* 족보 계산 점검 */
    {
        static const struct { Card c[4]; } T[] = {
            { { { 0, 0 }, { 0, 1 }, { 0, 2 }, { 0, 3 } } },
            { { { 12, 0 }, { 12, 1 }, { 12, 2 }, { 1, 3 } } },
            { { { 12, 0 }, { 12, 1 }, { 0, 2 }, { 0, 3 } } },
            { { { 4, 0 }, { 4, 1 }, { 0, 2 }, { 9, 3 } } },
            { { { 1, 0 }, { 4, 1 }, { 0, 2 }, { 9, 3 } } },
        };
        int t, k, o[6]; wchar_t nm[40];
        for (k = 1; k >= 0; k--) {
            S.ace_high = k;
            printf("ACE_HIGH=%d\n", k);
            for (t = 0; t < 5; t++) {
                char u[200];
                eval_hand(T[t].c, o, nm, NULL);
                shim_utf8(nm, (int)wcslen(nm), u);
                printf("  %-22s [%d %d %d %d %d %d]\n", u, o[0], o[1], o[2], o[3], o[4], o[5]);
            }
        }
    }
    return 0;
}
