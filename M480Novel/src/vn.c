/* 비주얼노벨 부분: 스크립트 해석, 배경/인물, 대화창, 선택지, 대사 기록 */
#include "nv.h"
#include <stdlib.h>

int party_gain_exp(int exp, wchar_t msgs[][96], int max);

#define MAXLINES 6000
static wchar_t *sbuf;
static wchar_t *lines[MAXLINES];
static int nlines, pc, pc_cur, loaded;
static wchar_t sfile[NAMEMAX];
int vn_from_map;
int vn_auto, vn_skip, vn_hide;

enum { W_NONE, W_TEXT, W_CHOICE, W_WAIT, W_OUT, W_END };
static int wstate, wtimer;

/* ---------- 장면 ---------- */
typedef struct { wchar_t name[NAMEMAX], ex[NAMEMAX]; int pos, on; } Slot;
static Slot sl[4];
static wchar_t bgname[NAMEMAX], speaker[NAMEMAX], last_bg[NAMEMAX];
/* 마지막으로 보인 진짜 배경 (검정 제외): 이벤트에서 이어지는 전투의 배경으로 씀 */
const wchar_t *vn_last_bg(void) { return last_bg; }
static wchar_t pend_voice[NAMEMAX];    /* @음성 -> 다음 대사에서 재생 */
static u16 scene[GWMAX * GHMAX], prev[GWMAX * GHMAX];
static int sdirty = 1, trans, trans_len, shake, flash;
static u16 flash_c;
static int boxoff;

/* ---------- 대화 ---------- */
#define TMAX 700
static wchar_t tname[NAMEMAX], ttext[TMAX];
static int tst[40], tln[40], tlines, tpage, treveal, tpagechars, tdone, tauto;
#define LPP 3
static int line_h = 18;

/* ---------- 선택지 ---------- */
static wchar_t ch_txt[8][80], ch_tgt[8][NAMEMAX * 2];
static int nch, chsel;

/* ---------- 쌓인 알림 (경험치 등) ---------- */
static wchar_t q_msg[8][96];
static int nq;

/* ---------- 대사 기록 ---------- */
#define NLOG 80
static wchar_t *lg_t[NLOG];
static wchar_t lg_n[NLOG][NAMEMAX];
static int lg_head, lg_cnt, lg_scroll;

void log_add(const wchar_t *name, const wchar_t *s)
{
    int i = lg_head;
    int n = (int)wcslen(s) + 1;
    free(lg_t[i]);
    lg_t[i] = (wchar_t *)malloc(n * sizeof(wchar_t));
    if (lg_t[i]) w_cpy(lg_t[i], s, n);
    w_cpy(lg_n[i], name ? name : L"", NAMEMAX);
    {   /* 기록에도 화면 이름표와 같은 이름으로 */
        wchar_t *u = wcschr(lg_n[i], '_');
        if (u && u > lg_n[i]) *u = 0;
        for (u = lg_n[i]; *u; u++) if (*u == '+') *u = ' ';
    }
    lg_head = (lg_head + 1) % NLOG;
    if (lg_cnt < NLOG) lg_cnt++;
}

static void log_clear(void)
{
    int i;
    for (i = 0; i < NLOG; i++) { free(lg_t[i]); lg_t[i] = NULL; }
    lg_head = lg_cnt = 0;
}

/* ---------- 스크립트 읽기 ---------- */
static int load_script(const wchar_t *name)
{
    wchar_t path[260], nm[NAMEMAX], *p;
    int len;
    w_cpy(nm, name, NAMEMAX);
    if (wcslen(nm) > 4 && w_ieq(nm + wcslen(nm) - 4, L".txt")) nm[wcslen(nm) - 4] = 0;
    path_of(path, L"script", nm, L".txt");
    p = load_text(path, &len);
    if (!p) { err_add(L"스크립트 파일 없음: script\\%s.txt", nm); return 0; }
    free(sbuf);
    sbuf = p;
    nlines = 0;
    while (*p && nlines < MAXLINES) {
        wchar_t *e = p;
        lines[nlines++] = p;
        while (*e && *e != '\n') e++;
        if (*e) *e++ = 0;
        if (e > p && e[-1] == '\r') e[-1] = 0;
        { int n = (int)wcslen(p); if (n && p[n - 1] == '\r') p[n - 1] = 0; }
        p = e;
    }
    w_cpy(sfile, nm, NAMEMAX);
    loaded = 1;
    return 1;
}
static int find_label(const wchar_t *lb)
{
    int i;
    if (*lb == '*') lb++;
    for (i = 0; i < nlines; i++) {
        wchar_t t[NAMEMAX * 2], *s;
        w_cpy(t, lines[i], NAMEMAX * 2);
        s = w_trim(t);
        if (*s == '*' && w_eq(w_trim(s + 1), lb)) return i + 1;
        if ((w_starts(s, L"@라벨") || w_starts(s, L"@label")) && w_eq(w_trim(s + (s[1] == L'라' ? 3 : 6)), lb)) return i + 1;
    }
    return -1;
}
/* "*라벨" / "파일" / "파일:라벨" / "파일*라벨" */
static int goto_target(const wchar_t *t0)
{
    wchar_t t[NAMEMAX * 2], *lb = NULL, *c;
    int l;
    w_cpy(t, t0, NAMEMAX * 2);
    if (t[0] == '*') {
        l = find_label(t);
        if (l < 0) { err_add(L"%s.txt: 라벨 '%s' 없음", sfile, t); return 0; }
        pc = l;
        return 1;
    }
    c = wcschr(t, ':');
    if (!c) c = wcschr(t, '*');
    if (c) { *c = 0; lb = c + 1; }
    if (!load_script(w_trim(t))) return 0;
    pc = 0;
    if (lb && *lb) {
        l = find_label(lb);
        if (l < 0) { err_add(L"%s.txt: 라벨 '%s' 없음", sfile, lb); return 1; }
        pc = l;
    }
    return 1;
}

/* ---------- 살아 있는 듯한 얼굴 (눈 깜빡임·말할 때 입) ----------
   chara\<이름>\얼굴.txt : 눈 x0 y0 x1 y1 x0 y0 x1 y1 / 입 x0 y0 x1 y1 / 크기 w h (원래 그림 좌표) */
typedef struct {
    wchar_t name[NAMEMAX];
    int ok, ne, eye[2][4], hasm, mo[4], ow, oh;
    int dx, dy, dw, dh, drawn, dim;        /* 이번 장면에서 그려진 자리 */
    u16 skin[2], lash[2], mcol;
    int blink;                             /* 0 이면 뜬 눈, 1~4 감는 중 */
    int bwait;
} Face;
static Face face[4];
static void face_load(Face *f, const wchar_t *name)
{
    wchar_t p[260], *txt, *q, *l;
    w_cpy(f->name, name, NAMEMAX);
    f->ok = f->ne = f->hasm = 0; f->ow = f->oh = 0;
    w_cpy(p, L"chara\\", 260); w_cat(p, name, 260);
    {
        wchar_t full[260];
        path_of(full, p, L"얼굴", L".txt");
        txt = load_text(full, NULL);
    }
    if (!txt) return;
    q = txt;
    while (*q) {
        l = q; while (*q && *q != '\n') q++;
        if (*q) *q++ = 0;
        l = w_trim(l);
        wchar_t *t[10];
        int n = w_split(l, ' ', t, 10), k;
        if (n >= 9 && w_eq(t[0], L"눈")) { for (k = 0; k < 8; k++) f->eye[k / 4][k % 4] = w_atoi(t[1 + k]); f->ne = 2; }
        else if (n >= 5 && w_eq(t[0], L"입")) { for (k = 0; k < 4; k++) f->mo[k] = w_atoi(t[1 + k]); f->hasm = 1; }
        else if (n >= 3 && w_eq(t[0], L"크기")) { f->ow = w_atoi(t[1]); f->oh = w_atoi(t[2]); }
    }
    free(txt);
    f->ok = f->ne && f->ow > 0 && f->oh > 0;
    f->bwait = 40 + rnd(80);
}
/* 그림 좌표 -> 화면 좌표 */
static int fxs(Face *f, int x) { return f->dx + x * f->dw / f->ow; }
static int fys(Face *f, int y) { return f->dy + y * f->dh / f->oh; }
static u16 scene_px(int x, int y) { if (x < 0) x = 0; if (y < 0) y = 0; if (x >= GW) x = GW - 1; if (y >= GH) y = GH - 1; return scene[y * GW + x]; }
static int lum565(u16 c) { return ((c >> 11) & 31) * 2 + ((c >> 5) & 63) + (c & 31) * 2 / 3; }
static void face_sample(Face *f)
{
    int e;
    for (e = 0; e < 2; e++) {
        int x0 = fxs(f, f->eye[e][0]), y0 = fys(f, f->eye[e][1]), x1 = fxs(f, f->eye[e][2]), y1 = fys(f, f->eye[e][3]);
        int cx = (x0 + x1) / 2, x, y, best = 999;
        /* 살색: 두 눈 사이(콧등) 눈 높이에서 (앞머리·볼터치를 피함) */
        { int mx = (fxs(f, f->eye[0][2]) + fxs(f, f->eye[1][0])) / 2, my = (fys(f, f->eye[0][1]) + fys(f, f->eye[0][3])) / 2;
          f->skin[e] = scene_px(mx, my); }
        (void)cx;
        f->lash[e] = RGB565(40, 24, 30);
        for (y = y0; y <= y0 + (y1 - y0) / 3; y++) for (x = x0; x <= x1; x++) { u16 c = scene_px(x, y); int L = lum565(c); if (L < best) { best = L; f->lash[e] = c; } }
    }
    if (f->hasm) { u16 c = scene_px((fxs(f, f->mo[0]) + fxs(f, f->mo[2])) / 2, fys(f, f->mo[1]) - 1); (void)c; }
    f->mcol = f->dim ? RGB565(60, 24, 28) : RGB565(120, 44, 52);
}
static void face_draw(Face *f, int talking)
{
    int e;
    if (!f->ok || !f->drawn) return;
    if (f->blink) {
        int ph = f->blink == 2 || f->blink == 3 ? 2 : 1;   /* 1 = 반쯤, 2 = 다 감음 */
        for (e = 0; e < 2; e++) {
            int x0 = fxs(f, f->eye[e][0]), y0 = fys(f, f->eye[e][1]), x1 = fxs(f, f->eye[e][2]), y1 = fys(f, f->eye[e][3]);
            int h = y1 - y0, ly = ph == 2 ? y0 + h * 3 / 5 : y0 + h * 2 / 5, w = x1 - x0, x;
            fill(x0, y0, w + 1, (ph == 2 ? h : ly - y0) + 1, f->skin[e]);
            for (x = x0; x <= x1; x++) {          /* 아래로 둥근 속눈썹 줄 */
                int t = (x - x0) * 2 - w, d = w ? (t * t) * 2 / (w * w) : 0;
                fill(x, ly - 1 - (ph == 2 ? d : 0) + (ph == 2 ? 2 : 0), 1, 2, f->lash[e]);
            }
        }
    }
    if (talking && f->hasm) {
        int x0 = fxs(f, f->mo[0]), y0 = fys(f, f->mo[1]), x1 = fxs(f, f->mo[2]), y1 = fys(f, f->mo[3]);
        int cx = (x0 + x1) / 2, cy = (y0 + y1) / 2 + 1, rw = (x1 - x0) / 3 + 1, rh = (y1 - y0) / 3 + 1, y;
        for (y = -rh; y <= rh; y++) { int hw = rw * (rh * rh - y * y) / (rh * rh) + (y < rh ? 1 : 0); fill(cx - hw, cy + y, hw * 2 + 1, 1, f->mcol); }
    }
}
/* 매 틱: 깜빡임 진행. 다시 그려야 하면 1 */
static int face_tick(void)
{
    int i, r = 0;
    for (i = 0; i < 4; i++) {
        Face *f = &face[i];
        if (!sl[i].on || !f->ok) continue;
        if (f->blink) { if (++f->blink > 4) { f->blink = 0; f->bwait = 50 + rnd(90); } r = 1; }
        else if (--f->bwait <= 0) { f->blink = 1; r = 1; }
    }
    return r;
}

/* ---------- 장면 그리기 ---------- */
static int slot_x(int pos, int w)
{
    int cx = pos == 0 ? GW * 27 / 100 : pos == 2 ? GW * 73 / 100 : GW / 2;
    return cx - w / 2;
}
/* ---------- 이벤트 CG (카메라 이동) ----------
   @CG 이름 x0 y0 x1 y1 [논리너비 논리높이] : 그림의 (x0,y0)-(x1,y1) 범위를 화면 가득
   @CG이동 x0 y0 x1 y1 초  /  @CG끝 */
static int w_atof10(const wchar_t *t)     /* "2.4" -> 24 */
{
    int v = 0, f = -1, neg = 0;
    if (*t == '-') { neg = 1; t++; }
    for (; *t; t++) {
        if (*t == '.') { if (f >= 0) break; f = 0; continue; }
        if (*t < '0' || *t > '9') break;
        if (f >= 0) { if (f < 1) { v = v * 10 + (*t - '0'); f++; } }
        else v = v * 10 + (*t - '0');
    }
    if (f <= 0) v *= 10;
    return neg ? -v : v;
}
static wchar_t cg_name[NAMEMAX];
static int cg_on, cg_lw = 1280, cg_lh = 720, cg_t, cg_len;
static int cg_a[4], cg_b[4];          /* 움직이기 전/후 범위 */
static void cg_rect(int *r)
{
    int k;
    for (k = 0; k < 4; k++) r[k] = cg_len > 0 && cg_t < cg_len ? cg_a[k] + (cg_b[k] - cg_a[k]) * cg_t / cg_len : cg_b[k];
}
static void cg_draw(void)
{
    Img *im = img_get(L"cg", cg_name, FIT_NONE, 0, 0);
    int r[4], tx, ty, tw, th, s256;
    if (!im) return;
    cg_rect(r);
    /* 논리 좌표 -> 그림 좌표 */
    tx = r[0] * im->w / cg_lw; ty = r[1] * im->h / cg_lh;
    tw = (r[2] - r[0] + 1) * im->w / cg_lw; th = (r[3] - r[1] + 1) * im->h / cg_lh;
    if (tw < 8) tw = 8; if (th < 8) th = 8;
    /* 원작 화면(16:9)을 자르지 않고 가로에 맞춤. 글상자 위 공간 가운데 */
    s256 = GW * 256 / tw; if (th * s256 / 256 > GH) s256 = GH * 256 / th;
    {
        int dw = tw * s256 / 256, dh = th * s256 / 256, y = (GH - 76 - dh) / 2;
        if (y < 0) y = 0;
        fill(0, 0, GW, GH, C_BLACK);
        img_draw_sub_s(im, tx, ty, tw, th, (GW - dw) / 2, y, s256, 256, 0, 0, 0);
    }
}

/* ---------- 감정 아이콘 (땀·화남·? 등): @감정 인물 번호 ---------- */
static int emo_id[4], emo_t[4];
static void emo_draw(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        Img *ic;
        wchar_t nm[16];
        int x, y, t = emo_t[i], sc;
        if (!t || !sl[i].on || !face[i].drawn) continue;
        w_fmt(nm, 16, L"emo_%d", emo_id[i]);
        ic = ui_img(nm);
        if (!ic) continue;
        if (face[i].ok) {      /* 얼굴 옆 위 (오른쪽 눈 바깥) */
            x = fxs(&face[i], face[i].eye[1][2]) + 4;
            y = fys(&face[i], face[i].eye[1][1]) - (fys(&face[i], face[i].eye[1][3]) - fys(&face[i], face[i].eye[1][1])) * 3 - ic->h / 2;
        } else { x = face[i].dx + face[i].dw * 62 / 100; y = face[i].dy + face[i].dh / 12; }
        {
            int age = 34 - t;                       /* 커지며 나타났다가 살짝 흔들림 */
            sc = age < 4 ? 150 + age * 30 : 256;
            if (age >= 4 && age < 10) y -= (age & 1);
        }
        if (x + ic->w > GW) x = GW - ic->w;
        if (y < 2) y = 2;
        img_draw_sub_s(ic, 0, 0, ic->w, ic->h, x + ic->w / 2 - ic->w * sc / 512, y + ic->h / 2 - ic->h * sc / 512, sc, t < 6 ? t * 42 : 256, 0, 0, 0);
    }
}

static void compose(void)
{
    Img *b = NULL;
    int i, chh = GH * G.chara_h / 100, any_speaker = 0;
    u16 *save = FB;
    FB = scene;
    if (bgname[0] && !w_eq(bgname, L"검정") && !w_eq(bgname, L"없음")) b = img_get(L"bg", bgname, FIT_COVER, GW, GH);
    if (b) img_draw(b, 0, 0, 0, 256);
    else if (bgname[0] && w_eq(bgname, L"흰색")) fill(0, 0, GW, GH, C_WHITE);
    else {                                          /* 검은 화면 대신: 어두운 보랏빛 바탕 (장면 사이 로딩 느낌) */
        int y;
        for (y = 0; y < GH; y++) fill(0, y, GW, 1, RGB565(6 + y / 40, 3 + y / 80, 16 + y / 14));
        for (y = 0; y < 5; y++) blend(0, GH / 2 - 40 + y * 18, GW, 2, RGB565(150, 90, 220), 26);
    }
    for (i = 0; i < 4; i++) if (sl[i].on && speaker[0] && w_eq(sl[i].name, speaker)) any_speaker = 1;
    for (i = 0; i < 4; i++) {
        Img *c;
        int dim;
        if (!sl[i].on) continue;
        {
            wchar_t sub[NAMEMAX + 8];
            w_cpy(sub, L"chara\\", NAMEMAX + 8);
            w_cat(sub, sl[i].name, NAMEMAX + 8);
            c = img_get(sub, sl[i].ex, FIT_CHARA, GW * 9 / 10, chh);
        }
        dim = !G.no_dim && any_speaker && !w_eq(sl[i].name, speaker) ? 1 : 0;
        if (!w_eq(face[i].name, sl[i].name)) face_load(&face[i], sl[i].name);
        face[i].drawn = 0;
        if (c) {
            img_draw(c, slot_x(sl[i].pos, c->w), GH - c->h, dim, 256);
            face[i].dx = slot_x(sl[i].pos, c->w); face[i].dy = GH - c->h; face[i].dw = c->w; face[i].dh = c->h;
            face[i].drawn = 1; face[i].dim = dim;
        }
        else {   /* 그림이 없을 때: 자리 표시 */
            int w = GW / 4, h = chh * 2 / 3, x = slot_x(sl[i].pos, w), y = GH - h;
            wchar_t t[NAMEMAX * 2];
            blend(x, y, w, h, dim ? C_DGRAY : C_GRAY, 140);
            box(x, y, w, h, C_WHITE);
            text(x + w / 2, y + 8, sl[i].name, C_WHITE, T_CENTER | T_SHADOW);
            w_fmt(t, NAMEMAX * 2, L"(%s)", sl[i].ex);
            text(x + w / 2, y + 26, t, C_YEL, T_CENTER | T_SHADOW);
        }
    }
    for (i = 0; i < 4; i++) if (sl[i].on && face[i].ok && face[i].drawn) face_sample(&face[i]);
    if (cg_on) { cg_draw(); for (i = 0; i < 4; i++) face[i].drawn = 0; }
    FB = save;
    sdirty = 0;
}
static void mark(int fade)
{
    if (!sdirty && fade && !vn_skip) {
        if (!trans) memcpy(prev, scene, GW * GH * 2);
        trans_len = fade; trans = fade;
    }
    sdirty = 1;
}
void vn_scene_render(void)
{
    int i, n = GW * GH;
    if (sdirty) compose();
    if (trans > 0 && trans_len > 0) {
        u32 a5 = (u32)((trans_len - trans) * 32 / trans_len);
        for (i = 0; i < n; i++) {
            u32 d = (prev[i] | ((u32)prev[i] << 16)) & 0x07E0F81F;
            u32 s = (scene[i] | ((u32)scene[i] << 16)) & 0x07E0F81F;
            d = (d + (((s - d) * a5) >> 5)) & 0x07E0F81F;
            FB[i] = (u16)(d | (d >> 16));
        }
    } else {
        memcpy(FB, scene, n * 2);
        if (!G.no_live) {
            int talk = G.mouth && wstate == W_TEXT && (treveal < tpagechars || snd_voice_playing()) && ((tickn >> 2) & 1);
            for (i = 0; i < 4; i++) if (sl[i].on) face_draw(&face[i], talk && speaker[0] && w_eq(sl[i].name, speaker));
        }
        emo_draw();
    }
    if (shake) {
        int dx = (shake & 1) ? 4 : -4, y;
        for (y = 0; y < GH; y++) {
            u16 *r = FB + y * GW;
            if (dx > 0) { memmove(r + dx, r, (GW - dx) * 2); for (i = 0; i < dx; i++) r[i] = 0; }
            else { memmove(r, r - dx, (GW + dx) * 2); for (i = GW + dx; i < GW; i++) r[i] = 0; }
        }
    }
    if (flash) blend(0, 0, GW, GH, flash_c, flash * 50);
}

/* ---------- 대사 시작 ---------- */
static void subst(const wchar_t *in, wchar_t *out, int max)
{
    int o = 0;
    while (*in && o < max - 1) {
        if (*in == '\\' && in[1] == 'n') { out[o++] = '\n'; in += 2; continue; }
        if (*in == '{') {
            const wchar_t *e = wcschr(in, '}');
            if (e && e - in < NAMEMAX) {
                wchar_t k[NAMEMAX], v[16];
                int i;
                w_cpy(k, in + 1, (int)(e - in));
                w_fmt(v, 16, L"%d", flag_get(k));
                if (w_eq(k, L"돈단위")) w_cpy(v, G.money, 16);
                for (i = 0; v[i] && o < max - 1; i++) out[o++] = v[i];
                in = e + 1;
                continue;
            }
        }
        out[o++] = *in++;
    }
    out[o] = 0;
}
static int box_y(void) { return GH - 4 - (LPP * line_h + 14); }
static void say(const wchar_t *name, const wchar_t *txt)
{
    w_cpy(tname, name ? name : L"", NAMEMAX);
    if (pend_voice[0] && !vn_skip) play_voice_name(pend_voice);
    else snd_voice_stop();
    pend_voice[0] = 0;
    subst(txt, ttext, TMAX);
    josa_fix(ttext);
    tlines = wrap_text(ttext, GW - 28, T_MID, tst, tln, 40);
    tpage = 0; treveal = 0; tdone = 0; tauto = 0;
    tpagechars = 0;
    wstate = W_TEXT;
    if (!w_eq(speaker, tname)) { w_cpy(speaker, tname, NAMEMAX); mark(0); }
    log_add(tname, ttext);
}
static int page_chars(void)
{
    int i, n = 0;
    for (i = tpage * LPP; i < tlines && i < tpage * LPP + LPP; i++) n += tln[i];
    return n;
}

/* ---------- 인물 ---------- */
static int slot_find(const wchar_t *n) { int i; for (i = 0; i < 4; i++) if (sl[i].on && w_eq(sl[i].name, n)) return i; return -1; }
static int parse_pos(const wchar_t *p)
{
    if (w_eq(p, L"왼쪽") || w_eq(p, L"좌") || w_ieq(p, L"left")) return 0;
    if (w_eq(p, L"가운데") || w_eq(p, L"중앙") || w_ieq(p, L"center")) return 1;
    if (w_eq(p, L"오른쪽") || w_eq(p, L"우") || w_ieq(p, L"right")) return 2;
    return -1;
}
static void show_chara(const wchar_t *n, const wchar_t *ex, int pos)
{
    int i = slot_find(n), j, used[3] = { 0, 0, 0 }, cnt = 0;
    if (i < 0) {
        for (i = 0; i < 4 && sl[i].on; i++) {}
        if (i >= 4) i = 3;
        if (pos < 0) {
            for (j = 0; j < 4; j++) if (sl[j].on) { used[sl[j].pos] = 1; cnt++; }
            pos = !cnt ? 1 : !used[0] ? 0 : !used[2] ? 2 : 1;
            if (cnt == 1 && used[1]) {     /* 가운데에 있던 사람은 왼쪽으로 비켜준다 */
                for (j = 0; j < 4; j++) if (sl[j].on) sl[j].pos = 0;
                pos = 2;
            }
        }
        w_cpy(sl[i].name, n, NAMEMAX);
        sl[i].on = 1;
    }
    if (pos >= 0) {
        for (j = 0; j < 4; j++) if (j != i && sl[j].on && sl[j].pos == pos) sl[j].on = 0;   /* 같은 자리는 교체 */
        sl[i].pos = pos;
    }
    w_cpy(sl[i].ex, ex && *ex ? ex : L"기본", NAMEMAX);
    mark(4);
}

/* ---------- 명령 실행 ---------- */
static int toks(wchar_t *s, wchar_t **t, int max)
{
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        t[n++] = s;
        while (*s && *s != ' ' && *s != '\t') s++;
        if (*s) *s++ = 0;
    }
    return n;
}
static int tenths(const wchar_t *s)
{
    int v = 0, f = 0, d = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    if (*s == '.') { s++; while (*s >= '0' && *s <= '9' && d < 1) { f = *s++ - '0'; d++; } }
    return v * 10 + f;
}
static const wchar_t *kv(wchar_t **t, int n, const wchar_t *k)
{
    int i, l = (int)wcslen(k);
    for (i = 0; i < n; i++) if (w_starts(t[i], k) && t[i][l] == '=') return t[i] + l + 1;
    return NULL;
}
static int has(wchar_t **t, int n, const wchar_t *k) { int i; for (i = 0; i < n; i++) if (w_eq(t[i], k)) return 1; return 0; }
static void queue(const wchar_t *m) { if (nq < 8) w_cpy(q_msg[nq++], m, 96); }

static int cmp_ok(int a, const wchar_t *op, int b)
{
    if (w_eq(op, L"=") || w_eq(op, L"==")) return a == b;
    if (w_eq(op, L"!=") || w_eq(op, L"<>")) return a != b;
    if (w_eq(op, L">")) return a > b;
    if (w_eq(op, L"<")) return a < b;
    if (w_eq(op, L">=")) return a >= b;
    if (w_eq(op, L"<=")) return a <= b;
    return 0;
}
static int is_cmd(const wchar_t *c, const wchar_t *a, const wchar_t *b) { return w_eq(c, a) || (b && w_ieq(c, b)); }

/* 한 줄 실행. 1 = 계속 다음 줄, 0 = 기다림 */
static int exec_line(void)
{
    wchar_t buf[512], *l, *t[16];
    int n;
    pc_cur = pc;
    w_cpy(buf, lines[pc++], 512);
    l = w_trim(buf);
    if (!*l || *l == '#' || (l[0] == '/' && l[1] == '/') || *l == '*' || *l == '-') return 1;
    if (*l == '@') {
        wchar_t *cmd;
        n = toks(l + 1, t, 16);
        if (!n) return 1;
        cmd = t[0];
        if (is_cmd(cmd, L"배경", L"bg")) {
            vn_set_bg(n > 1 ? t[1] : L"검정");
            if (n > 2 && (w_eq(t[2], L"즉시"))) trans = 0;
            return 1;
        }
        if (is_cmd(cmd, L"등장", L"show")) {
            if (n < 2) { err_add(L"%s.txt %d줄: @등장 인물 [표정] [위치]", sfile, pc); return 1; }
            {
                const wchar_t *ex = L"기본";
                int pos = -1, i;
                for (i = 2; i < n; i++) { int p = parse_pos(t[i]); if (p >= 0) pos = p; else ex = t[i]; }
                show_chara(t[1], ex, pos);
            }
            return 1;
        }
        if (is_cmd(cmd, L"표정", L"face")) {
            int i = n > 1 ? slot_find(t[1]) : -1;
            if (i < 0) { if (n > 2) show_chara(t[1], t[2], -1); return 1; }
            if (n > 2) w_cpy(sl[i].ex, t[2], NAMEMAX);
            mark(2);
            return 1;
        }
        if (is_cmd(cmd, L"이동위치", NULL)) {
            int i = n > 2 ? slot_find(t[1]) : -1;
            if (i >= 0) { int p = parse_pos(t[2]); if (p >= 0) sl[i].pos = p; mark(4); }
            return 1;
        }
        if (is_cmd(cmd, L"퇴장", L"hide")) {
            int i;
            if (n < 2 || w_eq(t[1], L"모두")) { for (i = 0; i < 4; i++) sl[i].on = 0; }
            else { i = slot_find(t[1]); if (i >= 0) sl[i].on = 0; }
            mark(4);
            return 1;
        }
        if (is_cmd(cmd, L"암전", NULL)) {
            int i;
            for (i = 0; i < 4; i++) sl[i].on = 0;
            w_cpy(bgname, L"검정", NAMEMAX);
            mark(8);
            wstate = W_WAIT; wtimer = vn_skip ? 1 : 10;
            return 0;
        }
        if (is_cmd(cmd, L"음악", L"bgm")) { play_bgm_name(n > 1 && !w_eq(t[1], L"끔") ? t[1] : NULL); return 1; }
        if (is_cmd(cmd, L"음성", L"voice")) { if (n > 1) w_cpy(pend_voice, t[1], NAMEMAX); return 1; }
        if (is_cmd(cmd, L"효과음", L"se")) { if (n > 1 && !vn_skip) play_se_name(t[1]); return 1; }
        if (is_cmd(cmd, L"흔들기", L"shake")) { if (!vn_skip) shake = 8; return 1; }
        if (is_cmd(cmd, L"감정", L"emote")) {
            int i = n > 2 ? slot_find(t[1]) : -1;
            if (i >= 0 && !vn_skip) { emo_id[i] = w_atoi(t[2]); emo_t[i] = 34; }
            return 1;
        }
        if (is_cmd(cmd, L"CG", NULL)) {
            int k;
            if (n < 2) { cg_on = 0; mark(8); return 1; }
            w_cpy(cg_name, t[1], NAMEMAX);
            cg_lw = n > 7 ? w_atoi(t[6]) : 1280; cg_lh = n > 7 ? w_atoi(t[7]) : 720;
            if (cg_lw < 16) cg_lw = 1280; if (cg_lh < 16) cg_lh = 720;
            for (k = 0; k < 4; k++) cg_b[k] = n > 5 ? w_atoi(t[2 + k]) : (k == 2 ? cg_lw - 1 : k == 3 ? cg_lh - 1 : 0);
            memcpy(cg_a, cg_b, sizeof cg_a);
            cg_t = cg_len = 0; cg_on = 1;
            mark(12);
            return 1;
        }
        if (is_cmd(cmd, L"CG이동", NULL)) {
            int k, r[4];
            if (!cg_on || n < 5) return 1;
            cg_rect(r);
            memcpy(cg_a, r, sizeof r);
            for (k = 0; k < 4; k++) cg_b[k] = w_atoi(t[1 + k]);
            cg_len = n > 5 ? (int)(w_atof10(t[5]) * 2) : 20;     /* 초 x 20틱 (atof10: 10배 정수) */
            if (cg_len < 1 || vn_skip) cg_len = 0;
            cg_t = 0;
            sdirty = 1;
            return 1;
        }
        if (is_cmd(cmd, L"CG끝", NULL)) { cg_on = 0; mark(12); return 1; }
        if (is_cmd(cmd, L"플래시", L"flash")) {
            flash_c = C_WHITE;
            if (n > 1 && w_eq(t[1], L"빨강")) flash_c = C_RED;
            if (!vn_skip) flash = 5;
            return 1;
        }
        if (is_cmd(cmd, L"대기", L"wait")) { wstate = W_WAIT; wtimer = vn_skip ? 0 : (n > 1 ? tenths(t[1]) * 2 : 20); return wtimer ? 0 : 1; }
        if (is_cmd(cmd, L"대화창", NULL)) { vn_hide = n > 1 && w_eq(t[1], L"끔"); return 1; }
        if (is_cmd(cmd, L"선택", L"choice")) {
            nch = 0; chsel = 0;
            while (pc < nlines && nch < 8) {
                wchar_t b2[300], *s = b2, *a;
                w_cpy(b2, lines[pc], 300);
                s = w_trim(b2);
                if (*s != '-') break;
                pc++;
                s = w_trim(s + 1);
                a = wcsstr(s, L"->");
                if (a) { *a = 0; a += 2; }
                else if ((a = wcschr(s, 0x2192)) != NULL) { *a = 0; a++; }
                if (a) w_cpy(ch_tgt[nch], w_trim(a), NAMEMAX * 2);
                else ch_tgt[nch][0] = 0;
                w_cpy(ch_txt[nch], w_trim(s), 80);
                {
                    wchar_t tmp[80];
                    subst(ch_txt[nch], tmp, 80);
                    w_cpy(ch_txt[nch], tmp, 80);
                }
                nch++;
            }
            if (!nch) { err_add(L"%s.txt %d줄: @선택 다음 줄에 '- 글 -> *라벨' 이 필요", sfile, pc); return 1; }
            wstate = W_CHOICE;
            vn_skip = 0;
            return 0;
        }
        if (is_cmd(cmd, L"이동", L"goto") || is_cmd(cmd, L"점프", NULL)) {
            if (rpg_active() && n > 1 && t[1][0] != '*') { wstate = W_END; rpg_event_done(); return 0; }   /* 원작 진행: 다음 이벤트는 규칙이 정함 */
            if (n > 1) goto_target(t[1]);
            return 1;
        }
        if (is_cmd(cmd, L"만약", L"if")) {
            /* @만약 이름 [연산 값] -> 대상 */
            int i, arrow = -1, ok;
            for (i = 1; i < n; i++) if (w_eq(t[i], L"->") || w_eq(t[i], L"\x2192")) arrow = i;
            if (arrow < 2 || arrow + 1 >= n) { err_add(L"%s.txt %d줄: @만약 이름 >= 1 -> *라벨", sfile, pc); return 1; }
            if (arrow == 2) ok = flag_get(t[1]) != 0;
            else if (arrow == 4) ok = cmp_ok(flag_get(t[1]), t[2], w_atoi(t[3]));
            else { err_add(L"%s.txt %d줄: @만약 형식 오류", sfile, pc); return 1; }
            if (t[1][0] == '!') ok = flag_get(t[1] + 1) == 0;
            if (ok) goto_target(t[arrow + 1]);
            return 1;
        }
        if (is_cmd(cmd, L"플래그", L"flag") || is_cmd(cmd, L"변수", NULL)) {
            if (n > 2) {
                int v = w_atoi(t[2]);
                if (t[2][0] == '+' || t[2][0] == '-') v += flag_get(t[1]);
                flag_set(t[1], v);
            } else if (n > 1) flag_set(t[1], 1);
            return 1;
        }
        if (is_cmd(cmd, L"전투", L"battle")) {
            const wchar_t *lose = kv(t, n, L"패배");
            if (n < 2) { err_add(L"%s.txt %d줄: @전투 적이름,적이름", sfile, pc); return 1; }
            {
                static wchar_t lose_lbl[NAMEMAX * 2];
                extern wchar_t *vn_lose_label;
                w_cpy(lose_lbl, lose ? lose : L"", NAMEMAX * 2);
                vn_lose_label = lose_lbl;
            }
            if (rpg_story()) return 1;          /* 스토리 모드: 전투는 건너뛰고 이긴 것으로 */
            vn_skip = 0;
            battle_start(t[1], has(t, n, L"보스"), kv(t, n, L"배경"), has(t, n, L"도망불가") || has(t, n, L"보스"), kv(t, n, L"음악"));
            wstate = W_OUT;
            return 0;
        }
        if (is_cmd(cmd, L"합류", L"join")) {
            int d = n > 1 ? find_mdef(t[1]) : -1;
            if (d < 0) { err_add(L"%s.txt %d줄: party.txt 에 '%s' 없음", sfile, pc, n > 1 ? t[1] : L""); return 1; }
            if (n > 2) { member_init(d, d, w_atoi(t[2])); }
            member_join(d);
            return 1;
        }
        if (is_cmd(cmd, L"기술", L"learn")) {
            int d = n > 2 ? find_mdef(t[1]) : -1, sk = n > 2 ? find_skill(t[2]) : -1, j;
            Member *m;
            if (d < 0 || sk < 0) { err_add(L"%s.txt %d줄: @기술 인물 기술이름 (party.txt / skills.txt 확인)", sfile, pc); return 1; }
            m = &S.mem[d];
            if (!m->lv) member_init(d, d, 0);
            for (j = 0; j < m->nxsk; j++) if (m->xsk[j] == sk) return 1;
            if (m->nxsk < 8) m->xsk[m->nxsk++] = sk;
            if (!has(t, n, L"조용히")) { wchar_t mm[96]; w_fmt(mm, 96, L"%s은(는) %s을(를) 익혔다!", mdefs[d].name, skills[sk].name); queue(mm); }
            return 1;
        }
        if (is_cmd(cmd, L"이탈", L"leave")) { int d = n > 1 ? find_mdef(t[1]) : -1; if (d >= 0) member_leave(d); return 1; }
        if (is_cmd(cmd, L"회복", L"heal")) { party_heal(); return 1; }
        if (is_cmd(cmd, L"아이템", L"item")) {
            int it = n > 1 ? find_item(t[1]) : -1;
            if (it < 0) { err_add(L"%s.txt %d줄: items.txt 에 '%s' 없음", sfile, pc, n > 1 ? t[1] : L""); return 1; }
            inv_add(it, n > 2 ? w_atoi(t[2]) : 1);
            if (!has(t, n, L"조용히") && (n <= 2 || w_atoi(t[2]) > 0)) {
                wchar_t m[96];
                w_fmt(m, 96, L"%s을(를) %d개 손에 넣었다!", items[it].name, n > 2 ? w_atoi(t[2]) : 1);
                queue(m);
            }
            return 1;
        }
        if (is_cmd(cmd, L"골드", L"gold") || is_cmd(cmd, L"돈", NULL)) {
            int v = n > 1 ? w_atoi(t[1]) : 0;
            S.gold += v;
            if (S.gold < 0) S.gold = 0;
            if (v > 0 && !has(t, n, L"조용히")) { wchar_t m[96]; w_fmt(m, 96, L"%d%s을(를) 받았다.", v, G.money); queue(m); }
            return 1;
        }
        if (is_cmd(cmd, L"경험치", L"exp")) {
            wchar_t m[8][96];
            int k = party_gain_exp(n > 1 ? w_atoi(t[1]) : 0, m, 8), i;
            for (i = 0; i < k; i++) queue(m[i]);
            return 1;
        }
        if (is_cmd(cmd, L"상점", L"shop")) { ui_open_shop(n > 1 ? t[1] : L""); wstate = W_OUT; return 0; }
        if (is_cmd(cmd, L"여관", L"inn")) { ui_open_inn(n > 1 ? w_atoi(t[1]) : 0); wstate = W_OUT; return 0; }
        if (is_cmd(cmd, L"지도", L"map")) { vn_from_map = 1; wstate = W_END; ui_open_map(); return 0; }
        if (is_cmd(cmd, L"저장", L"save")) { pc_cur = pc; ui_open_saveload(1, M_VN); wstate = W_OUT; return 0; }
        if (is_cmd(cmd, L"끝", L"end") || is_cmd(cmd, L"엔딩", NULL) || is_cmd(cmd, L"타이틀", NULL)) {
            wstate = W_END;
            if (rpg_active()) { rpg_event_done(); return 0; }
            if (w_eq(cmd, L"엔딩")) ui_ending(); else ui_title_enter();
            return 0;
        }
        if (is_cmd(cmd, L"라벨", L"label")) return 1;
        err_add(L"%s.txt %d줄: 모르는 명령 '@%s'", sfile, pc, cmd);
        return 1;
    }
    /* 대사: "이름: 대사" / "이름(표정): 대사", 그 외는 해설 */
    {
        wchar_t *c = NULL, *s;
        int i;
        if (*l == '>') { say(NULL, w_trim(l + 1)); return 0; }
        for (i = 0; l[i] && i < 24; i++) if (l[i] == ':' || l[i] == 0xFF1A) { c = l + i; break; }
        if (c && c > l) {
            wchar_t *nm = l, *p;
            *c = 0;
            s = w_trim(c + 1);
            nm = w_trim(nm);
            p = wcschr(nm, '(');
            if (p) {
                wchar_t *q = wcschr(p, ')');
                *p = 0;
                if (q) *q = 0;
                nm = w_trim(nm);
                {
                    int k = slot_find(nm);
                    if (k >= 0) { w_cpy(sl[k].ex, w_trim(p + 1), NAMEMAX); mark(2); }
                    else show_chara(nm, w_trim(p + 1), -1);
                }
            }
            say(nm, s);
        } else say(NULL, l);
        return 0;
    }
}

static void run(void)
{
    int guard = 0;
    while (wstate == W_NONE) {
        if (nq) {
            say(NULL, q_msg[0]);
            memmove(q_msg, q_msg + 1, (nq - 1) * sizeof(q_msg[0]));
            nq--;
            return;
        }
        if (pc >= nlines) {
            wstate = W_END;
            if (rpg_active()) { rpg_event_done(); return; }
            if (vn_from_map) ui_open_map();
            else ui_ending();
            return;
        }
        if (++guard > 3000) { err_add(L"%s.txt: 끝없이 도는 @이동 이 있는 것 같음 (%d줄)", sfile, pc); wstate = W_WAIT; wtimer = 40; return; }
        if (!exec_line()) return;
    }
}

wchar_t *vn_lose_label;

void vn_set_bg(const wchar_t *n)
{
    if (w_eq(bgname, n)) return;
    w_cpy(bgname, n, NAMEMAX);
    if (!w_eq(n, L"검정") && !w_eq(n, L"흰색")) w_cpy(last_bg, n, NAMEMAX);
    mark(8);
}
void vn_reset(void)
{
    memset(sl, 0, sizeof(sl));
    bgname[0] = speaker[0] = 0;
    cg_on = 0; memset(emo_t, 0, sizeof emo_t);
    wstate = W_NONE; nq = 0; nch = 0;
    vn_auto = vn_skip = vn_hide = 0;
    pend_voice[0] = 0;
    snd_voice_stop();
    trans = shake = flash = 0;
    sdirty = 1;
    loaded = 0;
}
int vn_running(void) { return loaded && wstate != W_END; }
int vn_start(const wchar_t *file, const wchar_t *label)
{
    wchar_t t[NAMEMAX * 2];
    w_cpy(t, file, NAMEMAX * 2);
    if (label && *label) { w_cat(t, L":", NAMEMAX * 2); w_cat(t, label, NAMEMAX * 2); }
    wstate = W_NONE;
    if (!goto_target(t)) { wstate = W_END; return 0; }
    set_mode(M_VN);
    run();
    return 1;
}
void vn_resume(void)
{
    set_mode(M_VN);
    if (wstate == W_OUT) wstate = W_NONE;
    sdirty = 1;
    run();
}
void vn_battle_result(int won)
{
    if (!won) {
        if (vn_lose_label && vn_lose_label[0]) {
            int i;
            for (i = 0; i < S.nparty; i++) { Member *m = &S.mem[S.party[i]]; if (m->hp <= 0) m->hp = 1; }
            goto_target(vn_lose_label);
        } else { ui_game_over(); return; }
    }
    vn_resume();
}

/* ---------- 입력 ---------- */
static void advance(void)
{
    if (wstate != W_TEXT) return;
    tpagechars = page_chars();
    if (treveal < tpagechars) { treveal = tpagechars; return; }
    if ((tpage + 1) * LPP < tlines) { tpage++; treveal = 0; tauto = 0; return; }
    snd_voice_stop();          /* 다음 줄로 넘어가면 이전 대사의 목소리는 멈춤 */
    wstate = W_NONE;
    run();
}
static void choose(int i)
{
    if (i < 0 || i >= nch) return;
    se_ok();
    log_add(L"\x25B6", ch_txt[i]);
    wstate = W_NONE;
    nch = 0;
    if (ch_tgt[i][0]) goto_target(ch_tgt[i]);
    run();
}
/* 화면 아래 작은 단추 */
#define NTB 4
static const wchar_t *tb_lbl[NTB] = { L"자동", L"빨리", L"기록", L"메뉴" };
static void tb_rect(int i, int *x, int *y, int *w, int *h)
{
    *w = 34; *h = 16;
    *x = GW - 4 - (NTB - i) * 36;
    *y = box_y() - 18;
}
static void toolbar(int i)
{
    if (i == 0) { vn_auto = !vn_auto; vn_skip = 0; }
    else if (i == 1) { vn_skip = !vn_skip; vn_auto = 0; }
    else if (i == 2) { set_mode(M_LOG); lg_scroll = 0; }
    else ui_open_menu(M_VN);
}
void vn_key(int k)
{
    if (vn_hide == 2) { vn_hide = 0; return; }
    if (wstate == W_CHOICE) {
        if (k == K_UP) { chsel = (chsel + nch - 1) % nch; se_cur(); }
        else if (k == K_DOWN) { chsel = (chsel + 1) % nch; se_cur(); }
        else if (k == K_OK) choose(chsel);
        else if (k == K_MENU || k == K_SOFTR) ui_open_menu(M_VN);
        else if (k == K_LOG || k == K_SOFTL) toolbar(2);
        else if (k >= '1' && k <= '8') choose(k - '1');
        return;
    }
    switch (k) {
    case K_OK: case K_DOWN: case K_RIGHT: if (vn_skip) vn_skip = 0; else advance(); break;
    case K_MENU: case K_SOFTR: ui_open_menu(M_VN); break;
    case K_SOFTL: case K_LOG: case K_UP: toolbar(2); break;
    case K_AUTO: toolbar(0); break;
    case K_SKIP: toolbar(1); break;
    case K_HIDE: case K_BACK: vn_hide = 2; break;
    case K_SAVE: ui_open_saveload(1, M_VN); break;
    case K_LOADK: ui_open_saveload(0, M_VN); break;
    }
}
void vn_tap(int x, int y)
{
    int i;
    if (vn_hide == 2) { vn_hide = 0; return; }
    if (wstate == W_CHOICE) {
        int bh = 24, top = (GH - nch * bh) / 2 - 20;
        for (i = 0; i < nch; i++) if (y >= top + i * bh && y < top + i * bh + bh - 2 && x > 16 && x < GW - 16) { chsel = i; choose(i); return; }
    }
    for (i = 0; i < NTB; i++) {
        int bx, by, bw, bh;
        tb_rect(i, &bx, &by, &bw, &bh);
        if (x >= bx - 2 && x < bx + bw + 2 && y >= by - 6 && y < by + bh + 4) { se_cur(); toolbar(i); return; }
    }
    if (wstate == W_CHOICE) return;
    if (vn_skip) { vn_skip = 0; return; }
    advance();
}

int vn_tick(void)
{
    int r = 0;
    if (trans > 0) { trans--; r = 1; }
    if (shake > 0) { shake--; r = 1; }
    if (flash > 0) { flash--; r = 1; }
    if (wstate == W_WAIT) {
        if (--wtimer <= 0) { wstate = W_NONE; run(); }
        return 1;
    }
    if (wstate == W_TEXT) {
        int spd = cfg_speed >= 5 ? 999 : cfg_speed == 4 ? 5 : cfg_speed;
        tpagechars = page_chars();
        if (vn_skip) { int k; for (k = 0; k < 6 && wstate == W_TEXT && vn_skip; k++) { wstate = W_NONE; run(); } return 1; }
        if (treveal < tpagechars) { treveal += spd; if (treveal > tpagechars) treveal = tpagechars; r = 1; }
        else if (vn_auto) {
            if (snd_voice_playing()) tauto = 0;   /* 자동 진행: 목소리가 끝날 때까지 기다림 */
            if (++tauto > 14 + (6 - cfg_auto) * 6 + tpagechars / 3) advance();
            r = 1;
        }
        if ((tickn & 7) == 0) r = 1;   /* ▼ 깜빡임 */
    }
    if (wstate == W_CHOICE && (tickn & 7) == 0) r = 1;
    if (cg_on && cg_len && cg_t < cg_len) { cg_t++; sdirty = 1; r = 1; }
    { int i; for (i = 0; i < 4; i++) if (emo_t[i]) { emo_t[i]--; r = 1; } }
    if (!G.no_live) {
        if (face_tick()) r = 1;
        if (G.mouth && wstate == W_TEXT && (treveal < tpagechars || snd_voice_playing()) && (tickn & 3) == 0) r = 1;   /* 입 */
    }
    return r;
}

void vn_render(void)
{
    int i, by = box_y(), bh = LPP * line_h + 14;
    vn_scene_render();
    if (vn_hide) return;
    if (!bgname[0] || w_eq(bgname, L"검정")) {       /* 장면 사이: 'Now Loading' 이 숨쉬듯 */
        int any = 0;
        Img *nl = ui_img(L"nowloading");
        for (i = 0; i < 4; i++) any |= sl[i].on;
        if (!any && nl) {
            int ph = tickn % 40, a = 120 + (ph < 20 ? ph : 40 - ph) * 6;
            img_draw(nl, GW - nl->w - 6, 6, 0, a > 255 ? 255 : a);
        }
    }
    /* 작은 단추들 */
    if (wstate == W_TEXT || wstate == W_CHOICE) {
        for (i = 0; i < NTB; i++) {
            int bx, y, bw, bhh;
            int on = (i == 0 && vn_auto) || (i == 1 && vn_skip);
            tb_rect(i, &bx, &y, &bw, &bhh);
            blend(bx, y, bw, bhh, on ? ui_hi : ui_win, on ? 220 : 170);
            box(bx, y, bw, bhh, on ? C_WHITE : C_GRAY);
            text(bx + bw / 2, y + 2, tb_lbl[i], on ? C_WHITE : C_GRAY, T_CENTER);
        }
    }
    if (wstate == W_TEXT) {
        int ln0 = tpage * LPP, rem = treveal;
        win(4, by, GW - 8, bh);
        if (tname[0]) {
            wchar_t dn[NAMEMAX], *u;
            int nw;
            w_cpy(dn, tname, NAMEMAX);
            u = wcschr(dn, '_');          /* '루미_변신' -> '루미' 로 보이기 */
            if (u && u > dn) *u = 0;
            for (u = dn; *u; u++) if (*u == '+') *u = ' ';   /* '퍼플+하트' -> '퍼플 하트' (폴더 이름엔 빈칸 대신 +) */
            nw = textw(dn, T_MID) + 18;
            win(8, by - 21, nw, 22);
            text(8 + nw / 2, by - 18, dn, ui_name, T_CENTER | T_MID | T_SHADOW);
        }
        for (i = ln0; i < tlines && i < ln0 + LPP && rem > 0; i++) {
            int n = tln[i] < rem ? tln[i] : rem;
            textn(14, by + 7 + (i - ln0) * line_h, ttext + tst[i], n, ui_text, T_MID | T_SHADOW);
            rem -= tln[i];
        }
        if (treveal >= tpagechars && ((tickn >> 3) & 1)) {
            int x = GW - 22, y = by + bh - 12, j;
            for (j = 0; j < 5; j++) fill(x + j, y + j, 10 - j * 2, 1, ui_text);
        }
        if (vn_skip) text(GW - 10, 6, L"빨리 넘기는 중 ▶▶", C_YEL, T_RIGHT | T_SHADOW);
        else if (vn_auto) text(GW - 10, 6, L"자동 진행", C_YEL, T_RIGHT | T_SHADOW);
    }
    if (wstate == W_CHOICE) {
        int bh2 = 24, top = (GH - nch * bh2) / 2 - 20;
        for (i = 0; i < nch; i++) {
            int y = top + i * bh2;
            win(20, y, GW - 40, bh2 - 2);
            if (i == chsel) { win_sel(24, y + 3, GW - 48, bh2 - 8); cursor(28, y + 6, C_WHITE); }
            text(GW / 2, y + 4, ch_txt[i], i == chsel ? C_WHITE : ui_text, T_CENTER | T_MID | T_SHADOW);
        }
    }
    (void)boxoff;
}

/* ---------- 저장 ---------- */
void vn_save_state(VnSave *v)
{
    int i;
    memset(v, 0, sizeof(*v));
    w_cpy(v->file, sfile, NAMEMAX);
    v->line = pc_cur;
    w_cpy(v->bg, bgname, NAMEMAX);
    w_cpy(v->bgm, cur_bgm, NAMEMAX);
    for (i = 0; i < 4; i++) if (sl[i].on) { w_cpy(v->ch[i], sl[i].name, NAMEMAX); w_cpy(v->ex[i], sl[i].ex, NAMEMAX); v->ex[i][NAMEMAX - 1] = (wchar_t)('0' + sl[i].pos); }
    v->from_map = vn_from_map;
}
void vn_load_state(VnSave *v)
{
    int i;
    vn_reset();
    log_clear();
    if (!v->file[0] || !load_script(v->file)) { ui_title_enter(); return; }
    w_cpy(bgname, v->bg, NAMEMAX);
    for (i = 0; i < 4; i++) if (v->ch[i][0]) {
        sl[i].on = 1;
        w_cpy(sl[i].name, v->ch[i], NAMEMAX);
        sl[i].pos = v->ex[i][NAMEMAX - 1] - '0';
        if (sl[i].pos < 0 || sl[i].pos > 2) sl[i].pos = 1;
        v->ex[i][NAMEMAX - 1] = 0;
        w_cpy(sl[i].ex, v->ex[i], NAMEMAX);
    }
    vn_from_map = v->from_map;
    play_bgm_name(v->bgm[0] ? v->bgm : NULL);
    pc = v->line;
    if (pc < 0 || pc > nlines) pc = 0;
    wstate = W_NONE;
    sdirty = 1;
    set_mode(M_VN);
    run();
}

/* ---------- 대사 기록 화면 ---------- */
void log_render(void)
{
    int y = GH - 8, k, i;
    static int st[40], ln[40];
    vn_scene_render();
    blend(0, 0, GW, GH, C_BLACK, 200);
    text(GW / 2, 4, L"대사 기록", C_YEL, T_CENTER | T_MID | T_SHADOW);
    text(GW - 6, 6, L"▲▼ 넘기기  뒤로: 닫기", C_GRAY, T_RIGHT);
    for (k = lg_scroll; k < lg_cnt && y > 26; k++) {
        int idx = (lg_head - 1 - k + NLOG * 2) % NLOG;
        int n;
        if (!lg_t[idx]) continue;
        n = wrap_text(lg_t[idx], GW - 24, 0, st, ln, 40);
        y -= n * 15 + (lg_n[idx][0] ? 15 : 0) + 6;
        if (y < 22) break;
        if (lg_n[idx][0]) text(10, y, lg_n[idx], ui_name, T_SHADOW);
        for (i = 0; i < n; i++) textn(16, y + (lg_n[idx][0] ? 15 : 0) + i * 15, lg_t[idx] + st[i], ln[i], C_WHITE, T_SHADOW);
    }
}
void log_key(int k)
{
    if (k == K_UP) { if (lg_scroll < lg_cnt - 1) lg_scroll++; }
    else if (k == K_DOWN) { if (lg_scroll > 0) lg_scroll--; else set_mode(M_VN); }
    else set_mode(M_VN);
}
void log_tap(int x, int y)
{
    (void)x;
    if (y < GH / 3) log_key(K_UP);
    else if (y > GH * 2 / 3) log_key(K_DOWN);
    else set_mode(M_VN);
}
