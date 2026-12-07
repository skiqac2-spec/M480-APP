/* 입력: 물리 키 배치(바꿀 수 있음), 화면 터치 버튼(십자키·확인·취소·메뉴), 터치 정확도
   설정은 실행 파일 옆 M480Novel_입력.txt 에 저장 (모든 게임 공통) */
#include <stdio.h>
#include "nv.h"

int key_held_src;                 /* 지금 들어온 키가 '누르고 있는' 키인가 (필드 연속 이동용) */
int cfg_pad = 0, cfg_pad_size = 1, cfg_pad_alpha = 1, cfg_fps = 0;
int keymap[NKA][2];
static const int ka_key[NKA] = { K_UP, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_BACK, K_MENU, K_AUTO, K_SKIP, K_TRI, K_SQR };
const wchar_t *ka_name[NKA] = { L"위", L"아래", L"왼쪽", L"오른쪽", L"○ 확인 / 조사", L"× 취소", L"메뉴 (START)", L"자동 진행", L"빨리 넘기기", L"△ 기술 / 메뉴", L"□ 도구 / 점프" };
int key_capture = -1;             /* 키 설정 중인 항목 */

void keymap_default(void)
{
    static const int d[NKA][2] = {
        { 0x26, 0 }, { 0x28, 0 }, { 0x25, 0 }, { 0x27, 0 },
        { 0x0D, 0x20 }, { 0x08, 'X' }, { 0x1B, 'M' }, { 'A', 0 }, { 'F', 0 }, { 0, 0 }, { 0, 0 } };
    memcpy(keymap, d, sizeof d);
}
static void in_path(wchar_t *p) { plat_exedir(p); w_cat(p, L"M480Novel_입력.txt", 300); }
void input_save(void)
{
    wchar_t p[300];
    char b[600];
    int n = 0, i;
    void *f;
    in_path(p);
    n += sprintf(b + n, "pad=%d,%d,%d\r\nfps=%d\r\n", cfg_pad, cfg_pad_size, cfg_pad_alpha, cfg_fps);
    for (i = 0; i < NKA; i++) n += sprintf(b + n, "key%d=%d,%d\r\n", i, keymap[i][0], keymap[i][1]);
    f = plat_fcreate(p);
    if (f) { plat_fwrite(f, b, n); plat_fclose(f); }
}
void input_load(void)
{
    wchar_t p[300];
    char b[800], *s;
    void *f;
    int n;
    keymap_default();
    in_path(p);
    f = plat_fopen(p);
    if (!f) return;
    n = plat_fread(f, b, sizeof b - 1);
    plat_fclose(f);
    if (n <= 0) return;
    b[n] = 0;
    for (s = b; *s;) {
        int a, c, d, k;
        if (sscanf(s, "pad=%d,%d,%d", &a, &c, &d) == 3) { cfg_pad = a & 1; cfg_pad_size = c < 0 ? 0 : c > 2 ? 2 : c; cfg_pad_alpha = d < 0 ? 0 : d > 2 ? 2 : d; }
        else if (sscanf(s, "fps=%d", &a) == 1) cfg_fps = a & 1;
        else if (sscanf(s, "key%d=%d,%d", &k, &a, &c) == 3 && k >= 0 && k < NKA) { keymap[k][0] = a; keymap[k][1] = c; }
        while (*s && *s != '\n') s++;
        if (*s) s++;
    }
}
void key_name(int vk, wchar_t *o, int max)
{
    if (!vk) { w_cpy(o, L"-", max); return; }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { o[0] = (wchar_t)vk; o[1] = 0; return; }
    switch (vk) {
    case 0x26: w_cpy(o, L"방향 위", max); return;
    case 0x28: w_cpy(o, L"방향 아래", max); return;
    case 0x25: w_cpy(o, L"방향 왼쪽", max); return;
    case 0x27: w_cpy(o, L"방향 오른쪽", max); return;
    case 0x0D: w_cpy(o, L"엔터", max); return;
    case 0x20: w_cpy(o, L"스페이스", max); return;
    case 0x08: w_cpy(o, L"지우기", max); return;
    case 0x1B: w_cpy(o, L"뒤로", max); return;
    case 0x09: w_cpy(o, L"탭", max); return;
    case 0x10: w_cpy(o, L"시프트", max); return;
    case 0x70: w_cpy(o, L"왼쪽 소프트키", max); return;
    case 0x71: w_cpy(o, L"오른쪽 소프트키", max); return;
    case 0x72: w_cpy(o, L"통화", max); return;
    case 0x75: w_cpy(o, L"볼륨 위", max); return;
    case 0x76: w_cpy(o, L"볼륨 아래", max); return;
    case 0xBC: w_cpy(o, L",", max); return;
    case 0xBE: w_cpy(o, L".", max); return;
    }
    w_fmt(o, max, L"키 %d", vk);
}

/* 누르고 있는 물리 키 (필드에서 손을 뗐는데 떼기 신호가 안 올 때 대비) */
static int held_vk, held_k;
static u32 held_t;

/* 플랫폼 -> 엔진: 물리 키. 처리했으면 1 */
int nv_rawkey(int vk, int down)
{
    int i, j;
    if (key_capture >= 0) {
        if (!down) return 1;
        for (i = 0; i < NKA; i++) for (j = 0; j < 2; j++) if (keymap[i][j] == vk) keymap[i][j] = 0;
        if (keymap[key_capture][0] && keymap[key_capture][0] != vk) keymap[key_capture][1] = keymap[key_capture][0];
        keymap[key_capture][0] = vk;
        for (i = 0; i < NKA; i++) if (!keymap[i][0] && keymap[i][1]) { keymap[i][0] = keymap[i][1]; keymap[i][1] = 0; }
        key_capture = -1;
        input_save();
        se_ok();
        return 1;
    }
    for (i = 0; i < NKA; i++) if (keymap[i][0] == vk || keymap[i][1] == vk) break;
    if (i >= NKA) return 0;
    if (down) {
        held_vk = vk; held_k = ka_key[i]; held_t = plat_ms();
        key_held_src = 1;
        nv_key(ka_key[i]);
        key_held_src = 0;
    } else {
        if (held_vk == vk) held_vk = 0;
        nv_keyup(ka_key[i]);
    }
    return 1;
}

/* ---------- 화면 터치 버튼 (듀얼쇼크 배치) ----------
   왼쪽: 십자키 / 오른쪽: △○×□ 마름모 / 가운데 아래: SELECT·START */
enum { PB_TRI, PB_CIR, PB_CRO, PB_SQR, PB_SELECT, PB_START, PB_N };
static int pad_dx, pad_dy, pad_dr, pad_bx[PB_N], pad_by[PB_N], pad_br;
static int pad_dir, pad_btn = -1, pad_rep;       /* 누르고 있는 방향 / 단추 */
static int touch_on, touch_pad, tx0, ty0, tx1, ty1;
static const int pad_k[PB_N] = { K_TRI, K_OK, K_BACK, K_SQR, K_LOG, K_MENU };

int pad_visible(void)
{
    extern int mode;
    extern int battle_list_open(void);
    if (!cfg_pad) return 0;
    if (mode == M_BATTLE && battle_list_open()) return 0;     /* 목록을 가리지 않게 */
    return mode == M_FIELD || mode == M_WORLD || mode == M_BATTLE || mode == M_MENU || mode == M_ITEMS ||
           mode == M_STATUS || mode == M_SHOP || mode == M_INN || mode == M_SAVELOAD || mode == M_MAP || mode == M_DUNGEON;
}
static void pad_layout(void)
{
    static const int br[3] = { 12, 14, 17 };
    extern int mode;
    int d, cx, cy, bot = mode == M_BATTLE ? GH - 80 : GH;   /* 전투: 명령줄·얼굴판 위로 올림 */
    pad_br = br[cfg_pad_size];
    d = pad_br * 165 / 100;                      /* 마름모 중심에서 단추까지 */
    cx = GW - d - pad_br - 4; cy = bot - d - pad_br - 4;
    pad_bx[PB_TRI] = cx;     pad_by[PB_TRI] = cy - d;
    pad_bx[PB_CIR] = cx + d; pad_by[PB_CIR] = cy;
    pad_bx[PB_CRO] = cx;     pad_by[PB_CRO] = cy + d;
    pad_bx[PB_SQR] = cx - d; pad_by[PB_SQR] = cy;
    pad_dr = d + pad_br;                         /* 십자키도 같은 크기 */
    pad_dx = pad_dr + 4; pad_dy = bot - pad_dr - 4;
    pad_bx[PB_SELECT] = GW / 2 - 24; pad_by[PB_SELECT] = GH - 10;
    pad_bx[PB_START] = GW / 2 + 24;  pad_by[PB_START] = GH - 10;
}
static void disc_blend(int cx, int cy, int r, u16 c, int a)
{
    int y;
    for (y = -r; y <= r; y++) {
        int w = 0;
        while ((w + 1) * (w + 1) + y * y <= r * r) w++;
        blend(cx - w, cy + y, w * 2 + 1, 1, c, a);
    }
}
static void ring(int cx, int cy, int r, int t, u16 c)
{
    int y;
    for (y = -r; y <= r; y++) {
        int wo = 0, wi = -1;
        while ((wo + 1) * (wo + 1) + y * y <= r * r) wo++;
        if (y * y < (r - t) * (r - t)) { wi = 0; while ((wi + 1) * (wi + 1) + y * y <= (r - t) * (r - t)) wi++; }
        if (wi < 0) fill(cx - wo, cy + y, wo * 2 + 1, 1, c);
        else { fill(cx - wo, cy + y, wo - wi, 1, c); fill(cx + wi + 1, cy + y, wo - wi, 1, c); }
    }
}
/* 단추 위 기호: 세모·동그라미·가위표·네모 (선으로 그림) */
static void face_mark(int i, int cx, int cy, int r)
{
    static const u16 col[4] = { RGB565(80, 220, 170), RGB565(255, 100, 110), RGB565(120, 170, 255), RGB565(240, 140, 210) };
    u16 c = col[i];
    int s = r * 55 / 100, k;
    if (i == PB_TRI) {
        for (k = 0; k <= s * 2; k++) {               /* 꼭짓점 위 */
            int hw = k / 2 + 0, y = cy - s + k * 9 / 10;
            fill(cx - hw, y, 2, 1, c); fill(cx + hw - 1, y, 2, 1, c);
        }
        fill(cx - s, cy - s + s * 2 * 9 / 10, s * 2 + 1, 2, c);
    } else if (i == PB_CIR) ring(cx, cy, s, 2, c);
    else if (i == PB_CRO) {
        for (k = -s; k <= s; k++) { fill(cx + k - 1, cy + k, 3, 1, c); fill(cx - k - 1, cy + k, 3, 1, c); }
    } else {
        fill(cx - s, cy - s, s * 2 + 1, 2, c); fill(cx - s, cy + s - 1, s * 2 + 1, 2, c);
        fill(cx - s, cy - s, 2, s * 2 + 1, c); fill(cx + s - 1, cy - s, 2, s * 2 + 1, c);
    }
}
void pad_render(void)
{
    static const int al[3] = { 70, 110, 160 };
    int a, i, r, w;
    if (!pad_visible()) return;
    pad_layout();
    a = al[cfg_pad_alpha];
    /* 십자키 */
    r = pad_dr; w = r * 30 / 100;
    disc_blend(pad_dx, pad_dy, r, RGB565(20, 24, 36), a * 2 / 3);
    blend(pad_dx - w, pad_dy - r + 3, w * 2 + 1, (r - 3) * 2 + 1, RGB565(60, 66, 84), a + 40);
    blend(pad_dx - r + 3, pad_dy - w, r - 3 - w, w * 2 + 1, RGB565(60, 66, 84), a + 40);
    blend(pad_dx + w + 1, pad_dy - w, r - 3 - w, w * 2 + 1, RGB565(60, 66, 84), a + 40);
    {
        int i2, ah = r * 16 / 100;
        u16 ac = RGB565(170, 178, 200);
        for (i2 = 0; i2 < ah; i2++) {
            fill(pad_dx - i2, pad_dy - r + 8 + i2, i2 * 2 + 1, 1, ac);
            fill(pad_dx - i2, pad_dy + r - 8 - i2, i2 * 2 + 1, 1, ac);
            fill(pad_dx - r + 8 + i2, pad_dy - i2, 1, i2 * 2 + 1, ac);
            fill(pad_dx + r - 8 - i2, pad_dy - i2, 1, i2 * 2 + 1, ac);
        }
    }
    if (pad_dir) {
        int ox = pad_dir & 4 ? -r * 6 / 10 : pad_dir & 8 ? r * 6 / 10 : 0, oy = pad_dir & 1 ? -r * 6 / 10 : pad_dir & 2 ? r * 6 / 10 : 0;
        disc_blend(pad_dx + ox, pad_dy + oy, w + 1, RGB565(255, 255, 255), 90);
    }
    /* △○×□ */
    for (i = 0; i < 4; i++) {
        int on = i == pad_btn;
        disc_blend(pad_bx[i], pad_by[i], pad_br, on ? RGB565(255, 255, 255) : RGB565(24, 28, 40), on ? 150 : a + 30);
        ring(pad_bx[i], pad_by[i], pad_br, 1, RGB565(90, 96, 116));
        face_mark(i, pad_bx[i], pad_by[i], pad_br);
    }
    /* SELECT · START */
    for (i = PB_SELECT; i <= PB_START; i++) {
        int on = i == pad_btn, x = pad_bx[i], y = pad_by[i];
        extern int mode;
        if (mode == M_BATTLE) break;             /* 전투에서는 SELECT·START 없음 */
        blend(x - 15, y - 5, 30, 10, on ? RGB565(255, 255, 255) : RGB565(24, 28, 40), on ? 150 : a + 30);
        fill(x - 14, y - 6, 28, 1, RGB565(90, 96, 116)); fill(x - 14, y + 5, 28, 1, RGB565(90, 96, 116));
        text(x, y - 19, i == PB_SELECT ? L"SELECT" : L"START", RGB565(200, 205, 220), T_CENTER | T_SHADOW);
    }
}
/* 십자키 1~4, 단추 10+i, 가운데 -1, 없음 0 */
static int pad_hit(int x, int y)
{
    int i, dx, dy, best = -1, bd = 1 << 30;
    if (!pad_visible()) return 0;
    pad_layout();
    dx = x - pad_dx; dy = y - pad_dy;
    if (dx * dx + dy * dy <= (pad_dr + 10) * (pad_dr + 10)) {
        extern int mode;
        int m = 0, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
        if (dx * dx + dy * dy < (pad_dr / 5) * (pad_dr / 5)) return -1;   /* 가운데 */
        if (mode == M_FIELD) {                     /* 필드: 8방향 (대각선은 두 방향을 같이) */
            if (ax * 10 > ay * 4) m |= dx < 0 ? 4 : 8;
            if (ay * 10 > ax * 4) m |= dy < 0 ? 1 : 2;
        } else m = ax >= ay ? (dx < 0 ? 4 : 8) : (dy < 0 ? 1 : 2);
        return 100 + m;
    }
    for (i = 0; i < 4; i++) {                      /* 마름모: 가장 가까운 단추 */
        int d = (x - pad_bx[i]) * (x - pad_bx[i]) + (y - pad_by[i]) * (y - pad_by[i]);
        if (d < bd) { bd = d; best = i; }
    }
    if (best >= 0 && bd <= (pad_br + 7) * (pad_br + 7)) return 10 + best;
    { extern int mode; if (mode == M_BATTLE) return 0; }
    for (i = PB_SELECT; i <= PB_START; i++)
        if (x >= pad_bx[i] - 20 && x < pad_bx[i] + 20 && y >= pad_by[i] - 22 && y < pad_by[i] + 10) return 10 + i;
    return 0;
}
static void pad_set_dir(int m)            /* m: 위1 아래2 왼4 오른8 */
{
    static const int bk[4] = { K_UP, K_DOWN, K_LEFT, K_RIGHT };
    int i, old = pad_dir;
    if (m == pad_dir) return;
    pad_dir = m; pad_rep = 0;
    for (i = 0; i < 4; i++) if ((old >> i & 1) && !(m >> i & 1)) nv_keyup(bk[i]);
    for (i = 0; i < 4; i++) if (!(old >> i & 1) && (m >> i & 1)) { key_held_src = 1; nv_key(bk[i]); key_held_src = 0; }
}
static int dir_key(int m) { return m & 1 ? K_UP : m & 2 ? K_DOWN : m & 4 ? K_LEFT : m & 8 ? K_RIGHT : 0; }

/* 플랫폼 -> 엔진: 터치. ph 0 = 닿음, 1 = 움직임, 2 = 뗌 */
void nv_touch(int x, int y, int ph)
{
    if (ph == 0) {
        int h = pad_hit(x, y);
        touch_on = 1; tx0 = tx1 = x; ty0 = ty1 = y;
        touch_pad = h != 0;
        if (h >= 100) pad_set_dir(h - 100);
        else if (h >= 10) { pad_btn = h - 10; nv_key(pad_k[pad_btn]); }
        return;
    }
    if (!touch_on) return;
    if (ph == 1) {
        tx1 = x; ty1 = y;
        if (touch_pad && pad_btn < 0) {               /* 십자키 위에서 미끄러지면 방향 바꿈 */
            int h = pad_hit(x, y);
            if (h >= 100) pad_set_dir(h - 100);
            else if (h == -1) pad_set_dir(0);
        }
        return;
    }
    /* 뗌 */
    touch_on = 0;
    if (touch_pad) { pad_set_dir(0); pad_btn = -1; return; }
    /* 저항막 화면은 처음 닿은 점이 흔들리므로, 손가락이 자리 잡은 뒤의 '뗀 자리'를 씀.
       크게 미끄러졌으면(끌기) 처음 자리. */
    {
        int dx = x - tx0, dy = y - ty0;
        if (dx * dx + dy * dy > 40 * 40) nv_tap(tx0, ty0);
        else nv_tap(x, y);
    }
}
/* 매 25ms: 십자키 반복(메뉴용) */
int input_tick(void)
{
    extern int mode;
    int r = 0;
    if (pad_dir && mode != M_FIELD) {
        pad_rep++;
        if (pad_rep > 14 && (pad_rep - 14) % 5 == 0) { nv_key(dir_key(pad_dir)); r = 1; }
    }
    return r;
}
/* 앱이 뒤로 갔을 때: 누르고 있던 것 모두 뗌 */
void nv_release_all(void)
{
    int k;
    for (k = K_UP; k <= K_RIGHT; k++) nv_keyup(k);
    pad_dir = 0; pad_btn = -1; touch_on = 0; held_vk = 0;
}
/* 초당 그림 수 (설정에서 켜면 오른쪽 위에 표시) */
void fps_frame(void)
{
    static u32 t0; static int n, fps;
    u32 t = plat_ms();
    n++;
    if (t - t0 >= 1000) { fps = n * 1000 / (int)(t - t0 ? t - t0 : 1); n = 0; t0 = t; }
    if (cfg_fps) { wchar_t b[16]; w_fmt(b, 16, L"%d fps", fps); blend(GW - 44, 0, 44, 14, C_BLACK, 160); text(GW - 3, 1, b, C_YEL, T_RIGHT); }
}
int pad_active(void) { return pad_dir || pad_btn >= 0; }
