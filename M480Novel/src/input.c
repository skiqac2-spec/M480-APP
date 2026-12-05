/* 입력: 물리 키 배치(바꿀 수 있음), 화면 터치 버튼(십자키·확인·취소·메뉴), 터치 정확도
   설정은 실행 파일 옆 M480Novel_입력.txt 에 저장 (모든 게임 공통) */
#include <stdio.h>
#include "nv.h"

int key_held_src;                 /* 지금 들어온 키가 '누르고 있는' 키인가 (필드 연속 이동용) */
int cfg_pad = 0, cfg_pad_size = 1, cfg_pad_alpha = 1;
int keymap[NKA][2];
static const int ka_key[NKA] = { K_UP, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_BACK, K_MENU, K_AUTO, K_SKIP };
const wchar_t *ka_name[NKA] = { L"위", L"아래", L"왼쪽", L"오른쪽", L"확인 / 점프", L"취소", L"메뉴", L"자동 진행", L"빨리 넘기기" };
int key_capture = -1;             /* 키 설정 중인 항목 */

void keymap_default(void)
{
    static const int d[NKA][2] = {
        { 0x26, 0 }, { 0x28, 0 }, { 0x25, 0 }, { 0x27, 0 },
        { 0x0D, 0x20 }, { 0x08, 'X' }, { 0x1B, 'M' }, { 'A', 0 }, { 'F', 0 } };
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
    n += sprintf(b + n, "pad=%d,%d,%d\r\n", cfg_pad, cfg_pad_size, cfg_pad_alpha);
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

/* ---------- 화면 터치 버튼 ---------- */
static int pad_dx, pad_dy, pad_dr, pad_bx[3], pad_by[3], pad_br;
static int pad_dir, pad_btn = -1, pad_rep;       /* 누르고 있는 방향 / 단추 */
static int touch_on, touch_pad, tx0, ty0, tx1, ty1;
static const wchar_t *pad_lbl[3] = { L"확인", L"취소", L"메뉴" };
static const int pad_k[3] = { K_OK, K_BACK, K_MENU };

int pad_visible(void)
{
    extern int mode;
    if (!cfg_pad) return 0;
    return mode == M_FIELD || mode == M_WORLD || mode == M_BATTLE || mode == M_MENU || mode == M_ITEMS ||
           mode == M_STATUS || mode == M_SHOP || mode == M_INN || mode == M_SAVELOAD || mode == M_MAP || mode == M_DUNGEON;
}
static void pad_layout(void)
{
    static const int dr[3] = { 34, 42, 50 }, br[3] = { 15, 18, 22 };
    pad_dr = dr[cfg_pad_size]; pad_br = br[cfg_pad_size];
    pad_dx = pad_dr + 4; pad_dy = GH - pad_dr - 4;
    pad_bx[0] = GW - pad_br - 6;               pad_by[0] = GH - pad_br * 3 - 8;   /* 확인: 오른쪽 위 */
    pad_bx[1] = GW - pad_br * 3 - 10;          pad_by[1] = GH - pad_br - 6;       /* 취소: 왼쪽 아래 */
    pad_bx[2] = GW - pad_br - 6;               pad_by[2] = GH - pad_br - 6;       /* 메뉴: 오른쪽 아래 (작게) */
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
void pad_render(void)
{
    static const int al[3] = { 70, 110, 160 };
    int a, i, r, w;
    if (!pad_visible()) return;
    pad_layout();
    a = al[cfg_pad_alpha];
    r = pad_dr; w = r * 32 / 100;
    disc_blend(pad_dx, pad_dy, r, RGB565(20, 24, 36), a);
    blend(pad_dx - w, pad_dy - r + 5, w * 2 + 1, (r - 5) * 2 + 1, RGB565(150, 160, 190), a);
    blend(pad_dx - r + 5, pad_dy - w, r - 5 - w, w * 2 + 1, RGB565(150, 160, 190), a);
    blend(pad_dx + w + 1, pad_dy - w, r - 5 - w, w * 2 + 1, RGB565(150, 160, 190), a);
    {   /* 화살표 */
        int i2, ah = r * 18 / 100;
        for (i2 = 0; i2 < ah; i2++) {
            fill(pad_dx - i2, pad_dy - r + 9 + i2, i2 * 2 + 1, 1, RGB565(40, 44, 60));
            fill(pad_dx - i2, pad_dy + r - 9 - i2, i2 * 2 + 1, 1, RGB565(40, 44, 60));
            fill(pad_dx - r + 9 + i2, pad_dy - i2, 1, i2 * 2 + 1, RGB565(40, 44, 60));
            fill(pad_dx + r - 9 - i2, pad_dy - i2, 1, i2 * 2 + 1, RGB565(40, 44, 60));
        }
    }
    if (pad_dir) {
        int ox = pad_dir == 3 ? -r / 2 : pad_dir == 4 ? r / 2 : 0, oy = pad_dir == 1 ? -r / 2 : pad_dir == 2 ? r / 2 : 0;
        disc_blend(pad_dx + ox, pad_dy + oy, w + 2, RGB565(255, 230, 120), 160);
    }
    for (i = 0; i < 3; i++) {
        int br = i == 2 ? pad_br * 3 / 4 : pad_br;
        disc_blend(pad_bx[i], pad_by[i], br, i == pad_btn ? RGB565(255, 230, 120) : RGB565(20, 24, 36), i == pad_btn ? 170 : a);
        disc_blend(pad_bx[i], pad_by[i], br - 3, i == 0 ? RGB565(120, 90, 200) : i == 1 ? RGB565(70, 80, 110) : RGB565(60, 70, 90), a);
        text(pad_bx[i], pad_by[i] - 6, pad_lbl[i], C_WHITE, T_CENTER | T_SHADOW);
    }
}
/* 십자키 / 단추 판정. 십자키 1~4, 단추 10+i, 없음 0 */
static int pad_hit(int x, int y)
{
    int i, dx, dy;
    if (!pad_visible()) return 0;
    pad_layout();
    dx = x - pad_dx; dy = y - pad_dy;
    if (dx * dx + dy * dy <= (pad_dr + 12) * (pad_dr + 12)) {
        if (dx * dx + dy * dy < (pad_dr / 5) * (pad_dr / 5)) return -1;   /* 가운데: 아무 방향도 아님 */
        if (dx * dx >= dy * dy) return dx < 0 ? 3 : 4;
        return dy < 0 ? 1 : 2;
    }
    for (i = 0; i < 3; i++) {
        int br = (i == 2 ? pad_br * 3 / 4 : pad_br) + 6;
        dx = x - pad_bx[i]; dy = y - pad_by[i];
        if (dx * dx + dy * dy <= br * br) return 10 + i;
    }
    return 0;
}
static const int dir_k[5] = { 0, K_UP, K_DOWN, K_LEFT, K_RIGHT };
static void pad_set_dir(int d)
{
    if (d == pad_dir) return;
    if (pad_dir) nv_keyup(dir_k[pad_dir]);
    pad_dir = d;
    pad_rep = 0;
    if (d) { key_held_src = 1; nv_key(dir_k[d]); key_held_src = 0; }
}

/* 플랫폼 -> 엔진: 터치. ph 0 = 닿음, 1 = 움직임, 2 = 뗌 */
void nv_touch(int x, int y, int ph)
{
    if (ph == 0) {
        int h = pad_hit(x, y);
        touch_on = 1; tx0 = tx1 = x; ty0 = ty1 = y;
        touch_pad = h != 0;
        if (h >= 1 && h <= 4) pad_set_dir(h);
        else if (h >= 10) { pad_btn = h - 10; nv_key(pad_k[pad_btn]); }
        return;
    }
    if (!touch_on) return;
    if (ph == 1) {
        tx1 = x; ty1 = y;
        if (touch_pad && pad_btn < 0) {               /* 십자키 위에서 미끄러지면 방향 바꿈 */
            int h = pad_hit(x, y);
            if (h >= 1 && h <= 4) pad_set_dir(h);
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
/* 매 25ms: 십자키 반복(메뉴용), 물리 키 떼기 확인 */
int input_tick(void)
{
    extern int mode;
    int r = 0;
    if (pad_dir && mode != M_FIELD) {
        pad_rep++;
        if (pad_rep > 14 && (pad_rep - 14) % 5 == 0) { nv_key(dir_k[pad_dir]); r = 1; }
    }
    if (held_vk && plat_ms() - held_t > 700 && !plat_keydown(held_vk)) {
        int k = held_k;
        held_vk = 0;
        nv_keyup(k);
    }
    if (held_vk && plat_keydown(held_vk)) held_t = plat_ms();
    return r;
}
int pad_active(void) { return pad_dir || pad_btn >= 0; }
