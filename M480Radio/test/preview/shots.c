/* 리눅스 화면 미리보기: main.c 의 실제 그리기 코드로 장면별 PNG 저장
 *   make shots   (libcairo2-dev, fonts-nanum 필요) - 결과는 test/preview/shots 폴더 */
#define PREVIEW 1
#define PREVIEW_LINUX 1
#include "shim_win.h"
#define WinMain app_main
#include "../../src/main.c"

/* ---- 가짜 엔진 (상태만 흉내) */
struct Engine { int on; };
static int g_fakeState = EN_PLAY;
Engine *en_new(void) { return (Engine *)calloc(1, sizeof(Engine)); }
void en_free(Engine *e) { free(e); }
void en_play(Engine *e, const Channel *c, const EnCfg *cfg) { (void)c; (void)cfg; e->on = 1; }
void en_stop(Engine *e) { e->on = 0; }
int en_read(Engine *e, short *out, int frames) { (void)e; (void)out; (void)frames; return 0; }
int en_playing(Engine *e) { return e->on; }
void en_status(Engine *e, EnStatus *st)
{
    memset(st, 0, sizeof *st);
    st->bytes = 3500000;
    if (!e->on) return;
    st->state = g_fakeState; st->bufMs = 9400; st->srcRate = 48000; st->srcCh = 2; st->kbps = 192; st->loadPct = 31;
    if (g_fakeState == EN_BUFFER) st->bufMs = 1200;
    if (g_fakeState == EN_RETRY) strcpy(st->msg, "인터넷 연결 확인 중… (서버 응답 없음)");
}
Fetch *fetch_new(void) { return NULL; }
void fetch_free(Fetch *f) { (void)f; }
int fetch_get(Fetch *f, const char *u, RBuf *o, int m, char *e, int el) { (void)f; (void)u; (void)o; (void)m; (void)e; (void)el; return 0; }
unsigned long fetch_bytes(Fetch *f) { (void)f; return 0; }

static void shot(const char *name)
{
    char path[256];
    paint_all(NULL);
    cairo_surface_flush(g_bb->s);
    sprintf(path, "shots/%s.png", name);
    cairo_surface_write_to_png(g_bb->s, path);
    printf("%s\n", path);
}

static void reset(void)
{
    g_scroll[0] = g_scroll[1] = g_scroll[2] = 0;
    g_toast[0] = 0;
    g_sleepEnd = 0;
}

static void playing(int idx, int state)
{
    play_chan(idx);
    g_cmdHead = g_cmdTail;            /* 오디오 스레드 대신 */
    g_en->on = 1;
    g_st.on = 1; g_st.outRate = 22050; g_st.outCh = 2; g_st.level = 1;
    g_fakeState = state;
}

int main(void)
{
    W = 320; H = 294;
    wcscpy(g_exeDir, L".\\");
    fTitle = make_font(24, 1); fHead = make_font(17, 1); fBold = make_font(14, 1); fNorm = make_font(14, 0);
    fSmall = make_font(12, 0); fTiny = make_font(10, 1); fBadgeS = make_font(12, 1); fBadgeB = make_font(34, 1);
    load_list();
    toggle_fav(&g_list->ch[4]); toggle_fav(&g_list->ch[7]); toggle_fav(&g_list->ch[10]);
    build_rows();
    g_en = en_new();
    g_hwnd = (HWND)1;
    layout();

    reset(); shot("01_first");                                   /* 처음 켰을 때 */
    playing(4, EN_PLAY); g_scr = SCR_LIST; g_tick = 1; shot("02_list_playing");
    g_scroll[SCR_LIST] = 300; clamp_scroll(SCR_LIST); shot("03_list_scrolled");
    reset(); g_scr = SCR_NOW; g_tick = 2; g_sleepIdx = 2; g_sleepEnd = GetTickCount() + 30 * 60000; shot("04_now_playing");
    reset(); playing(7, EN_BUFFER); g_scr = SCR_NOW; shot("05_now_buffering");
    reset(); playing(9, EN_RETRY); g_scr = SCR_LIST; shot("06_list_retry");
    reset(); g_set.tab = 1; build_rows(); playing(10, EN_PLAY); g_scr = SCR_LIST; toast(L"즐겨찾기에 추가"); shot("07_favorites");
    reset(); g_set.tab = 0; build_rows(); g_scr = SCR_SET; shot("08_settings");
    g_scroll[SCR_SET] = 200; clamp_scroll(SCR_SET); shot("09_settings_scrolled");
    reset(); g_st.on = 0; g_en->on = 0; wcscpy(g_st.err, L"방송사 서버 응답 503"); g_scr = SCR_NOW; shot("10_now_error");
    return 0;
}
